#!/usr/bin/env python3
# Copyright (C) 2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0
"""
Portable System-Level Profiler for DLIO oneAPI (Power, Thermals, GPU Clocks, Memory, Tail Latency).

Runs `./build/dlio_runner` one backend at a time in isolated processes with
`--profile-markers` so hardware telemetry is captured strictly over the
steady-state scan window (excluding synthetic scene generation and JIT warmup).

Usage:
  sudo -A python3 scripts/profile_system.py --points 65536 131072 --scans 60 --out docs/system_profile.md
"""

import argparse
import ctypes
import glob
import json
import os
import platform
import socket
import statistics
import subprocess
import sys
import tempfile
import threading
import time
from datetime import datetime, timezone
from pathlib import Path
from typing import Any


def read_text(path: str) -> str | None:
    try:
        with open(path, "r", encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return None


def read_int(path: str) -> int | None:
    val = read_text(path)
    if val is None:
        return None
    try:
        return int(val)
    except ValueError:
        return None


class RaplReader:
    """Discovers and reads Intel RAPL powercap domains (energy_uj)."""

    def __init__(self) -> None:
        self.domains: dict[str, tuple[str, int]] = {}
        for d in sorted(glob.glob("/sys/class/powercap/intel-rapl:*")):
            if not os.path.isdir(d):
                continue
            energy_path = os.path.join(d, "energy_uj")
            name_path = os.path.join(d, "name")
            max_path = os.path.join(d, "max_energy_range_uj")
            if not os.access(energy_path, os.R_OK):
                continue
            name = read_text(name_path) or os.path.basename(d)
            max_uj = read_int(max_path) or (1 << 32)
            # Disambiguate if duplicate domain names appear across sockets
            key = name
            if key in self.domains:
                key = f"{name}_{os.path.basename(d)}"
            self.domains[key] = (energy_path, max_uj)

    @property
    def available(self) -> bool:
        return bool(self.domains)

    def snapshot(self) -> dict[str, int]:
        out: dict[str, int] = {}
        for key, (path, _) in self.domains.items():
            val = read_int(path)
            if val is not None:
                out[key] = val
        return out

    def delta_joules(self, start: dict[str, int], end: dict[str, int]) -> dict[str, float]:
        out: dict[str, float] = {}
        for key, (_, max_uj) in self.domains.items():
            if key in start and key in end:
                diff = end[key] - start[key]
                if diff < 0:
                    diff += max_uj
                out[key] = diff / 1e6
        return out


class _ZesPowerEnergyCounter(ctypes.Structure):
    _fields_ = [("energy", ctypes.c_uint64), ("timestamp", ctypes.c_uint64)]


class SysmanPowerReader:
    """Reads Intel discrete GPU card energy counters via Level Zero Sysman (libze_loader.so.1)."""

    def __init__(self) -> None:
        self._ze: Any = None
        self.domains: dict[str, Any] = {}
        try:
            os.environ["ZES_ENABLE_SYSMAN"] = "1"
            ze = ctypes.CDLL("libze_loader.so.1")
            ze.zesInit.argtypes = [ctypes.c_uint32]
            ze.zesInit.restype = ctypes.c_uint32
            ze.zesDriverGet.argtypes = [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_void_p)]
            ze.zesDriverGet.restype = ctypes.c_uint32
            ze.zesDeviceGet.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_void_p)]
            ze.zesDeviceGet.restype = ctypes.c_uint32
            ze.zesDeviceGetCardPowerDomain.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
            ze.zesDeviceGetCardPowerDomain.restype = ctypes.c_uint32
            ze.zesPowerGetEnergyCounter.argtypes = [ctypes.c_void_p, ctypes.POINTER(_ZesPowerEnergyCounter)]
            ze.zesPowerGetEnergyCounter.restype = ctypes.c_uint32

            if ze.zesInit(0) != 0:
                return
            drv_cnt = ctypes.c_uint32(0)
            if ze.zesDriverGet(ctypes.byref(drv_cnt), None) != 0 or drv_cnt.value == 0:
                return
            drvs = (ctypes.c_void_p * drv_cnt.value)()
            ze.zesDriverGet(ctypes.byref(drv_cnt), drvs)

            for di in range(drv_cnt.value):
                dev_cnt = ctypes.c_uint32(0)
                if ze.zesDeviceGet(drvs[di], ctypes.byref(dev_cnt), None) != 0 or dev_cnt.value == 0:
                    continue
                devs = (ctypes.c_void_p * dev_cnt.value)()
                ze.zesDeviceGet(drvs[di], ctypes.byref(dev_cnt), devs)
                for j in range(dev_cnt.value):
                    card_pwr = ctypes.c_void_p(0)
                    if ze.zesDeviceGetCardPowerDomain(devs[j], ctypes.byref(card_pwr)) == 0 and card_pwr.value:
                        probe = _ZesPowerEnergyCounter()
                        if ze.zesPowerGetEnergyCounter(card_pwr, ctypes.byref(probe)) == 0:
                            self.domains[f"dgpu_card{j}"] = card_pwr
            if self.domains:
                self._ze = ze
        except OSError:
            return

    @property
    def available(self) -> bool:
        return bool(self.domains)

    def snapshot(self) -> dict[str, tuple[int, int]]:
        out: dict[str, tuple[int, int]] = {}
        if not self._ze:
            return out
        for k, handle in self.domains.items():
            c = _ZesPowerEnergyCounter()
            if self._ze.zesPowerGetEnergyCounter(handle, ctypes.byref(c)) == 0:
                out[k] = (int(c.energy), int(c.timestamp))
        return out

    def delta_joules(
        self, start: dict[str, tuple[int, int]], end: dict[str, tuple[int, int]]
    ) -> dict[str, float]:
        out: dict[str, float] = {}
        for k, (e0, _) in start.items():
            if k in end:
                e1, _ = end[k]
                if e1 >= e0:
                    out[k] = (e1 - e0) / 1e6
        return out


