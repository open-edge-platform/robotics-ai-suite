// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import { ReactNode, Suspense, useState } from "react";
import { ClickableWrapper } from "../ClickableWrapper/ClickableWrapper";
import { DiagramNavigation } from "../DiagramNavigation/DiagramNavigation";
import { diagrams, isValidDiagramId, type DiagramId } from "../util";
import styles from "./SvgLoader.module.css";

type SvgLoaderProps = {
  children: ReactNode;
  isDetailed: boolean;
  diagramId: string;
};

const emptyHistory = { entries: [] as DiagramId[], index: -1 };

export const SvgLoader = ({
  children,
  isDetailed,
  diagramId,
}: SvgLoaderProps) => {
  const [history, setHistory] = useState(emptyHistory);
  const selectedDiagramId = history.entries[history.index];

  const Diagram = selectedDiagramId
    ? diagrams[selectedDiagramId][isDetailed ? "detailed" : "overview"]
    : undefined;

  const handleNavigate = (index: number) => {
    setHistory((previous) => ({ ...previous, index }));
  };

  const handleSelectDiagram = (href: string) => {
    if (!isValidDiagramId(href)) return;

    setHistory((previous) => {
      const entries = [...previous.entries.slice(0, previous.index + 1), href];

      return { entries, index: entries.length - 1 };
    });
  };

  return (
    <div className={styles.viewer}>
      <DiagramNavigation
        diagramId={diagramId}
        index={history.index}
        entries={history.entries.map((id) => diagrams[id].label)}
        onNavigate={handleNavigate}
      />
      <div
        role="group"
        className={styles.diagram}
        aria-label={`${selectedDiagramId ? diagrams[selectedDiagramId].label : diagramId} ${isDetailed ? "detailed" : "simple"} architecture diagram`}
      >
        <Suspense fallback={<p className={styles.loading}>Loading diagram…</p>}>
          <ClickableWrapper onSelected={handleSelectDiagram}>
            {Diagram ? <Diagram /> : <>{children}</>}
          </ClickableWrapper>
        </Suspense>
      </div>
    </div>
  );
};
