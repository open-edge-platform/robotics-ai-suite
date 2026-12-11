// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

import { promises as fs, readFileSync } from 'node:fs';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import os from 'node:os';
import path from 'node:path';

// Backend API for the KVM Config Tool.
//
// This module has no third-party dependencies so that it can run at install
// time with plain Node.js (see server/index.mjs). It is also loaded by
// vite.config.js so that `npm run dev` serves the same API.

const execFileAsync = promisify(execFile);

async function safeReadText(filePath) {
  try {
    return await fs.readFile(filePath, 'utf8');
  } catch {
    return '';
  }
}

async function safeExec(command, args) {
  try {
    const { stdout } = await execFileAsync(command, args, { maxBuffer: 4 * 1024 * 1024 });
    return stdout;
  } catch {
    return '';
  }
}

function parsePciDevices(output) {
  const lines = output.split('\n').map((line) => line.trim()).filter(Boolean);
  return lines
    .map((line) => {
      const match = line.match(/^([0-9a-fA-F]{4}:[0-9a-fA-F]{2}:[0-9a-fA-F]{2}\.[0-7])\s+(.+)$/);
      if (!match) {
        return null;
      }

      const [, address, rawDescription] = match;
      const cleanedDescription = rawDescription.replace(/\s+\(rev\s+[0-9a-fA-F]+\)$/i, '').trim();
      const idMatch = cleanedDescription.match(/\[([0-9a-fA-F]{4}:[0-9a-fA-F]{4})\]\s*$/);
      const identifier = idMatch ? idMatch[1] : '';

      return {
        address,
        description: cleanedDescription,
        identifier,
        label: `${address} ${cleanedDescription}`
      };
    })
    .filter(Boolean);
}

function parseMeminfo(text) {
  const meminfo = {};
  for (const line of text.split('\n')) {
    const match = line.match(/^([^:]+):\s+(\d+)\s+kB$/);
    if (match) {
      meminfo[match[1]] = Number(match[2]) * 1024;
    }
  }
  return meminfo;
}

function mapCoreType(value) {
  const normalized = String(value || '').trim().toLowerCase();

  if (!normalized) {
    return 'unknown';
  }

  if (['2', 'core', 'performance', 'p-core', 'pcore', 'p'].includes(normalized)) {
    return 'p';
  }

  if (['1', 'atom', 'efficiency', 'e-core', 'ecore', 'e'].includes(normalized)) {
    return 'e';
  }

  if (['3', 'lpe', 'low-power', 'lowpower', 'low power'].includes(normalized)) {
    return 'lpe';
  }
  return 'unknown';
}

function bucketCoreTypes(cpuIdsByType) {
  return {
    pCores: {
      count: cpuIdsByType.p.length,
      cpus: cpuIdsByType.p
    },
    eCores: {
      count: cpuIdsByType.e.length,
      cpus: cpuIdsByType.e
    },
    lpeCores: {
      count: cpuIdsByType.lpe.length,
      cpus: cpuIdsByType.lpe
    },
    unknownCores: {
      count: cpuIdsByType.unknown.length,
      cpus: cpuIdsByType.unknown
    }
  };
}

function normalizeLscpu(rows) {
  const output = {};
  for (const row of rows) {
    if (row.field) {
      output[row.field.replace(/:$/, '')] = row.data;
    }
  }
  return output;
}

function parseCpuSetText(text) {
  const ids = new Set();
  for (const token of String(text || '').trim().split(',')) {
    const m = token.trim().match(/^(\d+)(?:-(\d+))?$/);
    if (!m) continue;
    const start = Number(m[1]);
    const end = Number(m[2] !== undefined ? m[2] : m[1]);
    for (let i = start; i <= end; i++) ids.add(i);
  }
  return [...ids].sort((a, b) => a - b);
}

async function readCoreTypes() {
  const cpuRoot = '/sys/devices/system/cpu';
  const cpuIdsByType = { p: [], e: [], lpe: [], unknown: [] };

  try {
    // Enumerate all online CPUs
    const dirEntries = await fs.readdir(cpuRoot, { withFileTypes: true });
    const allCpuIds = dirEntries
      .filter(e => e.isDirectory() && /^cpu\d+$/.test(e.name))
      .map(e => Number(e.name.slice(3)))
      .sort((a, b) => a - b);

    if (allCpuIds.length === 0) throw new Error('no cpus');

    // Per-CPU: taskset-pinned CPUID leaf 0x1A + L3 presence check
    const perCpu = await Promise.all(allCpuIds.map(async (cpu) => {
      const [cpuidOut, hasL3] = await Promise.all([
        safeExec('taskset', ['-c', String(cpu), 'cpuid', '-l', '0x1a', '-1']),
        fs.access(`${cpuRoot}/cpu${cpu}/cache/index3`).then(() => true).catch(() => false)
      ]);
      const typeLine = cpuidOut.split('\n').find(l => /core type\s*=/i.test(l)) || '';
      let cpuidType = null;
      if (/Intel Core/i.test(typeLine)) {
        cpuidType = 'p';
      } else if (/Intel Atom/i.test(typeLine)) {
        cpuidType = hasL3 ? 'e' : 'lpe';
      }
      return { cpu, cpuidType, hasL3 };
    }));

    const cpuidHits = perCpu.filter(r => r.cpuidType !== null);
    const cpuidMiss = perCpu.filter(r => r.cpuidType === null);

    if (cpuidHits.length > 0) {
      // For CPUs CPUID couldn't classify, supplement with ACPI CPPC highest_perf
      let pCorePerf;
      const cppcMap = {};

      if (cpuidMiss.length > 0) {
        await Promise.all(allCpuIds.map(async (cpu) => {
          const text = await safeReadText(`/sys/bus/cpu/devices/cpu${cpu}/acpi_cppc/highest_perf`);
          const val = Number(text.trim());
          if (Number.isFinite(val) && val > 0) cppcMap[cpu] = val;
        }));

        const cpuidPCpus = cpuidHits.filter(r => r.cpuidType === 'p').map(r => r.cpu);
        pCorePerf = cpuidPCpus.length > 0
          ? cppcMap[cpuidPCpus[0]]
          : (Object.keys(cppcMap).length > 0 ? Math.max(...Object.values(cppcMap)) : undefined);
      }

      const finalIds = { p: [], e: [], lpe: [], unknown: [] };
      for (const { cpu, cpuidType, hasL3 } of perCpu) {
        if (cpuidType !== null) {
          finalIds[cpuidType].push(cpu);
        } else {
          const perf = cppcMap[cpu];
          if (perf === undefined) {
            finalIds.unknown.push(cpu);
          } else if (pCorePerf !== undefined && perf >= pCorePerf) {
            finalIds.p.push(cpu);
          } else if (hasL3) {
            finalIds.e.push(cpu);
          } else {
            finalIds.lpe.push(cpu);
          }
        }
      }

      const usedCppc = cpuidMiss.length > 0 && Object.keys(cppcMap).length > 0;
      return {
        ...bucketCoreTypes(finalIds),
        detection: {
          source: usedCppc ? 'cpuid:leaf 0x1a + acpi-cppc' : 'cpuid:leaf 0x1a',
          status: 'detected',
          message: usedCppc
            ? 'Hybrid core types detected per core via CPUID leaf 0x1A and ACPI CPPC.'
            : 'Hybrid core types detected per core via CPUID leaf 0x1A.',
          msgKey: 'hardware.detection.cpuid'
        }
      };
    }
  } catch {
    // Fallback to sysfs below.
  }

  try {
    const entries = await fs.readdir(cpuRoot, { withFileTypes: true });
    const cpuDirs = entries
      .filter((entry) => entry.isDirectory() && /^cpu\d+$/.test(entry.name))
      .map((entry) => Number(entry.name.slice(3)))
      .sort((left, right) => left - right);

    let detectedCount = 0;
    for (const cpuId of cpuDirs) {
      const coreTypePath = `${cpuRoot}/cpu${cpuId}/topology/core_type`;
      const coreTypeValue = (await safeReadText(coreTypePath)).trim();
      const bucket = mapCoreType(coreTypeValue);
      if (coreTypeValue) {
        detectedCount += 1;
      }
      cpuIdsByType[bucket].push(cpuId);
    }

    return {
      ...bucketCoreTypes(cpuIdsByType),
      detection: {
        source: 'sysfs:/sys/devices/system/cpu/cpu*/topology/core_type',
        status: detectedCount > 0 ? 'detected' : 'degraded',
        message: detectedCount > 0
          ? 'Hybrid core types detected via sysfs core_type.'
          : 'Core types could not be identified via CPUID or sysfs on this system; falling back to unknown.',
        msgKey: detectedCount > 0 ? 'hardware.detection.sysfs' : 'hardware.detection.degraded'
      }
    };
  } catch {
    return {
      ...bucketCoreTypes(cpuIdsByType),
      detection: {
        source: 'sysfs:/sys/devices/system/cpu/cpu*/topology/core_type',
        status: 'error',
        message: 'Failed to read CPU topology; P/E/LPE information is unavailable.',
        msgKey: 'hardware.detection.error'
      }
    };
  }
}

async function getHardwareInfo() {
  const [cpuinfoText, meminfoText, lscpuOutput, lsblkOutput, lspciOutput, unameOutput, coreTypeInfo, currentCmdline, ipBridgeOutput] = await Promise.all([
    safeReadText('/proc/cpuinfo'),
    safeReadText('/proc/meminfo'),
    safeExec('lscpu', ['-J']),
    safeExec('lsblk', ['-J', '-b', '-o', 'NAME,MODEL,SIZE,TYPE,MOUNTPOINT,ROTA,TRAN,STATE']),
    safeExec('lspci', ['-Dnn']),
    safeExec('uname', ['-r']),
    readCoreTypes(),
    safeReadText('/proc/cmdline'),
    safeExec('ip', ['-j', 'link', 'show', 'type', 'bridge'])
  ]);

  const lscpuJson = lscpuOutput ? JSON.parse(lscpuOutput) : { lscpu: [] };
  const lscpu = normalizeLscpu(lscpuJson.lscpu ?? []);
  const meminfo = parseMeminfo(meminfoText);
  const modelName = (cpuinfoText.match(/^model name\s*:\s*(.+)$/m) || [])[1] || lscpu['Model name'] || 'Unknown CPU';
  const vendorId = (cpuinfoText.match(/^vendor_id\s*:\s*(.+)$/m) || [])[1] || lscpu['Vendor ID'] || 'Unknown';

  let disks = [];
  if (lsblkOutput) {
    const lsblkJson = JSON.parse(lsblkOutput);
    disks = (lsblkJson.blockdevices ?? [])
      .filter((device) => device.type === 'disk')
      .map((device) => ({
        name: device.name,
        model: device.model || 'Unknown',
        sizeBytes: Number(device.size || 0),
        mountpoint: device.mountpoint || '',
        rotational: device.rota === true || device.rota === 1,
        transport: device.tran || 'unknown',
        state: device.state || 'unknown'
      }));
  }

  const pciDevices = parsePciDevices(lspciOutput || '');

  return {
    generatedAt: new Date().toISOString(),
    kernelVersion: unameOutput.trim(),
    currentCmdline: currentCmdline.trim(),
    cpu: {
      model: modelName,
      vendor: vendorId,
      architecture: lscpu.Architecture || 'unknown',
      logicalCpus: Number(lscpu['CPU(s)'] || 0),
      sockets: Number(lscpu['Socket(s)'] || 0),
      coresPerSocket: Number(lscpu['Core(s) per socket'] || 0),
      threadsPerCore: Number(lscpu['Thread(s) per core'] || 0),
      totalPhysicalCores:
        Number(lscpu['Socket(s)'] || 0) > 0 && Number(lscpu['Core(s) per socket'] || 0) > 0
          ? Number(lscpu['Socket(s)']) * Number(lscpu['Core(s) per socket'])
          : 0,
      ...coreTypeInfo
    },
    memory: {
      totalBytes: meminfo.MemTotal || 0,
      availableBytes: meminfo.MemAvailable || 0
    },
    disks,
    pciDevices,
    // Devices in the same IOMMU group as the iGPU (00:02.0) that are not host/PCI
    // bridges and are not the iGPU itself.  These must all be passed through together.
    // Empty when IOMMU is disabled or no iGPU is present.
    igpuIommuGroup: await (async () => {
      const igpuAddr = '0000:00:02.0';
      const groupDir = `/sys/bus/pci/devices/${igpuAddr}/iommu_group/devices`;
      try {
        const entries = await fs.readdir(groupDir);
        const companions = [];
        for (const entry of entries) {
          if (entry === igpuAddr) continue;
          const classText = (await safeReadText(`/sys/bus/pci/devices/${entry}/class`)).trim();
          const classHigh = parseInt(classText, 16) >> 16;
          if (classHigh === 0x06) continue; // host bridge / PCI-PCI bridge
          companions.push(entry.replace(/^0000:/i, ''));
        }
        return companions;
      } catch { return []; }
    })(),
    bridges: (() => {
      try {
        const parsed = JSON.parse(ipBridgeOutput || '[]');
        return (Array.isArray(parsed) ? parsed : []).map((iface) => iface.ifname).filter(Boolean);
      } catch { return []; }
    })(),
    hugepages: {
      free1g: Number((await safeReadText('/sys/kernel/mm/hugepages/hugepages-1048576kB/free_hugepages')).trim() || 0),
      total1g: Number((await safeReadText('/sys/kernel/mm/hugepages/hugepages-1048576kB/nr_hugepages')).trim() || 0),
      free2m: Number((await safeReadText('/sys/kernel/mm/hugepages/hugepages-2048kB/free_hugepages')).trim() || 0),
      total2m: Number((await safeReadText('/sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages')).trim() || 0)
    }
  };
}

async function safeStat(targetPath) {
  try {
    return await fs.stat(targetPath);
  } catch {
    return null;
  }
}

function normalizeHostPath(inputPath) {
  if (!inputPath || !inputPath.trim()) {
    return '/';
  }

  const raw = inputPath.trim();
  if (path.isAbsolute(raw)) {
    return path.normalize(raw);
  }
  return path.normalize(path.join('/', raw));
}

async function listHostDirectory(dirPath) {
  const resolved = normalizeHostPath(dirPath);
  const stat = await safeStat(resolved);
  if (!stat || !stat.isDirectory()) {
    throw new Error(`Directory not found: ${resolved}`);
  }

  const entries = await fs.readdir(resolved, { withFileTypes: true });
  const mapped = entries
    .map((entry) => {
      const fullPath = path.join(resolved, entry.name);
      const isDirectory = entry.isDirectory();
      const isYaml = /\.(yaml|yml)$/i.test(entry.name);
      return {
        name: entry.name,
        fullPath,
        kind: isDirectory ? 'dir' : (isYaml ? 'yaml' : 'file')
      };
    })
    .filter((entry) => entry.kind === 'dir' || entry.kind === 'yaml')
    .sort((left, right) => {
      if (left.kind !== right.kind) {
        return left.kind === 'dir' ? -1 : 1;
      }
      return left.name.localeCompare(right.name);
    });

  const parentDir = resolved === '/' ? null : path.dirname(resolved);
  return {
    currentDir: resolved,
    parentDir,
    entries: mapped
  };
}

async function readHostYamlFile(filePath) {
  const resolved = normalizeHostPath(filePath);
  if (!/\.(yaml|yml)$/i.test(resolved)) {
    throw new Error('Only .yaml or .yml files are allowed.');
  }

  const stat = await safeStat(resolved);
  if (!stat || !stat.isFile()) {
    throw new Error(`File not found: ${resolved}`);
  }

  const text = await fs.readFile(resolved, 'utf8');
  return {
    filePath: resolved,
    fileName: path.basename(resolved),
    content: text
  };
}

async function readJsonBody(req) {
  const chunks = [];
  for await (const chunk of req) {
    chunks.push(chunk);
  }
  const raw = Buffer.concat(chunks).toString('utf8').trim();
  if (!raw) {
    return {};
  }
  return JSON.parse(raw);
}

function normalizeRulesInput(input) {
  const groups = ['guest', 'robotics', 'realtime'];
  const normalized = {};
  for (const group of groups) {
    const source = input?.[group] ?? {};
    normalized[group] = {
      admissionMode: String(source.admissionMode || 'allow-by-rule'),
      matchType: String(source.matchType || 'command-line'),
      matchValue: String(source.matchValue || '').trim(),
      targetSlice: group === 'realtime' ? '' : `${group}.slice`,
      scheduler: String(source.scheduler || ''),
      applyToExistingProcesses: Boolean(source.applyToExistingProcesses),
      auditTag: String(source.auditTag || `${group}-admission`),
      notes: String(source.notes || '')
    };
  }
  return normalized;
}

function parseStatusValue(statusText, fieldName) {
  if (!/^\w+$/.test(fieldName)) return '';
  const fieldPrefix = `${fieldName}:`;
  for (const line of String(statusText || '').split('\n')) {
    if (line.startsWith(fieldPrefix)) return line.slice(fieldPrefix.length).trimStart();
  }
  return '';
}

async function getGroupIdNameMap() {
  const text = await safeReadText('/etc/group');
  const map = new Map();
  for (const line of text.split('\n')) {
    if (!line || line.startsWith('#')) {
      continue;
    }
    const parts = line.split(':');
    if (parts.length < 3) {
      continue;
    }
    map.set(parts[2], parts[0]);
  }
  return map;
}

async function listProcessesForRuleMatching() {
  const procEntries = await fs.readdir('/proc', { withFileTypes: true });
  const pidEntries = procEntries
    .filter((entry) => entry.isDirectory() && /^\d+$/.test(entry.name))
    .map((entry) => Number(entry.name));

  const gidMap = await getGroupIdNameMap();
  const processes = [];

  for (const pid of pidEntries) {
    const root = `/proc/${pid}`;
    const [statusText, cmdlineRaw, cgroupText] = await Promise.all([
      safeReadText(`${root}/status`),
      safeReadText(`${root}/cmdline`),
      safeReadText(`${root}/cgroup`)
    ]);

    if (!statusText) {
      continue;
    }

    let exePath = '';
    try {
      exePath = await fs.readlink(`${root}/exe`);
    } catch {
      exePath = '';
    }

    const cmdline = cmdlineRaw.replace(/\u0000/g, ' ').trim();
    const name = parseStatusValue(statusText, 'Name') || '';
    const groupIdsText = parseStatusValue(statusText, 'Groups');
    const groupIds = groupIdsText ? groupIdsText.split(/\s+/).filter(Boolean) : [];
    const groupNames = groupIds.map((gid) => gidMap.get(gid)).filter(Boolean);
    const cgroupPathLine = cgroupText
      .split('\n')
      .map((line) => line.trim())
      .find((line) => line.startsWith('0::'));
    const cgroupPath = cgroupPathLine ? cgroupPathLine.slice(3) : '';

    processes.push({
      pid,
      name,
      cmdline,
      exePath,
      cgroupPath,
      groupIds,
      groupNames
    });
  }

  return processes;
}

function matchesRule(processInfo, rule) {
  const pattern = rule.matchValue;
  if (!pattern) {
    return false;
  }

  if (rule.matchType === 'systemd-unit') {
    return processInfo.cgroupPath.includes(pattern) || processInfo.cmdline.includes(pattern);
  }
  if (rule.matchType === 'exec-path') {
    return processInfo.exePath === pattern || processInfo.exePath.startsWith(`${pattern}/`);
  }
  if (rule.matchType === 'command-line') {
    return processInfo.cmdline.includes(pattern);
  }
  if (rule.matchType === 'user-group') {
    return processInfo.groupNames.includes(pattern) || processInfo.groupIds.includes(pattern);
  }
  return false;
}

async function movePidToSlice(pid, targetSlice) {
  const slicePath = `/sys/fs/cgroup/${targetSlice}`;
  const sliceStat = await safeStat(slicePath);
  if (!sliceStat || !sliceStat.isDirectory()) {
    throw new Error(`slice path missing: ${slicePath}`);
  }

  // cgroup v2: a slice that has child cgroups is non-leaf and rejects direct PID
  // writes. Create a persistent migration scope as a leaf landing zone instead.
  const migrationScope = `${slicePath}/kvm-tool-migration.scope`;
  await fs.mkdir(migrationScope, { recursive: true });

  // Inherit cpuset.mems from parent slice if unset (required on NUMA systems).
  const memsPath = `${migrationScope}/cpuset.mems`;
  const memsStat = await safeStat(memsPath);
  if (memsStat) {
    const current = (await safeReadText(memsPath)).trim();
    if (!current) {
      const parentMems = (await safeReadText(`${slicePath}/cpuset.mems.effective`)).trim();
      if (parentMems) {
        await fs.writeFile(memsPath, parentMems, 'utf8').catch(() => {});
      }
    }
  }

  const cgroupProcs = `${migrationScope}/cgroup.procs`;
  await fs.writeFile(cgroupProcs, `${pid}\n`);
}

