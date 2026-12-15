// @ts-check

const path = require("path");
const { themes } = require("prism-react-renderer");

const legacyRedirects = require("./plugins/legacy-redirects");
const remarkAiActions = require("./plugins/llms-text/remark-ai-actions");
const remarkRewritePhysicalAiLinks = require("./plugins/rewrite-physical-ai-links");
const configBaseUrl = (process.env.BASE_URL || "/").replace(/\/?$/, "/");

// Header text for the generated llms.txt (see plugins/llms-text).
const LLMS_SITE_DESCRIPTION =
  "The Intel\u00ae Robotics AI Suite is a full-stack platform for physical AI at the edge: a real-time Linux kernel with Intel\u00ae TCC, ROS 2 middleware, PTP-synchronized sensor pipelines, EtherCAT and CAN motion control, and OpenVINO-powered AI toolkits for vision, generative, and embodied AI on Intel\u00ae Core\u2122 Ultra SoCs.";

// Per-sidebar title/description blocks for llms.txt. Keys match sidebars.js.
const LLMS_SIDEBARS_CONFIG = {
  developmentStackSidebar: {
    title: "Development Stack",
    description:
      "The layered bring-up stack: development kits, OS setup, real-time, middleware, sensors, models, and frameworks.",
  },
  physicalAiStudioSidebar: {
    title: "Physical AI Studio",
    description: "Studio installation, tutorials, and workflow guides.",
  },
  physicalAiTrainingSidebar: {
    title: "Physical AI Training",
    description: "Guides to training, evaluating, and exporting robot policies.",
  },
  physicalAiRuntimeSidebar: {
    title: "OpenVINO Physical AI Runtime",
    description: "Runtime deployment guides and robot, camera, and policy catalogs.",
  },
  blueprintsSidebar: {
    title: "Hardware Blueprints",
    description:
      "Validated hardware and software stacks for AMR, humanoid, and stationary arm robots.",
  },
};

