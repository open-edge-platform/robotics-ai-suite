#!/usr/bin/env node
// Generate the Physical AI documentation tree under docs/user-guide/physical-ai
// according to docs/website/physical-ai-manifest.json.
//
// By default (auto mode) each source uses its local checkout if one can be
// resolved (--local-path > $<localEnv> > manifest localPath), materializing the
// target tree with symlinks. If the local checkout is absent, the source is
// fetched from its remote repository/ref into the cache directory and copied.
//
// Modes:
//   (default)   auto: local checkout if present, otherwise remote fetch + copy
//   --local     require local checkouts (fail if missing)
//   --ci/--remote  ignore local checkouts and always fetch remote + copy
//
// Materialization can be forced with --symlink or --copy.

const fs = require("node:fs");
const path = require("node:path");
const { spawnSync } = require("node:child_process");

const WEBSITE_DIR = path.resolve(__dirname, "..");
const REPO_ROOT = path.resolve(WEBSITE_DIR, "..", "..");
const DEFAULT_MANIFEST = path.join(WEBSITE_DIR, "physical-ai-manifest.json");
const TARGET_ROOT = path.resolve(REPO_ROOT, "docs", "user-guide", "physical-ai");
const DEFAULT_CACHE_DIR = path.join(WEBSITE_DIR, ".cache", "physical-ai-docs");

const DEFAULT_PLUGIN_KINDS = ["robots", "cameras"];
const DEFAULT_PLUGIN_FILES = ["README.md", "TROUBLESHOOTING.md"];
const DEFAULT_PLUGIN_SUBDIR = "docs";

let linkCount = 0;
let copyCount = 0;

function log(message) {
  console.log(`[sync-physical-ai-docs] ${message}`);
}

function exists(target) {
  try {
    fs.lstatSync(target);
    return true;
  } catch {
    return false;
  }
}

function isDirectory(target) {
  try {
    return fs.statSync(target).isDirectory();
  } catch {
    return false;
  }
}

// Remove whatever currently sits at `target` without following symlinks, so a
// stale link can never delete content in the source repository.
function removePath(target) {
  let stats;
  try {
    stats = fs.lstatSync(target);
  } catch {
    return;
  }
  if (stats.isSymbolicLink() || stats.isFile()) {
    fs.unlinkSync(target);
  } else {
    fs.rmSync(target, { recursive: true, force: true });
  }
}

function validateRelativePath(value, label) {
  if (typeof value !== "string" || value.length === 0) {
    throw new Error(`${label} must be a non-empty string`);
  }
  if (path.isAbsolute(value)) {
    throw new Error(`${label} must be a relative path: ${value}`);
  }
  const normalized = path.posix.normalize(value.replace(/\\/g, "/"));
  if (
    normalized === "." ||
    normalized === ".." ||
    normalized.startsWith("../") ||
    normalized.includes("/../")
  ) {
    throw new Error(`${label} must stay within its root: ${value}`);
  }
  return normalized;
}

