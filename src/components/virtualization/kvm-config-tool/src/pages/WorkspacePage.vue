<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { computed, ref } from 'vue';
import { useRouter } from 'vue-router';
import { useI18n } from '../i18n/index.js';
import AppHeader from '../components/AppHeader.vue';
import CenterConfigCard from '../components/CenterConfigCard.vue';
import CpuTopologyCard from '../components/CpuTopologyCard.vue';
import PropertiesPanel from '../components/PropertiesPanel.vue';
import ResourceTree from '../components/ResourceTree.vue';
import TaskGroupCard from '../components/TaskGroupCard.vue';
import VMSettingCard from '../components/VMSettingCard.vue';
import ValidationPanel from '../components/ValidationPanel.vue';
import {
  centerCards,
  navigationNodes,
  profileSections,
  validationItems,
  workspaceSummary
} from '../data/mockProfile.js';

const router = useRouter();
const { t } = useI18n();
const activeId = ref('cpuTopology');
const topologyState = ref(null);
const topologyRuntimeReport = ref(null);
const vmSettingState = ref(null);
const taskGroupState = ref({});
const configDialogOpen = ref(false);
const exportMessage = ref('');
const configFolderHandle = ref(null);
const importedYamlName = ref('');
const importedYamlContent = ref('');

if (typeof window !== 'undefined') {
  importedYamlName.value = sessionStorage.getItem('kvm_robotics_imported_yaml_name') || '';
  importedYamlContent.value = sessionStorage.getItem('kvm_robotics_imported_yaml_content') || '';
}

const activeSection = computed(() => {
  const raw = profileSections[activeId.value] ?? profileSections.host;
  return {
    ...raw,
    title: t(raw.title),
    summary: raw.summary ? t(raw.summary) : '',
    bullets: (raw.bullets || []).map(k => t(k))
  };
});
const activeCenterCard = computed(() => {
  const raw = centerCards[activeId.value] ?? centerCards.host;
  return {
    ...raw,
    title: t(raw.title),
    subtitle: t(raw.subtitle),
    summaryTitle: t(raw.summaryTitle),
    summary: t(raw.summary),
    bullets: (raw.bullets || []).map(k => t(k))
  };
});
const translatedNavNodes = computed(() =>
  navigationNodes.map(n => ({ ...n, description: t(n.description) }))
);
const translatedStaticValidationItems = computed(() =>
  validationItems.map(item => ({ ...item, title: t(item.title), detail: t(item.detail) }))
);
const isCpuTopology = computed(() => activeId.value === 'cpuTopology');
const isVmSetting = computed(() => activeId.value === 'libvirt');
const isTaskGroup = computed(() => activeId.value === 'taskGroup');

function buildTaskGroupRuleSnapshot(groupKey, cpus, current = {}) {
  const defaultAdmission = 'allow-by-rule';
  const defaultMatchType = 'exec-path';
  const applyToExisting = typeof current.applyToExistingProcesses === 'boolean'
    ? (current.applyToExistingProcesses ? 'true' : 'false')
    : (groupKey !== 'realtime' ? 'true' : 'false');

  return [
    `cpuset: ${cpus.length ? cpus.join(',') : '-'}`,
    `admissionMode: ${current.admissionMode || defaultAdmission}`,
    `matchType: ${current.matchType || defaultMatchType}`,
    `matchValue: ${current.matchValue || '-'}`,
    `applyToExistingProcesses: ${applyToExisting}`
  ].join('\n');
}

function summarizeHwpFromRuntimeReport(report) {
  if (!report?.plan?.selected) {
    return 'No real-time configuration result yet.';
  }

  const selected = report.plan.selected;
  const realtime = selected.realtime || [];
  const guest = selected.guest || [];
  const robotics = selected.robotics || [];

  const hwpEnabled = report.plan.hwpPrerequisites?.passed;
  const hwpTargetFreqMhz = report.plan.hwpTargetFreqMhz ?? 3000;
  return [
    `mode: ${report.mode || '-'}`,
    `realtime cpus: ${realtime.length ? realtime.join(',') : '-'}`,
    `guest cpus: ${guest.length ? guest.join(',') : '-'}`,
    `robotics cpus: ${robotics.length ? robotics.join(',') : '-'}`,
    `realtime hwp target: ${hwpEnabled ? `${hwpTargetFreqMhz}MHz` : 'N/A (HWP not enabled)'}`,
    `guest/robotics hwp: ${hwpEnabled ? 'max (EPP=balanced)' : 'N/A (HWP not enabled)'}`
  ].join('\n');
}

