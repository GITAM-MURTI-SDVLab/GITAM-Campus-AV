"""Repackage ROS 2 SQLite3 (.db3) bags into zstd-compressed ROS 2 MCAP bags.

Streams raw serialized CDR blobs directly from SQLite3 into rosbag2_py SequentialWriter
with MCAP + zstd_fast compression (zero deserialize/re-serialize overhead!), preserving
all native sensor, depth, IMU, LiDAR, GNSS, TF, and CAN topics while excluding the
bloated derived /camera/depth/color/points topic by default.
"""

from __future__ import annotations

import argparse
import shutil
import sqlite3
from pathlib import Path
from typing import Set

try:
    import rosbag2_py
except ImportError as exc:  # pragma: no cover
    raise SystemExit("ROS 2 Jazzy rosbag2_py is required. Run: source /opt/ros/jazzy/setup.bash") from exc

DEFAULT_DROP_TOPICS: Set[str] = {"/camera/depth/color/points"}


def repack_db3_to_mcap(
    db3_path: Path,
    out_dir: Path,
    drop_topics: Set[str] = DEFAULT_DROP_TOPICS,
    overwrite: bool = True,
) -> dict:
    if out_dir.exists():
        if overwrite:
            shutil.rmtree(out_dir)
        else:
            raise FileExistsError(out_dir)
    out_dir.parent.mkdir(parents=True, exist_ok=True)

    conn = sqlite3.connect(f"file:{db3_path}?mode=ro", uri=True)
    cur = conn.cursor()
    topics_rows = cur.execute(
        "SELECT id, name, type, serialization_format, offered_qos_profiles FROM topics ORDER BY id"
    ).fetchall()

    writer = rosbag2_py.SequentialWriter()
    storage_opts = rosbag2_py.StorageOptions(
        uri=str(out_dir),
        storage_id="mcap",
        storage_preset_profile="zstd_fast",
    )
    conv_opts = rosbag2_py.ConverterOptions(
        input_serialization_format="cdr",
        output_serialization_format="cdr",
    )
    writer.open(storage_opts, conv_opts)

    kept_ids = []
    id_to_name = {}
    for tid, name, ttype, sfmt, qos in topics_rows:
        if name in drop_topics:
            continue
        meta = rosbag2_py.TopicMetadata(
            id=0,
            name=name,
            type=ttype,
            serialization_format=sfmt or "cdr",
            offered_qos_profiles=[],
        )
        writer.create_topic(meta)
        kept_ids.append(tid)
        id_to_name[tid] = name

    placeholders = ",".join("?" for _ in kept_ids)
    sql = f"SELECT topic_id, timestamp, data FROM messages WHERE topic_id IN ({placeholders}) ORDER BY timestamp ASC"
    written = 0
    for tid, ts_ns, blob in cur.execute(sql, kept_ids):
        writer.write(id_to_name[tid], bytes(blob), int(ts_ns))
        written += 1

    del writer
    conn.close()

    mcap_files = list(out_dir.glob("*.mcap"))
    total_bytes = sum(f.stat().st_size for f in mcap_files)
    return {
        "source_db3": str(db3_path),
        "out_dir": str(out_dir),
        "topics_kept": len(kept_ids),
        "messages_written": written,
        "mcap_bytes": total_bytes,
    }


def main() -> None:
    ap = argparse.ArgumentParser(description="Repackage ROS 2 .db3 bag into zstd-compressed MCAP.")
    ap.add_argument("--db3", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--keep-all-topics", action="store_true", help="Keep /camera/depth/color/points too")
    args = ap.parse_args()
    drop = set() if args.keep_all_topics else DEFAULT_DROP_TOPICS
    info = repack_db3_to_mcap(args.db3, args.out, drop_topics=drop)
    print(f"[repack_mcap] {info['out_dir']}: {info['messages_written']} msgs, {info['mcap_bytes']/1e9:.2f} GB")


if __name__ == "__main__":
    main()
