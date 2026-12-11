#!/usr/bin/env node
// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

// Standalone production server for the KVM Config Tool.
//
// Serves the pre-built frontend (_build/) and the /api/* backend using only
// Node.js built-in modules, so the installed package does not ship any npm
// dependencies (vite, esbuild, rollup, ...) at runtime.
//
// Environment variables (optional):
//   KVM_CONFIG_TOOL_HOST  listen address (default 0.0.0.0)
//   KVM_CONFIG_TOOL_PORT  listen port    (default 4173)

import http from 'node:http';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { createReadStream, promises as fs } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { registerApiRoutes } from './api.mjs';

const APP_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const STATIC_ROOT = path.join(APP_ROOT, '_build');
const HOST = process.env.KVM_CONFIG_TOOL_HOST || '0.0.0.0';
const PORT = Number.parseInt(process.env.KVM_CONFIG_TOOL_PORT || '4173', 10);

const MIME_TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.map': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
  '.jpeg': 'image/jpeg',
  '.gif': 'image/gif',
  '.webp': 'image/webp',
  '.ico': 'image/x-icon',
  '.woff': 'font/woff',
  '.woff2': 'font/woff2',
  '.ttf': 'font/ttf',
  '.txt': 'text/plain; charset=utf-8'
};

// ---------------------------------------------------------------------------
// Minimal connect-compatible router.
//
// api.mjs registers handlers with `middlewares.use(prefix, handler)`, exactly
// as it does on Vite's connect instance. Matching follows connect: the prefix
// is compared case-insensitively, must end on a path boundary ('/', '.' or end
// of path), and the handler sees `req.url` with the prefix removed.
// ---------------------------------------------------------------------------
const routes = [];
registerApiRoutes({
  use(prefix, handler) {
    routes.push({ prefix: prefix.toLowerCase(), handler });
    return this;
  }
});

function findRoute(pathname) {
  const lower = pathname.toLowerCase();
  for (const route of routes) {
    if (!lower.startsWith(route.prefix)) continue;
    const boundary = lower.charAt(route.prefix.length);
    if (boundary === '' || boundary === '/' || boundary === '.') {
      return route;
    }
  }
  return null;
}

function sendJson(res, statusCode, payload) {
  if (res.headersSent) {
    res.end();
    return;
  }
  res.statusCode = statusCode;
  res.setHeader('Content-Type', 'application/json; charset=utf-8');
  res.end(JSON.stringify(payload));
}

function sendText(res, statusCode, text) {
  res.statusCode = statusCode;
  res.setHeader('Content-Type', 'text/plain; charset=utf-8');
  res.end(text);
}

// ---------------------------------------------------------------------------
// Request validation.
// ---------------------------------------------------------------------------

// Same policy as Vite's default `allowedHosts`: accept localhost, *.localhost
// and IP literals only. This blocks DNS-rebinding attacks against the
// root-privileged API.
function isAllowedHost(hostHeader) {
  if (!hostHeader) return false;
  let hostname = hostHeader.trim().toLowerCase();
  if (hostname.startsWith('[')) {
    const end = hostname.indexOf(']');
    return end > 0 && net.isIPv6(hostname.slice(1, end));
  }
  const colon = hostname.lastIndexOf(':');
  if (colon !== -1) hostname = hostname.slice(0, colon);
  if (hostname.endsWith('.')) hostname = hostname.slice(0, -1);
  return net.isIPv4(hostname) || hostname === 'localhost' || hostname.endsWith('.localhost');
}

// Reject cross-site state-changing requests. Browsers always send an Origin
// header on non-GET fetches, so a same-origin UI request passes and a request
// forged from another site does not. Non-browser clients (curl) that send no
// Origin header are unaffected.
function isSameOriginOrNoOrigin(req) {
  const origin = req.headers.origin;
  if (origin === undefined) return true;
  try {
    return new URL(origin).host.toLowerCase() === String(req.headers.host || '').toLowerCase();
  } catch {
    return false;
  }
}

