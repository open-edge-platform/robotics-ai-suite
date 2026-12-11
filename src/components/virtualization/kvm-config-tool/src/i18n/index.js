// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

import { ref, readonly } from 'vue';
import zh from './locales/zh.js';
import en from './locales/en.js';

const messages = { zh, en };
const locale = ref(sessionStorage.getItem('kvm-locale') || 'en');

function t(key, vars = {}) {
  const parts = key.split('.');
  let cur = messages[locale.value];
  for (const p of parts) cur = cur?.[p];
  let str = typeof cur === 'string' ? cur : key;
  for (const [k, v] of Object.entries(vars)) {
    str = str.replace(new RegExp(`\\{${k}\\}`, 'g'), String(v ?? ''));
  }
  return str;
}

function ta(key) {
  const parts = key.split('.');
  let cur = messages[locale.value];
  for (const p of parts) cur = cur?.[p];
  return Array.isArray(cur) ? cur : [];
}

export function setLocale(lang) {
  const safeKey = Object.keys(messages).find(k => k === lang);
  if (safeKey === undefined) return;
  locale.value = safeKey;
  sessionStorage.setItem('kvm-locale', safeKey);
}

export function useI18n() {
  return { t, ta, locale: readonly(locale), setLocale };
}