class HwTelemetryDiscovery:
    """Discovers hwmon thermals, discrete GPU power/energy, and DRM GPU freq/throttle."""

    def __init__(self) -> None:
        self.pkg_temp_path: str | None = None
        self.dram_temp_path: str | None = None
        self.fan_rpm_path: str | None = None
        self.dgpu_energy_paths: dict[str, str] = {}
        self.dgpu_power_paths: dict[str, str] = {}
        self.dgpu_temp_paths: dict[str, str] = {}
        self.gpu_freq_paths: dict[str, str] = {}
        self.gpu_throttle_paths: dict[str, list[str]] = {}

        for hw in sorted(glob.glob("/sys/class/hwmon/hwmon*")):
            name = (read_text(os.path.join(hw, "name")) or "").lower()
            if name == "coretemp":
                for lbl_path in sorted(glob.glob(os.path.join(hw, "temp*_label"))):
                    lbl = read_text(lbl_path) or ""
                    if "package" in lbl.lower():
                        self.pkg_temp_path = lbl_path.replace("_label", "_input")
                        break
                if not self.pkg_temp_path:
                    cand = os.path.join(hw, "temp1_input")
                    if os.path.exists(cand):
                        self.pkg_temp_path = cand
            elif "spd5118" in name or "jc42" in name:
                cand = os.path.join(hw, "temp1_input")
                if os.path.exists(cand) and not self.dram_temp_path:
                    self.dram_temp_path = cand
            elif name in ("thinkpad", "dell_smm", "asus", "nct6775", "it87"):
                for fp in sorted(glob.glob(os.path.join(hw, "fan*_input"))):
                    if os.access(fp, os.R_OK):
                        self.fan_rpm_path = fp
                        break
            elif name in ("xe", "i915"):
                card_id = os.path.basename(hw)
                for ep in sorted(glob.glob(os.path.join(hw, "energy*_input"))):
                    if os.access(ep, os.R_OK):
                        lbl = read_text(ep.replace("_input", "_label")) or os.path.basename(ep)
                        self.dgpu_energy_paths[f"{card_id}:{lbl}"] = ep
                for pp in sorted(glob.glob(os.path.join(hw, "power*_average"))):
                    if os.access(pp, os.R_OK):
                        lbl = read_text(pp.replace("_average", "_label")) or os.path.basename(pp)
                        self.dgpu_power_paths[f"{card_id}:{lbl}"] = pp
                for tp in sorted(glob.glob(os.path.join(hw, "temp*_input"))):
                    if os.access(tp, os.R_OK):
                        lbl = read_text(tp.replace("_input", "_label")) or os.path.basename(tp)
                        self.dgpu_temp_paths[f"{card_id}:{lbl}"] = tp

        for card in sorted(glob.glob("/sys/class/drm/card[0-9]*")):
            base = os.path.basename(card)
            if "-" in base:
                continue
            xe_freq = os.path.join(card, "device/tile0/gt0/freq0/act_freq")
            i915_freq = os.path.join(card, "gt_act_freq_mhz")
            if os.access(xe_freq, os.R_OK):
                self.gpu_freq_paths[base] = xe_freq
                th_dir = os.path.join(card, "device/tile0/gt0/freq0/throttle")
                if os.path.isdir(th_dir):
                    self.gpu_throttle_paths[base] = sorted(glob.glob(os.path.join(th_dir, "reason_*")))
            elif os.access(i915_freq, os.R_OK):
                self.gpu_freq_paths[base] = i915_freq

    def sample(self, pid: int | None = None) -> dict[str, Any]:
        s: dict[str, Any] = {}
        if self.pkg_temp_path:
            v = read_int(self.pkg_temp_path)
            if v is not None:
                s["pkg_temp_c"] = v / 1000.0
        if self.dram_temp_path:
            v = read_int(self.dram_temp_path)
            if v is not None:
                s["dram_temp_c"] = v / 1000.0
        if self.fan_rpm_path:
            v = read_int(self.fan_rpm_path)
            if v is not None:
                s["fan_rpm"] = v
        for k, p in self.gpu_freq_paths.items():
            v = read_int(p)
            if v is not None:
                s[f"gpu_freq_{k}_mhz"] = v
        for k, paths in self.gpu_throttle_paths.items():
            throttled = 0
            for tp in paths:
                v = read_int(tp)
                if v and v > 0:
                    throttled = 1
                    break
            s[f"gpu_throttle_{k}"] = throttled
        for k, p in self.dgpu_power_paths.items():
            v = read_int(p)
            if v is not None:
                s[f"dgpu_power_{k}_w"] = v / 1e6
        for k, p in self.dgpu_temp_paths.items():
            v = read_int(p)
            if v is not None:
                s[f"dgpu_temp_{k}_c"] = v / 1000.0
        if pid is not None:
            status = read_text(f"/proc/{pid}/status")
            if status:
                for line in status.splitlines():
                    if line.startswith("VmRSS:"):
                        parts = line.split()
                        if len(parts) >= 2:
                            s["proc_rss_mb"] = int(parts[1]) / 1024.0
                    elif line.startswith("VmHWM:"):
                        parts = line.split()
                        if len(parts) >= 2:
                            s["proc_hwm_mb"] = int(parts[1]) / 1024.0
        return s

    def snapshot_dgpu_energy(self) -> dict[str, int]:
        out: dict[str, int] = {}
        for k, p in self.dgpu_energy_paths.items():
            v = read_int(p)
            if v is not None:
                out[k] = v
        return out