function validateManifest(data, manifestPath) {
  if (!data || typeof data !== "object" || !Array.isArray(data.sources)) {
    throw new Error(`${manifestPath}: expected an object with a "sources" array`);
  }
  if (data.sources.length === 0) {
    throw new Error(`${manifestPath}: "sources" must not be empty`);
  }

  const seenIds = new Set();
  for (const source of data.sources) {
    if (!source || typeof source !== "object") {
      throw new Error(`${manifestPath}: each source must be an object`);
    }
    if (typeof source.id !== "string" || source.id.length === 0) {
      throw new Error(`${manifestPath}: source id must be a non-empty string`);
    }
    if (seenIds.has(source.id)) {
      throw new Error(`${manifestPath}: duplicate source id "${source.id}"`);
    }
    seenIds.add(source.id);
    if (typeof source.repo !== "string" || source.repo.length === 0) {
      throw new Error(`${manifestPath}: source "${source.id}" needs a repo`);
    }
    if (typeof source.ref !== "string" || source.ref.length === 0) {
      throw new Error(`${manifestPath}: source "${source.id}" needs a ref`);
    }
    if (
      source.localPath !== undefined &&
      (typeof source.localPath !== "string" || source.localPath.length === 0)
    ) {
      throw new Error(`${manifestPath}: source "${source.id}" localPath must be a string`);
    }
    if (
      source.localEnv !== undefined &&
      (typeof source.localEnv !== "string" || source.localEnv.length === 0)
    ) {
      throw new Error(`${manifestPath}: source "${source.id}" localEnv must be a string`);
    }
    if (!Array.isArray(source.targets) || source.targets.length === 0) {
      throw new Error(`${manifestPath}: source "${source.id}" needs at least one target`);
    }
    for (const target of source.targets) {
      if (!target || typeof target !== "object") {
        throw new Error(`${manifestPath}: source "${source.id}" target must be an object`);
      }
      validateRelativePath(target.from, `source "${source.id}" target.from`);
      validateRelativePath(target.to, `source "${source.id}" target.to`);
      if (target.required !== undefined && typeof target.required !== "boolean") {
        throw new Error(
          `${manifestPath}: source "${source.id}" target.required must be a boolean`,
        );
      }
      if (target.kind !== undefined) {
        if (target.kind !== "plugin-docs") {
          throw new Error(
            `${manifestPath}: source "${source.id}" has unknown target kind "${target.kind}"`,
          );
        }
        for (const field of ["kinds", "files"]) {
          if (target[field] !== undefined) {
            if (
              !Array.isArray(target[field]) ||
              target[field].some((value) => typeof value !== "string" || value.length === 0)
            ) {
              throw new Error(
                `${manifestPath}: source "${source.id}" target.${field} must be an array of strings`,
              );
            }
          }
        }
        if (target.subdir !== undefined) {
          validateRelativePath(target.subdir, `source "${source.id}" target.subdir`);
        }
      }
    }
  }
}

function loadManifest(manifestPath) {
  let raw;
  try {
    raw = fs.readFileSync(manifestPath, "utf8");
  } catch (error) {
    throw new Error(`Cannot read manifest ${manifestPath}: ${error.message}`);
  }
  let data;
  try {
    data = JSON.parse(raw);
  } catch (error) {
    throw new Error(`Invalid JSON in manifest ${manifestPath}: ${error.message}`);
  }
  validateManifest(data, manifestPath);
  return data;
}

function expandArgs(argv) {
  const expanded = [];
  for (const arg of argv) {
    if (arg.startsWith("--") && arg.includes("=")) {
      const index = arg.indexOf("=");
      expanded.push(arg.slice(0, index), arg.slice(index + 1));
    } else {
      expanded.push(arg);
    }
  }
  return expanded;
}

function parseArgs(argv) {
  const opts = {
    manifest: DEFAULT_MANIFEST,
    mode: "auto",
    modeFlagSet: false,
    materialization: null,
    materializationFlagSet: false,
    cacheDir: DEFAULT_CACHE_DIR,
    sourceIds: [],
    localPaths: new Map(),
    help: false,
  };

  const args = expandArgs(argv);
  const takeValue = (flag, index) => {
    if (index + 1 >= args.length) {
      throw new Error(`${flag} requires a value`);
    }
    return args[index + 1];
  };

  for (let i = 0; i < args.length; i += 1) {
    const arg = args[i];
    if (arg === "--local") {
      if (opts.modeFlagSet && opts.mode !== "local") {
        throw new Error("--local cannot be combined with --ci/--remote");
      }
      opts.mode = "local";
      opts.modeFlagSet = true;
    } else if (arg === "--ci" || arg === "--remote") {
      if (opts.modeFlagSet && opts.mode !== "remote") {
        throw new Error("--local cannot be combined with --ci/--remote");
      }
      opts.mode = "remote";
      opts.modeFlagSet = true;
    } else if (arg === "--symlink") {
      if (opts.materializationFlagSet && opts.materialization !== "symlink") {
        throw new Error("--symlink cannot be combined with --copy");
      }
      opts.materialization = "symlink";
      opts.materializationFlagSet = true;
    } else if (arg === "--copy") {
      if (opts.materializationFlagSet && opts.materialization !== "copy") {
        throw new Error("--symlink cannot be combined with --copy");
      }
      opts.materialization = "copy";
      opts.materializationFlagSet = true;
    } else if (arg === "--manifest") {
      opts.manifest = path.resolve(takeValue(arg, i));
      i += 1;
    } else if (arg === "--cache-dir") {
      opts.cacheDir = path.resolve(takeValue(arg, i));
      i += 1;
    } else if (arg === "--source") {
      opts.sourceIds.push(takeValue(arg, i));
      i += 1;
    } else if (arg === "--local-path") {
      const value = takeValue(arg, i);
      i += 1;
      const eq = value.indexOf("=");
      if (eq <= 0 || eq === value.length - 1) {
        throw new Error(`--local-path expects <id>=<path>, got: ${value}`);
      }
      opts.localPaths.set(value.slice(0, eq), path.resolve(value.slice(eq + 1)));
    } else if (arg === "--help" || arg === "-h") {
      opts.help = true;
    } else {
      throw new Error(`Unknown argument: ${arg}`);
    }
  }
  return opts;
}

