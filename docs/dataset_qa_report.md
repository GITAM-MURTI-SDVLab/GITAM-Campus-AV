# Dataset Quality Assurance & Verification Report

This report documents the automated verification performed across all 5 unique ROS 2 `.db3` recordings prior to standard folder extraction and zstd-MCAP repackaging.

> **Duplicate Check:** In the raw recordings, `Buggy3_sb_port_calib-001.db3` and `Buggy3_sb_port_calib.db3` (both 11.77 GB) were confirmed identical via size and SHA-256 head/tail signatures (`d47591291e834348`). Only the single canonical copy is included.

---

## 1. High-Level Integrity Summary

| Drive ID | Session | Category | Duration (s) | Raw `.db3` Size | Total Messages | Non-Monotonic Timestamps | Dropped Camera / LiDAR / GNSS | Status |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `2025_09_14_drive_0001_campus_short` | `2025_09_14` | `campus_raw` | 42.122 | 5.43 GB | 24,237 | **0** | **0 / 0 / N/A** | PASS |
| `2025_09_14_drive_0002_campus_long` | `2025_09_14` | `campus_raw` | 780.515 | 101.61 GB | 449,554 | **0** | **0 / 0 / N/A** | PASS |
| `2026_01_14_drive_0001_sb_circles` | `2026_01_14` | `odometry` | 229.963 | 30.34 GB | 107,233 | **0** | **0 / 0 / 0** | PASS |
| `2026_01_14_drive_0002_main_gate_loop` | `2026_01_14` | `odometry` | 381.563 | 50.18 GB | 177,937 | **0** | **0 / 0 / 0** | PASS |
| `2026_01_14_drive_0003_port_calib` | `2026_01_14` | `calibration` | 89.534 | 11.77 GB | 41,756 | **0** | **0 / 0 / 0** | PASS |

---

## 2. RTK-GNSS Ground Truth Precision (`2026_01_14` Session)

All three `2026_01_14` drives logged continuous 10.0 Hz CUAV C-RTK 2HP fixes (`NavSatFix.status.status == 0` across 100% of samples) with centimeter-level reported horizontal standard deviations ($\sigma_x = \sqrt{\text{cov}_{xx}}$, $\sigma_y = \sqrt{\text{cov}_{yy}}$):

| Drive ID | GNSS Samples | Path Length (m) | Start→End Dist (m) | Median $\sigma_x$ (cm) | Median $\sigma_y$ (cm) | Median $\sigma_z$ (cm) | Max $\sigma_{xy}$ (cm) | Altitude Range (m) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `2026_01_14_drive_0001_sb_circles` (`Seq-G00`) | 2,300 | 452.67 | 26.21 | **1.35** | **1.55** | 3.94 | 7.17 | 916.68 – 918.19 |
| `2026_01_14_drive_0002_main_gate_loop` (`Seq-G01`) | 3,815 | 819.26 | 34.41 | **0.94** | **1.29** | 3.43 | 10.99 | 916.66 – 919.99 |
| `2026_01_14_drive_0003_port_calib` | 896 | 42.26 | 40.03 | **1.94** | **2.61** | 8.45 | 7.26 | 917.63 – 918.39 |

![Verified RTK-GNSS Ground-Truth Trajectories (2026_01_14)](assets/gt_trajectories_2026_01_14.png)

---

## 3. Vehicle CAN Telemetry & IMU Health (`2025_09_14` Session)

| Drive ID | Speed Range (m/s) | Mean Speed (m/s) | Steer Angle Range (°) | Base IMU Rate (Hz) | Camera Gyro / Accel Notes |
| :--- | :---: | :---: | :---: | :---: | :--- |
| `2025_09_14_drive_0001_campus_short` | 0.468 – 6.192 | 4.058 | -28.1 – +20.4 | 100.01 (max gap 33.4 ms) | USB burst jitter up to 43.3 ms on D435i gyro |
| `2025_09_14_drive_0002_campus_long` | 0.000 – 6.300 | 3.116 | -30.2 – +31.3 | 100.00 (max gap 39.0 ms) | USB burst jitter up to 47.9 ms on D435i gyro |

---

## 4. Packaged Archive Verification

All five unique recordings were extracted to standard structured folders (archived as `extracted.tar` for Hugging Face distribution) and repackaged to zstd-compressed ROS 2 Jazzy MCAP bags, then verified via `gitam-campus-verify`, `ros2 bag info`, `c_api/tests/test_c_api.sh`, and `python/tests/test_sdk.py` (`all_ok: true`):

| Drive ID | Raw `.db3` | Repacked `ros2_mcap/` | Extracted `extracted/` | Combined Staged |
| :--- | :---: | :---: | :---: | :---: |
| `2026_01_14_drive_0001_sb_circles` (`Seq-G00`) | 30.34 GB | 4.29 GB | 3.16 GB | 7.45 GB |
| `2026_01_14_drive_0002_main_gate_loop` (`Seq-G01`) | 50.18 GB | 6.78 GB | 5.08 GB | 11.86 GB |
| `2026_01_14_drive_0003_port_calib` | 11.77 GB | 1.73 GB | 1.22 GB | 2.95 GB |
| `2025_09_14_drive_0001_campus_short` | 5.43 GB | 0.73 GB | 0.58 GB | 1.31 GB |
| `2025_09_14_drive_0002_campus_long` | 101.61 GB | 13.70 GB | 10.76 GB | 24.46 GB |
| **Total (All 5 Drives)** | **199.34 GB** | **27.23 GB** | **20.79 GB** | **48.02 GB** |

Exact SHA-256 checksums are recorded in `checksums.sha256` and sizes are indexed in `manifest.json`.
