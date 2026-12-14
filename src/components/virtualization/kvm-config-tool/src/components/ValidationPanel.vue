<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { useI18n } from '../i18n/index.js';

const { t } = useI18n();

defineProps({
  items: { type: Array, required: true }
});
</script>

<template>
  <section class="panel validation-panel">
    <div class="panel-heading">
      <h2>{{ t('validationPanel.title') }}</h2>
      <span>{{ t('validationPanel.subtitle') }}</span>
    </div>
    <div class="validation-list">
      <article v-for="item in items" :key="item.title" class="validation-item" :class="item.level">
        <div>
          <strong>{{ item.title }}</strong>
          <p>{{ item.detail }}</p>
        </div>
        <span class="status-pill">{{ item.level }}</span>
      </article>
    </div>
  </section>
</template>
