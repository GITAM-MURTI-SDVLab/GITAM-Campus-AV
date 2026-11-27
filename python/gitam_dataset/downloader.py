"""Selective Hugging Face dataset downloader for gitam-campus-dataset."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import List, Optional


def download_dataset(
    repo_id: str,
    out_dir: Path,
    category: Optional[str] = None,
    session: Optional[str] = None,
    drive_id: Optional[str] = None,
    fmt: str = "extracted",
    token: Optional[str] = None,
) -> Path:
    try:
        from huggingface_hub import hf_hub_download, snapshot_download
    except ImportError as exc:
        raise SystemExit("Install huggingface_hub: pip install 'gitam-dataset[download]'") from exc

    out_dir.mkdir(parents=True, exist_ok=True)
    manifest_local = Path(
        hf_hub_download(repo_id=repo_id, repo_type="dataset", filename="manifest.json", local_dir=str(out_dir), token=token)
    )
    manifest = json.loads(manifest_local.read_text())

    patterns: List[str] = ["README.md", "manifest.json", "checksums.sha256", "*/calib/**"]
    matched = 0
    for d in manifest.get("drives", []):
        if drive_id and d["drive_id"] != drive_id:
            continue
        if category and d.get("category") != category:
            continue
        if session and d.get("session") != session:
            continue
        matched += 1
        ses = d["session"]
        did = d["drive_id"]
        if fmt in ("extracted", "both"):
            patterns.append(f"{ses}/{did}/extracted/**")
        if fmt in ("ros2_mcap", "both"):
            patterns.append(f"{ses}/{did}/ros2_mcap/**")

    if matched == 0:
        raise SystemExit(f"No drives matched filter (category={category}, session={session}, drive_id={drive_id}).")

    print(f"[gitam-download] Downloading {matched} drive(s) ({fmt}) from {repo_id} -> {out_dir}")
    snapshot_download(
        repo_id=repo_id,
        repo_type="dataset",
        local_dir=str(out_dir),
        allow_patterns=patterns,
        token=token,
    )
    return out_dir


def main() -> None:
    ap = argparse.ArgumentParser(description="Download gitam-campus-dataset drives selectively from Hugging Face.")
    ap.add_argument("--repo", required=True, help="Hugging Face dataset repo ID, e.g. <ORG>/gitam-campus-dataset")
    ap.add_argument("--out", type=Path, default=Path("./data"))
    ap.add_argument("--category", choices=["odometry", "calibration", "campus_raw"], default=None)
    ap.add_argument("--session", default=None, help="Session date YYYY_MM_DD")
    ap.add_argument("--drive-id", default=None)
    ap.add_argument("--format", choices=["extracted", "ros2_mcap", "both"], default="extracted")
    ap.add_argument("--token", default=None)
    args = ap.parse_args()
    download_dataset(args.repo, args.out, args.category, args.session, args.drive_id, args.format, args.token)


if __name__ == "__main__":
    main()
