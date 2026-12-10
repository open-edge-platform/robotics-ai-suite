// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import React, { useEffect, useRef } from "react";
import useBaseUrl from "@docusaurus/useBaseUrl";

// Keep a single persistent #footer-custom-content host element across SPA
// layout transitions so everything Intel's IGHF script (headerchooser.js)
// mutates, replaces, or injects inside it survives route changes intact.
let cachedFooterHost: HTMLDivElement | null = null;
let cachedIncludeUrl: string | null = null;

function hoistStylesheetsToHead(root: HTMLElement) {
  for (const link of root.querySelectorAll<HTMLLinkElement>('link[rel="stylesheet"][href]')) {
    const href = link.getAttribute("href");
    if (!href) continue;
    const exists = Array.from(
      document.head.querySelectorAll<HTMLLinkElement>('link[rel="stylesheet"][href]'),
    ).some((el) => el.getAttribute("href") === href);
    if (!exists) {
      document.head.appendChild(link.cloneNode(true));
    }
  }
}

export default function FooterCopyright(): React.JSX.Element {
  const container = useRef<HTMLDivElement>(null);
  const includeUrl = useBaseUrl("/common-includes/footer-unified.html");

  useEffect(() => {
    if (cachedFooterHost && cachedIncludeUrl === includeUrl && container.current) {
      hoistStylesheetsToHead(cachedFooterHost);
      container.current.replaceChildren(cachedFooterHost);
      return;
    }

    const controller = new AbortController();
    const abortOnPageHide = (event: PageTransitionEvent) => {
      if (!event.persisted) controller.abort();
    };
    window.addEventListener("pagehide", abortOnPageHide);

    async function loadFooter() {
      try {
        const response = await fetch(includeUrl, { signal: controller.signal });
        if (!response.ok) throw new Error(`Footer request failed: ${response.status}`);

        const html = new DOMParser().parseFromString(await response.text(), "text/html");
        const style = html.querySelector("style");
        const disclaimer = html.querySelector(".footer-contents");
        const header = html.querySelector("#recode50header");
        const footer = html.querySelector("#recode50footer");
        if (!style || !disclaimer || !header || !footer) {
          throw new Error("Shared footer is missing required elements");
        }

        if (controller.signal.aborted || !container.current) return;
        const host = document.createElement("div");
        host.id = "footer-custom-content";
        host.append(style, disclaimer, header, footer);
        cachedFooterHost = host;
        cachedIncludeUrl = includeUrl;

        // Hoist any stylesheet links that Intel's IGHF script injects into
        // #recode50header / #recode50footer so they remain loaded in <head>
        // even during brief unmount/remount transitions between layouts.
        const observer = new MutationObserver(() => hoistStylesheetsToHead(host));
        observer.observe(host, { childList: true, subtree: true });

        container.current.replaceChildren(host);
        (window as Window & { __oepIncludesLoaded?: boolean }).__oepIncludesLoaded = true;
        document.dispatchEvent(new CustomEvent("oep:includes-loaded"));
      } catch (error) {
        if (!controller.signal.aborted) console.error("Error loading shared footer:", error);
      }
    }

    void loadFooter();
    return () => {
      window.removeEventListener("pagehide", abortOnPageHide);
      controller.abort();
    };
  }, [includeUrl]);

  return <div className="footer__copyright" ref={container} />;
}
