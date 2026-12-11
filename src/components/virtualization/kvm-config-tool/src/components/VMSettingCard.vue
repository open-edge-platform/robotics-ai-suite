<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { computed, onMounted, ref, watch, watchEffect } from 'vue';
import { useI18n } from '../i18n/index.js';

const props = defineProps({
  sharedCpuSet: {
    type: String,
    default: ''
  }
});

const emit = defineEmits(['vm-setting-change', 'vm-saved']);
const { t } = useI18n();

// Placeholder default; users set the actual ivshmem-server path on the target host.
const DEFAULT_IVSHMEM_SERVER_BIN = '/usr/local/bin/ivshmem-server';

const hardware = ref({
  memory: { totalBytes: 0, availableBytes: 0 },
  pcieDevices: []
});

// Async file-existence cache: maps absolute path → boolean (true = exists)
const fileExistsCache = ref({});
async function checkFileExists(filePath) {
  if (!filePath || filePath in fileExistsCache.value) return;
  try {
    const res = await fetch(`/api/host-fs/stat?${new URLSearchParams({ path: filePath })}`);
    if (res.ok) {
      const data = await res.json();
      fileExistsCache.value = { ...fileExistsCache.value, [filePath]: data.exists };
    }
  } catch { /* network error, leave cache empty */ }
}

function pathMissing(p) {
  return p && p in fileExistsCache.value && !fileExistsCache.value[p];
}

const loadError = ref('');
const configError = ref('');
const generationMessage = ref('');
const cmdlineAlert = ref({ type: '', message: '' });
const savedPaths = ref({ vmDir: '', qemuFile: '', xmlFile: '' });
const copyStatus = ref({ qemu: '', libvirt: '' });

const config = ref({
  vmName: 'ubuntu24.04',
  memoryMiB: 8192,
  hugepages1g: 8,
  hugepages2m: 0,
  ovmfPath: '',
  ovmfVarsPath: '',
  selectedPcie: '',
  igpuRomFile: '',
  passthroughDevices: [],
  virtualDevices: []
});

const generated = ref({
  qemuScript: '',
  libvirtXml: '',
  generatedAt: ''
});

function parseCpuSet(text) {
  if (!text) {
    return [];
  }

  const cpus = [];
  for (const token of text.split(',')) {
    const item = token.trim();
    if (!item) {
      continue;
    }

    const rangeMatch = item.match(/^(\d+)-(\d+)$/);
    if (rangeMatch) {
      const start = Number(rangeMatch[1]);
      const end = Number(rangeMatch[2]);
      for (let cpu = start; cpu <= end; cpu += 1) {
        cpus.push(cpu);
      }
      continue;
    }

    if (/^\d+$/.test(item)) {
      cpus.push(Number(item));
    }
  }

  return [...new Set(cpus)].sort((left, right) => left - right);
}

function formatBytes(bytes) {
  if (!bytes) {
    return '0 B';
  }
  const units = ['B', 'KiB', 'MiB', 'GiB', 'TiB'];
  let size = bytes;
  let unitIndex = 0;
  while (size >= 1024 && unitIndex < units.length - 1) {
    size /= 1024;
    unitIndex += 1;
  }
  return `${size.toFixed(size >= 100 || unitIndex === 0 ? 0 : 1)} ${units[unitIndex]}`;
}

function formatMiB(bytes) {
  return Math.floor((bytes || 0) / 1024 / 1024);
}

function computeHugepagesFromMemory(memMiB) {
  const m = Number(memMiB) || 0;
  if (m <= 0) {
    return { hugepages1g: 0, hugepages2m: 0 };
  }
  if (m % 1024 === 0) {
    return { hugepages1g: m / 1024, hugepages2m: 0 };
  }
  return { hugepages1g: 0, hugepages2m: Math.ceil(m / 2) };
}

function resetHugepagesToMemory() {
  const computedPages = computeHugepagesFromMemory(config.value.memoryMiB);
  config.value.hugepages1g = computedPages.hugepages1g;
  config.value.hugepages2m = computedPages.hugepages2m;
}

watch(
  () => config.value.memoryMiB,
  (newMem) => {
    const computedPages = computeHugepagesFromMemory(newMem);
    config.value.hugepages1g = computedPages.hugepages1g;
    config.value.hugepages2m = computedPages.hugepages2m;
  }
);

const hugepageTotalMiB = computed(() => {
  const c1g = Number(config.value.hugepages1g) || 0;
  const c2m = Number(config.value.hugepages2m) || 0;
  return c1g * 1024 + c2m * 2;
});

const sharedCpuList = computed(() => parseCpuSet(props.sharedCpuSet));
const sharedCpuCount = computed(() => sharedCpuList.value.length);
const platformMaxMemoryMiB = computed(() => {
  const totalMiB = formatMiB(hardware.value.memory.totalBytes);
  const availableMiB = formatMiB(hardware.value.memory.availableBytes);
  const platformCap = totalMiB > 0 ? Math.floor(totalMiB * 0.9) : 0;
  const availableCap = availableMiB > 0 ? availableMiB : 0;
  const limit = Math.min(platformCap || availableCap || 0, availableCap || platformCap || 0);
  return limit > 0 ? limit : 0;
});

const availablePcieDevices = computed(() => hardware.value.pcieDevices.filter((device) => !config.value.passthroughDevices.includes(device.address)));

function addVirtualDevice(type) {
  const netCount = config.value.virtualDevices.filter((d) => d.type === 'virtio-net').length;
  const blkCount = config.value.virtualDevices.filter((d) => d.type === 'virtio-blk').length;
  const ivCount = config.value.virtualDevices.filter((d) => d.type === 'ivshmem').length;

  const defaults = {
    'virtio-net': {
      type,
      name: `net${netCount}`,
      tapName: `tap${netCount}`,
      bridge: 'kvm-br0',
      mac: `52:54:00:aa:bb:${String(netCount).padStart(2, '0')}`,
      model: 'virtio'
    },
    'virtio-blk': {
      type,
      name: `disk${blkCount}`,
      diskPath: '/var/lib/libvirt/images/ubuntu24.04.qcow2',
      format: 'qcow2',
      numQueues: 10
    },
    ivshmem: {
      type,
      name: `ivshmem${ivCount}`,
      sizeMiB: 64,
      shmSock: '/tmp/ivshmem.sock',
      vectors: 8,
      serverBin: DEFAULT_IVSHMEM_SERVER_BIN
    },
    monitor: {
      type,
      name: 'monitor0',
      listenHost: '127.0.0.1',
      port: 9999
    },
    console: {
      type,
      name: 'console0'
    }
  };

  if (type === 'monitor' && config.value.virtualDevices.some((d) => d.type === 'monitor')) {
    return;
  }
  if (type === 'console' && config.value.virtualDevices.some((d) => d.type === 'console')) {
    return;
  }
  config.value.virtualDevices.push(defaults[type]);
}

function removeVirtualDevice(index) {
  config.value.virtualDevices.splice(index, 1);
}

function addPassthroughDevice() {
  if (!config.value.selectedPcie) {
    return;
  }
  if (!config.value.passthroughDevices.includes(config.value.selectedPcie)) {
    config.value.passthroughDevices.push(config.value.selectedPcie);
  }
  config.value.selectedPcie = '';
}

function removePassthroughDevice(address) {
  config.value.passthroughDevices = config.value.passthroughDevices.filter((item) => item !== address);
}