function summarizeCatFromRuntimeReport(report) {
  if (!report?.plan?.isolatedCpuDetails) {
    return 'No real-time configuration result yet.';
  }

  const rows = report.plan.isolatedCpuDetails;
  const detailLines = rows.slice(0, 10).map((row) => (
    `cpu${row.cpu}: type=${row.coreType}, l2Mask=${row.cache?.l2?.selectedMask || row.l2Mask || row.l2Ways}, l3Mask=${row.cache?.l3?.selectedMask || row.l3Mask || row.l3Ways}`
  ));

  const firstRow = rows[0];
  const l2Policy = firstRow?.cache?.l2?.mode || 'upper-half';
  const l3Policy = firstRow?.cache?.l3?.mode || 'upper-half';

  return [
    `mode: ${report.mode || '-'}`,
    `isolated cpu count: ${rows.length}`,
    `L2 policy: ${l2Policy} (full mask when the shared module is fully isolated)`,
    `L3 policy: ${l3Policy} (isolated CPUs use the upper-half mask)`,
    ...detailLines,
    rows.length > 10 ? `... (${rows.length - 10} more)` : ''
  ].filter(Boolean).join('\n');
}

function formatCoreList(cores) {
  if (!cores || !cores.length) return '-';
  const sorted = [...cores].map(Number).sort((a, b) => a - b);
  const ranges = [];
  let start = sorted[0], end = sorted[0];
  for (let i = 1; i < sorted.length; i++) {
    if (sorted[i] === end + 1) {
      end = sorted[i];
    } else {
      ranges.push(start === end ? `${start}` : `${start}-${end}`);
      start = end = sorted[i];
    }
  }
  ranges.push(start === end ? `${start}` : `${start}-${end}`);
  return ranges.join(', ');
}

function formatHexMask(value) {
  if (value === null || value === undefined || value === '') {
    return '-';
  }

  const text = String(value).trim();
  if (/^0x[0-9a-f]+$/i.test(text)) {
    return `0x${text.slice(2).toLowerCase()}`;
  }

  const numeric = Number.parseInt(text, 10);
  if (Number.isNaN(numeric)) {
    return String(value);
  }

  return `0x${numeric.toString(16)}`;
}

const dynamicValidationItems = computed(() => {
  if (isVmSetting.value && vmSettingState.value) {
    return vmSettingState.value.validationItems || translatedStaticValidationItems.value;
  }

  if (!isCpuTopology.value || !topologyState.value) {
    return translatedStaticValidationItems.value;
  }

  const summary = topologyState.value.selected;
  const base = [
    {
      level: topologyState.value.hasConflict ? 'warn' : 'pass',
      title: t(topologyState.value.hasConflict ? 'workspace.validation.cpuConflict' : 'workspace.validation.cpuOk'),
      detail: t(topologyState.value.hasConflict ? 'workspace.validation.cpuConflictDetail' : 'workspace.validation.cpuOkDetail')
    },
    {
      level: 'info',
      title: t('workspace.validation.cgroupMapped'),
      detail: t('workspace.validation.cgroupDetail', { guest: summary.guest.join(',') || '-', ro: summary.robotics.join(',') || '-' })
    },
    {
      level: 'info',
      title: t('workspace.validation.cmdlineUpdated'),
      detail: t('workspace.validation.cmdlineDetail', { rt: summary.realtime.join(',') || '-' })
    }
  ];
  return base;
});