function resolveLocalPath(source, opts) {
  if (opts.localPaths.has(source.id)) {
    return { path: opts.localPaths.get(source.id), origin: "--local-path" };
  }
  if (source.localEnv && process.env[source.localEnv]) {
    return {
      path: path.resolve(process.env[source.localEnv]),
      origin: `$${source.localEnv}`,
    };
  }
  if (source.localPath) {
    return {
      path: path.resolve(REPO_ROOT, source.localPath),
      origin: `manifest localPath (${source.localPath})`,
    };
  }
  return { path: null, origin: null };
}

function runGit(cwd, args) {
  const result = spawnSync("git", args, { cwd, encoding: "utf8" });
  if (result.error) {
    throw new Error(`git ${args.join(" ")} failed: ${result.error.message}`);
  }
  if (result.status !== 0) {
    const detail = (result.stderr || result.stdout || "").trim();
    throw new Error(`git ${args.join(" ")} failed${detail ? `: ${detail}` : ""}`);
  }
  return (result.stdout || "").trim();
}

function fetchSource(source, cacheDir) {
  const dest = path.join(cacheDir, source.id);
  removePath(dest);
  fs.mkdirSync(dest, { recursive: true });

  runGit(dest, ["init", "-q"]);
  runGit(dest, ["remote", "add", "origin", source.repo]);
  runGit(dest, [
    "fetch",
    "--depth",
    "1",
    "--filter=blob:none",
    "origin",
    source.ref,
  ]);
  const sparsePaths = [
    ...new Set(source.targets.map((target) => target.from.replace(/\\/g, "/"))),
  ];
  runGit(dest, ["sparse-checkout", "init", "--no-cone"]);
  runGit(dest, ["sparse-checkout", "set", ...sparsePaths]);
  runGit(dest, ["checkout", "-q", "--detach", "FETCH_HEAD"]);

  const sha = runGit(dest, ["rev-parse", "--short", "HEAD"]);
  log(`Fetched ${source.id}: ${source.repo}@${source.ref} (${sha})`);
  return dest;
}

function targetPath(to) {
  const resolved = path.resolve(TARGET_ROOT, to);
  if (resolved === TARGET_ROOT || !resolved.startsWith(TARGET_ROOT + path.sep)) {
    throw new Error(`Target path escapes ${TARGET_ROOT}: ${to}`);
  }
  return resolved;
}

function materializeEntry(source, target, mode, { optional = false } = {}) {
  if (!exists(source)) {
    if (optional) return false;
    throw new Error(`Missing source: ${source}`);
  }
  fs.mkdirSync(path.dirname(target), { recursive: true });
  removePath(target);
  if (mode === "symlink") {
    let type = "dir";
    try {
      type = fs.statSync(source).isDirectory() ? "dir" : "file";
    } catch {
      // Use the default link type if the source cannot be stat'ed.
    }
    fs.symlinkSync(source, target, type);
    linkCount += 1;
  } else {
    fs.cpSync(source, target, { recursive: true });
    copyCount += 1;
  }
  return true;
}

