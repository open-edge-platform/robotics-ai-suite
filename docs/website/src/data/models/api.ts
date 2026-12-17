// Data-access layer for AI Models. Fetches model content at runtime directly
// from a Hugging Face organization (see .designs/hugging-face-model-api.md).
// The `Model` shape is the stable contract the UI renders; only the fetch/parse
// internals here know about Hugging Face.

import { stripFrontMatter } from "@site/src/utils/markdown";
import {
  type BenchmarkEntry,
  type CardData,
  type HfConfig,
  type HfModel,
  type IndexModel,
  type IndexModelDetails,
  type IndexModelDetailsDTO,
  type IndexModelDTO,
  type Model,
  type ModelLinks,
  type RelatedModel,
  getDomainAndModelType,
} from "./utils";

export type {
  BenchmarkEntry,
  BenchmarkMetric,
  Chipset,
  Domain,
  HfConfig,
  Model,
  ModelLinks,
  RelatedModel,
} from "./utils";

const HF = "https://huggingface.co";
const PAGE_SIZE = 24;
const CHIPSET_PREFIX = "chipset:";

const DEFAULT_CATEGORY = "Physical AI";
const DEFAULT_THUMBNAIL = "/img/icon/inference-chip.svg";

function slugOf(id: string): string {
  const parts = id.split("/");
  return parts[parts.length - 1] ?? id;
}

function authHeaders(cfg: HfConfig): HeadersInit | undefined {
  return cfg.token ? { Authorization: `Bearer ${cfg.token}` } : undefined;
}

function resolveUrl(cfg: HfConfig, slug: string, filePath: string): string {
  return `${HF}/${cfg.org}/${slug}/resolve/main/${filePath}`;
}

const MIME_BY_EXT: Record<string, string> = {
  svg: "image/svg+xml",
  png: "image/png",
  jpg: "image/jpeg",
  jpeg: "image/jpeg",
  webp: "image/webp",
  gif: "image/gif",
};

function mimeForPath(filePath: string): string | undefined {
  const ext = filePath.split(".").pop()?.toLowerCase();
  return ext ? MIME_BY_EXT[ext] : undefined;
}

// Turns a repo-relative asset path into a URL usable in an <img src>. Private
// repos require an auth header, which <img> cannot send, so under a token we
// fetch the bytes and hand back an object URL. Public/prod repos use the direct
// URL. Returns undefined when the asset cannot be loaded.
async function resolveAsset(
  cfg: HfConfig,
  slug: string,
  filePath?: string,
): Promise<string | undefined> {
  if (!filePath) {
    return undefined;
  }
  const url = resolveUrl(cfg, slug, filePath);
  if (!cfg.token) {
    return url;
  }
  try {
    const res = await fetch(url, { headers: authHeaders(cfg) });
    if (!res.ok) {
      return undefined;
    }
    // HF's resolve endpoint may serve assets (notably SVG) with a non-image
    // content-type, which makes the resulting object URL unrenderable in an
    // <img>. Re-type the blob from the file extension so the browser treats it
    // as an image.
    const blob = await res.blob();
    const mime = mimeForPath(filePath);
    const typed =
      mime && blob.type !== mime ? blob.slice(0, blob.size, mime) : blob;
    return URL.createObjectURL(typed);
  } catch {
    return undefined;
  }
}

function chipsetsFromTags(tags: string[]): string[] {
  return tags
    .filter((t) => t.startsWith(CHIPSET_PREFIX))
    .map((t) => t.slice(CHIPSET_PREFIX.length));
}

function linksFor(cfg: HfConfig, slug: string, card: CardData): ModelLinks {
  return {
    huggingface: `${HF}/${cfg.org}/${slug}`,
    github: card.code || undefined,
    paper: card.paper || undefined,
  };
}

export const toTitleCase = (value: string): string =>
  value
    .replace(/[_-]+/g, " ")
    .toLowerCase()
    .replace(/\b\w/g, (char) => char.toUpperCase());