const dynamicActiveSection = computed(() => {
  if (isVmSetting.value && vmSettingState.value) {
    const cpuSet = vmSettingState.value.config?.sharedCpuSet || '';
    return {
      ...activeSection.value,
      metrics: [
        { label: 'vmName', value: vmSettingState.value.config?.vmName || '-' },
        { label: 'memoryMiB', value: String(vmSettingState.value.config?.memoryMiB || '-') },
        { label: 'sharedCpuSet', value: cpuSet || '-' },
        { label: 'passthrough', value: String(vmSettingState.value.config?.pciePassthroughDevices?.length || 0) }
      ]
    };
  }

  if (isTaskGroup.value) {
    const selected = topologyState.value?.selected ?? {
      guest: [],
      robotics: [],
      realtime: []
    };
    const currentRules = {
      guest: getTaskGroupRule('guest'),
      robotics: getTaskGroupRule('robotics'),
      realtime: getTaskGroupRule('realtime')
    };

    return {
      ...activeSection.value,
      metrics: [],
      readonlyBlocks: [
        {
          title: t('workspace.taskGroupBlocks.guest'),
          content: buildTaskGroupRuleSnapshot('guest', selected.guest || [], currentRules.guest)
        },
        {
          title: t('workspace.taskGroupBlocks.robotics'),
          content: buildTaskGroupRuleSnapshot('robotics', selected.robotics || [], currentRules.robotics)
        },
        {
          title: t('workspace.taskGroupBlocks.realtime'),
          content: buildTaskGroupRuleSnapshot('realtime', selected.realtime || [], currentRules.realtime)
        }
      ]
    };
  }

  if (!isCpuTopology.value || !topologyState.value) {
    return activeSection.value;
  }

  const summary = topologyState.value.selected;
  const kernel = topologyState.value.kernel ?? {
    irqaffinity: '',
    isolcpus: '',
    rcu_nocbs: '',
    nohz_full: ''
  };
  const cgroup = topologyState.value.cgroup ?? {
    'guest.slice': '',
    'robotics.slice': ''
  };

  const runtimeBlocks = [];
  const runtimeTables = [];
  if (topologyRuntimeReport.value) {
    const runtimeReport = topologyRuntimeReport.value;
    const selected = runtimeReport.plan?.selected || topologyState.value?.selected || {
      guest: [],
      robotics: [],
      realtime: []
    };

    const hwpEnabled = runtimeReport.plan?.hwpPrerequisites?.passed;
    const hwpTargetFreqMhz = runtimeReport.plan?.hwpTargetFreqMhz ?? 3000;
    const realtimeFreq = hwpEnabled ? `${hwpTargetFreqMhz}MHz` : '-';
    const nonIsolatedFreq = hwpEnabled ? 'max' : '-';
    runtimeTables.push({
      title: t('workspace.runtimeTables.hwp'),
      columns: ['Task group', 'CPU cores', 'Frequency'],
      rows: [
        {
          cells: ['Guest', formatCoreList(selected.guest), nonIsolatedFreq]
        },
        {
          cells: ['Robotics', formatCoreList(selected.robotics), nonIsolatedFreq]
        },
        {
          cells: ['Realtime', formatCoreList(selected.realtime), realtimeFreq]
        }
      ]
    });

    runtimeBlocks.push({
      title: t('workspace.runtimeTables.catSummary'),
      content: summarizeCatFromRuntimeReport(runtimeReport)
    });

    runtimeTables.push({
      title: t('workspace.runtimeTables.cat'),
      columns: ['CPU ID', 'type', 'L2 Cache mask', 'L3 Cache mask'],
      rows: (runtimeReport.plan?.isolatedCpuDetails || []).map((row) => ({
        cells: [
          `CPU${row.cpu}`,
          row.coreType || 'unknown',
          formatHexMask(row.cache?.l2?.selectedMask || row.l2Mask || row.l2Ways),
          formatHexMask(row.cache?.l3?.selectedMask || row.l3Mask || row.l3Ways)
        ]
      }))
    });
  }

  return {
    ...activeSection.value,
    metrics: [
      { label: 'guest', value: summary.guest.length ? summary.guest.join(',') : '-' },
      { label: 'robotics', value: summary.robotics.length ? summary.robotics.join(',') : '-' },
      { label: 'realtime', value: summary.realtime.length ? summary.realtime.join(',') : '-' }
    ],
    readonlyBlocks: runtimeBlocks,
    readonlyTables: runtimeTables,
    cmdline: topologyState.value.kernelCmdline || '',
    bullets: [
      ...(activeSection.value?.bullets || []),
    ]
  };
});

