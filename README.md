# `GITAM-Campus-AV`

**Multi-Sensor Autonomous Vehicle Dataset for Unstructured Campus Odometry, SLAM, and Perception**  
*GITAM University, Bengaluru — MURTI-SDV Lab*

[![GitHub](https://img.shields.io/badge/GitHub-GITAM--MURTI--SDVLab%2FGITAM--Campus--AV-181717.svg)](https://github.com/GITAM-MURTI-SDVLab/GITAM-Campus-AV)
[![Hugging Face](https://img.shields.io/badge/Hugging_Face-SDVLab%2FGITAM--Campus--AV-FFD21E.svg)](https://huggingface.co/datasets/SDVLab/GITAM-Campus-AV)
[![Code License: MIT](https://img.shields.io/badge/Code_License-MIT-blue.svg)](LICENSE)
[![Data License: CC-BY-4.0](https://img.shields.io/badge/Data_License-CC--BY--4.0-green.svg)](https://creativecommons.org/licenses/by/4.0/)
[![ROS 2 Jazzy](https://img.shields.io/badge/ROS_2-Jazzy_MCAP-22314E.svg)](docs/data_format.md)
[![C11 API](https://img.shields.io/badge/Explorer_API-Pure_C11-A8B9CC.svg)](c_api/)

![GITAM Autonomous Campus Buggy](docs/assets/buggy_overview.jpg)

---

## Overview

**`GITAM-Campus-AV`** is an open campus-scale autonomous ground vehicle dataset captured at **GITAM University, Bengaluru** using an electric Maini shuttle equipped with an **Intel RealSense D435i RGB-D + IMU**, **Velodyne VLP-16 3D LiDAR**, **CUAV C-RTK 2HP dual-antenna RTK-GNSS**, **front-bumper SICK LiDARs**, **base chassis IMU**, and **vehicle CAN speed/steering telemetry**.

The campus environment captures real-world unstructured autonomy challenges: narrow variable-width roads, sharp campus loops, dense vegetation occlusion, speed bumps, low-texture pavement, dynamic pedestrians, and lighting transitions.

### Date-Indexed Sessions & Category Tags

Recordings are organized at the dataset root by **collection session date** (`2025_09_14/`, `2026_01_14/`), binding each session folder directly to its physical hardware rig, while `manifest.json`, the C11 API, and the Python SDK provide category filtering (`odometry`, `calibration`, `campus_raw`, extensible to future `detection`, `night`, `segmentation` sessions):

| Session Date | Drive ID | Category | Paper ID | Legacy Name | Duration | Frames (15 Hz) | Path / Ground Truth | Rig & Sensors |
| :--- | :--- | :---: | :---: | :--- | :---: | :---: | :---: | :--- |
| `2026_01_14` | `2026_01_14_drive_0001_sb_circles` | `odometry` | `Seq-G00` (Easy) | `Buggy1_sb_circles` | 230.0 s | 3,447 | 452.7 m (RTK-GNSS, σ≈1.4 cm) | **Rig v2** (co-located roof): D435i RGB-D+IMU, VLP-16, C-RTK 2HP |
| `2026_01_14` | `2026_01_14_drive_0002_main_gate_loop` | `odometry` | `Seq-G01` (Hard) | `Buggy2_sb_main_gate_circle` | 381.6 s | 5,719 | 819.3 m (RTK-GNSS, σ≈1.1 cm) | **Rig v2** (co-located roof): D435i RGB-D+IMU, VLP-16, C-RTK 2HP |
| `2026_01_14` | `2026_01_14_drive_0003_port_calib` | `calibration` | — | `Buggy3_sb_port_calib` | 89.5 s | 1,341 | 42.3 m straight (RTK-GNSS) | **Rig v2** (co-located roof): Ground-plane & motion LiDAR calib |
| `2025_09_14` | `2025_09_14_drive_0001_campus_short` | `campus_raw` | — | `small_simple_data_1` | 42.1 s | 631 | Unlabeled (no GNSS) | **Rig v1** (alt camera mount): D435i, VLP-16, 2× SICK, Base IMU, Speed/Steer |
| `2025_09_14` | `2025_09_14_drive_0002_campus_long` | `campus_raw` | — | `big_ros_files` | 780.5 s | 11,698 | Unlabeled (no GNSS) | **Rig v1** (alt camera mount): D435i, VLP-16, 2× SICK, Base IMU, Speed/Steer |

![Verified RTK-GNSS Ground-Truth Trajectories (2026_01_14)](docs/assets/gt_trajectories_2026_01_14.png)

---

## Key Features & Tooling

- **Dual Verified Formats (hosted at [`SDVLab/GITAM-Campus-AV`](https://huggingface.co/datasets/SDVLab/GITAM-Campus-AV)):**
  1. **Standard Extracted Folders (`extracted.tar` → `extracted/`):** 8-bit RGB PNGs, 16-bit aligned & raw depth PNGs, float32 `[x, y, z, intensity]` `.bin` point clouds, CSV IMU/GNSS/CAN logs, and synchronized `poses_se3.txt` (row-major $3\times 4$ optical-frame matrices) + `poses_enu.txt` (timestamped local ENU quaternions).
  2. **zstd-Compressed ROS 2 MCAP Bags (`ros2_mcap/`):** Native ROS 2 Jazzy MCAP recordings containing all synchronized RGB, depth, camera info, IMU, LiDAR, GNSS, TF, and CAN topics.
- **Pure C11 Dataset Explorer & Export API (`c_api/`):** Zero-ROS-dependency C11 binary (`gitam-campus-api`) that reads extracted folders, `.db3`, and `.mcap` directly via `libsqlite3` + `libzstd`, providing both a CLI and an embedded HTTP JSON REST API + web browser viewer.
- **Python SDK (`python/`):** Selective Hugging Face downloader (`sdvlab` default with auto `.tar` extraction), NumPy/PyTorch-friendly loader (`gitam_campus`), ROS 2 `.db3` extractor, MCAP repacker, and trajectory alignment/evaluation suite (`start_point`, `se3`, `sim3`).
- **ROS 2 Jazzy Launchers (`ros2/`):** One-command MCAP playback + RViz2 visualization, plus a folder-to-ROS 2 live topic publisher.

---

## Quickstart

### 1. Build & Run the Pure C11 API / Web Viewer (Zero ROS Dependency)
```bash
cd c_api
cmake -B build && cmake --build build -j

# Browse sequences & categories from CLI
./build/gitam-campus-api list ../data_staging
./build/gitam-campus-api list ../data_staging --category odometry
./build/gitam-campus-api topics ../data_staging/2026_01_14/2026_01_14_drive_0001_sb_circles

# Export any topic slice to JSON or CSV
./build/gitam-campus-api export ../data_staging/2026_01_14/2026_01_14_drive_0001_sb_circles \
    --topic /gnss/odometry/base_link --format csv --limit 200 --out ./odom_export.csv

# Start the HTTP JSON REST API + built-in browser explorer
./build/gitam-campus-api serve ../data_staging --port 8080
# Open http://localhost:8080 or curl http://localhost:8080/api/sequences
```

### 2. Install Python SDK, Download & Load a Sequence
```bash
pip install -e "./python[download]"

# Download selectively by category, session, or drive from Hugging Face
gitam-campus-download --category odometry --format extracted --out ./data

# Inspect & evaluate in Python
python3 -c "
from gitam_campus import GitamCampusDataset
ds = GitamCampusDataset('./data')
print(ds.list_drives(category='odometry'))
drive = ds.load_drive('2026_01_14_drive_0001_sb_circles')
sample = drive[0]
print(sample.rgb.shape, sample.depth.shape, sample.velodyne.shape, sample.gt_pose)
"
```

### 3. Play a Sequence in ROS 2 Jazzy
```bash
source /opt/ros/jazzy/setup.bash
ros2 launch ros2/launch/play_sequence.launch.py \
    bag_path:=$(pwd)/data/2026_01_14/2026_01_14_drive_0001_sb_circles/ros2_mcap
```

---

## Reference Monocular VO Benchmarks (IEEE DISCOVER)

Evaluated on `Seq-G00` (`2026_01_14_drive_0001_sb_circles`) and `Seq-G01` (`2026_01_14_drive_0002_main_gate_loop`) on an NVIDIA Jetson Xavier NX under 7-DoF Umeyama alignment:

| Method | ATE (m) | RPE_T (m) | RPE_R (°) | t_rel (%) | r_rel (°/100m) | Drift (m) | FPS (Xavier NX) | RAM (MB) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **ORB-SLAM (Mono)** | **7.98** | **0.17** | 0.78 | 58.67 | 62.88 | **11.27** | 3.69 | 1,280 |
| **DPVO** | 38.60 | 0.18 | **0.55** | 43.07 | 43.51 | 35.47 | 1.84 | 2,653 |
| **Optical Flow VO** | 65.77 | 0.16 | 8.05 | **35.06** | **31.97** | 56.66 | 2.91 | **106** |
| **Feature-based VO** | 66.20 | 0.24 | 7.01 | 44.59 | 45.45 | 65.08 | 3.66 | 128 |
| **DF-VO** | *Failed* | — | — | — | — | — | — | — |

---

## Documentation Index
- [Sensor Suite & Vehicle Rig Specs](docs/sensor_suite.md)
- [Calibration, Plane/Motion Transforms & Known Limitations](docs/calibration_and_transforms.md)
- [Coordinate Frames & Alignment Protocols](docs/coordinate_frames.md)
- [Data Formats (Standard Extracted Folders & ROS 2 MCAP)](docs/data_format.md)
- [Dataset Verification & QA Report](docs/dataset_qa_report.md)
- [Contributing New Sessions & Categories](docs/contributing_new_sessions.md)

---

## Citation

If you use `GITAM-Campus-AV` in your work, please cite:

```bibtex
@inproceedings{kumar2026gitam_vo,
  title     = {Vision-Based Odometry: Comparative Analysis on Standard and Custom Datasets for Resource-Limited Vehicle Platforms},
  author    = {Kumar, N Sai Pranay and K S, Thippeswamy and Pagala, Prithvi Sekhar},
  booktitle = {IEEE DISCOVER},
  year      = {2026},
  note      = {GITAM-Campus-AV Dataset (MURTI-SDV Lab, GITAM University Bengaluru)}
}
```
