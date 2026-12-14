import React, { useEffect, useRef } from "react";
import { useLocation } from "@docusaurus/router";
import { QueryClient, QueryClientProvider } from "@tanstack/react-query";

const queryClient = new QueryClient({
  defaultOptions: {
    queries: {
      staleTime: 5 * 60 * 1000,
    },
  },
});

type RootProps = {
  children: React.ReactNode;
};

export default function Root({ children }: RootProps): React.JSX.Element {
  const { pathname } = useLocation();
  const previousPathname = useRef(pathname);

  useEffect(() => {
    if (previousPathname.current !== pathname) {
      previousPathname.current = pathname;
      const gtag = (window as Window & { gtag?: (...args: unknown[]) => void }).gtag;
      if (!gtag) return;
      const timer = window.setTimeout(() => {
        gtag("event", "page_view", {
          page_location: window.location.href,
          page_title: document.title,
        });
      }, 100);
      return () => window.clearTimeout(timer);
    }
  }, [pathname]);

  // Preserve external classes added to <html> (e.g., Intel IGHF's `rwd` and
  // `headerfooter-menu3`) when Docusaurus/react-helmet-async rewrites
  // document.documentElement.className on SPA route transitions.
  useEffect(() => {
    const htmlEl = document.documentElement;
    const isDocusaurusClass = (cls: string) =>
      /^(?:docs-|plugin-|navigation-|blog-|pages-|theme-)/.test(cls);
    const preserved = new Set<string>();

    const captureExternalClasses = () => {
      for (const cls of htmlEl.classList) {
        if (!isDocusaurusClass(cls)) preserved.add(cls);
      }
    };

    const restoreExternalClasses = () => {
      for (const cls of preserved) {
        if (!htmlEl.classList.contains(cls)) {
          htmlEl.classList.add(cls);
        }
      }
    };

    captureExternalClasses();

    const observer = new MutationObserver(() => {
      captureExternalClasses();
      restoreExternalClasses();
    });
    observer.observe(htmlEl, { attributes: true, attributeFilter: ["class"] });

    return () => observer.disconnect();
  }, []);

  useEffect(() => {
    const updateLinks = () => {
      for (const link of document.querySelectorAll<HTMLAnchorElement>("a[href]")) {
        const url = new URL(link.href, window.location.href);
        if ((url.protocol === "http:" || url.protocol === "https:") &&
            url.origin !== window.location.origin) {
          link.target = "_blank";
          link.relList.add("noopener", "noreferrer");
        }
      }
    };

    updateLinks();
    const observer = new MutationObserver(updateLinks);
    observer.observe(document.body, { childList: true, subtree: true });
    return () => observer.disconnect();
  }, []);

  return (
    <QueryClientProvider client={queryClient}>{children}</QueryClientProvider>
  );
}
