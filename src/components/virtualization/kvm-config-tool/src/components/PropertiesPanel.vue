<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { useI18n } from '../i18n/index.js';

const { t } = useI18n();

defineProps({
  section: { type: Object, required: true }
});
</script>

<template>
  <section class="panel properties-panel">
    <div class="panel-heading">
      <h2>{{ t('propertiesPanel.title') }}</h2>
      <span></span>
    </div>
    <article class="property-summary">
      <h3>{{ section.title }}</h3>
      <p>{{ section.summary }}</p>
      <pre v-if="section.cmdline" class="cmdline-preview">{{ section.cmdline }}</pre>
    </article>

    <div v-if="section.metrics && section.metrics.length" class="metrics-grid">
      <div v-for="metric in section.metrics" :key="metric.label" class="metric-card">
        <span>{{ metric.label }}</span>
        <strong>{{ metric.value }}</strong>
      </div>
    </div>

    <div v-if="section.readonlyBlocks && section.readonlyBlocks.length">
      <div v-for="block in section.readonlyBlocks" :key="block.title" class="readonly-block">
        <h4>{{ block.title }}</h4>
        <div class="readonly-block-content">{{ block.content }}</div>
      </div>
    </div>

    <div v-if="section.readonlyTables && section.readonlyTables.length">
      <div v-for="table in section.readonlyTables" :key="table.title" class="readonly-table-block">
        <h4>{{ table.title }}</h4>
        <table class="readonly-table">
          <thead><tr><th v-for="col in table.columns" :key="col">{{ col }}</th></tr></thead>
          <tbody><tr v-for="(row, ri) in table.rows" :key="ri"><td v-for="(cell, ci) in row.cells" :key="ci">{{ cell }}</td></tr></tbody>
        </table>
      </div>
    </div>

    <ul v-if="section.bullets && section.bullets.length" class="property-list">
      <li v-for="item in section.bullets" :key="item">{{ item }}</li>
    </ul>
  </section>
</template>
