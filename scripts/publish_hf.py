#!/usr/bin/env python3
"""Upload staged GITAM-Campus-AV artifacts to Hugging Face (SDVLab/GITAM-Campus-AV).

Uploads extracted.tar archives + ros2_mcap/ bags + calib/ + manifest.json + checksums.sha256
(ignoring loose extracted/ directories so Hugging Face receives ~28 clean files instead of 108k).
Defaults to --dry-run until you pass --execute.
"""

from __future__ import annotations

import argparse
from pathlib import Path

DEFAULT_REPO = "SDVLab/GITAM-Campus-AV"


def _is_loose_extracted(rel_parts: tuple[str, ...]) -> bool:
    return "extracted" in rel_parts


def main() -> None:
    ap = argparse.ArgumentParser(description="Upload staged GITAM-Campus-AV dataset to Hugging Face.")
    ap.add_argument("--staging", type=Path, default=Path("data_staging"))
    ap.add_argument("--repo", default=DEFAULT_REPO, help=f"Target HF dataset repo ID (default: {DEFAULT_REPO})")
    ap.add_argument("--private", action="store_true", help="Create repo as private")
    ap.add_argument("--create-pr", action="store_true", help="Open a Hugging Face Pull Request instead of committing directly to main")
    ap.add_argument("--execute", action="store_true", help="Actually upload (omit for dry-run summary)")
    args = ap.parse_args()

    if not args.staging.exists():
        raise SystemExit(f"Staging directory not found: {args.staging}")

    files = [
        p for p in sorted(args.staging.rglob("*"))
        if p.is_file() and not _is_loose_extracted(p.relative_to(args.staging).parts)
    ]
    total_bytes = sum(p.stat().st_size for p in files)
    print(f"[publish_hf] Target repo : https://huggingface.co/datasets/{args.repo}")
    print(f"[publish_hf] Staging dir : {args.staging.resolve()}")
    print(f"[publish_hf] Upload mode : packed extracted.tar + ros2_mcap/ (loose extracted/ ignored)")
    print(f"[publish_hf] File count  : {len(files):,}")
    print(f"[publish_hf] Total size  : {total_bytes / 1e9:.2f} GB")
    for p in files:
        print(f"  - {p.relative_to(args.staging)} ({p.stat().st_size / 1e6:.2f} MB)")

    if not args.execute:
        print("[publish_hf] DRY RUN ONLY. Pass --execute to create/upload to Hugging Face.")
        return

    try:
        from huggingface_hub import HfApi
    except ImportError as exc:
        raise SystemExit("Install huggingface_hub first (e.g. uv tool install huggingface_hub)") from exc

    api = HfApi()
    api.create_repo(repo_id=args.repo, repo_type="dataset", private=args.private, exist_ok=True)
    if args.create_pr:
        api.upload_folder(
            repo_id=args.repo,
            repo_type="dataset",
            folder_path=str(args.staging),
            ignore_patterns=["**/extracted/**", "**/extracted"],
            create_pr=True,
            commit_message="Upload staged GITAM-Campus-AV dataset update via PR",
        )
    else:
        api.upload_large_folder(
            repo_id=args.repo,
            repo_type="dataset",
            folder_path=str(args.staging),
            ignore_patterns=["**/extracted/**", "**/extracted"],
        )
    print(f"[publish_hf] Upload complete -> https://huggingface.co/datasets/{args.repo}")


if __name__ == "__main__":
    main()