function buildRunInCgroupsScript(group, sliceName, preferredCpuSet = '') {
  const preferred = String(preferredCpuSet || '').trim();
  const lines = [
    '#!/usr/bin/env bash',
    'set -euo pipefail',
    '',
    'SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"',
    `GROUP_KEY="${group}"`,
    `SLICE_NAME="${sliceName}"`,
    '',
    'if [[ ${EUID} -ne 0 ]]; then',
    '  exec sudo "$0" "$@"',
    'fi',
    '',
    '# The slice unit file exists in /etc/systemd/system/ (written by kvm-config-tool apply).',
    '# Just ensure it is active; it is already persistent across reboots.',
    'systemctl start "${SLICE_NAME}" 2>/dev/null || true',
    '',
    'SLICE_CPUSET="$(cat "/sys/fs/cgroup/${SLICE_NAME}/cpuset.cpus.effective" 2>/dev/null || true)"',
    '',
    'declare -a targets=()',
    'for file in "${SCRIPT_DIR}"/*; do',
    '  [[ -f "${file}" && -x "${file}" ]] || continue',
    '  base_name="$(basename "${file}")"',
    '  [[ "${base_name}" == "run_in_cgroups.sh" ]] && continue',
    '  [[ "${base_name}" == "run_in_cgroup.sh" ]] && continue',
    '  case "${base_name}" in',
    '    *.c|*.cc|*.cpp|*.h|*.hpp|*.txt|*.md|*.json|*.yaml|*.yml|*.log)',
    '      continue',
    '      ;;',
    '  esac',
    '  targets+=("${file}")',
    'done',
    '',
    'if [[ ${#targets[@]} -eq 0 ]]; then',
    '  echo "No executable applications found in ${SCRIPT_DIR}" >&2',
    '  exit 1',
    'fi',
    '',
    'for app_path in "${targets[@]}"; do',
    '  app_name="$(basename "${app_path}")"',
    '  sanitized_name="${app_name//[^a-zA-Z0-9]/-}"',
    '  unit_base="kvm-tool-${GROUP_KEY}-${sanitized_name}"',
    '  systemctl stop "${unit_base}.service" 2>/dev/null || true',
    '  systemctl reset-failed "${unit_base}.service" 2>/dev/null || true',
    '  if [[ -n "${SLICE_CPUSET}" ]]; then',
    '    systemd-run --unit "${unit_base}" --slice "${SLICE_NAME}" --property "AllowedCPUs=${SLICE_CPUSET}" "${app_path}" >/dev/null',
    '  else',
    '    systemd-run --unit "${unit_base}" --slice "${SLICE_NAME}" "${app_path}" >/dev/null',
    '  fi',
    '  echo "started app=${app_name} unit=${unit_base}.service slice=${SLICE_NAME}"',
    'done',
    ''
  ];

  if (group === 'robotics') {
    lines.splice(
      16,
      0,
      `PREFERRED_CPUSET="${preferred}"`,
      'ROOT_CPUSET="$(cat "/sys/fs/cgroup/cpuset.cpus.effective" 2>/dev/null || true)"',
      'if [[ -n "${PREFERRED_CPUSET}" && ( -z "${SLICE_CPUSET}" || "${SLICE_CPUSET}" == "${ROOT_CPUSET}" ) ]]; then',
      '  SLICE_CPUSET="${PREFERRED_CPUSET}"',
      'fi',
      'expand_cpu_list() {',
      '  local spec="${1:-}"',
      '  local part start end cpu',
      '  [[ -n "${spec}" ]] || return 0',
      '  IFS="," read -r -a __cpu_parts <<< "${spec}"',
      '  for part in "${__cpu_parts[@]}"; do',
      '    [[ -n "${part}" ]] || continue',
      '    if [[ "${part}" =~ ^([0-9]+)-([0-9]+)$ ]]; then',
      '      start="${BASH_REMATCH[1]}"',
      '      end="${BASH_REMATCH[2]}"',
      '      for ((cpu=start; cpu<=end; cpu++)); do',
      '        echo "${cpu}"',
      '      done',
      '    elif [[ "${part}" =~ ^[0-9]+$ ]]; then',
      '      echo "${part}"',
      '    fi',
      '  done',
      '}',
      'compress_cpu_list() {',
      '  local -a nums=("$@")',
      '  local out=""',
      '  local start=""',
      '  local prev=""',
      '  local value',
      '  for value in "${nums[@]}"; do',
      '    if [[ -z "${start}" ]]; then',
      '      start="${value}"',
      '      prev="${value}"',
      '      continue',
      '    fi',
      '    if (( value == prev + 1 )); then',
      '      prev="${value}"',
      '      continue',
      '    fi',
      '    if [[ -n "${out}" ]]; then out+=","; fi',
      '    if (( start == prev )); then out+="${start}"; else out+="${start}-${prev}"; fi',
      '    start="${value}"',
      '    prev="${value}"',
      '  done',
      '  if [[ -n "${start}" ]]; then',
      '    if [[ -n "${out}" ]]; then out+=","; fi',
      '    if (( start == prev )); then out+="${start}"; else out+="${start}-${prev}"; fi',
      '  fi',
      '  echo "${out}"',
      '}',
      'if [[ -z "${SLICE_CPUSET}" ]]; then',
      '  ROOT_CPUSET="$(cat "/sys/fs/cgroup/cpuset.cpus.effective" 2>/dev/null || true)"',
      '  CMDLINE_ISOLCPUS="$(awk \'{for(i=1;i<=NF;i++){if($i ~ /^isolcpus=/){sub(/^isolcpus=/,\"\",$i); print $i; exit}}}\' /proc/cmdline 2>/dev/null || true)"',
      '  mapfile -t __root_cpus < <(expand_cpu_list "${ROOT_CPUSET}" | sort -n -u)',
      '  mapfile -t __iso_cpus < <(expand_cpu_list "${CMDLINE_ISOLCPUS}" | sort -n -u)',
      '  declare -A __iso_map=()',
      '  for cpu in "${__iso_cpus[@]}"; do __iso_map["${cpu}"]=1; done',
      '  declare -a __non_iso=()',
      '  for cpu in "${__root_cpus[@]}"; do',
      '    if [[ -z "${__iso_map[${cpu}]+x}" ]]; then',
      '      __non_iso+=("${cpu}")',
      '    fi',
      '  done',
      '  SLICE_CPUSET="$(compress_cpu_list "${__non_iso[@]}")"',
      'fi',
      'echo "detected ${SLICE_NAME} cpuset=${SLICE_CPUSET}"',
      'if [[ -n "${SLICE_CPUSET}" ]]; then',
      '  echo "${SLICE_CPUSET}" > "/sys/fs/cgroup/${SLICE_NAME}/cpuset.cpus" 2>/dev/null || true',
      'fi'
    );
  } else {
    lines.splice(
      16,
      0,
      `PREFERRED_CPUSET="${preferred}"`,
      'ROOT_CPUSET="$(cat "/sys/fs/cgroup/cpuset.cpus.effective" 2>/dev/null || true)"',
      'if [[ -n "${PREFERRED_CPUSET}" && ( -z "${SLICE_CPUSET}" || "${SLICE_CPUSET}" == "${ROOT_CPUSET}" ) ]]; then',
      '  SLICE_CPUSET="${PREFERRED_CPUSET}"',
      'fi',
      'if [[ -n "${SLICE_CPUSET}" ]]; then',
      '  echo "detected ${SLICE_NAME} cpuset=${SLICE_CPUSET}"',
      '  echo "${SLICE_CPUSET}" > "/sys/fs/cgroup/${SLICE_NAME}/cpuset.cpus" 2>/dev/null || true',
      'fi'
    );
  }

  return lines.join('\n');
}

// ── Task manifest helpers ──────────────────────────────────────────────────

function sanitizeTaskName(name) {
  return String(name).replace(/[^a-zA-Z0-9]+/g, '-').replace(/^-+|-+$/g, '') || 'task';
}

function buildExecStartParts(task, workingDir) {
  const execRaw = String(task.exec || '').trim();
  const execResolved = path.isAbsolute(execRaw) ? execRaw : path.join(workingDir, execRaw);
  const args = (task.args || []).filter(Boolean).map(String);
  return task.interpreter
    ? [String(task.interpreter), execResolved, ...args]
    : [execResolved, ...args];
}

function buildTaskSystemdServiceUnit(group, task, sliceUnit, cpuSet, workingDir) {
  const displayName = sanitizeTaskName(task.name || path.basename(String(task.exec)));
  const execParts = buildExecStartParts(task, workingDir);
  const execStart = execParts.map(p => (p.includes(' ') ? `"${p}"` : p)).join(' ');

  // ConditionPathExists guards against missing script/binary without marking the
  // service as failed — systemd simply skips it and logs a condition check notice.
  const execResolved = path.isAbsolute(String(task.exec || '').trim())
    ? String(task.exec).trim()
    : path.join(workingDir, String(task.exec || '').trim());

  const lines = [
    '[Unit]',
    `Description=KVM Tool — ${group} — ${displayName}`,
    'After=multi-user.target',
    `ConditionPathExists=${execResolved}`,
    '',
    '[Service]',
    // Type=exec: systemd waits for exec() to succeed before reporting the service
    // as active. If the binary or interpreter is not found, restart exits non-zero
    // immediately so the error is visible synchronously.
    'Type=exec',
    `WorkingDirectory=${workingDir}`,
    `ExecStart=${execStart}`,
    `Slice=${sliceUnit}`,
  ];
  if (cpuSet) lines.push(`AllowedCPUs=${cpuSet}`);
  lines.push('Restart=no', '', '[Install]', 'WantedBy=multi-user.target', '');
  return lines.join('\n');
}

// Validate tasks before writing unit files. Returns { errors, warnings }.
function validateTasks(tasks, workingDir) {
  const errors = [];
  const seenNames = new Set();
  for (let i = 0; i < tasks.length; i++) {
    const task = tasks[i];
    const label = task.name ? `"${task.name}"` : `Task[${i}]`;
    if (!task.exec || !String(task.exec).trim()) {
      errors.push(`${label}: the exec field must not be empty`);
      continue;
    }
    const unitName = sanitizeTaskName(task.name || path.basename(String(task.exec)));
    if (seenNames.has(unitName)) {
      errors.push(`${label}: sanitized name duplicates another task ("${unitName}"); set a unique name field`);
    }
    seenNames.add(unitName);
  }
  return errors;
}

function taskServiceUnitName(group, taskName) {
  return `kvm-tool-${group}-${sanitizeTaskName(taskName)}.service`;
}

async function readTasksManifest(dirPath) {
  try {
    const content = await fs.readFile(path.join(dirPath, 'tasks.json'), 'utf8');
    const parsed = JSON.parse(content);
    if (!Array.isArray(parsed)) return null;
    return parsed.filter(t => t && typeof t.exec === 'string' && t.exec.trim());
  } catch {
    return null;
  }
}

async function detectTasksFromDirectory(dirPath) {
  let entries;
  try { entries = await fs.readdir(dirPath, { withFileTypes: true }); } catch { return []; }
  const tasks = [];
  for (const entry of entries) {
    if (!entry.isFile()) continue;
    const name = entry.name;
    if (/^run_in_cgroups?\.sh$/.test(name)) continue;
    if (/\.(c|cc|cpp|h|hpp|txt|md|json|yaml|yml|log)$/.test(name)) continue;
    const filePath = path.join(dirPath, name);
    let mode;
    try { mode = (await fs.stat(filePath)).mode; } catch { continue; }
    const isExec = !!(mode & 0o111);
    const ext = path.extname(name).toLowerCase();
    const baseName = sanitizeTaskName(path.basename(name, ext) || name);
    if (isExec) {
      tasks.push({ name: baseName, exec: `./${name}`, args: [] });
    } else if (ext === '.sh') {
      tasks.push({ name: baseName, exec: `./${name}`, args: [], interpreter: 'bash' });
    } else if (ext === '.py') {
      tasks.push({ name: baseName, exec: `./${name}`, args: [], interpreter: 'python3' });
    }
  }
  return tasks;
}

async function ensurePersistentTaskServices(group, tasks, sliceUnit, cpuSet, workingDir) {
  const results = [];
  for (const task of tasks) {
    const unitName = taskServiceUnitName(group, task.name || path.basename(String(task.exec)));
    const unitPath = path.join(SYSTEMD_UNIT_DIR, unitName);
    const content = buildTaskSystemdServiceUnit(group, task, sliceUnit, cpuSet, workingDir);
    await fs.writeFile(unitPath, content, 'utf8');
    results.push({ unitName, unitPath });
  }
  try { await execFileAsync('systemctl', ['daemon-reload'], { maxBuffer: 1024 * 1024 }); } catch {}
  for (const { unitName } of results) {
    try { await execFileAsync('systemctl', ['enable', unitName], { maxBuffer: 1024 * 1024 }); } catch {}
  }
  return results;
}

async function cleanupRemovedTaskServices(group, activeTaskNames) {
  const prefix = `kvm-tool-${group}-`;
  let entries;
  try { entries = await fs.readdir(SYSTEMD_UNIT_DIR); } catch { return []; }
  const removed = [];
  for (const entry of entries) {
    if (!entry.startsWith(prefix) || !entry.endsWith('.service')) continue;
    const taskPart = entry.slice(prefix.length, -'.service'.length);
    if (activeTaskNames.has(taskPart)) continue;
    try { await execFileAsync('systemctl', ['stop', entry], { maxBuffer: 1024 * 1024 }); } catch {}
    try { await execFileAsync('systemctl', ['reset-failed', entry], { maxBuffer: 1024 * 1024 }); } catch {}
    try { await execFileAsync('systemctl', ['disable', entry], { maxBuffer: 1024 * 1024 }); } catch {}
    try { await fs.unlink(path.join(SYSTEMD_UNIT_DIR, entry)); } catch {}
    removed.push(entry);
  }
  if (removed.length > 0) {
    try { await execFileAsync('systemctl', ['daemon-reload'], { maxBuffer: 1024 * 1024 }); } catch {}
  }
  return removed;
}

async function startPersistentTaskServices(group, tasks) {
  const results = [];
  for (const task of tasks) {
    const unitName = taskServiceUnitName(group, task.name || path.basename(String(task.exec)));
    let status = 'started';
    let error = '';
    try {
      // Type=exec: systemctl restart blocks until exec() completes, so a missing
      // binary or bad interpreter is caught here synchronously.
      await execFileAsync('systemctl', ['restart', unitName], { maxBuffer: 1024 * 1024 });

      // For runtime failures (wrong args, early crash): wait briefly then check
      // whether the service is still active. Catches processes that exit within ~400ms.
      await new Promise(resolve => setTimeout(() => resolve(), 400));
      try {
        await execFileAsync('systemctl', ['is-active', '--quiet', unitName], { maxBuffer: 1024 * 1024 });
      } catch {
        status = 'failed';
        const { stdout: statusOut } = await execFileAsync(
          'systemctl', ['status', '--no-pager', '-l', unitName], { maxBuffer: 1024 * 1024 }
        ).catch(e => ({ stdout: e.stdout || String(e) }));
        error = String(statusOut || '').trim().split('\n').slice(0, 6).join('\n');
      }
    } catch (e) {
      status = 'error';
      error = e instanceof Error ? e.message : String(e);
    }
    results.push({ unitName, status, error });
  }
  return results;
}

// ── Launcher ───────────────────────────────────────────────────────────────

async function materializeAndRunExecPathLauncher(group, execPath, preferredCpuSet = '', providedTasks = null) {
  const rawPath = String(execPath || '').trim();
  if (!rawPath) throw new Error('exec-path is empty.');

  const stat = await safeStat(rawPath);
  if (!stat) throw new Error(`exec-path does not exist: ${rawPath}`);

  const dirPath = stat.isDirectory() ? rawPath : path.dirname(rawPath);
  const sliceName = `${group}.slice`;

  // Resolve tasks: frontend-provided → tasks.json on disk → directory scan.
  // providedTasks === null means "not supplied by frontend, fall back to disk".
  // providedTasks === [] means "user explicitly cleared all tasks, respect that".
  let tasks = providedTasks;
  let usedManifest = providedTasks !== null;

  if (providedTasks === null) {
    tasks = await readTasksManifest(dirPath);
    usedManifest = tasks !== null;
  }
  if (!tasks) {
    tasks = await detectTasksFromDirectory(dirPath);
    usedManifest = false;
  }

  // If frontend explicitly cleared all tasks, skip create/validate and go straight
  // to cleanup so existing service units are removed.
  if (tasks.length === 0) {
    if (providedTasks === null) {
      throw new Error(`No tasks found in exec-path directory: ${dirPath}`);
    }
    // Persist empty manifest so the cleared state survives a future reload.
    await fs.writeFile(path.join(dirPath, 'tasks.json'), '[]', 'utf8');
    const removedServices = await cleanupRemovedTaskServices(group, new Set());
    return { directory: dirPath, usedManifest: true, taskCount: 0, serviceResults: [], removedServices, startResults: [], preferredCpuSet };
  }

  // Validate before writing any unit files
  const validationErrors = validateTasks(tasks, dirPath);
  if (validationErrors.length > 0) {
    throw new Error(`Invalid task configuration:\n${validationErrors.join('\n')}`);
  }

  // If frontend provided tasks, persist to tasks.json
  if (providedTasks !== null) {
    await fs.writeFile(path.join(dirPath, 'tasks.json'), JSON.stringify(tasks, null, 2), 'utf8');
  }

  const activeTaskNames = new Set(
    tasks.map(t => sanitizeTaskName(t.name || path.basename(String(t.exec))))
  );

  // Write & enable persistent systemd service units
  const serviceResults = await ensurePersistentTaskServices(group, tasks, sliceName, preferredCpuSet, dirPath);

  // Disable & remove services for tasks deleted from manifest
  const removedServices = await cleanupRemovedTaskServices(group, activeTaskNames);

  // Immediately start services
  const startResults = await startPersistentTaskServices(group, tasks);

  // Regenerate run_in_cgroups.sh for manual/fallback use
  const scriptContent = buildRunInCgroupsScript(group, sliceName, preferredCpuSet);
  const scriptPath = path.join(dirPath, 'run_in_cgroups.sh');
  await fs.writeFile(scriptPath, `${scriptContent}\n`, 'utf8');
  await fs.chmod(scriptPath, 0o755);

  return {
    directory: dirPath,
    usedManifest,
    taskCount: tasks.length,
    serviceResults,
    removedServices,
    startResults,
    preferredCpuSet
  };
}

async function setCpusetOnSlice(sliceUnit, cpuSet) {
  const cgroupPath = `/sys/fs/cgroup/${sliceUnit}`;
  const cpusetCpusPath = `${cgroupPath}/cpuset.cpus`;
  const effectivePath = `${cgroupPath}/cpuset.cpus.effective`;

  const before = (await safeReadText(effectivePath)).trim();

  // Register AllowedCPUs with systemd so it persists across reboots.
  // Writes a drop-in to /etc/systemd/system.control/<slice>.d/50-AllowedCPUs.conf (persistent).
  let setPropError = '';
  try {
    await execFileAsync('systemctl', ['set-property', sliceUnit, `AllowedCPUs=${cpuSet}`], { maxBuffer: 1024 * 1024 });
  } catch (error) {
    setPropError = error instanceof Error ? error.message : String(error);
  }

  // Also write directly to cpuset.cpus for immediate effect in case systemd
  // hasn't yet applied the property to the cgroup.
  let directError = '';
  try {
    await fs.writeFile(cpusetCpusPath, cpuSet, 'utf8');
  } catch (error) {
    directError = error instanceof Error ? error.message : String(error);
  }

  const after = (await safeReadText(effectivePath)).trim();
  return { sliceUnit, cpuSet, before, after, directError, setPropError };
}

const SYSTEMD_UNIT_DIR = '/etc/systemd/system';

