#!/usr/bin/env node
import { mkdir, writeFile } from "node:fs/promises";
import path from "node:path";
import { pathToFileURL } from "node:url";
import collectionDomains from "./category-domain-mapping.json" with { type: "json" };
import modelTypeLabels from "./model-type-labels.json" with { type: "json" };

const HF = "https://huggingface.co";
const DEFAULT_CONCURRENCY = 5;
const MAX_RETRIES = 4;
const RETRYABLE_STATUS = new Set([429, 500, 502, 503, 504]);

export function getOrgs() {
  const raw = process.env.HF_ORG || "";
  const orgs = raw.split(",").map((org) => org.trim()).filter(Boolean);
  if (orgs.length === 0) {
    throw new Error("HF_ORG must list at least one organization");
  }
  return orgs;
}

function authHeaders() {
  const token = process.env.HF_TOKEN;
  return token ? { Authorization: `Bearer ${token}` } : undefined;
}

function sleep(milliseconds) {
  return new Promise((resolve) => setTimeout(resolve, milliseconds));
}

export async function fetchWithRetry(url, options = {}) {
  let attempt = 0;
  for (;;) {
    const response = await fetch(url, options);
    if (response.ok || !RETRYABLE_STATUS.has(response.status) || attempt >= MAX_RETRIES) {
      return response;
    }
    attempt += 1;
    const retryAfter = Number(response.headers.get("retry-after"));
    const delay = Number.isFinite(retryAfter) && retryAfter > 0
      ? retryAfter * 1000
      : 2 ** attempt * 500;
    await sleep(delay);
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
  const response = await fetchWithRetry(`${HF}/api/collections/${collectionSlug}`, {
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
  return { header: record, payload: stripFrontMatter(readme) };
}

export function toIndexRecord(modelId, meta, collections) {
  const card = meta.cardData ?? {};
  const pipelineTag = meta.pipeline_tag ?? "";
  if (pipelineTag !== "" && !Object.hasOwn(modelTypeLabels, pipelineTag)) {
    throw new Error(`Model ${modelId} has unmapped pipeline_tag: ${pipelineTag}`);
  }
  const collection = [...collections].sort();
  const category = [...new Set(collection.map((title) => {
    const domain = Object.hasOwn(collectionDomains, title) ? collectionDomains[title] : "Gen AI";
    return pipelineTag === "" ? domain : `${domain}/${modelTypeLabels[pipelineTag]}`;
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
  if (records.length === 0) throw new Error("No models indexed; aborting without publishing");
  for (const record of records) {
    const missing = ["id", "huggingface_url", "license"].filter((field) => !record[field]);
    if (missing.length > 0) {
      throw new Error(`Model ${record.id} is missing required field(s): ${missing.join(", ")}`);
    }
  }
}

function snapshotName(date = new Date()) {
  const pad = (value) => String(value).padStart(2, "0");
  return [date.getUTCFullYear(), pad(date.getUTCMonth() + 1), pad(date.getUTCDate()), pad(date.getUTCHours())].join("-");
}

export async function collectCollectionsByModel(orgs) {
  const collectionsByModel = new Map();
  for (const org of orgs) {
    const collections = await listCollections(org);
    for (const collection of collections) {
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
  }
  return collectionsByModel;
}

async function writeModelCard(snapshotDir, modelId, record, readme) {
  if (readme === null) {
    console.warn(`No README for ${modelId}; skipping model card for this model`);
    return;
  }
  const dir = path.join(snapshotDir, "models", modelId);
  await mkdir(dir, { recursive: true });
  await writeFile(path.join(dir, "model-card.json"), JSON.stringify(toModelCard(record, readme), null, 2));
}

export async function main() {
  const orgs = getOrgs();
  const outDir = process.env.HF_INDEX_OUT_DIR || "hf-index-build";
  const concurrency = Number(process.env.HF_INDEX_CONCURRENCY) || DEFAULT_CONCURRENCY;
  const snapshot = snapshotName();
  const snapshotDir = path.join(outDir, snapshot);
  const collectionsByModel = await collectCollectionsByModel(orgs);
  const modelIds = [...collectionsByModel.keys()];
  const limit = createLimiter(concurrency);
  const records = await Promise.all(modelIds.map((modelId) => limit(async () => {
    const [meta, readme] = await Promise.all([getModelMetadata(modelId), getModelReadme(modelId)]);
    const record = toIndexRecord(modelId, meta, collectionsByModel.get(modelId));
    await writeModelCard(snapshotDir, modelId, record, readme);
    return record;
  })));
  validateRecords(records);
  await mkdir(snapshotDir, { recursive: true });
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