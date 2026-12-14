#!/usr/bin/env python3
# Copyright (C) 2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0
"""Profile real-world bag playback power (Intel RAPL + Level Zero Sysman), thermals, and Peak RSS."""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from profile_system import RaplReader, SysmanPowerReader


def run_isolated_backend(
    exe: Path,
    bin_path: Path,
    backend: str,
    pace_hz: float,
    max_scans: int,
    extrinsics_imu: str,
    rapl: RaplReader,
    sysman: SysmanPowerReader,
) -> dict[str, str]:
    cmd = [
        str(exe),
        "--bin",
        str(bin_path),
        "--backend",
        backend,
        "--lookahead-ms",
        "60",
        "--calib-time",
        "3.0",
        "--deadline-hz",
        "20",
        "--extrinsics-imu",
        extrinsics_imu,
        "--profile-markers",
        "--markdown",
    ]
    if pace_hz > 0:
        cmd += ["--pace-hz", str(pace_hz)]
    if max_scans > 0:
        cmd += ["--max-scans", str(max_scans)]

    env = os.environ.copy()
    env["ZES_ENABLE_SYSMAN"] = "1"
    proc = subprocess.Popen(
        cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1, env=env
    )
    assert proc.stdout is not None

    t0 = 0.0
    t1 = 0.0
    r0: dict[str, int] = {}
    r1: dict[str, int] = {}
    s0: dict[str, tuple[int, int]] = {}
    s1: dict[str, tuple[int, int]] = {}
    frames = 0
    lines: list[str] = []

    for line in proc.stdout:
        lines.append(line.rstrip())
        if "[PROFILE_WINDOW_START]" in line:
            t0 = time.monotonic()
            r0 = rapl.snapshot()
            s0 = sysman.snapshot()
        elif "[PROFILE_WINDOW_END]" in line:
            t1 = time.monotonic()
            r1 = rapl.snapshot()
            s1 = sysman.snapshot()
            m = re.search(r"frames=(\d+)", line)
            if m:
                frames = int(m.group(1))

    rc = proc.wait()
    if rc != 0 or t1 <= t0:
        raise RuntimeError(f"Backend {backend} failed (rc={rc}):\n" + "\n".join(lines[-15:]))

    dt = t1 - t0
    rapl_j = rapl.delta_joules(r0, r1)
    pkg_j = sum(v for k, v in rapl_j.items() if k.startswith("package-"))
    pkg_w = pkg_j / dt

    sys_j = sysman.delta_joules(s0, s1)
    dgpu_j = sum(sys_j.values()) if sys_j else 0.0
    dgpu_w = dgpu_j / dt

    total_j = pkg_j + dgpu_j
    total_w = total_j / dt
    mj_per_frame = (total_j * 1000.0 / frames) if frames > 0 else 0.0

    # Parse [done] line for mean, p95, kfs, rss
    mean_ms = p95_ms = rss_mb = "?"
    for line in lines:
        m = re.search(r"mean=([\d.]+) ms.*p95=([\d.]+) ms.*rss=([\d.]+) MB", line)
        if m:
            mean_ms, p95_ms, rss_mb = m.group(1), m.group(2), m.group(3)
            break

    return {
        "backend": backend,
        "frames": str(frames),
        "wall_s": f"{dt:.1f}",
        "mean_ms": mean_ms,
        "p95_ms": p95_ms,
        "pkg_w": f"{pkg_w:.2f}",
        "dgpu_w": f"{dgpu_w:.2f}" if sys_j else "n/a",
        "total_w": f"{total_w:.2f}",
        "mj_frame": f"{mj_per_frame:.1f}",
        "rss_mb": rss_mb,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--exe", type=Path, default=Path("build/dlio_bag_replay"))
    parser.add_argument("--pace-hz", type=float, default=20.0)
    parser.add_argument("--max-scans", type=int, default=600)
    parser.add_argument("--extrinsics-imu", default="0.006253,-0.011775,0.007645")
    parser.add_argument("--backends", nargs="+", default=["cpu_2t", "cpu_all", "oneapi_gpu"])
    args = parser.parse_args()

    rapl = RaplReader()
    sysman = SysmanPowerReader()
    print(f"RAPL domains: {list(rapl.domains.keys())} | Sysman dGPU domains: {list(sysman.domains.keys())}")
    print("\n| Backend | Frames | Wall | Mean | p95 | CPU Pkg (W) | dGPU (W) | Total (W) | mJ/frame | Peak RSS |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|")

    for b in args.backends:
        res = run_isolated_backend(
            args.exe, args.bin, b, args.pace_hz, args.max_scans, args.extrinsics_imu, rapl, sysman
        )
        print(
            f"| {res['backend']} | {res['frames']} | {res['wall_s']} s | {res['mean_ms']} ms | "
            f"{res['p95_ms']} ms | {res['pkg_w']} W | {res['dgpu_w']} | **{res['total_w']} W** | "
            f"**{res['mj_frame']} mJ** | {res['rss_mb']} MB |",
            flush=True,
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
