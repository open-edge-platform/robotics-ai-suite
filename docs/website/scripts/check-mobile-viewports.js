// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

const { chromium, firefox, webkit } = require("playwright");
const { once } = require("node:events");

const BASE_URL = process.argv[2] || process.env.TEST_URL;

const VIEWPORTS = [
  { name: "Mobile Small (iPhone SE / Galaxy Fold)", width: 320, height: 568 },
  { name: "Mobile Standard (iPhone 12/13/14/15/16)", width: 390, height: 844 },
  { name: "Mobile Large (Pixel 7 / Galaxy S21)", width: 412, height: 915 },
  { name: "Mobile Pro Max (iPhone Plus / Max)", width: 430, height: 932 },
  { name: "Small Tablet / Landscape Mobile", width: 640, height: 800 },
  { name: "Tablet Portrait (iPad Mini / Air)", width: 768, height: 1024 },
  { name: "Desktop", width: 1280, height: 800 },
];

const ROUTES = [
  { path: "/", hydrated: true },
  { path: "/models/", hydrated: true },
  { path: "/skills/", hydrated: true },
  { path: "/development-stack/ai-suite-robotics/", hydrated: true },
  { path: "/development-stack/hardware_blueprints/", hydrated: true },
  { path: "/development-stack/platform_foundation/getting_started/step_by_step/", hydrated: true },
  { path: "/development-stack/physical-ai/runtime/", hydrated: true },
];

const BROWSERS = [
  { name: "Chromium", type: chromium, launchOptions: { args: ["--no-sandbox", "--disable-gpu", "--disable-dev-shm-usage"] } },
  { name: "Firefox", type: firefox },
  { name: "WebKit", type: webkit },
];

async function run() {
  const previousPort = process.env.PORT;
  if (!BASE_URL) process.env.PORT = "0";
  const server = BASE_URL ? null : require("./serve");
  if (previousPort === undefined) delete process.env.PORT;
  else process.env.PORT = previousPort;
  if (server && !server.listening) await once(server, "listening");
  const testUrl = BASE_URL || `http://127.0.0.1:${server.address().port}${(process.env.BASE_URL || "/").replace(/\/?$/, "/")}`;
  const origin = new URL(testUrl).origin;
  console.log(`\n🔍 Running Website Regression Tests against: ${testUrl}\n`);

  try {
    for (const { name, type, launchOptions } of BROWSERS) {
      console.log(`\n${name}:`);
      let browser;
      try {
        browser = await type.launch({ headless: true, ...launchOptions });
      } catch (error) {
        if (name === "WebKit" && process.env.REQUIRE_WEBKIT !== "1" &&
            /Host system is missing dependencies to run browsers/.test(error.message)) {
          console.warn("  WebKit skipped: this host is missing required browser libraries.");
          continue;
        }
        throw error;
      }
      try {
        await checkSite(browser, testUrl, origin);
      } finally {
        await browser.close();
      }
    }
  } finally {
    if (server) await new Promise((resolve, reject) => server.close((error) => error ? reject(error) : resolve()));
  }
}

