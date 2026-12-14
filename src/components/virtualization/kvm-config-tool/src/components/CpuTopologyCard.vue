<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { computed, onMounted, ref } from 'vue';
import { useI18n } from '../i18n/index.js';

const emit = defineEmits(['topology-change', 'runtime-report', 'topology-saved']);
const { t } = useI18n();

const loading = ref(true);
const loadError = ref('');
const cpuEntries = ref([]);
const openPickerGroup = ref('');
const pickerSearch = ref('');
const runtimeActionState = ref({
  loading: false,
  message: '',
  error: '',
  report: null
});
// Host kernel cmdline read from /proc/cmdline. Stays empty when it cannot be
// read; Apply is then blocked so no fabricated cmdline is written to the bootloader.
const nativeCmdlineBase = ref('');
const cmdlineUnavailable = computed(() => !loading.value && !nativeCmdlineBase.value);

function clearRuntimeResult() {
  runtimeActionState.value.message = '';
  runtimeActionState.value.error = '';
  runtimeActionState.value.report = null;
  emit('runtime-report', null);
}

const selected = ref({
  guest: [2, 3, 4, 5],
  robotics: [6, 7],
  realtime: [8, 9, 10, 11]
});

function sortNumbers(values) {
  return [...values].sort((a, b) => a - b);
}

function toCpuSet(values) {
  const sorted = sortNumbers(values);
  if (sorted.length === 0) {
    return '';
  }

  const segments = [];
  let start = sorted[0];
  let prev = sorted[0];

  for (let i = 1; i < sorted.length; i += 1) {
    const current = sorted[i];
    if (current === prev + 1) {
      prev = current;
      continue;
    }

    segments.push(start === prev ? `${start}` : `${start}-${prev}`);
    start = current;
    prev = current;
  }
  segments.push(start === prev ? `${start}` : `${start}-${prev}`);
  return segments.join(',');
}

function has(values, cpu) {
  return values.includes(cpu);
}

function add(values, cpu) {
  if (!values.includes(cpu)) {
    values.push(cpu);
  }
  return sortNumbers(values);
}

function remove(values, cpu) {
  return values.filter((item) => item !== cpu);
}

function cmdlineTokens(cmdline) {
  return String(cmdline || '').trim().split(/\s+/).filter(Boolean);
}

function setParam(cmdline, key, value) {
  if (!/^[\w.\-]+$/.test(key)) return String(cmdline || '');
  const prefix = `${key}=`;
  const tokens = cmdlineTokens(cmdline).filter(t => t !== key && !t.startsWith(prefix));
  if (value) tokens.push(`${key}=${value}`);
  return tokens.join(' ');
}

function removeParam(cmdline, key) {
  if (!/^[\w.\-]+$/.test(key)) return String(cmdline || '');
  const prefix = `${key}=`;
  return cmdlineTokens(cmdline).filter(t => t !== key && !t.startsWith(prefix)).join(' ');
}

function readCmdlineParam(cmdline, key) {
  if (!/^[\w.\-]+$/.test(key)) return '';
  const prefix = `${key}=`;
  const token = cmdlineTokens(cmdline).find(t => t.startsWith(prefix));
  return token ? token.slice(prefix.length) : '';
}

function parseCpuList(rawValue) {
  const text = String(rawValue || '').trim();
  if (!text) {
    return [];
  }

  const values = new Set();
  for (const token of text.split(',')) {
    const part = token.trim();
    if (!part) {
      continue;
    }

    if (/^\d+$/.test(part)) {
      values.add(Number(part));
      continue;
    }

    const rangeMatch = part.match(/^(\d+)-(\d+)$/);
    if (rangeMatch) {
      const start = Number(rangeMatch[1]);
      const end = Number(rangeMatch[2]);
      if (Number.isInteger(start) && Number.isInteger(end) && start <= end) {
        for (let cpu = start; cpu <= end; cpu += 1) {
          values.add(cpu);
        }
      }
    }
  }

  return [...values].sort((a, b) => a - b);
}

