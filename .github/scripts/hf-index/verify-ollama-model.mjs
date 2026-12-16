import { pathToFileURL } from "node:url";

export async function verifyOllamaModel(env = process.env, fetchTags = fetch) {
  const { OLLAMA_HOST, OLLAMA_MODEL, OLLAMA_MODEL_DIGEST } = env;
  for (const [name, value] of Object.entries({ OLLAMA_HOST, OLLAMA_MODEL, OLLAMA_MODEL_DIGEST })) {
    if (!value) throw new Error(`${name} must be set`);
  }
  if (!/^[a-f0-9]{64}$/i.test(OLLAMA_MODEL_DIGEST)) {
    throw new Error("OLLAMA_MODEL_DIGEST must be a 64-character hexadecimal SHA-256 digest");
  }

  const endpoint = `${OLLAMA_HOST.replace(/\/+$/, "")}/api/tags`;
  let response;
  try {
    response = await fetchTags(endpoint, { signal: AbortSignal.timeout(15000) });
  } catch (error) {
    throw new Error(`Could not connect to Ollama at ${endpoint}: ${error.message}`, { cause: error });
  }
  if (!response.ok) {
    throw new Error(`Ollama model list request to ${endpoint} failed: HTTP ${response.status} ${response.statusText}`.trim());
  }

  let data;
  try {
    data = await response.json();
  } catch (error) {
    throw new Error(`Ollama model list from ${endpoint} is not valid JSON: ${error.message}`, { cause: error });
  }
  if (!data || !Array.isArray(data.models) || data.models.some((model) => !model || typeof model !== "object" || typeof model.name !== "string")) {
    throw new Error(`Ollama model list from ${endpoint} must contain a models array with named model objects`);
  }
  const model = data.models.find((item) => item.name === OLLAMA_MODEL);
  if (!model) {
    const available = data.models.map((item) => item.name).join(", ") || "none";
    throw new Error(`Ollama model ${OLLAMA_MODEL} not found at ${endpoint}; available models: ${available}`);
  }
  if (model.digest !== OLLAMA_MODEL_DIGEST) {
    throw new Error(`Digest mismatch for Ollama model ${OLLAMA_MODEL}: expected ${OLLAMA_MODEL_DIGEST}, actual ${model.digest ?? "<missing>"}`);
  }
  return model.digest;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  verifyOllamaModel().then((digest) => {
    console.log(`Verified Ollama model ${process.env.OLLAMA_MODEL} with digest ${digest}`);
  }).catch((error) => {
    console.error(error.message);
    process.exitCode = 1;
  });
}