function buildCustomSliceUnitContent(sliceUnit, cpuSet) {
  const descriptions = {
    'guest.slice':    'KVM Config Tool — Guest Workload Slice',
    'robotics.slice': 'KVM Config Tool — Robotics Workload Slice'
  };
  const desc = descriptions[sliceUnit] || `KVM Config Tool — ${sliceUnit}`;
  const lines = [
    '[Unit]',
    `Description=${desc}`,
    'DefaultDependencies=no',
    'Before=slices.target',
    '',
    '[Slice]',
  ];
  if (cpuSet) {
    lines.push(`AllowedCPUs=${cpuSet}`);
  }
  lines.push(
    '',
    '[Install]',
    'WantedBy=multi-user.target',
    ''
  );
  return lines.join('\n');
}

async function ensureCustomSliceUnitFile(sliceUnit, cpuSet) {
  const unitPath = path.join(SYSTEMD_UNIT_DIR, sliceUnit);
  // Always rewrite so AllowedCPUs stays in sync with the user's selection.
  await fs.writeFile(unitPath, buildCustomSliceUnitContent(sliceUnit, cpuSet), 'utf8');
  await execFileAsync('systemctl', ['daemon-reload'], { maxBuffer: 1024 * 1024 });
  // Enable creates the WantedBy symlink so the slice starts on every boot.
  await execFileAsync('systemctl', ['enable', sliceUnit], { maxBuffer: 1024 * 1024 }).catch(() => {});
  await execFileAsync('systemctl', ['start', sliceUnit], { maxBuffer: 1024 * 1024 }).catch(() => {});
  return unitPath;
}

async function applySystemAndUserSliceCpusets(roboticsCpus) {
  const results = [];

  // Read all available CPUs from the root cgroup
  const allCpuText = await safeReadText('/sys/fs/cgroup/cpuset.cpus.effective');
  const allCpus = parseCpuSetText(allCpuText.trim());
  if (allCpus.length === 0) {
    return results;
  }

  // user.slice = all CPUs - robotics CPUs (= guest + realtime CPUs)
  const roboticsSet = new Set(roboticsCpus);
  const userCpus = allCpus.filter((cpu) => !roboticsSet.has(cpu));
  const userCpuSet = toCpuSetText(userCpus);
  if (userCpuSet) {
    const r = await setCpusetOnSlice('user.slice', userCpuSet).catch((e) => ({ error: String(e) }));
    results.push({ slice: 'user.slice', cpuSet: userCpuSet, ...r });
  }

  // system.slice = same cpuset as user.slice (all CPUs - robotics CPUs)
  const systemCpuSet = userCpuSet;
  if (systemCpuSet) {
    const r = await setCpusetOnSlice('system.slice', systemCpuSet).catch((e) => ({ error: String(e) }));
    results.push({ slice: 'system.slice', cpuSet: systemCpuSet, ...r });
  }

  return results;
}

async function ensureTaskGroupSlices(cpuSelection = {}) {
  // Only guest.slice and robotics.slice are created/managed by the tool.
  // system.slice and user.slice are system-provided; their cpusets are auto-computed.
  const managedGroups = ['guest', 'robotics'];
  const activatedUnits = [];
  const cpusetResults = [];
  const unitFiles = [];

  for (const group of managedGroups) {
    const sliceUnit = `${group}.slice`;

    const cpuSet = toCpuSetText((cpuSelection && cpuSelection[group]) || []);

    // Write a persistent unit file that includes AllowedCPUs= directly, then
    // enable it so systemd starts the slice (and applies the cpuset) on every boot.
    const unitPath = await ensureCustomSliceUnitFile(sliceUnit, cpuSet);
    unitFiles.push(unitPath);

    if (cpuSet) {
      // Also apply immediately via set-property (writes a drop-in as belt-and-suspenders)
      // and direct cgroup write for instant effect without needing a restart.
      const result = await setCpusetOnSlice(sliceUnit, cpuSet);
      cpusetResults.push(result);
    }

    activatedUnits.push(sliceUnit);
  }

  // Auto-compute and apply system.slice and user.slice cpusets in the background.
  // These are standard systemd units so set-property persists without a unit file.
  const roboticsCpus = uniqueSortedNumbers(cpuSelection?.robotics || []);
  const systemCpusetResults = await applySystemAndUserSliceCpusets(roboticsCpus).catch(() => []);

  return {
    unitFiles,
    activatedUnits,
    cpusetResults,
    systemCpusetResults
  };
}

function compactProcessView(processInfo) {
  return {
    pid: processInfo.pid,
    name: processInfo.name,
    cmdline: processInfo.cmdline,
    exePath: processInfo.exePath,
    cgroupPath: processInfo.cgroupPath
  };
}

async function evaluateTaskGroupRules({ rules, mode, cpuSelection, tasksByGroup = {} }) {
  const normalizedRules = normalizeRulesInput(rules);
  const processes = await listProcessesForRuleMatching();
  const groups = ['guest', 'robotics', 'realtime'];
  const results = [];
  const sliceProvisioning = mode === 'apply' ? await ensureTaskGroupSlices(cpuSelection) : { createdUnits: [], activatedUnits: [] };

  for (const group of groups) {
    const rule = normalizedRules[group];
    const targetSlice = group === 'realtime' ? null : `${group}.slice`;
    const matched = processes.filter((proc) => matchesRule(proc, rule));
    const rejectedInSlice =
      group === 'realtime'
        ? []
        : (rule.admissionMode === 'whitelist-only'
        ? processes.filter((proc) => proc.cgroupPath.includes(`/${targetSlice}`) && !matchesRule(proc, rule))
        : []);

    const moved = [];
    const moveErrors = [];
    let launcher = null;
    let launcherError = '';

    if (mode === 'apply' && group !== 'realtime' && rule.matchType === 'exec-path' && rule.matchValue) {
      try {
        const preferredCpuSet = toCpuSetText((cpuSelection && cpuSelection[group]) || []);
        // Distinguish "not provided" (key absent) from "explicitly cleared" (empty array).
        // An empty array means the user deleted all tasks and expects cleanup.
        const providedTasks = group in tasksByGroup
          ? (Array.isArray(tasksByGroup[group]) ? tasksByGroup[group] : [])
          : null;
        launcher = await materializeAndRunExecPathLauncher(group, rule.matchValue, preferredCpuSet, providedTasks);
      } catch (error) {
        launcherError = error instanceof Error ? error.message : String(error);
      }
    }

    if (mode === 'apply' && rule.applyToExistingProcesses && targetSlice) {
      for (const proc of matched) {
        try {
          await movePidToSlice(proc.pid, targetSlice);
          moved.push(proc.pid);
        } catch (error) {
          moveErrors.push({
            pid: proc.pid,
            error: error instanceof Error ? error.message : String(error)
          });
        }
      }
    }

    results.push({
      group,
      admissionMode: rule.admissionMode,
      matchType: rule.matchType,
      matchValue: rule.matchValue,
      targetSlice,
      applyToExistingProcesses: group === 'realtime' ? false : rule.applyToExistingProcesses,
      matchedCount: matched.length,
      matched: matched.slice(0, 25).map(compactProcessView),
      rejectedCount: rejectedInSlice.length,
      rejected: rejectedInSlice.slice(0, 25).map(compactProcessView),
      movedCount: moved.length,
      moved,
      moveErrors,
      launcher,
      launcherError
    });
  }

  // Re-apply cpuset after all launchers and process migrations, in case
  // any systemd-run or bootstrap restart during exec-path execution reset it.
  const finalCpusetResults = [];
  if (mode === 'apply') {
    for (const group of ['guest', 'robotics']) {
      const cpuSet = toCpuSetText((cpuSelection && cpuSelection[group]) || []);
      if (cpuSet) {
        const result = await setCpusetOnSlice(`${group}.slice`, cpuSet);
        finalCpusetResults.push(result);
      }
    }
    // Auto-update user.slice and system.slice cpusets
    const roboticsCpus = uniqueSortedNumbers(cpuSelection?.robotics || []);
    const sysResults = await applySystemAndUserSliceCpusets(roboticsCpus).catch(() => []);
    finalCpusetResults.push(...sysResults);
  }

  return {
    generatedAt: new Date().toISOString(),
    mode,
    receivedCpuSelection: {
      guest: uniqueSortedNumbers(cpuSelection?.guest),
      robotics: uniqueSortedNumbers(cpuSelection?.robotics),
      realtime: uniqueSortedNumbers(cpuSelection?.realtime)
    },
    sliceProvisioning,
    finalCpusetResults,
    results
  };
}

function uniqueSortedNumbers(values) {
  return [...new Set((values || []).map((value) => Number(value)).filter((value) => Number.isInteger(value) && value >= 0))]
    .sort((left, right) => left - right);
}

function toCpuSetText(values) {
  const sorted = uniqueSortedNumbers(values);
  if (!sorted.length) {
    return '';
  }

  const segments = [];
  let start = sorted[0];
  let previous = sorted[0];

  for (let index = 1; index < sorted.length; index += 1) {
    const current = sorted[index];
    if (current === previous + 1) {
      previous = current;
      continue;
    }

    segments.push(start === previous ? `${start}` : `${start}-${previous}`);
    start = current;
    previous = current;
  }

  segments.push(start === previous ? `${start}` : `${start}-${previous}`);
  return segments.join(',');
}

function parseCmdlineTokens(cmdline) {
  return String(cmdline || '').trim().split(/\s+/).filter(Boolean);
}

function readCmdlineParam(cmdline, key) {
  if (!/^[\w.\-]+$/.test(key)) return '';
  const prefix = `${key}=`;
  const token = parseCmdlineTokens(cmdline).find(t => t.startsWith(prefix));
  return token ? token.slice(prefix.length) : '';
}

function setCmdlineParam(cmdline, key, value) {
  if (!/^[\w.\-]+$/.test(key)) return String(cmdline || '');
  const prefix = `${key}=`;
  const tokens = parseCmdlineTokens(cmdline).filter(t => t !== key && !t.startsWith(prefix));
  if (value) tokens.push(`${key}=${value}`);
  return tokens.join(' ');
}

function removeCmdlineParam(cmdline, key) {
  if (!/^[\w.\-]+$/.test(key)) return String(cmdline || '');
  const prefix = `${key}=`;
  return parseCmdlineTokens(cmdline).filter(t => t !== key && !t.startsWith(prefix)).join(' ');
}

function syncBootIdentityFromCurrentCmdline(targetCmdline, currentCmdline) {
  let next = String(targetCmdline || '').replace(/\s+/g, ' ').trim();
  const nativeBootImage = readCmdlineParam(currentCmdline, 'BOOT_IMAGE');
  const nativeRoot = readCmdlineParam(currentCmdline, 'root');

  if (nativeBootImage) {
    next = setCmdlineParam(next, 'BOOT_IMAGE', nativeBootImage);
  }
  if (nativeRoot) {
    next = setCmdlineParam(next, 'root', nativeRoot);
  }
  return next;
}

function addCmdlineToken(cmdline, token) {
  const normalized = String(cmdline || '').replace(/\s+/g, ' ').trim();
  if (!normalized) {
    return token;
  }

  const tokens = normalized.split(' ');
  if (tokens.includes(token)) {
    return normalized;
  }
  return `${normalized} ${token}`.replace(/\s+/g, ' ').trim();
}

function deduplicateKernelCmdlineOptions(cmdline) {
  const normalized = String(cmdline || '').replace(/\s+/g, ' ').trim();
  if (!normalized) {
    return '';
  }

  const tokens = normalized.split(' ').filter(Boolean);
  const seen = new Set();
  const kept = [];

  // Keep the last occurrence for each key so final values win.
  for (let index = tokens.length - 1; index >= 0; index -= 1) {
    const token = tokens[index];
    const eqIndex = token.indexOf('=');
    const key = eqIndex >= 0 ? token.slice(0, eqIndex) : token;
    if (!key || seen.has(key)) {
      continue;
    }
    if (key !== 'hugepagesz' && key !== 'hugepages') {
      seen.add(key);
    }
    kept.push(token);
  }

  return kept.reverse().join(' ').trim();
}

// Detects whether the running system requires the xe GPU driver for Intel integrated graphics.
// Policy: only PTL (Panther Lake) and newer platforms use xe. ARL, MTL, and older platforms
// must use i915, even if the xe module is loaded or xe.force_probe=* is in the cmdline.
//
// Detection algorithm:
//   1. Intel integrated GPU PCI device (vendor 0x8086, class 0x03xx) driver symlink —
//      ground truth when GPU is bound: xe → true, non-xe (i915) → false immediately.
//   2. Intel GPU found but unbound (passthrough, early boot, xe init failure):
//      query /lib/modules/<uname-r>/modules.alias for the GPU's PCI device ID.
//      modules.alias reflects the kernel's compile-time ID table, unaffected by runtime
//      xe.force_probe=*. PTL-and-newer GPUs (e.g. 0xE202) appear ONLY under xe. ARL/MTL
//      GPUs (e.g. 0x7D51, 0x7D60) appear under i915 (possibly also xe via force_probe).
//      Rule: xe-only in modules.alias → xe platform; otherwise (in i915 OR neither) → i915.
//      This correctly maps ARL/MTL → i915 and PTL → xe, regardless of xe module presence
//      or ECI cmdline xe.force_probe=* (which is present for all platforms in universal
//      Intel LTS ECI configs and therefore cannot serve as a platform discriminator).
//   3. No Intel GPU found in PCI scan: xe module presence as last-resort secondary signal.
// Returns true if the platform requires xe, false if it requires i915.
async function detectXeGpuPlatform(eciCmdline) {
  let foundIntelGpu = false;
  let gpuDeviceId = null;
  try {
    const pciDir = '/sys/bus/pci/devices';
    const devices = await fs.readdir(pciDir).catch(() => []);
    for (const device of devices) {
      const devicePath = `${pciDir}/${device}`;
      const [vendorText, classText, deviceIdText, driverLink] = await Promise.all([
        safeReadText(`${devicePath}/vendor`),
        safeReadText(`${devicePath}/class`),
        safeReadText(`${devicePath}/device`),
        fs.readlink(`${devicePath}/driver`).catch(() => '')
      ]);
      if (vendorText.trim() !== '0x8086') continue;
      // PCI class 0x030000 (VGA/display controller) or 0x038000 (display controller)
      const classVal = parseInt(classText.trim(), 16);
      if ((classVal >> 16) !== 0x03) continue;
      // Intel integrated GPU found — driver symlink is ground truth when available
      foundIntelGpu = true;
      gpuDeviceId = deviceIdText.trim();
      if (driverLink.includes('/xe')) return true;
      // Bound to a non-xe driver (e.g. i915): definitively not an xe platform.
      if (driverLink) return false;
      // GPU unbound — collect device ID and continue scan
    }
  } catch { /* non-fatal: fall through */ }

  if (foundIntelGpu && gpuDeviceId) {
    // GPU is unbound: check modules.alias for the GPU's OFFICIAL driver support.
    // This is the most reliable platform discriminator when the GPU is not currently bound:
    // - PTL-and-newer GPUs appear ONLY under xe (not i915) → xe platform
    // - ARL/MTL GPUs appear under i915 (even if also listed under xe via force_probe) → i915
    // xe.force_probe=* and /sys/module/xe are NOT used here: the Intel LTS experimental
    // kernel loads xe for all platforms and the universal ECI config includes xe.force_probe=*
    // for all targets, making both signals useless as platform discriminators.
    try {
      const unameR = (await safeExec('uname', ['-r'])).trim();
      if (unameR) {
        const aliasContent = await safeReadText(`/lib/modules/${unameR}/modules.alias`);
        const devHex = gpuDeviceId.replace(/^0x/i, '').toUpperCase().padStart(4, '0');
        if (/^[0-9A-F]{4}$/.test(devHex)) {
          const devicePrefix = `alias pci:v00008086d0000${devHex}sv`.toLowerCase();
          const matchingLines = aliasContent.toLowerCase().split('\n')
            .filter(l => l.includes(devicePrefix));
          const inXe   = matchingLines.some(l => /\bxe\b/.test(l));
          const inI915 = matchingLines.some(l => /\bi915\b/.test(l));
          // xe-only (not in i915): PTL-and-newer → xe platform
          if (inXe && !inI915) return true;
          // In i915 (exclusively or together with xe): ARL/MTL/older → i915 platform
          if (inI915) return false;
          // Neither (unexpected): fall through to last-resort check below
        }
      }
    } catch { /* non-fatal: fall through */ }
  }

  // No Intel GPU found in PCI scan, or modules.alias lookup unavailable:
  // xe module presence is used as a last-resort signal.
  if (await safeStat('/sys/module/xe')) return true;

  return /(?:^|\s)xe\.force_probe(?:[=\s]|$)/.test(String(eciCmdline || ''));
}

// Applies platform-specific real-time tuning to an ECI base cmdline string.
// isXePlatform should come from detectXeGpuPlatform() — do NOT detect from cmdline alone.
//
// PTL and newer (xe driver):
//   - Remove all i915.* params
//   - Prepend modprobe.blacklist=i915 before xe.force_probe so i915 cannot load
//   - Add udmabuf.list_limit=8192 (required for xe GuC firmware)
//   - xe.* params (xe.force_probe=*, xe.max_vfs=7, etc.) are kept as-is
//
// ARL/MTL and earlier (i915 driver):
//   - Keep all i915.* and xe.* params from the ECI base — xe.force_probe=* is harmless
//     without modprobe.blacklist=i915 because i915 binds the GPU first as the native driver
//   - Remove modprobe.blacklist=i915 if written by a previous incorrect run
//   - Remove udmabuf.list_limit (xe-specific, not needed for i915)
function applyECIPlatformRTTuning(cmdline, isXePlatform) {
  let next = String(cmdline || '').replace(/\s+/g, ' ').trim();

  // Remove pstate=disable and all cstate params, then set intel_pstate=enable.
  // Rule: replace "intel_pstate=disable intel.max_cstate=0 ..." block → "intel_pstate=enable"
  next = removeCmdlineParam(next, 'intel_pstate');
  next = removeCmdlineParam(next, 'intel.max_cstate');
  next = removeCmdlineParam(next, 'intel_idle.max_cstate');
  next = removeCmdlineParam(next, 'processor.max_cstate');
  next = removeCmdlineParam(next, 'processor_idle.max_cstate');
  next = setCmdlineParam(next, 'intel_pstate', 'enable');

  // efi=noruntime
  next = setCmdlineParam(next, 'efi', 'noruntime');

  // iommu=pt (passthrough mode)
  next = setCmdlineParam(next, 'iommu', 'pt');

  if (isXePlatform) {
    // Remove all i915.* params — xe platforms use the xe driver, not i915
    next = next.replace(/(?:^|\s)i915\.\S+/g, ' ').replace(/\s+/g, ' ').trim();

    // Transform xe.force_probe: prepend modprobe.blacklist=i915 to blacklist i915 first
    if (!next.includes('modprobe.blacklist=i915')) {
      next = next.replace(/((?:^|\s))(xe\.force_probe)/, '$1modprobe.blacklist=i915 $2');
    }

    // Add udmabuf.list_limit=8192 required for xe GuC firmware on PTL and newer
    next = setCmdlineParam(next, 'udmabuf.list_limit', '8192');
  } else {
    // xe.* params (xe.force_probe=*, etc.) are intentionally kept — without
    // modprobe.blacklist=i915, i915 loads first and claims the GPU; xe.force_probe=*
    // is then a no-op and causes no harm.
    // Remove modprobe.blacklist=i915 if it was written by a previous incorrect xe-platform run
    next = next.replace(/(?:^|\s)modprobe\.blacklist=i915(?=\s|$)/g, ' ').replace(/\s+/g, ' ').trim();
    // Remove udmabuf.list_limit — xe-specific firmware parameter, not needed for i915
    next = removeCmdlineParam(next, 'udmabuf.list_limit');
  }

  return next.replace(/\s+/g, ' ').trim();
}