function addToken(cmdline, token) {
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

function applyCpuTopologyCmdlineRules(cmdline) {
  let next = String(cmdline || '').replace(/\s+/g, ' ').trim();
  next = setParam(next, 'intel_iommu', 'on');
  next = setParam(next, 'efi', 'noruntime');
  next = setParam(next, 'iommu', 'pt');
  next = setParam(next, 'mce', 'off');
  next = setParam(next, 'hpet', 'disable');
  next = setParam(next, 'rcupdate.rcu_cpu_stall_suppress', '1');
  next = addToken(next, 'rcu_nocb_poll');
  next = addToken(next, 'noht');

  // When nohz_full is set, drop any existing nohz=off to avoid conflicting parameters
  const hasNohzFull = Boolean(readCmdlineParam(next, 'nohz_full'));
  if (hasNohzFull) {
    next = removeParam(next, 'nohz');
  } else {
    next = setParam(next, 'nohz', 'off');
  }

  next = addToken(next, 'nowatchdog');
  // Remove all C-state parameters and set intel_pstate=enable (matches the platform real-time tuning rules)
  next = removeParam(next, 'intel.max_cstate');
  next = removeParam(next, 'intel_idle.max_cstate');
  next = removeParam(next, 'processor.max_cstate');
  next = removeParam(next, 'processor_idle.max_cstate');
  next = setParam(next, 'intel_pstate', 'enable');
  return deduplicateKernelCmdlineOptions(next);
}

function coreLabel(type) {
  if (type === 'p') return t('cpuTopology.coreP');
  if (type === 'e') return t('cpuTopology.coreE');
  if (type === 'lpe') return t('cpuTopology.coreLpe');
  return 'Unknown';
}

function canSelectCpuForGroup(group, cpu) {
  const others = ['guest', 'robotics', 'realtime'].filter(g => g !== group);
  return !others.some(g => has(selected.value[g], cpu));
}

function addCpuToGroup(group, cpu) {
  if (!canSelectCpuForGroup(group, cpu)) {
    return;
  }
  selected.value[group] = add(selected.value[group], cpu);
}

function removeCpuFromGroup(group, cpu) {
  selected.value[group] = remove(selected.value[group], cpu);
}

function openPicker(group) {
  if (openPickerGroup.value === group) {
    openPickerGroup.value = '';
    pickerSearch.value = '';
    return;
  }
  openPickerGroup.value = group;
  pickerSearch.value = '';
}

function closePicker() {
  openPickerGroup.value = '';
  pickerSearch.value = '';
}

function candidatesForGroup(group) {
  const keyword = pickerSearch.value.trim().toLowerCase();
  return cpuEntries.value.filter((entry) => {
    if (has(selected.value[group], entry.cpu)) {
      return false;
    }
    if (!canSelectCpuForGroup(group, entry.cpu)) {
      return false;
    }

    if (!keyword) {
      return true;
    }
    return `cpu ${entry.cpu} ${entry.label}`.toLowerCase().includes(keyword);
  });
}

function selectedEntriesForGroup(group) {
  const selectedSet = new Set(selected.value[group]);
  return cpuEntries.value.filter((entry) => selectedSet.has(entry.cpu));
}

const conflictInfo = computed(() => {
  const guestSet = new Set(selected.value.guest);
  const roboticsSet = new Set(selected.value.robotics);
  const realtimeSet = new Set(selected.value.realtime);

  const conflicting = new Set();
  for (const cpu of guestSet) {
    if (roboticsSet.has(cpu) || realtimeSet.has(cpu)) conflicting.add(cpu);
  }
  for (const cpu of roboticsSet) {
    if (guestSet.has(cpu) || realtimeSet.has(cpu)) conflicting.add(cpu);
  }
  for (const cpu of realtimeSet) {
    if (guestSet.has(cpu) || roboticsSet.has(cpu)) conflicting.add(cpu);
  }

  return {
    hasConflict: conflicting.size > 0,
    cpus: sortNumbers([...conflicting])
  };
});

const selectionSummary = computed(() => ({
  guest: toCpuSet(selected.value.guest),
  robotics: toCpuSet(selected.value.robotics),
  realtime: toCpuSet(selected.value.realtime)
}));

const cgroupResult = computed(() => ({
  'guest.slice': selectionSummary.value.guest,
  'robotics.slice': selectionSummary.value.robotics
}));

// irqaffinity = guest CPUs + unallocated system CPUs.
// Both realtime (isolcpus) and robotics CPUs are excluded: robotics runs
// deterministic workloads and should not be interrupted by IRQs either.
const irqAffinitySet = computed(() => {
  const excludedNums = new Set([...selected.value.realtime, ...selected.value.robotics]);
  const irqCpus = cpuEntries.value.map((e) => e.cpu).filter((c) => !excludedNums.has(c));
  return toCpuSet(irqCpus);
});

const updatedCmdline = computed(() => {
  const realtimeSet = selectionSummary.value.realtime;
  if (!nativeCmdlineBase.value) {
    return '';
  }
  let next = nativeCmdlineBase.value;
  next = setParam(next, 'irqaffinity', irqAffinitySet.value);
  next = setParam(next, 'isolcpus', realtimeSet);
  next = setParam(next, 'rcu_nocbs', realtimeSet);
  next = setParam(next, 'nohz_full', realtimeSet);
  return applyCpuTopologyCmdlineRules(next);
});

const statusText = computed(() => {
  if (conflictInfo.value.hasConflict) {
    return t('cpuTopology.statusConflict', { cpus: conflictInfo.value.cpus.join(', ') });
  }
  return t('cpuTopology.statusOk');
});

function emitChange() {
  const kernel = {
    irqaffinity: irqAffinitySet.value,
    isolcpus: selectionSummary.value.realtime,
    rcu_nocbs: selectionSummary.value.realtime,
    nohz_full: selectionSummary.value.realtime
  };

  emit('topology-change', {
    selected: {
      guest: sortNumbers(selected.value.guest),
      robotics: sortNumbers(selected.value.robotics),
      realtime: sortNumbers(selected.value.realtime)
    },
    cgroup: cgroupResult.value,
    kernel,
    kernelCmdline: updatedCmdline.value,
    hasConflict: conflictInfo.value.hasConflict
  });
}

function buildTopologyPayload() {
  return {
    selected: {
      guest: sortNumbers(selected.value.guest),
      robotics: sortNumbers(selected.value.robotics),
      realtime: sortNumbers(selected.value.realtime)
    },
    cgroup: cgroupResult.value,
    kernel: {
      irqaffinity: irqAffinitySet.value,
      isolcpus: selectionSummary.value.realtime,
      rcu_nocbs: selectionSummary.value.realtime,
      nohz_full: selectionSummary.value.realtime
    },
    kernelCmdline: updatedCmdline.value,
    hasConflict: conflictInfo.value.hasConflict
  };
}

async function executeRealtimeRuntime(mode) {
  if (mode === 'apply' && !nativeCmdlineBase.value) {
    runtimeActionState.value.message = '';
    runtimeActionState.value.error = t('cpuTopology.runtime.cmdlineUnavailable');
    return;
  }

  runtimeActionState.value.loading = true;
  runtimeActionState.value.error = '';
  runtimeActionState.value.message = '';

  try {
    const topologyPayload = buildTopologyPayload();
    const endpoint = mode === 'verify' ? '/api/cpu-topology/verify' : '/api/cpu-topology/runtime';
    const response = await fetch(endpoint, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        topology: topologyPayload,
        mode
      })
    });

    const payload = await response.json().catch(() => ({}));
    if (!response.ok) {
      throw new Error(payload.error || `HTTP ${response.status}`);
    }

    runtimeActionState.value.report = payload;
    emit('runtime-report', payload);
    if (mode === 'apply') {
      let cmdlineMessage = '';
      try {
        const cmdlineResponse = await fetch('/api/cpu-topology/apply-cmdline', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({
            topology: topologyPayload
          })
        });
        const cmdlinePayload = await cmdlineResponse.json().catch(() => ({}));
        if (!cmdlineResponse.ok) {
          throw new Error(cmdlinePayload.error || `HTTP ${cmdlineResponse.status}`);
        }

        if (cmdlinePayload.applied) {
          cmdlineMessage = t('cpuTopology.runtime.cmdlineWritten');
        } else if (cmdlinePayload.requiresRoot) {
          cmdlineMessage = t('cpuTopology.runtime.cmdlineNoRoot');
        } else {
          cmdlineMessage = cmdlinePayload.message || t('cpuTopology.runtime.cmdlineNotWritten');
        }
      } catch (cmdlineError) {
        cmdlineMessage = t('cpuTopology.runtime.cmdlineError', { msg: cmdlineError instanceof Error ? cmdlineError.message : String(cmdlineError) });
      }

      runtimeActionState.value.message = `${payload.message || t('cpuTopology.runtime.applied')} ${cmdlineMessage}`.trim();
      emit('topology-saved', buildTopologyPayload());
    } else if (mode === 'verify') {
      runtimeActionState.value.message = t('cpuTopology.runtime.verified');
    } else {
      runtimeActionState.value.message = t('cpuTopology.runtime.dryRun');
    }
  } catch (error) {
    runtimeActionState.value.error = t('cpuTopology.runtime.execFailed', { msg: error instanceof Error ? error.message : String(error) });
  } finally {
    runtimeActionState.value.loading = false;
  }
}

