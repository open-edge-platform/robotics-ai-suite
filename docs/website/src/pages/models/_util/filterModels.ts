import { IndexModel } from "@site/src/data/models/utils";
import compatibility from "@site/static/models/compatibility.json";
import { ALL_DOMAINS } from "../_hooks/utils";

const modelPlatforms: Record<string, Record<string, string[]>> = compatibility;

export const filterByPlatform = <T extends { id: string }>(
  models: T[],
  selectedChipsets: string[],
  selectedDevices: string[] = [],
): T[] => {
  if (selectedChipsets.length === 0 && selectedDevices.length === 0)
    return models;

  return models.filter(({ id }) =>
    Object.entries(modelPlatforms[id] ?? {}).some(
      ([platform, devices]) =>
        (selectedChipsets.length === 0 ||
          selectedChipsets.some(
            (chipset) => chipset.toUpperCase() === platform,
          )) &&
        (selectedDevices.length === 0 ||
          selectedDevices.some((device) =>
            devices.includes(device.toUpperCase()),
          )),
    ),
  );
};

export const filterByName = (
  models: IndexModel[],
  searchQuery: string,
): IndexModel[] => {
  const query = searchQuery.trim().toLowerCase();
  if (!query) return models;

  return models.filter(({ id }) => id.toLowerCase().includes(query));
};

export const filterByDomain = (
  models: IndexModel[],
  selectedDomain: string,
): IndexModel[] => {
  if (selectedDomain === "" || selectedDomain === ALL_DOMAINS) return models;

  return models.filter(({ queryDomain, queryDomains }) =>
    (queryDomains ?? [queryDomain]).includes(selectedDomain),
  );
};

export const filterBySelectedCategory = (
  models: IndexModel[],
  selectedCategory?: string,
): IndexModel[] => {
  if (!selectedCategory) return models;

  return models.filter(({ modelType = "", modelTypes }) =>
    (modelTypes ?? [modelType]).some((value) => value.includes(selectedCategory)),
  );
};