/** @type {() => Promise<import('@docusaurus/types').Config>} */
async function createConfig() {
  const { default: remarkMath } = await import("remark-math");
  const { default: rehypeKatex } = await import("rehype-katex");

  return {
  title: "Robotics AI Suite",
  tagline: "One x86 box that senses, thinks, and moves in real time.",
  favicon: "img/logo.svg",

  url: process.env.SITE_URL || "http://localhost:3000",
  baseUrl: process.env.BASE_URL || "/",
  trailingSlash: true,

  future: {
    faster: { rspackBundler: true },
  },

  headTags: [
    {
      tagName: "script",
      attributes: {},
      innerHTML: "window.wapSinglePage = true;",
    },
    {
      tagName: "script",
      attributes: {
        src: `${configBaseUrl}common-includes/head-bootstrap.v1.js`,
        defer: true,
      },
    },
    {
      tagName: "script",
      attributes: {},
      innerHTML: `if (location.pathname.endsWith("/index.html")) {
  const canonicalUrl = new URL(location.href);
  canonicalUrl.pathname = canonicalUrl.pathname.slice(0, -"index.html".length);
  history.replaceState(history.state, "", canonicalUrl);
}`,
    },
  ],

  markdown: {
    mermaid: true,
    hooks: {
      onBrokenMarkdownLinks: "throw",
    },
  },

  themes: ["@docusaurus/theme-mermaid"],

  onBrokenLinks: "throw",

  staticDirectories: ["static", legacyRedirects.COMMON_INCLUDES_STAGING],

  // AI Models catalog is backed by a Hugging Face organization. `hfToken` is a
  // read token used ONLY to reach a private staging org during testing; it is
  // baked into the client bundle, so never set HF_TOKEN for a public/prod build.
  customFields: {
    docsVersion: process.env.DOCS_VERSION || "dev",
    switcherJsonUrl:
      process.env.SWITCHER_JSON_URL ||
      `${(process.env.SITE_URL || "https://developer.robotics.intel.com").replace(/\/+$/, "")}/switcher.json`,
    hfOrg: process.env.HF_ORG || "OpenVINO",
    hfToken: process.env.HF_TOKEN || null,
    // Catalog membership marker. Only repos carrying this tag are listed; it is
    // ANDed into every models API query so experimental repos in the org are
    // excluded. Every catalog model must carry this tag.
    hfCatalogTag: process.env.HF_CATALOG_TAG || "",
    // Domain filter options. `label` is shown in the UI; `tag` is the Hugging
    // Face collection tag sent as the models API `filter` value.
    hfDomains: [
      { label: "Physical AI", tag: "physical-ai" },
      { label: "Vision AI", tag: "vision-ai" },
      { label: "Gen AI", tag: "gen-ai" },
    ],
    // Chipset filter options live in src/data/models/chipsets.ts alongside the
    // rest of the catalog data.
  },

  i18n: {
    defaultLocale: "en",
    locales: ["en"],
  },

  presets: [
    [
      "classic",
      /** @type {import('@docusaurus/preset-classic').Options} */
      ({
        docs: {
          path: "../user-guide",
          routeBasePath: "development-stack",
          sidebarPath: require.resolve("./sidebars.js"),
          exclude: [
            "README.md",
            "**/fragment_*.md",
            "**/feature_plans/**",
          ],
          beforeDefaultRemarkPlugins: [
            remarkRewritePhysicalAiLinks,
          ],
          remarkPlugins: [
            remarkMath,
            remarkAiActions,
          ],
          rehypePlugins: [rehypeKatex],
        },
        blog: false,
        sitemap: {
          ignorePatterns: ["**/models/:slug/"],
        },
        theme: {
          customCss: "./src/css/custom.css",
        },
      }),
    ],
  ],

  plugins: [
    function symlinkSupport() {
      return {
        name: "symlink-support",
        configureWebpack() {
          return { resolve: { symlinks: false } };
        },
      };
    },
    legacyRedirects,
    require.resolve("./plugins/site-search"),
    require.resolve("./plugins/model-routes.js"),
    [
      require.resolve("./plugins/llms-text"),
      {
        siteDescription: LLMS_SITE_DESCRIPTION,
        sidebarsConfig: LLMS_SIDEBARS_CONFIG,
        // Export raw markdown for every doc page so each page's AI actions resolve.
        shouldExportFile: () => true,
      },
    ],
  ],

  themeConfig:
    /** @type {import('@docusaurus/preset-classic').ThemeConfig} */
    ({
      docs: {
        sidebar: {
          hideable: true,
          autoCollapseCategories: true,
        },
      },
      navbar: {
        title: "Robotics Dev Resources",
        logo: {
          alt: "Intel",
          src: "img/intel-logo.svg",
          width: 53,
          height: 22,
        },
        items: [
          {
            type: "docSidebar",
            sidebarId: "developmentStackSidebar",
            label: "Robotics AI Suite",
            position: "left",
          },
          {
            to: "/models/",
            label: "AI Models",
            position: "left",
          },
          {
            to: "/skills/",
            label: "AI Skills",
            position: "left",
          },
          {
            type: "docSidebar",
            sidebarId: "blueprintsSidebar",
            label: "Blueprints",
            position: "left",
          },
          {
            type: "custom-versionSwitcher",
            position: "right",
          },
          {
            href: "https://github.com/open-edge-platform/robotics-ai-suite",
            label: "GitHub",
            position: "right",
          },
          {
            type: "search",
            position: "right",
          },
        ],
      },
      footer: {
        style: "dark",
        copyright: '<div id="footer-custom-content" data-include="footer-unified"></div>',
      },
      prism: {
        theme: themes.github,
        darkTheme: {
          ...themes.dracula,
          // Keep comments readable on the site's dark navy code background.
          styles: themes.dracula.styles.map((style) =>
            style.types.includes("comment")
              ? { ...style, style: { ...style.style, color: "#9aa8d8" } }
              : style,
          ),
        },
        additionalLanguages: ["bash", "python", "c", "cpp", "cmake", "makefile"],
      },
      mermaid: {
        theme: { light: "neutral", dark: "dark" },
        options: {
          themeVariables: {
            darkMode: true,
            background: "#0d132b",
            primaryColor: "#132043",
            primaryTextColor: "#e9eaeb",
            primaryBorderColor: "#00aeef",
            lineColor: "#4da3ff",
            secondaryColor: "#182752",
            tertiaryColor: "#0a1026",
            clusterBkg: "#0d1533",
            clusterBorder: "#2b3e6e",
            edgeLabelBackground: "#0d132b",
            fontFamily: "Inter, ui-sans-serif, system-ui, sans-serif",
          },
        },
      },
      colorMode: {
        defaultMode: "dark",
        disableSwitch: true,
        respectPrefersColorScheme: false,
      },
    }),
  };
}

module.exports = createConfig;