function applyCpuTopologyCmdlineRules(cmdline) {
  let next = String(cmdline || '').replace(/\s+/g, ' ').trim();
  next = setCmdlineParam(next, 'intel_iommu', 'on');
  next = setCmdlineParam(next, 'efi', 'noruntime');
  next = setCmdlineParam(next, 'iommu', 'pt');
  next = setCmdlineParam(next, 'mce', 'off');
  next = setCmdlineParam(next, 'hpet', 'disable');
  next = setCmdlineParam(next, 'rcupdate.rcu_cpu_stall_suppress', '1');
  next = addCmdlineToken(next, 'rcu_nocb_poll');
  next = addCmdlineToken(next, 'noht');

  // when nohz_full is set, do not configure nohz=off and remove any existing nohz=off to avoid parameter conflicts
  const hasNohzFull = Boolean(readCmdlineParam(next, 'nohz_full'));
  if (hasNohzFull) {
    next = removeCmdlineParam(next, 'nohz');
  } else {
    next = setCmdlineParam(next, 'nohz', 'off');
  }

  next = addCmdlineToken(next, 'nowatchdog');
  // Remove cstate params and use intel_pstate=enable (consistent with platform RT tuning rules)
  next = removeCmdlineParam(next, 'intel.max_cstate');
  next = removeCmdlineParam(next, 'intel_idle.max_cstate');
  next = removeCmdlineParam(next, 'processor.max_cstate');
  next = removeCmdlineParam(next, 'processor_idle.max_cstate');
  next = setCmdlineParam(next, 'intel_pstate', 'enable');
  return deduplicateKernelCmdlineOptions(next);
}

async function loadCpuCoreTypeMap() {
  const coreInfo = await readCoreTypes();
  const result = new Map();

  for (const cpuId of coreInfo.pCores?.cpus || []) {
    result.set(cpuId, 'p');
  }
  for (const cpuId of coreInfo.eCores?.cpus || []) {
    result.set(cpuId, 'e');
  }
  for (const cpuId of coreInfo.lpeCores?.cpus || []) {
    result.set(cpuId, 'lpe');
  }
  for (const cpuId of coreInfo.unknownCores?.cpus || []) {
    result.set(cpuId, 'unknown');
  }

  return result;
}

function parsePositiveInteger(value) {
  const numeric = Number.parseInt(String(value ?? '').trim(), 10);
  return Number.isFinite(numeric) && numeric > 0 ? numeric : 0;
}

function expandCpuListText(value) {
  const text = String(value ?? '').trim();
  if (!text) {
    return [];
  }

  const result = [];
  for (const segment of text.split(',')) {
    const part = segment.trim();
    if (!part) {
      continue;
    }

    if (part.includes('-')) {
      const [startText, endText] = part.split('-', 2);
      const start = Number.parseInt(startText, 10);
      const end = Number.parseInt(endText, 10);
      if (Number.isFinite(start) && Number.isFinite(end) && start <= end) {
        for (let cpu = start; cpu <= end; cpu += 1) {
          result.push(cpu);
        }
      }
      continue;
    }

    const cpu = Number.parseInt(part, 10);
    if (Number.isFinite(cpu)) {
      result.push(cpu);
    }
  }

  return uniqueSortedNumbers(result);
}

async function findCacheIndex(cpuId, targetLevel) {
  for (let i = 0; i <= 6; i++) {
    const base = `/sys/devices/system/cpu/cpu${cpuId}/cache/index${i}`;
    const [levelText, typeText] = await Promise.all([
      safeReadText(`${base}/level`),
      safeReadText(`${base}/type`)
    ]);
    if (!levelText) break;
    const level = Number.parseInt(levelText.trim(), 10);
    const type = typeText.trim();
    if (level === targetLevel && type !== 'Instruction') {
      return i;
    }
  }
  return null;
}

function buildCacheMaskInfo(totalWays) {
  const ways = parsePositiveInteger(totalWays);
  if (ways === 0) {
    return {
      ways: 0,
      lowerWays: 0,
      upperWays: 0,
      fullMask: '0x0',
      lowerMask: '0x0',
      upperMask: '0x0'
    };
  }

  const lowerWays = Math.floor(ways / 2);
  const upperWays = ways - lowerWays;
  const fullMask = (1n << BigInt(ways)) - 1n;
  const lowerMask = (1n << BigInt(lowerWays)) - 1n;
  const upperMask = fullMask ^ lowerMask;

  return {
    ways,
    lowerWays,
    upperWays,
    fullMask: `0x${fullMask.toString(16)}`,
    lowerMask: `0x${lowerMask.toString(16)}`,
    upperMask: `0x${upperMask.toString(16)}`
  };
}

async function readMsrValue(cpu, address) {
  try {
    const args = cpu === null || cpu === undefined
      ? [address]
      : ['-p', String(cpu), address];
    const { stdout } = await execFileAsync('rdmsr', args, { maxBuffer: 1024 * 1024 });
    const raw = String(stdout || '').trim();
    if (!raw) {
      return 0n;
    }
    const normalized = raw.startsWith('0x') ? raw : `0x${raw}`;
    return BigInt(normalized);
  } catch {
    return 0n;
  }
}

async function collectHwpPrerequisites() {
  const [aoinfo, fcinfo, hwpEnable] = await Promise.all([
    readMsrValue(null, '0x1a0'),
    readMsrValue(null, '0x1fc'),
    readMsrValue(null, '0x770')
  ]);

  const speedstepEnabled = Number((aoinfo >> 16n) & 0x1n);
  const turboDisabled = Number((aoinfo >> 38n) & 0x1n);
  const eeeTurboDisabled = Number((fcinfo >> 19n) & 0x1n);
  const hwpCheckEnabled = Number(hwpEnable & 0x1n);
  const passed = speedstepEnabled === 1 && turboDisabled === 0 && hwpCheckEnabled === 1;

  return {
    speedstepEnabled,
    turboDisabled,
    eeeTurboDisabled,
    hwpCheckEnabled,
    passed
  };
}

function shouldEnableGtClos(cpuModel) {
  return /1[234]th Gen Intel.* Core.*|Intel.*Atom.*x7[0-9][0-9][0-9].*/i.test(String(cpuModel || ''));
}

async function collectCpuTopologyRuntimePlan(topology) {
  const selected = topology?.selected ?? {};
  const realtimeCpus = uniqueSortedNumbers(selected.realtime || []);
  const guestCpus = uniqueSortedNumbers(selected.guest || []);
  const roboticsCpus = uniqueSortedNumbers(selected.robotics || []);
  const targetKernel = topology?.kernel ?? {};
  const currentCmdline = (await safeReadText('/proc/cmdline')).trim();
  const realtimeCpuSet = new Set(realtimeCpus);
  const currentKernel = {
    irqaffinity: readCmdlineParam(currentCmdline, 'irqaffinity'),
    isolcpus: readCmdlineParam(currentCmdline, 'isolcpus'),
    rcu_nocbs: readCmdlineParam(currentCmdline, 'rcu_nocbs'),
    nohz_full: readCmdlineParam(currentCmdline, 'nohz_full')
  };
  const hardware = await getHardwareInfo();
  const hwpPrerequisites = await collectHwpPrerequisites();
  const coreTypeMap = await loadCpuCoreTypeMap();

  const rawIsolatedCpuDetails = await Promise.all(realtimeCpus.map(async (cpuId) => {
    const [l2Idx, l3Idx] = await Promise.all([findCacheIndex(cpuId, 2), findCacheIndex(cpuId, 3)]);
    const l2Base = l2Idx !== null ? `/sys/devices/system/cpu/cpu${cpuId}/cache/index${l2Idx}` : null;
    const l3Base = l3Idx !== null ? `/sys/devices/system/cpu/cpu${cpuId}/cache/index${l3Idx}` : null;
    const [l2WaysText, l3WaysText, l2SharedCpuText, l3SharedCpuText] = await Promise.all([
      l2Base ? safeReadText(`${l2Base}/ways_of_associativity`) : Promise.resolve(''),
      l3Base ? safeReadText(`${l3Base}/ways_of_associativity`) : Promise.resolve(''),
      l2Base ? safeReadText(`${l2Base}/shared_cpu_list`) : Promise.resolve(''),
      l3Base ? safeReadText(`${l3Base}/shared_cpu_list`) : Promise.resolve('')
    ]);

    return {
      cpu: cpuId,
      coreType: coreTypeMap.get(cpuId) || 'unknown',
      l2Ways: l2WaysText.trim() || 'N/A',
      l3Ways: l3WaysText.trim() || 'N/A',
      l2SharedCpuList: l2SharedCpuText.trim() || '',
      l3SharedCpuList: l3SharedCpuText.trim() || ''
    };
  }));

  const isolatedCpuDetails = rawIsolatedCpuDetails.map((detail) => {
    const l2Cache = buildCacheMaskInfo(detail.l2Ways);
    const hasL3 = detail.l3Ways !== 'N/A';
    const l3Cache = hasL3 ? buildCacheMaskInfo(detail.l3Ways) : null;
    const l2SharedCpus = expandCpuListText(detail.l2SharedCpuList);
    const l3SharedCpus = expandCpuListText(detail.l3SharedCpuList);
    const l2ModuleAllIsolated = l2SharedCpus.length === 0
      ? true
      : l2SharedCpus.every((cpu) => realtimeCpuSet.has(cpu));

    return {
      ...detail,
      cache: {
        l2: {
          ...l2Cache,
          selectedMask: l2ModuleAllIsolated ? l2Cache.fullMask : l2Cache.upperMask,
          mode: l2ModuleAllIsolated ? 'full-mask' : 'upper-half'
        },
        l3: l3Cache ? {
          ...l3Cache,
          selectedMask: l3Cache.upperMask,
          mode: 'upper-half'
        } : {
          ways: 0, present: false,
          selectedMask: 'N/A', fullMask: 'N/A', upperMask: 'N/A', lowerMask: 'N/A'
        }
      },
      cacheModules: {
        l2: l2SharedCpus,
        l3: l3SharedCpus
      },
      cachePolicy: {
        l2: l2ModuleAllIsolated ? 'all-isolated-full-mask' : 'shared-module-upper-half',
        l3: 'isolated-upper-half'
      }
    };
  });

  const warnings = [];
  if (!realtimeCpus.length) {
    warnings.push('The realtime CPU set is empty; the real-time tuning script will not tune any isolated cores.');
  }
  if (currentKernel.isolcpus !== String(targetKernel.isolcpus || '')) {
    warnings.push('The current /proc/cmdline does not match the target isolcpus; a reboot is required for full isolation to take effect.');
  }

  return {
    generatedAt: new Date().toISOString(),
    selected: {
      guest: guestCpus,
      robotics: roboticsCpus,
      realtime: realtimeCpus
    },
    currentKernel,
    targetKernel: {
      irqaffinity: String(targetKernel.irqaffinity || ''),
      isolcpus: String(targetKernel.isolcpus || ''),
      rcu_nocbs: String(targetKernel.rcu_nocbs || ''),
      nohz_full: String(targetKernel.nohz_full || '')
    },
    rebootRequired:
      currentKernel.irqaffinity !== String(targetKernel.irqaffinity || '')
      || currentKernel.isolcpus !== String(targetKernel.isolcpus || '')
      || currentKernel.rcu_nocbs !== String(targetKernel.rcu_nocbs || '')
      || currentKernel.nohz_full !== String(targetKernel.nohz_full || ''),
    hardwareSummary: {
      kernelVersion: hardware.kernelVersion,
      cpuModel: hardware.cpu?.model || 'Unknown CPU',
      logicalCpus: hardware.cpu?.logicalCpus || 0,
      memoryBytes: hardware.memory?.totalBytes || 0
    },
    hwpPrerequisites,
    hwpTargetFreqMhz: 3000,
    catPolicy: {
      l3: 'lower-half for non-isolated / upper-half for isolated',
      l2: 'full-mask when all isolated in module; otherwise lower/upper split',
      gtClosEnabled: shouldEnableGtClos(hardware.cpu?.model || '')
    },
    isolatedCpuDetails,
    warnings,
    plannedActions: [
      {
        key: 'cmdline',
        title: 'Align kernel cmdline',
        detail: `irqaffinity=${targetKernel.irqaffinity || '-'} isolcpus=${targetKernel.isolcpus || '-'} rcu_nocbs=${targetKernel.rcu_nocbs || '-'} nohz_full=${targetKernel.nohz_full || '-'}`
      },
      {
        key: 'runtime-tuning',
        title: 'Runtime real-time tuning',
        detail: 'Tune timer_migration, swapoff, thermal interrupts, C-states, HWP and CAT.'
      },
      {
        key: 'service-install',
        title: 'Install systemd services',
        detail: 'Install and enable the rt-optimization / gpu-forcewake / gpu-freq-control services.'
      },
      {
        key: 'service-mask',
        title: 'Reduce background services',
        detail: 'Mask services and disable automatic updates to reduce background noise and periodic update interference.'
      }
    ]
  };
}

function buildPerIsolateCoreTuningScript(realtimeCpus) {
  const cpuList = uniqueSortedNumbers(realtimeCpus).join(' ');
  return [
    '#!/usr/bin/env bash',
    'set -euo pipefail',
    '',
    `ISOLATED_CPUS=(${cpuList})`,
    'TARGET_FREQ_MHZ=3000',
    '',
    'expand_cpu_list() {',
    '  local input="$1"',
    '  local -a result=()',
    '  local -a parts=()',
    '',
    '  IFS="," read -ra parts <<< "$input"',
    '  for part in "${parts[@]}"; do',
    '    if [[ "$part" == *-* ]]; then',
    '      local start end',
    '      IFS="-" read -r start end <<< "$part"',
    '      for ((i=start; i<=end; i++)); do',
    '        result+=("$i")',
    '      done',
    '    elif [[ -n "$part" ]]; then',
    '      result+=("$part")',
    '    fi',
    '  done',
    '',
    '  printf "%s\\n" "${result[@]}"',
    '}',
    '',
    'build_cache_half_masks() {',
    '  local total_ways="$1"',
    '  local lower_mask upper_mask full_mask lower_ways upper_ways',
    '',
    '  if (( total_ways < 2 )); then',
    '    echo "0x0 0x0"',
    '    return 0',
    '  fi',
    '',
    '  lower_ways=$(( total_ways / 2 ))',
    '  upper_ways=$(( total_ways - lower_ways ))',
    '  lower_mask=$(( (1 << lower_ways) - 1 ))',
    '  full_mask=$(( (1 << total_ways) - 1 ))',
    '  upper_mask=$(( full_mask ^ lower_mask ))',
    '',
    '  printf "0x%x 0x%x\\n" "$lower_mask" "$upper_mask"',
    '}',
    '',
    'cpu_core_type() {',
    '  local cpu="$1"',
    '  local raw_type native_model_id max_atom_nid=3',
    '',
    '  if ! command -v cpuid >/dev/null 2>&1; then',
    '    echo "unknown"',
    '    return 0',
    '  fi',
    '',
    "  raw_type=$(taskset -c \"$cpu\" cpuid -l 0x1a -1 2>/dev/null | grep \"core type\" | awk -F'= ' '{print $2}' | xargs || true)",
    "  native_model_id=$(taskset -c \"$cpu\" cpuid -l 0x1a -1 2>/dev/null | grep \"native model ID\" | awk -F'= ' '{print $2}' | awk '{print $1}' || true)",
    '',
    '  case "$raw_type" in',
    '    "Intel Core") echo "p" ;;',
    '    "Intel Atom")',
    '      if [[ -n "$native_model_id" ]] && (( 16#${native_model_id#0x} >= max_atom_nid )); then',
    '        echo "e"',
    '      else',
    '        echo "lpe"',
    '      fi',
    '      ;;',
    '    *) echo "unknown" ;;',
    '  esac',
    '}',
    '',
    'build_peer_cpu_list() {',
    '  local -a peers=()',
    '  local cpu core_type shared_list peer',
    '',
    '  for cpu in "${ISOLATED_CPUS[@]}"; do',
    '    peers+=("$cpu")',
    '    core_type=$(cpu_core_type "$cpu")',
    '    if [[ "$core_type" != "e" && "$core_type" != "lpe" ]]; then',
    '      continue',
    '    fi',
    '',
    '    shared_list=$(cat "/sys/devices/system/cpu/cpu${cpu}/cache/index2/shared_cpu_list" 2>/dev/null || true)',
    '    if [[ -z "$shared_list" ]]; then',
    '      continue',
    '    fi',
    '',
    '    while read -r peer; do',
    '      [[ -z "$peer" ]] && continue',
    '      peers+=("$peer")',
    '    done < <(expand_cpu_list "$shared_list")',
    '  done',
    '',
    "  printf \"%s\\n\" \"${peers[@]}\" | awk 'NF > 0 {print $1}' | sort -n | uniq",
    '}',
    '',
    'disable_cstates() {',
    '  local cpu cpuidle_dir max_state_index disable_file',
    '  while read -r cpu; do',
    '    [[ -z "$cpu" ]] && continue',
    '    cpuidle_dir="/sys/devices/system/cpu/cpu${cpu}/cpuidle"',
    '    if [[ ! -d "$cpuidle_dir" ]]; then',
    '      continue',
    '    fi',
    '    max_state_index=$(ls "$cpuidle_dir" 2>/dev/null | grep -o "state[0-9]*" | sed "s/state//" | sort -n | tail -1)',
    '    [[ -z "$max_state_index" ]] && continue',
    '    for ((state_index=1; state_index<=max_state_index; state_index++)); do',
    '      disable_file="${cpuidle_dir}/state${state_index}/disable"',
    '      if [[ -w "$disable_file" ]]; then',
    '        echo 1 > "$disable_file"',
    '      fi',
    '    done',
    '  done < <(build_peer_cpu_list)',
    '}',
    '',
    'apply_hwp() {',
    '  local all_cpu_count cpu target_perf cur_hex cap_hex cur_num cap_num cap_max cap_min new_val nominal_perf nominal_freq nom_perf_path nom_freq_path seed_cpu core_type max_perf max_src',
    '  local msr_771 msr_1ad msr_650',
    '  local peer_map',
    '  local aoinfo hwp_enable speedstep_en turbo_dis hwp_en',
    '',
    '  if ! command -v wrmsr >/dev/null 2>&1 || ! command -v rdmsr >/dev/null 2>&1; then',
    '    echo "Skip HWP tuning: wrmsr/rdmsr not available."',
    '    return 0',
    '  fi',
    '',
    '  aoinfo=$(rdmsr 0x1a0 2>/dev/null || echo "0")',
    '  speedstep_en=$(( (16#${aoinfo#0x} >> 16) & 0x1 ))',
    '  turbo_dis=$(( (16#${aoinfo#0x} >> 38) & 0x1 ))',
    '  hwp_enable=$(rdmsr 0x770 2>/dev/null || echo "0")',
    '  hwp_en=$(( 16#${hwp_enable#0x} & 0x1 ))',
    '  if (( speedstep_en != 1 || turbo_dis != 0 || hwp_en != 1 )); then',
    '    echo "Skip HWP tuning: prerequisites not met (SpeedStep=${speedstep_en} TurboDisabled=${turbo_dis} HWP=${hwp_en})"',
    '    return 0',
    '  fi',
    '',
    '  peer_map=$(build_peer_cpu_list | tr "\\n" " ")',
    '  all_cpu_count=$(nproc --all)',
    '',
    '  for cpu in $peer_map; do',
    '    seed_cpu="$cpu"',
    '    core_type=$(cpu_core_type "$cpu")',
    '    nom_perf_path="/sys/devices/system/cpu/cpu${seed_cpu}/acpi_cppc/nominal_perf"',
    '    nom_freq_path="/sys/devices/system/cpu/cpu${seed_cpu}/acpi_cppc/nominal_freq"',
    '    target_perf=33',
    '    if [[ -r "$nom_perf_path" && -r "$nom_freq_path" ]]; then',
    '      nominal_perf=$(< "$nom_perf_path")',
    '      nominal_freq=$(< "$nom_freq_path")',
    '      if (( nominal_perf > 0 && nominal_freq > 0 )); then',
    '        target_perf=$(( TARGET_FREQ_MHZ * nominal_perf / nominal_freq ))',
    '      fi',
    '    fi',
    '    msr_771=$(rdmsr -p "$seed_cpu" 0x771 2>/dev/null || echo "0")',
    '    msr_1ad=$(rdmsr -p "$seed_cpu" 0x1ad 2>/dev/null || echo "0")',
    '    msr_650=$(rdmsr -p "$seed_cpu" 0x650 2>/dev/null || echo "0")',
    '    case "$core_type" in',
    '      "p")',
    '        max_perf=$(( (16#${msr_1ad#0x} >> 56) & 0xff ))',
    '        max_src="0x1ad[63:56]"',
    '        ;;',
    '      "e")',
    '        max_perf=$(( (16#${msr_650#0x} >> 56) & 0xff ))',
    '        max_src="0x650[63:56]"',
    '        ;;',
    '      "lpe")',
    '        max_perf=$(( 16#${msr_771#0x} & 0xff ))',
    '        max_src="0x771[7:0]"',
    '        ;;',
    '      *)',
    '        max_perf=0',
    '        max_src="unknown"',
    '        ;;',
    '    esac',
    '    if (( max_perf > 0 && target_perf > max_perf )); then',
    '      echo "WARN cpu${cpu}: requested perf ${target_perf} exceeds max ${max_perf} (${max_src}), clamped"',
    '      target_perf=$max_perf',
    '    fi',
    '    wrmsr -p"$cpu" 0x774 "$(printf "0x%x" $(( (0 << 24) | (target_perf << 16) | (target_perf << 8) | target_perf )))"',
    '  done',
    '',
    '  for ((cpu=0; cpu<all_cpu_count; cpu++)); do',
    '    if grep -qw "$cpu" <<< "$peer_map"; then',
    '      continue',
    '    fi',
    '    cur_hex=$(rdmsr -p "$cpu" 0x774 2>/dev/null || echo "0")',
    '    cap_hex=$(rdmsr -p "$cpu" 0x771 2>/dev/null || echo "0")',
    '    cur_num=$(( 16#${cur_hex#0x} ))',
    '    cap_num=$(( 16#${cap_hex#0x} ))',
    '    cap_max=$(( cap_num & 0xff ))',
    '    cap_min=$(( (cap_num >> 24) & 0xff ))',
    '    new_val=$(printf "0x%x" $(( (cur_num & 0x00ff0000) | (0x80 << 24) | (cap_max << 8) | cap_min )))',
    '    wrmsr -p"$cpu" 0x774 "$new_val"  # non-isolated: max/min bits[15:0] from 0x771(max[7:0],min[31:24]), keep desired, EPP=0x80',
    '  done',
    '}',
    '',
    'apply_cat() {',
    '  local repr_cpu l3_ways lower_mask upper_mask cpu',
    '',
    '  if [[ ${#ISOLATED_CPUS[@]} -eq 0 ]]; then',
    '    return 0',
    '  fi',
    '  if ! command -v wrmsr >/dev/null 2>&1; then',
    '    echo "Skip CAT tuning: wrmsr not available."',
    '    return 0',
    '  fi',
    '',
    '  repr_cpu="${ISOLATED_CPUS[0]}"',
    '  local l3_idx=""',
    '  for _i in 0 1 2 3 4 5; do',
    '    local _lvl _type',
    '    _lvl=$(cat "/sys/devices/system/cpu/cpu${repr_cpu}/cache/index${_i}/level" 2>/dev/null || true)',
    '    _type=$(cat "/sys/devices/system/cpu/cpu${repr_cpu}/cache/index${_i}/type" 2>/dev/null || true)',
    '    [[ -z "$_lvl" ]] && break',
    '    if [[ "$_lvl" == "3" && "$_type" != "Instruction" ]]; then l3_idx="$_i"; break; fi',
    '  done',
    '  if [[ -n "$l3_idx" ]]; then',
    '    local l3_ways lower_mask upper_mask',
    '    l3_ways=$(cat "/sys/devices/system/cpu/cpu${repr_cpu}/cache/index${l3_idx}/ways_of_associativity" 2>/dev/null || echo "0")',
    '    read -r lower_mask upper_mask <<< "$(build_cache_half_masks "$l3_ways")"',
    '    if [[ "$lower_mask" != "0x0" || "$upper_mask" != "0x0" ]]; then',
    '      wrmsr 0xc90 "$lower_mask"',
    '      wrmsr 0xc91 "$upper_mask"',
    '    else',
    '      echo "Skip L3 CAT: invalid L3 ways."',
    '    fi',
    '  else',
    '    echo "Skip L3 CAT: no L3 cache found on this platform."',
    '  fi',
    '',
    '  # L2 CAT for E-core/LP-E core modules',
    '  local l2_cpu l2_ct l2_shared l2_ways l2_lm l2_um l2_full l2_done=""',
    '  local l2_m_cpu l2_all_iso l2_c l2_found l2_is_iso',
    '  for l2_cpu in "${ISOLATED_CPUS[@]}"; do',
    '    l2_ct=$(cpu_core_type "$l2_cpu")',
    '    if [[ "$l2_ct" != "e" && "$l2_ct" != "lpe" ]]; then continue; fi',
    '    l2_shared=$(cat "/sys/devices/system/cpu/cpu${l2_cpu}/cache/index2/shared_cpu_list" 2>/dev/null || true)',
    '    l2_ways=$(cat "/sys/devices/system/cpu/cpu${l2_cpu}/cache/index2/ways_of_associativity" 2>/dev/null || echo "0")',
    '    if [[ -z "$l2_shared" ]] || (( l2_ways < 2 )); then continue; fi',
    '    if [[ "$l2_done" == *"|${l2_shared}|"* ]]; then continue; fi',
    '    l2_done="${l2_done}|${l2_shared}|"',
    '    read -r l2_lm l2_um <<< "$(build_cache_half_masks "$l2_ways")"',
    '    l2_full=$(printf "0x%x" $(( (1 << l2_ways) - 1 )))',
    '    l2_all_iso=1',
    '    for l2_m_cpu in $(expand_cpu_list "$l2_shared"); do',
    '      l2_found=0',
    '      for l2_c in "${ISOLATED_CPUS[@]}"; do',
    '        if [[ "$l2_c" == "$l2_m_cpu" ]]; then l2_found=1; break; fi',
    '      done',
    '      if [[ "$l2_found" == "0" ]]; then l2_all_iso=0; break; fi',
    '    done',
    '    for l2_m_cpu in $(expand_cpu_list "$l2_shared"); do',
    '      if [[ "$l2_all_iso" == "1" ]]; then',
    '        wrmsr 0xd11 -p"$l2_m_cpu" "$l2_full"',
    '      else',
    '        l2_is_iso=0',
    '        for l2_c in "${ISOLATED_CPUS[@]}"; do',
    '          if [[ "$l2_c" == "$l2_m_cpu" ]]; then l2_is_iso=1; break; fi',
    '        done',
    '        if [[ "$l2_is_iso" == "1" ]]; then',
    '          wrmsr 0xd11 -p"$l2_m_cpu" "$l2_um"',
    '        else',
    '          wrmsr 0xd10 -p"$l2_m_cpu" "$l2_lm"',
    '        fi',
    '      fi',
    '    done',
    '  done',
    '',
    '  local gt_clos_enable=0 model_name_lines',
    '  model_name_lines=$(grep "model name" /proc/cpuinfo | cut -d: -f2 2>/dev/null || true)',
    '  if echo "$model_name_lines" | grep -Eq "1[234]th Gen Intel.* Core.*|Intel.*Atom.*x7[0-9][0-9][0-9].*"; then',
    '    gt_clos_enable=1',
    '  fi',
    '',
    '  for cpu in "${ISOLATED_CPUS[@]}"; do',
    '    wrmsr 0xc8f -p"$cpu" 0x100000000',
    '  done',
    '  if (( gt_clos_enable == 1 )); then',
    '    wrmsr 0x18b0 0x001',
    '    wrmsr 0x18b1 0x001',
    '    wrmsr 0x18b2 0x001',
    '    wrmsr 0x18b3 0x001',
    '  fi',
    '}',
    '',
    'disable_cstates',
    'apply_hwp',
    'apply_cat',
    ''
  ].join('\n');
}