const savedProfile = computed(() => {
  const topology = topologyState.value?.selected ?? {
    guest: [],
    robotics: [],
    realtime: []
  };

  const cgroup = topologyState.value?.cgroup ?? {
    'guest.slice': '',
    'robotics.slice': ''
  };

  const kernelCmdline = topologyState.value?.kernelCmdline ?? '';

  // user.slice = guest + realtime CPUs (= all CPUs - robotics CPUs)
  const userSliceCpus = [...new Set([...topology.guest, ...topology.realtime])]
    .sort((a, b) => a - b).join(',');

  return {
    apiVersion: 'kvmrt/v1',
    kind: 'HostVmRealtimeProfile',
    metadata: {
      name: workspaceSummary.name,
      description: t(workspaceSummary.description)
    },
    cpuTopology: {
      guestCpus: topology.guest.join(','),
      roboticsExclusiveCpus: topology.robotics.join(','),
      realtimeIsolatedCpus: topology.realtime.join(','),
      kernel: {
        irqaffinity: topology.guest.join(','),
        isolcpus: topology.realtime.join(','),
        rcu_nocbs: topology.realtime.join(','),
        nohz_full: topology.realtime.join(',')
      }
    },
    cgroup: {
      version: 'v2',
      slices: {
        'system.slice': {
          cpus: userSliceCpus,
          note: 'system-provided; auto-computed (same as user.slice: all CPUs - robotics CPUs)'
        },
        'user.slice': {
          cpus: userSliceCpus,
          note: 'system-provided; auto-computed (all CPUs - robotics CPUs)'
        },
        'guest.slice': {
          cpus: cgroup['guest.slice'],
          admission: taskGroupState.value.guest || null,
          ...(taskGroupState.value._tasks?.guest?.length
            ? { tasks: taskGroupState.value._tasks.guest }
            : {})
        },
        'robotics.slice': {
          cpus: cgroup['robotics.slice'],
          admission: taskGroupState.value.robotics || null,
          ...(taskGroupState.value._tasks?.robotics?.length
            ? { tasks: taskGroupState.value._tasks.robotics }
            : {})
        }
      }
    },
    kernel: {
      cmdline: kernelCmdline
    },
    vmSettings: (() => {
      const vm = vmSettingState.value?.config;
      if (!vm) return undefined;
      const result = {
        vmName: vm.vmName || '',
        memoryMiB: vm.memoryMiB || 0,
        hugepages1g: vm.hugepages1g || 0,
        hugepages2m: vm.hugepages2m || 0,
        firmware: {
          ovmfPath: vm.ovmfPath || '',
          ovmfVarsPath: vm.ovmfVarsPath || ''
        }
      };
      if (vm.igpuRomFile) result.igpuRomFile = vm.igpuRomFile;
      if (vm.pciePassthroughDevices?.length) result.passthroughDevices = [...vm.pciePassthroughDevices];
      if (vm.virtualDevices?.length) result.virtualDevices = vm.virtualDevices.map((d) => ({ ...d }));
      return result;
    })(),
    importedYaml: importedYamlContent.value
      ? {
          sourceFile: importedYamlName.value || 'imported.yaml',
          raw: importedYamlContent.value
        }
      : undefined

  };
});

const savedProfileYaml = computed(() => formatYamlValue(savedProfile.value));

function formatYamlValue(value, indent = 0) {
  const prefix = '  '.repeat(indent);

  if (value === null || value === undefined || value === '') {
    return '""';
  }

  if (typeof value === 'string') {
    return JSON.stringify(value);
  }

  if (typeof value === 'number' || typeof value === 'boolean') {
    return String(value);
  }

  if (Array.isArray(value)) {
    if (value.length === 0) {
      return '[]';
    }
    return value
      .map((item) => `${prefix}- ${formatYamlValue(item, indent + 1).replace(/^\s+/, '')}`)
      .join('\n');
  }

  const lines = [];
  for (const [key, item] of Object.entries(value)) {
    if (item && typeof item === 'object' && !Array.isArray(item)) {
      lines.push(`${prefix}${key}:`);
      lines.push(formatYamlValue(item, indent + 1));
    } else {
      lines.push(`${prefix}${key}: ${formatYamlValue(item, indent + 1)}`);
    }
  }
  return lines.join('\n');
}

function downloadText(filename, content, mimeType = 'text/plain;charset=utf-8') {
  const blob = new Blob([content], { type: mimeType });
  const url = URL.createObjectURL(blob);
  const anchor = document.createElement('a');
  anchor.href = url;
  anchor.download = filename;
  anchor.click();
  URL.revokeObjectURL(url);
}

function exportYaml() {
  configDialogOpen.value = true;
  exportMessage.value = '';
}

async function chooseConfigFolder() {
  if (typeof window.showDirectoryPicker !== 'function') {
    exportMessage.value = t('workspace.export.noFolderPicker');
    return null;
  }

  try {
    const handle = await window.showDirectoryPicker({ mode: 'readwrite' });
    configFolderHandle.value = handle;
    exportMessage.value = t('workspace.export.folderSelected', { name: handle.name });
    return handle;
  } catch (error) {
    if (error?.name !== 'AbortError') {
      exportMessage.value = t('workspace.export.folderSelectFailed', { msg: error instanceof Error ? error.message : String(error) });
    }
    return null;
  }
}

async function saveToConfigFolder() {
  const handle = configFolderHandle.value || await chooseConfigFolder();
  if (!handle) {
    return;
  }

  try {
    const fileHandle = await handle.getFileHandle('kvm-rt-profile.generated.yaml', { create: true });
    const writable = await fileHandle.createWritable();
    await writable.write(`${savedProfileYaml.value}\n`);
    await writable.close();
    exportMessage.value = t('workspace.export.savedToFolder');
  } catch (error) {
    exportMessage.value = t('workspace.export.saveFailed', { msg: error instanceof Error ? error.message : String(error) });
  }
}