async function checkSite(browser, testUrl, origin) {
  const context = await browser.newContext();
  const page = await context.newPage();

  // Abort external resources that can hang or fail when offline / firewall restricted
  await page.route("**/*", (route) => {
    const url = route.request().url();
    if (new URL(url).origin !== origin) {
      route.abort();
    } else {
      route.continue();
    }
  });

  let totalTests = 0;
  let passedTests = 0;
  const failures = [];
  const consoleErrors = [];
  page.on("pageerror", (error) => failures.push(`Uncaught browser error: ${error.message}`));
  page.on("response", (response) => {
    if (new URL(response.url()).origin === origin && response.status() >= 400) {
      failures.push(`${response.status()} ${response.url()}`);
    }
  });
  page.on("console", (message) => {
    if (message.type() === "error" && message.location().url.startsWith(origin)) {
      consoleErrors.push(Promise.resolve(message.args()[1]?.evaluate((error) => error?.message || String(error)))
        .catch(() => "unavailable")
        .then((detail) => failures.push(`Browser console error: ${message.text()}${detail ? ` ${detail}` : ""}`)));
    }
  });

  for (const { path: route, hydrated } of ROUTES) {
    const url = new URL(route.slice(1), `${testUrl.replace(/\/?$/, "/")}`).href;
    const response = await page.goto(url, { waitUntil: "commit", timeout: 15000 });
    if (!response || !response.ok()) {
      throw new Error(`${route} returned ${response?.status() ?? "no response"}`);
    }
    if (hydrated) {
      await page.waitForFunction(() => document.documentElement.getAttribute("data-has-hydrated") === "true", null, { timeout: 15000 });
      await page.waitForSelector("#footer-custom-content #recode50footer", { state: "attached", timeout: 15000 });
    } else {
      console.log(`  ✓ ${route} returned ${response.status()}\n`);
      continue;
    }
    // Brief settle for hydration
    await page.waitForTimeout(600);

    for (const vp of VIEWPORTS) {
      totalTests++;
      await page.setViewportSize({ width: vp.width, height: vp.height });
      await page.waitForTimeout(150);

      const metrics = await page.evaluate(() => {
        const cw = document.documentElement.clientWidth;
        const sw = document.documentElement.scrollWidth;
        const diff = sw - cw;

        let culprits = [];
        if (diff > 1) {
          const allElements = document.querySelectorAll("*");
          for (const el of allElements) {
            const rect = el.getBoundingClientRect();
            if (rect.right > cw + 1) {
              const tag = el.tagName.toLowerCase();
              const cls = typeof el.className === "string" ? el.className.split(" ")[0] : "";
              culprits.push(`${tag}${cls ? "." + cls : ""} (right: ${Math.round(rect.right)}px, w: ${Math.round(rect.width)}px)`);
              if (culprits.length >= 3) break;
            }
          }
        }

        return { cw, sw, diff, culprits };
      });

      if (metrics.diff <= 1) {
        passedTests++;
        console.log(`  ✓ [${vp.name} - ${vp.width}x${vp.height}] ${route} (cw: ${metrics.cw}px, sw: ${metrics.sw}px)`);
      } else {
        failures.push({
          route,
          viewport: vp,
          metrics,
        });
        console.error(`  ✗ [${vp.name} - ${vp.width}x${vp.height}] ${route} OVERFLOW: scrollWidth ${metrics.sw}px > clientWidth ${metrics.cw}px (+${metrics.diff}px)`);
        if (metrics.culprits.length > 0) {
          console.error(`    Culprit elements: ${metrics.culprits.join(", ")}`);
        }
      }
    }
    if (route === "/models/") {
      const detailUrl = new URL("models/act-fp16-ov/", `${testUrl.replace(/\/?$/, "/")}`);
      await page.evaluate((path) => {
        history.pushState({}, "", path);
        dispatchEvent(new PopStateEvent("popstate"));
      }, detailUrl.pathname);
      await page.waitForFunction(() => document.title.includes("act-fp16-ov"), null, { timeout: 15000 });
      // Client navigation remounts the footer; the previous page's global loaded flag stays true.
      await page.waitForSelector("#footer-custom-content #recode50footer", { state: "attached", timeout: 15000 });
      console.log("  ✓ /models/act-fp16-ov/ resolved through client navigation");
    }
    if (route === "/development-stack/ai-suite-robotics/") {
      // Verify raw markdown export for AiActions resolves cleanly
      const mdUrl = new URL("user-guide/ai-suite-robotics.md", `${testUrl.replace(/\/?$/, "/")}`).href;
      const mdStatus = await page.evaluate(async (u) => (await fetch(u)).status, mdUrl);
      if (mdStatus !== 200) {
        failures.push(`Expected 200 for raw markdown ${mdUrl}, got ${mdStatus}`);
      } else {
        console.log("  ✓ user-guide/ai-suite-robotics.md raw markdown export returned 200");
      }

      // Verify external <html> classes (e.g., Intel IGHF `rwd`/`headerfooter-menu3`)
      // survive SPA navigation between doc pages
      await page.evaluate(() => {
        document.documentElement.classList.add("rwd", "headerfooter-menu3");
      });
      await page.click('a.menu__link[href*="system_requirements"]');
      await page.waitForFunction(() => location.pathname.includes("system_requirements"), null, { timeout: 15000 });
      await page.waitForTimeout(200);
      const preserved = await page.evaluate(() => ({
        hasRwd: document.documentElement.classList.contains("rwd"),
        hasHeaderFooter: document.documentElement.classList.contains("headerfooter-menu3"),
        hasRecodeFooter: Boolean(document.querySelector("#footer-custom-content #recode50footer")),
      }));
      if (!preserved.hasRwd || !preserved.hasHeaderFooter || !preserved.hasRecodeFooter) {
        failures.push(`Footer/IGHF state lost on doc SPA navigation: ${JSON.stringify(preserved)}`);
      } else {
        console.log("  ✓ IGHF <html> classes and shared footer preserved across doc SPA navigation");
      }

      await checkDocumentationPicker(page, testUrl);
      console.log("  ✓ Documentation picker switches sidebars on desktop and mobile");
    }
    console.log("");
  }

  await Promise.all(consoleErrors);
  console.log("--------------------------------------------------------------------------------");
  console.log(`Total Checks: ${totalTests} | Passed: ${passedTests} | Failed: ${failures.length}`);
  console.log("--------------------------------------------------------------------------------\n");

  if (failures.length > 0) {
    console.error(`❌ Website regression test failed: ${failures.length} error(s).`);
    for (const failure of failures) {
      if (typeof failure === "string") console.error(`  ${failure}`);
    }
    process.exitCode = 1;
  } else {
    console.log("✅ Website regression checks passed!");
  }
}

