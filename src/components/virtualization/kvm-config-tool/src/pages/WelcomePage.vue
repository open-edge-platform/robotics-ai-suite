<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { computed, onMounted, ref } from 'vue';
import { useRouter } from 'vue-router';
import AppHeader from '../components/AppHeader.vue';
import HardwareOverview from '../components/HardwareOverview.vue';
import { useI18n } from '../i18n/index.js';

const router = useRouter();
const { t, ta } = useI18n();

const hardware = ref(null);
const hardwareLoading = ref(true);
const hardwareError = ref('');
const hostPickerOpen = ref(false);
const hostPickerLoading = ref(false);
const hostPickerError = ref('');
const hostCurrentDir = ref('/');
const hostParentDir = ref(null);
const hostEntries = ref([]);

const featureCards = computed(() => [
  {
    key: 'template',
    title: 'Start From Template',
    description: t('welcome.featureCards.template.description'),
    actionLabel: t('welcome.featureCards.template.action')
  },
  {
    key: 'import',
    title: 'Import Existing YAML',
    description: t('welcome.featureCards.import.description'),
    actionLabel: t('welcome.featureCards.import.action')
  }
]);

const milestones = computed(() => ta('welcome.milestones'));

function openWorkspace() {
  router.push('/workspace');
}

async function loadHostDirectory(dir) {
  hostPickerLoading.value = true;
  hostPickerError.value = '';

  try {
    const response = await fetch(`/api/host-fs/list?${new URLSearchParams({ dir })}`);
    if (!response.ok) {
      const payload = await response.json().catch(() => ({}));
      throw new Error(payload.error || `HTTP ${response.status}`);
    }
    const payload = await response.json();
    hostCurrentDir.value = payload.currentDir || '/';
    hostParentDir.value = payload.parentDir || null;
    hostEntries.value = payload.entries || [];
  } catch (error) {
    hostPickerError.value = t('welcome.errors.loadDir', { msg: error instanceof Error ? error.message : String(error) });
  } finally {
    hostPickerLoading.value = false;
  }
}

async function openHostYamlPicker() {
  hostPickerOpen.value = true;
  try {
    const response = await fetch('/api/host-fs/home');
    const payload = await response.json();
    await loadHostDirectory(payload.homeDir || '/');
  } catch {
    await loadHostDirectory('/home');
  }
}

function closeHostYamlPicker() {
  hostPickerOpen.value = false;
}

async function openHostEntry(entry) {
  if (entry.kind === 'dir') {
    await loadHostDirectory(entry.fullPath);
    return;
  }

  if (entry.kind !== 'yaml') {
    return;
  }

  try {
    const response = await fetch(`/api/host-fs/read?file=${encodeURIComponent(entry.fullPath)}`);
    if (!response.ok) {
      const payload = await response.json().catch(() => ({}));
      throw new Error(payload.error || `HTTP ${response.status}`);
    }
    const payload = await response.json();
    if (!payload.content || !String(payload.content).trim()) {
      window.alert(t('welcome.errors.emptyYaml'));
      return;
    }

    sessionStorage.setItem('kvm_robotics_imported_yaml_name', payload.fileName || 'imported.yaml');
    sessionStorage.setItem('kvm_robotics_imported_yaml_content', payload.content);
    closeHostYamlPicker();
    router.push('/workspace?source=yaml-import');
  } catch (error) {
    window.alert(t('welcome.errors.importFailed', { msg: error instanceof Error ? error.message : String(error) }));
  }
}

async function importYamlAndOpenWorkspace() {
  await openHostYamlPicker();
}

function onCardAction(cardKey) {
  if (cardKey === 'import') {
    importYamlAndOpenWorkspace();
    return;
  }
  openWorkspace();
}

async function loadHardware() {
  hardwareLoading.value = true;
  hardwareError.value = '';

  try {
    const response = await fetch('/api/hardware');
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    hardware.value = await response.json();
  } catch (error) {
    hardwareError.value = `${error instanceof Error ? error.message : String(error)}`;
  } finally {
    hardwareLoading.value = false;
  }
}

onMounted(() => {
  loadHardware();
});
</script>

<template>
  <main class="welcome-shell">
    <AppHeader
      title="KVM Robotics Configurator"
      :subtitle="t('welcome.subtitle')"
    />

    <section class="welcome-grid">
      <article v-for="card in featureCards" :key="card.title" class="feature-card">
        <h3>{{ card.title }}</h3>
        <p>{{ card.description }}</p>
        <button class="secondary-button" @click="onCardAction(card.key)">{{ card.actionLabel }}</button>
      </article>
    </section>

    <div v-if="hostPickerOpen" class="config-dialog-backdrop" @click.self="closeHostYamlPicker">
      <section class="panel config-dialog host-picker-dialog">
        <div class="panel-heading">
          <h2>{{ t('welcome.picker.title') }}</h2>
          <span>{{ t('welcome.picker.currentDir') }}{{ hostCurrentDir }}</span>
        </div>

        <p class="export-message" v-if="hostPickerError">{{ hostPickerError }}</p>

        <div class="host-picker-actions">
          <button class="secondary-button" :disabled="hostPickerLoading" @click="openHostYamlPicker">{{ t('welcome.picker.btnHome') }}</button>
          <button class="secondary-button" :disabled="hostPickerLoading || !hostParentDir" @click="loadHostDirectory(hostParentDir)">{{ t('welcome.picker.btnUp') }}</button>
          <button class="secondary-button" @click="closeHostYamlPicker">{{ t('welcome.picker.btnClose') }}</button>
        </div>

        <div class="host-picker-list">
          <button
            v-for="entry in hostEntries"
            :key="entry.fullPath"
            class="host-picker-item"
            @click="openHostEntry(entry)"
          >
            <strong>{{ entry.kind === 'dir' ? t('welcome.picker.kindDir') : t('welcome.picker.kindYaml') }}</strong>
            <span>{{ entry.name }}</span>
          </button>
          <div v-if="!hostPickerLoading && hostEntries.length === 0" class="cpu-empty">{{ t('welcome.picker.emptyDir') }}</div>
          <div v-if="hostPickerLoading" class="cpu-empty">{{ t('welcome.picker.loadingDir') }}</div>
        </div>
      </section>
    </div>

    <HardwareOverview :hardware="hardware" :loading="hardwareLoading" :error="hardwareError" />
  </main>
</template>