function collectValidation() {
  const items = [];
  const vmNamePattern = /^[A-Za-z0-9._-]+$/;
  const memoryLimitMiB = platformMaxMemoryMiB.value;
  const selectedSharedCpus = sharedCpuList.value;
  const pcieMap = new Map(hardware.value.pcieDevices.map((device) => [device.address, device]));

  if (!config.value.vmName) {
    items.push({ level: 'error', title: t('vmSetting.validation.vmNameInvalid'), detail: t('vmSetting.validation.vmNameInvalidDetail') });
  } else if (vmNamePattern.test(config.value.vmName)) {
    items.push({ level: 'pass', title: t('vmSetting.validation.vmNameValid'), detail: t('vmSetting.validation.vmNameValidDetail', { name: config.value.vmName }) });
  } else {
    items.push({ level: 'error', title: t('vmSetting.validation.vmNameInvalid'), detail: t('vmSetting.validation.vmNameInvalidDetail') });
  }

  if (selectedSharedCpus.length > 0) {
    items.push({ level: 'pass', title: t('vmSetting.validation.cpuSynced'), detail: t('vmSetting.validation.cpuSyncedDetail', { cpuset: props.sharedCpuSet || '-' }) });
  } else {
    items.push({ level: 'warn', title: t('vmSetting.validation.cpuNotConfigured'), detail: t('vmSetting.validation.cpuNotConfiguredDetail') });
  }

  if (Number.isInteger(config.value.memoryMiB) && config.value.memoryMiB > 0) {
    if (memoryLimitMiB > 0 && config.value.memoryMiB <= memoryLimitMiB) {
      items.push({ level: 'pass', title: t('vmSetting.validation.memoryValid'), detail: t('vmSetting.validation.memoryValidDetail', { size: config.value.memoryMiB, limit: memoryLimitMiB }) });
    } else if (memoryLimitMiB > 0) {
      items.push({ level: 'warn', title: t('vmSetting.validation.memoryOverLimit'), detail: t('vmSetting.validation.memoryOverLimitDetail', { size: config.value.memoryMiB, limit: memoryLimitMiB }) });
    } else {
      items.push({ level: 'warn', title: t('vmSetting.validation.memoryNoLimit'), detail: t('vmSetting.validation.memoryNoLimitDetail') });
    }
  } else {
    items.push({ level: 'warn', title: t('vmSetting.validation.memoryInvalid'), detail: t('vmSetting.validation.memoryInvalidDetail') });
  }

  const totalHgMiB = hugepageTotalMiB.value;
  if (totalHgMiB >= config.value.memoryMiB && totalHgMiB > 0) {
    items.push({
      level: 'pass',
      title: t('vmSetting.validation.hugepageValid'),
      detail: t('vmSetting.validation.hugepageValidDetail', {
        hg1g: config.value.hugepages1g,
        hg2m: config.value.hugepages2m,
        total: totalHgMiB,
        mem: config.value.memoryMiB
      })
    });
  } else if (totalHgMiB > 0) {
    items.push({
      level: 'warn',
      title: t('vmSetting.validation.hugepageLess'),
      detail: t('vmSetting.validation.hugepageLessDetail', {
        total: totalHgMiB,
        mem: config.value.memoryMiB
      })
    });
  } else {
    items.push({
      level: 'warn',
      title: t('vmSetting.validation.hugepageZero'),
      detail: t('vmSetting.validation.hugepageZeroDetail')
    });
  }

  // Hugepage runtime availability check: warn if the system has fewer free hugepages
  // than the VM requires. The hook will pre-allocate them on virsh start, but it's
  // useful to surface the gap before the user even attempts to launch.
  const hpInfo = hardware.value.hugepages || {};
  const need1g = Number(config.value.hugepages1g) || 0;
  const need2m = Number(config.value.hugepages2m) || 0;
  if (need1g > 0 && 'free1g' in hpInfo && hpInfo.free1g < need1g) {
    items.push({
      level: 'warn',
      title: t('vmSetting.validation.hugepageInsufficient'),
      detail: t('vmSetting.validation.hugepageInsufficientDetail', { need: need1g, free: hpInfo.free1g, size: '1G' })
    });
  }
  if (need2m > 0 && 'free2m' in hpInfo && hpInfo.free2m < need2m) {
    items.push({
      level: 'warn',
      title: t('vmSetting.validation.hugepageInsufficient'),
      detail: t('vmSetting.validation.hugepageInsufficientDetail', { need: need2m, free: hpInfo.free2m, size: '2M' })
    });
  }

  // OVMF firmware paths — warn if the specified path is missing; script is still generated.
  const ovmfCode = config.value.ovmfPath || '/usr/share/OVMF/OVMF_CODE.fd';
  const ovmfVars = config.value.ovmfVarsPath || '/usr/share/OVMF/OVMF_VARS.fd';
  for (const [label, p] of [['OVMF_CODE.fd', ovmfCode], ['OVMF_VARS.fd', ovmfVars]]) {
    if (p in fileExistsCache.value) {
      if (!fileExistsCache.value[p]) {
        items.push({ level: 'warn', title: t('vmSetting.validation.fileNotFound', { label }), detail: p });
      }
    } else {
      checkFileExists(p);
    }
  }

  // Check that all devices in the iGPU's IOMMU group are also in the passthrough list.
  // Devices in the same IOMMU group share power domains and must be passed through together.
  // We use the kernel-reported group (hardware.igpuIommuGroup) so this works on any platform —
  // no need to hardcode BDFs like 00:1f.3 which vary across Intel/AMD SKUs.
  const hasIgpuVga = config.value.passthroughDevices.some(isIgpuAddress);
  if (hasIgpuVga) {
    const igpuGroup = hardware.value.igpuIommuGroup || [];
    if (igpuGroup.length > 0) {
      const normalize = (a) => a.replace(/^0000:/i, '').toLowerCase();
      const passedSet = new Set(config.value.passthroughDevices.map(normalize));
      const missing = igpuGroup.filter((a) => !passedSet.has(normalize(a)));
      if (missing.length > 0) {
        items.push({
          level: 'warn',
          title: t('vmSetting.validation.igpuGroupIncomplete'),
          detail: t('vmSetting.validation.igpuGroupIncompleteDetail', { devices: missing.join(', ') })
        });
      }
    }
  }

  const invalidPassthrough = config.value.passthroughDevices.filter((address) => !pcieMap.has(address));
  if (invalidPassthrough.length === 0) {
    items.push({ level: 'pass', title: t('vmSetting.validation.pcieValid'), detail: config.value.passthroughDevices.length ? t('vmSetting.validation.pcieValidDetail', { devices: config.value.passthroughDevices.join(', ') }) : t('vmSetting.validation.pcieValidNoDevice') });
  } else {
    items.push({ level: 'warn', title: t('vmSetting.validation.pcieInvalid'), detail: t('vmSetting.validation.pcieInvalidDetail', { devices: invalidPassthrough.join(', ') }) });
  }

  const virtualTypes = ['virtio-net', 'virtio-blk', 'ivshmem', 'monitor', 'console'];
  for (const device of config.value.virtualDevices) {
    if (!virtualTypes.includes(device.type)) {
      items.push({ level: 'warn', title: t('vmSetting.validation.deviceTypeInvalid'), detail: t('vmSetting.validation.deviceTypeInvalidDetail', { type: device.type }) });
      continue;
    }
    if (device.type === 'virtio-net') {
      const hasBridge = Boolean(device.bridge);
      const knownBridges = new Set(hardware.value.bridges || []);
      // If the bridge list is empty the API hasn't populated it yet; skip the
      // existence check rather than falsely passing everything.
      const bridgeKnown = knownBridges.size > 0 && device.bridge
        ? knownBridges.has(device.bridge)
        : null;  // null = unknown (list not available)
      const level = !hasBridge ? 'warn' : (bridgeKnown === false ? 'warn' : 'pass');
      items.push({
        level,
        title: t('vmSetting.validation.netConfig'),
        detail: !hasBridge
          ? t('vmSetting.validation.netNoBridge', { name: device.name })
          : bridgeKnown === false
            ? t('vmSetting.validation.netBridgeNotFound', { bridge: device.bridge })
            : t('vmSetting.validation.netConfigOk', { name: device.name, tap: device.tapName || '-', bridge: device.bridge, mac: device.mac || '-' })
      });
    } else if (device.type === 'virtio-blk') {
      const diskPath = device.diskPath || '';
      let diskLevel = 'pass';
      let diskDetail = t('vmSetting.validation.blkConfigDetail', { name: device.name, path: diskPath, format: device.format, queues: device.numQueues || 10 });
      if (!diskPath) {
        diskLevel = 'warn';
        diskDetail = t('vmSetting.validation.blkPathEmpty', { name: device.name || 'disk' });
      } else if (diskPath in fileExistsCache.value && !fileExistsCache.value[diskPath]) {
        diskLevel = 'warn';
        diskDetail = t('vmSetting.validation.fileNotFound', { label: device.name || 'disk' }) + ': ' + diskPath;
      } else if (!(diskPath in fileExistsCache.value)) {
        checkFileExists(diskPath);
      }
      items.push({ level: diskLevel, title: t('vmSetting.validation.blkConfig'), detail: diskDetail });
    } else if (device.type === 'ivshmem') {
      const sizeValid = Number.isInteger(device.sizeMiB) && device.sizeMiB > 0;
      items.push({
        level: sizeValid ? 'pass' : 'warn',
        title: t('vmSetting.validation.ivshmemConfig'),
        detail: sizeValid
          ? t('vmSetting.validation.ivshmemConfigOk', { name: device.name, size: device.sizeMiB, sock: device.shmSock || '/tmp/ivshmem.sock', vectors: device.vectors || 8 })
          : t('vmSetting.validation.ivshmemSizeInvalid')
      });
    } else if (device.type === 'monitor') {
      const portValid = Number.isInteger(device.port) && device.port > 0 && device.port < 65536;
      items.push({
        level: portValid ? 'pass' : 'warn',
        title: t('vmSetting.validation.monitorConfig'),
        detail: portValid
          ? t('vmSetting.validation.monitorConfigOk', { host: device.listenHost || '127.0.0.1', port: device.port })
          : t('vmSetting.validation.monitorPortInvalid')
      });
    } else if (device.type === 'console') {
      items.push({ level: 'pass', title: t('vmSetting.validation.consoleConfig'), detail: t('vmSetting.validation.consoleConfigDetail') });
    }
  }

  return items;
}

const validationItems = computed(() => collectValidation());
const canGenerate = computed(() => validationItems.value.every((item) => item.level === 'pass'));

function buildCpuPinXml() {
  return sharedCpuList.value
    .map((cpu, index) => `    <vcpupin vcpu="${index}" cpuset="${cpu}"/>`)
    .join('\n');
}

function isIgpuAddress(addr) {
  return /^(0000:)?00:02\.0$/i.test(addr);
}

function parseBdf(address) {
  const normalized = address.startsWith('0000:') ? address : `0000:${address}`;
  const m = normalized.match(/^([0-9a-f]{4}):([0-9a-f]{2}):([0-9a-f]{2})\.([0-9a-f])$/i);
  if (!m) return { domain: '0x0000', bus: '0x00', slot: '0x00', fn: '0x0' };
  return {
    domain: `0x${m[1].toLowerCase()}`,
    bus: `0x${m[2].toLowerCase()}`,
    slot: `0x${m[3].toLowerCase()}`,
    fn: `0x${m[4].toLowerCase()}`
  };
}

