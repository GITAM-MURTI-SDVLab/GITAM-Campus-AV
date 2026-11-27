"""Streaming ROS 2 SQLite3 (.db3) -> KITTI-compatible + extended folder extractor.

Runs in constant memory even on 100+ GB bags by streaming SQLite rows and writing
PNG images, float32 .bin point clouds, CSV sensor logs, and synchronized KITTI/TUM
ground-truth poses on the fly.
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import sqlite3
import struct
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
from PIL import Image
import yaml

try:
    from rclpy.serialization import deserialize_message
    from rosidl_runtime_py.utilities import get_message
except ImportError as exc:  # pragma: no cover
    raise SystemExit(
        "ROS 2 Jazzy Python libraries (rclpy, rosidl_runtime_py) are required to extract .db3 bags.\n"
        "Run: source /opt/ros/jazzy/setup.bash"
    ) from exc


def quat_to_rotmat(qx: float, qy: float, qz: float, qw: float) -> np.ndarray:
    n = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw)
    if n < 1e-12:
        return np.eye(3, dtype=np.float64)
    qx, qy, qz, qw = qx / n, qy / n, qz / n, qw / n
    return np.array([
        [1 - 2 * (qy * qy + qz * qz), 2 * (qx * qy - qz * qw), 2 * (qx * qz + qy * qw)],
        [2 * (qx * qy + qz * qw), 1 - 2 * (qx * qx + qz * qz), 2 * (qy * qz - qx * qw)],
        [2 * (qx * qz - qy * qw), 2 * (qy * qz + qx * qw), 1 - 2 * (qx * qx + qy * qy)],
    ], dtype=np.float64)


def pc2_to_xyzi(msg) -> np.ndarray:
    """Fast vectorized extraction of float32 [x, y, z, intensity] from sensor_msgs/PointCloud2."""
    n_pts = int(msg.width) * int(msg.height)
    if n_pts == 0:
        return np.zeros((0, 4), dtype=np.float32)
    fmap = {f.name: f.offset for f in msg.fields}
    step = int(msg.point_step)
    raw = np.frombuffer(msg.data, dtype=np.uint8)
    raw = raw[: n_pts * step].reshape(n_pts, step)

    def read_f32(name: str) -> np.ndarray:
        if name not in fmap:
            return np.zeros(n_pts, dtype=np.float32)
        off = fmap[name]
        return np.ascontiguousarray(raw[:, off : off + 4]).view(np.float32).ravel()

    xyzi = np.column_stack([read_f32("x"), read_f32("y"), read_f32("z"), read_f32("intensity")])
    return np.ascontiguousarray(xyzi, dtype=np.float32)


def write_kitti_calib(out_dir: Path, color_info: dict, depth_info: dict, meta: dict) -> None:
    p_mat = color_info.get("P", [606.224, 0, 313.1816, 0, 0, 605.9651, 253.4065, 0, 0, 0, 1, 0])
    p_str = " ".join(f"{v:.12e}" for v in p_mat)
    tr_eye = " ".join(f"{v:.12e}" for v in [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0])
    lines = [
        f"P0: {p_str}",
        f"P1: {p_str}",
        f"P2: {p_str}",
        f"P3: {p_str}",
        f"Tr: {tr_eye}",
    ]
    (out_dir / "calib.txt").write_text("\n".join(lines) + "\n")
    calib_yaml = {
        "session": meta.get("session"),
        "drive_id": meta.get("drive_id"),
        "rig_version": meta.get("rig_version"),
        "color": color_info,
        "depth": depth_info,
        "note": "Tr in calib.txt is identity placeholder; see session calibration/ YAMLs for measured angles and caveats.",
    }
    (out_dir / "calib.yaml").write_text(yaml.safe_dump(calib_yaml, sort_keys=False))


def generate_synced_poses(
    out_dir: Path,
    cam_ts_ns: List[int],
    odom_rows: List[Tuple[int, float, float, float, float, float, float, float]],
) -> None:
    """Match each camera frame to nearest RTK-GNSS odometry pose and export KITTI & TUM formats."""
    if not cam_ts_ns or not odom_rows:
        return
    gt_dir = out_dir / "ground_truth"
    gt_dir.mkdir(parents=True, exist_ok=True)

    odom_ts = np.array([r[0] for r in odom_rows], dtype=np.int64)
    # Build SE(3) in ENU frame, then map ENU->KITTI camera convention relative to first pose
    # ENU: +X East, +Y North, +Z Up  |  KITTI cam: +X right, +Y down, +Z forward
    # Rigid basis change R_enu_to_cam maps vehicle frame aligned to initial pose into KITTI cam frame
    first = odom_rows[0]
    R0 = quat_to_rotmat(first[4], first[5], first[6], first[7])
    t0 = np.array([first[1], first[2], first[3]], dtype=np.float64)
    T0_inv = np.eye(4, dtype=np.float64)
    T0_inv[:3, :3] = R0.T
    T0_inv[:3, 3] = -R0.T @ t0

    # Vehicle body (+X forward, +Y left, +Z up) -> KITTI optical (+X right, +Y down, +Z forward)
    R_body_to_cam = np.array([
        [0.0, -1.0, 0.0],
        [0.0,  0.0, -1.0],
        [1.0,  0.0, 0.0],
    ], dtype=np.float64)
    C = np.eye(4, dtype=np.float64)
    C[:3, :3] = R_body_to_cam
    C_inv = np.eye(4, dtype=np.float64)
    C_inv[:3, :3] = R_body_to_cam.T

    kitti_lines: List[str] = []
    tum_lines: List[str] = []
    for cts in cam_ts_ns:
        pos = int(np.searchsorted(odom_ts, cts))
        if pos == 0:
            oi = 0
        elif pos >= len(odom_ts):
            oi = len(odom_ts) - 1
        else:
            oi = pos if abs(odom_ts[pos] - cts) < abs(odom_ts[pos - 1] - cts) else pos - 1
        _, x, y, z, qx, qy, qz, qw = odom_rows[oi]
        tum_lines.append(f"{cts / 1e9:.9f} {x:.6f} {y:.6f} {z:.6f} {qx:.6f} {qy:.6f} {qz:.6f} {qw:.6f}")

        T = np.eye(4, dtype=np.float64)
        T[:3, :3] = quat_to_rotmat(qx, qy, qz, qw)
        T[:3, 3] = [x, y, z]
        T_rel_body = T0_inv @ T
        T_kitti = C @ T_rel_body @ C_inv
        vals = T_kitti[:3, :4].reshape(-1)
        kitti_lines.append(" ".join(f"{v:.9e}" for v in vals))

    (gt_dir / "poses_tum.txt").write_text("\n".join(tum_lines) + "\n")
    (gt_dir / "poses_kitti.txt").write_text("\n".join(kitti_lines) + "\n")


def extract_db3(
    db3_path: Path,
    out_dir: Path,
    drive_id: str,
    session: str,
    category: str,
    rig_version: str,
    paper_id: Optional[str] = None,
    legacy_name: Optional[str] = None,
    max_frames: int = 0,
) -> Dict[str, int]:
    out_dir.mkdir(parents=True, exist_ok=True)
    rgb_dir = out_dir / "image_rgb"
    dep_dir = out_dir / "image_depth"
    dep_raw_dir = out_dir / "image_depth_raw"
    velo_dir = out_dir / "velodyne"
    imu_cam_dir = out_dir / "imu_camera"
    for d in [rgb_dir, dep_dir, dep_raw_dir, velo_dir, imu_cam_dir]:
        d.mkdir(parents=True, exist_ok=True)

    conn = sqlite3.connect(f"file:{db3_path}?mode=ro", uri=True)
    cur = conn.cursor()
    topics_rows = cur.execute("SELECT id, name, type FROM topics").fetchall()
    id_to_topic = {tid: (name, ttype) for tid, name, ttype in topics_rows}
    topic_names = {name for _, name, _ in topics_rows}
    msg_classes = {name: get_message(ttype) for _, name, ttype in topics_rows}

    has_gnss = "/gnss/odometry/base_link" in topic_names
    has_can = "/vehicle_speed" in topic_names
    has_sick = "/frontLeft/cloud" in topic_names
    has_base_imu = "/imu/data" in topic_names

    # Open CSV writers lazily/upfront based on available topics
    files_to_close = []

    def open_csv(rel: str, header: List[str]):
        p = out_dir / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        fp = p.open("w", newline="")
        files_to_close.append(fp)
        w = csv.writer(fp)
        w.writerow(header)
        return w

    w_cam_ts = open_csv("timestamps_ns.csv", ["frame_index", "timestamp_ns"])
    w_velo_ts = open_csv("velodyne/timestamps_ns.csv", ["scan_index", "timestamp_ns", "num_points"])
    w_accel = open_csv("imu_camera/accel.csv", ["timestamp_ns", "ax", "ay", "az"])
    w_gyro = open_csv("imu_camera/gyro.csv", ["timestamp_ns", "gx", "gy", "gz"])

    w_gnss_fix = open_csv("ground_truth/gnss_fix.csv", ["timestamp_ns", "status", "latitude", "longitude", "altitude", "cov_xx", "cov_yy", "cov_zz"]) if has_gnss else None
    w_gnss_hdg = open_csv("ground_truth/gnss_heading.csv", ["timestamp_ns", "qx", "qy", "qz", "qw", "yaw_rad"]) if has_gnss else None
    w_gnss_odom = open_csv("ground_truth/gnss_odom_local.csv", ["timestamp_ns", "x", "y", "z", "qx", "qy", "qz", "qw", "vx", "vy", "vz"]) if has_gnss else None

    w_imu_base = open_csv("imu_base/imu_data.csv", ["timestamp_ns", "qx", "qy", "qz", "qw", "gx", "gy", "gz", "ax", "ay", "az"]) if has_base_imu else None
    w_speed = open_csv("vehicle_can/speed.csv", ["timestamp_ns", "speed"]) if has_can else None
    w_steer = open_csv("vehicle_can/steer_angle.csv", ["timestamp_ns", "steer_angle"]) if has_can else None

    sick_l_dir = out_dir / "sick_lidar" / "front_left"
    sick_r_dir = out_dir / "sick_lidar" / "front_right"
    w_sick_l = w_sick_r = None
    if has_sick:
        sick_l_dir.mkdir(parents=True, exist_ok=True)
        sick_r_dir.mkdir(parents=True, exist_ok=True)
        w_sick_l = open_csv("sick_lidar/front_left/timestamps_ns.csv", ["scan_index", "timestamp_ns", "num_points"])
        w_sick_r = open_csv("sick_lidar/front_right/timestamps_ns.csv", ["scan_index", "timestamp_ns", "num_points"])

    # Exclude /camera/depth/color/points from SQL scan directly for massive I/O speedup
    wanted_ids = [tid for tid, (name, _) in id_to_topic.items() if name != "/camera/depth/color/points"]
    placeholders = ",".join("?" for _ in wanted_ids)
    sql = f"SELECT topic_id, timestamp, data FROM messages WHERE topic_id IN ({placeholders}) ORDER BY timestamp ASC"

    counts: Dict[str, int] = {
        "rgb": 0, "depth": 0, "depth_raw": 0, "velodyne": 0,
        "imu_camera_accel": 0, "imu_camera_gyro": 0,
        "gnss_fix": 0, "gnss_heading": 0, "gnss_odom": 0,
        "imu_base": 0, "sick_front_left": 0, "sick_front_right": 0,
        "speed": 0, "steer": 0,
    }
    cam_ts_ns: List[int] = []
    odom_rows: List[Tuple[int, float, float, float, float, float, float, float]] = []
    color_info: dict = {}
    depth_info: dict = {}

    try:
        for tid, ts_ns, blob in cur.execute(sql, wanted_ids):
            name, _ = id_to_topic[tid]

            if max_frames > 0 and counts["rgb"] >= max_frames and name in (
                "/camera/color/image_raw", "/camera/aligned_depth_to_color/image_raw", "/camera/depth/image_rect_raw"
            ):
                if counts["depth"] >= max_frames and counts["depth_raw"] >= max_frames:
                    break

            if name == "/camera/color/image_raw":
                if max_frames > 0 and counts["rgb"] >= max_frames:
                    continue
                msg = deserialize_message(bytes(blob), msg_classes[name])
                arr = np.frombuffer(msg.data, dtype=np.uint8).reshape(msg.height, msg.width, 3)
                Image.fromarray(arr, mode="RGB").save(rgb_dir / f"{counts['rgb']:06d}.png", compress_level=1)
                w_cam_ts.writerow([counts["rgb"], ts_ns])
                cam_ts_ns.append(int(ts_ns))
                counts["rgb"] += 1

            elif name == "/camera/aligned_depth_to_color/image_raw":
                if max_frames > 0 and counts["depth"] >= max_frames:
                    continue
                msg = deserialize_message(bytes(blob), msg_classes[name])
                arr = np.frombuffer(msg.data, dtype=np.uint16).reshape(msg.height, msg.width)
                Image.fromarray(arr, mode="I;16").save(dep_dir / f"{counts['depth']:06d}.png", compress_level=1)
                counts["depth"] += 1

            elif name == "/camera/depth/image_rect_raw":
                if max_frames > 0 and counts["depth_raw"] >= max_frames:
                    continue
                msg = deserialize_message(bytes(blob), msg_classes[name])
                arr = np.frombuffer(msg.data, dtype=np.uint16).reshape(msg.height, msg.width)
                Image.fromarray(arr, mode="I;16").save(dep_raw_dir / f"{counts['depth_raw']:06d}.png", compress_level=1)
                counts["depth_raw"] += 1

            elif name == "/velodyne_points":
                msg = deserialize_message(bytes(blob), msg_classes[name])
                xyzi = pc2_to_xyzi(msg)
                xyzi.tofile(velo_dir / f"{counts['velodyne']:06d}.bin")
                w_velo_ts.writerow([counts["velodyne"], ts_ns, len(xyzi)])
                counts["velodyne"] += 1

            elif name == "/camera/accel/sample":
                msg = deserialize_message(bytes(blob), msg_classes[name])
                a = msg.linear_acceleration
                w_accel.writerow([ts_ns, f"{a.x:.6f}", f"{a.y:.6f}", f"{a.z:.6f}"])
                counts["imu_camera_accel"] += 1

            elif name == "/camera/gyro/sample":
                msg = deserialize_message(bytes(blob), msg_classes[name])
                g = msg.angular_velocity
                w_gyro.writerow([ts_ns, f"{g.x:.6f}", f"{g.y:.6f}", f"{g.z:.6f}"])
                counts["imu_camera_gyro"] += 1

            elif name == "/camera/color/camera_info" and not color_info:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                color_info = {
                    "frame_id": msg.header.frame_id, "width": int(msg.width), "height": int(msg.height),
                    "distortion_model": msg.distortion_model,
                    "D": [float(x) for x in msg.d], "K": [float(x) for x in msg.k],
                    "R": [float(x) for x in msg.r], "P": [float(x) for x in msg.p],
                }

            elif name == "/camera/depth/camera_info" and not depth_info:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                depth_info = {
                    "frame_id": msg.header.frame_id, "width": int(msg.width), "height": int(msg.height),
                    "distortion_model": msg.distortion_model,
                    "D": [float(x) for x in msg.d], "K": [float(x) for x in msg.k],
                    "R": [float(x) for x in msg.r], "P": [float(x) for x in msg.p],
                }

            elif name == "/gnss/fix" and w_gnss_fix:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                w_gnss_fix.writerow([
                    ts_ns, int(msg.status.status),
                    f"{msg.latitude:.10f}", f"{msg.longitude:.10f}", f"{msg.altitude:.4f}",
                    f"{msg.position_covariance[0]:.6f}", f"{msg.position_covariance[4]:.6f}", f"{msg.position_covariance[8]:.6f}",
                ])
                counts["gnss_fix"] += 1

            elif name == "/gnss/heading" and w_gnss_hdg:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                q = msg.quaternion
                yaw = math.atan2(2.0 * (q.w * q.z + q.x * q.y), 1.0 - 2.0 * (q.y * q.y + q.z * q.z))
                w_gnss_hdg.writerow([ts_ns, f"{q.x:.6f}", f"{q.y:.6f}", f"{q.z:.6f}", f"{q.w:.6f}", f"{yaw:.6f}"])
                counts["gnss_heading"] += 1

            elif name == "/gnss/odometry/base_link" and w_gnss_odom:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                p = msg.pose.pose.position
                q = msg.pose.pose.orientation
                v = msg.twist.twist.linear
                w_gnss_odom.writerow([
                    ts_ns, f"{p.x:.6f}", f"{p.y:.6f}", f"{p.z:.6f}",
                    f"{q.x:.6f}", f"{q.y:.6f}", f"{q.z:.6f}", f"{q.w:.6f}",
                    f"{v.x:.6f}", f"{v.y:.6f}", f"{v.z:.6f}",
                ])
                odom_rows.append((int(ts_ns), float(p.x), float(p.y), float(p.z), float(q.x), float(q.y), float(q.z), float(q.w)))
                counts["gnss_odom"] += 1

            elif name == "/imu/data" and w_imu_base:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                q, g, a = msg.orientation, msg.angular_velocity, msg.linear_acceleration
                w_imu_base.writerow([
                    ts_ns, f"{q.x:.6f}", f"{q.y:.6f}", f"{q.z:.6f}", f"{q.w:.6f}",
                    f"{g.x:.6f}", f"{g.y:.6f}", f"{g.z:.6f}", f"{a.x:.6f}", f"{a.y:.6f}", f"{a.z:.6f}",
                ])
                counts["imu_base"] += 1

            elif name == "/frontLeft/cloud" and w_sick_l:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                xyzi = pc2_to_xyzi(msg)
                xyzi.tofile(sick_l_dir / f"{counts['sick_front_left']:06d}.bin")
                w_sick_l.writerow([counts["sick_front_left"], ts_ns, len(xyzi)])
                counts["sick_front_left"] += 1

            elif name == "/frontRight/cloud" and w_sick_r:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                xyzi = pc2_to_xyzi(msg)
                xyzi.tofile(sick_r_dir / f"{counts['sick_front_right']:06d}.bin")
                w_sick_r.writerow([counts["sick_front_right"], ts_ns, len(xyzi)])
                counts["sick_front_right"] += 1

            elif name == "/vehicle_speed" and w_speed:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                w_speed.writerow([ts_ns, f"{msg.data:.6f}"])
                counts["speed"] += 1

            elif name == "/currentSteerAngle" and w_steer:
                msg = deserialize_message(bytes(blob), msg_classes[name])
                w_steer.writerow([ts_ns, f"{msg.data:.6f}"])
                counts["steer"] += 1
    finally:
        for fp in files_to_close:
            fp.close()
        conn.close()

    # Write times.txt (KITTI relative seconds)
    if cam_ts_ns:
        t0 = cam_ts_ns[0]
        (out_dir / "times.txt").write_text("\n".join(f"{(t - t0) / 1e9:.6f}" for t in cam_ts_ns) + "\n")

    if has_gnss and odom_rows:
        generate_synced_poses(out_dir, cam_ts_ns, odom_rows)

    meta = {
        "drive_id": drive_id,
        "session": session,
        "category": category,
        "rig_version": rig_version,
        "paper_id": paper_id,
        "legacy_name": legacy_name,
        "has_gnss_gt": has_gnss,
        "duration_s": round((cam_ts_ns[-1] - cam_ts_ns[0]) / 1e9, 3) if len(cam_ts_ns) > 1 else 0.0,
        "start_time_ns": cam_ts_ns[0] if cam_ts_ns else 0,
        "counts": {k: v for k, v in counts.items() if v > 0},
    }
    write_kitti_calib(out_dir, color_info, depth_info, meta)
    (out_dir / "metadata.json").write_text(json.dumps(meta, indent=2) + "\n")
    return counts


def main() -> None:
    ap = argparse.ArgumentParser(description="Extract ROS 2 .db3 bag into KITTI-compatible + extended folders.")
    ap.add_argument("--db3", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--drive-id", required=True)
    ap.add_argument("--session", required=True)
    ap.add_argument("--category", required=True)
    ap.add_argument("--rig-version", required=True)
    ap.add_argument("--paper-id", default=None)
    ap.add_argument("--legacy-name", default=None)
    ap.add_argument("--max-frames", type=int, default=0, help="0 = extract all frames")
    args = ap.parse_args()
    counts = extract_db3(
        args.db3, args.out, args.drive_id, args.session, args.category,
        args.rig_version, args.paper_id, args.legacy_name, args.max_frames,
    )
    print(f"[extract_kitti] {args.drive_id} complete: {json.dumps(counts)}")


if __name__ == "__main__":
    main()
