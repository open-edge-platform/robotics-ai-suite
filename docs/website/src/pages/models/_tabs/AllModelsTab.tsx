import { IndexedModel } from "@site/src/components/IndexedModel";
import { Pagination } from "@site/src/components/Pagination";
import { SearchBox } from "@site/src/components/SearchBox";
import { useHfConfig } from "@site/src/data/models/useHfConfig";
import type { IndexModel } from "@site/src/data/models/utils";
import { pluralize } from "@site/src/utils/pluralize";
import React, { memo, useDeferredValue, useMemo, useRef } from "react";
import type { ChangeEvent } from "react";
import { useIndexedModels } from "@site/src/hooks/useIndexedModels.hook";
import { useModelFilters } from "../_hooks/useModelFilters";
import { usePagination } from "../_hooks/usePagination";
import { MODELS_PAGE_SIZE } from "../_hooks/utils";
import {
  filterByDomain,
  filterByName,
  filterByPlatform,
  filterBySelectedCategory,
} from "../_util/filterModels";
import styles from "./AllModelsTab.module.css";
import { sortModelsByLikes } from "@site/src/utils/sortModels";

type ModelResultsProps = {
  models: IndexModel[];
  isLoading: boolean;
};

const ModelResults = memo(({ models, isLoading }: ModelResultsProps) => {
  if (!isLoading && models.length === 0) {
    return (
      <p className={styles.empty}>
        No models match the current search and filter selection.
      </p>
    );
  }

  return (
    <div className={styles.grid}>
      {models.map((model) => (
        <IndexedModel key={model.id} model={model} />
      ))}
    </div>
  );
});

export const AllModelsTab = (): React.JSX.Element => {
  const cfg = useHfConfig();

  const {
    searchQuery,
    selectedDomain,
    selectedCategory,
    selectedChipsets,
    selectedDevices,
    setSearchQuery,
  } = useModelFilters(cfg);

  const deferredSearchQuery = useDeferredValue(searchQuery);
  const {
    models: indexedModels,
    isLoading: isIndexedModelsLoading,
    isError: isIndexedModelsError,
  } = useIndexedModels();

  const handleSearchChange = ({ target }: ChangeEvent<HTMLInputElement>) => {
    setSearchQuery(target.value);
  };

  const filteredModels = useMemo(() => {
    const platformMatches = filterByPlatform(
      indexedModels,
      selectedChipsets,
      selectedDevices,
    );
    const nameMatches = filterByName(platformMatches, deferredSearchQuery);
    const domainMatches = filterByDomain(nameMatches, selectedDomain);

    return sortModelsByLikes(
      filterBySelectedCategory(domainMatches, selectedCategory),
    );
  }, [
    indexedModels,
    deferredSearchQuery,
    selectedDomain,
    selectedCategory,
    selectedChipsets,
    selectedDevices,
  ]);

  const { pageItems, page, totalPages, setPage } = usePagination(
    filteredModels,
    MODELS_PAGE_SIZE,
  );

  const cardsAreaRef = useRef<HTMLDivElement>(null);

  const handlePageChange = (nextPage: number) => {
    setPage(nextPage);
  };

  return (
    <div className={styles.cardsArea} ref={cardsAreaRef}>
      <div className={styles.searchBar}>
        <SearchBox
          value={searchQuery}
          className={styles.searchBox}
          onChange={handleSearchChange}
          placeholder="Search models"
        />

        <p className={styles.count}>
          {isIndexedModelsLoading ? (
            "Loading models…"
          ) : isIndexedModelsError ? (
            "Unable to load models"
          ) : (
            <>
              <span>{filteredModels.length}</span>{" "}
              {pluralize(filteredModels.length, "Model")} found
            </>
          )}
        </p>
      </div>

      {isIndexedModelsError ? (
        <p className={styles.empty} role="alert">
          Failed to load the model index. Please try again later.
        </p>
      ) : (
        <>
          <ModelResults models={pageItems} isLoading={isIndexedModelsLoading} />
          <Pagination
            page={page}
            totalPages={totalPages}
            onPageChange={handlePageChange}
          />
        </>
      )}
    </div>
  );
};
