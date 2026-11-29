"""Trajectory alignment & odometry evaluation suite for GITAM-Campus-AV.

Supports:
  - start_point : Rigid origin-only alignment (no scaling; aligns initial pose / starting heading)
  - se3         : 6-DoF Orthogonal Procrustes / Umeyama (rigid rotation + translation, scale = 1.0)
  - sim3        : 7-DoF Umeyama similarity transform (rotation + translation + global scale)

Metrics: ATE RMSE (m), RPE_trans (m), RPE_rot (deg), sub-trajectory t_rel (%), r_rel (deg/100m), Drift (%).
"""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
from typing import Dict, Tuple

import numpy as np


def load_se3_poses(path: str | Path) -> np.ndarray:
    """Load row-major 3x4 SE(3) rigid pose matrices (12 floats per line)."""
    raw = np.loadtxt(path, dtype=np.float64)
    if raw.ndim == 1:
        raw = raw[None, :]
    poses = np.repeat(np.eye(4, dtype=np.float64)[None, :, :], len(raw), axis=0)
    poses[:, :3, :4] = raw.reshape(-1, 3, 4)
    return poses


def load_enu_poses(path: str | Path) -> Tuple[np.ndarray, np.ndarray]:
    """Load timestamped quaternion poses (timestamp_s x y z qx qy qz qw)."""
    raw = np.loadtxt(path, dtype=np.float64)
    if raw.ndim == 1:
        raw = raw[None, :]
    ts = raw[:, 0]
    poses = np.repeat(np.eye(4, dtype=np.float64)[None, :, :], len(raw), axis=0)
    for i, row in enumerate(raw):
        tx, ty, tz, qx, qy, qz, qw = row[1:8]
        n = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw)
        if n > 1e-12:
            qx, qy, qz, qw = qx / n, qy / n, qz / n, qw / n
        R = np.array([
            [1 - 2 * (qy * qy + qz * qz), 2 * (qx * qy - qz * qw), 2 * (qx * qz + qy * qw)],
            [2 * (qx * qy + qz * qw), 1 - 2 * (qx * qx + qz * qz), 2 * (qy * qz - qx * qw)],
            [2 * (qx * qz - qy * qw), 2 * (qy * qz + qx * qw), 1 - 2 * (qx * qx + qy * qy)],
        ], dtype=np.float64)
        poses[i, :3, :3] = R
        poses[i, :3, 3] = [tx, ty, tz]
    return ts, poses


def align_start_point(est_poses: np.ndarray, gt_poses: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray, float]:
    """Align estimated trajectory strictly at frame 0 (rigid SE(3), scale=1.0, zero distortion)."""
    T_align = gt_poses[0] @ np.linalg.inv(est_poses[0])
    aligned = np.einsum("ij,njk->nik", T_align, est_poses)
    return aligned, T_align[:3, :3], T_align[:3, 3], 1.0


def align_umeyama(
    est_poses: np.ndarray, gt_poses: np.ndarray, with_scale: bool = False
) -> Tuple[np.ndarray, np.ndarray, np.ndarray, float]:
    """Umeyama alignment: 6-DoF SE(3) if with_scale=False, 7-DoF Sim(3) if with_scale=True."""
    X = est_poses[:, :3, 3]
    Y = gt_poses[:, :3, 3]
    mu_x = X.mean(axis=0)
    mu_y = Y.mean(axis=0)
    Xc = X - mu_x
    Yc = Y - mu_y
    cov = (Yc.T @ Xc) / len(X)
    U, D, Vt = np.linalg.svd(cov)
    S = np.eye(3)
    if np.linalg.det(U) * np.linalg.det(Vt) < 0:
        S[2, 2] = -1.0
    R = U @ S @ Vt
    if with_scale:
        var_x = float(np.sum(Xc ** 2) / len(X))
        scale = float(np.trace(np.diag(D) @ S) / var_x) if var_x > 1e-12 else 1.0
    else:
        scale = 1.0
    t = mu_y - scale * (R @ mu_x)

    aligned = np.copy(est_poses)
    for i in range(len(est_poses)):
        aligned[i, :3, :3] = R @ est_poses[i, :3, :3]
        aligned[i, :3, 3] = scale * (R @ est_poses[i, :3, 3]) + t
    return aligned, R, t, scale


