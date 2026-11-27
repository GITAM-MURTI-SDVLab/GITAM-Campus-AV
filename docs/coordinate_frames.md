# Coordinate Frames & Trajectory Alignment Conventions

## 1. Sensor & Ground-Truth Coordinate Frames

| Frame | Convention | Axis Definition | Notes |
| :--- | :--- | :--- | :--- |
| `camera_color_optical_frame` | OpenCV / KITTI Optical | `+X` right, `+Y` down, `+Z` forward | Standard monocular / RGB-D VO frame |
| `velodyne` | ROS REP-103 (sensor-local) | `+X` sensor forward, `+Y` left, `+Z` up | Tilted by `roll=-1.07°, pitch=-14.30°, yaw=-156.18°` relative to ground/travel on Rig v2 |
| `gnss_origin` | Local ENU (East-North-Up) | `+X` East, `+Y` North, `+Z` Up | Local Cartesian frame centered at `baselink_origin` in `gnss_origins/*.yaml` |
| `gnss_base_link` | Vehicle body at GNSS origin | Moves in `gnss_origin`; includes initial heading yaw | Published on `/gnss/odometry/base_link` at 10 Hz |
| `poses_kitti.txt` | KITTI Camera Frame (`3×4` row-major) | `+X` right, `+Y` down, `+Z` forward (origin at frame 0) | Derived from `/gnss/odometry/base_link` transformed to start at identity origin `(0, 0, 0)` |
| `poses_tum.txt` | TUM Trajectory Format | `timestamp_s tx ty tz qx qy qz qw` | Exact ROS epoch timestamps (seconds) in `gnss_origin` ENU frame |

---

## 2. Ground-Truth Alignment Modes (`gitam_dataset.alignment`)

Because the GNSS receiver records absolute geographic yaw at startup and cross-sensor camera-to-GNSS extrinsics are not rigidly calibrated, comparing an estimated odometry trajectory against RTK-GNSS ground truth requires an explicit alignment convention. Three modes are supported in `python/gitam_dataset/alignment.py`:

1. **`start_point` (Rigid Origin-Only Alignment — No Scaling, Default for Metric Odometry):**
   - Translates and rotates the trajectory using only the **initial pose offset / starting segment heading** without modifying metric scale ($s = 1.0$).
   - Preserves true scale error and cumulative drift while removing the constant initial heading offset between sensor frame and global GNSS yaw.
2. **`se3` (6-DoF Umeyama / Orthogonal Procrustes — No Scaling):**
   - Optimal global rigid rotation $\mathbf{R} \in SO(3)$ and translation $\mathbf{t} \in \mathbb{R}^3$ ($s = 1.0$). Recommended for **LiDAR SLAM, RGB-D VO, and Visual-Inertial Odometry**.
3. **`sim3` (7-DoF Umeyama Similarity — With Scale):**
   - Optimal global $(\mathbf{R}, \mathbf{t}, s)$ similarity transform. Used in the companion IEEE DISCOVER paper for **Monocular VO** benchmarks (ORB-SLAM Mono, DPVO, Feature-based VO, Optical Flow VO) where monocular scale is unobservable.

### Standard Evaluation Metrics Implemented
- **ATE RMSE (m):** Global translational RMSE after alignment.
- **RPE Translation (m) & Rotation (°):** Frame-to-frame or distance-windowed relative pose error.
- **KITTI Relative Errors ($t_{\text{rel}}$ %, $r_{\text{rel}}$ °/100m):** Averaged over sub-trajectory lengths `{100, 200, ..., 800}` m (or available lengths for shorter sequences).
- **Endpoint Drift (% of path length):** Residual loop-closure/endpoint error normalized by total path length.