function buildQemuScript() {
  const cpuSet = props.sharedCpuSet || '';
  const hasPassthrough = config.value.passthroughDevices.length > 0;
  const hasIgpu = config.value.passthroughDevices.some(isIgpuAddress);
  const nonIgpuPassthrough = config.value.passthroughDevices.filter((a) => !isIgpuAddress(a));

  const netDevices = config.value.virtualDevices.filter((d) => d.type === 'virtio-net');
  const blkDevices = config.value.virtualDevices.filter((d) => d.type === 'virtio-blk');
  const ivDevices = config.value.virtualDevices.filter((d) => d.type === 'ivshmem');
  const monDevices = config.value.virtualDevices.filter((d) => d.type === 'monitor');
  const consoleDevices = config.value.virtualDevices.filter((d) => d.type === 'console');
  const hasIvshmem = ivDevices.length > 0;
  const hasMonitor = monDevices.length > 0;
  const hasConsole = consoleDevices.length > 0;

  const lines = ['#!/bin/bash', 'set -euo pipefail', ''];

  // ── Variables ──────────────────────────────────────────────
  lines.push(`VM_NAME="${config.value.vmName}"`);
  lines.push(`SHARED_CPUSET="${cpuSet}"`);
  const ovmfPath = config.value.ovmfPath || '/usr/share/OVMF/OVMF_CODE.fd';
  lines.push(`OVMF_FD="${ovmfPath}"`);
  const ovmfVarsPath = config.value.ovmfVarsPath || '/usr/share/OVMF/OVMF_VARS.fd';
  lines.push(`OVMF_VARS="${ovmfVarsPath}"`);
  blkDevices.forEach((device, i) => {
    lines.push(`DISK${i}="${device.diskPath || ''}"`);
  });
  if (hasIgpu) {
    lines.push('IGPU_BDF="0000:00:02.0"');
    if (config.value.igpuRomFile) {
      lines.push(`IGPU_ROMFILE="${config.value.igpuRomFile}"`);
    }
  }
  if (hasIvshmem) {
    const iv = ivDevices[0];
    lines.push(`IVSHMEM_FILE="/dev/shm/${iv.name || 'ivshmem0'}"`);
    lines.push(`IVSHMEM_SIZE="${iv.sizeMiB || 64}M"`);
    lines.push(`IVSHMEM_SOCK="${iv.shmSock || '/tmp/ivshmem.sock'}"`);
    lines.push(`IVSHMEM_PID="/tmp/ivshmem-server.pid"`);
    lines.push(`IVSHMEM_VECTORS=${iv.vectors || 8}`);
    lines.push(`IVSHMEM_SERVER_BIN="${iv.serverBin || DEFAULT_IVSHMEM_SERVER_BIN}"`);
  }
  lines.push('');

  // ── vfio helpers ───────────────────────────────────────────
  if (hasPassthrough) {
    lines.push(
      'declare -A ORIG_DRIVERS',
      '',
      'vfio_prepare() {',
      '  grep intel_iommu=on /proc/cmdline > /dev/null || { echo "ERROR: intel_iommu=on not in cmdline" >&2; exit 1; }',
      '  modprobe vfio-pci',
      '  modprobe vfio_iommu_type1',
      '}',
      '',
      'vfio_bind() {',
      '  local bdf dev vendor device orig_driver',
      '  for bdf in "$@"; do',
      '    echo "vfio bind: $bdf"',
      '    for dev in $(ls /sys/bus/pci/devices/$bdf/iommu_group/devices); do',
      '      vendor=$(cat /sys/bus/pci/devices/$dev/vendor)',
      '      device=$(cat /sys/bus/pci/devices/$dev/device)',
      '      if [ -e /sys/bus/pci/devices/$dev/driver ]; then',
      '        orig_driver=$(basename "$(readlink /sys/bus/pci/devices/$dev/driver)")',
      '        ORIG_DRIVERS[$dev]="$orig_driver"',
      '        echo "$dev" > /sys/bus/pci/devices/$dev/driver/unbind 2>/dev/null || \\',
      '          echo "  warn: unbind $dev from $orig_driver failed (ignored)"',
      '      fi',
      '      echo "$vendor $device" > /sys/bus/pci/drivers/vfio-pci/new_id 2>/dev/null || true',
      '      echo "$dev" > /sys/bus/pci/drivers/vfio-pci/bind 2>/dev/null || true',
      '      if [ -e /sys/bus/pci/devices/$dev/driver ]; then',
      '        echo "  $(basename "$(readlink /sys/bus/pci/devices/$dev/driver)") <- $dev"',
      '      else',
      '        echo "  warn: $dev has no driver after bind attempt"',
      '      fi',
      '    done',
      '  done',
      '}',
      '',
      'vfio_rebind_all() {',
      '  local dev orig_driver vendor device',
      '  for dev in "${!ORIG_DRIVERS[@]}"; do',
      '    orig_driver="${ORIG_DRIVERS[$dev]}"',
      '    vendor=$(cat /sys/bus/pci/devices/$dev/vendor 2>/dev/null || true)',
      '    device=$(cat /sys/bus/pci/devices/$dev/device 2>/dev/null || true)',
      '    echo "$dev" > /sys/bus/pci/drivers/vfio-pci/unbind 2>/dev/null || true',
      '    echo "$vendor $device" > /sys/bus/pci/drivers/vfio-pci/remove_id 2>/dev/null || true',
      '    if echo "$dev" > /sys/bus/pci/drivers/$orig_driver/bind 2>/dev/null; then',
      '      echo "rebound $dev -> $orig_driver"',
      '    else',
      '      echo "  ERROR: rebind $dev -> $orig_driver FAILED" >&2',
      '    fi',
      '  done',
      '}',
      ''
    );
  }

  // ── display recovery helper (iGPU passthrough only) ────────
  if (hasIgpu) {
    lines.push(
      'display_recover() {',
      '  echo "Recovering host display after iGPU release..."',
      '  # Wait up to 15s for i915/xe to finish firmware load and re-bind',
      '  _waited=0',
      '  while [ $_waited -lt 30 ]; do',
      '    lsmod | grep -qE "^(i915|xe) " && break',
      '    sleep 0.5',
      '    _waited=$((_waited + 1))',
      '  done',
      '  # Re-attach framebuffer console so TTY becomes visible again',
      '  for vtcon in /sys/class/vtconsole/vtcon*/bind; do',
      '    [ -f "$vtcon" ] || continue',
      '    echo 0 > "$vtcon" 2>/dev/null || true',
      '    sleep 0.2',
      '    echo 1 > "$vtcon" 2>/dev/null || true',
      '  done',
      '  # Schedule DM restart via timer (10s) so i915 finishes output enumeration.',
      '  # Fall back to direct restart if systemd-run is unavailable.',
      '  for dm in gdm gdm3 sddm lightdm lxdm; do',
      '    if systemctl is-enabled --quiet "$dm" 2>/dev/null; then',
      '      systemd-run --on-active=10 --unit=display-recover-after-vfio \\',
      '        systemctl restart "$dm" 2>/dev/null \\',
      '        && echo "scheduled $dm restart in 10s via systemd-run" \\',
      '        || systemctl restart "$dm" 2>/dev/null',
      '      break',
      '    fi',
      '  done',
      '}',
      ''
    );
  }

  // ── ivshmem-server setup ────────────────────────────────────
  if (hasIvshmem) {
    lines.push(
      'setup_ivshmem() {',
      '  if [ ! -f "$IVSHMEM_FILE" ]; then',
      '    dd if=/dev/zero of="$IVSHMEM_FILE" bs=1M count=$(echo "$IVSHMEM_SIZE" | tr -d M) 2>/dev/null',
      '    chmod 666 "$IVSHMEM_FILE"',
      '  fi',
      '  if pgrep -f "ivshmem-server.*${IVSHMEM_SOCK}" >/dev/null 2>&1; then',
      '    echo "ivshmem-server already running"',
      '  else',
      '    for f in "$IVSHMEM_SOCK" "$IVSHMEM_PID"; do',
      '      [ -e "$f" ] && { rm -f "$f" 2>/dev/null || true; }',
      '    done',
      '    [ -x "$IVSHMEM_SERVER_BIN" ] || { echo "ERROR: $IVSHMEM_SERVER_BIN not found or not executable" >&2; exit 1; }',
      '    "$IVSHMEM_SERVER_BIN" -F \\',
      '      -S "$IVSHMEM_SOCK" \\',
      '      -M "$(basename "$IVSHMEM_FILE")" \\',
      '      -l "$IVSHMEM_SIZE" \\',
      '      -n "$IVSHMEM_VECTORS" \\',
      '      >/tmp/ivshmem-server.log 2>&1 &',
      '    echo $! > "$IVSHMEM_PID"',
      '    sleep 0.3',
      '    chmod 666 "$IVSHMEM_SOCK"',
      '    echo "ivshmem-server started (pid=$(cat $IVSHMEM_PID))"',
      '  fi',
      '}',
      ''
    );
  }

  // ── Pre-QEMU setup calls ────────────────────────────────────
  if (hasIvshmem) lines.push('setup_ivshmem');
  if (hasPassthrough) {
    // Register EXIT/INT/TERM trap BEFORE any state-changing operation (stop gdm,
    // vfio_bind) so Ctrl+C at any point still triggers display_recover.
    const trapAction = hasIgpu
      ? `trap 'vfio_rebind_all; display_recover' EXIT INT TERM`
      : `trap 'vfio_rebind_all' EXIT INT TERM`;
    lines.push(trapAction);
    lines.push('vfio_prepare');
    if (hasIgpu) lines.push('systemctl stop gdm', 'systemctl is-active --quiet gpu-forcewake.service && systemctl stop gpu-forcewake.service');
    for (const addr of config.value.passthroughDevices) {
      const bdf = addr.match(/^[0-9a-fA-F]{4}:/) ? addr : `0000:${addr}`;
      lines.push(`vfio_bind ${bdf}`);
    }
  }

  // ── guest.slice cgroup setup ──────────────────────────────
  lines.push(
    '# Bootstrap guest.slice',
    'systemctl start kvm-tool-guest-slice-bootstrap.service 2>/dev/null || \\',
    '  systemd-run --unit kvm-tool-guest-slice-bootstrap \\',
    '    --property Slice=guest.slice \\',
    '    --property Type=oneshot \\',
    '    --property RemainAfterExit=yes \\',
    '    /bin/true >/dev/null 2>&1 || true',
    '',
    '# Create a leaf cgroup under guest.slice for QEMU',
    '# (cgroup v2 forbids writing processes to non-leaf cgroups)',
    `QEMU_CGROUP="/sys/fs/cgroup/guest.slice/qemu-\${VM_NAME}"`,
    'mkdir -p "$QEMU_CGROUP"',
    'if [ -n "$SHARED_CPUSET" ]; then',
    '  systemctl set-property --runtime guest.slice "AllowedCPUs=$SHARED_CPUSET" 2>/dev/null || true',
    '  if [ ! -e "$QEMU_CGROUP/cpuset.cpus" ]; then',
    '    echo "+cpuset" | sudo tee $QEMU_CGROUP/../cgroup.subtree_control',
    '  fi',
    '  echo "$SHARED_CPUSET" > "$QEMU_CGROUP/cpuset.cpus" 2>/dev/null || true',
    'fi',
    '# Move this shell into the leaf cgroup; QEMU inherits it on fork',
    'echo $$ > "$QEMU_CGROUP/cgroup.procs"',
    ''
  );

  // ── QEMU command ────────────────────────────────────────────
  // PCIe slot counter: iGPU occupies 02, regular devices start at 03
  let slot = 3;
  const nextAddr = () => {
    const hex = slot.toString(16).padStart(2, '0');
    slot += 1;
    return hex;
  };

  const hugepageSize = (Number(config.value.hugepages1g) || 0) > 0 ? '1G' : '2M';

  const qLines = [
    'QEMU_ARGS=(',
    '  -nodefaults',
    '  -name',
    `  ${config.value.vmName},debug-threads=on`,
    '  -machine',
    '  q35,kernel-irqchip=split',
    '  -device',
    '  intel-iommu,intremap=off,caching-mode=on,aw-bits=39',
    '  -enable-kvm',
    '  -cpu',
    '  host,hv_time',
    '  -smp',
    `  ${sharedCpuCount.value || 1}`,
    '  -m',
    `  ${hugepageTotalMiB.value}`,
    '  -object',
    `  memory-backend-memfd,id=mem0,size=${hugepageTotalMiB.value}M,hugetlb=on,hugetlbsize=${hugepageSize},prealloc=on`,
    '  -numa',
    '  node,memdev=mem0',
    '  -drive',
    '  if=pflash,format=raw,readonly=on,file=$OVMF_FD',
    '  -drive',
    '  if=pflash,format=raw,file=$OVMF_VARS',
    '  -display',
    '  none'
  ];

  if (hasMonitor) {
    const mon = monDevices[0];
    qLines.push('  -monitor', `  telnet:${mon.listenHost || '127.0.0.1'}:${mon.port || 9999},server,nowait`);
  }
  if (hasConsole) {
    qLines.push('  -serial', '  mon:stdio');
  }

  // virtio-net — TAP pre-created by systemd-networkd, already bridged to kvm-br0
  netDevices.forEach((device, i) => {
    const tap = device.tapName || `tap${i}`;
    const mac = device.mac || `52:54:00:aa:bb:${String(i).padStart(2, '0')}`;
    const addr = nextAddr();
    qLines.push('  -netdev', `  tap,id=net${i},ifname=${tap},script=no,downscript=no,vhost=on`);
    qLines.push('  -device', `  virtio-net-pci,netdev=net${i},mac=${mac},bus=pcie.0,addr=${addr}.0`);
  });

  // virtio-blk
  blkDevices.forEach((device, i) => {
    const addr = nextAddr();
    const queues = device.numQueues || 10;
    qLines.push('  -device', `  virtio-blk-pci,num-queues=${queues},drive=disk${i},id=blk${i},bus=pcie.0,addr=${addr}.0`);
    qLines.push('  -drive');
    qLines.push(`  if=none,id=disk${i},format=${device.format || 'qcow2'},file=$DISK${i}`);
  });

  // non-iGPU passthrough
  nonIgpuPassthrough.forEach((address) => {
    const short = address.replace(/^0000:/, '');
    const addr = nextAddr();
    qLines.push('  -device', `  vfio-pci,host=${short},bus=pcie.0,addr=${addr}.0`);
  });

  // iGPU (must be at addr=02.0)
  if (hasIgpu) {
    const romPart = config.value.igpuRomFile ? ',romfile=$IGPU_ROMFILE' : ',rombar=0';
    qLines.push('  -device', `  vfio-pci,host=00:02.0,id=hostdev0,bus=pcie.0,addr=02.0,x-igd-opregion=on${romPart}`);
  }

  // ivshmem-doorbell
  ivDevices.forEach((device, i) => {
    const sock = device.shmSock || '/tmp/ivshmem.sock';
    const vectors = device.vectors || 8;
    const addr = nextAddr();
    qLines.push('  -chardev', `  socket,path=${sock},id=ivshmem-sock${i}`);
    qLines.push('  -device', `  ivshmem-doorbell,chardev=ivshmem-sock${i},vectors=${vectors},bus=pcie.0,addr=${addr}.0`);
  });

  lines.push(...qLines, ')', '', 'qemu-system-x86_64 "${QEMU_ARGS[@]}"', '');

  // ── Post-QEMU: remove leaf cgroup ────────────────────────────
  // Note: vfio_rebind_all (and display_recover for iGPU) are invoked by the
  // EXIT trap set before vfio_bind, covering both normal and abnormal QEMU exit.
  lines.push(
    '# Remove QEMU leaf cgroup',
    'rmdir "$QEMU_CGROUP" 2>/dev/null || true',
    ''
  );

  return lines.join('\n');
}