async function loadHardwareCpuList() {
  loading.value = true;
  loadError.value = '';
  try {
    const response = await fetch('/api/hardware');
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    const payload = await response.json();
    nativeCmdlineBase.value = String(payload.currentCmdline || '').trim();

    const map = new Map();
    const put = (cpus, type) => {
      for (const cpu of cpus || []) {
        map.set(cpu, type);
      }
    };

    put(payload.cpu?.pCores?.cpus, 'p');
    put(payload.cpu?.eCores?.cpus, 'e');
    put(payload.cpu?.lpeCores?.cpus, 'lpe');
    put(payload.cpu?.unknownCores?.cpus, 'unknown');

    const logicalCount = Number(payload.cpu?.logicalCpus || 0);
    for (let i = 0; i < logicalCount; i += 1) {
      if (!map.has(i)) {
        map.set(i, 'unknown');
      }
    }

    cpuEntries.value = [...map.entries()]
      .sort((a, b) => a[0] - b[0])
      .map(([cpu, type]) => ({ cpu, type, label: coreLabel(type) }));

    const allCpus = new Set(cpuEntries.value.map((entry) => entry.cpu));
    const realtimeFromCmdline = parseCpuList(readCmdlineParam(nativeCmdlineBase.value, 'isolcpus'))
      .filter((cpu) => allCpus.has(cpu));

    if (realtimeFromCmdline.length > 0) {
      const isolated = new Set(realtimeFromCmdline);
      selected.value.realtime = realtimeFromCmdline;
      selected.value.guest = selected.value.guest.filter((cpu) => !isolated.has(cpu) && allCpus.has(cpu));
      selected.value.robotics = selected.value.robotics.filter((cpu) => !isolated.has(cpu) && allCpus.has(cpu));
    }

    for (const key of Object.keys(selected.value)) {
      selected.value[key] = selected.value[key].filter((cpu) => allCpus.has(cpu));
    }

    try {
      const savedConfigRes = await fetch('/api/cpu-topology/config');
      if (savedConfigRes.ok) {
        const savedData = await savedConfigRes.json();
        if (savedData.config?.selected) {
          const saved = savedData.config.selected;
          for (const key of ['guest', 'robotics', 'realtime']) {
            if (Array.isArray(saved[key])) {
              selected.value[key] = saved[key].filter(cpu => allCpus.has(cpu));
            }
          }
        }
      }
    } catch { /* ignore */ }
  } catch (error) {
    loadError.value = t('cpuTopology.loadError', { msg: error instanceof Error ? error.message : String(error) });
    cpuEntries.value = Array.from({ length: 16 }, (_, cpu) => ({ cpu, type: 'unknown', label: 'Unknown' }));
  } finally {
    loading.value = false;
    emitChange();
  }
}

