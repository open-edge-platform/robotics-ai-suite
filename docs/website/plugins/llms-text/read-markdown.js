// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

const fs = require("node:fs");
const path = require("node:path");
const { stripFrontMatter } = require("../../src/utils/markdown");

const guideRoot = fs.realpathSync(path.resolve(__dirname, "../../../user-guide"));

function readMarkdown(filename, ancestors = []) {
  const resolved = path.resolve(filename);
  const source = fs.realpathSync(filename);
  if (!resolved.startsWith(guideRoot + path.sep) || ancestors.includes(source)) {
    throw new Error(`Invalid Markdown include: ${filename}`);
  }
  const imports = new Map();
  let fence = "";
  const lines = stripFrontMatter(fs.readFileSync(source, "utf8")).split(/\r?\n/);
  return lines.flatMap((line) => {
    const marker = line.match(/^ {0,3}(`{3,}|~{3,})(.*)$/);
    if (marker) {
      if (!fence) fence = marker[1];
      else if (marker[1].startsWith(fence) && !marker[2].trim()) fence = "";
      return [line];
    }
    if (fence) return [line];
    const imported = line.match(/^import\s+(\w+)\s+from\s+(["'])(\.\.?\/[^"']+\.mdx?)\2;?\s*$/);
    if (imported) {
      imports.set(imported[1], path.resolve(path.dirname(resolved), imported[3]));
      return [];
    }
    const tag = line.match(/^\s*<(\w+)\s*\/>\s*$/);
    return tag && imports.has(tag[1])
      ? [readMarkdown(imports.get(tag[1]), [...ancestors, source]).trimEnd()]
      : [line];
  }).join("\n");
}

module.exports = { readMarkdown };