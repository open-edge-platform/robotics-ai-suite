import { benchmarksQueryOptions } from "@site/src/data/models/queryOptions";
import { useHfConfig } from "@site/src/data/models/useHfConfig";
import { useQuery } from "@tanstack/react-query";
import { useMemo } from "react";
import { useModelFilters } from "./useModelFilters";
import { useModelsInfiniteList } from "./useModelsInfiniteList";
import { filterModels } from "./utils";
import { filterByPlatform } from "../_util/filterModels";

interface UseCategoryFilterOptions {
  alwaysFetchBenchmarks?: boolean;
}

export const useCategoryFilter = (options: UseCategoryFilterOptions = {}) => {
  const { alwaysFetchBenchmarks = false } = options;
  const cfg = useHfConfig();

  const { searchQuery, selectedDomainTag, selectedChipsets, selectedDevices, selectedCategory } =
    useModelFilters(cfg);

  const {
    models,
    sentinelRef,
    isFetchingNextPage,
    isLoading: isModelsLoading,
  } = useModelsInfiniteList(cfg, selectedDomainTag);

  const { data: allBenchmarks = [], isLoading: isBenchmarksLoading } = useQuery(
    {
      ...benchmarksQueryOptions(),
      enabled: Boolean(selectedCategory) || alwaysFetchBenchmarks,
    },
  );

  const filteredByModel = useMemo(
    () => {
      const filtered = filterModels(models, searchQuery, selectedChipsets);
      if (selectedDevices.length === 0) return filtered;
      return filterByPlatform(
        filtered.map((model) => ({
          ...model,
          id: model.links.huggingface?.split("/").slice(-2).join("/") ?? `${cfg.org}/${model.slug}`,
        })),
        selectedChipsets,
        selectedDevices,
      );
    },
    [models, searchQuery, selectedChipsets, selectedDevices, cfg.org],
  );

  const relevantBenchmarks = useMemo(
    () =>
      selectedCategory
        ? allBenchmarks.filter(({ category }) =>
            category?.includes(selectedCategory),
          )
        : allBenchmarks,
    [allBenchmarks, selectedCategory],
  );

  const filteredItems = useMemo(() => {
    if (!selectedCategory) return filteredByModel;

    const benchmarkSlugs = new Set(relevantBenchmarks.map((b) => b.slug));
    return filteredByModel.filter((model) => benchmarkSlugs.has(model.slug));
  }, [filteredByModel, relevantBenchmarks, selectedCategory]);

  return {
    items: filteredItems,
    sentinelRef,
    isFetchingNextPage,
    relevantBenchmarks,
    isLoading: isModelsLoading || isBenchmarksLoading,
  };
};
