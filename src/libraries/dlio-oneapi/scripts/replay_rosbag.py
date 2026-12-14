#!/usr/bin/env python3
# Copyright (C) 2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0
"""Extract a ROS 1 .bag file (Ouster or Velodyne) and replay it through build/dlio_bag_replay.

Example:
  uv run --with rosbags python3 scripts/replay_rosbag.py /path/to/trees-dome.bag --markdown
  uv run --with rosbags python3 scripts/replay_rosbag.py /path/to/aggressive_spinning.bag
  uv run --with rosbags python3 scripts/replay_rosbag.py /path/to/rotation_dataset.bag \
      --calib-time 0.05 --no-calib-bias --lookahead-ms 105 --deadline-hz 10
"""

from __future__ import annotations

import argparse
import os
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from rosbags.rosbag1 import Reader
from rosbags.typesys import Stores, get_typestore

SENSOR_CODES = {
    "ouster": 0,
    "velodyne": 1,
    "hesai": 2,
    "livox": 3,
    "unknown": 4,
}


def detect_topics_and_sensor(
    bag_path: Path, imu_topic: str | None, lidar_topic: str | None
) -> tuple[str, str, str, dict[str, tuple[int, int]]]:
    ts = get_typestore(Stores.ROS1_NOETIC)
    with Reader(bag_path) as r:
        imu_candidates = [c.topic for c in r.connections if c.msgtype == "sensor_msgs/msg/Imu"]
        pc_candidates = [
            c.topic for c in r.connections if c.msgtype == "sensor_msgs/msg/PointCloud2"
        ]
        if not imu_topic:
            if not imu_candidates:
                raise RuntimeError(f"No sensor_msgs/Imu topic found in {bag_path}")
            imu_topic = imu_candidates[0]
        if not lidar_topic:
            if not pc_candidates:
                raise RuntimeError(f"No sensor_msgs/PointCloud2 topic found in {bag_path}")
            lidar_topic = pc_candidates[0]

        fields: dict[str, tuple[int, int]] = {}
        for conn, _, raw in r.messages():
            if conn.topic == lidar_topic:
                msg = ts.deserialize_ros1(raw, conn.msgtype)
                for f in msg.fields:
                    fields[f.name] = (int(f.offset), int(f.datatype))
                break

    if "t" in fields:
        sensor = "ouster"
    elif "time" in fields:
        sensor = "velodyne"
    elif "timestamp" in fields:
        sensor = "hesai"
    elif "offset_time" in fields:
        sensor = "livox"
    else:
        sensor = "unknown"

    return imu_topic, lidar_topic, sensor, fields


