// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

const fs = require("node:fs");
const path = require("node:path");

const ROUTE_SUBPATH = "development-stack";
const COMMON_INCLUDES_STAGING = path.resolve(__dirname, "..", ".common-includes-static");

function stageCommonIncludes() {
  const dest = path.join(COMMON_INCLUDES_STAGING, "common-includes");
  fs.rmSync(dest, { recursive: true, force: true });
  fs.mkdirSync(dest, { recursive: true });
  fs.cpSync(path.resolve(__dirname, "..", "..", "common-includes"), dest, {
    recursive: true,
  });
}

function makeRedirectHtml(target, baseUrl) {
  return `<!DOCTYPE html>
<html>
  <head>
    <meta charset="utf-8">
    <meta http-equiv="refresh" content="0; url=${target}">
    <script src="${baseUrl}common-includes/head-bootstrap.v1.js"></script>
    <script>window.location.replace('${target}');</script>
  </head>
  <body>
    <p>Redirecting to <a href="${target}">Development Stack</a>...</p>
    <p><a href="https://www.intel.com/content/www/us/en/privacy/intel-cookie-notice.html">Cookies</a> | <a href="https://www.intel.com/content/www/us/en/privacy/intel-privacy-notice.html">Privacy</a></p>
  </body>
</html>`;
}

stageCommonIncludes();

module.exports = function legacyRedirectsPlugin() {
  return {
    name: "legacy-redirects",
    loadContent() {
      stageCommonIncludes();
    },
    postBuild({ outDir, siteConfig }) {
      const baseUrl = siteConfig.baseUrl.endsWith("/")
        ? siteConfig.baseUrl
        : `${siteConfig.baseUrl}/`;
      const dest = path.join(outDir, ROUTE_SUBPATH);
      if (!fs.existsSync(dest)) return;

      const canonicalHomeUrl = `${baseUrl}${ROUTE_SUBPATH}/ai-suite-robotics/`;

      // Root /development-stack/ -> /development-stack/ai-suite-robotics/
      if (!fs.existsSync(path.join(dest, "index.html"))) {
        fs.writeFileSync(
          path.join(dest, "index.html"),
          makeRedirectHtml(canonicalHomeUrl, baseUrl),
        );
      }

      // Legacy ai-suite-robotics.html
      fs.writeFileSync(
        path.join(dest, "ai-suite-robotics.html"),
        makeRedirectHtml(canonicalHomeUrl, baseUrl),
      );

      // Legacy components/optimized_solutions/* redirects
      const legacyOptimizedDir = path.join(dest, "components", "optimized_solutions");
      fs.mkdirSync(legacyOptimizedDir, { recursive: true });
      const navHubUrl = `${baseUrl}${ROUTE_SUBPATH}/components/navigation/`;
      fs.writeFileSync(
        path.join(legacyOptimizedDir, "index.html"),
        makeRedirectHtml(navHubUrl, baseUrl),
      );
      fs.writeFileSync(
        path.join(dest, "components", "optimized_solutions.html"),
        makeRedirectHtml(navHubUrl, baseUrl),
      );

      const legacyOptimizedMoves = {
        "adbscan-follow-me": "components/navigation/adbscan-follow-me/",
        "collaborative-slam": "components/navigation/collaborative-slam/",
        "run-fastmapping-algorithm": "components/navigation/run-fastmapping-algorithm/",
        "libflann-oneapi": "components/sensors/libflann-oneapi/",
        "libpcl-oneapi": "components/sensors/libpcl-oneapi/",
        "orb-extractor": "components/sensors/orb-extractor/",
      };

      for (const [slug, newSubpath] of Object.entries(legacyOptimizedMoves)) {
        const targetUrl = `${baseUrl}${ROUTE_SUBPATH}/${newSubpath}`;
        const slugDir = path.join(legacyOptimizedDir, slug);
        fs.mkdirSync(slugDir, { recursive: true });
        fs.writeFileSync(
          path.join(slugDir, "index.html"),
          makeRedirectHtml(targetUrl, baseUrl),
        );
        fs.writeFileSync(
          path.join(legacyOptimizedDir, `${slug}.html`),
          makeRedirectHtml(targetUrl, baseUrl),
        );
      }

      // Backwards-compatible .html redirects for every directory with index.html
      function createHtmlRedirects(dir, relPath = "") {
        for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
          if (!entry.isDirectory()) continue;
          const fullPath = path.join(dir, entry.name);
          const subRel = relPath ? `${relPath}/${entry.name}` : entry.name;
          const indexPath = path.join(fullPath, "index.html");
          const htmlFallbackPath = path.join(dir, `${entry.name}.html`);
          if (fs.existsSync(indexPath) && !fs.existsSync(htmlFallbackPath)) {
            const target = `${baseUrl}${ROUTE_SUBPATH}/${subRel}/`;
            fs.writeFileSync(htmlFallbackPath, makeRedirectHtml(target, baseUrl));
          }
          createHtmlRedirects(fullPath, subRel);
        }
      }

      createHtmlRedirects(dest);
      console.log(`[legacy-redirects] Generated backwards-compatible redirects in ${dest}`);
    },
  };
};

module.exports.COMMON_INCLUDES_STAGING = COMMON_INCLUDES_STAGING;
module.exports.ROUTE_SUBPATH = ROUTE_SUBPATH;
