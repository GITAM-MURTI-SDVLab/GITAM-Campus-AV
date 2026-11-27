#!/usr/bin/env python3
"""Publish an extracted KITTI-compatible gitam-campus-dataset folder onto live ROS 2 Jazzy topics."""

from __future__ import annotations

import argparse
import time
from pathlib import Path

import numpy as np
from PIL import Image
import rclpy
from rclpy.node import Node
from sensor_msgs.msg import Image as RosImage, PointCloud2, PointField
from std_msgs.msg import Header


class ExtractedFolderPublisher(Node):
    def __init__(self, extracted_dir: Path, rate_hz: float = 15.0):
        super().__init__("gitam_extracted_publisher")
        self.root = extracted_dir
        self.pub_rgb = self.create_publisher(RosImage, "/camera/color/image_raw", 10)
        self.pub_depth = self.create_publisher(RosImage, "/camera/aligned_depth_to_color/image_raw", 10)
        self.pub_velo = self.create_publisher(PointCloud2, "/velodyne_points", 10)
        self.rgb_files = sorted((self.root / "image_rgb").glob("*.png"))
        self.velo_files = sorted((self.root / "velodyne").glob("*.bin"))
        self.idx = 0
        self.timer = self.create_timer(1.0 / max(0.1, rate_hz), self._tick)
        self.get_logger().info(f"Publishing {len(self.rgb_files)} frames from {self.root} at {rate_hz} Hz")

    def _tick(self) -> None:
        if self.idx >= len(self.rgb_files):
            self.get_logger().info("Finished publishing sequence.")
            rclpy.shutdown()
            return

        now = self.get_clock().now().to_msg()
        # RGB
        rgb = np.asarray(Image.open(self.rgb_files[self.idx]), dtype=np.uint8)
        msg_rgb = RosImage()
        msg_rgb.header = Header(stamp=now, frame_id="camera_color_optical_frame")
        msg_rgb.height, msg_rgb.width = rgb.shape[:2]
        msg_rgb.encoding = "rgb8"
        msg_rgb.step = msg_rgb.width * 3
        msg_rgb.data = rgb.tobytes()
        self.pub_rgb.publish(msg_rgb)

        # Aligned Depth
        dep_p = self.root / "image_depth" / self.rgb_files[self.idx].name
        if dep_p.exists():
            dep = np.asarray(Image.open(dep_p), dtype=np.uint16)
            msg_d = RosImage()
            msg_d.header = Header(stamp=now, frame_id="camera_color_optical_frame")
            msg_d.height, msg_d.width = dep.shape[:2]
            msg_d.encoding = "16UC1"
            msg_d.step = msg_d.width * 2
            msg_d.data = dep.tobytes()
            self.pub_depth.publish(msg_d)

        # Nearest Velodyne scan (approx ratio 10/15)
        if self.velo_files:
            vidx = min(int(self.idx * len(self.velo_files) / max(1, len(self.rgb_files))), len(self.velo_files) - 1)
            pts = np.fromfile(self.velo_files[vidx], dtype=np.float32).reshape(-1, 4)
            pc = PointCloud2()
            pc.header = Header(stamp=now, frame_id="velodyne")
            pc.height = 1
            pc.width = len(pts)
            pc.fields = [
                PointField(name="x", offset=0, datatype=PointField.FLOAT32, count=1),
                PointField(name="y", offset=4, datatype=PointField.FLOAT32, count=1),
                PointField(name="z", offset=8, datatype=PointField.FLOAT32, count=1),
                PointField(name="intensity", offset=12, datatype=PointField.FLOAT32, count=1),
            ]
            pc.is_bigendian = False
            pc.point_step = 16
            pc.row_step = 16 * len(pts)
            pc.is_dense = True
            pc.data = pts.tobytes()
            self.pub_velo.publish(pc)

        self.idx += 1


def main() -> None:
    ap = argparse.ArgumentParser(description="Publish extracted GITAM folder onto ROS 2 topics.")
    ap.add_argument("--extracted", required=True, type=Path)
    ap.add_argument("--rate", type=float, default=15.0)
    args = ap.parse_args()
    rclpy.init()
    node = ExtractedFolderPublisher(args.extracted, rate_hz=args.rate)
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()


if __name__ == "__main__":
    main()
