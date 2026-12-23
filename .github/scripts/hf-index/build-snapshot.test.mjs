// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0
import assert from "node:assert/strict";
import { mkdtemp, readFile, rm } from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import test from "node:test";
import { collectCollectionsByModel, fetchWithRetry, getIndexSources, getModelReadme, main, retryDelay, toIndexRecord, toModelCard } from "./build-snapshot.mjs";

test("maps metadata and collection domains and strips model card front matter", () => {
  const record = toIndexRecord("org/model", {
    pipeline_tag: "object-detection",
    cardData: { license: "apache-2.0", base_model: "org/base" },
  }, new Set(["Vision", "Physical AI", "Unknown"]));
  assert.deepEqual(record.category, ["Gen AI/Object detection", "Physical AI/Object detection", "Vision AI/Object detection"]);
  assert.deepEqual(record.base_model, ["org/base"]);
  assert.equal(toModelCard(record, "---\nlicense: apache-2.0\n---\n# Model\n").payload, "# Model\n");
  const unknownPipeline = toIndexRecord("org/model", {
    pipeline_tag: "new-task-type",
    cardData: { license: "apache-2.0" },
  }, new Set());
  assert.deepEqual(unknownPipeline.category, ["Gen AI/New Task Type"]);
});

test("preserves source metadata and maps empty pipeline tags to unique domains", () => {
  const record = toIndexRecord("org/model", {
    library_name: "openvino", likes: 3,
    cardData: {summary: "Summary", chipset: ["ptl"], license: "apache-2.0", license_link: "https://example.com", base_model: ["org/base"], model_gallery_id: "model"},
  }, new Set(["Vision", "LLM", "Visual Language Models"]));
  assert.deepEqual(record, {
    id: "org/model", huggingface_url: "https://huggingface.co/org/model", summary: "Summary",
    pipeline_tag: "", chipset: ["ptl"], collection: ["LLM", "Vision", "Visual Language Models"],
    category: ["Gen AI", "Vision AI"], license: "apache-2.0", license_link: "https://example.com",
    base_model: ["org/base"], library_name: "openvino", likes: 3, model_gallery_id: "model",
  });
});

test("follows collection pagination and handles missing model cards", async () => {
  const previousFetch = globalThis.fetch;
  try {
    globalThis.fetch = async (url) => {
      if (url.includes("?owner=")) return Response.json([{slug: "org/vision"}], {headers: {link: '<https://huggingface.co/api/collections?page=2>; rel="next"'}});
      if (url.includes("?page=2")) return Response.json([{slug: "org/physical"}]);
      if (url.endsWith("/vision")) return Response.json({title: "Vision", items: [{type: "model", id: "org/model"}]});
      if (url.endsWith("/physical")) return Response.json({title: "Physical AI", items: [{type: "model", id: "org/model"}, {type: "dataset", id: "org/data"}]});
      if (url.includes("/resolve/main/README.md")) return new Response(null, {status: 404});
      throw new Error(`Unexpected URL: ${url}`);
    };
    const models = await collectCollectionsByModel(["org"]);
    assert.deepEqual([...models], [["org/model", new Set(["Vision", "Physical AI"])]]);
    assert.equal(await getModelReadme("org/model"), null);
  } finally {
    globalThis.fetch = previousFetch;
  }
});

test("supports explicit collections and model IDs", async () => {
  const previousFetch = globalThis.fetch;
  try {
    globalThis.fetch = async (url) => {
      if (url.endsWith("/api/collections/org/curated")) {
        return Response.json({title: "Curated", items: [{type: "model", id: "org/curated-model"}]});
      }
      throw new Error(`Unexpected URL: ${url}`);
    };
    const models = await collectCollectionsByModel([], {
      collectionSlugs: ["org/curated"],
      modelIds: ["other/direct-model"],
    });
    assert.deepEqual([...models], [
      ["org/curated-model", new Set(["Curated"])],
      ["other/direct-model", new Set()],
    ]);
  } finally {
    globalThis.fetch = previousFetch;
  }
});

test("parses explicit index sources and rejects an empty selection", () => {
  const previous = Object.fromEntries(["HF_ORG", "HF_COLLECTIONS", "HF_MODELS"].map((key) => [key, process.env[key]]));
  try {
    delete process.env.HF_ORG;
    process.env.HF_COLLECTIONS = "org/curated, org/secondary";
    process.env.HF_MODELS = "other/model";
    assert.deepEqual(getIndexSources(), {
      orgs: [],
      collections: ["org/curated", "org/secondary"],
      models: ["other/model"],
    });
    delete process.env.HF_COLLECTIONS;
    delete process.env.HF_MODELS;
    assert.throws(getIndexSources, /Set at least one/);
  } finally {
    for (const [key, value] of Object.entries(previous)) {
      if (value === undefined) delete process.env[key]; else process.env[key] = value;
    }
  }
});

