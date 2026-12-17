// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

const UNKNOWN_CATEGORY_IMAGE_COUNT = 3;
const PHYSICAL_AI_IMAGE_COUNT = 5;

const hashModelName = (modelName: string): number => {
  let hash = 0;
  for (let i = 0; i < modelName.length; i++) {
    hash = (Math.imul(hash, 31) + modelName.charCodeAt(i)) >>> 0;
  }
  return hash;
};

const getVariantThumbnail = (
  prefix: string,
  variantCount: number,
  modelName: string,
): string =>
  `/thumbnails/${prefix}-${(hashModelName(modelName) % variantCount) + 1}.svg`;

export const getUnknownCategoryThumbnail = (modelName: string): string =>
  getVariantThumbnail(
    "unknown-category",
    UNKNOWN_CATEGORY_IMAGE_COUNT,
    modelName,
  );

export const getPhysicalAiThumbnail = (modelName: string): string =>
  getVariantThumbnail("physical-ai", PHYSICAL_AI_IMAGE_COUNT, modelName);

export const getModelThumbnail = (
  modelName: string,
  pipelineTag?: string,
): string => {
  if (!pipelineTag || pipelineTag === "unknown-category") {
    return getUnknownCategoryThumbnail(modelName);
  }
  if (pipelineTag === "robotics") {
    return getPhysicalAiThumbnail(modelName);
  }
  return `/thumbnails/${pipelineTag}.svg`;
};
