# Contributing to `GITAM-Campus-AV`

We welcome contributions from both **GITAM University MURTI-SDV Lab internal members** and **external researchers / community contributors**.

## Pull-Request-Only Governance Policy

### GitHub (`GITAM-MURTI-SDVLab/GITAM-Campus-AV`)
- **Direct commits to `main` are disabled** for everyone (including internal members and administrators).
- All changes must be submitted via a **Pull Request** targeting `main` from a feature branch (internal members) or a fork (external contributors).
- Every Pull Request must satisfy:
  1. **At least 1 approving review** from a repository maintainer / Code Owner (`.github/CODEOWNERS`).
  2. **Passing CI checks** (`Build C11 API & Verify Python SDK`).
  3. **All review conversations resolved** before merging.
  4. Stale approvals are automatically dismissed when new commits are pushed.

### Hugging Face Dataset (`SDVLab/GITAM-Campus-AV`)
- All dataset updates (new drives, recalibrated poses, updated metadata) should be submitted via **Hugging Face Pull Requests** (`--create-pr`) so a maintainer can review checksums and formatting before merging into `main`:
  ```bash
  hf upload SDVLab/GITAM-Campus-AV <local_path> <remote_path> \
    --repo-type dataset --create-pr \
    --commit-message "Add new session drive"
  ```
- **Org member roles (`SDVLab`):** Assign internal contributors the **`Contributor`** role on Hugging Face so they open Pull Requests that **Admin / Write** reviewers inspect and merge; external community members automatically submit Pull Requests without direct write access.

## Adding a New Campus Session or Category
See [docs/contributing_new_sessions.md](docs/contributing_new_sessions.md) for the complete extraction, zstd-MCAP repacking, `extracted.tar` packaging, verification, and `manifest.json` registration workflow.
