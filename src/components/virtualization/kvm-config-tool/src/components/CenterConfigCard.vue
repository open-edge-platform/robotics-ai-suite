<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
defineProps({
  card: {
    type: Object,
    required: true
  }
});
</script>

<template>
  <section class="panel center-config-panel">
    <div class="panel-heading">
      <h2>{{ card.title }}</h2>
      <span>{{ card.subtitle }}</span>
    </div>

    <article class="property-summary">
      <h3>{{ card.summaryTitle }}</h3>
      <p>{{ card.summary }}</p>
    </article>

    <div class="metrics-grid center-metrics-grid">
      <div v-for="metric in card.metrics" :key="metric.label" class="metric-card">
        <span>{{ metric.label }}</span>
        <strong>{{ metric.value }}</strong>
      </div>
    </div>

    <div class="action-row center-chip-row">
      <span v-for="chip in card.chips" :key="chip" class="action-tag">{{ chip }}</span>
    </div>

    <ul class="property-list center-property-list">
      <li v-for="item in card.bullets" :key="item">{{ item }}</li>
    </ul>
  </section>
</template>