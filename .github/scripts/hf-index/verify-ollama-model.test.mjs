import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import test from "node:test";
import { fileURLToPath } from "node:url";
import { verifyOllamaModel } from "./verify-ollama-model.mjs";

const digest = "a".repeat(64);
const env = { OLLAMA_HOST: "http://127.0.0.1:11434/", OLLAMA_MODEL: "model:tag", OLLAMA_MODEL_DIGEST: digest };

test("verifies the matching model and digest", async () => {
  const result = await verifyOllamaModel(env, async (url) => {
    assert.equal(url, "http://127.0.0.1:11434/api/tags");
    return Response.json({models: [{name: "other:tag", digest: "b".repeat(64)}, {name: "model:tag", digest}]});
  });
  assert.equal(result, digest);
});

test("reports missing or malformed configuration", async () => {
  await assert.rejects(verifyOllamaModel({...env, OLLAMA_MODEL: ""}), /OLLAMA_MODEL must be set/);
  await assert.rejects(verifyOllamaModel({...env, OLLAMA_MODEL_DIGEST: "bad"}), /64-character hexadecimal/);
});

test("reports connection, HTTP, and JSON errors", async () => {
  await assert.rejects(verifyOllamaModel(env, async () => { throw new Error("connection refused"); }), /Could not connect.*connection refused/);
  await assert.rejects(verifyOllamaModel(env, async () => new Response("error", {status: 503, statusText: "Unavailable"})), /HTTP 503 Unavailable/);
  await assert.rejects(verifyOllamaModel(env, async () => new Response("not json")), /not valid JSON/);
});

test("rejects missing and malformed model lists", async () => {
  for (const data of [null, {}, {models: {}}, {models: [null]}, {models: [{name: 42}]}]) {
    await assert.rejects(verifyOllamaModel(env, async () => Response.json(data)), /models array with named model objects/);
  }
});

test("reports available models when the requested model is missing", async () => {
  await assert.rejects(verifyOllamaModel(env, async () => Response.json({models: [{name: "other:tag"}]})), /model:tag not found.*available models: other:tag/);
});

test("reports expected and actual digest, including a missing digest", async () => {
  for (const actual of ["b".repeat(64), undefined]) {
    await assert.rejects(verifyOllamaModel(env, async () => Response.json({models: [{name: "model:tag", digest: actual}]})), (error) => {
      assert.match(error.message, new RegExp(`expected ${digest}`));
      assert.ok(error.message.includes(`actual ${actual ?? "<missing>"}`));
      return true;
    });
  }
});

test("CLI exits unsuccessfully with an actionable error", () => {
  const script = fileURLToPath(new URL("./verify-ollama-model.mjs", import.meta.url));
  const result = spawnSync(process.execPath, [script], {
    encoding: "utf8", env: {...process.env, ...env, OLLAMA_MODEL: ""},
  });
  assert.notEqual(result.status, 0);
  assert.match(result.stderr, /OLLAMA_MODEL must be set/);
});