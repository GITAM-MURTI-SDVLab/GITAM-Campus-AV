# Contributing New Sessions & Categories

`GITAM-Campus-AV` is designed for continuous multi-year expansion by GITAM University MURTI-SDV Lab researchers and students.

## Adding a New Collection Date (e.g., `2026_08_20` for Detection or Night Driving)
1. **Create the date session calibration folder** in the repository:
   ```text
   calibration/2026_08_20/
   ├── camera_intrinsics.yaml
   ├── extrinsics.yaml        # Document exact sensor rig version & calibration method
   └── README.md
   ```
2. **Name each drive consistently** using `<YYYY_MM_DD>_drive_<NNNN>_<short_slug>`:
   - Example: `2026_08_20_drive_0001_campus_night`
   - Example: `2026_08_20_drive_0002_pedestrian_crossing`
3. **Run the automated verification & packaging pipeline**:
   ```bash
   python3 -m gitam_campus.extract_drive --db3 <path/to/bag.db3> --out data_staging/2026_08_20/<drive_id>/extracted \
       --drive-id <drive_id> --session 2026_08_20 --category <category> --rig-version <rig_vX>
   python3 -m gitam_campus.repack_mcap --db3 <path/to/bag.db3> --out data_staging/2026_08_20/<drive_id>/ros2_mcap
   tar -cf data_staging/2026_08_20/<drive_id>/extracted.tar -C data_staging/2026_08_20/<drive_id> extracted
   python3 -m gitam_campus.verify_dataset --root data_staging
   ```
4. **Register the new drives in `manifest.json`** with their category tag (e.g., `"odometry"`, `"calibration"`, `"campus_raw"`, `"detection"`, `"night"`, `"segmentation"`), `tasks`, `scene_tags`, and `rig_version`.
5. **Verify locally** with the C11 explorer (`./c_api/build/gitam-campus-api list data_staging`) and Python loader before opening a PR on [`GITAM-MURTI-SDVLab/GITAM-Campus-AV`](https://github.com/GITAM-MURTI-SDVLab/GITAM-Campus-AV) and uploading payloads to [`SDVLab/GITAM-Campus-AV`](https://huggingface.co/datasets/SDVLab/GITAM-Campus-AV).