function downloadConfigFile() {
  downloadText('kvm-rt-profile.generated.yaml', `${savedProfileYaml.value}\n`);
  exportMessage.value = t('workspace.export.downloaded');
}

function closeConfigDialog() {
  configDialogOpen.value = false;
}

function selectNode(id) {
  activeId.value = id;
}

let _topologySaveTimer = null;
function onTopologyChange(payload) {
  topologyState.value = payload;
  clearTimeout(_topologySaveTimer);
  _topologySaveTimer = setTimeout(() => {
    fetch('/api/cpu-topology/config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ selected: payload.selected })
    }).catch(() => {});
  }, 600);
}

function onVmSettingChange(payload) {
  vmSettingState.value = payload;
}

function onTopologyRuntimeReport(payload) {
  topologyRuntimeReport.value = payload;
}

function onTaskGroupChange(payload) {
  taskGroupState.value = payload;
}

function getTaskGroupRule(groupKey) {
  return taskGroupState.value?.[groupKey] || {};
}

const vmSettingSharedCpuSet = computed(() => topologyState.value?.selected?.guest?.join(',') || '');
const taskGroupCpuSelection = computed(() => topologyState.value?.selected ?? {
  guest: [],
  robotics: [],
  realtime: []
});

function goBack() {
  router.push('/');
}

async function saveOverallConfig() {
  try {
    await fetch('/api/config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(savedProfile.value)
    });
  } catch { /* ignore */ }
}
</script>

<template>
  <main class="workspace-shell">
    <AppHeader :title="workspaceSummary.name" :subtitle="t(workspaceSummary.description)" />

    <section class="workspace-banner">
      <div>
        <p class="eyebrow">Workspace</p>
        <h2>{{ t('workspace.title') }}</h2>
        <p v-if="importedYamlContent" class="workspace-import-note">
          {{ t('workspace.importNote', { name: importedYamlName || 'imported.yaml' }) }}
        </p>
      </div>
      <div class="banner-actions">
        <button class="secondary-button" @click="goBack">{{ t('workspace.btnBack') }}</button>
        <button class="primary-button" @click="exportYaml">{{ t('workspace.btnViewConfig') }}</button>
      </div>
    </section>

    <div v-if="configDialogOpen" class="config-dialog-backdrop" @click.self="closeConfigDialog">
      <section class="panel config-dialog">
        <div class="panel-heading">
          <h2>{{ t('workspace.dialog.title') }}</h2>
          <span>{{ t('workspace.dialog.subtitle') }}</span>
        </div>

        <p class="export-message">{{ exportMessage || t('workspace.dialog.hint') }}</p>

        <div class="yaml-preview config-dialog-preview">
          <pre>{{ savedProfileYaml }}</pre>
        </div>

        <div class="banner-actions config-dialog-actions">
          <button class="secondary-button" @click="chooseConfigFolder">{{ t('workspace.dialog.btnChooseFolder') }}</button>
          <button class="primary-button" @click="saveToConfigFolder">{{ t('workspace.dialog.btnSaveFolder') }}</button>
          <button class="secondary-button" @click="downloadConfigFile">{{ t('workspace.dialog.btnDownload') }}</button>
          <button class="secondary-button" @click="closeConfigDialog">{{ t('workspace.dialog.btnClose') }}</button>
        </div>
      </section>
    </div>

    <section class="workspace-grid" :class="{ 'workspace-grid--no-props': isVmSetting }">
      <ResourceTree :nodes="translatedNavNodes" :active-id="activeId" @select="selectNode" />

      <div class="center-column">
        <CpuTopologyCard
          v-show="isCpuTopology"
          @topology-change="onTopologyChange"
          @runtime-report="onTopologyRuntimeReport"
          @topology-saved="saveOverallConfig"
        />
        <VMSettingCard
          v-show="isVmSetting"
          :shared-cpu-set="vmSettingSharedCpuSet"
          @vm-setting-change="onVmSettingChange"
          @vm-saved="saveOverallConfig"
        />
        <TaskGroupCard
          v-show="isTaskGroup"
          v-model="taskGroupState"
          :cpu-selection="taskGroupCpuSelection"
          @task-group-change="onTaskGroupChange"
          @rules-saved="saveOverallConfig"
        />
        <CenterConfigCard v-if="!isCpuTopology && !isVmSetting && !isTaskGroup" :card="activeCenterCard" />
      </div>

      <PropertiesPanel v-show="!isVmSetting" :section="dynamicActiveSection" />
    </section>

    <ValidationPanel :items="dynamicValidationItems" />
  </main>
</template>