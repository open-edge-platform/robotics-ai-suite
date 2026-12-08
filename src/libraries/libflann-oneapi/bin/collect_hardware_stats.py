#!/usr/bin/env python3
"""Sample Linux hardware telemetry while running a command."""

from __future__ import annotations

import argparse
import datetime
import json
import os
import pathlib
import platform
import shutil
import signal
import subprocess
import sys
import time
from collections import defaultdict
from typing import Any

CPU_SYSFS = pathlib.Path("/sys/devices/system/cpu")
POWERCAP_SYSFS = pathlib.Path("/sys/class/powercap")
DRM_SYSFS = pathlib.Path("/sys/class/drm")
DEVICE_SYSFS = pathlib.Path("/sys/devices")
HWMON_SYSFS = pathlib.Path("/sys/class/hwmon")


def read_text(path: pathlib.Path) -> str | None:
    try:
        return path.read_text().strip()
    except (OSError, UnicodeDecodeError):
        return None


def read_number(path: pathlib.Path) -> float | None:
    value = read_text(path)
    if value is None:
        return None
    try:
        return float(value)
    except ValueError:
        return None


def cpu_model() -> str | None:
    try:
        for line in pathlib.Path("/proc/cpuinfo").read_text().splitlines():
            if line.startswith("model name"):
                return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return None


def cpu_topology() -> dict[int, dict[str, Any]]:
    topology: dict[int, dict[str, Any]] = {}
    for cpu_path in sorted(
        CPU_SYSFS.glob("cpu[0-9]*"), key=lambda path: int(path.name[3:])
    ):
        logical_cpu = int(cpu_path.name[3:])
        entry: dict[str, Any] = {"logical_cpu": logical_cpu}
        for output_name, relative_path in (
            ("package_id", "topology/physical_package_id"),
            ("core_id", "topology/core_id"),
            ("core_type", "topology/core_type"),
        ):
            value = read_number(cpu_path / relative_path)
            if value is not None:
                entry[output_name] = int(value)
        siblings = read_text(cpu_path / "topology/thread_siblings_list")
        if siblings is not None:
            entry["thread_siblings"] = siblings
        topology[logical_cpu] = entry
    return topology


def read_cpu_times() -> dict[int, tuple[int, int]]:
    times: dict[int, tuple[int, int]] = {}
    try:
        lines = pathlib.Path("/proc/stat").read_text().splitlines()
    except OSError:
        return times
    for line in lines:
        fields = line.split()
        if not fields or not fields[0].startswith("cpu") or not fields[0][3:].isdigit():
            continue
        values = [int(value) for value in fields[1:]]
        idle = sum(values[index] for index in (3, 4) if index < len(values))
        times[int(fields[0][3:])] = (sum(values), idle)
    return times


def cpu_frequency_mhz(logical_cpu: int) -> float | None:
    value = read_number(CPU_SYSFS / f"cpu{logical_cpu}/cpufreq/scaling_cur_freq")
    return None if value is None else value / 1000.0


def read_task_times(pid: int) -> dict[int, tuple[int, int]]:
    tasks: dict[int, tuple[int, int]] = {}
    for stat_path in pathlib.Path(f"/proc/{pid}/task").glob("*/stat"):
        value = read_text(stat_path)
        if value is None:
            continue
        try:
            fields = value[value.rfind(")") + 2 :].split()
            tasks[int(stat_path.parent.name)] = (
                int(fields[11]) + int(fields[12]),
                int(fields[36]),
            )
        except (IndexError, ValueError):
            continue
    return tasks


def discover_energy_domains() -> dict[str, dict[str, Any]]:
    domains: dict[str, dict[str, Any]] = {}
    energy_paths = set(POWERCAP_SYSFS.glob("**/energy_uj"))
    energy_paths.update(DEVICE_SYSFS.glob("virtual/powercap/**/energy_uj"))
    for energy_path in sorted(energy_paths):
        domain_path = energy_path.parent
        name = read_text(domain_path / "name") or domain_path.name
        key = name
        suffix = 2
        while key in domains:
            key = f"{name}_{suffix}"
            suffix += 1
        domains[key] = {
            "path": energy_path,
            "max_energy_uj": read_number(domain_path / "max_energy_range_uj"),
        }
    return domains


