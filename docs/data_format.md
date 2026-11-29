# Data Format Specification

`GITAM-Campus-AV` provides every drive in **two synchronized, verified representations** under its session-date directory (`2025_09_14/` or `2026_01_14/`):

1. **Standard Extracted Folders (`extracted/`, packaged on Hugging Face as `extracted.tar`)** — Self-contained PNG, binary point cloud, CSV, and plain-text pose layout ready for PyTorch, OpenCV, C/C++, and non-ROS workflows.
2. **ROS 2 MCAP Bags (`ros2_mcap/`)** — zstd-compressed ROS 2 Jazzy MCAP bags preserving all native RGB, depth, aligned depth, camera info, IMU, LiDAR, GNSS, TF, and CAN streams.

---

## 1. Standard Extracted Folder Schema (`<session>/<drive_id>/extracted/`)

```text
<drive_id>/extracted/
├── metadata.json                # Complete drive metadata, category tag, rig version, sensor counts
├── calib.txt                    # Standard 3x4 projection matrices (P0..P3) + 3x4 extrinsic matrix (Tr)
├── calib.yaml                   # Full camera intrinsics, distortion, and session calibration refs
├── times.txt                    # Relative camera timestamps in seconds from frame 0 (1 float/line)
├── timestamps_ns.csv            # Exact ROS epoch nanosecond timestamps per camera frame index
├── image_rgb/                   # 000000.png ... (640x480 8-bit RGB PNG, 15 Hz)
├── image_depth/                 # 000000.png ... (640x480 16-bit unsigned PNG, depth in mm, aligned to RGB)
├── image_depth_raw/             # 000000.png ... (640x480 16-bit unsigned PNG, native D435i depth frame)
├── velodyne/                    # 000000.bin ... (little-endian float32 [x, y, z, intensity] per point)
│   └── timestamps_ns.csv        # Exact nanosecond timestamps & point counts per LiDAR scan
├── imu_camera/
│   ├── accel.csv                # timestamp_ns,ax,ay,az (~101 Hz, camera_accel_optical_frame)
│   └── gyro.csv                 # timestamp_ns,gx,gy,gz (~200 Hz, camera_gyro_optical_frame)
│
├── ground_truth/                # [Present in 2026_01_14 drives]
│   ├── gnss_fix.csv             # timestamp_ns,status,latitude,longitude,altitude,cov_xx,cov_yy,cov_zz
│   ├── gnss_heading.csv         # timestamp_ns,qx,qy,qz,qw,yaw_rad
│   ├── gnss_odom_local.csv      # timestamp_ns,x,y,z,qx,qy,qz,qw,vx,vy,vz
│   ├── poses_se3.txt            # 12 floats/line: row-major 3x4 [R|t] pose in optical camera frame, synced to image_rgb
│   └── poses_enu.txt            # 8 floats/line: timestamp_s x y z qx qy qz qw in local ENU frame, synced to image_rgb
│
├── sick_lidar/                  # [Present in 2025_09_14 drives]
│   ├── front_left/              # 000000.bin (float32 [x,y,z,intensity]) + timestamps_ns.csv
│   └── front_right/             # 000000.bin (float32 [x,y,z,intensity]) + timestamps_ns.csv
├── imu_base/                    # [Present in 2025_09_14 drives]
│   └── imu_data.csv             # timestamp_ns,qx,qy,qz,qw,gx,gy,gz,ax,ay,az (100 Hz, imu_link)
└── vehicle_can/                 # [Present in 2025_09_14 drives]
    ├── speed.csv                # timestamp_ns,speed
    └── steer_angle.csv          # timestamp_ns,steer_angle
```

### Binary Point Cloud Format (`.bin`)
Each scan in `velodyne/` and `sick_lidar/{front_left,front_right}/` is stored as packed little-endian 32-bit floats (`4 × float32 = 16 bytes` per point: `x, y, z, intensity` in meters):
```python
import numpy as np
points = np.fromfile("velodyne/000000.bin", dtype=np.float32).reshape(-1, 4)
```

### Ground-Truth Pose Formats
- **`ground_truth/poses_se3.txt`:** One camera frame per line, 12 space-separated scientific-notation floats `r00 r01 r02 tx r10 r11 r12 ty r20 r21 r22 tz` forming the $3\times 4$ upper block of the $4\times 4$ rigid transform $\mathbf{T}_k \in SE(3)$ in optical camera coordinates (`+X` right, `+Y` down, `+Z` forward), anchored at the identity pose at frame `0`.
- **`ground_truth/poses_enu.txt`:** One camera frame per line, `timestamp_s x y z qx qy qz qw` in the local East-North-Up (`gnss_origin`) Cartesian frame.

---

## 2. ROS 2 MCAP Format (`<session>/<drive_id>/ros2_mcap/`)

```text
<drive_id>/ros2_mcap/
├── metadata.yaml                # Standard rosbag2 metadata (storage_identifier: mcap)
└── ros2_mcap_0.mcap             # zstd-compressed MCAP recording (CDR serialization)
```