def extract_bag(
    bag_path: Path,
    bin_path: Path,
    imu_topic: str,
    lidar_topic: str,
    sensor: str,
    fields: dict[str, tuple[int, int]],
) -> tuple[int, int, float]:
    ts = get_typestore(Stores.ROS1_NOETIC)
    imu_count = 0
    scan_count = 0
    max_rel_s = 0.0

    x_off = fields["x"][0]
    y_off = fields["y"][0]
    z_off = fields["z"][0]
    i_off = fields["intensity"][0] if "intensity" in fields else -1
    t_off = fields["t"][0] if "t" in fields else -1
    time_off = fields["time"][0] if "time" in fields else -1

    packed_dtype = np.dtype(
        [
            ("x", "<f4"),
            ("y", "<f4"),
            ("z", "<f4"),
            ("i", "<f4"),
            ("time_s", "<f4"),
            ("t_ns", "<u4"),
        ]
    )

    tmp_path = bin_path.with_suffix(".bin.tmp")
    with Reader(bag_path) as r, open(tmp_path, "wb") as f:
        f.write(b"DLB1")
        f.write(struct.pack("<I", SENSOR_CODES[sensor]))

        for conn, _, raw in r.messages():
            if conn.topic == imu_topic:
                m = ts.deserialize_ros1(raw, conn.msgtype)
                stamp = m.header.stamp.sec + m.header.stamp.nanosec * 1e-9
                f.write(
                    struct.pack(
                        "<Bd6f",
                        1,
                        stamp,
                        m.angular_velocity.x,
                        m.angular_velocity.y,
                        m.angular_velocity.z,
                        m.linear_acceleration.x,
                        m.linear_acceleration.y,
                        m.linear_acceleration.z,
                    )
                )
                imu_count += 1
            elif conn.topic == lidar_topic:
                m = ts.deserialize_ros1(raw, conn.msgtype)
                stamp = m.header.stamp.sec + m.header.stamp.nanosec * 1e-9
                n = int(m.width) * int(m.height)
                step = int(m.point_step)
                arr = np.zeros(n, dtype=packed_dtype)
                if n > 0 and step > 0:
                    buf = np.frombuffer(m.data, dtype=np.uint8)[: n * step].reshape(n, step)
                    arr["x"] = buf[:, x_off : x_off + 4].view("<f4").ravel()
                    arr["y"] = buf[:, y_off : y_off + 4].view("<f4").ravel()
                    arr["z"] = buf[:, z_off : z_off + 4].view("<f4").ravel()
                    if i_off >= 0:
                        arr["i"] = buf[:, i_off : i_off + 4].view("<f4").ravel()
                    if t_off >= 0:
                        t_col = buf[:, t_off : t_off + 4].view("<u4").ravel()
                        arr["t_ns"] = t_col
                        max_rel_s = max(max_rel_s, float(t_col.max()) * 1e-9)
                    if time_off >= 0:
                        time_col = buf[:, time_off : time_off + 4].view("<f4").ravel()
                        arr["time_s"] = time_col
                        max_rel_s = max(max_rel_s, float(np.nanmax(time_col)))
                f.write(struct.pack("<BdI", 2, stamp, n))
                f.write(arr.tobytes())
                scan_count += 1

    tmp_path.replace(bin_path)
    return imu_count, scan_count, max_rel_s


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Extract a ROS 1 bag and benchmark it across all libdlio backends."
    )
    parser.add_argument("bag", type=Path, help="Path to ROS 1 .bag file")
    parser.add_argument("--bin", type=Path, default=None, help="Cached .bin output path")
    parser.add_argument("--reextract", action="store_true", help="Force re-extraction of .bin")
    parser.add_argument("--imu-topic", default=None, help="Override IMU topic")
    parser.add_argument("--lidar-topic", default=None, help="Override PointCloud2 topic")
    parser.add_argument(
        "--replay-exe",
        type=Path,
        default=Path("build/dlio_bag_replay"),
        help="Path to compiled dlio_bag_replay executable",
    )
    parser.add_argument("--lookahead-ms", type=float, default=None)
    parser.add_argument("--calib-time", type=float, default=3.0)
    parser.add_argument("--no-calib-bias", action="store_true")
    parser.add_argument("--no-deskew", action="store_true")
    parser.add_argument("--vf-res", type=float, default=0.25)
    parser.add_argument("--crop-size", type=float, default=1.0)
    parser.add_argument("--deadline-hz", type=float, default=None)
    parser.add_argument("--extrinsics-imu", default=None)
    parser.add_argument("--gpu-threads", type=int, default=2)
    parser.add_argument("--backend", action="append", default=[])
    parser.add_argument("--markdown", action="store_true")
    args = parser.parse_args()

    bag_path = args.bag.resolve()
    if not bag_path.exists():
        print(f"Error: bag file not found: {bag_path}", file=sys.stderr)
        return 1

    bin_path = args.bin if args.bin else bag_path.with_suffix(".dlio.bin")
    imu_topic, lidar_topic, sensor, fields = detect_topics_and_sensor(
        bag_path, args.imu_topic, args.lidar_topic
    )

    if args.reextract or not bin_path.exists():
        print(
            f"Extracting {bag_path.name} (sensor={sensor}, imu={imu_topic}, lidar={lidar_topic}) -> {bin_path}",
            file=sys.stderr,
        )
        imu_n, scan_n, max_rel = extract_bag(
            bag_path, bin_path, imu_topic, lidar_topic, sensor, fields
        )
        print(
            f"Extracted {imu_n} IMU samples and {scan_n} scans (max sweep span={max_rel * 1e3:.2f} ms)",
            file=sys.stderr,
        )
    else:
        print(f"Using cached binary stream: {bin_path} (pass --reextract to rebuild)", file=sys.stderr)

    lookahead_ms = args.lookahead_ms
    if lookahead_ms is None:
        lookahead_ms = 60.0 if sensor == "ouster" else 105.0

    deadline_hz = args.deadline_hz
    if deadline_hz is None:
        deadline_hz = 20.0 if sensor == "ouster" else 10.0

    extrinsics_imu = args.extrinsics_imu
    if extrinsics_imu is None and sensor == "ouster":
        # Default UCLA Ouster OS1/OSDome internal IMU offset
        extrinsics_imu = "0.006253,-0.011775,0.007645"

    exe = args.replay_exe.resolve()
    if not exe.exists():
        print(f"Error: replay executable not found: {exe} (run `make build` first)", file=sys.stderr)
        return 1

    cmd = [
        str(exe),
        "--bin",
        str(bin_path),
        "--label",
        f"{bag_path.name} ({sensor})",
        "--lookahead-ms",
        str(lookahead_ms),
        "--calib-time",
        str(args.calib_time),
        "--vf-res",
        str(args.vf_res),
        "--crop-size",
        str(args.crop_size),
        "--deadline-hz",
        str(deadline_hz),
        "--gpu-threads",
        str(args.gpu_threads),
    ]
    if extrinsics_imu:
        cmd += ["--extrinsics-imu", extrinsics_imu]
    if args.no_calib_bias:
        cmd.append("--no-calib-bias")
    if args.no_deskew:
        cmd.append("--no-deskew")
    if args.markdown:
        cmd.append("--markdown")
    for b in args.backend:
        cmd += ["--backend", b]

    return subprocess.call(cmd, env=os.environ.copy())


if __name__ == "__main__":
    raise SystemExit(main())