async function checkDocumentationPicker(page, testUrl) {
  const docs = new URL("development-stack/", testUrl.replace(/\/?$/, "/"));
  const sidebar = page.getByRole("navigation", { name: "Docs sidebar" });
  const productTabs = page.locator('[role="tablist"][aria-label="Product"]:visible');
  const suiteTab = productTabs.getByRole("tab", { name: "Robotics AI Suite", exact: true });
  const physicalAiTab = productTabs.getByRole("tab").nth(1);

  const waitForPage = async (path, title) => {
    const target = new URL(path, docs).href.replace(/\/$/, "");
    await page.waitForURL((url) => url.href.replace(/\/$/, "") === target, { timeout: 10000 });
    await page.waitForFunction(
      (expected) => document.querySelector("main h1")?.textContent?.trim() === expected,
      title,
      { timeout: 10000 },
    );
  };

  const openProductMenu = async () => {
    const menu = page.locator('[role="menu"][aria-label="Physical AI products"]:visible');
    if (!(await menu.isVisible())) {
      await physicalAiTab.click();
    }
    await menu.waitFor({ state: "visible", timeout: 10000 });
    return menu;
  };

  const goToProduct = async (label, path, title) => {
    const menu = await openProductMenu();
    await menu.getByRole("menuitem", { name: label, exact: true }).click();
    await waitForPage(path, title);
  };

  const goToSuite = async () => {
    await suiteTab.click();
    await waitForPage("ai-suite-robotics/", "Robotics AI Suite");
  };

  await page.setViewportSize({ width: 1280, height: 800 });

  const menu = await openProductMenu();
  if (!(await menu.getByRole("menuitem", { name: "Robotics AI Suite", exact: true }).isVisible())) {
    throw new Error("Expected the product dropdown menu to include Robotics AI Suite");
  }
  await physicalAiTab.click();

  const topLevelCarets = sidebar.locator(
    ".theme-doc-sidebar-menu > .theme-doc-sidebar-item-category > .menu__list-item-collapsible > .menu__caret",
  );
  for (const [label, path, title] of [
    ["Physical AI Studio", "physical-ai/studio/", "Physical AI Studio"],
    ["Physical AI Learning", "physical-ai/training/", "Physical AI Learning"],
    ["Physical AI Runtime", "physical-ai/runtime/", "Physical AI Runtime"],
  ]) {
    await goToProduct(label, path, title);
    await sidebar.getByRole("link", { name: title, exact: true }).waitFor({ timeout: 10000 });
    const tabLabel = (await physicalAiTab.innerText()).replace(/\s+/g, " ").trim();
    if (tabLabel !== title) {
      throw new Error(`Expected the Physical AI tab to show ${title}, got ${tabLabel}`);
    }
    const expandedStates = () => topLevelCarets.evaluateAll((buttons) =>
      buttons.map((button) => button.getAttribute("aria-expanded")));
    const initial = await expandedStates();
    if (initial.length < 2 || initial.some((state) => state !== "true")) {
      throw new Error(`Expected all top-level ${label} categories to start expanded: ${initial}`);
    }
    await topLevelCarets.first().click();
    if (await topLevelCarets.first().getAttribute("aria-expanded") !== "false") {
      throw new Error(`Expected the first ${label} category to collapse`);
    }
    await topLevelCarets.first().click();
    const reopened = await expandedStates();
    if (reopened.some((state) => state !== "true")) {
      throw new Error(`Opening a ${label} category closed another: ${reopened}`);
    }
  }
  await goToSuite();
  await sidebar.getByRole("link", { name: "System Requirements", exact: true }).waitFor({ timeout: 10000 });

  await page.setViewportSize({ width: 390, height: 844 });
  const toggle = page.getByRole("button", { name: "Toggle navigation bar" });
  await toggle.click();
  await goToProduct("Physical AI Learning", "physical-ai/training/", "Physical AI Learning");
  await toggle.click();
  const mobileTabLabel = (await physicalAiTab.innerText()).trim();
  if (!mobileTabLabel.includes("Learning")) {
    throw new Error(`Expected the mobile Physical AI tab to show Learning, got ${mobileTabLabel}`);
  }
  await goToSuite();
}

run().catch((err) => {
  console.error("Test runner error:", err);
  process.exit(1);
});
