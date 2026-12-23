// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import {
  indexedModelsQueryOptions,
  latestSnapshotQueryOptions,
} from "@site/src/data/models/queryOptions";
import { useQuery } from "@tanstack/react-query";

export const useIndexedModels = () => {
  const {
    data: latestSnapshot,
    isLoading: isLatestSnapshotLoading,
    isError: isLatestSnapshotError,
  } = useQuery(latestSnapshotQueryOptions());

  const {
    data: latestIndexModels = [],
    isLoading: isLatestIndexModelsLoading,
    isError: isLatestIndexModelsError,
  } = useQuery(indexedModelsQueryOptions(latestSnapshot?.snapshot));

  return {
    models: latestIndexModels,
    isLoading: isLatestSnapshotLoading || isLatestIndexModelsLoading,
    isError: isLatestSnapshotError || isLatestIndexModelsError,
  };
};
