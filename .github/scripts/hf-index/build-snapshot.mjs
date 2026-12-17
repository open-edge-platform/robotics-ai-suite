#!/usr/bin/env node
// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0
import { createHash } from "node:crypto";
import { mkdir, writeFile } from "node:fs/promises";
import path from "node:path";
import { pathToFileURL } from "node:url";
import collectionDomains from "./category-domain-mapping.json" with { type: "json" };
import modelTypeLabels from "./model-type-labels.json" with { type: "json" };

const HF = "https://huggingface.co";
const DEFAULT_CONCURRENCY = 5;
const MAX_RETRIES = 4;
const REQUEST_TIMEOUT_MS = 30_000;
const MAX_RETRY_DELAY_MS = 30_000;
const RETRYABLE_STATUS = new Set([429, 500, 502, 503, 504]);
const MODEL_ID = /^[A-Za-z0-9_-][A-Za-z0-9_.-]*\/[A-Za-z0-9_-][A-Za-z0-9_.-]*$/;

function parseList(value) {
  return [...new Set((value || "").split(",").map((item) => item.trim()).filter(Boolean))];
}

function validateIds(values, label) {
  for (const value of values) {
    if (!MODEL_ID.test(value)) throw new Error(`Invalid ${label}: ${value}`);
  }
  return values;
}

export function getOrgs() {
  const raw = process.env.HF_ORG || "";
  const orgs = raw.split(",").map((org) => org.trim()).filter(Boolean);
  if (orgs.length === 0) {
    throw new Error("HF_ORG must list at least one organization");
  }
  return orgs;
}

export function getIndexSources() {
  const orgs = (process.env.HF_ORG || "").split(",").map((org) => org.trim()).filter(Boolean);
  const collections = validateIds(parseList(process.env.HF_COLLECTIONS), "collection slug");
  const models = validateIds(parseList(process.env.HF_MODELS), "model ID");
  if (orgs.length === 0 && collections.length === 0 && models.length === 0) {
    throw new Error("Set at least one of HF_ORG, HF_COLLECTIONS, or HF_MODELS");
  }
  return { orgs, collections, models };
}

function authHeaders() {
  const token = process.env.HF_TOKEN;
  return token ? { Authorization: `Bearer ${token}` } : undefined;
}

function sleep(milliseconds) {
  return new Promise((resolve) => setTimeout(resolve, milliseconds));
}

export function retryDelay(retryAfter, attempt, now = Date.now()) {
  const retryAfterSeconds = retryAfter === null ? NaN : Number(retryAfter);
  const retryAfterMs = Number.isFinite(retryAfterSeconds)
    ? retryAfterSeconds * 1000
    : Date.parse(retryAfter) - now;
  return Math.min(
    MAX_RETRY_DELAY_MS,
    Number.isFinite(retryAfterMs) && retryAfterMs > 0
      ? retryAfterMs
      : 2 ** attempt * 500,
  );
}

export async function fetchWithRetry(url, options = {}) {
  let attempt = 0;
  for (;;) {
    const timeoutSignal = AbortSignal.timeout(REQUEST_TIMEOUT_MS);
    const signal = options.signal
      ? AbortSignal.any([options.signal, timeoutSignal])
      : timeoutSignal;
    const response = await fetch(url, { ...options, signal });
    if (response.ok || !RETRYABLE_STATUS.has(response.status) || attempt >= MAX_RETRIES) {
      return response;
    }
    attempt += 1;
    await sleep(retryDelay(response.headers.get("retry-after"), attempt));
  }
}

function nextLinkUrl(linkHeader) {
  if (!linkHeader) return null;
  const next = linkHeader.split(",").find((part) => /rel="next"/.test(part));
  return next ? next.match(/<([^>]+)>/)?.[1] ?? null : null;
}

async function fetchAllPages(initialUrl) {
  const items = [];
  let url = initialUrl;
  while (url) {
    if (new URL(url).origin !== HF) throw new Error("Unexpected pagination origin");
    const response = await fetchWithRetry(url, { headers: authHeaders() });
    if (!response.ok) throw new Error(`Failed to fetch ${url}: ${response.status}`);
    items.push(...(await response.json()));
    url = nextLinkUrl(response.headers.get("link"));
  }
  return items;
}