def measure_idle(
    rapl: RaplReader,
    sysman: SysmanPowerReader,
    hw: HwTelemetryDiscovery,
    duration_s: float = 2.0,
) -> dict[str, Any]:
    e0 = rapl.snapshot()
    de0 = hw.snapshot_dgpu_energy()
    se0 = sysman.snapshot()
    t0 = time.monotonic()
    samples: list[dict[str, Any]] = []
    while time.monotonic() - t0 < duration_s:
        samples.append(hw.sample())
        time.sleep(0.1)
    dt = time.monotonic() - t0
    e1 = rapl.snapshot()
    de1 = hw.snapshot_dgpu_energy()
    se1 = sysman.snapshot()

    rapl_j = rapl.delta_joules(e0, e1)
    rapl_w = {k: v / dt for k, v in rapl_j.items()}
    dgpu_w = {k: (de1[k] - de0[k]) / 1e6 / dt for k in de0 if k in de1 and de1[k] >= de0[k]}
    if not dgpu_w and se0 and se1:
        dgpu_w = {k: v / dt for k, v in sysman.delta_joules(se0, se1).items()}
    pkg_temps = [s["pkg_temp_c"] for s in samples if "pkg_temp_c" in s]
    dram_temps = [s["dram_temp_c"] for s in samples if "dram_temp_c" in s]
    return {
        "duration_s": dt,
        "rapl_w": rapl_w,
        "dgpu_w": dgpu_w,
        "pkg_temp_c": statistics.mean(pkg_temps) if pkg_temps else None,
        "dram_temp_c": statistics.mean(dram_temps) if dram_temps else None,
    }


