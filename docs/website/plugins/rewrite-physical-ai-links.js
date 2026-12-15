// Remark plugin: point links that cite the upstream Physical AI repositories at
// the corresponding page on this site.
//
// The Physical AI docs under docs/user-guide/physical-ai/ are symlinks into
// physicalai and physical-ai-studio, where links to sibling documents are
// written as absolute GitHub URLs. Those URLs would send readers to GitHub
// instead of the page we publish, so rewrite them to the local route.
//
//   physical-ai-studio/application/docs/<x> -> /development-stack/physical-ai/studio/<x>
//   physical-ai-studio/library/docs/<x>     -> /development-stack/physical-ai/training/<x>
//   physicalai/docs/<x>                     -> /development-stack/physical-ai/runtime/<x>
//   physicalai/plugins/{robots,cameras}/<plugin>/docs/<x>.md -> /development-stack/physical-ai/runtime/<kind>/<plugin>/<x>
//   physicalai/plugins/{robots,cameras}/<x> -> /development-stack/physical-ai/runtime/<kind>/<x>
//
// The same mappings are also generated from docs/website/physical-ai-manifest.json
// for each source's configured repository and ref (which may contain slashes).

const fs = require("node:fs");
const path = require("node:path");

const ROUTE_ROOT = "/development-stack/physical-ai";
const MANIFEST_PATH = path.resolve(__dirname, "..", "physical-ai-manifest.json");

const BASE_RULES = [
  {
    pattern:
      /^https:\/\/github\.com\/open-edge-platform\/physical-ai-studio\/blob\/main\/application\/docs(?:\/(.*))?$/,
    route: () => `${ROUTE_ROOT}/studio`,
    match: (path) => path.endsWith(".md") || path === "" || path.endsWith("/"),
  },
  {
    pattern:
      /^https:\/\/github\.com\/open-edge-platform\/physical-ai-studio\/blob\/main\/library\/docs(?:\/(.*))?$/,
    route: () => `${ROUTE_ROOT}/training`,
    match: (path) => path.endsWith(".md") || path === "" || path.endsWith("/"),
  },
  {
    pattern:
      /^https:\/\/github\.com\/openvinotoolkit\/physicalai\/blob\/main\/docs(?:\/(.*))?$/,
    route: () => `${ROUTE_ROOT}/runtime`,
    match: (path) => path.endsWith(".md") || path === "" || path.endsWith("/"),
  },
  {
    pattern:
      /^https:\/\/github\.com\/openvinotoolkit\/physicalai\/blob\/main\/plugins\/(robots|cameras)\/([^/]+)\/docs\/(.+)$/,
    route: (match) => `${ROUTE_ROOT}/runtime/${match[1]}/${match[2]}`,
    match: (path) => path.endsWith(".md"),
  },
  {
    pattern:
      /^https:\/\/github\.com\/openvinotoolkit\/physicalai\/blob\/main\/plugins\/(robots|cameras)(?:\/(.*))?$/,
    route: (match) => `${ROUTE_ROOT}/runtime/${match[1]}`,
    match: (path) => path.endsWith(".md"),
  },
];

function escapeRegExp(value) {
  return value.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
}

function trimSlashes(value) {
  return value.replace(/^\/+|\/+$/g, "");
}

function manifestRulesFrom(manifest) {
  const rules = [];
  if (!manifest || !Array.isArray(manifest.sources)) return rules;

  for (const source of manifest.sources) {
    if (
      !source ||
      typeof source.repo !== "string" ||
      typeof source.ref !== "string" ||
      !Array.isArray(source.targets)
    ) {
      continue;
    }
    const repoBase = source.repo
      .replace(/\/+$/g, "")
      .replace(/\.git$/g, "")
      .replace(/\/+$/g, "");
    const base = `${escapeRegExp(repoBase)}/blob/${escapeRegExp(trimSlashes(source.ref))}`;

    for (const target of source.targets) {
      if (
        !target ||
        typeof target.from !== "string" ||
        typeof target.to !== "string"
      ) {
        continue;
      }
      const from = escapeRegExp(trimSlashes(target.from));
      const to = trimSlashes(target.to);

      if (target.kind === "plugin-docs") {
        const kinds =
          Array.isArray(target.kinds) && target.kinds.length
            ? target.kinds
            : ["robots", "cameras"];
        const kindPattern = kinds.map(escapeRegExp).join("|");
        const subdir = escapeRegExp(trimSlashes(target.subdir || "docs"));
        rules.push({
          pattern: new RegExp(
            `^${base}/${from}/(${kindPattern})/([^/]+)/${subdir}/(.+)$`,
          ),
          route: (match) => `${ROUTE_ROOT}/${to}/${match[1]}/${match[2]}`,
          match: (filePath) => filePath.endsWith(".md"),
        });
        rules.push({
          pattern: new RegExp(
            `^${base}/${from}/(${kindPattern})(?:/(.*))?$`,
          ),
          route: (match) => `${ROUTE_ROOT}/${to}/${match[1]}`,
          match: (filePath) => filePath.endsWith(".md"),
        });
      } else {
        rules.push({
          pattern: new RegExp(`^${base}/${from}(?:/(.*))?$`),
          route: () => `${ROUTE_ROOT}/${to}`,
          match: (filePath) =>
            filePath.endsWith(".md") || filePath === "" || filePath.endsWith("/"),
        });
      }
    }
  }
  return rules;
}