function buildRtOsRuntimeTuningScript() {
  return [
    '#!/usr/bin/env bash',
    'set -euo pipefail',
    '',
    'SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"',
    'SERVICES_1=(systemd-timesyncd.service ovsdb-server.service serial-getty@ttyS2.service containerd.service docker.service fwupd-refresh.timer)',
    'SERVICES_2=(apt-daily.timer apt-daily.service apt-daily-upgrade.timer apt-daily-upgrade.service snapd.socket snapd.service)',
    '',
    'mask_services() {',
    '  local service',
    '  for service in "${SERVICES_1[@]}"; do',
    '    systemctl stop "$service" 2>/dev/null || true',
    '    systemctl disable "$service" 2>/dev/null || true',
    '    systemctl mask "$service" 2>/dev/null || true',
    '  done',
    '  for service in "${SERVICES_2[@]}"; do',
    '    systemctl stop "$service" 2>/dev/null || true',
    '    systemctl disable "$service" 2>/dev/null || true',
    '    systemctl mask "$service" 2>/dev/null || true',
    '  done',
    "  systemctl stop '*.timer' 2>/dev/null || true",
    '}',
    '',
    'disable_updates() {',
    `  [[ -f /etc/apt/apt.conf.d/20auto-upgrades ]] && sed -i 's/APT::Periodic::Update-Package-Lists "1"/APT::Periodic::Update-Package-Lists "0"/' /etc/apt/apt.conf.d/20auto-upgrades || true`,
    `  [[ -f /etc/apt/apt.conf.d/20auto-upgrades ]] && sed -i 's/APT::Periodic::Unattended-Upgrade "1"/APT::Periodic::Unattended-Upgrade "0"/' /etc/apt/apt.conf.d/20auto-upgrades || true`,
    `  [[ -f /etc/apt/apt.conf.d/10periodic ]] && sed -i 's/APT::Periodic::Update-Package-Lists "1"/APT::Periodic::Update-Package-Lists "0"/' /etc/apt/apt.conf.d/10periodic || true`,
    `  [[ -f /etc/apt/apt.conf.d/10periodic ]] && sed -i 's/APT::Periodic::Download-Upgradeable-Packages "1"/APT::Periodic::Download-Upgradeable-Packages "0"/' /etc/apt/apt.conf.d/10periodic || true`,
    `  [[ -f /etc/apt/apt.conf.d/10periodic ]] && sed -i 's/APT::Periodic::AutocleanInterval "1"/APT::Periodic::AutocleanInterval "0"/' /etc/apt/apt.conf.d/10periodic || true`,
    '}',
    '',
    'echo 0 > /proc/sys/kernel/timer_migration',
    'swapoff -a || true',
    'command -v wrmsr >/dev/null 2>&1 && wrmsr -a 0x1b2 0x2000000 || true',
    '',
    'if [[ -x "$SCRIPT_DIR/per_isolate_core_tuning.sh" ]]; then',
    '  "$SCRIPT_DIR/per_isolate_core_tuning.sh"',
    'fi',
    '',
    'mask_services',
    'disable_updates',
    '',
    'detect_gpu_driver() {',
    '  local driver_link',
    '  driver_link=$(readlink -f /sys/class/drm/card0/device/driver 2>/dev/null || true)',
    '  basename "$driver_link"',
    '}',
    '',
    'if [[ "$(detect_gpu_driver)" == "xe" ]]; then',
    '  systemctl enable gpu-forcewake.service 2>/dev/null || true',
    '  systemctl start gpu-forcewake.service 2>/dev/null || true',
    'else',
    '  echo "Skip gpu-forcewake.service enable/start: GPU driver is not xe"',
    'fi',
    'systemctl enable gpu-freq-control.service 2>/dev/null || true',
    'systemctl start gpu-freq-control.service 2>/dev/null || true',
    '',
    `echo '[kvm_tool] RT OS runtime tuned' | tee /dev/kmsg`,
    ''
  ].join('\n');
}

function buildRtOptimizationServiceFile() {
  return [
    '[Unit]',
    'Description=Real-Time optimization OneShot systemd boot service',
    'DefaultDependencies=no',
    'After=network.target multi-user.target graphical.target',
    '',
    '[Service]',
    'Type=oneshot',
    'ExecStart=/usr/share/ei_sdk/rt_os_runtime_tuning.sh',
    'ExecStartPost=/usr/bin/echo "Real-Time optimization service has started successfully."',
    'RemainAfterExit=yes',
    '',
    '[Install]',
    'WantedBy=default.target',
    ''
  ].join('\n');
}

function buildGpuForcewakeServiceFile() {
  return [
    '[Unit]',
    'Description=GPU forcewake control service',
    'DefaultDependencies=no',
    'After=network.target multi-user.target graphical.target',
    '',
    '[Service]',
    'Type=simple',
    'ExecCondition=/bin/bash -c \'test "$(cat /sys/class/drm/card0/device/uevent | grep DRIVER | cut -d= -f2)" = "xe"\'',
    'ExecStart=/bin/bash -c \'exec 3< /sys/kernel/debug/dri/0/forcewake_all; sleep infinity\'',
    'ExecStop=/bin/bash -c \'exec 3<&-\'',
    'Restart=no',
    'RemainAfterExit=yes',
    'KillMode=process',
    '',
    '[Install]',
    'WantedBy=default.target',
    ''
  ].join('\n');
}

function buildGpuFreqControlServiceFile() {
  return [
    '[Unit]',
    'Description=GPU Frequency Control Service',
    'DefaultDependencies=no',
    'After=network.target multi-user.target graphical.target',
    'ConditionPathExists=/sys/class/drm/card0/device/driver',
    '',
    '[Service]',
    'Type=oneshot',
    'Environment=GPU_FREQ_MODE=min',
    'ExecStart=/usr/share/ei_sdk/xe-freq-control.sh start ${GPU_FREQ_MODE}',
    'ExecStartPost=/usr/bin/echo "GPU Frequency Control Service has started successfully."',
    'ExecStop=/usr/share/ei_sdk/xe-freq-control.sh stop',
    'RemainAfterExit=yes',
    '',
    '[Install]',
    'WantedBy=default.target',
    ''
  ].join('\n');
}

function buildXeFreqControlScript() {
  return `#!/bin/bash
#
# GPU frequency control script (xe/i915 unified)
# Supports: start [min|max|<freq>] | stop
#

BACKUP_FILE="/var/tmp/gpu_min_freq_backup"

DRIVER_TYPE=""
MIN_FREQ_PATH=""
MAX_FREQ_PATH=""
BOOST_FREQ_PATH=""
IDLE_FREQ_PATH=""

detect_driver_and_paths() {
    local driver_link driver_name
    driver_link=$(readlink -f /sys/class/drm/card0/device/driver 2>/dev/null || true)
    driver_name=$(basename "\${driver_link}" 2>/dev/null || true)

    if [ "\${driver_name}" = "xe" ]; then
        DRIVER_TYPE="xe"
        MIN_FREQ_PATH="/sys/class/drm/card0/device/tile0/gt0/freq0/min_freq"
        MAX_FREQ_PATH="/sys/class/drm/card0/device/tile0/gt0/freq0/max_freq"
        if [ ! -f "\${MIN_FREQ_PATH}" ] || [ ! -f "\${MAX_FREQ_PATH}" ]; then
            echo "xe driver detected, but xe frequency control files not found"
            return 1
        fi
        return 0
    fi

    if [ "\${driver_name}" = "i915" ]; then
        DRIVER_TYPE="i915"
        MIN_FREQ_PATH="/sys/class/drm/card0/gt_min_freq_mhz"
        MAX_FREQ_PATH="/sys/class/drm/card0/gt_max_freq_mhz"
        BOOST_FREQ_PATH="/sys/class/drm/card0/gt_boost_freq_mhz"
        IDLE_FREQ_PATH="/sys/class/drm/card0/gt_idle_freq_mhz"
        if [ ! -f "\${MIN_FREQ_PATH}" ] || [ ! -f "\${MAX_FREQ_PATH}" ]; then
            echo "i915 driver detected, but i915 min/max frequency files not found"
            return 1
        fi
        return 0
    fi

    echo "Unsupported or undetected GPU driver on card0: \${driver_name:-unknown}"
    return 1
}

save_backup() {
    if [ "\${DRIVER_TYPE}" = "xe" ]; then
        local current_min_freq current_max_freq
        current_min_freq=$(cat "\${MIN_FREQ_PATH}")
        current_max_freq=$(cat "\${MAX_FREQ_PATH}")
        { echo "driver=xe"; echo "min=\${current_min_freq}"; echo "max=\${current_max_freq}"; } > "\${BACKUP_FILE}"
        echo "Saved current xe freq values: min=\${current_min_freq}, max=\${current_max_freq}"
        return 0
    fi

    if [ "\${DRIVER_TYPE}" = "i915" ]; then
        local current_min_freq current_max_freq current_boost_freq current_idle_freq
        current_min_freq=$(cat "\${MIN_FREQ_PATH}")
        current_max_freq=$(cat "\${MAX_FREQ_PATH}")
        if [ -f "\${BOOST_FREQ_PATH}" ]; then
            current_boost_freq=$(cat "\${BOOST_FREQ_PATH}")
        else
            current_boost_freq="NA"
        fi
        if [ -f "\${IDLE_FREQ_PATH}" ]; then
            current_idle_freq=$(cat "\${IDLE_FREQ_PATH}")
        else
            current_idle_freq="NA"
        fi
        { echo "driver=i915"; echo "min=\${current_min_freq}"; echo "max=\${current_max_freq}"; echo "boost=\${current_boost_freq}"; echo "idle=\${current_idle_freq}"; } > "\${BACKUP_FILE}"
        echo "Saved current i915 freq values: min=\${current_min_freq}, max=\${current_max_freq}, boost=\${current_boost_freq}, idle=\${current_idle_freq}"
        return 0
    fi

    echo "Unknown driver type: \${DRIVER_TYPE}"; return 1
}

load_backup_value() {
    awk -F= -v k="\${1}" '\$1 == k { print \$2 }' "\${BACKUP_FILE}"
}

resolve_target_freq() {
    local mode="\$1" min_freq max_freq
    min_freq=$(cat "\${MIN_FREQ_PATH}")
    max_freq=$(cat "\${MAX_FREQ_PATH}")
    if [ -z "\${mode}" ] || [ "\${mode}" = "max" ]; then echo "\${max_freq}"; return 0; fi
    if [ "\${mode}" = "min" ]; then echo "\${min_freq}"; return 0; fi
    if [[ "\${mode}" =~ ^[0-9]+$ ]]; then
        if (( mode < min_freq || mode > max_freq )); then
            echo "Requested frequency \${mode} is out of range [\${min_freq}, \${max_freq}]" >&2; return 1
        fi
        echo "\${mode}"; return 0
    fi
    echo "Invalid frequency mode '\${mode}', expected min|max|<integer_freq>" >&2; return 1
}

start_service() {
    local freq_mode="\$1"
    detect_driver_and_paths || exit 1
    save_backup || exit 1
    local target_freq
    target_freq=$(resolve_target_freq "\${freq_mode}") || exit 1
    echo "Driver: \${DRIVER_TYPE}, target freq: \${target_freq} (mode: \${freq_mode:-max})"

    if [ "\${DRIVER_TYPE}" = "xe" ]; then
        echo "\${target_freq}" > "\${MAX_FREQ_PATH}"
        echo "\${target_freq}" > "\${MIN_FREQ_PATH}"
        echo "Set xe max/min freq to: \${target_freq}"
        echo "Current xe values: max=\$(cat "\${MAX_FREQ_PATH}"), min=\$(cat "\${MIN_FREQ_PATH}")"
        return 0
    fi

    if [ "\${DRIVER_TYPE}" = "i915" ]; then
        if [ -w "\${BOOST_FREQ_PATH}" ]; then
            echo "\${target_freq}" > "\${BOOST_FREQ_PATH}"
        else
            echo "WARNING: i915 boost freq node not writable: \${BOOST_FREQ_PATH}"
        fi
        echo "\${target_freq}" > "\${MAX_FREQ_PATH}"
        echo "\${target_freq}" > "\${MIN_FREQ_PATH}"
        if [ -w "\${IDLE_FREQ_PATH}" ]; then
            echo "\${target_freq}" > "\${IDLE_FREQ_PATH}"
        else
            echo "WARNING: i915 idle freq node not writable: \${IDLE_FREQ_PATH}"
        fi
        echo "Set i915 boost/max/min/idle freq to: \${target_freq}"
        echo "Current i915 values: boost=\$(cat "\${BOOST_FREQ_PATH}" 2>/dev/null || echo "NA"), max=\$(cat "\${MAX_FREQ_PATH}"), min=\$(cat "\${MIN_FREQ_PATH}"), idle=\$(cat "\${IDLE_FREQ_PATH}" 2>/dev/null || echo "NA")"
        return 0
    fi

    echo "Unknown driver type: \${DRIVER_TYPE}"; exit 1
}

stop_service() {
    [ -f "\${BACKUP_FILE}" ] || { echo "Backup file not found, cannot restore"; exit 1; }
    local backup_driver
    backup_driver=$(load_backup_value "driver")

    if [ "\${backup_driver}" = "xe" ]; then
        MIN_FREQ_PATH="/sys/class/drm/card0/device/tile0/gt0/freq0/min_freq"
        MAX_FREQ_PATH="/sys/class/drm/card0/device/tile0/gt0/freq0/max_freq"
        local orig_min orig_max
        orig_min=$(load_backup_value "min"); orig_max=$(load_backup_value "max")
        [ -n "\${orig_max}" ] && echo "\${orig_max}" > "\${MAX_FREQ_PATH}"
        echo "\${orig_min}" > "\${MIN_FREQ_PATH}"
        echo "Restored xe freq values: min=\${orig_min}, max=\${orig_max:-NA}"
    elif [ "\${backup_driver}" = "i915" ]; then
        MIN_FREQ_PATH="/sys/class/drm/card0/gt_min_freq_mhz"
        MAX_FREQ_PATH="/sys/class/drm/card0/gt_max_freq_mhz"
        BOOST_FREQ_PATH="/sys/class/drm/card0/gt_boost_freq_mhz"
        IDLE_FREQ_PATH="/sys/class/drm/card0/gt_idle_freq_mhz"
        local orig_min orig_max orig_boost orig_idle
        orig_min=$(load_backup_value "min"); orig_max=$(load_backup_value "max")
        orig_boost=$(load_backup_value "boost"); orig_idle=$(load_backup_value "idle")
        [ -w "\${BOOST_FREQ_PATH}" ] && [ "\${orig_boost}" != "NA" ] && echo "\${orig_boost}" > "\${BOOST_FREQ_PATH}"
        echo "\${orig_max}" > "\${MAX_FREQ_PATH}"
        echo "\${orig_min}" > "\${MIN_FREQ_PATH}"
        [ -w "\${IDLE_FREQ_PATH}" ] && [ "\${orig_idle}" != "NA" ] && echo "\${orig_idle}" > "\${IDLE_FREQ_PATH}"
        echo "Restored i915 freq values: min=\${orig_min}, max=\${orig_max}, boost=\${orig_boost}, idle=\${orig_idle}"
    else
        echo "Unknown backup format, cannot restore"; exit 1
    fi

    rm -f "\${BACKUP_FILE}"
    echo "Cleanup completed"
}

case "\$1" in
    start) start_service "\${2:-max}" ;;
    stop)  stop_service ;;
    *)     echo "Usage: \$0 start [min|max|<freq>] | stop"; exit 1 ;;
esac
`;
}

