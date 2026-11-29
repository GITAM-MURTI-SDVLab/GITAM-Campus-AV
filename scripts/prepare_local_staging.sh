#!/usr/bin/env bash
set -euo pipefail

# End-to-end local staging script for GITAM-Campus-AV:
# Extracts standard drive folders, packs extracted.tar for Hugging Face, and
# repacks zstd-compressed ROS 2 MCAP bags for all 5 canonical drives into data_staging/.

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STAGING="${REPO_ROOT}/data_staging"
DOWNLOADS="${1:-/home/thippeswamy/Downloads}"

set +u
source /opt/ros/jazzy/setup.bash
set -u
export PYTHONPATH="${REPO_ROOT}/python:${PYTHONPATH:-}"

mkdir -p "${STAGING}/2025_09_14/calib" "${STAGING}/2026_01_14/calib"
cp -r "${REPO_ROOT}/calibration/2025_09_14/"* "${STAGING}/2025_09_14/calib/"
cp -r "${REPO_ROOT}/calibration/2026_01_14/"* "${STAGING}/2026_01_14/calib/"
cp "${REPO_ROOT}/manifest.json" "${STAGING}/manifest.json"

declare -a JOBS=(
  "2025_09_14|2025_09_14_drive_0001_campus_short|campus_raw|rig_v1_alt_cam||small_simple_data_1|${DOWNLOADS}/small_simple_data_1-004.db3"
  "2026_01_14|2026_01_14_drive_0003_port_calib|calibration|rig_v2_roof_colocated||Buggy3_sb_port_calib|${DOWNLOADS}/Buggy3_sb_port_calib-001.db3"
  "2026_01_14|2026_01_14_drive_0001_sb_circles|odometry|rig_v2_roof_colocated|Seq-G00|Buggy1_sb_circles|${DOWNLOADS}/Buggy1_sb_circles-002.db3"
  "2026_01_14|2026_01_14_drive_0002_main_gate_loop|odometry|rig_v2_roof_colocated|Seq-G01|Buggy2_sb_main_gate_circle|${DOWNLOADS}/Buggy2_sb_main_gate_circle-003.db3"
  "2025_09_14|2025_09_14_drive_0002_campus_long|campus_raw|rig_v1_alt_cam||big_ros_files|${DOWNLOADS}/big_ros_files.db3"
)

for job in "${JOBS[@]}"; do
  IFS='|' read -r session drive_id category rig paper_id legacy db3 <<< "${job}"
  echo "================================================================"
  echo "[STAGING] ${session}/${drive_id} <- $(basename "${db3}")"
  out_base="${STAGING}/${session}/${drive_id}"

  if [[ ! -f "${out_base}/extracted/metadata.json" ]]; then
    extra=()
    [[ -n "${paper_id}" ]] && extra+=(--paper-id "${paper_id}")
    python3 -m gitam_campus.extract_drive \
      --db3 "${db3}" \
      --out "${out_base}/extracted" \
      --drive-id "${drive_id}" \
      --session "${session}" \
      --category "${category}" \
      --rig-version "${rig}" \
      --legacy-name "${legacy}" \
      "${extra[@]}"
  else
    echo "  -> extracted/ already exists, skipping."
  fi

  if [[ ! -f "${out_base}/extracted.tar" ]]; then
    echo "  -> packing extracted.tar ..."
    tar -cf "${out_base}/extracted.tar" -C "${out_base}" extracted
  fi

  if [[ ! -f "${out_base}/ros2_mcap/metadata.yaml" ]]; then
    python3 -m gitam_campus.repack_mcap \
      --db3 "${db3}" \
      --out "${out_base}/ros2_mcap"
  else
    echo "  -> ros2_mcap/ already exists, skipping."
  fi
done

echo "=== Verifying staged dataset ==="
python3 -m gitam_campus.verify_dataset --root "${STAGING}"

echo "=== Computing SHA-256 checksums for MCAP, tarballs, and metadata ==="
(cd "${STAGING}" && find . -type f \( -name '*.mcap' -o -name 'extracted.tar' -o -name 'metadata.yaml' -o -name 'manifest.json' \) | sort | xargs sha256sum > checksums.sha256)
echo "Done! Staged dataset ready at ${STAGING}"
