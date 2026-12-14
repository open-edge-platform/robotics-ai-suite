// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import React, { useEffect, useRef, useState } from "react";
import { useLocation } from "@docusaurus/router";
import useDocusaurusContext from "@docusaurus/useDocusaurusContext";
import clsx from "clsx";
import styles from "./styles.module.css";

interface SwitcherEntry {
  name: string;
  version: string;
  url: string;
}

const LOCAL_PREVIEW_VERSIONS: SwitcherEntry[] = [
  { name: "dev", version: "dev", url: "https://developer.robotics.intel.com/dev/development-stack/" },
  { name: "2026.2", version: "2026.2", url: "https://developer.robotics.intel.com/2026.2/development-stack/" },
  { name: "2026.1", version: "2026.1", url: "https://developer.robotics.intel.com/2026.1/development-stack/" },
];

interface VersionSwitcherProps {
  mobile?: boolean;
}

export default function VersionSwitcher({ mobile = false }: VersionSwitcherProps): React.JSX.Element | null {
  const { siteConfig } = useDocusaurusContext();
  const { pathname } = useLocation();
  const switcherUrl = siteConfig.customFields?.switcherJsonUrl as string | undefined;
  const currentVersion = (siteConfig.customFields?.docsVersion as string | undefined) || "dev";
  const baseUrl = siteConfig.baseUrl || "/";

  const [versions, setVersions] = useState<SwitcherEntry[]>([]);
  const [open, setOpen] = useState(false);
  const rootRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    if (!switcherUrl) return;
    let cancelled = false;

    let isCrossOriginLocal = false;
    try {
      const targetOrigin = new URL(switcherUrl, window.location.href).origin;
      const isLocal =
        window.location.hostname === "localhost" ||
        window.location.hostname === "127.0.0.1";
      isCrossOriginLocal = isLocal && targetOrigin !== window.location.origin;
    } catch {
      return;
    }

    if (isCrossOriginLocal) {
      setVersions(LOCAL_PREVIEW_VERSIONS);
      return;
    }

    fetch(switcherUrl)
      .then((res) => (res.ok ? res.json() : []))
      .then((data) => {
        if (!cancelled && Array.isArray(data) && data.length > 0) {
          setVersions(data);
        }
      })
      .catch(() => {
        // Offline or unreachable switcher.json: hide dropdown gracefully.
      });

    return () => {
      cancelled = true;
    };
  }, [switcherUrl]);

  useEffect(() => {
    if (!open) return;
    const onPointerDown = (e: MouseEvent) => {
      if (rootRef.current && !rootRef.current.contains(e.target as Node)) {
        setOpen(false);
      }
    };
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.key === "Escape") setOpen(false);
    };
    document.addEventListener("mousedown", onPointerDown);
    document.addEventListener("keydown", onKeyDown);
    return () => {
      document.removeEventListener("mousedown", onPointerDown);
      document.removeEventListener("keydown", onKeyDown);
    };
  }, [open]);

  if (versions.length === 0) {
    return null;
  }

  const activeEntry =
    versions.find((v) => v.version === currentVersion) || versions[0];

  const handleSelect = async (entry: SwitcherEntry) => {
    setOpen(false);
    if (entry.version === currentVersion) return;

    // Try preserving the current page subpath when switching versions on the
    // same origin (matching PyData Sphinx Theme's switcher behavior).
    const normalizedBase = baseUrl.endsWith("/") ? baseUrl : `${baseUrl}/`;
    const docsPrefix = `${normalizedBase}development-stack/`;
    if (pathname.startsWith(docsPrefix)) {
      const relSubpath = pathname.slice(docsPrefix.length);
      const targetBase = entry.url.endsWith("/") ? entry.url : `${entry.url}/`;
      const candidateUrl = `${targetBase}${relSubpath}`;
      try {
        const targetOrigin = new URL(candidateUrl, window.location.href).origin;
        if (targetOrigin === window.location.origin) {
          const res = await fetch(candidateUrl, { method: "HEAD" });
          if (res.ok) {
            window.location.href = candidateUrl;
            return;
          }
        }
      } catch {
        // Fall through to version root URL.
      }
    }

    window.location.href = entry.url;
  };

  return (
    <div
      ref={rootRef}
      className={clsx(!mobile && "navbar__item", styles.wrapper, mobile && styles.mobileWrapper)}
    >
      <button
        type="button"
        className={clsx(styles.trigger, open && styles.triggerOpen)}
        aria-label="Select documentation version"
        aria-haspopup="listbox"
        aria-expanded={open}
        onClick={() => setOpen((prev) => !prev)}
      >
        <span className={styles.versionLabel}>{activeEntry.name || activeEntry.version}</span>
        <svg
          className={clsx(styles.chevron, open && styles.chevronOpen)}
          width="12"
          height="12"
          viewBox="0 0 12 12"
          fill="none"
          aria-hidden="true"
        >
          <path
            d="M3 4.5L6 7.5L9 4.5"
            stroke="currentColor"
            strokeWidth="1.5"
            strokeLinecap="round"
            strokeLinejoin="round"
          />
        </svg>
      </button>

      {open && (
        <ul
          className={clsx(styles.menu, mobile && styles.mobileMenu)}
          role="listbox"
          aria-label="Documentation versions"
        >
          {versions.map((entry) => {
            const isActive = entry.version === currentVersion;
            return (
              <li key={entry.version} role="option" aria-selected={isActive}>
                <button
                  type="button"
                  className={clsx(styles.option, isActive && styles.optionActive)}
                  onClick={() => void handleSelect(entry)}
                >
                  <span>{entry.name || entry.version}</span>
                  {isActive && (
                    <svg
                      className={styles.check}
                      width="14"
                      height="14"
                      viewBox="0 0 16 16"
                      fill="none"
                      aria-hidden="true"
                    >
                      <path
                        d="M3.5 8.5L6.5 11.5L12.5 4.5"
                        stroke="currentColor"
                        strokeWidth="1.8"
                        strokeLinecap="round"
                        strokeLinejoin="round"
                      />
                    </svg>
                  )}
                </button>
              </li>
            );
          })}
        </ul>
      )}
    </div>
  );
}