function buildLibvirtXml() {
  const cpuSet = props.sharedCpuSet || '';
  const ovmfPath = config.value.ovmfPath || '/usr/share/OVMF/OVMF_CODE.fd';
  const ovmfVarsPath = config.value.ovmfVarsPath || '/usr/share/OVMF/OVMF_VARS.fd';
  const nvramPath = `/var/lib/libvirt/qemu/nvram/${config.value.vmName}_VARS.fd`;
  const hugepageSize = (Number(config.value.hugepages1g) || 0) > 0 ? '1' : '2';
  const hugepageUnit = (Number(config.value.hugepages1g) || 0) > 0 ? 'G' : 'M';

  const netDevices = config.value.virtualDevices.filter((d) => d.type === 'virtio-net');
  const blkDevices = config.value.virtualDevices.filter((d) => d.type === 'virtio-blk');
  const ivDevices = config.value.virtualDevices.filter((d) => d.type === 'ivshmem');
  const monDevices = config.value.virtualDevices.filter((d) => d.type === 'monitor');
  const consoleDevices = config.value.virtualDevices.filter((d) => d.type === 'console');
  const hasPassthrough = config.value.passthroughDevices.length > 0;
  const nonIgpuPassthrough = config.value.passthroughDevices.filter((a) => !isIgpuAddress(a));
  const hasIgpu = config.value.passthroughDevices.some(isIgpuAddress);

  // PCIe guest slot counter — mirrors buildQemuScript slot allocation (iGPU hardcoded at 02)
  let slot = 3;
  const nextSlot = () => { const h = slot.toString(16).padStart(2, '0'); slot += 1; return h; };

  const deviceParts = [];

  // virtio-net (-netdev tap + -device virtio-net-pci,addr=XX.0)
  netDevices.forEach((device, i) => {
    const mac = device.mac || `52:54:00:aa:bb:${String(i).padStart(2, '0')}`;
    const gs = nextSlot();
    deviceParts.push(
      `    <interface type="bridge">\n` +
      `      <source bridge="${device.bridge || 'kvm-br0'}"/>\n` +
      `      <mac address="${mac}"/>\n` +
      `      <model type="virtio"/>\n` +
      `      <address type="pci" domain="0x0000" bus="0x00" slot="0x${gs}" function="0x0"/>\n` +
      `    </interface>`
    );
  });

  // virtio-blk (-device virtio-blk-pci,num-queues=N,addr=XX.0)
  blkDevices.forEach((device, i) => {
    const gs = nextSlot();
    const queues = device.numQueues || 10;
    deviceParts.push(
      `    <disk type="file" device="disk">\n` +
      `      <driver name="qemu" type="${device.format || 'qcow2'}" queues="${queues}"/>\n` +
      `      <source file="${device.diskPath}"/>\n` +
      `      <target dev="vd${String.fromCharCode(97 + i)}" bus="virtio"/>\n` +
      `      <address type="pci" domain="0x0000" bus="0x00" slot="0x${gs}" function="0x0"/>\n` +
      `    </disk>`
    );
  });

  // monitor (-monitor telnet:...) — no libvirt equivalent
  if (monDevices.length > 0) {
    const mon = monDevices[0];
    deviceParts.push(`    <!-- monitor: telnet ${mon.listenHost || '127.0.0.1'}:${mon.port || 9999} (QEMU only, no libvirt equivalent) -->`);
  }

  // console (-serial mon:stdio)
  if (consoleDevices.length > 0) {
    deviceParts.push(
      `    <serial type="pty">\n` +
      `      <target type="isa-serial" port="0"/>\n` +
      `    </serial>\n` +
      `    <console type="pty">\n` +
      `      <target type="serial" port="0"/>\n` +
      `    </console>`
    );
  }

  // non-iGPU passthrough (-device vfio-pci,host=XX:XX.X,addr=XX.0)
  // Explicit <alias name="hostdevN"> pins the QEMU device id so that any
  // subsequent -set device.hostdevN.* arguments reliably find the device.
  nonIgpuPassthrough.forEach((address, idx) => {
    const gs = nextSlot();
    const bdf = parseBdf(address);
    deviceParts.push(
      `    <hostdev mode="subsystem" type="pci" managed="yes">\n` +
      `      <alias name="hostdev${idx}"/>\n` +
      `      <source>\n` +
      `        <address domain="${bdf.domain}" bus="${bdf.bus}" slot="${bdf.slot}" function="${bdf.fn}"/>\n` +
      `      </source>\n` +
      `      <address type="pci" domain="0x0000" bus="0x00" slot="0x${gs}" function="0x0"/>\n` +
      `    </hostdev>`
    );
  });

  // iGPU alias index follows all non-iGPU hostdevs so the -set command targets the right device.
  const igpuAlias = `hostdev${nonIgpuPassthrough.length}`;

  // iGPU (-device vfio-pci,host=00:02.0,x-igd-opregion=on,rombar=0,addr=02.0)
  // x-igd-opregion is injected via <qemu:override> below. The legacy <qemu:commandline>
  // -set approach does not work with QEMU 8.x + libvirt 10+, which use JSON device
  // definitions that are incompatible with the -set legacy format.
  if (hasIgpu) {
    const romLine = config.value.igpuRomFile
      ? `      <rom file="${config.value.igpuRomFile}"/>`
      : `      <rom bar="off"/>`;
    deviceParts.push(
      `    <hostdev mode="subsystem" type="pci" managed="yes">\n` +
      `      <alias name="${igpuAlias}"/>\n` +
      `      <source>\n` +
      `        <address domain="0x0000" bus="0x00" slot="0x02" function="0x0"/>\n` +
      `      </source>\n` +
      romLine + `\n` +
      `      <address type="pci" domain="0x0000" bus="0x00" slot="0x02" function="0x0"/>\n` +
      `    </hostdev>`
    );
  }

  // ivshmem-doorbell (-chardev socket + -device ivshmem-doorbell,addr=XX.0)
  ivDevices.forEach((device, i) => {
    const gs = nextSlot();
    const sock = device.shmSock || '/tmp/ivshmem.sock';
    const vectors = device.vectors || 8;
    deviceParts.push(
      `    <shmem name="${device.name || `ivshmem${i}`}">\n` +
      `      <model type="ivshmem-doorbell"/>\n` +
      `      <server path="${sock}"/>\n` +
      `      <msi vectors="${vectors}" ioeventfd="on"/>\n` +
      `      <address type="pci" domain="0x0000" bus="0x00" slot="0x${gs}" function="0x0"/>\n` +
      `    </shmem>`
    );
  });

  // suppress default VGA (-display none)
  deviceParts.push(`    <video>\n      <model type="none"/>\n    </video>`);

  // Intel IOMMU (-device intel-iommu,intremap=off,caching-mode=on,aw-bits=39)
  deviceParts.push(`    <iommu model="intel">\n      <driver intremap="off" caching_mode="on" aw_bits="39"/>\n    </iommu>`);

  const lines = [
    hasIgpu
      ? `<domain type="kvm" xmlns:qemu="http://libvirt.org/schemas/domain/qemu/1.0">`
      : `<domain type="kvm">`,
    `  <name>${config.value.vmName}</name>`,
    `  <memory unit="MiB">${config.value.memoryMiB}</memory>`,
    `  <currentMemory unit="MiB">${config.value.memoryMiB}</currentMemory>`,
    `  <memoryBacking>`,
    `    <hugepages>`,
    `      <page size="${hugepageSize}" unit="${hugepageUnit}"/>`,
    `    </hugepages>`,
    // memfd avoids MAP_LOCKED pre-locking of hugepages that would cause
    // double-counting in mm->locked_vm when VFIO later pins the same pages.
    ...(hasPassthrough ? [
      `    <source type="memfd"/>`,
      `    <access mode="shared"/>`
    ] : []),
    `  </memoryBacking>`,
    // memtune: set hard RLIMIT_MEMLOCK for QEMU when passthrough devices are present.
    // VFIO DMA mapping double-counts hugepages: prealloc touches them into locked_vm,
    // then vfio_lock_acct() adds the same pages again. Safe formula: 2x VM memory + 8 GiB.
    ...(hasPassthrough ? [
      `  <memtune>`,
      `    <hard_limit unit="KiB">${config.value.memoryMiB * 1024 * 2 + 8 * 1024 * 1024}</hard_limit>`,
      `  </memtune>`
    ] : []),
    `  <vcpu placement="static">${sharedCpuCount.value || 1}</vcpu>`,
    `  <os>`,
    `    <type arch="x86_64" machine="q35">hvm</type>`,
    `    <loader readonly="yes" type="pflash">${ovmfPath}</loader>`,
    `    <nvram template="${ovmfVarsPath}">${nvramPath}</nvram>`,
    `    <boot dev="hd"/>`,
    `  </os>`,
    `  <features>`,
    `    <acpi/>`,
    `    <apic/>`,
    `    <ioapic driver="qemu"/>`,
    `  </features>`,
    `  <cpu mode="host-passthrough"/>`,
    `  <cputune>`,
    buildCpuPinXml(),
    `  </cputune>`,
    `  <devices>`,
    deviceParts.join('\n'),
    `  </devices>`,
    `  <!-- vm cpuset synced from CPU Topology shared group: ${cpuSet || '-'} -->`
  ];

  if (hasIgpu) {
    lines.push(
      `  <qemu:override>`,
      `    <qemu:device alias="${igpuAlias}">`,
      `      <qemu:frontend>`,
      `        <qemu:property name="x-igd-opregion" type="bool" value="true"/>`,
      `      </qemu:frontend>`,
      `    </qemu:device>`,
      `  </qemu:override>`
    );
  }

  lines.push(`</domain>`);
  return lines.join('\n');
}

