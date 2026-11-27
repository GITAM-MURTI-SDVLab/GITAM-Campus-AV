#!/usr/bin/env python3
"""Upload staged gitam-campus-dataset artifacts to a Hugging Face Organization dataset repo.

Defaults to --dry-run so nothing is uploaded until you explicitly pass --execute and --repo.
"""

from __future__ import annotations

import argparse
from pathlib import Path


def main() -> None:
    ap = argparse.ArgumentParser(description="Upload staged gitam-campus-dataset to Hugging Face.")
    ap.add_argument("--staging", type=Path, default=Path("data_staging"))
    ap.add_argument("--repo", required=True, help="Target HF dataset repo ID, e.g. <ORG>/gitam-campus-dataset")
    ap.add_argument("--private", action="store_true", help="Create repo as private")
    ap.add_argument("--execute", action="store_true", help="Actually upload (omit for dry-run summary)")
    args = ap.parse_args()

    if not args.staging.exists():
        raise SystemExit(f"Staging directory not found: {args.staging}")

    files = [p for p in args.staging.rglob("*") if p.is_file()]
    total_bytes = sum(p.stat().st_size for p in files)
    print(f"[publish_hf] Target repo : https://huggingface.co/datasets/{args.repo}")
    print(f"[publish_hf] Staging dir : {args.staging.resolve()}")
    print(f"[publish_hf] File count  : {len(files):,}")
    print(f"[publish_hf] Total size  : {total_bytes / 1e9:.2f} GB")

    if not args.execute:
        print("[publish_hf] DRY RUN ONLY. Pass --execute to create/upload to Hugging Face.")
        return

    try:
        from huggingface_hub import HfApi
    except ImportError as exc:
        raise SystemExit("Install huggingface_hub first: pip install huggingface_hub") from exc

    api = HfApi()
    api.create_repo(repo_id=args.repo, repo_type="dataset", private=args.private, exist_ok=True)
    api.upload_large_folder(
        repo_id=args.repo,
        repo_type="dataset",
        folder_path=str(args.staging),
    )
    print(f"[publish_hf] Upload complete -> https://huggingface.co/datasets/{args.repo}")


if __name__ == "__main__":
    main()