function buildRealtimeExecuteScript(runtimeDir) {
  return [
    '#!/usr/bin/env bash',
    'set -euo pipefail',
    '',
    'if [[ $EUID -ne 0 ]]; then',
    `  echo 'Warning: please run with sudo/root.' >&2`,
    '  exit 1',
    'fi',
    '',
    'SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"',
    'INSTALL_ROOT="/usr/share/ei_sdk"',
    '',
    'mkdir -p "$INSTALL_ROOT"',
    'cp "$SCRIPT_DIR/rt-optimization.service" "$INSTALL_ROOT/rt-optimization.service"',
    'cp "$SCRIPT_DIR/rt_os_runtime_tuning.sh" "$INSTALL_ROOT/rt_os_runtime_tuning.sh"',
    'cp "$SCRIPT_DIR/per_isolate_core_tuning.sh" "$INSTALL_ROOT/per_isolate_core_tuning.sh"',
    'cp "$SCRIPT_DIR/gpu-forcewake.service" "$INSTALL_ROOT/gpu-forcewake.service"',
    'cp "$SCRIPT_DIR/gpu-freq-control.service" "$INSTALL_ROOT/gpu-freq-control.service"',
    'cp "$SCRIPT_DIR/xe-freq-control.sh" "$INSTALL_ROOT/xe-freq-control.sh"',
    'chmod +x "$INSTALL_ROOT/rt_os_runtime_tuning.sh" "$INSTALL_ROOT/per_isolate_core_tuning.sh" "$INSTALL_ROOT/xe-freq-control.sh"',
    '',
    'cp "$SCRIPT_DIR/rt-optimization.service" /etc/systemd/system/rt-optimization.service',
    'cp "$SCRIPT_DIR/gpu-forcewake.service" /etc/systemd/system/gpu-forcewake.service',
    'cp "$SCRIPT_DIR/gpu-freq-control.service" /etc/systemd/system/gpu-freq-control.service',
    '',
    'systemctl daemon-reload',
    'systemctl enable rt-optimization.service',
    'systemctl start rt-optimization.service',
    '',
    '"$INSTALL_ROOT/per_isolate_core_tuning.sh" || echo "[kvm_tool] WARNING: per_isolate_core_tuning.sh failed, check HWP prerequisites"',
    'detect_gpu_driver() {',
    '  local driver_link',
    '  driver_link=$(readlink -f /sys/class/drm/card0/device/driver 2>/dev/null || true)',
    '  basename "$driver_link"',
    '}',
    '',
    'if [[ "$(detect_gpu_driver)" == "xe" ]]; then',
    '  systemctl enable gpu-forcewake.service',
    '  systemctl start gpu-forcewake.service || true',
    'else',
    '  echo "Skip gpu-forcewake service: GPU driver is not xe."',
    'fi',
    'systemctl enable gpu-freq-control.service',
    'systemctl start gpu-freq-control.service || true',
    '',
    `echo 'Runtime realtime tuning services installed from ${runtimeDir}'`,
    ''
  ].join('\n');
}

async function stageCpuTopologyRuntimeAssets(plan) {
  const runtimeRoot = path.join(RULE_STORE_DIR, 'cpu_topology_runtime');
  const txid = `tx-${Date.now()}`;
  const runtimeDir = path.join(runtimeRoot, txid);

  await fs.mkdir(runtimeDir, { recursive: true });

  await Promise.all([
    fs.writeFile(path.join(runtimeDir, 'rt-optimization.service'), buildRtOptimizationServiceFile(), 'utf8'),
    fs.writeFile(path.join(runtimeDir, 'gpu-forcewake.service'), buildGpuForcewakeServiceFile(), 'utf8'),
    fs.writeFile(path.join(runtimeDir, 'gpu-freq-control.service'), buildGpuFreqControlServiceFile(), 'utf8'),
    fs.writeFile(path.join(runtimeDir, 'xe-freq-control.sh'), buildXeFreqControlScript(), 'utf8'),
    fs.writeFile(path.join(runtimeDir, 'per_isolate_core_tuning.sh'), buildPerIsolateCoreTuningScript(plan.selected.realtime), 'utf8'),
    fs.writeFile(path.join(runtimeDir, 'rt_os_runtime_tuning.sh'), buildRtOsRuntimeTuningScript(), 'utf8'),
    fs.writeFile(path.join(runtimeDir, 'execute.sh'), buildRealtimeExecuteScript(runtimeDir), 'utf8'),
  ]);

  await Promise.all([
    fs.chmod(path.join(runtimeDir, 'xe-freq-control.sh'), 0o755),
    fs.chmod(path.join(runtimeDir, 'per_isolate_core_tuning.sh'), 0o755),
    fs.chmod(path.join(runtimeDir, 'rt_os_runtime_tuning.sh'), 0o755),
    fs.chmod(path.join(runtimeDir, 'execute.sh'), 0o755),
  ]);

  return {
    txid,
    runtimeDir,
    generatedFiles: [
      path.join(runtimeDir, 'rt-optimization.service'),
      path.join(runtimeDir, 'gpu-forcewake.service'),
      path.join(runtimeDir, 'gpu-freq-control.service'),
      path.join(runtimeDir, 'xe-freq-control.sh'),
      path.join(runtimeDir, 'per_isolate_core_tuning.sh'),
      path.join(runtimeDir, 'rt_os_runtime_tuning.sh'),
      path.join(runtimeDir, 'execute.sh')
    ]
  };
}

async function runCpuTopologyRealtimeConfig({ topology, mode }) {
  const plan = await collectCpuTopologyRuntimePlan(topology);
  const staged = await stageCpuTopologyRuntimeAssets(plan);
  const payload = {
    generatedAt: plan.generatedAt,
    mode,
    txid: staged.txid,
    runtimeDir: staged.runtimeDir,
    sourceRoot: staged.runtimeDir,
    generatedFiles: staged.generatedFiles,
    plan
  };

  if (mode !== 'apply') {
    const preview = await safeReadText(path.join(staged.runtimeDir, 'rt_os_runtime_tuning.sh'));
    return {
      ...payload,
      applied: false,
      preview: preview.split('\n').slice(0, 80).join('\n')
    };
  }

  if (typeof process.getuid === 'function' && process.getuid() !== 0) {
    return {
      ...payload,
      applied: false,
      requiresRoot: true,
      message: 'The backend server is not running as root; the real-time tuning scripts were generated but the systemd/kernel tuning actions were not executed.'
    };
  }

  let stdout = '';
  try {
    const result = await execFileAsync(path.join(staged.runtimeDir, 'execute.sh'), [], { maxBuffer: 4 * 1024 * 1024 });
    stdout = result.stdout || '';
  } catch (error) {
    return {
      ...payload,
      applied: false,
      error: error instanceof Error ? error.message : String(error)
    };
  }

  return {
    ...payload,
    applied: true,
    message: 'Real-time configuration applied.',
    output: stdout.trim()
  };
}

async function getSystemctlState(unitName, subcommand) {
  try {
    const { stdout } = await execFileAsync('systemctl', [subcommand, unitName], { maxBuffer: 1024 * 1024 });
    return (stdout || '').trim() || 'unknown';
  } catch (error) {
    const stderr = error?.stderr || error?.stdout || '';
    return String(stderr || error?.message || 'unknown').trim() || 'unknown';
  }
}

async function getCommandAvailability(command) {
  try {
    const { stdout } = await execFileAsync('sh', ['-lc', `command -v ${command}`], { maxBuffer: 1024 * 1024 });
    return {
      command,
      available: Boolean((stdout || '').trim()),
      path: (stdout || '').trim()
    };
  } catch {
    return {
      command,
      available: false,
      path: ''
    };
  }
}

function quoteShellConfigValue(value) {
  return JSON.stringify(String(value ?? ''));
}

async function detectBootloaderStrategy() {
  const grubDefaultPath = '/etc/default/grub';
  const grubSnippetDir = '/etc/default/grub.d';
  const grubSnippetPath = path.join(grubSnippetDir, '99-kvm-tool-cmdline.cfg');
  const systemdBootEntryDir = '/boot/loader/entries';
  const systemdBootLoaderConf = '/boot/loader/loader.conf';

  if (await fs.stat(grubDefaultPath).then(() => true).catch(() => false)) {
    return {
      kind: 'grub',
      grubDefaultPath,
      grubSnippetDir,
      grubSnippetPath
    };
  }

  if (await fs.stat(systemdBootEntryDir).then(() => true).catch(() => false)) {
    return {
      kind: 'systemd-boot',
      systemdBootEntryDir,
      systemdBootLoaderConf
    };
  }

  return {
    kind: 'unsupported'
  };
}

function buildKernelCmdlineSnippet(kernelCmdline) {
  // GRUB's 10_linux auto-generates BOOT_IMAGE= and root= when building the boot entry.
  // Writing them to GRUB_CMDLINE_LINUX causes both to appear twice in /proc/cmdline after reboot.
  let grubCmdline = removeCmdlineParam(kernelCmdline, 'BOOT_IMAGE');
  grubCmdline = removeCmdlineParam(grubCmdline, 'root');
  const quoted = quoteShellConfigValue(grubCmdline);
  return [
    '# Generated by kvm_tool CPU Topology apply-cmdline',
    '# Neutralize GRUB_CMDLINE_LINUX_DEFAULT so it does not duplicate params already included below.',
    'GRUB_CMDLINE_LINUX_DEFAULT=""',
    `GRUB_CMDLINE_LINUX=${quoted}`,
    ''
  ].join('\n');
}

const ECI_GRUB_SCRIPT_PATH = '/etc/grub.d/10_eci_experimental';
const KVM_TOOL_ECI_OVERRIDE_PATH = '/etc/grub.d/12_kvm_tool_cmdline';

// CPU topology params that kvm_tool owns; these are stripped from ECI's base cmdline
// so kvm_tool's user-configured values take effect instead of ECI's auto-detected ones.
const KVM_OWNED_CMDLINE_PARAMS = ['isolcpus', 'rcu_nocbs', 'nohz_full', 'irqaffinity'];

async function detectECIGrubScript() {
  const stat = await safeStat(ECI_GRUB_SCRIPT_PATH);
  return stat !== null && stat.isFile();
}

// Reads the ECI grub script, extracts its static eci_cmdline_exp string, strips the
// CPU topology params kvm_tool will own, appends i915 firmware path tokens for ARL and
// earlier platforms, then applies platform-specific RT tuning (pstate/cstate replacement,
// efi, iommu=pt, PTL xe/i915 handling).  PTL platform tuning removes any i915 params
// appended for ARL, so order is: strip → append i915 → platform-tune.
// Returns the fully-tuned base cmdline string, or null if the ECI script cannot be parsed.
async function computeECICmdlineBase() {
  const content = await safeReadText(ECI_GRUB_SCRIPT_PATH);

  const match = content.match(/^eci_cmdline_exp="([^"]*)"/m);
  const grubEchoMatch = content.match(/^\s*echo\s+"set\s+eci_cmdline_exp=\\"(.*?)\\""\s*$/m);
  let staticCmdline = match?.[1] || grubEchoMatch?.[1]?.replace(/\\?\${eci_cmdline_exp\}/g, "").trim();
  if (!staticCmdline) return null;

  // Strip params that kvm_tool will provide (may appear as ${isolcpus} shell var refs in file)
  for (const param of KVM_OWNED_CMDLINE_PARAMS) {
    staticCmdline = staticCmdline.replace(new RegExp(`\\s*${param}=\\S*`, 'g'), ' ');
  }

  // Replicate ECI's eci_cmdline_append: i915 firmware path selection based on CPU model.
  // For PTL platforms (xe driver), applyECIPlatformRTTuning below removes these i915 params.
  let append = '';
  const cpuinfo = await safeReadText('/proc/cpuinfo');
  const modelName = (cpuinfo.match(/^model name\s*:\s*(.+)$/m) || [])[1] || '';

  if (/Intel Atom.*x6[0-9]{3}/i.test(modelName)) {
    append += ' i915.enable_guc=0';
  }

  const firmwareDirStat = await safeStat('/usr/lib/firmware/i915/experimental');
  if (firmwareDirStat !== null) {
    if (/1[12]th Gen Intel.* Core.*|Intel.*Atom.*x7[0-9]{3}.*/i.test(modelName)) {
      append += ' i915.guc_firmware_path=i915/experimental/tgl_guc_70.bin';
    } else if (/1[34]th Gen Intel.* Core.*/i.test(modelName)) {
      append += ' i915.guc_firmware_path=i915/experimental/adlp_guc_70.bin';
    } else if (/Intel.* Core.* Ultra [3579].*/i.test(modelName)) {
      append += ' i915.guc_firmware_path=i915/experimental/mtl_guc_70.bin';
      append += ' i915.dmc_firmware_path=i915/experimental/mtl_dmc.bin';
      append += ' i915.gsc_firmware_path=i915/experimental/mtl_gsc_1.bin';
    }
  }

  // Detect whether this system uses the xe GPU driver (PTL/LNL/MTL and newer).
  // detectXeGpuPlatform checks actual hardware state first, then falls back to ECI cmdline.
  const rawCmdline = (staticCmdline + append).replace(/\s+/g, ' ').trim();
  const isXePlatform = await detectXeGpuPlatform(rawCmdline);

  // Apply platform-specific RT tuning last: enforces pstate/cstate/efi/iommu rules and
  // for xe platforms removes i915 params (including any appended above) and handles xe firmware.
  return applyECIPlatformRTTuning(rawCmdline, isXePlatform);
}

// Generates the content of /etc/grub.d/12_kvm_tool_cmdline.
// When executed by grub-mkconfig (after 10_eci_experimental), it outputs grub script
// that re-exports eci_cmdline_exp with kvm_tool's CPU topology params substituted.
// A quoted heredoc is used so special chars (*, $) in the cmdline are emitted literally.
function buildECIOverrideGrubDScript(eciBaseCmdline, kvmCpuParams) {
  const { isolcpus, rcu_nocbs, nohz_full, irqaffinity } = kvmCpuParams;

  const cpuTokens = [
    isolcpus    ? `isolcpus=${isolcpus}`       : '',
    rcu_nocbs   ? `rcu_nocbs=${rcu_nocbs}`     : '',
    nohz_full   ? `nohz_full=${nohz_full}`     : '',
    irqaffinity ? `irqaffinity=${irqaffinity}` : '',
  ].filter(Boolean).join(' ');

  // Merge ECI base (already platform-tuned) with user CPU topology params, then apply the
  // full RT rules: intel_iommu=on, iommu=pt, mce/hpet/rcu tuning, nohz conflict resolution,
  // intel_pstate=enable, dedup.  This ensures the grub script has a complete RT cmdline.
  const merged = `${eciBaseCmdline} ${cpuTokens}`.replace(/\s+/g, ' ').trim();
  const fullCmdline = applyCpuTopologyCmdlineRules(merged);

  // pcstate variant: remove intel_pstate and any residual cstate params (belt-and-suspenders).
  // cstate params should already be absent after applyCpuTopologyCmdlineRules, but we strip
  // again in case any were re-introduced via the ECI base.
  const pcstateCmdline = fullCmdline
    .replace(/\S*max_cstate=\d+\s*/g, '')
    .replace(/(?:^|\s)intel_pstate=\S+/g, ' ')
    .replace(/\s+/g, ' ')
    .trim();

  return [
    '#!/bin/sh',
    '# Generated by kvm_tool: override ECI auto-detected CPU topology parameters.',
    '# Runs after 10_eci_experimental in grub-mkconfig; re-exports eci_cmdline_exp',
    '# with user-configured isolcpus/rcu_nocbs/nohz_full replacing ECI auto-detected values.',
    "cat << 'GRUB_SCRIPT'",
    `set eci_cmdline_exp="${fullCmdline}"`,
    'export eci_cmdline_exp',
    `set eci_cmdline_exp_pcstate="${pcstateCmdline}"`,
    'export eci_cmdline_exp_pcstate',
    'GRUB_SCRIPT',
    '',
  ].join('\n');
}

async function backupSystemFile(sourcePath, backupDir) {
  const exists = await fs.stat(sourcePath).then(() => true).catch(() => false);
  if (!exists) {
    return null;
  }

  await fs.mkdir(backupDir, { recursive: true });
  const backupPath = path.join(backupDir, path.basename(sourcePath));
  await fs.copyFile(sourcePath, backupPath);
  return backupPath;
}