function materializeNormalTarget(descriptor, targetDir, { direct }) {
  const { target, sourceInfo } = descriptor;
  const sourceDir = path.join(sourceInfo.root, target.from);
  if (!exists(sourceDir)) {
    if (target.required !== false) {
      throw new Error(`Missing source: ${sourceDir}`);
    }
    log(`Skipping ${target.from} -> ${target.to}: ${sourceDir} does not exist`);
    return;
  }

  if (direct && sourceInfo.mode === "symlink") {
    materializeEntry(sourceDir, targetDir, "symlink");
    return;
  }
  if (direct) {
    materializeEntry(sourceDir, targetDir, "copy");
    return;
  }

  for (const entry of fs.readdirSync(sourceDir)) {
    materializeEntry(
      path.join(sourceDir, entry),
      path.join(targetDir, entry),
      sourceInfo.mode,
    );
  }
}

function materializePluginKind(descriptor, targetBaseDir, kind) {
  const { target, sourceInfo } = descriptor;
  const sourceKindDir = path.join(sourceInfo.root, target.from, kind);
  const targetKindDir = path.join(targetBaseDir, kind);
  if (!exists(sourceKindDir)) {
    log(`Skipping ${target.from}/${kind}: ${sourceKindDir} does not exist`);
    return;
  }

  fs.mkdirSync(targetKindDir, { recursive: true });
  materializeEntry(
    path.join(sourceKindDir, "README.md"),
    path.join(targetKindDir, "README.md"),
    sourceInfo.mode,
    { optional: true },
  );

  const files =
    Array.isArray(target.files) && target.files.length
      ? target.files
      : DEFAULT_PLUGIN_FILES;
  const subdir = target.subdir || DEFAULT_PLUGIN_SUBDIR;

  for (const entry of fs.readdirSync(sourceKindDir, { withFileTypes: true })) {
    if (!entry.isDirectory()) continue;
    const pluginDir = path.join(sourceKindDir, entry.name);
    const targetPluginDir = path.join(targetKindDir, entry.name);

    const linked = files.filter((name) =>
      materializeEntry(
        path.join(pluginDir, name),
        path.join(targetPluginDir, name),
        sourceInfo.mode,
        { optional: true },
      ),
    );
    const docsDir = path.join(pluginDir, subdir);
    if (isDirectory(docsDir)) {
      for (const doc of fs.readdirSync(docsDir, { withFileTypes: true })) {
        if (!doc.isFile()) continue;
        if (
          materializeEntry(
            path.join(docsDir, doc.name),
            path.join(targetPluginDir, doc.name),
            sourceInfo.mode,
            { optional: true },
          )
        ) {
          linked.push(doc.name);
        }
      }
    }
    if (linked.length === 0) {
      removePath(targetPluginDir);
      log(`Skipping ${target.from}/${kind}/${entry.name}: no docs to publish`);
    }
  }
}

function materializePluginDocs(descriptor, targetBaseDir) {
  const { target, sourceInfo } = descriptor;
  const sourceBase = path.join(sourceInfo.root, target.from);
  if (!exists(sourceBase)) {
    if (target.required !== false) {
      throw new Error(`Missing source: ${sourceBase}`);
    }
    log(`Skipping ${target.from} -> ${target.to}: ${sourceBase} does not exist`);
    return;
  }
  const kinds =
    Array.isArray(target.kinds) && target.kinds.length
      ? target.kinds
      : DEFAULT_PLUGIN_KINDS;
  for (const kind of kinds) {
    materializePluginKind(descriptor, targetBaseDir, kind);
  }
}

