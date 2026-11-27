# Contributing New Sessions & Subcategories

`gitam-campus-dataset` is designed for continuous multi-year expansion by GITAM University researchers and students.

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
   python3 -m gitam_dataset.verify_dataset --bag <path/to/bag> --out qa_report.json
   python3 -m gitam_dataset.extract_kitti --bag <path/to/bag> --out data_staging/2026_08_20/<drive_id>/extracted
   python3 -m gitam_dataset.repack_mcap --bag <path/to/bag> --out data_staging/2026_08_20/<drive_id>/ros2_mcap
   ```
4. **Register the new drives in `manifest.json`** with their virtual `category` (e.g., `"odometry"`, `"calibration"`, `"campus_raw"`, `"detection"`, `"night"`, `"segmentation"`), `tasks`, `scene_tags`, and `rig_version`.
5. **Verify locally** with the C11 explorer (`./c_api/build/gitam-api list data_staging`) and Python loader before pushing the metadata PR to GitHub and uploading artifacts to Hugging Face.