export const PIPELINE_LABELS: Record<string, string> = {
  "image-text-to-text": "Vision-Language",
  "text-generation": "Text Generation",
  "image-classification": "Image Classification",
  "automatic-speech-recognition": "Speech Recognition",
  "object-detection": "Object Detection",
  "image-segmentation": "Image Segmentation",
  "text-to-image": "Image Generation",
  "text-to-speech": "Text-to-Speech",
  robotics: "Robotics & VLA",
  "vision-language-action": "Robotics & VLA",
  "feature-extraction": "Feature Extraction",
  "text-ranking": "Text Ranking",
};

export function formatPipelineTag(tag?: string): string {
  if (!tag) return "";
  return PIPELINE_LABELS[tag.toLowerCase()] ?? toTitleCase(tag);
}

export function extractPrecision(
  slug: string,
  tags: string[] = [],
): string | undefined {
  const lower = slug.toLowerCase();
  const allText = `${lower} ${tags.join(" ").toLowerCase()}`;
  if (allText.includes("w8a16")) return "W8A16";
  if (allText.includes("w4a16")) return "W4A16";
  if (allText.includes("int4")) return "INT4";
  if (allText.includes("int8")) return "INT8";
  if (allText.includes("bf16")) return "BF16";
  if (allText.includes("fp16")) return "FP16";
  if (allText.includes("fp32")) return "FP32";
  return undefined;
}

export function getModelCategory(
  pipelineTag?: string,
  tags: string[] = [],
): string {
  const lowerTags = tags.map((t) => t.toLowerCase());

  // Check explicit domain contract tags first
  if (
    lowerTags.includes("physical-ai") ||
    lowerTags.includes("physicalai") ||
    lowerTags.includes("physicalai-train")
  ) {
    return "Physical AI";
  }
  if (lowerTags.includes("vision-ai") || lowerTags.includes("vision")) {
    return "Vision AI";
  }
  if (lowerTags.includes("gen-ai")) {
    return "Gen AI";
  }

  // Fallback to pipeline tag or specific task heuristics
  const lowerTag = pipelineTag?.toLowerCase();
  if (
    lowerTag === "robotics" ||
    lowerTags.includes("robotics") ||
    lowerTags.includes("vision-language-action")
  ) {
    return "Physical AI";
  }
  if (
    lowerTag === "object-detection" ||
    lowerTag === "image-segmentation" ||
    lowerTag === "image-classification" ||
    lowerTags.includes("object-detection") ||
    lowerTags.includes("image-segmentation") ||
    lowerTags.includes("image-classification") ||
    lowerTags.includes("ssd")
  ) {
    return "Vision AI";
  }
  return "Gen AI";
}