test("caps Retry-After delays and applies request timeouts", async () => {
  assert.equal(retryDelay("900", 1), 30_000);
  assert.equal(retryDelay(new Date(Date.now() + 90_000).toUTCString(), 1), 30_000);
  assert.equal(retryDelay(null, 1), 1_000);

  const previousFetch = globalThis.fetch;
  let requestSignal;
  try {
    globalThis.fetch = async (_url, options) => {
      requestSignal = options.signal;
      return Response.json({ok: true});
    };
    await fetchWithRetry("https://huggingface.co/api/models/org/model");
    assert.ok(requestSignal instanceof AbortSignal);
    assert.equal(requestSignal.aborted, false);
  } finally {
    globalThis.fetch = previousFetch;
  }
});

test("builds deterministic snapshots and publishes only public valid models", async () => {
  const directory = await mkdtemp(path.join(os.tmpdir(), "hf-index-"));
  const previousFetch = globalThis.fetch;
  const previousEnv = Object.fromEntries(["HF_ORG", "HF_COLLECTIONS", "HF_MODELS", "HF_INDEX_OUT_DIR"].map((key) => [key, process.env[key]]));
  process.env.HF_ORG = "org";
  delete process.env.HF_COLLECTIONS;
  delete process.env.HF_MODELS;
  process.env.HF_INDEX_OUT_DIR = directory;
  let allInvalid = false;
  let likes = 1;
  let readmeRequests = [];
  globalThis.fetch = async (url) => {
    if (url.includes("/api/collections?")) return Response.json([{slug: "org/vision"}]);
    if (url.includes("/api/collections/")) return Response.json({title: "Vision", items: [
      {type: "model", id: "org/model"},
      {type: "model", id: "org/no-readme"},
      {type: "model", id: "org/private"},
      {type: "model", id: "org/no-license"},
    ]});
    if (url.includes("/api/models/")) {
      const id = new URL(url).pathname.split("/").at(-1);
      if (id === "private") return Response.json({private: true, cardData: {license: "secret"}});
      return Response.json({
        pipeline_tag: id === "model" ? "object-detection" : "new-pipeline",
        likes,
        cardData: !allInvalid && id !== "no-license" ? {license: "apache-2.0"} : {},
      });
    }
    if (url.includes("/resolve/main/README.md")) {
      const id = new URL(url).pathname.split("/")[2];
      readmeRequests.push(id);
      if (id === "no-readme") return new Response(null, {status: 404});
      return new Response("---\nlicense: apache-2.0\n---\n# Model\n");
    }
    throw new Error(`Unexpected URL: ${url}`);
  };
  try {
    await main();
    const firstSnapshot = JSON.parse(await readFile(path.join(directory, "latest.json"), "utf8")).snapshot;
    assert.match(firstSnapshot, /^[a-f0-9]{16}$/);
    const records = JSON.parse(await readFile(path.join(directory, firstSnapshot, "index.json"), "utf8"));
    assert.deepEqual(records.map((record) => record.id), ["org/model", "org/no-readme"]);
    assert.equal(records[1].category[0], "Vision AI/New Pipeline");
    const noReadmeCard = JSON.parse(await readFile(path.join(directory, firstSnapshot, "models/org/no-readme/model-card.json"), "utf8"));
    assert.equal(noReadmeCard.payload, "");
    assert.ok(!readmeRequests.includes("private"));
    await main();
    const repeatedSnapshot = JSON.parse(await readFile(path.join(directory, "latest.json"), "utf8")).snapshot;
    assert.equal(firstSnapshot, repeatedSnapshot);
    likes = 2;
    await main();
    const changedSnapshot = JSON.parse(await readFile(path.join(directory, "latest.json"), "utf8")).snapshot;
    assert.notEqual(changedSnapshot, repeatedSnapshot);
    allInvalid = true;
    await assert.rejects(main(), /No valid models indexed/);
    assert.equal(JSON.parse(await readFile(path.join(directory, "latest.json"), "utf8")).snapshot, changedSnapshot);
  } finally {
    globalThis.fetch = previousFetch;
    for (const [key, value] of Object.entries(previousEnv)) {
      if (value === undefined) delete process.env[key]; else process.env[key] = value;
    }
    await rm(directory, {recursive: true, force: true});
  }
});

test("rejects unsafe pagination and model IDs", async () => {
  const previousFetch = globalThis.fetch;
  try {
    globalThis.fetch = async () => Response.json([], {headers: {link: '<https://example.com/next>; rel="next"'}});
    await assert.rejects(collectCollectionsByModel(["org"]), /Unexpected pagination origin/);
    globalThis.fetch = async (url) => url.includes("/api/collections?")
      ? Response.json([{slug: "org/vision"}])
      : Response.json({items: [{type: "model", id: "org/../../escape"}]});
    await assert.rejects(collectCollectionsByModel(["org"]), /Invalid model ID/);
  } finally {
    globalThis.fetch = previousFetch;
  }
});