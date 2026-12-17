import { infiniteQueryOptions, queryOptions } from "@tanstack/react-query";
import {
  getBenchmarks,
  getIndexedModel,
  getIndexedModels,
  getLatestSnapshot,
  listModelsPage,
} from "./api";
import type { HfConfig } from "./utils";

// Infinite grid query, keyed by org + active domain tag. Pages are chained via
// the Hugging Face `Link` header cursor.
export const modelsInfiniteQueryOptions = (
  cfg: HfConfig,
  domainTag: string | undefined,
) => {
  return infiniteQueryOptions({
    queryKey: ["models", cfg.org, domainTag ?? "all"] as const,
    queryFn: ({ pageParam }) =>
      listModelsPage(cfg, { domainTag, cursor: pageParam }),
    initialPageParam: null as string | null,
    getNextPageParam: (lastPage) => lastPage.nextCursor,
  });
};

export const benchmarksQueryOptions = () => {
  return queryOptions({
    queryKey: ["benchmarks", "json"] as const,
    queryFn: () => getBenchmarks(),
    retry: 3,
  });
};

export const latestSnapshotQueryOptions = () => {
  return queryOptions({
    queryKey: ["hf-index", "latest"] as const,
    queryFn: getLatestSnapshot,
    retry: 3,
  });
};

export const indexedModelsQueryOptions = (snapshot?: string) => {
  return queryOptions({
    retry: 3,
    queryKey: ["hf-index", snapshot] as const,
    queryFn: () => getIndexedModels(String(snapshot)),
    enabled: Boolean(snapshot),
  });
};

export const indexedModelQueryOptions = (
  modelId?: string,
  snapshot?: string,
) => {
  return queryOptions({
    queryKey: ["hf-index", modelId, snapshot] as const,
    queryFn: () => getIndexedModel(String(modelId), String(snapshot)),
    retry: 3,
    enabled: Boolean(modelId && snapshot),
  });
};