export function detectArchitecture(slug: string, tags: string[] = []): string {
  const s = slug.toLowerCase();
  const t = tags.map((x) => x.toLowerCase());

  if (s.includes("yolo") || t.includes("yolo11") || t.includes("yolov8"))
    return "YOLO";
  if (s.includes("qwen") || t.some((x) => x.startsWith("qwen"))) return "QWEN";
  if (s.includes("phi") || t.some((x) => x.startsWith("phi"))) return "PHI";
  if (s.includes("mistral") || t.includes("mistral")) return "MISTRAL";
  if (s.includes("mixtral") || t.includes("mixtral")) return "MIXTRAL";
  if (s.includes("gemma") || t.some((x) => x.startsWith("gemma")))
    return "GEMMA";
  if (s.includes("whisper") || t.includes("whisper")) return "WHISPER";
  if (s.includes("llama") || t.some((x) => x.startsWith("llama")))
    return "LLAMA";
  if (s.includes("bert") || t.includes("bert")) return "BERT";
  if (s.includes("resnet") || t.includes("resnet")) return "RESNET";
  if (s.includes("mobilenet") || t.includes("mobilenet")) return "MOBILENET";
  if (s.includes("maskrcnn") || t.includes("maskrcnn")) return "MASK R-CNN";
  if (s.includes("ssd") || t.includes("ssd")) return "SSD";
  if (s.includes("act") || t.includes("act")) return "ACT";
  if (s.includes("smolvla")) return "SMOLVLA";
  if (s.includes("pi05") || s.includes("pi0")) return "PI0";
  if (s.includes("flux") || t.includes("flux")) return "FLUX";
  if (s.includes("lcm") || s.includes("dreamshaper")) return "LCM";
  if (s.includes("starcoder") || t.includes("starcoder2")) return "STARCODER";
  if (s.includes("codegen") || t.includes("codegen")) return "CODEGEN";
  if (s.includes("dolly")) return "DOLLY";
  if (s.includes("internvl") || t.includes("internvl")) return "INTERNVL";
  if (s.includes("neural-chat")) return "NEURAL-CHAT";
  if (s.includes("tinyllama")) return "TINYLLAMA";
  if (s.includes("rtmdet")) return "RTMDet";
  if (s.includes("vit") || t.includes("vit")) return "ViT";
  if (s.includes("dino")) return "DINO";
  if (s.includes("kokoro")) return "KOKORO";

  const firstPart = slug.split(/[-_.]/)[0].toUpperCase();
  return firstPart.length <= 10 ? firstPart : "OPENVINO";
}

