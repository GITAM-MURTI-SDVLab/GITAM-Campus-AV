"""GITAM Campus Autonomous Vehicle Dataset — Python SDK."""

from .loader import GitamDataset, GitamDrive, DriveSample
from .alignment import (
    align_start_point,
    align_umeyama,
    evaluate_trajectory,
    load_kitti_poses,
    load_tum_poses,
)

__all__ = [
    "GitamDataset",
    "GitamDrive",
    "DriveSample",
    "align_start_point",
    "align_umeyama",
    "evaluate_trajectory",
    "load_kitti_poses",
    "load_tum_poses",
]
__version__ = "1.0.0"
