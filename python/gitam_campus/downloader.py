"""Selective Hugging Face dataset downloader for SDVLab/GITAM-Campus-AV (with auto tar extraction)."""

from __future__ import annotations

import argparse
import json
import tarfile
from pathlib import Path
from typing import List, Optional

DEFAULT_HF_REPO = "SDVLab/GITAM-Campus-AV"


def download_dataset(
    repo_id: str = DEFAULT_HF_REPO,
    out_dir: Path = Path("./data"),
    category: Optional[str] = None,
    session: Optional[str] = None,
    drive_id: Optional[str] = None,
    fmt: str = "extracted",
    auto_extract: bool = True,
    keep_tar: bool = False,
    token: Optional[str] = None,
) -> Path:
    try:
        from huggingface_hub import hf_hub_download, snapshot_download
    except ImportError as exc:
        raise SystemExit("Install huggingface_hub: pip install 'gitam-campus[download]'") from exc

    out_dir.mkdir(parents=True, exist_ok=True)
    manifest_local = Path(
        hf_hub_download(repo_id=repo_id, repo_type="dataset", filename="manifest.json", local_dir=str(out_dir), token=token)
    )
    manifest = json.loads(manifest_local.read_text())

    patterns: List[str] = ["README.md", "manifest.json", "checksums.sha256", "*/calib/**"]
    selected_drives = []
    for d in manifest.get("drives", []):
        if drive_id and d["drive_id"] != drive_id:
            continue
        if category and d.get("category") != category:
            continue
        if session and d.get("session") != session:
            continue
        selected_drives.append(d)
        ses = d["session"]
        did = d["drive_id"]
        if fmt in ("extracted", "both"):
            patterns.append(f"{ses}/{did}/extracted.tar")
        if fmt in ("ros2_mcap", "both"):
            patterns.append(f"{ses}/{did}/ros2_mcap/**")

    if not selected_drives:
        raise SystemExit(f"No drives matched filter (category={category}, session={session}, drive_id={drive_id}).")

    print(f"[gitam-campus-download] Downloading {len(selected_drives)} drive(s) ({fmt}) from {repo_id} -> {out_dir}")
    snapshot_download(
        repo_id=repo_id,
        repo_type="dataset",
        local_dir=str(out_dir),
        allow_patterns=patterns,
        token=token,
    )

    if auto_extract and fmt in ("extracted", "both"):
        for d in selected_drives:
            drive_dir = out_dir / d["session"] / d["drive_id"]
            tar_p = drive_dir / "extracted.tar"
            if tar_p.exists():
                print(f"[gitam-campus-download] Extracting {tar_p} ...")
                with tarfile.open(tar_p, "r") as tf:
                    tf.extractall(path=drive_dir, filter="data")
                if not keep_tar:
                    tar_p.unlink()

    return out_dir


def main() -> None:
    ap = argparse.ArgumentParser(description="Download GITAM-Campus-AV drives selectively from Hugging Face (SDVLab/GITAM-Campus-AV).")
    ap.add_argument("--repo", default=DEFAULT_HF_REPO, help=f"Hugging Face dataset repo ID (default: {DEFAULT_HF_REPO})")
    ap.add_argument("--out", type=Path, default=Path("./data"))
    ap.add_argument("--category", choices=["odometry", "calibration", "campus_raw"], default=None)
    ap.add_argument("--session", default=None, help="Session date YYYY_MM_DD")
    ap.add_argument("--drive-id", default=None)
    ap.add_argument("--format", choices=["extracted", "ros2_mcap", "both"], default="extracted")
    ap.add_argument("--no-extract", action="store_true", help="Keep extracted.tar without unpacking")
    ap.add_argument("--keep-tar", action="store_true", help="Keep extracted.tar after unpacking")
    ap.add_argument("--token", default=None)
    args = ap.parse_args()
    download_dataset(
        args.repo, args.out, args.category, args.session, args.drive_id,
        args.format, auto_extract=not args.no_extract, keep_tar=args.keep_tar, token=args.token,
    )


if __name__ == "__main__":
    main()
