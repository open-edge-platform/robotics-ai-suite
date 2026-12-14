<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { useI18n } from '../i18n/index.js';

const { t } = useI18n();

defineProps({
  nodes: { type: Array, required: true },
  activeId: { type: String, default: '' }
});

defineEmits(['select']);
</script>

<template>
  <section class="panel tree-panel">
    <div class="panel-heading">
      <h2>{{ t('resourceTree.title') }}</h2>
      <span></span>
    </div>
    <div class="tree-list">
      <button
        v-for="node in nodes"
        :key="node.id"
        class="tree-item"
        :class="{ active: node.id === activeId }"
        @click="$emit('select', node.id)"
      >
        <strong>{{ node.label }}</strong>
        <span>{{ node.description }}</span>
      </button>
    </div>
  </section>
</template>
