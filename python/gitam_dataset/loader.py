"""Unified Python loader for gitam-campus-dataset (KITTI-Raw date sessions + virtual categories)."""

from __future__ import annotations

import csv
import json
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Dict, List, Optional

import numpy as np
from PIL import Image
import yaml


@dataclass
class DriveSample:
    index: int
    timestamp_ns: int
    time_s: float
    rgb: Optional[np.ndarray] = None           # (H, W, 3) uint8
    depth: Optional[np.ndarray] = None         # (H, W) uint16 mm (aligned to RGB)
    depth_raw: Optional[np.ndarray] = None     # (H, W) uint16 mm (native depth frame)
    velodyne: Optional[np.ndarray] = None      # (N, 4) float32 [x, y, z, intensity]
    gt_pose: Optional[np.ndarray] = None       # (4, 4) float64 KITTI camera-frame pose


class GitamDrive:
    """Random-access reader for a single extracted drive folder."""

    def __init__(self, extracted_dir: Path, load_velodyne: bool = True, load_depth_raw: bool = False):
        self.root = Path(extracted_dir)
        self.load_velodyne = load_velodyne
        self.load_depth_raw = load_depth_raw

        meta_p = self.root / "metadata.json"
        self.metadata: Dict[str, Any] = json.loads(meta_p.read_text()) if meta_p.exists() else {}
        calib_p = self.root / "calib.yaml"
        self.calib: Dict[str, Any] = yaml.safe_load(calib_p.read_text()) if calib_p.exists() else {}

        self.times_s: np.ndarray = self._load_times()
        self.timestamps_ns: np.ndarray = self._load_timestamps_ns()
        self.velodyne_ts_ns: np.ndarray = self._load_modality_ts(self.root / "velodyne" / "timestamps_ns.csv")
        self.gt_poses: Optional[np.ndarray] = self._load_kitti_poses()

    def _load_times(self) -> np.ndarray:
        p = self.root / "times.txt"
        if not p.exists():
            return np.array([], dtype=np.float64)
        return np.loadtxt(p, dtype=np.float64, ndmin=1)

    def _load_timestamps_ns(self) -> np.ndarray:
        p = self.root / "timestamps_ns.csv"
        if not p.exists():
            return np.array([], dtype=np.int64)
        vals = []
        with p.open("r", newline="") as f:
            r = csv.DictReader(f)
            for row in r:
                vals.append(int(row["timestamp_ns"]))
        return np.asarray(vals, dtype=np.int64)

    @staticmethod
    def _load_modality_ts(csv_path: Path) -> np.ndarray:
        if not csv_path.exists():
            return np.array([], dtype=np.int64)
        vals = []
        with csv_path.open("r", newline="") as f:
            r = csv.DictReader(f)
            for row in r:
                vals.append(int(row["timestamp_ns"]))
        return np.asarray(vals, dtype=np.int64)

    def _load_kitti_poses(self) -> Optional[np.ndarray]:
        p = self.root / "ground_truth" / "poses_kitti.txt"
        if not p.exists():
            return None
        raw = np.loadtxt(p, dtype=np.float64)
        if raw.ndim == 1:
            raw = raw[None, :]
        poses = np.repeat(np.eye(4, dtype=np.float64)[None, :, :], len(raw), axis=0)
        poses[:, :3, :4] = raw.reshape(-1, 3, 4)
        return poses

    def __len__(self) -> int:
        return len(self.timestamps_ns)

    def _nearest_velo_index(self, ts_ns: int) -> Optional[int]:
        if len(self.velodyne_ts_ns) == 0:
            return None
        pos = int(np.searchsorted(self.velodyne_ts_ns, ts_ns))
        if pos == 0:
            return 0
        if pos >= len(self.velodyne_ts_ns):
            return len(self.velodyne_ts_ns) - 1
        return pos if abs(self.velodyne_ts_ns[pos] - ts_ns) < abs(self.velodyne_ts_ns[pos - 1] - ts_ns) else pos - 1

    def __getitem__(self, idx: int) -> DriveSample:
        if idx < 0:
            idx += len(self)
        if idx < 0 or idx >= len(self):
            raise IndexError(idx)

        ts_ns = int(self.timestamps_ns[idx])
        time_s = float(self.times_s[idx]) if idx < len(self.times_s) else 0.0

        rgb_p = self.root / "image_rgb" / f"{idx:06d}.png"
        rgb = np.asarray(Image.open(rgb_p)) if rgb_p.exists() else None

        dep_p = self.root / "image_depth" / f"{idx:06d}.png"
        depth = np.asarray(Image.open(dep_p), dtype=np.uint16) if dep_p.exists() else None

        depth_raw = None
        if self.load_depth_raw:
            dr_p = self.root / "image_depth_raw" / f"{idx:06d}.png"
            if dr_p.exists():
                depth_raw = np.asarray(Image.open(dr_p), dtype=np.uint16)

        velo = None
        if self.load_velodyne:
            vidx = self._nearest_velo_index(ts_ns)
            if vidx is not None:
                vp = self.root / "velodyne" / f"{vidx:06d}.bin"
                if vp.exists():
                    velo = np.fromfile(vp, dtype=np.float32).reshape(-1, 4)

        gt = self.gt_poses[idx] if (self.gt_poses is not None and idx < len(self.gt_poses)) else None
        return DriveSample(
            index=idx, timestamp_ns=ts_ns, time_s=time_s,
            rgb=rgb, depth=depth, depth_raw=depth_raw, velodyne=velo, gt_pose=gt,
        )

    def load_csv(self, relative_path: str) -> List[Dict[str, str]]:
        p = self.root / relative_path
        if not p.exists():
            raise FileNotFoundError(p)
        with p.open("r", newline="") as f:
            return list(csv.DictReader(f))