function buildHookScript() {
  const ivDevices = config.value.virtualDevices.filter((d) => d.type === 'ivshmem');
  const hasIgpu = config.value.passthroughDevices.some(isIgpuAddress);
  const hasPassthrough = config.value.passthroughDevices.length > 0;
  const need1g = Number(config.value.hugepages1g) || 0;
  const need2m = Number(config.value.hugepages2m) || 0;
  const needHugepages = need1g > 0 || need2m > 0;
  if (ivDevices.length === 0 && !hasIgpu && !needHugepages && !hasPassthrough) return '';

  const vmName = config.value.vmName;
  const lines = [`if [ "$1" = "${vmName}" ]; then`];

  ivDevices.forEach((device, i) => {
    const name = device.name || `ivshmem${i}`;
    const sizeMiB = device.sizeMiB || 64;
    const sock = device.shmSock || '/tmp/ivshmem.sock';
    const vectors = device.vectors || 8;
    const serverBin = device.serverBin || DEFAULT_IVSHMEM_SERVER_BIN;
    lines.push(
      `  IVSHMEM_FILE${i}="/dev/shm/${name}"`,
      `  IVSHMEM_SIZE${i}="${sizeMiB}M"`,
      `  IVSHMEM_SOCK${i}="${sock}"`,
      `  IVSHMEM_PID${i}="/tmp/ivshmem-server${i}.pid"`,
      `  IVSHMEM_LOG${i}="/tmp/ivshmem-server${i}.log"`,
      `  IVSHMEM_VECTORS${i}=${vectors}`,
      `  IVSHMEM_SERVER_BIN${i}="${serverBin}"`,
      ''
    );
  });

  lines.push('  case "$2" in', '    prepare)');

  // ivshmem-server — prepare is called after bridge validation but before QEMU launch
  ivDevices.forEach((_, i) => {
    lines.push(
      `      if [ ! -f "$IVSHMEM_FILE${i}" ]; then`,
      `        dd if=/dev/zero of="$IVSHMEM_FILE${i}" bs=1M count=$(echo "$IVSHMEM_SIZE${i}" | tr -d M) 2>/dev/null`,
      `        chmod 666 "$IVSHMEM_FILE${i}"`,
      `      fi`,
      `      if pgrep -f "ivshmem-server.*\${IVSHMEM_SOCK${i}}" >/dev/null 2>&1; then`,
      `        echo "ivshmem-server${i} already running"`,
      `      else`,
      `        rm -f "$IVSHMEM_SOCK${i}" "$IVSHMEM_PID${i}" 2>/dev/null || true`,
      `        [ -x "$IVSHMEM_SERVER_BIN${i}" ] || { echo "ERROR: $IVSHMEM_SERVER_BIN${i} not found" >&2; exit 1; }`,
      `        "$IVSHMEM_SERVER_BIN${i}" -F \\`,
      `          -S "$IVSHMEM_SOCK${i}" \\`,
      `          -M "$(basename "$IVSHMEM_FILE${i}")" \\`,
      `          -l "$IVSHMEM_SIZE${i}" \\`,
      `          -n "$IVSHMEM_VECTORS${i}" \\`,
      `          >"$IVSHMEM_LOG${i}" 2>&1 &`,
      `        echo $! > "$IVSHMEM_PID${i}"`,
      `        _WAITED=0`,
      `        while [ ! -S "$IVSHMEM_SOCK${i}" ] && [ $_WAITED -lt 50 ]; do`,
      `          sleep 0.1`,
      `          _WAITED=$((_WAITED + 1))`,
      `        done`,
      `        if [ ! -S "$IVSHMEM_SOCK${i}" ]; then`,
      `          echo "ERROR: ivshmem-server${i} socket not ready after 5s" >&2`,
      `          exit 1`,
      `        fi`,
      `        chmod 666 "$IVSHMEM_SOCK${i}"`,
      `      fi`
    );
  });

  // Hugepage pre-allocation: ensure the kernel has reserved enough pages
  // before QEMU tries to memfd-resize them (avoids "Permission denied").
  if (need1g > 0) {
    lines.push(
      `      # Pre-allocate 1G hugepages for ${config.value.vmName}`,
      `      _NEED_1G=${need1g}`,
      `      _CUR_1G=$(cat /sys/kernel/mm/hugepages/hugepages-1048576kB/nr_hugepages 2>/dev/null || echo 0)`,
      `      if [ "$_CUR_1G" -lt "$_NEED_1G" ]; then`,
      `        echo "$_NEED_1G" > /sys/kernel/mm/hugepages/hugepages-1048576kB/nr_hugepages`,
      `        echo "[kvm-tool] Allocated $_NEED_1G x 1G hugepages for ${config.value.vmName}"`,
      `      fi`
    );
  }
  if (need2m > 0) {
    lines.push(
      `      # Pre-allocate 2M hugepages for ${config.value.vmName}`,
      `      _NEED_2M=${need2m}`,
      `      _CUR_2M=$(cat /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages 2>/dev/null || echo 0)`,
      `      if [ "$_CUR_2M" -lt "$_NEED_2M" ]; then`,
      `        echo "$_NEED_2M" > /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages`,
      `        echo "[kvm-tool] Allocated $_NEED_2M x 2M hugepages for ${config.value.vmName}"`,
      `      fi`
    );
  }

  // IOMMU group companion handling: some devices share an IOMMU group with a
  // passthrough device but resist driver unbind (e.g. Intel PMC SSRAM on the
  // same group as the USB xHCI controller).  If they stay bound to their host
  // driver, the VFIO group becomes "not viable" and the VM fails to start.
  // This runs BEFORE libvirt's managed binding so the group is clean.
  if (hasPassthrough) {
    // Normalise all passthrough BDFs to the 0000:XX:XX.X form libvirt uses.
    const ptBdfs = config.value.passthroughDevices.map((addr) => {
      const m = String(addr).match(/^(?:([0-9a-fA-F]{4}):)?([0-9a-fA-F]{2}):([0-9a-fA-F]{2})\.([0-7])$/);
      return m ? `${(m[1] || '0000').toLowerCase()}:${m[2].toLowerCase()}:${m[3].toLowerCase()}.${m[4]}` : addr;
    });
    const ptBdfList = ptBdfs.map((b) => `"${b}"`).join(' ');
    lines.push(
      '      # Ensure VFIO group viability: companion devices in the same IOMMU group',
      '      # as a passthrough device may resist driver unbind. Force-remove them from',
      '      # the PCI bus so libvirt sees a clean group before binding vfio-pci.',
      `      _PT_BDFS=(${ptBdfList})`,
      '      for _BDF in "${_PT_BDFS[@]}"; do',
      '        _GROUP=/sys/bus/pci/devices/$_BDF/iommu_group/devices',
      '        [ -d "$_GROUP" ] || continue',
      '        for _DEV_PATH in "$_GROUP"/*/; do',
      '          _DBDF=$(basename "$_DEV_PATH")',
      '          # Skip devices that are explicitly passed through (libvirt handles them)',
      '          _SKIP=0',
      '          for _P in "${_PT_BDFS[@]}"; do [ "$_P" = "$_DBDF" ] && _SKIP=1 && break; done',
      '          [ "$_SKIP" = "1" ] && continue',
      '          [ -e "/sys/bus/pci/devices/$_DBDF" ] || continue',
      '          if [ -e "/sys/bus/pci/devices/$_DBDF/driver" ]; then',
      '            _DRV=$(basename "$(readlink /sys/bus/pci/devices/$_DBDF/driver)")',
      '            if ! echo "$_DBDF" > "/sys/bus/pci/devices/$_DBDF/driver/unbind" 2>/dev/null; then',
      '              # Driver refused graceful unbind; force-remove from PCI bus.',
      '              echo 1 > "/sys/bus/pci/devices/$_DBDF/remove" 2>/dev/null || true',
      '              echo "[kvm-tool] force-removed $_DBDF ($_DRV) for VFIO group isolation"',
      '            fi',
      '          fi',
      '        done',
      '      done'
    );
  }

  // For iGPU passthrough via libvirt (managed="yes"), libvirt will unbind the
  // GPU from the host driver (xe/i915) during domain prepare.  If the display
  // manager still holds DRM file descriptors at that point, the xe driver
  // crashes with drm_release_noglobal().  Stop gdm BEFORE libvirt does the
  // unbind so all DRM fds are released first.
  if (hasIgpu) {
    lines.push(
      '      # Stop display manager and detach vtconsole BEFORE libvirt unbinds',
      '      # iGPU from xe/i915 — prevents drm_release_noglobal() kernel crash.',
      '      for vtcon in /sys/class/vtconsole/vtcon*/bind; do',
      '        [ -f "$vtcon" ] || continue',
      '        echo 0 > "$vtcon" 2>/dev/null || true',
      '      done',
      '      for dm in gdm gdm3 sddm lightdm lxdm; do',
      '        if systemctl is-active --quiet "$dm" 2>/dev/null; then',
      '          systemctl stop "$dm" 2>/dev/null || true',
      '          echo "[kvm-tool] stopped $dm before iGPU passthrough"',
      '          break',
      '        fi',
      '      done',
      '      systemctl is-active --quiet gpu-forcewake.service 2>/dev/null \\',
      '        && systemctl stop gpu-forcewake.service 2>/dev/null || true',
      '      # Brief pause so DRM resources are fully released before xe unbind',
      '      sleep 0.5'
    );
  }

  lines.push('      ;;', '    release)');

  ivDevices.forEach((_, i) => {
    lines.push(
      `      if [ -f "$IVSHMEM_PID${i}" ]; then`,
      `        kill "$(cat "$IVSHMEM_PID${i}")" 2>/dev/null || true`,
      `        rm -f "$IVSHMEM_PID${i}" "$IVSHMEM_SOCK${i}"`,
      `      fi`
    );
  });

  if (hasPassthrough) {
    lines.push(
      '      # Rescan PCI bus to restore any companion devices removed during prepare.',
      '      echo 1 > /sys/bus/pci/rescan 2>/dev/null || true'
    );
  }

  if (hasIgpu) {
    lines.push(
      '      # Wait up to 15s for i915/xe driver to re-bind before starting X',
      '      _waited=0',
      '      while [ $_waited -lt 30 ]; do',
      '        lsmod | grep -qE "^(i915|xe) " && break',
      '        sleep 0.5',
      '        _waited=$((_waited + 1))',
      '      done',
      '      # Re-attach framebuffer console after iGPU returned from VFIO',
      '      for vtcon in /sys/class/vtconsole/vtcon*/bind; do',
      '        [ -f "$vtcon" ] || continue',
      '        echo 0 > "$vtcon" 2>/dev/null || true',
      '        sleep 0.2',
      '        echo 1 > "$vtcon" 2>/dev/null || true',
      '      done',
      '      # Defer DM restart by 10s: i915 needs time to load GuC/DMC firmware',
      '      # and enumerate display outputs before X can start successfully.',
      '      for dm in gdm gdm3 sddm lightdm lxdm; do',
      '        if systemctl is-enabled --quiet "$dm" 2>/dev/null; then',
      '          systemd-run --on-active=10 --unit=display-recover-after-vfio \\',
      '            systemctl restart "$dm" 2>/dev/null \\',
      '            || systemctl restart "$dm" 2>/dev/null',
      '          break',
      '        fi',
      '      done'
    );
  }

  lines.push('      ;;', '  esac', 'fi');

  return lines.join('\n');
}