def read_energy(domains: dict[str, dict[str, Any]]) -> dict[str, float]:
    readings: dict[str, float] = {}
    for name, domain in domains.items():
        value = read_number(domain["path"])
        if value is not None:
            readings[name] = value
    return readings


def discover_gpu_metrics() -> dict[str, tuple[pathlib.Path, float]]:
    metrics: dict[str, tuple[pathlib.Path, float]] = {}
    patterns = (
        ("**/gpu_busy_percent", 1.0),
        ("**/gt_busy_percent", 1.0),
        ("**/gt_cur_freq_mhz", 1.0),
        ("**/rps_cur_freq_mhz", 1.0),
    )
    roots = list(DRM_SYSFS.glob("card[0-9]*"))
    roots.extend(DEVICE_SYSFS.glob("pci*/*/drm/card[0-9]*"))
    for pattern, scale in patterns:
        for path in {candidate for root in roots for candidate in root.glob(pattern)}:
            try:
                key = str(path.resolve().relative_to(DEVICE_SYSFS)).replace("/", ".")
            except ValueError:
                key = str(path)
            metrics[key] = (path, scale)
    return metrics


def discover_gpu_residency() -> dict[str, pathlib.Path]:
    metrics: dict[str, pathlib.Path] = {}
    roots = list(DRM_SYSFS.glob("card[0-9]*"))
    roots.extend(DEVICE_SYSFS.glob("pci*/*/drm/card[0-9]*"))
    for path in {
        candidate for root in roots for candidate in root.glob("**/rc6_residency_ms")
    }:
        try:
            key = str(path.resolve().relative_to(DEVICE_SYSFS)).replace("/", ".")
        except ValueError:
            key = str(path)
        metrics[f"{key}.active_pct"] = path
    return metrics


def read_gpu_metrics(
    metrics: dict[str, tuple[pathlib.Path, float]],
) -> dict[str, float]:
    readings: dict[str, float] = {}
    for name, (path, scale) in metrics.items():
        value = read_number(path)
        if value is not None:
            readings[name] = value * scale
    return readings


def read_gpu_residency(metrics: dict[str, pathlib.Path]) -> dict[str, float]:
    readings: dict[str, float] = {}
    for name, path in metrics.items():
        value = read_number(path)
        if value is not None:
            readings[name] = value
    return readings


def discover_temperatures() -> dict[str, pathlib.Path]:
    sensors: dict[str, pathlib.Path] = {}
    if not HWMON_SYSFS.exists():
        return sensors
    for hwmon in HWMON_SYSFS.glob("hwmon*"):
        device = read_text(hwmon / "name") or hwmon.name
        for input_path in hwmon.glob("temp*_input"):
            stem = input_path.name.removesuffix("_input")
            label = read_text(hwmon / f"{stem}_label") or stem
            sensors[f"{device}.{label}"] = input_path
    return sensors


def read_temperatures(sensors: dict[str, pathlib.Path]) -> dict[str, float]:
    readings: dict[str, float] = {}
    for name, path in sensors.items():
        value = read_number(path)
        if value is not None:
            readings[name] = value / 1000.0
    return readings


def energy_delta(current: float, previous: float, maximum: float | None) -> float:
    if current >= previous:
        return current - previous
    if maximum is not None:
        return maximum - previous + current
    return 0.0