async function listCollections(org) {
  return fetchAllPages(`${HF}/api/collections?${new URLSearchParams({ owner: org })}`);
}

async function getCollectionDetail(collectionSlug) {
  const encodedSlug = collectionSlug.split("/").map(encodeURIComponent).join("/");
  const response = await fetchWithRetry(`${HF}/api/collections/${encodedSlug}`, {
    headers: authHeaders(),
  });
  if (!response.ok) throw new Error(`Failed to fetch collection ${collectionSlug}: ${response.status}`);
  return response.json();
}

export async function getModelMetadata(modelId) {
  const params = new URLSearchParams({ full: "true", cardData: "true" });
  const response = await fetchWithRetry(`${HF}/api/models/${modelId}?${params}`, {
    headers: authHeaders(),
  });
  if (!response.ok) throw new Error(`Failed to fetch model ${modelId}: ${response.status}`);
  return response.json();
}

export async function getModelReadme(modelId) {
  const response = await fetchWithRetry(`${HF}/${modelId}/resolve/main/README.md`, {
    headers: authHeaders(),
  });
  if (response.status === 404) return null;
  if (!response.ok) throw new Error(`Failed to fetch README for ${modelId}: ${response.status}`);
  return response.text();
}

function createLimiter(concurrency) {
  let active = 0;
  const queue = [];
  const runNext = () => {
    if (active >= concurrency || queue.length === 0) return;
    active += 1;
    const { task, resolve, reject } = queue.shift();
    task().then(resolve, reject).finally(() => {
      active -= 1;
      runNext();
    });
  };
  return (task) => new Promise((resolve, reject) => {
    queue.push({ task, resolve, reject });
    runNext();
  });
}

function normalizeArray(value) {
  if (value === undefined || value === null) return undefined;
  return Array.isArray(value) ? value : [value];
}

export function stripFrontMatter(content) {
  return content.replace(/^\uFEFF?---\r?\n[\s\S]*?\r?\n?---\r?\n?/, "");
}

export function toModelCard(record, readme) {
  return { header: record, payload: readme === null ? "" : stripFrontMatter(readme) };
}

export function toIndexRecord(modelId, meta, collections) {
  const card = meta.cardData ?? {};
  const pipelineTag = meta.pipeline_tag ?? "";
  const modelType = modelTypeLabels[pipelineTag] ?? pipelineTag
    .split(/[-_]/)
    .map((word) => word ? `${word[0].toUpperCase()}${word.slice(1)}` : word)
    .join(" ");
  const collection = [...collections].sort();
  const cardCategories = normalizeArray(card.category) ?? [];
  const domains = collection.length
    ? collection.map((title) => Object.hasOwn(collectionDomains, title) ? collectionDomains[title] : "Gen AI")
    : cardCategories.length ? cardCategories : ["Gen AI"];
  const category = [...new Set(domains.map((domain) => {
    if (domain.includes("/")) return domain;
    return modelType === "" ? domain : `${domain}/${modelType}`;
  }))].sort();
  return {
    id: modelId,
    huggingface_url: `${HF}/${modelId}`,
    summary: card.summary,
    pipeline_tag: pipelineTag,
    chipset: card.chipset,
    collection,
    category,
    license: card.license,
    license_link: card.license_link,
    base_model: normalizeArray(card.base_model),
    library_name: meta.library_name,
    likes: meta.likes,
    model_gallery_id: card.model_gallery_id,
  };
}

function validateRecords(records) {
  const valid = [];
  for (const record of records) {
    const missing = ["id", "huggingface_url", "license"].filter((field) => !record[field]);
    if (missing.length > 0) {
      console.warn(`Skipping model ${record.id}; missing required field(s): ${missing.join(", ")}`);
      continue;
    }
    valid.push(record);
  }
  if (valid.length === 0) throw new Error("No valid models indexed; aborting without publishing");
  return valid.sort((left, right) => left.id < right.id ? -1 : left.id > right.id ? 1 : 0);
}

