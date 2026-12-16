import assert from "node:assert/strict";
import { once } from "node:events";
import { mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { join } from "node:path";
import test from "node:test";
import {
  DEFAULT_DESCRIPTION_SENTENCES,
  buildUserPrompt,
  chatOllama,
  extractJson,
  extractSourceLinks,
  flattenMessages,
  formatReport,
  main,
  metadataSummary,
  parseEntry,
  resolveBaseModel,
  resolveProvider,
  responseSchema,
  sortEntries,
  validateEntry,
} from "./generate-descriptions.mjs";

let descriptions;
try {
  descriptions = JSON.parse(await readFile(
    new URL("../../../docs/website/static/models/highlights.json", import.meta.url),
    "utf8",
  ));
} catch (error) {
  if (error.code !== "ENOENT") throw error;
}

const TAGLINE = "Answers questions about images and documents with long multilingual context.";

test("accepts a well-formed entry", () => {
  assert.deepEqual(validateEntry({
    description: "Qwen3 8B is a text generation model. This version is quantized to INT4 for OpenVINO.",
    highlight: "Multilingual 8B language model for reasoning, coding, and agentic tool use.",
  }), []);
});

test("treats the description as optional unless it is required", () => {
  assert.deepEqual(validateEntry({ highlight: TAGLINE }), []);
  assert.match(validateEntry({ highlight: TAGLINE }, 5, { requireDescription: true }).join("\n"), /description must be a non-empty string/);
  assert.match(validateEntry({ description: "Does a task", highlight: TAGLINE }).join("\n"), /description must have 1-5/);
});

test("asks only for a highlight unless a description is requested", () => {
  const highlightOnly = buildUserPrompt("org/model", [], []);
  assert.doesNotMatch(highlightOnly, /- description:/);
  assert.doesNotMatch(highlightOnly, /repeating the description/);
  assert.match(buildUserPrompt("org/model", [], [], { withDescription: true }), /- description: one to 5 factual sentences/);
  assert.deepEqual(responseSchema(false).required, ["highlight"]);
  assert.deepEqual(responseSchema(true).required, ["description", "highlight"]);
  const content = JSON.stringify({ description: " Does a task. ", highlight: " Tagline. " });
  assert.deepEqual(parseEntry(content), { highlight: "Tagline." });
  assert.deepEqual(parseEntry(content, true), { description: "Does a task.", highlight: "Tagline." });
  assert.deepEqual(parseEntry(JSON.stringify({ highlight: null })), { highlight: null });
  assert.equal(parseEntry("not json"), null);
});

test("rejects missing, overlong, multi-sentence, Markdown, and URL content", () => {
  const cases = [
    [{}, /highlight must be a non-empty string/],
    [{ description: "One. Two. Three. Four. Five. Six.", highlight: TAGLINE }, /description must have 1-5/],
    [{ description: "Does a task.", highlight: "Answers questions about images. Handles many languages well." }, /highlight must have 1-1/],
    [{ description: "Does a task", highlight: TAGLINE }, /description must have 1-5/],
    [{ description: "Does **a** task.", highlight: TAGLINE }, /Markdown/],
    [{ description: "See https://example.com now.", highlight: TAGLINE }, /URLs/],
    [{ description: `${"a".repeat(1000)}.`, highlight: TAGLINE }, /at most 1000/],
    [{ description: TAGLINE, highlight: TAGLINE }, /must differ/],
    [null, /not a JSON object/],
  ];
  for (const [entry, pattern] of cases) {
    assert.match(validateEntry(entry).join("\n"), pattern);
  }
});

test("rejects highlights that are too short, too long, generic, marketing, or about OpenVINO", () => {
  const description = "Does a task.";
  const cases = [
    ["Fast.", /highlight must be 10 to 30 words, got 1/],
    [`${"word ".repeat(31).trim()}.`, /highlight must be 10 to 30 words, got 31/],
    ["This model answers questions about images and documents in many languages.", /must not start with "This model"/],
    ["A model that answers questions about images and documents in many languages.", /must not start with "This model" or "A model that"/],
    ["Answers questions about images with INT4 weights for fast local inference.", /must not mention OpenVINO/],
    ["Runs vision-language chat efficiently on Intel GPUs and NPUs at the edge.", /must not mention OpenVINO/],
    ["Quantized vision-language model that answers questions about images and documents.", /must not mention OpenVINO/],
    ["Powerful chat model that answers questions about images and documents.", /marketing words like "Powerful"/],
    ["Generates images from text prompts with high efficiency on any device.", /marketing words like "efficiency"/],
    ["Answers questions about images and documents, optimized for speed.", /marketing words like "optimized"/],
    ["State-of-the-art speech model that transcribes audio in many languages.", /marketing words like "State-of-the-art"/],
    ["Compact chat assistant that answers questions about images and documents on-device.", /deployment qualifiers like "Compact"/],
    ["Runs chat and summarization at the edge for offline document question answering.", /deployment qualifiers like "edge"/],
    ["Transcribes meeting audio with 98 percent accuracy for subtitles and searchable notes.", /accuracy, or hardware claims like "accuracy"/],
    ["Answers document questions and summarizes reports on consumer laptops without a network.", /hardware claims like "laptops"/],
    ["Answers questions about scanned documents in English and French for support teams.", /human languages like "English"/],
    ["Summarizes reports and answers questions, enabling developers to build document assistants.", /filler like "enabling developers"/],
  ];
  for (const [highlight, pattern] of cases) {
    assert.match(validateEntry({ description, highlight }).join("\n"), pattern, highlight);
  }
});

test("allows languages for translation, and edge detection as a vision task", () => {
  for (const highlight of [
    "Transcribes speech in dozens of languages and translates it into English for subtitles and meeting notes.",
    "Finds object boundaries with edge detection and segments regions in photos for image editing tools.",
  ]) {
    assert.deepEqual(validateEntry({ highlight }), [], highlight);
  }
});

test("accepts EfficientNet as a model name without accepting marketing claims", () => {
  assert.deepEqual(validateEntry({highlight: "EfficientNet classifies images into categories for applications such as organizing visual content."}), []);
  assert.match(validateEntry({highlight: "Classifies images efficiently into categories for applications such as organizing visual content."}).join("\n"), /marketing words like "efficiently"/);
});

test("accepts up to five description sentences by default", () => {
  assert.deepEqual(validateEntry({ description: "One. Two. Three. Four. Five.", highlight: TAGLINE }), []);
});

test("applies a configured description sentence limit to validation and the prompt", () => {
  const entry = { description: "One. Two. Three.", highlight: TAGLINE };
  assert.deepEqual(validateEntry(entry, 3), []);
  assert.match(validateEntry(entry, 2).join("\n"), /description must have 1-2 sentence\(s\)/);
  assert.match(validateEntry({ description: `${"a".repeat(400)}.`, highlight: TAGLINE }, 2).join("\n"), /at most 400/);
  assert.match(buildUserPrompt("org/model", [], [], { maxSentences: 2, withDescription: true }), /description: one to 2 factual sentences/);
});

test("builds the prompt from prompt.md with the sources in place of {model_card}", () => {
  const prompt = buildUserPrompt("org/model", [], [{ name: "Base model card Base/model", text: "Costs $& and $1." }]);
  assert.match(prompt, /^# Role\n/);
  assert.match(prompt, /what developers can accomplish with it/);
  assert.doesNotMatch(prompt, /\{model_card\}/);
  assert.match(prompt, /Model: org\/model\nBase model: not identified\n/);
  assert.match(prompt, /Costs \$& and \$1\./);
  assert.equal(
    buildUserPrompt("org/model", ["Base/model"], [], { template: "Card:\n{model_card}\nEnd" }),
    "Card:\nModel: org/model\nBase model: Base/model\n\nThis model is an OpenVINO-optimized version of the base model. The sources below include the base model card, which describes what the model does.\n\n\nEnd",
  );
  assert.throws(() => buildUserPrompt("org/model", [], [], { template: "No placeholder" }), /must contain a \{model_card\}/);
});

test("limits each source in the prompt when configured", () => {
  const sources = [{name: "first", text: "abcdef"}, {name: "second", text: "uvwxyz"}];
  const prompt = buildUserPrompt("org/model", [], sources, {template: "{model_card}", sourceCharLimit: 3});
  assert.match(prompt, /<source name="first">\nabc\n\[truncated\]\n<\/source>/);
  assert.match(prompt, /<source name="second">\nuvw\n\[truncated\]\n<\/source>/);
});

test("does not count abbreviations or versions as sentence ends", () => {
  assert.deepEqual(validateEntry({
    description: "A v1.5 model, e.g. for chat, based on Llama 3.1 and quantized for OpenVINO.",
    highlight: "Chat model based on Llama 3.1 that supports a 128k token context.",
  }), []);
});

test("recognizes sentence endings followed by closing punctuation", () => {
  for (const ending of [".)", '."', ".]", ".')", "?!"]) {
    const highlight = `Classifies images into categories for applications such as organizing visual content${ending}`;
    assert.deepEqual(validateEntry({highlight}), [], ending);
  }
});

test("counts sentence starts regardless of case or digits", () => {
  for (const second of ["another result.", "2 results.", '"another result."']) {
    const description = `First result. ${second}`;
    assert.deepEqual(validateEntry({description, highlight: TAGLINE}, 2), [], second);
    assert.match(validateEntry({description, highlight: TAGLINE}, 1).join("\n"), /got 2/);
  }
  assert.match(validateEntry({description: "First result. another result", highlight: TAGLINE}).join("\n"), /description must have 1-5/);
});

test("selects the LLM provider and checks its settings", () => {
  assert.equal(resolveProvider({ OLLAMA_HOST: "http://gpu:11434" }), "ollama");
  assert.equal(resolveProvider({ LLM_PROVIDER: "GitHub", GITHUB_MODELS_TOKEN: "t" }), "github");
  assert.equal(resolveProvider({ LLM_PROVIDER: "github", GITHUB_TOKEN: "t" }), "github");
  assert.equal(resolveProvider({ LLM_PROVIDER: "copilot" }), "copilot");
  assert.throws(() => resolveProvider({}), /OLLAMA_HOST must be set/);
  assert.throws(() => resolveProvider({ LLM_PROVIDER: "github" }), /GITHUB_MODELS_TOKEN or GITHUB_TOKEN/);
  assert.throws(() => resolveProvider({ LLM_PROVIDER: "openai" }), /must be one of: ollama, github, copilot/);
});

test("flattens chat messages into one Copilot prompt and extracts its JSON", () => {
  const prompt = flattenMessages([
    { role: "system", content: "Rules." },
    { role: "user", content: "Draft." },
    { role: "assistant", content: "{}" },
    { role: "user", content: "Fix." },
  ]);
  assert.match(prompt, /^Rules\.\n\nUSER:\nDraft\.\n\nASSISTANT:\n\{\}\n\nUSER:\nFix\.\n\nReply with only the JSON object/);
  assert.equal(extractJson("```json\n{\"a\": {\"b\": 1}}\n```\n"), "{\"a\": {\"b\": 1}}");
  assert.equal(extractJson("no json"), "no json");
});

test("extracts source models and allowlisted documentation links", () => {
  const readme = [
    "Original model: [Qwen3](https://huggingface.co/Qwen/Qwen3-8B).",
    "Self link https://huggingface.co/OpenVINO/qwen3-ov and datasets https://huggingface.co/datasets/org/data",
    "Docs https://docs.openvino.ai/2025/learn-openvino.html?x=1 and https://github.com/openvinotoolkit/openvino.genai",
    "Paper https://arxiv.org/pdf/2505.09388.pdf, other https://example.com/page, http://docs.openvino.ai/insecure",
  ].join("\n");
  assert.deepEqual(extractSourceLinks(readme, "OpenVINO/qwen3-ov"), {
    models: ["Qwen/Qwen3-8B"],
    docs: [
      "https://docs.openvino.ai/2025/learn-openvino.html",
      "https://raw.githubusercontent.com/openvinotoolkit/openvino.genai/HEAD/README.md",
      "https://arxiv.org/abs/2505.09388",
    ],
  });
});

test("summarizes metadata without noisy tags", () => {
  assert.deepEqual(metadataSummary({
    pipeline_tag: "text-generation",
    library_name: "openvino",
    tags: ["openvino", "region:us", "license:apache-2.0", "base_model:Qwen/Qwen3-8B", "qwen3"],
    cardData: { base_model: ["Qwen/Qwen3-8B"], base_model_relation: "quantized", license: "apache-2.0" },
  }), {
    pipeline_tag: "text-generation",
    library_name: "openvino",
    base_model: ["Qwen/Qwen3-8B"],
    base_model_relation: "quantized",
    license: "apache-2.0",
    summary: undefined,
    tags: ["openvino", "qwen3"],
  });
});

test("wraps each source in a named block and names the base model", () => {
  const prompt = buildUserPrompt("org/model", ["Base/model"], [{ name: "Base model card Base/model", text: "Body" }]);
  assert.match(prompt, /\nModel: org\/model\nBase model: Base\/model\n/);
  assert.match(prompt, /<source name="Base model card Base\/model">\nBody\n<\/source>/);
  assert.match(buildUserPrompt("org/model", [], []), /Base model: not identified/);
});

test("resolves the base model from metadata first", () => {
  const readme = "- **Original model:** [Other](https://huggingface.co/Other/model)";
  assert.deepEqual(resolveBaseModel({ cardData: { base_model: ["Qwen/Qwen3.8-27B"] } }, readme, "OpenVINO/q"), {
    models: ["Qwen/Qwen3.8-27B"],
    docs: [],
  });
  assert.deepEqual(resolveBaseModel({ cardData: { base_model: "Qwen/Qwen3-8B" } }, "", "OpenVINO/q").models, ["Qwen/Qwen3-8B"]);
});

test("falls back to the README's original-model line, then any linked model", () => {
  const readme = [
    "- Model creator: [Qwen](https://huggingface.co/Qwen)",
    "See also https://huggingface.co/Unrelated/model",
    "- **Original model:** [Qwen/Qwen3-8B](https://huggingface.co/Qwen/Qwen3-8B)",
  ].join("\n");
  assert.deepEqual(resolveBaseModel({}, readme, "OpenVINO/q").models, ["Qwen/Qwen3-8B"]);
  assert.deepEqual(resolveBaseModel({}, "Based on https://huggingface.co/Org/base.", "OpenVINO/q").models, ["Org/base"]);
});

test("returns a non-Hugging Face original model link as documentation", () => {
  const readme = "- Original model: [mobilenet_v3_small](https://docs.pytorch.org/vision/main/models/generated/torchvision.models.mobilenet_v3_small.html#anchor)";
  assert.deepEqual(resolveBaseModel({ cardData: {} }, readme, "OpenVINO/mobilenet_v3_small-int8-ov"), {
    models: [],
    docs: ["https://docs.pytorch.org/vision/main/models/generated/torchvision.models.mobilenet_v3_small.html"],
  });
});

test("sorts entries by model ID", () => {
  assert.deepEqual(Object.keys(sortEntries({ "b/m": {}, "a/m": {} })), ["a/m", "b/m"]);
});

test("formats a PR report with escaped table cells and failures", () => {
  const report = formatReport(
    [{ id: "org/m", entry: { description: "Uses a | b.", highlight: "Fast." } }],
    ["org/bad"],
  );
  assert.match(report, /^Drafted descriptions and highlights for 1 model\(s\)/);
  assert.match(report, /\| \[org\/m\]\(https:\/\/huggingface\.co\/org\/m\) \| Uses a \\\| b\. \| Fast\. \|/);
  assert.match(report, /Could not draft: `org\/bad`/);
  const highlightOnly = formatReport([{ id: "org/m", entry: { highlight: "Uses a | b." } }], []);
  assert.match(highlightOnly, /^Drafted highlights for 1 model\(s\)/);
  assert.match(highlightOnly, /\| Model \| Highlight \|\n\| --- \| --- \|\n\| \[org\/m\]\(https:\/\/huggingface\.co\/org\/m\) \| Uses a \\\| b\. \|/);
});

test("committed descriptions are valid and sorted", {
  skip: descriptions === undefined && "model catalog data is not present",
}, () => {
  const maxSentences = Number(process.env.DESCRIBE_MAX_SENTENCES) || DEFAULT_DESCRIPTION_SENTENCES;
  assert.deepEqual(Object.keys(descriptions), Object.keys(sortEntries(descriptions)));
  for (const [id, entry] of Object.entries(descriptions)) {
    assert.match(id, /^[\w.-]+\/[\w.-]+$/);
    assert.ok(["highlight", "description,highlight"].includes(Object.keys(entry).sort().join(",")), id);
    assert.deepEqual(validateEntry(entry, maxSentences), [], id);
  }
});

test("drafts new highlights without overwriting existing entries", async () => {
  const directory = await mkdtemp(join(tmpdir(), "model-highlights-"));
  const file = join(directory, "highlights.json");
  const report = join(directory, "report.md");
  const keys = ["OLLAMA_HOST", "OLLAMA_MODEL", "OLLAMA_NUM_THREADS", "OLLAMA_SOURCE_MAX_CHARS", "LLM_PROVIDER", "DESCRIBE_LIMIT", "DESCRIBE_MODELS", "DESCRIPTIONS_FILE", "DESCRIBE_REPORT", "DESCRIBE_INCLUDE_DESCRIPTION"];
  const previous = Object.fromEntries(keys.map((key) => [key, process.env[key]]));
  const previousFetch = globalThis.fetch;
  let answer = {highlight: "Classifies images into categories for applications such as organizing visual content."};
  const server = createServer(async (request, response) => {
    let body = "";
    for await (const chunk of request) body += chunk;
    const payload = JSON.parse(body);
    assert.equal(payload.model, "test-model");
    assert.equal(payload.options.num_thread, 2);
    assert.equal(payload.options.num_predict, 256);
    response.setHeader("content-type", "application/json");
    response.end(JSON.stringify({message: {content: JSON.stringify(answer)}}));
  });
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  const existing = { highlight: TAGLINE };
  await writeFile(file, JSON.stringify({"org/existing": existing}));
  Object.assign(process.env, {
    OLLAMA_HOST: `http://127.0.0.1:${server.address().port}`, OLLAMA_MODEL: "test-model", OLLAMA_NUM_THREADS: "2", OLLAMA_SOURCE_MAX_CHARS: "1200", LLM_PROVIDER: "ollama", DESCRIBE_LIMIT: "5",
    DESCRIBE_MODELS: "org/existing,org/new", DESCRIPTIONS_FILE: file, DESCRIBE_REPORT: report, DESCRIBE_INCLUDE_DESCRIPTION: "false",
  });
  globalThis.fetch = async (url, options) => {
    if (url.includes("/api/models/")) return Response.json({cardData: {}});
    if (url.includes("/resolve/main/README.md")) return new Response("# Model\nClassifies images into categories.");
    throw new Error(`Unexpected URL: ${url}`);
  };
  try {
    await main();
    const entries = JSON.parse(await readFile(file, "utf8"));
    assert.deepEqual(entries["org/existing"], existing);
    assert.equal(entries["org/new"].highlight, "Classifies images into categories for applications such as organizing visual content.");
    assert.match(await readFile(report, "utf8"), /org\/new/);
    process.env.DESCRIBE_MODELS = "org/existing";
    await main();
    answer = {highlight: null};
    process.env.DESCRIBE_MODELS = "org/no-result";
    await assert.rejects(main(), /No highlights drafted/);
    assert.match(await readFile(report, "utf8"), /Could not draft: `org\/no-result`/);
    assert.deepEqual(JSON.parse(await readFile(file, "utf8")), entries);
    process.env.DESCRIBE_MODELS = "../invalid";
    await assert.rejects(main(), /valid Hugging Face model IDs/);
    process.env.DESCRIBE_MODELS = "org/new";
    process.env.DESCRIBE_LIMIT = "0";
    await assert.rejects(main(), /between 1 and 25/);
    process.env.DESCRIBE_LIMIT = "5";
    process.env.OLLAMA_SOURCE_MAX_CHARS = "Infinity";
    await assert.rejects(main(), /OLLAMA_SOURCE_MAX_CHARS must be a positive integer/);
    process.env.OLLAMA_SOURCE_MAX_CHARS = "1200";
    process.env.OLLAMA_NUM_THREADS = "-1";
    await assert.rejects(main(), /OLLAMA_NUM_THREADS must be a positive integer/);
  } finally {
    await new Promise((resolve, reject) => server.close((error) => error ? reject(error) : resolve()));
    globalThis.fetch = previousFetch;
    for (const key of keys) {
      if (previous[key] === undefined) delete process.env[key]; else process.env[key] = previous[key];
    }
    await rm(directory, {recursive: true, force: true});
  }
});

test("Ollama requests require a host when called directly", async () => {
  const previousHost = process.env.OLLAMA_HOST;
  try {
    delete process.env.OLLAMA_HOST;
    await assert.rejects(chatOllama([], {}), /OLLAMA_HOST must be set/);
    process.env.OLLAMA_HOST = "";
    await assert.rejects(chatOllama([], {}), /OLLAMA_HOST must be set/);
  } finally {
    if (previousHost === undefined) delete process.env.OLLAMA_HOST; else process.env.OLLAMA_HOST = previousHost;
  }
});

test("Ollama requests allow delayed headers and enforce their own timeout", async () => {
  const previousHost = process.env.OLLAMA_HOST;
  const server = createServer((request, response) => {
    request.resume();
    setTimeout(() => response.end(JSON.stringify({message: {content: "response"}})), 50);
  });
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  process.env.OLLAMA_HOST = `http://127.0.0.1:${server.address().port}`;
  try {
    assert.equal(await chatOllama([], {}, {timeoutMs: 1000}), "response");
    await assert.rejects(chatOllama([], {}, {timeoutMs: 10}), /Ollama request timed out after 10 ms/);
  } finally {
    await new Promise((resolve, reject) => server.close((error) => error ? reject(error) : resolve()));
    if (previousHost === undefined) delete process.env.OLLAMA_HOST; else process.env.OLLAMA_HOST = previousHost;
  }
});

test("Ollama requests report HTTP errors", async () => {
  const previousHost = process.env.OLLAMA_HOST;
  const server = createServer((request, response) => {
    request.resume();
    response.writeHead(503);
    response.end("model unavailable");
  });
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  process.env.OLLAMA_HOST = `http://127.0.0.1:${server.address().port}`;
  try {
    await assert.rejects(chatOllama([], {}), /Ollama request failed: 503 model unavailable/);
  } finally {
    await new Promise((resolve, reject) => server.close((error) => error ? reject(error) : resolve()));
    if (previousHost === undefined) delete process.env.OLLAMA_HOST; else process.env.OLLAMA_HOST = previousHost;
  }
});