def summarize(
    samples: list[dict[str, Any]], topology: dict[int, dict[str, Any]]
) -> dict[str, Any]:
    logical: dict[int, list[float]] = {cpu: [] for cpu in topology}
    process_logical: dict[int, list[float]] = {cpu: [] for cpu in topology}
    temperatures: dict[str, list[float]] = defaultdict(list)
    power: dict[str, list[float]] = defaultdict(list)
    gpu: dict[str, list[float]] = defaultdict(list)
    process_cpu: list[float] = []

    for sample in samples:
        system_by_cpu = {
            entry["logical_cpu"]: entry["utilization_pct"]
            for entry in sample["cpu"]["active_logical_cpus"]
        }
        process_by_cpu = {
            entry["logical_cpu"]: entry["cpu_pct"]
            for entry in sample["process"]["active_logical_cpus"]
        }
        for cpu in topology:
            logical[cpu].append(system_by_cpu.get(cpu, 0.0))
            process_logical[cpu].append(process_by_cpu.get(cpu, 0.0))
        if sample["process"]["cpu_pct"] is not None:
            process_cpu.append(sample["process"]["cpu_pct"])
        for name, value in sample["temperature_c"].items():
            temperatures[name].append(value)
        for name, value in sample["power_w"].items():
            power[name].append(value)
        for name, value in sample["gpu"].items():
            gpu[name].append(value)

    def stats(values: list[float]) -> dict[str, float]:
        return {
            "mean": sum(values) / len(values),
            "max": max(values),
            "samples": len(values),
        }

    physical_cpus: dict[tuple[int, int], list[int]] = defaultdict(list)
    for cpu, info in topology.items():
        key = (info.get("package_id", 0), info.get("core_id", cpu))
        physical_cpus[key].append(cpu)
    physical: dict[tuple[int, int], list[float]] = defaultdict(list)
    for sample in samples:
        system_by_cpu = {
            entry["logical_cpu"]: entry["utilization_pct"]
            for entry in sample["cpu"]["active_logical_cpus"]
        }
        for key, cpus in physical_cpus.items():
            physical[key].append(
                sum(system_by_cpu.get(cpu, 0.0) for cpu in cpus) / len(cpus)
            )

    return {
        "process_cpu_pct": stats(process_cpu) if process_cpu else None,
        "active_logical_cpus": [
            {"logical_cpu": cpu, **topology.get(cpu, {}), **stats(values)}
            for cpu, values in sorted(logical.items())
            if values and max(values) > 0.0
        ],
        "active_process_cpus": [
            {"logical_cpu": cpu, **topology.get(cpu, {}), **stats(values)}
            for cpu, values in sorted(process_logical.items())
            if values and max(values) > 0.0
        ],
        "active_physical_cores": [
            {"package_id": key[0], "core_id": key[1], **stats(values)}
            for key, values in sorted(physical.items())
        ],
        "temperature_c": {
            name: stats(values) for name, values in sorted(temperatures.items())
        },
        "power_w": {name: stats(values) for name, values in sorted(power.items())},
        "gpu": {name: stats(values) for name, values in sorted(gpu.items())},
    }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Run a command while sampling Linux CPU, power, GPU, and thermal telemetry."
    )
    parser.add_argument(
        "--output", required=True, type=pathlib.Path, help="JSON report path"
    )
    parser.add_argument(
        "--qmassa-output",
        type=pathlib.Path,
        help="optional qmassa JSON-stream sidecar for GPU engine and client statistics",
    )
    parser.add_argument(
        "--interval", type=float, default=0.1, help="sample interval in seconds"
    )
    parser.add_argument(
        "--active-threshold",
        type=float,
        default=1.0,
        help="minimum utilization percentage included in active-core lists",
    )
    parser.add_argument(
        "command", nargs=argparse.REMAINDER, help="command following --"
    )
    args = parser.parse_args()
    if args.command and args.command[0] == "--":
        args.command = args.command[1:]
    if not args.command:
        parser.error("a command is required after --")
    if args.interval <= 0:
        parser.error("--interval must be positive")
    return args


