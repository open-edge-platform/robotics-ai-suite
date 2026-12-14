<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { useI18n } from '../i18n/index.js';

const { t } = useI18n();

defineProps({
  hardware: { type: Object, default: null },
  loading: { type: Boolean, default: false },
  error: { type: String, default: '' }
});

function formatBytes(value) {
  if (!value) return '0 B';
  const units = ['B', 'KiB', 'MiB', 'GiB', 'TiB'];
  let size = value;
  let index = 0;
  while (size >= 1024 && index < units.length - 1) { size /= 1024; index += 1; }
  return `${size.toFixed(size >= 100 || index === 0 ? 0 : 1)} ${units[index]}`;
}
</script>

<template>
  <section class="hardware-card">
    <div class="panel-heading compact">
      <h2>{{ t('hardware.title') }}</h2>
      <span>{{ t('hardware.subtitle') }}</span>
    </div>

    <div v-if="loading" class="hardware-state">{{ t('hardware.loading') }}</div>
    <div v-else-if="error" class="hardware-state hardware-error">{{ error }}</div>
    <div v-else-if="hardware" class="hardware-grid">
      <article class="hardware-section hardware-cpu-block">
        <div class="section-title-row">
          <h3>CPU</h3>
          <span class="status-pill">{{ hardware.kernelVersion }}</span>
        </div>
        <div class="hardware-key-values">
          <div><span>{{ t('hardware.cpu.model') }}</span><strong>{{ hardware.cpu.model }}</strong></div>
          <div><span>{{ t('hardware.cpu.vendor') }}</span><strong>{{ hardware.cpu.vendor }}</strong></div>
          <div><span>{{ t('hardware.cpu.arch') }}</span><strong>{{ hardware.cpu.architecture }}</strong></div>
          <div><span>{{ t('hardware.cpu.logicalCpus') }}</span><strong>{{ hardware.cpu.logicalCpus }}</strong></div>
          <div><span>{{ t('hardware.cpu.physicalCores') }}</span><strong>{{ hardware.cpu.totalPhysicalCores || t('hardware.cpu.unknown') }}</strong></div>
          <div><span>{{ t('hardware.cpu.threadsPerCore') }}</span><strong>{{ hardware.cpu.threadsPerCore || t('hardware.cpu.unknown') }}</strong></div>
        </div>
        <div class="core-type-grid">
          <div class="core-type-card performance"><span>{{ t('hardware.cpu.pCore') }}</span><strong>{{ hardware.cpu.pCores.count }}</strong></div>
          <div class="core-type-card efficient"><span>{{ t('hardware.cpu.eCore') }}</span><strong>{{ hardware.cpu.eCores.count }}</strong></div>
          <div class="core-type-card low-power"><span>{{ t('hardware.cpu.lpeCore') }}</span><strong>{{ hardware.cpu.lpeCores.count }}</strong></div>
        </div>
        <p class="hardware-footnote">{{ hardware.cpu.detection.msgKey ? t(hardware.cpu.detection.msgKey) : hardware.cpu.detection.message }}</p>
      </article>

      <article class="hardware-section">
        <h3>{{ t('hardware.memory.title') }}</h3>
        <div class="hardware-key-values">
          <div><span>{{ t('hardware.memory.total') }}</span><strong>{{ formatBytes(hardware.memory.totalBytes) }}</strong></div>
          <div><span>{{ t('hardware.memory.available') }}</span><strong>{{ formatBytes(hardware.memory.availableBytes) }}</strong></div>
        </div>
      </article>

      <article class="hardware-section hardware-disk-block">
        <h3>{{ t('hardware.disk.title') }}</h3>
        <div v-if="hardware.disks.length" class="disk-list">
          <div v-for="disk in hardware.disks" :key="disk.name" class="disk-card">
            <div class="section-title-row">
              <strong>/dev/{{ disk.name }}</strong>
              <span class="status-pill">{{ formatBytes(disk.sizeBytes) }}</span>
            </div>
            <p>{{ disk.model }}</p>
            <div class="disk-meta">
              <span>{{ t('hardware.disk.transport') }}: {{ disk.transport }}</span>
              <span>{{ t('hardware.disk.medium') }}: {{ disk.rotational ? t('hardware.disk.hdd') : t('hardware.disk.ssd') }}</span>
              <span>{{ t('hardware.disk.state') }}: {{ disk.state }}</span>
            </div>
          </div>
        </div>
        <div v-else class="hardware-state">{{ t('hardware.disk.empty') }}</div>
      </article>
    </div>
  </section>
</template>
