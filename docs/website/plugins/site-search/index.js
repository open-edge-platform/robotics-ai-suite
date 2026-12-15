const fs = require("node:fs");
const path = require("node:path");

const legacyRedirects = require("../legacy-redirects");

// Site-wide search index generator.
//
// Indexes Docusaurus landing pages and all Markdown documentation under
// docs/user-guide/ into a flat JSON index served at `${baseUrl}search-index.json`
// for the navbar SearchBar (src/theme/SearchBar).

const STAGING_DIR = legacyRedirects.COMMON_INCLUDES_STAGING;
const ROUTE_SUBPATH = legacyRedirects.ROUTE_SUBPATH; // "development-stack"
const USER_GUIDE_DIR = path.resolve(__dirname, "..", "..", "..", "user-guide");
const INDEX_FILE = path.join(STAGING_DIR, "search-index.json");

function markdownToText(md) {
  return md
    .replace(/^---[\s\S]*?---\r?\n?/, " ")
    .replace(/^import\s+.*$/gm, " ")
    .replace(/```[\s\S]*?```/g, " ")
    .replace(/\{\/\*[\s\S]*?\*\/\}/g, " ")
    .replace(/<[^>]+>/g, " ")
    .replace(/!\[[^\]]*\]\([^)]*\)/g, " ")
    .replace(/\[([^\]]+)\]\([^)]*\)/g, "$1")
    .replace(/^#{1,6}\s+/gm, " ")
    .replace(/^:::[a-zA-Z0-9_\[\]\s-]*$/gm, " ")
    .replace(/[*_`~|>]/g, " ")
    .replace(/\s+/g, " ")
    .trim();
}

function extractTitleFromMarkdown(md) {
  const m = /^#\s+(.+)$/m.exec(md);
  if (!m) return "";
  return m[1]
    .replace(/\s*\{#[^}]+\}\s*$/, "")
    .replace(/[*_`\\]/g, "")
    .trim();
}

function sectionForRelPath(relPath) {
  if (relPath.startsWith("hardware_blueprints/")) return "Blueprints";
  if (relPath.startsWith("software_references/")) return "Reference Workflows";
  if (relPath.startsWith("platform_foundation/")) return "Getting Started";
  if (relPath.startsWith("components/")) return "Components";
  if (relPath.startsWith("ai_resources/")) return "AI Toolkits";
  if (relPath.startsWith("physical-ai/")) return "Physical AI";
  if (relPath.startsWith("resources/")) return "Resources";
  return "Robotics AI Suite";
}

function walkMarkdown(dir, onFile) {
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    if (entry.name.startsWith("_")) continue;
    // Upstream working notes, not published pages.
    if (entry.name === "feature_plans") continue;
    const full = path.join(dir, entry.name);
    // statSync (not entry.isDirectory/isFile) so symlinked guides are followed;
    // a broken symlink must not abort the whole index.
    let stats;
    try {
      stats = fs.statSync(full);
    } catch {
      continue;
    }
    if (stats.isDirectory()) {
      walkMarkdown(full, onFile);
    } else if (
      stats.isFile() &&
      entry.name.endsWith(".md") &&
      !entry.name.startsWith("fragment_") &&
      full !== path.join(USER_GUIDE_DIR, "README.md")
    ) {
      onFile(full);
    }
  }
}

// Docusaurus-rendered pages are not on disk when this runs, so index them from
// static metadata. Keep the copy keyword-rich so the pages are findable.
function docusaurusEntries(baseUrl) {
  return [
    {
      id: "page-home",
      title: "Robotics AI Suite",
      section: "Home",
      url: baseUrl,
      content:
        "Home. Intel Robotics AI Suite. One x86 box that senses, thinks, " +
        "and moves in real time. Robotics ecosystem, hardware blueprints, " +
        "featured AI models, robot perception, real-time control, edge AI " +
        "systems, OpenVINO, physical AI at the edge.",
    },
    {
      id: "page-models",
      title: "AI Models",
      section: "AI Models",
      url: `${baseUrl}models/`,
      content:
        "AI Models catalog. Build with PyTorch, Physical AI Studio, or your " +
        "tooling of choice, then deploy with OpenVINO across Intel CPUs, " +
        "GPUs, and NPUs. Browse models available on Hugging Face, " +
        "pre-optimized and ready for fine-tuning or edge deployment. " +
        "Vision AI, Gen AI, Physical AI.",
    },
    {
      id: "page-skills",
      title: "AI Skills",
      section: "AI Skills",
      url: `${baseUrl}skills/`,
      content:
        "AI Skills catalog for coding agents and workflows. Robotics AI Suite " +
        "toolkit skills and Intel AI skills for ROS 2, Nav2, wandering, " +
        "Intel Arc XPU, PyTorch, OpenVINO, oneAPI, and performance tuning.",
    },
  ];
}

function buildIndex(baseUrl) {
  const normBase = baseUrl.endsWith("/") ? baseUrl : `${baseUrl}/`;
  const entries = docusaurusEntries(normBase);

  if (fs.existsSync(USER_GUIDE_DIR)) {
    walkMarkdown(USER_GUIDE_DIR, (filePath) => {
      const md = fs.readFileSync(filePath, "utf8");
      const rel = path
        .relative(USER_GUIDE_DIR, filePath)
        .split(path.sep)
        .join("/");
      const routePath = rel
        .replace(/(^|\/)(index|README)\.md$/, "$1")
        .replace(/\.md$/, "");
      const cleanRoute = routePath ? `${routePath.replace(/\/+$/, "")}/` : "";
      const url = `${normBase}${ROUTE_SUBPATH}/${cleanRoute}`;

      const title = extractTitleFromMarkdown(md);
      const content = markdownToText(md).slice(0, 4000);
      if (!title && !content) return;

      entries.push({
        id: `${ROUTE_SUBPATH}/${rel}`,
        title: title || url,
        section: sectionForRelPath(rel),
        url,
        content,
      });
    });
  }

  return entries;
}

function generate(baseUrl) {
  try {
    const entries = buildIndex(baseUrl);
    const json = JSON.stringify(entries);
    // The index lives inside the staged static dir, which the dev server
    // watches. Only write when the content actually changes, otherwise each
    // write would retrigger a reload -> loadContent -> write loop.
    let existing = null;
    try {
      existing = fs.readFileSync(INDEX_FILE, "utf8");
    } catch {
      existing = null;
    }
    if (existing === json) return;
    fs.mkdirSync(STAGING_DIR, { recursive: true });
    fs.writeFileSync(INDEX_FILE, json, "utf8");
    console.log(`[site-search] Wrote ${entries.length} entries to search-index.json`);
  } catch (err) {
    console.warn(`[site-search] Failed to build search index: ${err.message}`);
  }
}

function currentBaseUrl() {
  const raw = process.env.BASE_URL || "/";
  return raw.endsWith("/") ? raw : `${raw}/`;
}

// Generate once at load so the index exists for the first request.
generate(currentBaseUrl());

module.exports = function siteSearchPlugin(context) {
  const baseUrl = (context && context.baseUrl) || currentBaseUrl();
  return {
    name: "site-search",
    // Re-generate on each (re)load so dev-server edits are reflected without restart.
    loadContent() {
      generate(baseUrl);
    },
  };
};