function buildNetworkdConfig() {
  const netDevices = config.value.virtualDevices.filter((d) => d.type === 'virtio-net');
  if (netDevices.length === 0) return {};

  // Unique bridges and tap names from configured net devices
  const bridges = [...new Set(netDevices.map((d) => d.bridge || 'kvm-br0'))];
  const taps = netDevices.map((d, i) => d.tapName || `tap${i}`);

  const files = {};

  // Use the first (primary) bridge for the shared bridge/network/eth files.
  // Multiple bridges are not supported by a single set of these files.
  const primaryBridge = bridges[0];

  files['50-kvm.netdev'] = [
    '[NetDev]',
    `Name=${primaryBridge}`,
    'Kind=bridge'
  ].join('\n');

  files['50-kvm.network'] = [
    '[Match]',
    'Name=e* tap*',
    '',
    '[Network]',
    `Bridge=${primaryBridge}`
  ].join('\n');

  files['50-eth.network'] = [
    '[Match]',
    `Name=${primaryBridge}`,
    '',
    '[Network]',
    'DHCP=ipv4'
  ].join('\n');

  // One persistent TAP netdev per virtio-net device
  taps.forEach((tap) => {
    files[`50-${tap}.netdev`] = [
      '[NetDev]',
      `Name=${tap}`,
      'Kind=tap'
    ].join('\n');
  });

  return files;
}

async function generateScripts() {
  cmdlineAlert.value = { type: '', message: '' };

  // Requirement 2: Check if CPU Topology CMDLINE grub file exists
  try {
    const checkRes = await fetch('/api/vm-setting/check-cmdline');
    const checkData = await checkRes.json().catch(() => ({ exists: false }));
    if (!checkData.exists) {
      const msg = t('vmSetting.messages.cmdlineGrubMissing');
      generationMessage.value = msg;
      cmdlineAlert.value = { type: 'error', message: msg };
      return; // Block operation!
    }
  } catch {
    // let backend save enforce it
  }

  try {
    generated.value = {
      qemuScript: buildQemuScript(),
      libvirtXml: buildLibvirtXml(),
      hookScript: buildHookScript(),
      networkdConfig: buildNetworkdConfig(),
      generatedAt: new Date().toISOString()
    };
  } catch (buildErr) {
    const msg = buildErr instanceof Error ? buildErr.message : String(buildErr);
    generationMessage.value = `Script generation failed: ${msg}`;
    cmdlineAlert.value = { type: 'error', message: `Script generation failed: ${msg}` };
    return;
  }
  copyStatus.value = { qemu: '', libvirt: '' };
  const hasWarn = validationItems.value.some((item) => item.level === 'warn');
  generationMessage.value = hasWarn ? t('vmSetting.messages.generatingWarn') : t('vmSetting.messages.generatingOk');

  try {
    const response = await fetch('/api/vm-setting/save', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        config: {
          vmName: config.value.vmName,
          memoryMiB: config.value.memoryMiB,
          hugepages1g: config.value.hugepages1g,
          hugepages2m: config.value.hugepages2m,
          ovmfPath: config.value.ovmfPath,
          ovmfVarsPath: config.value.ovmfVarsPath,
          igpuRomFile: config.value.igpuRomFile,
          sharedCpuSet: props.sharedCpuSet || '',
          passthroughDevices: [...config.value.passthroughDevices],
          virtualDevices: config.value.virtualDevices.map((d) => ({ ...d }))
        },
        qemuScript: generated.value.qemuScript,
        libvirtXml: generated.value.libvirtXml,
        hookScript: generated.value.hookScript,
        networkdConfig: generated.value.networkdConfig
      })
    });
    const payload = await response.json();
    if (response.ok && payload.cmdlineWritten) {
      savedPaths.value = { vmDir: payload.vmDir || '', qemuFile: payload.qemuFile || '', xmlFile: payload.xmlFile || '' };
      generationMessage.value = hasWarn
        ? t('vmSetting.messages.savedWithCmdlineWarn', { dir: payload.vmDir })
        : t('vmSetting.messages.savedWithCmdline', { dir: payload.vmDir });
      let successMsg = t('vmSetting.messages.cmdlineWrittenSuccess', {
        hg1g: config.value.hugepages1g,
        hg2m: config.value.hugepages2m
      });
      if (payload.groupsAdded && payload.groupsAdded.length > 0) {
        successMsg += ' ' + t('vmSetting.messages.libvirtQemuGroupFixed', { groups: payload.groupsAdded.join(', ') });
      }
      if (payload.memlockFixed) {
        successMsg += ' ' + t('vmSetting.messages.memlockFixed');
      }
      if (payload.apparmorFixed) {
        successMsg += ' ' + t('vmSetting.messages.apparmorFixed');
      }
      const hasVirtioNetBridge = config.value.virtualDevices.some(
        (d) => d.type === 'virtio-net' && d.bridge && d.bridge.trim() !== ''
      );
      if (hasVirtioNetBridge) {
        successMsg += ' ' + t('vmSetting.messages.virtioNetBridgeRebootRequired');
      }
      cmdlineAlert.value = { type: 'success', message: successMsg };
      emit('vm-saved');
    } else {
      const errMsg = payload.message || payload.error || 'unknown';
      generationMessage.value = errMsg;
      cmdlineAlert.value = { type: 'error', message: errMsg };
    }
  } catch (error) {
    const errMsg = error instanceof Error ? error.message : String(error);
    generationMessage.value = t('vmSetting.messages.saveFailed', { msg: errMsg });
    cmdlineAlert.value = { type: 'error', message: errMsg };
  }
}

