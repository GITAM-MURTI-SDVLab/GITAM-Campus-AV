# Data Format Specification

`gitam-campus-dataset` provides every drive in **two synchronized, verified representations** under its KITTI-Raw-style date directory (`2025_09_14/` or `2026_01_14/`):

1. **Extracted Standard Folders (`extracted/`)** — KITTI-compatible layout ready for PyTorch, OpenCV, ORB-SLAM3, DPVO, KISS-ICP, and non-ROS workflows.
2. **ROS 2 MCAP Bags (`ros2_mcap/`)** — zstd-compressed ROS 2 Jazzy MCAP bags preserving all raw RGB, depth, aligned depth, camera info, IMU, LiDAR, GNSS, TF, and CAN streams.

---

## 1. Extracted Folder Schema (`<session>/<drive_id>/extracted/`)

```text
<drive_id>/extracted/
├── metadata.json                # Complete drive metadata, virtual category, rig version, sensor counts
├── calib.txt                    # KITTI-format P0/P1/P2/P3 + Tr (with documented partial-calib notes)
├── calib.yaml                   # Full camera intrinsics, distortion, and session calibration refs
├── times.txt                    # Relative camera timestamps in seconds from frame 0 (KITTI format)
├── timestamps_ns.csv            # Exact ROS epoch nanosecond timestamps per camera frame index
├── image_rgb/                   # 000000.png ... (640x480 8-bit RGB PNG, 15 Hz)
├── image_depth/                 # 000000.png ... (640x480 16-bit unsigned PNG, depth in mm, aligned to RGB)
├── image_depth_raw/             # 000000.png ... (640x480 16-bit unsigned PNG, native D435i depth frame)
├── velodyne/                    # 000000.bin ... (little-endian float32 [x, y, z, intensity] per point)
│   ├── timestamps_ns.csv        # Exact nanosecond timestamps per LiDAR scan
│   └── rings/                   # 000000.u16 (optional uint16 ring index per point)
├── imu_camera/
│   ├── accel.csv                # timestamp_ns,ax,ay,az (~101 Hz, camera_accel_optical_frame)
│   └── gyro.csv                 # timestamp_ns,gx,gy,gz (~200 Hz, camera_gyro_optical_frame)
│
├── ground_truth/                # [Present in 2026_01_14 drives]
│   ├── gnss_fix.csv             # timestamp_ns,lat,lon,alt,status,cov_xx,cov_yy,cov_zz
│   ├── gnss_heading.csv         # timestamp_ns,qx,qy,qz,qw,yaw_rad
│   ├── gnss_odom_local.csv      # timestamp_ns,x,y,z,qx,qy,qz,qw,vx,vy,vz
│   ├── poses_kitti.txt          # 12 floats per line (3x4 camera-frame pose matrix, synced to image_rgb)
│   └── poses_tum.txt            # timestamp_s tx ty tz qx qy qz qw (synced to image_rgb, ENU frame)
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

---

## 2. ROS 2 MCAP Format (`<session>/<drive_id>/ros2_mcap/`)

```text
<drive_id>/ros2_mcap/
├── metadata.yaml                # Standard rosbag2 metadata (storage_identifier: mcap)
└── <drive_id>_0.mcap            # zstd-compressed MCAP recording (CDR serialization)
```
