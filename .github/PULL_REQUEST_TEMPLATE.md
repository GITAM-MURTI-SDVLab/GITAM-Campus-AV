## Summary
<!-- Briefly describe what this PR changes (e.g., new session metadata, calibration update, C11 API improvement, bug fix). -->

## Type of Change
- [ ] New recording session / category metadata (`manifest.json` + `calibration/`)
- [ ] C11 API / Explorer (`c_api/`)
- [ ] Python SDK / Evaluation (`python/`)
- [ ] ROS 2 Launchers / Visualization (`ros2/`)
- [ ] Documentation / QA Report (`docs/`, `README.md`)

## Checklist
- [ ] No large binary files (`.db3`, `.mcap`, `.tar`, raw images/point clouds) are committed to GitHub — dataset payloads belong in a Pull Request on [SDVLab/GITAM-Campus-AV](https://huggingface.co/datasets/SDVLab/GITAM-Campus-AV).
- [ ] Pure C11 `gitam-campus-api` builds cleanly with `-Wall -Wextra -Werror`.
- [ ] Python SDK tests (`python3 python/tests/test_sdk.py`) pass.
- [ ] `manifest.json` and any new `calibration/*.yaml` files are valid and documented.
- [ ] At least one maintainer / reviewer has been requested to review this PR.
