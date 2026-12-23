// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

export type TagStyle = { color: string; border: string };

// Colour palette for model type badges. Unknown types fall back to DEFAULT_TAG.
export const TAG_STYLES: Record<string, TagStyle> = {
  "Physical AI": {
    color: "rgba(128,198,255,0.87)",
    border: "rgba(128,198,255,0.25)",
  },
  "Vision AI": {
    color: "rgba(165,116,205,0.87)",
    border: "rgba(165,116,205,0.25)",
  },
  "Object detection": {
    color: "rgba(0,242,255,0.87)",
    border: "rgba(0,242,255,0.25)",
  },
  "Image classification": {
    color: "rgba(255,217,0,0.87)",
    border: "rgba(255,217,0,0.25)",
  },
  "Image segmentation": {
    color: "rgba(255,128,131,0.87)",
    border: "rgba(255,128,131,0.25)",
  },
  Robotics: {
    color: "rgba(255,144,0,0.87)",
    border: "rgba(255,144,0,0.25)",
  },
  "Gen AI": {
    color: "rgba(235,112,170,0.87)",
    border: "rgba(235,112,170,0.25)",
  },
  "Image text to text": {
    color: "rgba(255,184,77,0.87)",
    border: "rgba(255,184,77,0.25)",
  },
  "Automatic speech recognition": {
    color: "rgba(102,210,170,0.87)",
    border: "rgba(102,210,170,0.25)",
  },
  "Text generation": {
    color: "rgba(151,205,93,0.87)",
    border: "rgba(151,205,93,0.25)",
  },
};

export const DEFAULT_TAG: TagStyle = {
  color: "rgba(227,227,229,0.87)",
  border: "rgba(227,227,229,0.25)",
};