async function updateGrubCmdline(kernelCmdline, backupDir) {
  const strategy = await detectBootloaderStrategy();
  if (strategy.kind !== 'grub') {
    throw new Error('No writable GRUB boot configuration was detected on this system.');
  }

  const eciPresent = await detectECIGrubScript();

  await backupSystemFile(strategy.grubDefaultPath, backupDir);

  async function runUpdateGrub(appliedFiles, backupFiles) {
    const updateGrubAvailable = await getCommandAvailability('update-grub');
    if (updateGrubAvailable.available) {
      const result = await execFileAsync('update-grub', [], { maxBuffer: 4 * 1024 * 1024 });
      return {
        bootloader: eciPresent ? 'grub-eci' : 'grub',
        appliedFiles,
        backupFiles,
        command: 'update-grub',
        output: (result.stdout || '').trim()
      };
    }

    const grub2ConfigCandidates = ['/boot/grub2/grub.cfg', '/boot/grub/grub.cfg'];
    let configPath = '';
    for (const candidate of grub2ConfigCandidates) {
      if (await fs.stat(candidate).then(() => true).catch(() => false)) {
        configPath = candidate;
        break;
      }
    }
    if (!configPath) {
      throw new Error('No usable output target found for update-grub or grub2-mkconfig.');
    }
    const result = await execFileAsync('grub2-mkconfig', ['-o', configPath], { maxBuffer: 4 * 1024 * 1024 });
    return {
      bootloader: eciPresent ? 'grub-eci' : 'grub',
      appliedFiles: [...appliedFiles, configPath],
      backupFiles,
      command: `grub2-mkconfig -o ${configPath}`,
      output: (result.stdout || '').trim()
    };
  }

  if (eciPresent) {
    // ECI path: write /etc/grub.d/12_kvm_tool_cmdline to override eci_cmdline_exp.
    // Remove the legacy /etc/default/grub.d snippet so GRUB_CMDLINE_LINUX stays clean.
    await fs.unlink(strategy.grubSnippetPath).catch(() => {});

    const eciBaseCmdline = await computeECICmdlineBase();
    if (!eciBaseCmdline) {
      throw new Error('Unable to parse the ECI eci_cmdline_exp setting; check /etc/grub.d/10_eci_experimental.');
    }

    const kvmCpuParams = {
      isolcpus:    readCmdlineParam(kernelCmdline, 'isolcpus'),
      rcu_nocbs:   readCmdlineParam(kernelCmdline, 'rcu_nocbs'),
      nohz_full:   readCmdlineParam(kernelCmdline, 'nohz_full'),
      irqaffinity: readCmdlineParam(kernelCmdline, 'irqaffinity') || '0',
    };

    const scriptContent = buildECIOverrideGrubDScript(eciBaseCmdline, kvmCpuParams);
    await fs.writeFile(KVM_TOOL_ECI_OVERRIDE_PATH, scriptContent, 'utf8');
    await fs.chmod(KVM_TOOL_ECI_OVERRIDE_PATH, 0o755);

    return runUpdateGrub([KVM_TOOL_ECI_OVERRIDE_PATH], [strategy.grubDefaultPath]);
  }

  // Non-ECI path: write /etc/default/grub.d/99-kvm-tool-cmdline.cfg as before.
  // Remove the ECI override script if it was left by a previous ECI installation.
  await fs.unlink(KVM_TOOL_ECI_OVERRIDE_PATH).catch(() => {});

  await fs.mkdir(strategy.grubSnippetDir, { recursive: true });
  await fs.writeFile(strategy.grubSnippetPath, buildKernelCmdlineSnippet(kernelCmdline), 'utf8');

  return runUpdateGrub([strategy.grubSnippetPath], [strategy.grubDefaultPath]);
}

async function updateSystemdBootCmdline(kernelCmdline, backupDir) {
  const strategy = await detectBootloaderStrategy();
  if (strategy.kind !== 'systemd-boot') {
    throw new Error('No systemd-boot configuration was detected on this system.');
  }

  const entryNames = (await fs.readdir(strategy.systemdBootEntryDir, { withFileTypes: true }))
    .filter((entry) => entry.isFile() && entry.name.endsWith('.conf'))
    .map((entry) => entry.name)
    .sort();

  if (!entryNames.length) {
    throw new Error('No systemd-boot entry file was found.');
  }

  let defaultEntryName = entryNames[0];
  const loaderConfExists = await fs.stat(strategy.systemdBootLoaderConf).then(() => true).catch(() => false);
  if (loaderConfExists) {
    const loaderConf = await safeReadText(strategy.systemdBootLoaderConf);
    const match = loaderConf.match(/^\s*default\s+(\S+)/m);
    if (match?.[1]) {
      const resolved = entryNames.find((entry) => entry === `${match[1]}.conf` || entry === match[1]);
      if (resolved) {
        defaultEntryName = resolved;
      }
    }
  }

  const entryPath = path.join(strategy.systemdBootEntryDir, defaultEntryName);
  const existingEntry = await safeReadText(entryPath);
  // systemd-boot does not auto-generate BOOT_IMAGE=; strip it so it does not appear as a
  // spurious kernel parameter. root= is intentionally kept — systemd-boot requires it in options.
  const bootCmdline = removeCmdlineParam(kernelCmdline, 'BOOT_IMAGE');
  const nextEntry = existingEntry.match(/^\s*options\s+.*$/m)
    ? existingEntry.replace(/^\s*options\s+.*$/m, `options ${bootCmdline}`)
    : `${existingEntry.trimEnd()}\noptions ${bootCmdline}\n`;

  await backupSystemFile(entryPath, backupDir);
  await fs.writeFile(entryPath, `${nextEntry.trimEnd()}\n`, 'utf8');

  const cmdlinePath = '/etc/kernel/cmdline';
  let appliedFiles = [entryPath];
  if (await fs.stat('/etc/kernel').then(() => true).catch(() => false)) {
    await backupSystemFile(cmdlinePath, backupDir);
    await fs.mkdir(path.dirname(cmdlinePath), { recursive: true });
    await fs.writeFile(cmdlinePath, `${bootCmdline}\n`, 'utf8');
    appliedFiles.push(cmdlinePath);
  }

  return {
    bootloader: 'systemd-boot',
    appliedFiles,
    backupFiles: [entryPath],
    command: `update ${entryPath}`,
    output: ''
  };
}

async function applyCpuTopologyCmdlineToSystem({ topology }) {
  const plan = await collectCpuTopologyRuntimePlan(topology);
  const requestedCmdline = String(topology?.kernelCmdline || '').trim();
  const currentCmdline = (await safeReadText('/proc/cmdline')).trim();
  // Never write a boot configuration that is not derived from this host's
  // actual cmdline: without /proc/cmdline the target cannot be trusted.
  if (!currentCmdline) {
    return {
      applied: false,
      rebootRequired: false,
      kernelCmdline: '',
      plan,
      message: 'Unable to read /proc/cmdline; the kernel cmdline was not written to the boot configuration.'
    };
  }
  if (!requestedCmdline) {
    throw new Error('Missing kernelCmdline to write to the boot configuration.');
  }
  const kernelCmdline = applyCpuTopologyCmdlineRules(syncBootIdentityFromCurrentCmdline(requestedCmdline, currentCmdline));
  if (!kernelCmdline) {
    throw new Error('Missing kernelCmdline to write to the boot configuration.');
  }

  const txid = `cmdline-${Date.now()}`;
  const backupDir = path.join(RULE_STORE_DIR, 'cmdline_backups', txid);
  const strategy = await detectBootloaderStrategy();

  if (typeof process.getuid === 'function' && process.getuid() !== 0) {
    return {
      txid,
      applied: false,
      requiresRoot: true,
      rebootRequired: true,
      bootloader: strategy.kind,
      kernelCmdline,
      plan,
      message: 'The backend server is not running as root; the kernel cmdline was generated but not written to the boot configuration.'
    };
  }

  if (strategy.kind === 'grub') {
    const result = await updateGrubCmdline(kernelCmdline, backupDir);
    return {
      txid,
      applied: true,
      rebootRequired: true,
      bootloader: result.bootloader,
      kernelCmdline,
      plan,
      appliedFiles: result.appliedFiles,
      backupFiles: result.backupFiles,
      command: result.command,
      output: result.output,
      message: 'Kernel cmdline written to the GRUB configuration; reboot for it to take effect.'
    };
  }

  if (strategy.kind === 'systemd-boot') {
    const result = await updateSystemdBootCmdline(kernelCmdline, backupDir);
    return {
      txid,
      applied: true,
      rebootRequired: true,
      bootloader: result.bootloader,
      kernelCmdline,
      plan,
      appliedFiles: result.appliedFiles,
      backupFiles: result.backupFiles,
      command: result.command,
      output: result.output,
      message: 'Kernel cmdline written to the systemd-boot configuration; reboot for it to take effect.'
    };
  }

  return {
    txid,
    applied: false,
    rebootRequired: true,
    bootloader: strategy.kind,
    kernelCmdline,
    plan,
    message: 'No supported boot configuration detected; unable to write the kernel cmdline.'
  };
}

async function verifyCpuTopologyRealtimeConfig({ topology }) {
  const plan = await collectCpuTopologyRuntimePlan(topology);
  const [rtOptimizationEnabled, rtOptimizationActive, gpuForcewakeEnabled, gpuForcewakeActive, gpuFreqEnabled, gpuFreqActive, wrmsrInfo, rdmsrInfo, cpuidInfo] = await Promise.all([
    getSystemctlState('rt-optimization.service', 'is-enabled'),
    getSystemctlState('rt-optimization.service', 'is-active'),
    getSystemctlState('gpu-forcewake.service', 'is-enabled'),
    getSystemctlState('gpu-forcewake.service', 'is-active'),
    getSystemctlState('gpu-freq-control.service', 'is-enabled'),
    getSystemctlState('gpu-freq-control.service', 'is-active'),
    getCommandAvailability('wrmsr'),
    getCommandAvailability('rdmsr'),
    getCommandAvailability('cpuid')
  ]);

  const checks = [
    {
      key: 'irqaffinity',
      label: 'irqaffinity matches',
      expected: plan.targetKernel.irqaffinity || '-',
      actual: plan.currentKernel.irqaffinity || '-',
      pass: plan.currentKernel.irqaffinity === plan.targetKernel.irqaffinity
    },
    {
      key: 'isolcpus',
      label: 'isolcpus matches',
      expected: plan.targetKernel.isolcpus || '-',
      actual: plan.currentKernel.isolcpus || '-',
      pass: plan.currentKernel.isolcpus === plan.targetKernel.isolcpus
    },
    {
      key: 'rcu_nocbs',
      label: 'rcu_nocbs matches',
      expected: plan.targetKernel.rcu_nocbs || '-',
      actual: plan.currentKernel.rcu_nocbs || '-',
      pass: plan.currentKernel.rcu_nocbs === plan.targetKernel.rcu_nocbs
    },
    {
      key: 'nohz_full',
      label: 'nohz_full matches',
      expected: plan.targetKernel.nohz_full || '-',
      actual: plan.currentKernel.nohz_full || '-',
      pass: plan.currentKernel.nohz_full === plan.targetKernel.nohz_full
    },
    {
      key: 'rt-optimization.service',
      label: 'rt-optimization.service status',
      expected: 'enabled/active',
      actual: `${rtOptimizationEnabled}/${rtOptimizationActive}`,
      pass: rtOptimizationEnabled === 'enabled' && rtOptimizationActive === 'active'
    },
    {
      key: 'gpu-forcewake.service',
      label: 'gpu-forcewake.service status',
      expected: 'enabled/active-or-skipped',
      actual: `${gpuForcewakeEnabled}/${gpuForcewakeActive}`,
      pass: ['enabled', 'static'].includes(gpuForcewakeEnabled) || gpuForcewakeActive === 'active'
    },
    {
      key: 'gpu-freq-control.service',
      label: 'gpu-freq-control.service status',
      expected: 'enabled/active-or-skipped',
      actual: `${gpuFreqEnabled}/${gpuFreqActive}`,
      pass: ['enabled', 'static'].includes(gpuFreqEnabled) || gpuFreqActive === 'active'
    },
    {
      key: 'wrmsr',
      label: 'wrmsr tool available',
      expected: 'available',
      actual: wrmsrInfo.available ? wrmsrInfo.path : 'missing',
      pass: wrmsrInfo.available
    },
    {
      key: 'rdmsr',
      label: 'rdmsr tool available',
      expected: 'available',
      actual: rdmsrInfo.available ? rdmsrInfo.path : 'missing',
      pass: rdmsrInfo.available
    },
    {
      key: 'cpuid',
      label: 'cpuid tool available',
      expected: 'available',
      actual: cpuidInfo.available ? cpuidInfo.path : 'missing',
      pass: cpuidInfo.available
    }
  ];

  return {
    generatedAt: new Date().toISOString(),
    plan,
    checks,
    summary: {
      total: checks.length,
      passed: checks.filter((item) => item.pass).length,
      failed: checks.filter((item) => !item.pass).length,
      rebootRequired: plan.rebootRequired
    }
  };
}

function resolveRealHomeDir() {
  try {
    const loginUidText = readFileSync('/proc/self/loginuid', 'utf8').trim();
    const loginUid = Number(loginUidText);
    if (Number.isFinite(loginUid) && loginUid > 0 && loginUid < 0xffffffff) {
      const passwd = readFileSync('/etc/passwd', 'utf8');
      for (const line of passwd.split('\n')) {
        const parts = line.split(':');
        if (parts.length >= 6 && Number(parts[2]) === loginUid) {
          return parts[5];
        }
      }
    }
  } catch {
    // fallback below
  }
  return os.homedir();
}

const RULE_STORE_DIR = path.join(resolveRealHomeDir(), '.kvm_robotics');
const RULE_STORE_FILE = path.join(RULE_STORE_DIR, 'task_group_rules.json');
const VM_CONFIG_FILE = path.join(RULE_STORE_DIR, 'vm_config.json');
const VM_SCRIPTS_DIR = path.join(RULE_STORE_DIR, 'vm_scripts');
const CPU_TOPOLOGY_CONFIG_FILE = path.join(RULE_STORE_DIR, 'cpu_topology_config.json');
const OVERALL_CONFIG_FILE = path.join(RULE_STORE_DIR, 'kvm_config.json');

function computeHugepagesFromMemory(memMiB) {
  const memory = Number(memMiB) || 0;
  if (memory <= 0) {
    return { hugepages1g: 0, hugepages2m: 0 };
  }
  if (memory % 1024 === 0) {
    return { hugepages1g: memory / 1024, hugepages2m: 0 };
  }
  return { hugepages1g: 0, hugepages2m: Math.ceil(memory / 2) };
}

async function loadPersistedRules() {
  const text = await safeReadText(RULE_STORE_FILE);
  if (!text.trim()) {
    return null;
  }
  return normalizeRulesInput(JSON.parse(text));
}

async function savePersistedRules(rules) {
  await fs.mkdir(RULE_STORE_DIR, { recursive: true });
  const normalized = normalizeRulesInput(rules);
  await fs.writeFile(RULE_STORE_FILE, `${JSON.stringify(normalized, null, 2)}\n`, 'utf8');
  return normalized;
}

function applyHugepagesToCmdline(cmdline, count1g, count2m) {
  let text = String(cmdline || '').replace(/\s+/g, ' ').trim();
  // Remove all existing hugepage parameters
  text = text.replace(/(?:^|\s)(?:default_hugepagesz|hugepagesz|hugepages)=\S*/g, ' ');
  text = text.replace(/\s+/g, ' ').trim();

  const c1g = Number(count1g) || 0;
  const c2m = Number(count2m) || 0;
  const tokens = [];

  if (c1g > 0) {
    tokens.push('default_hugepagesz=1G', 'hugepagesz=1G', `hugepages=${c1g}`);
  } else if (c2m > 0) {
    tokens.push('default_hugepagesz=2M', 'hugepagesz=2M', `hugepages=${c2m}`);
  }

  if (tokens.length > 0) {
    text = `${text} ${tokens.join(' ')}`.replace(/\s+/g, ' ').trim();
  }

  return text;
}

async function getCpuTopologyGrubStatus() {
  const strategy = await detectBootloaderStrategy();
  if (strategy.kind === 'grub') {
    const eciPresent = await detectECIGrubScript();
    const targetFile = eciPresent ? KVM_TOOL_ECI_OVERRIDE_PATH : strategy.grubSnippetPath;
    const exists = await fs.stat(targetFile).then(() => true).catch(() => false);
    return {
      kind: 'grub',
      eciPresent,
      targetFile,
      exists
    };
  }
  if (strategy.kind === 'systemd-boot') {
    const exists = await fs.stat('/etc/kernel/cmdline').then(() => true).catch(() => false);
    return {
      kind: 'systemd-boot',
      eciPresent: false,
      targetFile: '/etc/kernel/cmdline',
      exists
    };
  }
  return {
    kind: strategy.kind,
    eciPresent: false,
    targetFile: '',
    exists: false
  };
}