function main() {
  const opts = parseArgs(process.argv.slice(2));
  if (opts.help) {
    console.log(
      [
        "Usage: sync-physical-ai-docs.js [options]",
        "",
        "Options:",
        "  --manifest <path>        Manifest file (default: docs/website/physical-ai-manifest.json)",
        "  --local                  Require local checkouts (fail if missing)",
        "  --ci, --remote           Always fetch remotes into cache and copy",
        "  --symlink, --copy        Override materialization mode",
        "  --cache-dir <dir>        Cache directory (default: docs/website/.cache/physical-ai-docs)",
        "  --source <id>            Sync only the given source (repeatable)",
        "  --local-path <id>=<path> Override a source's local checkout path (repeatable)",
      ].join("\n"),
    );
    return;
  }

  if (!isDirectory(TARGET_ROOT)) {
    throw new Error(`Missing target root: ${TARGET_ROOT}`);
  }

  const manifest = loadManifest(opts.manifest);
  const manifestIds = new Set(manifest.sources.map((source) => source.id));
  for (const id of opts.localPaths.keys()) {
    if (!manifestIds.has(id)) {
      throw new Error(`--local-path refers to unknown source "${id}"`);
    }
  }
  for (const id of opts.sourceIds) {
    if (!manifestIds.has(id)) {
      throw new Error(`--source refers to unknown source "${id}"`);
    }
  }

  const selectedSources = manifest.sources.filter(
    (source) => opts.sourceIds.length === 0 || opts.sourceIds.includes(source.id),
  );

  const sourceInfos = selectedSources.map((source) => {
    const local = resolveLocalPath(source, opts);
    if (opts.mode === "remote") {
      const root = fetchSource(source, opts.cacheDir);
      return {
        source,
        root,
        mode: opts.materialization || "copy",
      };
    }

    if (local.path && isDirectory(local.path)) {
      log(`Using local checkout for ${source.id} (${local.origin}): ${local.path}`);
      return {
        source,
        root: local.path,
        mode: opts.materialization || "symlink",
      };
    }

    if (opts.mode === "local") {
      const detail = local.path
        ? `${local.path} (from ${local.origin}) does not exist`
        : "no local path is configured";
      const envHint = source.localEnv ? `, set ${source.localEnv}` : "";
      throw new Error(
        `Missing local checkout for source "${source.id}": ${detail}. Pass --local-path ${source.id}=<path>${envHint}, or omit --local to fetch from ${source.repo}@${source.ref}.`,
      );
    }

    const root = fetchSource(source, opts.cacheDir);
    return {
      source,
      root,
      mode: opts.materialization || "copy",
    };
  });

  const targetsByTo = new Map();
  for (const sourceInfo of sourceInfos) {
    for (const target of sourceInfo.source.targets) {
      if (!targetsByTo.has(target.to)) targetsByTo.set(target.to, []);
      targetsByTo.get(target.to).push({ target, sourceInfo });
    }
  }

  // Preflight required sources before removing any generated targets.
  for (const descriptors of targetsByTo.values()) {
    for (const { target, sourceInfo } of descriptors) {
      if (target.required === false) continue;
      const sourcePath = path.join(sourceInfo.root, target.from);
      if (!exists(sourcePath)) {
        throw new Error(`Missing source: ${sourcePath}`);
      }
    }
  }

  for (const to of targetsByTo.keys()) {
    removePath(targetPath(to));
  }

  for (const [to, descriptors] of targetsByTo) {
    const destDir = targetPath(to);
    const singleNormalTarget =
      descriptors.length === 1 && descriptors[0].target.kind !== "plugin-docs";

    if (singleNormalTarget) {
      materializeNormalTarget(descriptors[0], destDir, { direct: true });
      continue;
    }

    fs.mkdirSync(destDir, { recursive: true });
    for (const descriptor of descriptors) {
      if (descriptor.target.kind === "plugin-docs") {
        materializePluginDocs(descriptor, destDir);
      } else {
        materializeNormalTarget(descriptor, destDir, { direct: false });
      }
    }
  }

  log(
    `Synced ${sourceInfos.length} source(s): created ${linkCount} symlinks and copied ${copyCount} entries under ${TARGET_ROOT}`,
  );
}

try {
  main();
} catch (error) {
  console.error(`[sync-physical-ai-docs] ${error.message}`);
  process.exit(1);
}
