// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import { lazy } from "react";

export type DiagramId = keyof typeof diagrams;

export const isValidDiagramId = (diagramId: string): diagramId is DiagramId =>
  Object.prototype.hasOwnProperty.call(diagrams, diagramId);

// Literal paths are required so Docusaurus runs SVGR and emits one lazy chunk per diagram.
export const diagrams = {
  "clip-vit/clip-vit-large-patch-14-336": {
    label: "CLIP ViT Large Patch 14/336",
    overview: lazy(
      () =>
        import(
          "../../../static/modelsSvg/clip-vit/clip-vit-large-patch-14-336-overview.svg"
        ),
    ),
    detailed: lazy(
      () =>
        import(
          "../../../static/modelsSvg/clip-vit/clip-vit-large-patch-14-336-detailed.svg"
        ),
    ),
  },
  "conditional-unet-1d/conditional-unet-1d": {
    label: "Conditional U-Net 1D",
    overview: lazy(
      () =>
        import(
          "../../../static/modelsSvg/conditional-unet-1d/conditional-unet-1d-overview.svg"
        ),
    ),
    detailed: lazy(
      () =>
        import(
          "../../../static/modelsSvg/conditional-unet-1d/conditional-unet-1d-detailed.svg"
        ),
    ),
  },
  "pythia/pythia-410m": {
    label: "Pythia 410M",
    overview: lazy(
      () => import("../../../static/modelsSvg/pythia/pythia-410m-overview.svg"),
    ),
    detailed: lazy(
      () => import("../../../static/modelsSvg/pythia/pythia-410m-detailed.svg"),
    ),
  },
  "tinyvla/tinyvla": {
    label: "TinyVLA",
    overview: lazy(
      () => import("../../../static/modelsSvg/tinyvla/tinyvla-overview.svg"),
    ),
    detailed: lazy(
      () => import("../../../static/modelsSvg/tinyvla/tinyvla-detailed.svg"),
    ),
  },
};