// ---------------------------------------------------------------------------
// Static file serving from _build/.
// ---------------------------------------------------------------------------
async function serveStatic(req, res, pathname) {
  if (req.method !== 'GET' && req.method !== 'HEAD') {
    res.setHeader('Allow', 'GET, HEAD');
    sendText(res, 405, 'Method Not Allowed');
    return;
  }

  let decoded;
  try {
    decoded = decodeURIComponent(pathname);
  } catch {
    sendText(res, 400, 'Bad Request');
    return;
  }
  if (decoded.includes('\0')) {
    sendText(res, 400, 'Bad Request');
    return;
  }

  const relative = decoded === '/' ? 'index.html' : decoded.replace(/^\/+/, '');
  const filePath = path.resolve(STATIC_ROOT, relative);
  if (filePath !== STATIC_ROOT && !filePath.startsWith(STATIC_ROOT + path.sep)) {
    sendText(res, 404, 'Not Found');
    return;
  }

  let stat;
  let realPath;
  try {
    // Resolve symlinks and re-check containment so nothing outside _build/
    // can be served even if a link is placed inside it.
    realPath = await fs.realpath(filePath);
    const realRoot = await fs.realpath(STATIC_ROOT);
    if (!realPath.startsWith(realRoot + path.sep)) {
      sendText(res, 404, 'Not Found');
      return;
    }
    stat = await fs.stat(realPath);
  } catch {
    sendText(res, 404, 'Not Found');
    return;
  }
  if (!stat.isFile()) {
    sendText(res, 404, 'Not Found');
    return;
  }

  const ext = path.extname(filePath).toLowerCase();
  res.statusCode = 200;
  res.setHeader('Content-Type', MIME_TYPES[ext] || 'application/octet-stream');
  res.setHeader('Content-Length', stat.size);
  // Hashed build assets never change; index.html must always be revalidated
  // so a package upgrade picks up the new asset names.
  res.setHeader(
    'Cache-Control',
    relative.startsWith('assets/') ? 'public, max-age=31536000, immutable' : 'no-cache'
  );

  if (req.method === 'HEAD') {
    res.end();
    return;
  }
  const stream = createReadStream(realPath);
  stream.on('error', () => res.destroy());
  stream.pipe(res);
}

// ---------------------------------------------------------------------------
// Server.
// ---------------------------------------------------------------------------
async function handleRequest(req, res) {
  res.setHeader('X-Content-Type-Options', 'nosniff');

  if (!isAllowedHost(req.headers.host)) {
    sendText(res, 403, 'Blocked request. This host is not allowed.');
    return;
  }

  const rawUrl = req.url || '/';
  const queryIndex = rawUrl.indexOf('?');
  const pathname = queryIndex === -1 ? rawUrl : rawUrl.slice(0, queryIndex);
  const search = queryIndex === -1 ? '' : rawUrl.slice(queryIndex);

  const route = findRoute(pathname);
  if (route) {
    const method = (req.method || 'GET').toUpperCase();
    if (method !== 'GET' && method !== 'HEAD' && !isSameOriginOrNoOrigin(req)) {
      sendJson(res, 403, { message: 'Cross-origin request rejected.' });
      return;
    }
    const rest = pathname.slice(route.prefix.length);
    req.originalUrl = rawUrl;
    req.url = (rest.startsWith('/') ? rest : `/${rest}`) + search;
    await route.handler(req, res);
    return;
  }

  if (pathname === '/api' || pathname.startsWith('/api/')) {
    sendJson(res, 404, { message: 'Not found' });
    return;
  }

  await serveStatic(req, res, pathname);
}

const server = http.createServer((req, res) => {
  handleRequest(req, res).catch((error) => {
    console.error('[kvm-config-tool] request failed:', error);
    sendJson(res, 500, {
      message: 'Internal server error.',
      error: error instanceof Error ? error.message : String(error)
    });
  });
});

server.on('error', (error) => {
  console.error(`[kvm-config-tool] failed to listen on ${HOST}:${PORT}: ${error.message}`);
  process.exit(1);
});

// Print the URLs the server can be reached at, in the same format as Vite
// (`Local:` / `Network:`), so remote users can see which address to open.
function formatUrl(address) {
  const host = address.includes(':') ? `[${address}]` : address;
  return `http://${host}:${PORT}/`;
}

function listReachableUrls() {
  const wildcard = HOST === '0.0.0.0' || HOST === '::';
  if (!wildcard) {
    const isLocal = HOST === 'localhost' || HOST === '127.0.0.1' || HOST === '::1';
    return [{ label: isLocal ? 'Local' : 'Network', url: formatUrl(HOST) }];
  }
  const urls = [{ label: 'Local', url: formatUrl('localhost') }];
  for (const addresses of Object.values(os.networkInterfaces())) {
    for (const info of addresses || []) {
      // 0.0.0.0 accepts IPv4 only; '::' also accepts IPv6.
      if (info.internal) continue;
      if (info.family === 'IPv4' || (HOST === '::' && info.family === 'IPv6' && !info.address.startsWith('fe80'))) {
        urls.push({ label: 'Network', url: formatUrl(info.address) });
      }
    }
  }
  return urls;
}

server.listen(PORT, HOST, () => {
  console.log('');
  console.log('  KVM Config Tool server is running:');
  console.log('');
  for (const { label, url } of listReachableUrls()) {
    console.log(`  ➜  ${`${label}:`.padEnd(9)}${url}`);
  }
  console.log('');
});

for (const signal of ['SIGINT', 'SIGTERM']) {
  process.on(signal, () => {
    server.close(() => process.exit(0));
    // Do not wait for keep-alive connections forever.
    setTimeout(() => process.exit(0), 2000).unref();
  });
}