function loadManifestRules() {
  try {
    const manifest = JSON.parse(fs.readFileSync(MANIFEST_PATH, "utf8"));
    return manifestRulesFrom(manifest);
  } catch {
    return [];
  }
}

const RULES = [...BASE_RULES, ...loadManifestRules()];

// Convert a repository-relative path into a Docusaurus route below `base`:
// drop the Markdown extension and turn index/README files into directory URLs,
// keeping any #anchor.
function toRoute(base, rest) {
  const [filePart, ...anchorParts] = (rest || "").split("#");
  const anchor = anchorParts.length ? `#${anchorParts.join("#")}` : "";

  let routePath = filePart.replace(/(^|\/)(index|README)\.md$/, "$1");
  routePath = routePath.replace(/\.md$/, "");
  if (routePath && !routePath.endsWith("/")) routePath += "/";

  return `${base}/${routePath}${anchor}`;
}

function rewriteUrl(url) {
  if (typeof url !== "string") return url;
  for (const { pattern, route, match: matchesPath } of RULES) {
    const match = pattern.exec(url);
    // The last capture group is always the repository-relative path.
    if (!match) continue;
    const rest = match[match.length - 1] || "";
    const filePart = rest.split("#")[0];
    if (matchesPath(filePart)) return toRoute(route(match), rest);
  }
  return url;
}

// Raw JSX attributes are not processed by Docusaurus's Markdown image
// transform, so turn relative docs/<file> paths into webpack asset imports.
function assetRequireAttributeValue(relativePath) {
  return {
    type: "mdxJsxAttributeValueExpression",
    value: `require(${JSON.stringify(relativePath)}).default`,
    data: {
      estree: {
        type: "Program",
        sourceType: "module",
        comments: [],
        body: [
          {
            type: "ExpressionStatement",
            expression: {
              type: "MemberExpression",
              object: {
                type: "CallExpression",
                callee: { type: "Identifier", name: "require" },
                arguments: [
                  {
                    type: "Literal",
                    value: relativePath,
                    raw: JSON.stringify(relativePath),
                  },
                ],
                optional: false,
              },
              property: { type: "Identifier", name: "default" },
              computed: false,
              optional: false,
            },
          },
        ],
      },
    },
  };
}

function visitLinks(node, pluginBase) {
  if (!node || typeof node !== "object") return;
  if (node.type === "link" && typeof node.url === "string") {
    if (pluginBase && /^docs\/[^/#]+\.md(?:#.*)?$/.test(node.url)) {
      node.url = toRoute(pluginBase, node.url.replace(/^docs\//, ""));
    } else {
      node.url = rewriteUrl(node.url);
    }
  }
  if (node.type === "image" && pluginBase && typeof node.url === "string") {
    const match = /^docs\/([^/#]+)$/.exec(node.url);
    if (match) node.url = `./${match[1]}`;
  }
  if (pluginBase && Array.isArray(node.attributes)) {
    for (const attribute of node.attributes) {
      if (
        !attribute ||
        attribute.type !== "mdxJsxAttribute" ||
        typeof attribute.value !== "string"
      ) {
        continue;
      }
      if (
        attribute.name !== "src" &&
        attribute.name !== "srcset" &&
        attribute.name !== "srcSet"
      ) {
        continue;
      }
      const match = /^docs\/([^/#\s,]+)$/.exec(attribute.value);
      if (!match) continue;
      if (attribute.name !== "src") attribute.name = "srcSet";
      attribute.value = assetRequireAttributeValue(`./${match[1]}`);
    }
  }
  if (Array.isArray(node.children)) {
    for (const child of node.children) visitLinks(child, pluginBase);
  }
}

// Relative docs/<file>.md links inside a plugin README resolve to the flattened
// plugin page under runtime/<kind>/<plugin>/.
function pluginBaseForFile(filePath) {
  if (typeof filePath !== "string") return null;
  const match = filePath
    .replace(/\\/g, "/")
    .match(/\/physical-ai\/runtime\/(robots|cameras)\/([^/]+)\/[^/]+$/);
  return match ? `${ROUTE_ROOT}/runtime/${match[1]}/${match[2]}` : null;
}

module.exports = function rewritePhysicalAiLinks() {
  return (tree, file) => visitLinks(tree, pluginBaseForFile(file?.path));
};
module.exports.rewriteUrl = rewriteUrl;
