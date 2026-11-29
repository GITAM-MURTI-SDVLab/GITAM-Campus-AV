# Calibration & Coordinate Transforms

## Transparency Statement (Ongoing University Research)
**GITAM-Campus-AV** is an open research release from GITAM University Bengaluru (MURTI-SDV Lab). While **camera intrinsics**, **RealSense internal TF trees**, **GNSS dual-antenna lever-arm offsets**, and **LiDAR ground-plane/motion orientation** are verified and provided, **full 6-DoF target-based cross-sensor extrinsics (`velodyne ↔ camera_link ↔ gnss_base_link`) are intentionally marked as partial/open** so researchers can either:
1. Evaluate single-sensor odometry/SLAM (Monocular VO, RGB-D VO, LiDAR SLAM, Visual-Inertial Odometry) directly with trajectory alignment, or
2. Perform their own custom targetless or motion-based extrinsic calibration using the dedicated calibration drive (`2026_01_14_drive_0003_port_calib`).

---

## 1. Camera Intrinsics (Verified Across All 5 Drives)
Identical Intel RealSense D435i factory calibration matrices recorded in `/camera/*/camera_info` (see `calibration/2025_09_14/camera_intrinsics.yaml` and `calibration/2026_01_14/camera_intrinsics.yaml`):

- **Color (`640×480`, `plumb_bob`, `D = [0, 0, 0, 0, 0]`):**
  $$K_{\text{color}} = \begin{bmatrix} 606.2240 & 0 & 313.1816 \\ 0 & 605.9651 & 253.4065 \\ 0 & 0 & 1 \end{bmatrix}$$
- **Raw Depth (`640×480`, `plumb_bob`, `D = [0, 0, 0, 0, 0]`):**
  $$K_{\text{depth}} = \begin{bmatrix} 384.8531 & 0 & 318.1461 \\ 0 & 384.8531 & 238.6005 \\ 0 & 0 & 1 \end{bmatrix}$$
- **Aligned Depth (`image_depth/`):** Aligned to `camera_color_optical_frame` using $K_{\text{color}}$, stored as 16-bit unsigned millimeters (`depth_scale = 0.001 m/unit`).

---

## 2. Session `2026_01_14` (Rig v2) — Ground-Plane & Motion LiDAR Calibration
Calibration sequence: `2026_01_14_drive_0003_port_calib` (legacy: `Buggy3_sb_port_calib`, 89.5 s, 42.3 m straight motion on flat campus pavement).

Rather than checkerboard targets, the roof LiDAR orientation was calibrated in two geometric stages:
1. **2D Ground-Plane Fitting (Roll & Pitch):** Fitting a planar surface to the flat road directly ahead of the vehicle to recover sensor tilt relative to the ground plane.
2. **Forward Motion Alignment (Yaw):** Comparing consecutive LiDAR scans during straight vehicle translation to estimate the heading offset between the Velodyne forward axis and vehicle travel direction.

| LiDAR Ground-Plane Pitch/Roll Fit | Straight-Motion Yaw Alignment |
| :---: | :---: |
| ![LiDAR Ground Pitch Calibration](assets/calib_lidar_ground_pitch.jpg) | ![Vehicle Direction Error Yaw](assets/calib_lidar_yaw_motion.jpg) |

**Measured LiDAR Orientation Offsets** (stored in `calibration/2026_01_14/lidar_ground_motion_calib.yaml`):
- **Roll:** `-1.0674°` (`-0.01863 rad`)
- **Pitch:** `-14.2954°` (`-0.24950 rad`)
- **Yaw:** `-156.1835°` (`-2.72592 rad`)

### Dual-Antenna GNSS Origin & Lever Arm
Each `2026_01_14` drive includes its exact recorded GNSS origin YAML under `calibration/2026_01_14/gnss_origins/`:
- `antenna_offset`: `[0.0, -0.775, 0.0]` m (crossbar antenna baseline offset to `base_link`).
- `antenna_origin` & `baselink_origin`: initial geodetic `(latitude, longitude, altitude)` averaged over 101 stationary samples before driving.
- `orientation`: initial quaternion & yaw heading recorded at origin.

### Internal RealSense `/tf_static`
All 9 internal RealSense frames (`camera_link → camera_{depth,color,aligned_depth_to_color,gyro,accel}_optical_frame`) are preserved both inside the ROS 2 MCAP bags and in `calibration/2026_01_14/realsense_tf_static.yaml`.

---

## 3. Session `2025_09_14` (Rig v1) — Alternate Mount Notes
- The RealSense D435i was mounted at a **different position** from `2026_01_14` (providing an alternate viewpoint), while the chassis IMU (`/imu/data`) sits at the vehicle base and two SICK LiDARs sit on the front bumper.
- Legacy approximate vehicle transforms from the buggy's onboard workspace (`base_link → velodyne z = 1.97 m` and a FAST-LIO `extrinsic_T/R`) are archived separately in `calibration/2025_09_14/approximate_legacy_reference.yaml` and explicitly flagged as **unverified/approximate** — recalibrate before tight multi-sensor fusion.
