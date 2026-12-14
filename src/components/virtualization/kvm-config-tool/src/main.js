// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

import { createApp } from 'vue';
import App from './App.vue';
import router from './router.js';
import './style.css';

createApp(App).use(router).mount('#app');