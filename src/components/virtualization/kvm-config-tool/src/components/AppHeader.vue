<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { useI18n, setLocale } from '../i18n/index.js';

const { t, locale } = useI18n();

defineProps({
  title: { type: String, required: true },
  subtitle: { type: String, default: '' }
});
</script>

<template>
  <header class="app-header">
    <div>
      <h1>{{ title }}</h1>
      <p class="subtitle">{{ subtitle }}</p>
    </div>
    <div class="header-chips">
      <button class="lang-btn" :class="{ 'lang-btn--active': locale === 'zh' }" @click="setLocale('zh')">{{ t('appHeader.langZh') }}</button>
      <button class="lang-btn" :class="{ 'lang-btn--active': locale === 'en' }" @click="setLocale('en')">{{ t('appHeader.langEn') }}</button>
    </div>
  </header>
</template>