async function copyGeneratedPreview(preview, content) {
  if (!content) {
    return;
  }

  try {
    if (navigator.clipboard?.writeText && window.isSecureContext) {
      await navigator.clipboard.writeText(content);
    } else {
      const textArea = document.createElement('textarea');
      textArea.value = content;
      textArea.setAttribute('readonly', '');
      textArea.style.position = 'fixed';
      textArea.style.opacity = '0';
      document.body.appendChild(textArea);
      textArea.select();
      const copied = document.execCommand('copy');
      document.body.removeChild(textArea);
      if (!copied) {
        throw new Error('Copy command failed');
      }
    }
    copyStatus.value = { ...copyStatus.value, [preview]: 'success' };
  } catch {
    copyStatus.value = { ...copyStatus.value, [preview]: 'error' };
  }
}

function buildPayload() {
  return {
    config: {
      exampleFiles: {
        qemu: 'qemu.sh.example',
        libvirt: 'ubuntu24.04_example.xml'
      },
      vmName: config.value.vmName,
      memoryMiB: config.value.memoryMiB,
      hugepages1g: config.value.hugepages1g,
      hugepages2m: config.value.hugepages2m,
      ovmfPath: config.value.ovmfPath,
      ovmfVarsPath: config.value.ovmfVarsPath,
      igpuRomFile: config.value.igpuRomFile,
      sharedCpuSet: props.sharedCpuSet || '',
      pciePassthroughDevices: [...config.value.passthroughDevices],
      virtualDevices: config.value.virtualDevices.map((device) => ({ ...device }))
    },
    validationItems: validationItems.value,
    generated: { ...generated.value },
    canGenerate: canGenerate.value,
    scriptExamples: {
      qemu: 'qemu.sh.example',
      libvirt: 'ubuntu24.04_example.xml'
    }
  };
}

watchEffect(() => {
  emit('vm-setting-change', buildPayload());
});

async function loadHardware() {
  try {
    const response = await fetch('/api/hardware');
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    const payload = await response.json();
    hardware.value = {
      memory: payload.memory ?? { totalBytes: 0, availableBytes: 0 },
      pcieDevices: payload.pcieDevices ?? payload.pciDevices ?? []
    };
  } catch (error) {
    loadError.value = t('vmSetting.messages.loadError', { msg: error instanceof Error ? error.message : String(error) });
    hardware.value = {
      memory: { totalBytes: 0, availableBytes: 0 },
      pcieDevices: []
    };
  }
}

async function loadSavedConfig() {
  try {
    const response = await fetch('/api/vm-setting/config');
    if (!response.ok) {
      return;
    }
    const payload = await response.json();
    if (payload.corrupted) {
      configError.value = t('vmSetting.messages.configCorrupted', { msg: payload.error || '' });
      return;
    }
    if (!payload.config) {
      return;
    }
    const saved = payload.config;
    if (saved.vmName) {
      config.value.vmName = saved.vmName;
    }
    if (saved.memoryMiB && saved.memoryMiB > 0) {
      config.value.memoryMiB = saved.memoryMiB;
    }
    if (typeof saved.hugepages1g === 'number') {
      config.value.hugepages1g = saved.hugepages1g;
    }
    if (typeof saved.hugepages2m === 'number') {
      config.value.hugepages2m = saved.hugepages2m;
    }
    if (typeof saved.ovmfPath === 'string') {
      config.value.ovmfPath = saved.ovmfPath;
    }
    if (typeof saved.ovmfVarsPath === 'string') {
      config.value.ovmfVarsPath = saved.ovmfVarsPath;
    }
    if (typeof saved.igpuRomFile === 'string') {
      config.value.igpuRomFile = saved.igpuRomFile;
    }
    if (Array.isArray(saved.passthroughDevices)) {
      config.value.passthroughDevices = saved.passthroughDevices;
    }
    if (Array.isArray(saved.virtualDevices)) {
      config.value.virtualDevices = saved.virtualDevices;
    }
    generationMessage.value = t('vmSetting.messages.restored');
  } catch {
    // silent — first launch or no saved config
  }
}

// Proactively check OVMF and disk paths whenever they change so inline
// warnings appear immediately rather than waiting for collectValidation.
watch(
  [() => config.value.ovmfPath, () => config.value.ovmfVarsPath],
  ([code, vars]) => {
    checkFileExists(code || '/usr/share/OVMF/OVMF_CODE.fd');
    checkFileExists(vars || '/usr/share/OVMF/OVMF_VARS.fd');
  },
  { immediate: true }
);
watch(
  () => config.value.virtualDevices.map((d) => d.diskPath).join('|'),
  () => {
    for (const d of config.value.virtualDevices) {
      if (d.type === 'virtio-blk' && d.diskPath) checkFileExists(d.diskPath);
    }
  },
  { immediate: true }
);

onMounted(() => {
  generationMessage.value = t('vmSetting.messages.initial');
  loadHardware();
  loadSavedConfig();
});
</script>