class GitamDataset:
    """Top-level dataset registry supporting KITTI-Raw dates and nuScenes-style virtual categories."""

    def __init__(self, root_dir: str | Path, manifest_path: Optional[str | Path] = None):
        self.root = Path(root_dir)
        mpath = Path(manifest_path) if manifest_path else self._find_manifest()
        self.manifest: Dict[str, Any] = json.loads(mpath.read_text()) if (mpath and mpath.exists()) else {}
        self.drives: Dict[str, Dict[str, Any]] = self._discover_drives()

    def _find_manifest(self) -> Optional[Path]:
        for cand in [self.root / "manifest.json", self.root.parent / "manifest.json"]:
            if cand.exists():
                return cand
        return None

    def _discover_drives(self) -> Dict[str, Dict[str, Any]]:
        found: Dict[str, Dict[str, Any]] = {}
        manifest_map = {d["drive_id"]: d for d in self.manifest.get("drives", [])}
        if not self.root.exists():
            return found
        for session_dir in sorted(self.root.iterdir()):
            if not session_dir.is_dir() or len(session_dir.name) != 10 or session_dir.name[4] != "_":
                continue
            for drive_dir in sorted(session_dir.iterdir()):
                if not drive_dir.is_dir() or drive_dir.name == "calib":
                    continue
                ext_dir = drive_dir / "extracted"
                mcap_dir = drive_dir / "ros2_mcap"
                if not ext_dir.exists() and not mcap_dir.exists():
                    continue
                entry = dict(manifest_map.get(drive_dir.name, {}))
                entry.setdefault("drive_id", drive_dir.name)
                entry.setdefault("session", session_dir.name)
                if (ext_dir / "metadata.json").exists():
                    meta = json.loads((ext_dir / "metadata.json").read_text())
                    entry.setdefault("category", meta.get("category", "campus_raw"))
                    entry.setdefault("has_gnss_gt", meta.get("has_gnss_gt", False))
                    entry.setdefault("rig_version", meta.get("rig_version", "unknown"))
                entry["extracted_dir"] = str(ext_dir) if ext_dir.exists() else None
                entry["ros2_mcap_dir"] = str(mcap_dir) if mcap_dir.exists() else None
                found[drive_dir.name] = entry
        return found

    def list_categories(self) -> List[str]:
        return sorted({d.get("category", "campus_raw") for d in self.drives.values()})

    def list_drives(
        self,
        category: Optional[str] = None,
        session: Optional[str] = None,
        has_gnss_gt: Optional[bool] = None,
    ) -> List[str]:
        out = []
        for did, info in sorted(self.drives.items()):
            if category is not None and info.get("category") != category:
                continue
            if session is not None and info.get("session") != session:
                continue
            if has_gnss_gt is not None and bool(info.get("has_gnss_gt")) != has_gnss_gt:
                continue
            out.append(did)
        return out

    def load_drive(self, drive_id: str, **kwargs: Any) -> GitamDrive:
        if drive_id not in self.drives:
            raise KeyError(f"Drive '{drive_id}' not found. Available: {list(self.drives.keys())}")
        ext = self.drives[drive_id].get("extracted_dir")
        if not ext:
            raise FileNotFoundError(f"Extracted folder not present for '{drive_id}'")
        return GitamDrive(Path(ext), **kwargs)