def main() -> int:
    args = parse_args()
    topology = cpu_topology()
    energy_domains = discover_energy_domains()
    gpu_metrics = discover_gpu_metrics()
    gpu_residency = discover_gpu_residency()
    temperature_sensors = discover_temperatures()
    clock_ticks = os.sysconf("SC_CLK_TCK")
    initial_temperatures = read_temperatures(temperature_sensors)

    started_at = datetime.datetime.now(datetime.timezone.utc)
    started = time.monotonic()
    process = subprocess.Popen(args.command)
    qmassa_process = None
    qmassa_start_error = None
    qmassa_command = shutil.which("qmassa")
    if args.qmassa_output is not None and qmassa_command is not None:
        args.qmassa_output.parent.mkdir(parents=True, exist_ok=True)
        args.qmassa_output.unlink(missing_ok=True)
        try:
            qmassa_process = subprocess.Popen(
                [
                    qmassa_command,
                    "--no-tui",
                    "--pid",
                    str(process.pid),
                    "--ms-interval",
                    str(max(1, round(args.interval * 1000.0))),
                    "--to-json",
                    str(args.qmassa_output),
                ],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.PIPE,
                text=True,
            )
        except OSError as error:
            qmassa_start_error = str(error)
    previous_time = started
    previous_cpu = read_cpu_times()
    previous_tasks = read_task_times(process.pid)
    initial_energy = read_energy(energy_domains)
    previous_energy = initial_energy
    initial_gpu_metrics = read_gpu_metrics(gpu_metrics)
    initial_gpu_residency = read_gpu_residency(gpu_residency)
    previous_gpu_residency = initial_gpu_residency
    samples: list[dict[str, Any]] = []
    next_sample = started + args.interval

    try:
        while True:
            delay = next_sample - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            if process.poll() is not None:
                break
            now = time.monotonic()
            current_cpu = read_cpu_times()
            current_tasks = read_task_times(process.pid)
            current_energy = read_energy(energy_domains)
            current_gpu_residency = read_gpu_residency(gpu_residency)
            elapsed = now - previous_time

            active_cpus = []
            for logical_cpu, (total, idle) in sorted(current_cpu.items()):
                if logical_cpu not in previous_cpu:
                    continue
                previous_total, previous_idle = previous_cpu[logical_cpu]
                total_delta = total - previous_total
                idle_delta = idle - previous_idle
                utilization = (
                    0.0
                    if total_delta <= 0
                    else 100.0 * (total_delta - idle_delta) / total_delta
                )
                if utilization >= args.active_threshold:
                    entry = {
                        "logical_cpu": logical_cpu,
                        "utilization_pct": utilization,
                    }
                    frequency = cpu_frequency_mhz(logical_cpu)
                    if frequency is not None:
                        entry["frequency_mhz"] = frequency
                    active_cpus.append(entry)

            active_process_cpus: dict[int, float] = defaultdict(float)
            process_ticks = 0
            for task, (ticks, logical_cpu) in current_tasks.items():
                previous = previous_tasks.get(task)
                if previous is None:
                    continue
                delta = max(0, ticks - previous[0])
                process_ticks += delta
                active_process_cpus[logical_cpu] += (
                    100.0 * delta / (clock_ticks * elapsed)
                )

            power_w = {}
            for name, current in current_energy.items():
                if name not in previous_energy:
                    continue
                delta_uj = energy_delta(
                    current,
                    previous_energy[name],
                    energy_domains[name]["max_energy_uj"],
                )
                power_w[name] = delta_uj / 1_000_000.0 / elapsed

            gpu = read_gpu_metrics(gpu_metrics)
            for name, current in current_gpu_residency.items():
                if name not in previous_gpu_residency:
                    continue
                idle_ms = max(0.0, current - previous_gpu_residency[name])
                gpu[name] = max(
                    0.0, min(100.0, 100.0 * (1.0 - idle_ms / (elapsed * 1000.0)))
                )

            samples.append(
                {
                    "elapsed_s": now - started,
                    "cpu": {"active_logical_cpus": active_cpus},
                    "process": {
                        "cpu_pct": 100.0 * process_ticks / (clock_ticks * elapsed),
                        "active_logical_cpus": [
                            {"logical_cpu": cpu, "cpu_pct": value}
                            for cpu, value in sorted(active_process_cpus.items())
                            if value >= args.active_threshold
                        ],
                    },
                    "power_w": power_w,
                    "gpu": gpu,
                    "temperature_c": read_temperatures(temperature_sensors),
                }
            )
            previous_time = now
            previous_cpu = current_cpu
            previous_tasks = current_tasks
            previous_energy = current_energy
            previous_gpu_residency = current_gpu_residency
            next_sample += args.interval
            while next_sample <= now:
                next_sample += args.interval
    except KeyboardInterrupt:
        process.terminate()
        process.wait()
        return_code = 130
    else:
        return_code = process.wait()

    qmassa_result: dict[str, Any]
    if qmassa_process is None:
        qmassa_result = {
            "available": False,
            "output": str(args.qmassa_output)
            if args.qmassa_output is not None
            else None,
            "reason": (
                "qmassa was not requested"
                if args.qmassa_output is None
                else qmassa_start_error or "qmassa was not found in PATH"
            ),
        }
    else:
        if qmassa_process.poll() is None:
            qmassa_process.send_signal(signal.SIGINT)
        try:
            _, qmassa_stderr = qmassa_process.communicate(timeout=5.0)
        except subprocess.TimeoutExpired:
            qmassa_process.kill()
            _, qmassa_stderr = qmassa_process.communicate()
        qmassa_samples = 0
        try:
            with args.qmassa_output.open() as stream:
                qmassa_samples = max(0, sum(1 for line in stream if line.strip()) - 2)
        except OSError:
            pass
        qmassa_result = {
            "available": qmassa_samples > 0,
            "output": str(args.qmassa_output),
            "samples": qmassa_samples,
            "return_code": qmassa_process.returncode,
            "reason": None
            if qmassa_samples > 0
            else qmassa_stderr.strip() or "qmassa produced no samples",
        }

    duration = time.monotonic() - started
    summary = summarize(samples, topology)
    availability = {
        "cpu_utilization": {
            "detected": bool(topology),
            "available": bool(summary["active_logical_cpus"]),
            "source": "/proc/stat",
        },
        "process_cpu": {
            "detected": True,
            "available": summary["process_cpu_pct"] is not None,
            "source": f"/proc/{process.pid}/task/*/stat",
        },
        "power": {
            "detected": bool(energy_domains),
            "readable": bool(initial_energy),
            "available": bool(summary["power_w"]),
            "source": "Linux powercap energy_uj counters",
            "reason": (
                None
                if summary["power_w"]
                else "The command completed before two power samples were captured"
                if initial_energy
                else "Powercap domains exist but energy_uj is not readable"
                if energy_domains
                else "No Linux powercap energy domains were found"
            ),
        },
        "gpu": {
            "detected": bool(gpu_metrics or gpu_residency),
            "readable": bool(initial_gpu_metrics or initial_gpu_residency),
            "available": bool(summary["gpu"]),
            "source": "DRM busy/frequency gauges and RC6 residency deltas",
            "reason": (
                None
                if summary["gpu"]
                else "No GPU sample was captured"
                if initial_gpu_metrics or initial_gpu_residency
                else "DRM metrics were found but are not readable"
                if gpu_metrics or gpu_residency
                else "No DRM utilization, residency, or frequency counters were found"
            ),
        },
        "temperature": {
            "detected": bool(temperature_sensors),
            "readable": bool(initial_temperatures),
            "available": bool(summary["temperature_c"]),
            "source": "/sys/class/hwmon/hwmon*/temp*_input",
        },
    }
    report = {
        "schema_version": 1,
        "command": args.command,
        "return_code": return_code,
        "started_at": started_at.isoformat(),
        "duration_s": duration,
        "sample_interval_s": args.interval,
        "active_threshold_pct": args.active_threshold,
        "host": {
            "hostname": platform.node(),
            "kernel": platform.release(),
            "platform": platform.platform(),
            "cpu_model": cpu_model(),
            "logical_cpu_count": os.cpu_count(),
            "cpu_topology": [topology[cpu] for cpu in sorted(topology)],
        },
        "availability": availability,
        "qmassa": qmassa_result,
        "summary": summary,
        "samples": samples,
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(
        f"hardware telemetry: {len(samples)} samples written to {args.output}",
        file=sys.stderr,
    )
    for metric in ("power", "gpu"):
        if not availability[metric]["available"]:
            print(
                f"hardware telemetry: {metric} unavailable: {availability[metric]['reason']}",
                file=sys.stderr,
            )
    return return_code


if __name__ == "__main__":
    raise SystemExit(main())
