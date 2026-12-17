// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import { Model } from "@site/src/data/models/utils";

export const ALL_DOMAINS = "__all__";
export const CHIPSETS_NONE = "__none__";
export const MODELS_PAGE_SIZE = 9;
export const PAGE_PARAM = "page";

export const filterModels = (
  models: Model[],
  searchQuery: string,
  selectedChipsets: string[],
): Model[] => {
  const query = searchQuery.trim().toLowerCase();

  return models.filter((model) => {
    const chipsetMismatch =
      selectedChipsets.length > 0 &&
      model.chipsets.length > 0 &&
      !model.chipsets.some((chip) => selectedChipsets.includes(chip));

    if (chipsetMismatch) return false;
    if (!query) return true;

    const haystack =
      `${model.name} ${model.subtitle ?? ""} ${model.primaryType ?? ""} ${model.category}`.toLowerCase();

    return haystack.includes(query);
  });
};
