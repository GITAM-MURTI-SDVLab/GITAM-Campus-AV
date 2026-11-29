"""Automated verification and QA audit utility for staged GITAM-Campus-AV drives."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
from typing import Dict, List


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fp:
        for chunk in iter(lambda: fp.read(4 * 1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_extracted_drive(ext_dir: Path) -> Dict[str, object]:
    errors: List[str] = []
    meta_p = ext_dir / "metadata.json"
    if not meta_p.exists():
        errors.append("missing metadata.json")
        return {"ok": False, "errors": errors}

    meta = json.loads(meta_p.read_text())
    rgb_n = len(list((ext_dir / "image_rgb").glob("*.png"))) if (ext_dir / "image_rgb").exists() else 0
    dep_n = len(list((ext_dir / "image_depth").glob("*.png"))) if (ext_dir / "image_depth").exists() else 0
    dep_raw_n = len(list((ext_dir / "image_depth_raw").glob("*.png"))) if (ext_dir / "image_depth_raw").exists() else 0
    velo_n = len(list((ext_dir / "velodyne").glob("*.bin"))) if (ext_dir / "velodyne").exists() else 0

    if rgb_n == 0:
        errors.append("no RGB PNG frames")
    if rgb_n != dep_n:
        errors.append(f"rgb ({rgb_n}) != aligned depth ({dep_n})")
    if dep_raw_n == 0:
        errors.append("no raw depth PNG frames")
    if velo_n == 0:
        errors.append("no velodyne .bin scans")

    for req in ("times.txt", "timestamps_ns.csv", "calib.txt", "calib.yaml"):
        if not (ext_dir / req).exists():
            errors.append(f"missing {req}")

    if meta.get("has_gnss_gt"):
        for req in ("ground_truth/poses_se3.txt", "ground_truth/poses_enu.txt", "ground_truth/gnss_fix.csv"):
            if not (ext_dir / req).exists():
                errors.append(f"missing {req}")
        se3_p = ext_dir / "ground_truth" / "poses_se3.txt"
        if se3_p.exists():
            pose_lines = sum(1 for _ in se3_p.open())
            if pose_lines != rgb_n:
                errors.append(f"poses_se3 lines ({pose_lines}) != rgb frames ({rgb_n})")

    return {
        "drive_id": meta.get("drive_id", ext_dir.parent.name),
        "ok": len(errors) == 0,
        "rgb": rgb_n,
        "depth": dep_n,
        "depth_raw": dep_raw_n,
        "velodyne": velo_n,
        "has_gnss_gt": bool(meta.get("has_gnss_gt")),
        "errors": errors,
    }


def verify_staging_root(staging_root: Path) -> Dict[str, object]:
    results = []
    for session_dir in sorted(staging_root.iterdir()):
        if not session_dir.is_dir() or len(session_dir.name) != 10 or session_dir.name[4] != "_":
            continue
        for drive_dir in sorted(session_dir.iterdir()):
            if not drive_dir.is_dir() or drive_dir.name == "calib":
                continue
            ext_dir = drive_dir / "extracted"
            mcap_dir = drive_dir / "ros2_mcap"
            tar_p = drive_dir / "extracted.tar"
            entry: Dict[str, object] = {"session": session_dir.name, "drive_id": drive_dir.name}
            if ext_dir.exists():
                entry["extracted"] = verify_extracted_drive(ext_dir)
            if tar_p.exists():
                entry["extracted_tar"] = {"ok": tar_p.stat().st_size > 0, "bytes": tar_p.stat().st_size}
            if mcap_dir.exists():
                mcaps = list(mcap_dir.glob("*.mcap"))
                entry["ros2_mcap"] = {
                    "ok": len(mcaps) > 0 and (mcap_dir / "metadata.yaml").exists(),
                    "files": [m.name for m in mcaps],
                    "bytes": sum(m.stat().st_size for m in mcaps),
                }
            results.append(entry)
    all_ok = all(
        r.get("extracted", {}).get("ok", True)
        and r.get("extracted_tar", {}).get("ok", True)
        and r.get("ros2_mcap", {}).get("ok", True)
        for r in results
    )
    return {"all_ok": all_ok, "drives": results}


def main() -> None:
    ap = argparse.ArgumentParser(description="Verify staged GITAM-Campus-AV drives.")
    ap.add_argument("--root", required=True, type=Path)
    args = ap.parse_args()
    rep = verify_staging_root(args.root)
    print(json.dumps(rep, indent=2))
    if not rep["all_ok"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
