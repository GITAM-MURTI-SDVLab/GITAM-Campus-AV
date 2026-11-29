"""GITAM-Campus-AV — Multi-Sensor Autonomous Vehicle Dataset SDK (GITAM MURTI-SDV Lab)."""

from .loader import GitamCampusDataset, GitamCampusDrive, DriveSample
from .alignment import (
    align_start_point,
    align_umeyama,
    evaluate_trajectory,
    load_se3_poses,
    load_enu_poses,
)

__all__ = [
    "GitamCampusDataset",
    "GitamCampusDrive",
    "DriveSample",
    "align_start_point",
    "align_umeyama",
    "evaluate_trajectory",
    "load_se3_poses",
    "load_enu_poses",
]
__version__ = "1.0.0"
