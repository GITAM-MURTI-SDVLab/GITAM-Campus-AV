"""Verification tests for gitam_dataset Python SDK, loader, and trajectory alignment."""

from __future__ import annotations

import math
from pathlib import Path
import sys

import numpy as np

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "python"))

from gitam_dataset import GitamDataset, evaluate_trajectory


def test_alignment_math() -> None:
    # Build synthetic ground-truth circular trajectory
    n = 120
    angles = np.linspace(0, 2 * math.pi, n)
    gt = np.repeat(np.eye(4)[None, :, :], n, axis=0)
    gt[:, 0, 3] = 30.0 * np.cos(angles)
    gt[:, 2, 3] = 30.0 * np.sin(angles)

    # Apply a known rigid rotation + translation (start-point yaw offset)
    theta = math.radians(37.0)
    T_off = np.eye(4)
    T_off[:3, :3] = [[math.cos(theta), 0, math.sin(theta)], [0, 1, 0], [-math.sin(theta), 0, math.cos(theta)]]
    T_off[:3, 3] = [12.5, -0.4, -8.2]
    est_rigid = np.einsum("ij,njk->nik", T_off, gt)

    m_sp = evaluate_trajectory(est_rigid, gt, mode="start_point")
    assert m_sp["ate_rmse_m"] < 1e-6 and m_sp["scale_factor"] == 1.0, m_sp

    m_se3 = evaluate_trajectory(est_rigid, gt, mode="se3")
    assert m_se3["ate_rmse_m"] < 1e-6 and m_se3["scale_factor"] == 1.0, m_se3

    # Apply monocular scale factor 0.42
    est_scaled = est_rigid.copy()
    est_scaled[:, :3, 3] *= 0.42
    m_sim3 = evaluate_trajectory(est_scaled, gt, mode="sim3")
    assert m_sim3["ate_rmse_m"] < 1e-5 and abs(m_sim3["scale_factor"] - (1.0 / 0.42)) < 1e-4, m_sim3
    print("[test_sdk] alignment math (start_point, se3, sim3): PASS")


def test_staged_dataset(staging_dir: Path) -> None:
    ds = GitamDataset(staging_dir)
    drives = ds.list_drives()
    assert len(drives) > 0, f"No staged drives found in {staging_dir}"
    print(f"[test_sdk] discovered {len(drives)} staged drive(s): {drives}")
    for did in drives:
        drv = ds.load_drive(did, load_depth_raw=True)
        assert len(drv) > 0
        s0 = drv[0]
        assert s0.rgb is not None and s0.rgb.shape == (480, 640, 3)
        assert s0.depth is not None and s0.depth.shape == (480, 640)
        assert s0.depth_raw is not None and s0.depth_raw.shape == (480, 640)
        assert s0.velodyne is not None and s0.velodyne.ndim == 2 and s0.velodyne.shape[1] == 4
        if drv.metadata.get("has_gnss_gt"):
            assert s0.gt_pose is not None and s0.gt_pose.shape == (4, 4)
            m = evaluate_trajectory(drv.gt_poses, drv.gt_poses, mode="start_point")
            assert m["ate_rmse_m"] < 1e-6
        print(f"  -> {did}: frames={len(drv)}, rgb={s0.rgb.shape}, velo_pts={len(s0.velodyne)}, gt={'yes' if s0.gt_pose is not None else 'no'} PASS")


if __name__ == "__main__":
    test_alignment_math()
    staging = Path(sys.argv[1]) if len(sys.argv) > 1 else REPO_ROOT / "data_staging"
    if staging.exists():
        test_staged_dataset(staging)
    print("ALL PYTHON SDK TESTS PASSED!")