def _rot_angle_deg(R: np.ndarray) -> float:
    c = float(np.clip((np.trace(R) - 1.0) * 0.5, -1.0, 1.0))
    return math.degrees(math.acos(c))


def evaluate_trajectory(
    est_poses: np.ndarray, gt_poses: np.ndarray, mode: str = "start_point"
) -> Dict[str, float]:
    n = min(len(est_poses), len(gt_poses))
    est = est_poses[:n]
    gt = gt_poses[:n]

    if mode == "start_point":
        aligned, _, _, scale = align_start_point(est, gt)
    elif mode == "se3":
        aligned, _, _, scale = align_umeyama(est, gt, with_scale=False)
    elif mode == "sim3":
        aligned, _, _, scale = align_umeyama(est, gt, with_scale=True)
    else:
        raise ValueError(f"Unknown alignment mode '{mode}'. Choose start_point, se3, or sim3.")

    t_err = np.linalg.norm(aligned[:, :3, 3] - gt[:, :3, 3], axis=1)
    ate_rmse = float(np.sqrt(np.mean(t_err ** 2)))

    rpe_t_list, rpe_r_list = [], []
    for i in range(n - 1):
        d_gt = np.linalg.inv(gt[i]) @ gt[i + 1]
        d_est = np.linalg.inv(aligned[i]) @ aligned[i + 1]
        err = np.linalg.inv(d_gt) @ d_est
        rpe_t_list.append(float(np.linalg.norm(err[:3, 3])))
        rpe_r_list.append(_rot_angle_deg(err[:3, :3]))

    dists = np.zeros(n, dtype=np.float64)
    for i in range(1, n):
        dists[i] = dists[i - 1] + float(np.linalg.norm(gt[i, :3, 3] - gt[i - 1, :3, 3]))
    total_len = float(dists[-1])

    t_rels, r_rels = [], []
    step = max(1, n // 150)
    for seg_len in (100, 200, 300, 400, 500, 600, 700, 800):
        if seg_len > total_len:
            break
        for i in range(0, n, step):
            j = int(np.searchsorted(dists, dists[i] + seg_len))
            if j >= n:
                break
            d_gt = np.linalg.inv(gt[i]) @ gt[j]
            d_est = np.linalg.inv(aligned[i]) @ aligned[j]
            err = np.linalg.inv(d_gt) @ d_est
            t_rels.append(100.0 * float(np.linalg.norm(err[:3, 3])) / seg_len)
            r_rels.append(100.0 * _rot_angle_deg(err[:3, :3]) / seg_len)

    end_err = float(np.linalg.norm(aligned[-1, :3, 3] - gt[-1, :3, 3]))
    drift_pct = (100.0 * end_err / total_len) if total_len > 1e-6 else 0.0

    return {
        "alignment_mode": mode,
        "frames": n,
        "scale_factor": round(scale, 6),
        "path_length_m": round(total_len, 3),
        "ate_rmse_m": round(ate_rmse, 4),
        "rpe_trans_m": round(float(np.mean(rpe_t_list)) if rpe_t_list else 0.0, 4),
        "rpe_rot_deg": round(float(np.mean(rpe_r_list)) if rpe_r_list else 0.0, 4),
        "t_rel_pct": round(float(np.mean(t_rels)) if t_rels else 0.0, 4),
        "r_rel_deg_per_100m": round(float(np.mean(r_rels)) if r_rels else 0.0, 4),
        "endpoint_drift_m": round(end_err, 4),
        "drift_pct": round(drift_pct, 4),
    }


def main() -> None:
    ap = argparse.ArgumentParser(description="Evaluate odometry trajectory against GITAM-Campus-AV ground truth.")
    ap.add_argument("--est", required=True, type=Path, help="Estimated trajectory (poses_se3.txt format: 12 floats/line)")
    ap.add_argument("--gt", required=True, type=Path, help="Ground-truth trajectory (poses_se3.txt format: 12 floats/line)")
    ap.add_argument("--mode", choices=["start_point", "se3", "sim3"], default="start_point")
    args = ap.parse_args()
    metrics = evaluate_trajectory(load_se3_poses(args.est), load_se3_poses(args.gt), mode=args.mode)
    print(json.dumps(metrics, indent=2))


if __name__ == "__main__":
    main()
