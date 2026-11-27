# Sensor Suite & Vehicle Platform

## Vehicle Platform
All recordings in `gitam-campus-dataset` were collected on the **GITAM University Bengaluru (MURTI-SDV Lab)** autonomous electric campus buggy (Maini platform), equipped with an **NVIDIA Jetson Xavier NX** (6-core Carmel CPU, 384-core Volta GPU, 8 GB LPDDR4x RAM, Ubuntu 20.04 aarch64) for onboard sensor interfacing and data recording.

![GITAM Autonomous Campus Buggy](assets/buggy_overview.jpg)

---

## Hardware Rig Configurations Across Sessions

Because the platform evolved across research campaigns, **each recording date corresponds to a specific physical sensor rig**:

### Rig v1 — Session `2025_09_14` (Alternate Camera Mount + Vehicle Telemetry, No GNSS)
Designed for raw multi-sensor perception, alternate-view analysis, and wheel/CAN/IMU vehicle telemetry.
- **Camera:** Intel RealSense D435i RGB-D (`640×480` @ **15.0 Hz**, `rgb8` + `16UC1` depth + aligned depth) + internal accelerometer (~101 Hz) and gyroscope (~200 Hz). Mounted at an **alternate vehicle location** (not stacked atop the roof Velodyne).
- **3D Roof LiDAR:** Velodyne VLP-16 (16-channel, ~10 Hz, fields `[x, y, z, intensity, ring]`, frame `velodyne`).
- **Front Bumper 2D/3D LiDARs:** Dual SICK laser scanners (`/frontLeft/cloud`, `/frontRight/cloud`, 15 Hz, 811 pts/scan, frames `front_left_cloud` / `front_right_cloud`).
- **Chassis IMU:** Base-mounted 6-DoF/9-DoF IMU (`/imu/data`, 100 Hz, frame `imu_link`).
- **Vehicle CAN Telemetry:** Vehicle speed (`/vehicle_speed`, ~9.7 Hz) and steering angle (`/currentSteerAngle`, 20 Hz).
- **GNSS / TF:** Not recorded in this session (unlabeled raw split).

### Rig v2 — Session `2026_01_14` (Co-Located Roof Rig + Dual-Antenna RTK-GNSS)
Designed as the primary benchmark for **Visual Odometry (VO), Camera SLAM, LiDAR SLAM, and multi-sensor odometry estimation** with centimeter-level RTK-GNSS ground truth.

| Roof Crossbar Overview | RealSense D435i atop Velodyne VLP-16 | Top View with CUAV C-RTK 2HP |
| :---: | :---: | :---: |
| ![Roof Crossbar](assets/rig_v2_roof_crossbar.jpg) | ![RealSense + Velodyne](assets/rig_v2_realsense_velodyne.jpg) | ![Top RTK](assets/rig_v2_top_rtk.jpg) |

- **Camera:** Intel RealSense D435i mounted directly **atop the Velodyne VLP-16** on an aluminum crossbar (`640×480` @ **15.0 Hz**, `rgb8` + `16UC1` depth + aligned depth, internal accel ~101 Hz & gyro ~200 Hz, plus internal `/tf_static` tree).
- **3D Roof LiDAR:** Velodyne VLP-16 (16-channel, ~9.9 Hz, frame `velodyne`).
- **RTK-GNSS (Ground Truth):** CUAV C-RTK 2HP dual-antenna RTK module mounted directly behind the RealSense on top of the Velodyne, with dual helical antennas at opposite ends of the aluminum crossbar (`antenna_offset = [0.0, -0.775, 0.0]` m). Publishes `/gnss/fix` (10 Hz), `/gnss/heading` (10 Hz), `/gnss/odometry/base_link` (10 Hz), and `/tf` (`gnss_origin → gnss_antenna` & `gnss_base_link` at 20 Hz).

---

## Verified Sensor Rates & Intrinsics Summary

| Modality | ROS 2 Topic | Message Type | Verified Rate | Resolution / Dimensions | Frame ID | Sessions |
| :--- | :--- | :--- | :---: | :--- | :--- | :---: |
| RGB Image | `/camera/color/image_raw` | `sensor_msgs/msg/Image` | 15.0 Hz | `640×480` (`rgb8`) | `camera_color_optical_frame` | All |
| Aligned Depth | `/camera/aligned_depth_to_color/image_raw` | `sensor_msgs/msg/Image` | 15.0 Hz | `640×480` (`16UC1`, mm) | `camera_color_optical_frame` | All |
| Raw Depth | `/camera/depth/image_rect_raw` | `sensor_msgs/msg/Image` | 15.0 Hz | `640×480` (`16UC1`, mm) | `camera_depth_optical_frame` | All |
| Camera Info | `/camera/{color,depth,aligned_depth_to_color}/camera_info` | `sensor_msgs/msg/CameraInfo` | 15.0 Hz | `plumb_bob`, `D=[0,0,0,0,0]` | Optical frames | All |
| Camera Accel | `/camera/accel/sample` | `sensor_msgs/msg/Imu` | ~101.3 Hz | 3-axis linear accel | `camera_accel_optical_frame` | All |
| Camera Gyro | `/camera/gyro/sample` | `sensor_msgs/msg/Imu` | ~200.2 Hz | 3-axis angular vel | `camera_gyro_optical_frame` | All |
| 3D LiDAR | `/velodyne_points` | `sensor_msgs/msg/PointCloud2` | ~9.9 Hz | ~21k–28k pts (`x,y,z,i,ring`) | `velodyne` | All |
| RTK-GNSS Fix | `/gnss/fix` | `sensor_msgs/msg/NavSatFix` | 10.0 Hz | Lat/Lon/Alt + 3×3 cov | `gnss_antenna` | `2026_01_14` |
| RTK Heading | `/gnss/heading` | `geometry_msgs/msg/QuaternionStamped` | 10.0 Hz | Dual-antenna attitude | `gnss_antenna` | `2026_01_14` |
| GNSS Odometry | `/gnss/odometry/base_link` | `nav_msgs/msg/Odometry` | 10.0 Hz | Local ENU pose | `gnss_origin → gnss_base_link` | `2026_01_14` |
| Dynamic / Static TF | `/tf`, `/tf_static` | `tf2_msgs/msg/TFMessage` | 20 Hz / latched | GNSS + D435i internal | `gnss_origin`, `camera_link` | `2026_01_14` |
| Base IMU | `/imu/data` | `sensor_msgs/msg/Imu` | 100.0 Hz | Orientation + gyro + accel | `imu_link` | `2025_09_14` |
| Front SICK LiDARs | `/frontLeft/cloud`, `/frontRight/cloud` | `sensor_msgs/msg/PointCloud2` | 15.0 Hz | 811 pts (`x,y,z,i`) | `front_{left,right}_cloud` | `2025_09_14` |
| Vehicle Speed / Steer | `/vehicle_speed`, `/currentSteerAngle` | `std_msgs/msg/Float64` | ~9.7 / 20.0 Hz | Scalar speed & steering | — | `2025_09_14` |

> **Note on Camera Frame Rate:** While the IEEE DISCOVER companion paper mentions 30 FPS nominal RealSense capability, direct timestamp verification across all five ROS 2 bags confirms an exact recorded frame rate of **15.0 Hz** (`median Δt = 66.7 ms`). Both raw depth (`/camera/depth/image_rect_raw`) and color-aligned depth (`/camera/aligned_depth_to_color/image_raw`) from the Intel RealSense D435i are preserved natively alongside the Velodyne VLP-16 point clouds.
