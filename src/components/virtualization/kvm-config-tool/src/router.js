// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

import { createRouter, createWebHashHistory } from 'vue-router';
import WelcomePage from './pages/WelcomePage.vue';
import WorkspacePage from './pages/WorkspacePage.vue';

const routes = [
  { path: '/', name: 'welcome', component: WelcomePage },
  { path: '/workspace', name: 'workspace', component: WorkspacePage }
];

export default createRouter({
  history: createWebHashHistory(),
  routes
});