def run_profiled_case(
    runner_bin: str,
    oneapi_setvars: str,
    points: int,
    scans: int,
    backend: str,
    max_threads: int,
    pin_cores: bool,
    pace_hz: float,
    rapl: RaplReader,
    sysman: SysmanPowerReader,
    hw: HwTelemetryDiscovery,
    soak_sec: float = 0.0,
    sample_interval_s: float = 0.05,
) -> dict[str, Any]:
    with tempfile.NamedTemporaryFile(prefix="dlio_prof_", suffix=".json", delete=False) as tf:
        json_path = tf.name

    cmd_parts = [
        runner_bin,
        "--points", str(points),
        "--scans", str(scans),
        "--backend", backend,
        "--profile-markers",
        "--json", json_path,
    ]
    if max_threads > 0:
        cmd_parts += ["--max-threads", str(max_threads)]
    if pin_cores:
        cmd_parts += ["--pin-cores"]
    if pace_hz > 0.0:
        cmd_parts += ["--pace-hz", f"{pace_hz:.2f}"]
    if soak_sec > 0.0:
        cmd_parts += ["--soak-sec", f"{soak_sec:.1f}"]

    shell_cmd = f'source "{oneapi_setvars}" --force >/dev/null 2>&1 && exec ' + " ".join(cmd_parts)
    proc = subprocess.Popen(
        ["bash", "-c", shell_cmd],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
    )

    samples: list[dict[str, Any]] = []
    sampling_active = threading.Event()
    stop_sampling = threading.Event()

    def sampler_loop() -> None:
        while not stop_sampling.is_set():
            if sampling_active.is_set():
                samples.append(hw.sample(proc.pid))
            time.sleep(sample_interval_s)

    sampler_thread = threading.Thread(target=sampler_loop, daemon=True)
    sampler_thread.start()

    rapl_start: dict[str, int] = {}
    rapl_end: dict[str, int] = {}
    dgpu_e_start: dict[str, int] = {}
    dgpu_e_end: dict[str, int] = {}
    sysman_e_start: dict[str, tuple[int, int]] = {}
    sysman_e_end: dict[str, tuple[int, int]] = {}
    bucket_rapl_prev: dict[str, int] = {}
    bucket_sysman_prev: dict[str, tuple[int, int]] = {}
    bucket_t_prev = 0.0
    soak_buckets: list[dict[str, Any]] = []
    t_start = 0.0
    t_end = 0.0
    output_lines: list[str] = []

    assert proc.stdout is not None
    for line in proc.stdout:
        output_lines.append(line)
        if "[PROFILE_WINDOW_START]" in line:
            rapl_start = rapl.snapshot()
            dgpu_e_start = hw.snapshot_dgpu_energy()
            sysman_e_start = sysman.snapshot()
            t_start = time.monotonic()
            bucket_rapl_prev = rapl_start
            bucket_sysman_prev = sysman_e_start
            bucket_t_prev = t_start
            sampling_active.set()
            samples.append(hw.sample(proc.pid))
        elif "[SOAK_BUCKET]" in line:
            now_b = time.monotonic()
            r_now = rapl.snapshot()
            s_now = sysman.snapshot()
            hw_now = hw.sample(proc.pid)
            dt_b = max(1e-6, now_b - bucket_t_prev)
            rj_b = rapl.delta_joules(bucket_rapl_prev, r_now) if bucket_rapl_prev else {}
            sj_b = sysman.delta_joules(bucket_sysman_prev, s_now) if bucket_sysman_prev else {}
            kv: dict[str, str] = {}
            for tok in line.split():
                if "=" in tok:
                    k, v = tok.split("=", 1)
                    kv[k] = v
            soak_buckets.append({
                "t_s": float(kv.get("t_s", now_b - t_start)),
                "frames": int(kv.get("frames", 0)),
                "mean_ms": float(kv.get("mean_ms", 0.0)),
                "p95_ms": float(kv.get("p95_ms", 0.0)),
                "p99_ms": float(kv.get("p99_ms", 0.0)),
                "max_ms": float(kv.get("max_ms", 0.0)),
                "pkg_w": (rj_b["package-0"] / dt_b) if "package-0" in rj_b else None,
                "dgpu_w": (sum(sj_b.values()) / dt_b) if sj_b else None,
                "pkg_temp_c": hw_now.get("pkg_temp_c"),
                "rss_mb": hw_now.get("proc_rss_mb"),
                "gpu_mhz": next((hw_now[k] for k in hw_now if k.startswith("gpu_freq_")), None),
            })
            bucket_rapl_prev = r_now
            bucket_sysman_prev = s_now
            bucket_t_prev = now_b
        elif "[PROFILE_WINDOW_END]" in line:
            sampling_active.clear()
            t_end = time.monotonic()
            rapl_end = rapl.snapshot()
            dgpu_e_end = hw.snapshot_dgpu_energy()
            sysman_e_end = sysman.snapshot()
            samples.append(hw.sample(proc.pid))

    proc.wait()
    stop_sampling.set()
    sampler_thread.join(timeout=2.0)

    if proc.returncode != 0:
        os.unlink(json_path) if os.path.exists(json_path) else None
        raise RuntimeError(f"dlio_runner failed (rc={proc.returncode}):\n" + "".join(output_lines[-20:]))

    with open(json_path, "r", encoding="utf-8") as f:
        runner_data = json.load(f)
    os.unlink(json_path)

    res = runner_data["results"][0] if runner_data.get("results") else {}
    window_s = max(1e-6, t_end - t_start)
    rapl_j = rapl.delta_joules(rapl_start, rapl_end) if (rapl_start and rapl_end) else {}
    rapl_w = {k: v / window_s for k, v in rapl_j.items()}
    dgpu_j = {
        k: (dgpu_e_end[k] - dgpu_e_start[k]) / 1e6
        for k in dgpu_e_start
        if k in dgpu_e_end and dgpu_e_end[k] >= dgpu_e_start[k]
    }
    if not dgpu_j and sysman_e_start and sysman_e_end:
        dgpu_j = sysman.delta_joules(sysman_e_start, sysman_e_end)
    dgpu_w = {k: v / window_s for k, v in dgpu_j.items()}

    # Aggregate sampled metrics
    def stats_for(key: str) -> tuple[float | None, float | None]:
        vals = [s[key] for s in samples if key in s]
        if not vals:
            return None, None
        return statistics.mean(vals), max(vals)

    pkg_temp_avg, pkg_temp_max = stats_for("pkg_temp_c")
    dram_temp_avg, dram_temp_max = stats_for("dram_temp_c")
    fan_avg, fan_max = stats_for("fan_rpm")
    rss_vals = [s["proc_rss_mb"] for s in samples if "proc_rss_mb" in s]
    rss_start = rss_vals[0] if rss_vals else None
    rss_end = rss_vals[-1] if rss_vals else None
    rss_growth = (rss_end - rss_start) if (rss_start is not None and rss_end is not None) else None

    gpu_freq_stats: dict[str, tuple[float | None, float | None]] = {}
    gpu_throttle_pct: dict[str, float] = {}
    for card in hw.gpu_freq_paths:
        gpu_freq_stats[card] = stats_for(f"gpu_freq_{card}_mhz")
        th_vals = [s[f"gpu_throttle_{card}"] for s in samples if f"gpu_throttle_{card}" in s]
        if th_vals:
            gpu_throttle_pct[card] = 100.0 * sum(th_vals) / len(th_vals)

    dgpu_power_avg: dict[str, float] = {}
    for k in hw.dgpu_power_paths:
        avg_v, _ = stats_for(f"dgpu_power_{k}_w")
        if avg_v is not None:
            dgpu_power_avg[k] = avg_v

    steady_frames = max(1, int(res.get("steady_frames", 1)))
    pkg_j = rapl_j.get("package-0")
    total_dgpu_j = sum(dgpu_j.values()) if dgpu_j else (sum(dgpu_power_avg.values()) * window_s if dgpu_power_avg else 0.0)
    pkg_mj_per_frame = (pkg_j * 1000.0 / steady_frames) if pkg_j is not None else None
    total_sys_mj_per_frame = ((pkg_j + total_dgpu_j) * 1000.0 / steady_frames) if pkg_j is not None else None

    return {
        "config": {
            "points": points,
            "scans": scans,
            "backend": backend,
            "max_threads": max_threads,
            "pin_cores": pin_cores,
            "pace_hz": pace_hz,
        },
        "runner": res,
        "window_s": window_s,
        "rapl_j": rapl_j,
        "rapl_w": rapl_w,
        "dgpu_j": dgpu_j,
        "dgpu_w": dgpu_w if dgpu_w else dgpu_power_avg,
        "pkg_mj_per_frame": pkg_mj_per_frame,
        "total_sys_mj_per_frame": total_sys_mj_per_frame,
        "pkg_temp_avg_c": pkg_temp_avg,
        "pkg_temp_max_c": pkg_temp_max,
        "dram_temp_avg_c": dram_temp_avg,
        "dram_temp_max_c": dram_temp_max,
        "fan_avg_rpm": fan_avg,
        "fan_max_rpm": fan_max,
        "rss_start_mb": rss_start,
        "rss_end_mb": rss_end,
        "rss_growth_mb": rss_growth,
        "gpu_freq_stats": gpu_freq_stats,
        "gpu_throttle_pct": gpu_throttle_pct,
        "num_samples": len(samples),
        "soak_buckets": soak_buckets,
    }


