// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import { IndexModelDetails } from "@site/src/data/models/utils";
import { startTransition, useState } from "react";
import styles from "./styles.module.css";
import { SvgLoader } from "./SvgLoader/SvgLoader";
import { diagrams, isValidDiagramId } from "./util";

type ArchitectureProps = {
  model: IndexModelDetails;
};

export const Architecture = ({ model }: ArchitectureProps) => {
  const [isDetailed, setIsDetailed] = useState(false);
  const diagramId = model.modelGalleryId ?? "";

  if (!isValidDiagramId(diagramId)) {
    return <p className={styles.empty}>No architecture diagram available.</p>;
  }

  const SvgModel = isDetailed
    ? diagrams[diagramId].detailed
    : diagrams[diagramId].overview;

  return (
    <>
      <div className={styles.toggle} role="group" aria-label="Diagram detail">
        <button
          type="button"
          aria-label="Simple architecture diagram"
          aria-pressed={!isDetailed}
          onClick={() => startTransition(() => setIsDetailed(false))}
        >
          Simple
        </button>
        <button
          type="button"
          aria-label="Detailed architecture diagram"
          aria-pressed={isDetailed}
          onClick={() => startTransition(() => setIsDetailed(true))}
        >
          Detailed
        </button>
      </div>

      <div className={styles.diagramFrame}>
        <SvgLoader
          key={diagramId}
          diagramId={diagramId}
          isDetailed={isDetailed}
        >
          <SvgModel />
        </SvgLoader>
      </div>
    </>
  );
};