onMounted(() => {
  loadHardwareCpuList();
});

const groups = [
  { key: 'guest', title: 'Guest' },
  { key: 'robotics', title: 'Robotics' },
  { key: 'realtime', title: 'Realtime' }
];
</script>

<template>
  <section class="panel cpu-topology-panel">
    <div class="panel-heading">
      <h2>CPU Topology</h2>
    </div>

    <p class="cpu-topology-rule" :class="{ error: conflictInfo.hasConflict }">{{ statusText }}</p>

    <div v-if="loading" class="hardware-state">{{ t('cpuTopology.loading') }}</div>
    <div v-else-if="loadError" class="hardware-state hardware-error">{{ loadError }}</div>

    <div v-if="!loading" class="cpu-topology-groups">
      <article v-for="group in groups" :key="group.key" class="cpu-group-card">
        <div class="section-title-row">
          <h3>{{ group.title }}</h3>
          <span class="status-pill">{{ selectionSummary[group.key] || '-' }}</span>
        </div>
        <p class="cpu-group-help">{{ t(`cpuTopology.groups.${group.key}.help`) }}</p>

        <div class="cpu-picked-list">
          <div v-if="selected[group.key].length === 0" class="cpu-empty">{{ t('cpuTopology.cpuEmpty') }}</div>
          <button
            v-for="entry in selectedEntriesForGroup(group.key)"
            :key="`${group.key}-picked-${entry.cpu}`"
            class="cpu-picked-chip"
            @click="removeCpuFromGroup(group.key, entry.cpu); emitChange()"
            :title="t('cpuTopology.removeHint')"
          >
            <strong>CPU {{ entry.cpu }}</strong>
            <span>{{ coreLabel(entry.type) }}</span>
            <em>{{ t('cpuTopology.removeLabel') }}</em>
          </button>
        </div>

        <div class="cpu-group-actions">
          <button class="secondary-button" @click="openPicker(group.key)">{{ t('cpuTopology.btnAdd') }}</button>
          <button v-if="openPickerGroup === group.key" class="secondary-button" @click="closePicker">{{ t('cpuTopology.btnClose') }}</button>
        </div>

        <div v-if="openPickerGroup === group.key" class="cpu-picker-panel">
          <input
            v-model="pickerSearch"
            class="cpu-picker-search"
            type="text"
            :placeholder="t('cpuTopology.pickerSearch')"
          />
          <div class="cpu-picker-list">
            <button
              v-for="entry in candidatesForGroup(group.key)"
              :key="`${group.key}-candidate-${entry.cpu}`"
              class="cpu-picker-item"
              @click="addCpuToGroup(group.key, entry.cpu); emitChange()"
            >
              <strong>CPU {{ entry.cpu }}</strong>
              <span>{{ coreLabel(entry.type) }}</span>
            </button>
            <div v-if="candidatesForGroup(group.key).length === 0" class="cpu-empty">
              {{ t('cpuTopology.pickerEmpty') }}
            </div>
          </div>
        </div>
      </article>
    </div>

    <div class="task-group-run-actions">
      <button class="secondary-button" :disabled="runtimeActionState.loading || loading || conflictInfo.hasConflict" @click="executeRealtimeRuntime('dry-run')">{{ t('cpuTopology.btnDryRun') }}</button>
      <button class="primary-button" :disabled="runtimeActionState.loading || loading || conflictInfo.hasConflict || cmdlineUnavailable" @click="executeRealtimeRuntime('apply')">{{ t('cpuTopology.btnApply') }}</button>
      <button v-if="runtimeActionState.report || runtimeActionState.message || runtimeActionState.error" class="secondary-button" :disabled="runtimeActionState.loading" @click="clearRuntimeResult">{{ t('cpuTopology.btnCloseResult') }}</button>
    </div>

    <p v-if="cmdlineUnavailable" class="task-group-message error">{{ t('cpuTopology.runtime.cmdlineUnavailable') }}</p>

    <p v-if="runtimeActionState.message" class="task-group-message success">{{ runtimeActionState.message }}</p>
    <p v-if="runtimeActionState.error" class="task-group-message error">{{ runtimeActionState.error }}</p>

    <div v-if="runtimeActionState.report" class="yaml-preview task-group-report">
      <pre>{{ JSON.stringify(runtimeActionState.report, null, 2) }}</pre>
    </div>

  </section>
</template>