def fmt(v: float | None, spec: str = ".2f", suffix: str = "") -> str:
    if v is None:
        return "—"
    return f"{v:{spec}}{suffix}"


def detect_cpu_model() -> str:
    txt = read_text("/proc/cpuinfo") or ""
    for line in txt.splitlines():
        if line.lower().startswith("model name"):
            return line.split(":", 1)[1].strip()
    return platform.processor() or "Unknown CPU"


def render_markdown(
    host_info: dict[str, Any],
    idle: dict[str, Any],
    records: list[dict[str, Any]],
) -> str:
    lines: list[str] = []
    lines.append(f"# DLIO oneAPI System Profile — {host_info['cpu_model']} ({host_info['hostname']})")
    lines.append("")
    lines.append(f"**Captured:** {host_info['timestamp']}")
    lines.append(f"**Kernel:** `{host_info['kernel']}` | **RAPL Available:** `{host_info['rapl_available']}`")
    if idle["rapl_w"]:
        idle_str = ", ".join(f"{k}={v:.2f} W" for k, v in idle["rapl_w"].items())
        if idle.get("dgpu_w"):
            idle_str += ", " + ", ".join(f"{k}={v:.2f} W" for k, v in idle["dgpu_w"].items())
        lines.append(f"**Idle Baseline ({idle['duration_s']:.1f} s):** {idle_str} | PkgTemp={fmt(idle['pkg_temp_c'], '.1f', ' °C')} | DRAMTemp={fmt(idle['dram_temp_c'], '.1f', ' °C')}")
    else:
        lines.append(f"**Idle Baseline ({idle['duration_s']:.1f} s):** PkgTemp={fmt(idle['pkg_temp_c'], '.1f', ' °C')} | DRAMTemp={fmt(idle['dram_temp_c'], '.1f', ' °C')} *(run with `sudo -A` for RAPL power)*")
    lines.append("")

    # Group by (points, pace_hz)
    groups: list[tuple[int, float]] = []
    for r in records:
        key = (r["config"]["points"], r["config"]["pace_hz"])
        if key not in groups:
            groups.append(key)

    for pts, pace_hz in groups:
        mode_lbl = f"Real-Time Paced @ {pace_hz:.0f} Hz" if pace_hz > 0 else "Unpaced Max-Throughput Soak"
        lines.append(f"## {pts // 1024}k pts/scan — {mode_lbl}")
        lines.append("")
        lines.append(
            "| Config | Mean (ms) | p50 / p95 / p99 / Max (ms) | CPU Cores | Pkg W (Core / Uncore / DRAM) | mJ / Frame | Pkg Temp Avg/Peak (°C) | GPU MHz (Avg/Peak) | Peak RSS (MB) | RSS Δ (MB) | Miss (10Hz/20Hz) |"
        )
        lines.append(
            "| :--- | ---: | :---: | ---: | :---: | ---: | :---: | :---: | ---: | ---: | :---: |"
        )
        for rec in records:
            if (rec["config"]["points"], rec["config"]["pace_hz"]) != (pts, pace_hz):
                continue
            cfg = rec["config"]
            run = rec["runner"]
            cap_str = f" [{cfg['max_threads']}T-pin]" if cfg["max_threads"] > 0 and cfg["pin_cores"] else (
                f" [{cfg['max_threads']}T]" if cfg["max_threads"] > 0 else ""
            )
            label = f"{run.get('backend_name', cfg['backend'])}{cap_str}"
            lat_str = f"{run.get('p50_ms', 0):.2f} / {run.get('p95_ms', 0):.2f} / {run.get('p99_ms', 0):.2f} / {run.get('max_ms', 0):.2f}"
            rw = rec["rapl_w"]
            if rw:
                pkg_w = fmt(rw.get("package-0"), ".1f")
                cor_w = fmt(rw.get("core"), ".1f")
                unc_w = fmt(rw.get("uncore"), ".1f")
                drm_w = fmt(rw.get("dram"), ".1f")
                pwr_str = f"**{pkg_w} W** ({cor_w} / {unc_w} / {drm_w})"
                if rec["dgpu_w"]:
                    dgpu_sum = sum(rec["dgpu_w"].values())
                    pwr_str += f" + dGPU {dgpu_sum:.1f} W"
            else:
                pwr_str = "—"

            mj = rec["total_sys_mj_per_frame"] if rec["dgpu_w"] else rec["pkg_mj_per_frame"]
            temp_str = f"{fmt(rec['pkg_temp_avg_c'], '.1f')} / {fmt(rec['pkg_temp_max_c'], '.1f')}"
            if rec["gpu_freq_stats"]:
                first_card = next(iter(rec["gpu_freq_stats"]))
                f_avg, f_max = rec["gpu_freq_stats"][first_card]
                gpu_str = f"{fmt(f_avg, '.0f')} / {fmt(f_max, '.0f')}"
                th = rec["gpu_throttle_pct"].get(first_card, 0.0)
                if th > 0.0:
                    gpu_str += f" (thr {th:.0f}%)"
            else:
                gpu_str = "—"
            miss_str = f"{run.get('deadline_misses_10hz', 0)} / {run.get('deadline_misses_20hz', 0)}"
            lines.append(
                f"| {label} | {run.get('avg_total_ms', 0):.2f} | {lat_str} | {run.get('avg_cpu_cores', 0):.2f}c | "
                f"{pwr_str} | {fmt(mj, '.1f')} | {temp_str} | {gpu_str} | {run.get('peak_rss_mb', 0):.1f} | "
                f"{fmt(rec['rss_growth_mb'], '+.1f')} | {miss_str} |"
            )
        lines.append("")
        # If any record in this group has 15s soak time-series buckets, render them
        for rec in records:
            if (rec["config"]["points"], rec["config"]["pace_hz"]) != (pts, pace_hz):
                continue
            buckets = rec.get("soak_buckets") or []
            if not buckets:
                continue
            cfg = rec["config"]
            run = rec["runner"]
            cap_str = f" [{cfg['max_threads']}T-pin]" if cfg["max_threads"] > 0 and cfg["pin_cores"] else ""
            lines.append(f"### Time-Series Stability (15 s buckets) — {run.get('backend_name', cfg['backend'])}{cap_str}")
            lines.append("")
            lines.append("| Elapsed (s) | Frames | Mean (ms) | p95 (ms) | p99 (ms) | Max (ms) | Pkg W | dGPU W | Pkg Temp (°C) | GPU MHz | RSS (MB) |")
            lines.append("| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |")
            for b in buckets:
                lines.append(
                    f"| {b['t_s']:.1f} | {b['frames']} | {b['mean_ms']:.2f} | {b['p95_ms']:.2f} | "
                    f"{b['p99_ms']:.2f} | {b['max_ms']:.2f} | {fmt(b['pkg_w'], '.1f')} | "
                    f"{fmt(b['dgpu_w'], '.1f')} | {fmt(b['pkg_temp_c'], '.1f')} | "
                    f"{fmt(b['gpu_mhz'], '.0f')} | {fmt(b['rss_mb'], '.1f')} |"
                )
            lines.append("")

    return "\n".join(lines) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description="System-level profiler for DLIO oneAPI")
    ap.add_argument("--runner", default="./build/dlio_runner", help="Path to dlio_runner binary")
    ap.add_argument("--setvars", default="/opt/intel/oneapi/setvars.sh", help="Path to oneAPI setvars.sh")
    ap.add_argument("--points", type=int, nargs="+", default=[65536, 131072], help="Point counts to profile")
    ap.add_argument("--scans", type=int, default=60, help="Scans per case (default: 60)")
    ap.add_argument("--soak-sec", type=float, default=0.0, help="Sustained soak duration in seconds (loops over --scans)")
    ap.add_argument("--modes", nargs="+", choices=["unpaced", "paced10"], default=["unpaced", "paced10"])
    ap.add_argument("--backends", nargs="+", default=["cpu_all", "cpu_2t", "oneapi_gpu"], help="Backends to profile")
    ap.add_argument("--cooldown", type=float, default=3.0, help="Cooldown seconds between runs")
    ap.add_argument("--include-igpu1", action="store_true", help="Also profile oneapi_gpu_1 if present")
    ap.add_argument("--include-opencl-cpu", action="store_true", help="Also profile oneapi_cpu")
    ap.add_argument("--out", default="", help="Optional Markdown output path")
    ap.add_argument("--json-out", default="", help="Optional raw JSON output path")
    args = ap.parse_args()

    rapl = RaplReader()
    sysman = SysmanPowerReader()
    hw = HwTelemetryDiscovery()
    print(f"[profile_system] Host: {socket.gethostname()} | CPU: {detect_cpu_model()}")
    print(f"[profile_system] RAPL domains: {list(rapl.domains.keys()) if rapl.available else 'UNAVAILABLE (run with sudo -A)'}")
    print(
        f"[profile_system] GPU freq sysfs: {hw.gpu_freq_paths} | "
        f"Sysman dGPU card power: {list(sysman.domains.keys())} | "
        f"hwmon dGPU power: {list(hw.dgpu_power_paths.keys()) or list(hw.dgpu_energy_paths.keys())}"
    )

    print("[profile_system] Measuring 2.0s idle baseline...")
    idle = measure_idle(rapl, sysman, hw, 2.0)
    print(f"[profile_system] Idle: rapl_w={idle['rapl_w']} dgpu_w={idle['dgpu_w']} pkg_temp={idle['pkg_temp_c']}")

    # Matrix of (backend, max_threads, pin_cores)
    cases: list[tuple[str, int, bool]] = []
    for b in args.backends:
        if b == "cpu_all":
            cases.append(("cpu_all", 0, False))
        elif b == "cpu_2t":
            cases.append(("cpu_2t", 2, True))
        elif b == "oneapi_cpu":
            cases.append(("oneapi_cpu", 0, False))
        else:
            cases.append((b, 2, True))
    if args.include_igpu1 and ("oneapi_gpu_1", 2, True) not in cases:
        cases.append(("oneapi_gpu_1", 2, True))
    if args.include_opencl_cpu and ("oneapi_cpu", 0, False) not in cases:
        cases.append(("oneapi_cpu", 0, False))

    records: list[dict[str, Any]] = []
    for pts in args.points:
        for mode in args.modes:
            pace_hz = 10.0 if mode == "paced10" else 0.0
            for backend, mt, pin in cases:
                print(
                    f"[profile_system] Running {pts // 1024}k | {mode} | backend={backend} "
                    f"max_threads={mt} pin={pin} scans={args.scans}..."
                )
                rec = run_profiled_case(
                    runner_bin=args.runner,
                    oneapi_setvars=args.setvars,
                    points=pts,
                    scans=args.scans,
                    backend=backend,
                    max_threads=mt,
                    pin_cores=pin,
                    pace_hz=pace_hz,
                    rapl=rapl,
                    sysman=sysman,
                    hw=hw,
                    soak_sec=args.soak_sec,
                )
                records.append(rec)
                if args.cooldown > 0:
                    time.sleep(args.cooldown)

    host_info = {
        "hostname": socket.gethostname(),
        "cpu_model": detect_cpu_model(),
        "kernel": platform.release(),
        "timestamp": datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M:%S UTC"),
        "rapl_available": rapl.available,
    }
    md = render_markdown(host_info, idle, records)
    print("\n" + md)

    if args.out:
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.out).write_text(md, encoding="utf-8")
        print(f"[profile_system] Wrote Markdown report to {args.out}")
    if args.json_out:
        Path(args.json_out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.json_out).write_text(
            json.dumps({"host": host_info, "idle": idle, "records": records}, indent=2),
            encoding="utf-8",
        )
        print(f"[profile_system] Wrote JSON report to {args.json_out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