<template>
  <section class="panel vm-setting-panel">
    <div class="panel-heading">
      <h2>VM setting</h2>
      <span>{{ t('vmSetting.panelSubtitle') }}</span>
    </div>

    <p class="export-message">{{ generationMessage }}</p>

    <div v-if="cmdlineAlert.message" :class="['cmdline-alert-banner', cmdlineAlert.type]">
      <span class="cmdline-alert-icon">{{ cmdlineAlert.type === 'success' ? '✓' : '⚠' }}</span>
      <span class="cmdline-alert-text">{{ cmdlineAlert.message }}</span>
    </div>

    <div v-if="loadError" class="hardware-state hardware-error">{{ loadError }}</div>
    <div v-if="configError" class="hardware-state hardware-error">{{ configError }}</div>

    <div class="vm-setting-meta-grid">
      <article class="hardware-section">
        <h3>{{ t('vmSetting.sections.mainConfig') }}</h3>
        <div class="vm-setting-main-form">
          <label class="vm-field">
            <span>{{ t('vmSetting.fields.vmName') }}</span>
            <input v-model="config.vmName" class="vm-input" type="text" placeholder="ubuntu24.04"
                   maxlength="64" @input="config.vmName = config.vmName.replace(/[^A-Za-z0-9._-]/g, '')" />
            <p v-if="!config.vmName" class="vm-path-warn">{{ t('vmSetting.validation.vmNameEmpty') }}</p>
          </label>

          <label class="vm-field">
            <span>{{ t('vmSetting.fields.memory') }}</span>
            <input v-model.number="config.memoryMiB" class="vm-input" type="number" min="1" :max="platformMaxMemoryMiB || undefined" />
            <small>{{ t('vmSetting.fields.memoryHint', { total: formatBytes(hardware.memory.totalBytes), avail: formatBytes(hardware.memory.availableBytes), limit: platformMaxMemoryMiB || '-' }) }}</small>
          </label>

          <div class="vm-hugepage-box">
            <div class="section-title-row">
              <span class="vm-field-label">{{ t('vmSetting.sections.hugepage') }}</span>
              <button type="button" class="secondary-button hugepage-calc-btn" @click="resetHugepagesToMemory">
                {{ t('vmSetting.buttons.autoHugepage') }}
              </button>
            </div>
            <div class="vm-hugepage-inputs">
              <label class="vm-field">
                <span>{{ t('vmSetting.fields.hugepages1g') }}</span>
                <input :value="config.hugepages1g" class="vm-input" type="number" readonly disabled />
              </label>
              <label class="vm-field">
                <span>{{ t('vmSetting.fields.hugepages2m') }}</span>
                <input :value="config.hugepages2m" class="vm-input" type="number" readonly disabled />
              </label>
            </div>
            <div class="hugepage-summary">
              <span>{{ t('vmSetting.fields.hugepageHint', { total: hugepageTotalMiB, hg1g: config.hugepages1g, hg2m: config.hugepages2m }) }}</span>
              <span class="status-pill" :class="hugepageTotalMiB >= config.memoryMiB ? 'pass' : 'warn'">
                {{ hugepageTotalMiB >= config.memoryMiB ? t('vmSetting.status.hugepageMatch') : t('vmSetting.status.hugepageLess') }}
              </span>
            </div>
          </div>

          <label class="vm-field">
            <span>{{ t('vmSetting.fields.vmCpu') }}</span>
            <input class="vm-input" type="text" :value="props.sharedCpuSet || '-'" readonly />
          </label>

          <label class="vm-field">
            <span>{{ t('vmSetting.fields.ovmfPath') }}</span>
            <input v-model="config.ovmfPath" class="vm-input" type="text" placeholder="/usr/share/OVMF/OVMF_CODE.fd" />
            <p v-if="pathMissing(config.ovmfPath || '/usr/share/OVMF/OVMF_CODE.fd')" class="vm-path-warn">
              {{ t('vmSetting.validation.fileNotFound', { label: 'OVMF_CODE.fd' }) }}
            </p>
          </label>

          <label class="vm-field">
            <span>{{ t('vmSetting.fields.ovmfVarsPath') }}</span>
            <input v-model="config.ovmfVarsPath" class="vm-input" type="text" placeholder="/usr/share/OVMF/OVMF_VARS.fd" />
            <p v-if="pathMissing(config.ovmfVarsPath || '/usr/share/OVMF/OVMF_VARS.fd')" class="vm-path-warn">
              {{ t('vmSetting.validation.fileNotFound', { label: 'OVMF_VARS.fd' }) }}
            </p>
          </label>
        </div>
      </article>

      <article class="hardware-section">
        <h3>{{ t('vmSetting.sections.pcie') }}</h3>
        <div class="vm-select-row">
          <select v-model="config.selectedPcie" class="vm-input">
            <option value="">{{ t('vmSetting.fields.pcieSelect') }}</option>
            <option v-for="device in availablePcieDevices" :key="device.address" :value="device.address">
              {{ device.address }} - {{ device.label }}
            </option>
          </select>
          <button class="secondary-button" @click="addPassthroughDevice">{{ t('vmSetting.buttons.addPcie') }}</button>
        </div>

        <div class="vm-device-list compact">
          <div v-if="config.passthroughDevices.length === 0" class="cpu-empty">{{ t('vmSetting.status.pcieEmpty') }}</div>
          <article v-for="address in config.passthroughDevices" :key="address" class="vm-device-card passthrough">
            <div class="section-title-row">
              <div class="pcie-device-label">
                <strong>{{ address }}</strong>
                <span v-if="hardware.pcieDevices.find(d => d.address === address)?.description" class="pcie-device-desc">{{ hardware.pcieDevices.find(d => d.address === address).description }}</span>
              </div>
              <button class="secondary-button" @click="removePassthroughDevice(address)">{{ t('vmSetting.buttons.removePcie') }}</button>
            </div>
            <template v-if="address === '0000:00:02.0' || address === '00:02.0'">
              <label class="vm-field igpu-rom-field">
                <span>{{ t('vmSetting.romPathLabel') }}</span>
                <input v-model="config.igpuRomFile" class="vm-input" type="text" :placeholder="t('vmSetting.igpuRomPlaceholder')" />
              </label>
            </template>
          </article>
        </div>
      </article>
    </div>

    <article class="hardware-section">
      <div class="section-title-row">
        <h3>{{ t('vmSetting.sections.virtualDevices') }}</h3>
        <span class="status-pill">virtio-net / virtio-blk / ivshmem / monitor / console</span>
      </div>
      <div class="action-row">
        <button class="secondary-button" @click="addVirtualDevice('virtio-net')">{{ t('vmSetting.buttons.addNet') }}</button>
        <button class="secondary-button" @click="addVirtualDevice('virtio-blk')">{{ t('vmSetting.buttons.addBlk') }}</button>
        <button class="secondary-button" @click="addVirtualDevice('ivshmem')">{{ t('vmSetting.buttons.addIvshmem') }}</button>
        <button class="secondary-button" :disabled="config.virtualDevices.some(d => d.type === 'monitor')" @click="addVirtualDevice('monitor')">{{ t('vmSetting.buttons.addMonitor') }}</button>
        <button class="secondary-button" :disabled="config.virtualDevices.some(d => d.type === 'console')" @click="addVirtualDevice('console')">{{ t('vmSetting.buttons.addConsole') }}</button>
      </div>

      <div class="vm-device-list">
        <article v-for="(device, index) in config.virtualDevices" :key="`${device.type}-${index}`" class="vm-device-card">
          <div class="section-title-row">
            <strong>{{ device.type }}</strong>
            <button class="secondary-button" @click="removeVirtualDevice(index)">{{ t('vmSetting.buttons.deleteDevice') }}</button>
          </div>

          <div v-if="device.type === 'virtio-net'" class="vm-setting-main-form compact">
            <label class="vm-field"><span>{{ t('vmSetting.fields.devName') }}</span><input v-model="device.name" class="vm-input" type="text" /></label>
            <label class="vm-field"><span>{{ t('vmSetting.fields.tapName') }}</span><input v-model="device.tapName" class="vm-input" type="text" placeholder="tap0" /></label>
            <label class="vm-field">
              <span>{{ t('vmSetting.fields.bridgeName') }}</span>
              <input v-model="device.bridge" class="vm-input" type="text" placeholder="kvm-br0" />
              <p v-if="device.bridge && hardware.bridges?.length && !hardware.bridges.includes(device.bridge)" class="vm-path-warn">
                {{ t('vmSetting.validation.netBridgeNotFound', { bridge: device.bridge }) }}
              </p>
            </label>
            <label class="vm-field"><span>{{ t('vmSetting.fields.macAddr') }}</span><input v-model="device.mac" class="vm-input" type="text" placeholder="52:54:00:aa:bb:00" /></label>
          </div>

          <div v-else-if="device.type === 'virtio-blk'" class="vm-setting-main-form compact">
            <label class="vm-field"><span>{{ t('vmSetting.fields.diskName') }}</span><input v-model="device.name" class="vm-input" type="text" /></label>
            <label class="vm-field">
              <span>{{ t('vmSetting.fields.diskPath') }}</span>
              <input v-model="device.diskPath" class="vm-input" type="text" @change="checkFileExists(device.diskPath)" />
              <p v-if="!device.diskPath" class="vm-path-warn">{{ t('vmSetting.validation.blkPathEmpty', { name: device.name || 'disk' }) }}</p>
              <p v-else-if="pathMissing(device.diskPath)" class="vm-path-warn">
                {{ t('vmSetting.validation.fileNotFound', { label: device.name || 'disk' }) }}
              </p>
            </label>
            <label class="vm-field"><span>{{ t('vmSetting.fields.format') }}</span><select v-model="device.format" class="vm-input"><option value="qcow2">qcow2</option><option value="raw">raw</option></select></label>
            <label class="vm-field"><span>num-queues</span><input v-model.number="device.numQueues" class="vm-input" type="number" min="1" max="64" /></label>
          </div>

          <div v-else-if="device.type === 'ivshmem'" class="vm-setting-main-form compact">
            <label class="vm-field"><span>{{ t('vmSetting.fields.sharedMemName') }}</span><input v-model="device.name" class="vm-input" type="text" placeholder="ivshmem0" /></label>
            <label class="vm-field"><span>{{ t('vmSetting.fields.sizeMiB') }}</span><input v-model.number="device.sizeMiB" class="vm-input" type="number" min="1" /></label>
            <label class="vm-field"><span>{{ t('vmSetting.fields.socketPath') }}</span><input v-model="device.shmSock" class="vm-input" type="text" placeholder="/tmp/ivshmem.sock" /></label>
            <label class="vm-field"><span>Vectors</span><input v-model.number="device.vectors" class="vm-input" type="number" min="1" max="64" /></label>
            <label class="vm-field"><span>{{ t('vmSetting.fields.ivshmemServerPath') }}</span><input v-model="device.serverBin" class="vm-input" type="text" :placeholder="DEFAULT_IVSHMEM_SERVER_BIN" /></label>
          </div>

          <div v-else-if="device.type === 'monitor'" class="vm-setting-main-form compact">
            <label class="vm-field"><span>{{ t('vmSetting.fields.listenAddr') }}</span><input v-model="device.listenHost" class="vm-input" type="text" placeholder="127.0.0.1" /></label>
            <label class="vm-field"><span>{{ t('vmSetting.fields.port') }}</span><input v-model.number="device.port" class="vm-input" type="number" min="1024" max="65535" /></label>
            <small class="vm-monitor-hint">{{ t('vmSetting.monitorHint', { host: device.listenHost || '127.0.0.1', port: device.port || 9999 }) }}</small>
          </div>

          <div v-else-if="device.type === 'console'" class="vm-setting-main-form compact">
            <small class="vm-monitor-hint">{{ t('vmSetting.consoleHint') }}</small>
          </div>
        </article>

        <div v-if="config.virtualDevices.length === 0" class="cpu-empty">{{ t('vmSetting.status.devicesEmpty') }}</div>
      </div>
    </article>

    <div class="action-row vm-setting-actions">
      <button class="primary-button" @click="generateScripts">{{ t('vmSetting.buttons.generate') }}</button>
      <span class="status-pill">{{ canGenerate ? t('vmSetting.status.passed') : t('vmSetting.status.hasWarning') }}</span>
    </div>

    <div class="vm-preview-grid">
      <article class="hardware-section">
        <div class="section-title-row">
          <h3>{{ t('vmSetting.preview.qemuTitle') }}</h3>
          <button class="secondary-button preview-copy-button" type="button" :disabled="!generated.qemuScript" @click="copyGeneratedPreview('qemu', generated.qemuScript)">
            {{ copyStatus.qemu === 'success' ? t('vmSetting.preview.copied') : copyStatus.qemu === 'error' ? t('vmSetting.preview.copyFailed') : t('vmSetting.preview.copy') }}
          </button>
        </div>
        <div class="yaml-preview vm-preview-pane">
          <pre v-if="generated.qemuScript">{{ generated.qemuScript }}</pre>
          <p v-else class="preview-placeholder">{{ t('vmSetting.preview.qemuPlaceholder') }}</p>
        </div>
      </article>

      <article class="hardware-section">
        <div class="section-title-row">
          <h3>{{ t('vmSetting.preview.libvirtTitle') }}</h3>
          <button class="secondary-button preview-copy-button" type="button" :disabled="!generated.libvirtXml" @click="copyGeneratedPreview('libvirt', generated.libvirtXml)">
            {{ copyStatus.libvirt === 'success' ? t('vmSetting.preview.copied') : copyStatus.libvirt === 'error' ? t('vmSetting.preview.copyFailed') : t('vmSetting.preview.copy') }}
          </button>
        </div>
        <div class="yaml-preview vm-preview-pane">
          <pre v-if="generated.libvirtXml">{{ generated.libvirtXml }}</pre>
          <p v-else class="preview-placeholder">{{ t('vmSetting.preview.libvirtPlaceholder') }}</p>
        </div>
      </article>
    </div>
  </section>
</template>