function cleanMarkdown(text: string): string {
  let cleaned = text
    .replace(/\[([^\]]+)\]\([^)]+\)/g, "$1") // extract link text
    .replace(/[*_`]/g, "");                  // remove emphasis and code marks
  let prev: string;
  do {
    prev = cleaned;
    cleaned = cleaned.replace(/<[^>]+>/g, ""); // remove html tags iteratively
  } while (cleaned !== prev);
  return cleaned.replace(/\s+/g, " ").trim();
}

function extractSummary(markdown: string, card?: CardData): string {
  if (card?.description) return cleanMarkdown(card.description);
  if (card?.key_novelty) return cleanMarkdown(card.key_novelty);

  const baseModel = Array.isArray(card?.base_model)
    ? card.base_model[0]
    : card?.base_model;
  const defaultFallback = baseModel
    ? `OpenVINO optimized model based on ${baseModel}.`
    : "";

  if (!markdown) return defaultFallback;
  const body = stripFrontMatter(markdown).trim();

  // 1. Look for ## Description or ### Description section
  const descHeaderMatch = body.match(/^#{1,3}\s+Description\b/im);
  if (descHeaderMatch && descHeaderMatch.index !== undefined) {
    const afterHeader = body.slice(
      descHeaderMatch.index + descHeaderMatch[0].length,
    );
    const nextHeaderMatch = afterHeader.match(/\n#{1,3}\s+/);
    const descSection =
      nextHeaderMatch && nextHeaderMatch.index !== undefined
        ? afterHeader.slice(0, nextHeaderMatch.index)
        : afterHeader;
    const paragraphs = descSection
      .split(/\n\s*\n/)
      .map((p) => p.trim())
      .filter(Boolean);
    for (const p of paragraphs) {
      if (p.startsWith("#") || p.startsWith("!") || p.startsWith("|")) continue;
      const cleaned = cleanMarkdown(p);
      if (cleaned && !cleaned.startsWith("#") && cleaned.length > 10) {
        return cleaned;
      }
    }
  }

  // 2. Look for first non-header, non-list, non-quote paragraph after H1
  const lines = body.split("\n");
  let afterH1 = false;
  const paragraph: string[] = [];
  for (const line of lines) {
    const trimmed = line.trim();
    if (!afterH1) {
      if (trimmed.startsWith("# ")) afterH1 = true;
      continue;
    }
    if (trimmed.startsWith("#")) break;
    if (
      trimmed.startsWith(">") ||
      trimmed.startsWith("*") ||
      trimmed.startsWith("-") ||
      trimmed.startsWith("!") ||
      trimmed.startsWith("|")
    ) {
      continue;
    }
    if (trimmed) {
      paragraph.push(trimmed);
    } else if (paragraph.length > 0) {
      break;
    }
  }
  if (paragraph.length > 0) {
    const cleaned = cleanMarkdown(paragraph.join(" "));
    if (cleaned && cleaned.length > 10) return cleaned;
  }

  return defaultFallback;
}

// Maps a raw Hugging Face model to the UI `Model`. The grid only needs the
// thumbnail; `withDiagrams` additionally resolves the architecture SVGs.
async function mapModel(
  cfg: HfConfig,
  raw: HfModel,
  opts: {
    withDiagrams: boolean;
    description?: string;
    quickStart?: string;
    readme?: string;
  },
): Promise<Model> {
  const slug = slugOf(raw.id);
  const card = raw.cardData ?? {};
  const tags = raw.tags ?? [];

  const [thumbnailAsset, taskImage, overviewSvg, detailedSvg] =
    await Promise.all([
      resolveAsset(cfg, slug, card.thumbnail),
      resolveAsset(cfg, slug, card.task_image),
      opts.withDiagrams
        ? resolveAsset(cfg, slug, card.image_overview)
        : Promise.resolve(undefined),
      opts.withDiagrams
        ? resolveAsset(cfg, slug, card.image_detailed)
        : Promise.resolve(undefined),
    ]);

  const hasCustomImage = Boolean(thumbnailAsset || taskImage || overviewSvg);
  const thumbnail =
    thumbnailAsset ?? taskImage ?? overviewSvg ?? DEFAULT_THUMBNAIL;

  const summary = extractSummary(opts.readme ?? opts.description ?? "", card);
  const precision = extractPrecision(slug, tags);
  const architecture = detectArchitecture(slug, tags);
  const primaryType =
    card.primary_type ??
    (raw.pipeline_tag ? formatPipelineTag(raw.pipeline_tag) : undefined);
  const secondaryTypes = card.secondary_types ?? (precision ? [precision] : []);
  const category = card.category ?? getModelCategory(raw.pipeline_tag, tags);

  return {
    slug,
    name: card.title ?? slug,
    subtitle: card.subtitle,
    category,
    order: typeof card.order === "number" ? card.order : undefined,
    chipsets: chipsetsFromTags(tags),
    primaryType,
    secondaryTypes,
    license: card.license,
    size: card.size,
    releaseDate: card.release_date,
    datasets: card.datasets,
    keyNovelty: card.key_novelty ?? summary,
    description: opts.description || summary,
    quickStart: opts.quickStart ?? "",
    relatedModels: card.related_models ?? [],
    overviewSvg,
    detailedSvg,
    taskImage,
    thumbnail,
    hasDiagrams: Boolean(overviewSvg && detailedSvg),
    links: linksFor(cfg, slug, card),
    modelGalleryId: card.model_gallery_id,
    pipelineTag: raw.pipeline_tag,
    precision,
    tags,
    hasCustomImage,
    architecture,
  };
}

// Extracts the `cursor=...` value from the RFC 5988 Link header's rel="next".
function nextCursorFromLink(link: string | null): string | null {
  if (!link) {
    return null;
  }
  const next = link.split(",").find((part) => /rel="next"/.test(part));
  if (!next) {
    return null;
  }
  const url = next.match(/<([^>]+)>/)?.[1];
  if (!url) {
    return null;
  }
  return new URL(url).searchParams.get("cursor");
}

export type ModelPage = {
  models: Model[];
  nextCursor: string | null;
};

// Fetches one page of grid models. `domainTag` scopes the query to a single
// Hugging Face collection tag (repeated `filter` values AND on the server, so
// only one domain can be pushed down); undefined lists the whole org.
export async function listModelsPage(
  cfg: HfConfig,
  opts: { domainTag?: string; cursor?: string | null } = {},
): Promise<ModelPage> {
  const params = new URLSearchParams({
    author: cfg.org,
    limit: String(PAGE_SIZE),
    full: "true",
    cardData: "true",
  });
  // The catalog marker is always ANDed in so only catalog repos are listed,
  // excluding experimental repos in the same org.
  if (cfg.catalogTag) {
    params.append("filter", cfg.catalogTag);
  }
  if (opts.domainTag) {
    params.append("filter", opts.domainTag);
  }
  if (opts.cursor) {
    params.append("cursor", opts.cursor);
  }

  const res = await fetch(`${HF}/api/models?${params.toString()}`, {
    headers: authHeaders(cfg),
  });
  if (!res.ok) {
    throw new Error(`Failed to list models: ${res.status}`);
  }

  const raw = (await res.json()) as HfModel[];
  const models = await Promise.all(
    raw.map((m) => mapModel(cfg, m, { withDiagrams: false })),
  );

  return {
    models,
    nextCursor: nextCursorFromLink(res.headers.get("link")),
  };
}

export async function getBenchmarks(): Promise<BenchmarkEntry[]> {
  const res = await fetch("/benchmarks/benchmarks.json");
  if (!res.ok) {
    throw new Error(
      `Failed to fetch benchmarks: ${res.status} ${res.statusText}`,
    );
  }
  return res.json() as Promise<BenchmarkEntry[]>;
}

const HF_INDEX = "/hf-index";

export const getLatestSnapshot = async () => {
  const res = await fetch(`${HF_INDEX}/latest.json`);
  if (!res.ok) {
    throw new Error(
      `Failed to fetch latest snapshot: ${res.status} ${res.statusText}`,
    );
  }
  return res.json() as Promise<{ snapshot: string }>;
};

export const getIndexedModels = async (snapshot: string) => {
  const res = await fetch(
    `${HF_INDEX}/${encodeURIComponent(snapshot)}/index.json`,
  );
  if (!res.ok) {
    throw new Error(
      `Failed to fetch index models for snapshot ${snapshot}: ${res.status} ${res.statusText}`,
    );
  }
  const rawData: IndexModelDTO[] = await res.json();
  return rawData.map((dto): IndexModel => {
    const { domain, domains, modelType, modelTypes, queryDomain, queryDomains } = getDomainAndModelType(dto);

    return {
      id: dto.id,
      summary: dto.summary,
      domain,
      domains,
      modelType,
      modelTypes,
      queryDomain,
      queryDomains,
      likes: dto.likes,
      license: dto.license,
      category: dto.category,
      baseModel: dto.base_model,
      pipelineTag: dto.pipeline_tag,
      libraryName: dto.library_name,
      huggingfaceUrl: dto.huggingface_url,
    };
  });
};

export async function getIndexedModel(
  id: string,
  snapshot: string,
): Promise<IndexModelDetails> {
  const modelPath = id.split("/").map(encodeURIComponent).join("/");
  const readmeResponse = await fetch(
    `${HF_INDEX}/${encodeURIComponent(snapshot)}/models/${modelPath}/model-card.json`,
  );

  if (!readmeResponse.ok) {
    throw new Error(
      `Failed to fetch model ${id}: ${readmeResponse.status} ${readmeResponse.statusText}`,
    );
  }

  const body = (await readmeResponse.json()) as IndexModelDetailsDTO;

  return {
    id: body?.header.id ?? "",
    likes: body?.header.likes ?? 0,
    payload: body?.payload ?? "",
    license: body?.header.license ?? "",
    category: body?.header.category ?? [],
    baseModel: body?.header.base_model ?? [],
    collection: body?.header.collection ?? [],
    pipelineTag: body?.header.pipeline_tag ?? "",
    licenseLink: body?.header.license_link ?? "",
    huggingfaceUrl: body?.header.huggingface_url ?? "",
    modelGalleryId: body?.header.model_gallery_id ?? "",
  };
}