async function applyHugepagesToBootloader({ hugepages1g, hugepages2m }) {
  const status = await getCpuTopologyGrubStatus();
  if (!status.exists) {
    throw new Error('The kernel cmdline boot file generated by the CPU Topology tab does not exist yet, so this operation was blocked. Generate the real-time configuration in the CPU Topology tab first.');
  }

  const strategy = await detectBootloaderStrategy();
  const txid = `hugepage-${Date.now()}`;
  const backupDir = path.join(RULE_STORE_DIR, 'cmdline_backups', txid);

  if (strategy.kind === 'grub') {
    if (status.eciPresent) {
      await backupSystemFile(KVM_TOOL_ECI_OVERRIDE_PATH, backupDir);
      const content = await safeReadText(KVM_TOOL_ECI_OVERRIDE_PATH);
      const match = content.match(/set eci_cmdline_exp="([^"]*)"/);
      if (!match) {
        throw new Error('Unable to parse the eci_cmdline_exp setting in 12_kvm_tool_cmdline.');
      }
      const newCmdline = applyHugepagesToCmdline(match[1], hugepages1g, hugepages2m);
      const newPcstate = newCmdline
        .replace(/\S*max_cstate=\d+\s*/g, '')
        .replace(/intel_pstate=\S+\s*/g, '')
        .replace(/\s+/g, ' ')
        .trim();

      const newContent = content
        .replace(/set eci_cmdline_exp="[^"]*"/, `set eci_cmdline_exp="${newCmdline}"`)
        .replace(/set eci_cmdline_exp_pcstate="[^"]*"/, `set eci_cmdline_exp_pcstate="${newPcstate}"`);

      await fs.writeFile(KVM_TOOL_ECI_OVERRIDE_PATH, newContent, 'utf8');
      await fs.chmod(KVM_TOOL_ECI_OVERRIDE_PATH, 0o755);

      const updateGrubAvailable = await getCommandAvailability('update-grub');
      if (updateGrubAvailable.available) {
        await execFileAsync('update-grub', [], { maxBuffer: 4 * 1024 * 1024 });
      }
      return {
        applied: true,
        targetFile: KVM_TOOL_ECI_OVERRIDE_PATH,
        kernelCmdline: newCmdline
      };
    }

    await backupSystemFile(strategy.grubSnippetPath, backupDir);
    const content = await safeReadText(strategy.grubSnippetPath);
    const match = content.match(/^GRUB_CMDLINE_LINUX=(.*)$/m);
    if (!match) {
      throw new Error('Unable to parse GRUB_CMDLINE_LINUX in 99-kvm-tool-cmdline.cfg.');
    }
    let currentCmdline = '';
    try {
      currentCmdline = JSON.parse(match[1]);
    } catch {
      currentCmdline = match[1].replace(/^["']|["']$/g, '');
    }

    const newCmdline = applyHugepagesToCmdline(currentCmdline, hugepages1g, hugepages2m);
    await fs.writeFile(strategy.grubSnippetPath, buildKernelCmdlineSnippet(newCmdline), 'utf8');

    const updateGrubAvailable = await getCommandAvailability('update-grub');
    if (updateGrubAvailable.available) {
      await execFileAsync('update-grub', [], { maxBuffer: 4 * 1024 * 1024 });
    }
    return {
      applied: true,
      targetFile: strategy.grubSnippetPath,
      kernelCmdline: newCmdline
    };
  }

  if (strategy.kind === 'systemd-boot') {
    const cmdlinePath = '/etc/kernel/cmdline';
    const content = await safeReadText(cmdlinePath);
    const newCmdline = applyHugepagesToCmdline(content, hugepages1g, hugepages2m);
    await backupSystemFile(cmdlinePath, backupDir);
    await fs.writeFile(cmdlinePath, `${newCmdline}\n`, 'utf8');
    return {
      applied: true,
      targetFile: cmdlinePath,
      kernelCmdline: newCmdline
    };
  }

  throw new Error('No supported bootloader configuration detected.');
}

async function loadVmConfig() {
  const text = await safeReadText(VM_CONFIG_FILE);
  if (!text.trim()) {
    return { config: null, corrupted: false };
  }
  try {
    return { config: JSON.parse(text), corrupted: false };
  } catch (e) {
    return { config: null, corrupted: true, error: e.message };
  }
}

const LIBVIRT_HOOKS_QEMU = '/etc/libvirt/hooks/qemu';

async function ensureLibvirtdMemlockUnlimited() {
  const OVERRIDE_DIR = '/etc/systemd/system/libvirtd.service.d';
  const OVERRIDE_FILE = `${OVERRIDE_DIR}/kvm-config-tool-memlock.conf`;
  const CONTENT = '[Service]\nLimitMEMLOCK=infinity\n';

  let existing = null;
  try { existing = await fs.readFile(OVERRIDE_FILE, 'utf8'); } catch { /* not yet created */ }
  if (existing === CONTENT) return false;

  await fs.mkdir(OVERRIDE_DIR, { recursive: true });
  await fs.writeFile(OVERRIDE_FILE, CONTENT, 'utf8');
  try {
    await execFileAsync('systemctl', ['daemon-reload']);
    await execFileAsync('systemctl', ['restart', 'libvirtd']);
  } catch { /* non-fatal */ }
  return true;
}

async function ensureQemuHardLimit(memoryMiB) {
  const QEMU_CONF = '/etc/libvirt/qemu.conf';
  // VFIO double-counts hugepages: prealloc adds them to locked_vm, then vfio_lock_acct
  // adds the same pages again. Use 2x VM memory + 8 GiB to cover both.
  const limitKiB = memoryMiB * 1024 * 2 + 8 * 1024 * 1024;

  let text = '';
  try { text = await fs.readFile(QEMU_CONF, 'utf8'); } catch { return false; }

  const existing = text.match(/^\s*hard_limit\s*=\s*(\d+)/m);
  if (existing && Number(existing[1]) >= limitKiB) return false;

  const newLine = `hard_limit = ${limitKiB}`;
  const updated = existing
    ? text.replace(/^\s*hard_limit\s*=\s*\d+/m, newLine)
    : `${text.trimEnd()}\n${newLine}\n`;

  await fs.writeFile(QEMU_CONF, updated, 'utf8');
  try { await execFileAsync('systemctl', ['restart', 'libvirtd']); } catch { /* non-fatal */ }
  return true;
}

// AppArmor 4.0 (Ubuntu 24.04 kernel 7.x) blocks hugepages memfd when a VM XML
// uses <qemu:override>. Two issues combine:
//
// 1. virt-aa-helper fails to fully parse XML with <qemu:override> and generates
//    an incomplete .files companion that omits the "k" (flock) permission on the
//    domain directory.
//
// 2. AppArmor 4.0 reports ftruncate/mmap on hugepages memfd (MFD_HUGETLB) as
//    operations on name="/" — the root of the kernel-internal hugetlbfs mount.
//    Without an explicit "/ rw," rule, these are silently denied with EPERM,
//    manifesting as: "failed to resize memfd to N: Permission denied"
//
// Fix: install a supplemental rule in libvirt-qemu.d that covers both issues.
// This file persists across virsh start/stop cycles.
async function ensureApparmorQemuOverrideFix() {
  const APPARMOR_DIR = '/etc/apparmor.d/abstractions/libvirt-qemu.d';
  const FIX_FILE = `${APPARMOR_DIR}/10-qemu-override-lock-fix`;
  const CONTENT = [
    '# Managed by kvm-config-tool. Do not edit.',
    '# Supplements permissions that virt-aa-helper omits when domain XML contains',
    '# <qemu:override>. AppArmor 4.0 reports hugepages memfd operations as writes',
    '# to name="/" (the hugetlbfs root); the domain-*/** rule covers file locks.',
    '/ rw,',
    '/var/lib/libvirt/qemu/domain-*/** rwk,',
    '/var/lib/libvirt/qemu/ram/** rwk,',
    '',
  ].join('\n');

  let existing = null;
  try { existing = await fs.readFile(FIX_FILE, 'utf8'); } catch { /* not yet created */ }
  if (existing === CONTENT) return false;

  try {
    await fs.mkdir(APPARMOR_DIR, { recursive: true });
    await fs.writeFile(FIX_FILE, CONTENT, 'utf8');
  } catch {
    return false;
  }
  return true;
}

async function fixLibvirtQemuPathAccess(filePaths) {
  const LIBVIRT_QEMU_USER = 'libvirt-qemu';
  const groupsAdded = [];

  const groupText = await safeReadText('/etc/group');
  const groupLines = groupText.split('\n').filter(Boolean);

  for (const filePath of filePaths.filter(p => p && typeof p === 'string')) {
    // Walk each directory component (exclude the file itself)
    const parts = filePath.split('/').filter(Boolean);
    let testPath = '';
    for (let i = 0; i < parts.length - 1; i++) {
      testPath += '/' + parts[i];
      let stat;
      try { stat = await fs.stat(testPath); } catch { break; }
      if (!stat.isDirectory()) break;

      const mode = stat.mode & 0o777;
      if (mode & 0o001) continue; // others can execute/traverse, no issue

      const groupExec = !!(mode & 0o010);
      if (!groupExec) continue; // group can't traverse either, nothing we can do via group membership

      // Group can traverse but others can't — check if libvirt-qemu is already in this group
      const gid = stat.gid;
      const groupLine = groupLines.find(l => l.split(':')[2] === String(gid));
      if (!groupLine) continue;

      const groupName = groupLine.split(':')[0];
      const members = (groupLine.split(':')[3] || '').split(',').filter(Boolean);
      if (!members.includes(LIBVIRT_QEMU_USER) && !groupsAdded.includes(groupName)) {
        try {
          await execFileAsync('usermod', ['-a', '-G', groupName, LIBVIRT_QEMU_USER]);
          groupsAdded.push(groupName);
        } catch { /* non-fatal */ }
      }
    }
  }

  if (groupsAdded.length > 0) {
    try { await execFileAsync('systemctl', ['restart', 'libvirtd']); } catch { /* non-fatal */ }
  }

  return { groupsAdded, libvirtdRestarted: groupsAdded.length > 0 };
}

async function installLibvirtHook(vmName, hookBlock) {
  const BEGIN = `# --- BEGIN kvm-config-tool: ${vmName} ---`;
  const END = `# --- END kvm-config-tool: ${vmName} ---`;
  const block = `${BEGIN}\n${hookBlock}\n${END}`;

  let existing = '';
  try { existing = await fs.readFile(LIBVIRT_HOOKS_QEMU, 'utf8'); } catch { /* new file */ }

  let content;
  if (!existing.trim()) {
    content = `#!/bin/bash\n# /etc/libvirt/hooks/qemu — managed by kvm-config-tool\n\n${block}\n`;
  } else {
    const bi = existing.indexOf(BEGIN);
    const ei = existing.indexOf(END);
    if (bi !== -1 && ei !== -1) {
      content = existing.slice(0, bi) + block + existing.slice(ei + END.length);
    } else {
      content = `${existing.trimEnd()}\n\n${block}\n`;
    }
  }

  await fs.mkdir('/etc/libvirt/hooks', { recursive: true });
  await fs.writeFile(LIBVIRT_HOOKS_QEMU, content, 'utf8');
  await fs.chmod(LIBVIRT_HOOKS_QEMU, 0o755);
}

async function installNetworkdConfig(networkdConfig) {
  const NETWORKD_DIR = '/etc/systemd/network';
  await fs.mkdir(NETWORKD_DIR, { recursive: true });
  const written = [];
  for (const [filename, content] of Object.entries(networkdConfig)) {
    const filePath = path.join(NETWORKD_DIR, filename);
    let existing = null;
    try { existing = await fs.readFile(filePath, 'utf8'); } catch { /* file does not exist */ }
    if (existing === content) continue;
    await fs.writeFile(filePath, content, 'utf8');
    written.push(filename);
  }
  if (written.length > 0) {
    await execFileAsync('systemctl', ['daemon-reload']);
    await execFileAsync('systemctl', ['enable', '--now', 'systemd-networkd']);
  }
  return written;
}

async function saveVmScriptsAndConfig({ config, qemuScript, libvirtXml, hookScript, networkdConfig }) {
  const vmName = String(config.vmName || 'vm').replace(/[^A-Za-z0-9._-]/g, '_');
  const vmDir = path.join(VM_SCRIPTS_DIR, vmName);
  await fs.mkdir(vmDir, { recursive: true });
  await fs.mkdir(RULE_STORE_DIR, { recursive: true });

  const qemuFile = path.join(vmDir, `start_${vmName}.sh`);
  const xmlFile = path.join(vmDir, `${vmName}.xml`);

  await fs.writeFile(qemuFile, qemuScript, 'utf8');
  await fs.chmod(qemuFile, 0o755);
  await fs.writeFile(xmlFile, libvirtXml, 'utf8');
  await fs.writeFile(VM_CONFIG_FILE, `${JSON.stringify(config, null, 2)}\n`, 'utf8');

  let hookFile = '';
  if (hookScript) {
    hookFile = path.join(vmDir, `qemu-hook-${vmName}.sh`);
    const standalone = `#!/bin/bash\n# Libvirt QEMU hook for ${vmName} — auto-installed to /etc/libvirt/hooks/qemu\n\n${hookScript}\n`;
    await fs.writeFile(hookFile, standalone, 'utf8');
    await fs.chmod(hookFile, 0o755);
    await installLibvirtHook(vmName, hookScript);
  }

  let networkdFiles = [];
  if (networkdConfig && typeof networkdConfig === 'object' && Object.keys(networkdConfig).length > 0) {
    networkdFiles = await installNetworkdConfig(networkdConfig);
  }

  const blkPaths = (config.virtualDevices || [])
    .filter(d => d.type === 'virtio-blk' && d.diskPath)
    .map(d => d.diskPath);
  const pathsToCheck = [config.ovmfPath, config.ovmfVarsPath, ...blkPaths].filter(Boolean);
  const accessFix = await fixLibvirtQemuPathAccess(pathsToCheck);

  const hasPassthrough = (config.passthroughDevices || []).length > 0;
  let memlockFixed = false;
  if (hasPassthrough) {
    const r1 = await ensureLibvirtdMemlockUnlimited();
    const r2 = await ensureQemuHardLimit(config.memoryMiB || 0);
    memlockFixed = r1 || r2;
  }

  // iGPU passthrough with <qemu:override> requires the AppArmor lock-permission fix.
  const hasIgpu = (config.passthroughDevices || []).some(addr =>
    /^(?:0000:)?00:02\.0$/i.test(String(addr))
  );
  let apparmorFixed = false;
  if (hasIgpu) {
    apparmorFixed = await ensureApparmorQemuOverrideFix();
  }

  return { vmDir, qemuFile, xmlFile, hookFile, networkdFiles, configFile: VM_CONFIG_FILE, ...accessFix, memlockFixed, apparmorFixed };
}

async function loadCpuTopologyConfig() {
  const text = await safeReadText(CPU_TOPOLOGY_CONFIG_FILE);
  if (!text.trim()) return null;
  return JSON.parse(text);
}

async function saveCpuTopologyConfig(selected) {
  await fs.mkdir(RULE_STORE_DIR, { recursive: true });
  await fs.writeFile(CPU_TOPOLOGY_CONFIG_FILE, `${JSON.stringify({ selected }, null, 2)}\n`, 'utf8');
}

async function loadOverallConfig() {
  const text = await safeReadText(OVERALL_CONFIG_FILE);
  if (!text.trim()) return null;
  return JSON.parse(text);
}

async function saveOverallConfig(data) {
  await fs.mkdir(RULE_STORE_DIR, { recursive: true });
  await fs.writeFile(OVERALL_CONFIG_FILE, `${JSON.stringify(data, null, 2)}\n`, 'utf8');
}

/**
 * Register all /api/* routes.
 *
 * @param {{ use(prefix: string, handler: (req, res) => unknown): unknown }} middlewares
 *   A connect-compatible middleware stack (Vite's `server.middlewares`, or the
 *   minimal router in server/index.mjs). Handlers receive `req.url` with the
 *   mount prefix stripped, matching connect semantics.
 */
export function registerApiRoutes(middlewares) {
  middlewares.use('/api/hardware', async (_req, res) => {
    try {
      const payload = await getHardwareInfo();
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(payload));
    } catch (error) {
      res.statusCode = 500;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to read hardware information.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/host-fs/list', async (req, res) => {
    try {
      const queryUrl = new URL(req.url || '/', 'http://localhost');
      const dir = queryUrl.searchParams.get('dir') || '/';
      const payload = await listHostDirectory(dir);
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(payload));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to list host directory.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/host-fs/stat', async (req, res) => {
    try {
      const queryUrl = new URL(req.url || '/', 'http://localhost');
      const filePath = queryUrl.searchParams.get('path') || '';
      const stat = filePath ? await safeStat(filePath) : null;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({ path: filePath, exists: stat !== null, isFile: stat?.isFile() ?? false, isDirectory: stat?.isDirectory() ?? false }));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({ error: error instanceof Error ? error.message : String(error) }));
    }
  });

  middlewares.use('/api/host-fs/read', async (req, res) => {
    try {
      const queryUrl = new URL(req.url || '/', 'http://localhost');
      const file = queryUrl.searchParams.get('file') || '';
      const payload = await readHostYamlFile(file);
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(payload));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to read host YAML file.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/host-fs/home', async (_req, res) => {
    try {
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({ homeDir: os.homedir() }));
    } catch (error) {
      res.statusCode = 500;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to resolve home directory.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/task-group/rules', async (req, res) => {
    try {
      if ((req.method || 'GET').toUpperCase() === 'GET') {
        const rules = await loadPersistedRules();
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ rules }));
        return;
      }

      if ((req.method || '').toUpperCase() === 'POST') {
        const body = await readJsonBody(req);
        const saved = await savePersistedRules(body.rules || {});
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ rules: saved, message: 'rules saved' }));
        return;
      }

      res.statusCode = 405;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({ message: 'Method not allowed' }));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to manage task-group rules.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/task-group/apply', async (req, res) => {
    try {
      if ((req.method || '').toUpperCase() !== 'POST') {
        res.statusCode = 405;
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'Method not allowed' }));
        return;
      }

      const body = await readJsonBody(req);
      const mode = body.mode === 'apply' ? 'apply' : 'dry-run';
      process.stderr.write(`[kvm-tool] apply cpuSelection=${JSON.stringify(body.cpuSelection || {})}\n`);
      const report = await evaluateTaskGroupRules({ rules: body.rules || {}, mode, cpuSelection: body.cpuSelection || {}, tasksByGroup: body.tasksByGroup || {} });
      if (mode === 'apply') {
        await savePersistedRules(body.rules || {}).catch(() => {});
      }
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(report));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to apply task-group rules.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/task-group/tasks', async (req, res) => {
    try {
      const method = (req.method || 'GET').toUpperCase();

      if (method === 'GET') {
        const urlObj = new URL(req.url, 'http://localhost');
        const execPath = urlObj.searchParams.get('execPath') || '';
        if (!execPath) {
          res.setHeader('Content-Type', 'application/json; charset=utf-8');
          res.end(JSON.stringify({ tasks: [] }));
          return;
        }
        const stat = await safeStat(execPath);
        const dirPath = stat?.isDirectory() ? execPath : path.dirname(execPath);
        const tasks = (await readTasksManifest(dirPath)) || [];
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ tasks, dirPath }));
        return;
      }

      if (method === 'POST') {
        const body = await readJsonBody(req);
        const execPath = String(body.execPath || '').trim();
        const tasks = Array.isArray(body.tasks) ? body.tasks : [];
        if (!execPath) {
          res.statusCode = 400;
          res.setHeader('Content-Type', 'application/json; charset=utf-8');
          res.end(JSON.stringify({ error: 'execPath is required' }));
          return;
        }
        const stat = await safeStat(execPath);
        const dirPath = stat?.isDirectory() ? execPath : path.dirname(execPath);
        await fs.mkdir(dirPath, { recursive: true });
        const manifestPath = path.join(dirPath, 'tasks.json');
        await fs.writeFile(manifestPath, JSON.stringify(tasks, null, 2), 'utf8');
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'tasks.json saved', manifestPath, taskCount: tasks.length }));
        return;
      }

      res.statusCode = 405;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({ message: 'Method not allowed' }));
    } catch (error) {
      res.statusCode = 500;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to manage task-group tasks.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/cpu-topology/runtime', async (req, res) => {
    try {
      if ((req.method || '').toUpperCase() !== 'POST') {
        res.statusCode = 405;
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'Method not allowed' }));
        return;
      }

      const body = await readJsonBody(req);
      const mode = body.mode === 'apply' ? 'apply' : 'dry-run';
      const report = await runCpuTopologyRealtimeConfig({ topology: body.topology || {}, mode });
      if (mode === 'apply' && body.topology?.selected) {
        await saveCpuTopologyConfig(body.topology.selected).catch(() => {});
      }
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(report));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to run CPU topology realtime configuration.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/cpu-topology/verify', async (req, res) => {
    try {
      if ((req.method || '').toUpperCase() !== 'POST') {
        res.statusCode = 405;
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'Method not allowed' }));
        return;
      }

      const body = await readJsonBody(req);
      const report = await verifyCpuTopologyRealtimeConfig({ topology: body.topology || {} });
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(report));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to verify CPU topology realtime configuration.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/vm-setting/config', async (req, res) => {
    try {
      if ((req.method || 'GET').toUpperCase() !== 'GET') {
        res.statusCode = 405;
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'Method not allowed' }));
        return;
      }
      const result = await loadVmConfig();
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(result));
    } catch (error) {
      res.statusCode = 500;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        config: null,
        corrupted: false,
        message: 'Failed to load VM config.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/vm-setting/check-cmdline', async (_req, res) => {
    try {
      const status = await getCpuTopologyGrubStatus();
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(status));
    } catch (error) {
      res.statusCode = 500;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        exists: false,
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/vm-setting/save', async (req, res) => {
    try {
      if ((req.method || '').toUpperCase() !== 'POST') {
        res.statusCode = 405;
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'Method not allowed' }));
        return;
      }
      const body = await readJsonBody(req);
      const requestedConfig = body.config || {};
      const config = {
        ...requestedConfig,
        ...computeHugepagesFromMemory(requestedConfig.memoryMiB)
      };

      const grubStatus = await getCpuTopologyGrubStatus();
      if (!grubStatus.exists) {
        res.statusCode = 400;
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({
          success: false,
          missingGrubFile: true,
          message: 'The kernel cmdline boot file generated by the CPU Topology tab does not exist yet, so this operation was blocked. Generate the real-time configuration in the CPU Topology tab first.'
        }));
        return;
      }

      const hugepageResult = await applyHugepagesToBootloader({
        hugepages1g: config.hugepages1g,
        hugepages2m: config.hugepages2m
      });

      const result = await saveVmScriptsAndConfig({
        config,
        qemuScript: String(body.qemuScript || ''),
        libvirtXml: String(body.libvirtXml || ''),
        hookScript: body.hookScript ? String(body.hookScript) : '',
        networkdConfig: (body.networkdConfig && typeof body.networkdConfig === 'object') ? body.networkdConfig : {}
      });
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'VM scripts and configuration saved; hugepage settings written to the kernel cmdline.',
        cmdlineWritten: true,
        hugepageResult,
        ...result
      }));
    } catch (error) {
      res.statusCode = 500;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to save VM scripts or apply hugepages.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/cpu-topology/apply-cmdline', async (req, res) => {
    try {
      if ((req.method || '').toUpperCase() !== 'POST') {
        res.statusCode = 405;
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'Method not allowed' }));
        return;
      }

      const body = await readJsonBody(req);
      const report = await applyCpuTopologyCmdlineToSystem({ topology: body.topology || {} });
      if (body.topology?.selected) {
        await saveCpuTopologyConfig(body.topology.selected).catch(() => {});
      }
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify(report));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to apply CPU topology cmdline.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/cpu-topology/config', async (req, res) => {
    try {
      const method = (req.method || 'GET').toUpperCase();
      if (method === 'GET') {
        const config = await loadCpuTopologyConfig();
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ config }));
        return;
      }
      if (method === 'POST') {
        const body = await readJsonBody(req);
        await saveCpuTopologyConfig(body.selected || {});
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'topology config saved' }));
        return;
      }
      res.statusCode = 405;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({ message: 'Method not allowed' }));
    } catch (error) {
      res.statusCode = 500;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to manage CPU topology config.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });

  middlewares.use('/api/config', async (req, res) => {
    try {
      const method = (req.method || 'GET').toUpperCase();
      if (method === 'GET') {
        const config = await loadOverallConfig();
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ config }));
        return;
      }
      if (method === 'POST') {
        const body = await readJsonBody(req);
        await saveOverallConfig(body);
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.end(JSON.stringify({ message: 'config saved' }));
        return;
      }
      res.statusCode = 405;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({ message: 'Method not allowed' }));
    } catch (error) {
      res.statusCode = 400;
      res.setHeader('Content-Type', 'application/json; charset=utf-8');
      res.end(JSON.stringify({
        message: 'Failed to manage overall config.',
        error: error instanceof Error ? error.message : String(error)
      }));
    }
  });
}
