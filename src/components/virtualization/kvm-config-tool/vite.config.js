// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

// Vite is only used at build time and for local development (`npm run dev`).
// The installed package runs server/index.mjs instead, which serves the built
// frontend and the same API without any npm dependencies.

import { defineConfig } from 'vite';
import vue from '@vitejs/plugin-vue';
import { registerApiRoutes } from './server/api.mjs';

function hardwareInfoPlugin() {
  return {
    name: 'hardware-info-api',
    configureServer(server) {
      registerApiRoutes(server.middlewares);
    },
    configurePreviewServer(server) {
      registerApiRoutes(server.middlewares);
    }
  };
}

export default defineConfig({
  plugins: [vue(), hardwareInfoPlugin()],
  build: {
    outDir: '_build'
  },
  server: {
    host: '0.0.0.0',
    port: 4173
  },
  preview: {
    host: '0.0.0.0',
    port: 4173
  }
});
