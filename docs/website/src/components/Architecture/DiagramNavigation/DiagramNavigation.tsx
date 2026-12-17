// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import { useRef } from "react";
import styles from "./DiagramNavigation.module.css";

type DiagramNavigationProps = {
  index: number;
  entries: string[];
  diagramId: string;
  onNavigate: (index: number) => void;
};

export const DiagramNavigation = ({
  index,
  entries,
  diagramId,
  onNavigate,
}: DiagramNavigationProps) => {
  return (
    <nav className={styles.breadcrumbs} aria-label="Diagram path">
      {index === -1 ? (
        <span className={styles.current} aria-current="page">
          {diagramId}
        </span>
      ) : (
        <button
          className={styles.root}
          type="button"
          onClick={() => onNavigate(-1)}
        >
          {diagramId}
        </button>
      )}
      {entries.slice(0, index + 1).map((label, entryIndex) => (
        <span className={styles.crumb} key={entryIndex}>
          <span aria-hidden="true">/</span>
          {entryIndex === index ? (
            <span className={styles.current} aria-current="page">
              {label}
            </span>
          ) : (
            <button type="button" onClick={() => onNavigate(entryIndex)}>
              {label}
            </button>
          )}
        </span>
      ))}

      <div className={styles.toolbar}>
        <button
          type="button"
          aria-label="Back"
          disabled={index < 0}
          onClick={() => onNavigate(index - 1)}
        >
          &lt;
        </button>
        <button
          type="button"
          aria-label="Forward"
          disabled={index >= entries.length - 1}
          onClick={() => onNavigate(index + 1)}
        >
          &gt;
        </button>
      </div>
    </nav>
  );
};