export function snapshotName(records, modelCards) {
  const hash = createHash("sha256").update(JSON.stringify(records));
  for (const modelId of Object.keys(modelCards).sort()) {
    hash.update("\0").update(modelId).update("\0").update(JSON.stringify(modelCards[modelId]));
  }
  return hash.digest("hex").slice(0, 16);
}

export async function collectCollectionsByModel(orgs, { collectionSlugs = [], modelIds = [] } = {}) {
  const collectionsByModel = new Map();
  const collections = (await Promise.all(orgs.map(listCollections))).flat();
  const selectedCollections = new Map(collections.map((collection) => [collection.slug, collection]));
  for (const slug of validateIds(collectionSlugs, "collection slug")) {
    if (!selectedCollections.has(slug)) selectedCollections.set(slug, { slug });
  }
  for (const collection of selectedCollections.values()) {
    const detail = await getCollectionDetail(collection.slug);
    const title = detail.title ?? collection.title ?? collection.slug;
    for (const item of detail.items ?? []) {
      if (item.type && item.type !== "model") continue;
      const modelId = item.id;
      if (!modelId) continue;
      if (!/^[A-Za-z0-9_-][A-Za-z0-9_.-]*\/[A-Za-z0-9_-][A-Za-z0-9_.-]*$/.test(modelId)) {
        throw new Error(`Invalid model ID: ${modelId}`);
      }
      if (!collectionsByModel.has(modelId)) collectionsByModel.set(modelId, new Set());
      collectionsByModel.get(modelId).add(title);
    }
  }
  for (const modelId of validateIds(modelIds, "model ID")) {
    if (!collectionsByModel.has(modelId)) collectionsByModel.set(modelId, new Set());
  }
  return collectionsByModel;
}

async function writeModelCard(snapshotDir, modelId, modelCard) {
  const dir = path.join(snapshotDir, "models", modelId);
  await mkdir(dir, { recursive: true });
  await writeFile(path.join(dir, "model-card.json"), JSON.stringify(modelCard, null, 2));
}

export async function main() {
  const { orgs, collections, models } = getIndexSources();
  const outDir = process.env.HF_INDEX_OUT_DIR || "hf-index-build";
  const concurrency = Number(process.env.HF_INDEX_CONCURRENCY) || DEFAULT_CONCURRENCY;
  const collectionsByModel = await collectCollectionsByModel(orgs, {
    collectionSlugs: collections,
    modelIds: models,
  });
  const modelIds = [...collectionsByModel.keys()].sort();
  const limit = createLimiter(concurrency);
  const modelData = await Promise.all(modelIds.map((modelId) => limit(async () => {
    const meta = await getModelMetadata(modelId);
    if (meta.private === true) {
      console.warn(`Skipping private model ${modelId}; private model data is never published`);
      return null;
    }
    const record = toIndexRecord(modelId, meta, collectionsByModel.get(modelId));
    const missing = ["id", "huggingface_url", "license"].filter((field) => !record[field]);
    if (missing.length > 0) {
      console.warn(`Skipping model ${modelId}; missing required field(s): ${missing.join(", ")}`);
      return null;
    }
    const readme = await getModelReadme(modelId);
    if (readme === null) console.warn(`No README for ${modelId}; publishing an empty model detail payload`);
    return { record, modelCard: toModelCard(record, readme) };
  })));
  const publishable = modelData.filter(Boolean);
  const records = validateRecords(publishable.map(({ record }) => record));
  const modelCards = Object.fromEntries(publishable.map(({ record, modelCard }) => [record.id, modelCard]));
  const snapshot = snapshotName(records, modelCards);
  const snapshotDir = path.join(outDir, snapshot);
  await mkdir(snapshotDir, { recursive: true });
  await Promise.all(records.map((record) => writeModelCard(snapshotDir, record.id, modelCards[record.id])));
  await writeFile(path.join(snapshotDir, "index.json"), JSON.stringify(records, null, 2));
  await writeFile(path.join(outDir, "latest.json"), JSON.stringify({ snapshot }, null, 2));
  console.log(`Built snapshot "${snapshot}" with ${records.length} models at ${snapshotDir}`);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  main().catch((error) => {
    console.error(error);
    process.exit(1);
  });
}