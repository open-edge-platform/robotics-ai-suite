import { HfConfig } from "@site/src/data/models/utils";
import { getAvailableDevices, type Device } from "@site/src/data/models/hardware";
import { useUrlQueryParam } from "@site/src/hooks/useUrlQueryParam.hook";
import { useEffect, useMemo } from "react";
import { ALL_DOMAINS, CHIPSETS_NONE, PAGE_PARAM } from "./utils";

export type UseModelFiltersResult = {
  searchQuery: string;
  selectedDomain: string;
  selectedDomainTag: string | undefined;
  selectedCategory: string | undefined;
  selectedChipsets: string[];
  selectedDevices: Device[];
  availableDevices: Device[];
  hasActiveFilters: boolean;
  setSearchQuery: (query: string) => void;
  setSelectedDomain: (domain: string | undefined) => void;
  setSelectedCategory: (category: string | undefined) => void;
  toggleChipset: (chipset: string) => void;
  toggleDevice: (device: Device) => void;
  clearFilters: () => void;
};

export const useModelFilters = (cfg: HfConfig): UseModelFiltersResult => {
  const { value: searchQueryParam, setValue: setSearchQueryParam } =
    useUrlQueryParam("search");

  const { value: selectedDomainParam, setValue: setSelectedDomainParam } =
    useUrlQueryParam("domain");

  const { value: selectedChipsetsParam, setValue: setSelectedChipsetsParam } =
    useUrlQueryParam("chipsets");

  const { value: selectedCategoryParam, setValue: setSelectedCategoryParam } =
    useUrlQueryParam("category");

  const { value: selectedDevicesParam, setValue: setSelectedDevicesParam } =
    useUrlQueryParam("devices");

  const { setValue: setPageParam } = useUrlQueryParam(PAGE_PARAM);

  const searchQuery = searchQueryParam ?? "";
  const allChipsetAliases = cfg.chipsets.map(({ alias }) => alias);
  const allChipsetAliasSet = new Set(allChipsetAliases);

  const selectedDomain =
    selectedDomainParam && selectedDomainParam !== ALL_DOMAINS
      ? selectedDomainParam
      : ALL_DOMAINS;

  const selectedChipsets = useMemo(() => {
    if (!selectedChipsetsParam) {
      return [];
    }
    if (selectedChipsetsParam === CHIPSETS_NONE) {
      return [];
    }
    const fromParam = selectedChipsetsParam
      .split(",")
      .filter((alias) => allChipsetAliasSet.has(alias));
    return Array.from(new Set(fromParam));
  }, [selectedChipsetsParam, allChipsetAliases, allChipsetAliasSet]);

  const availableDevices = getAvailableDevices(
    selectedChipsets.length > 0 ? selectedChipsets : allChipsetAliases,
  );
  const selectedDevices = availableDevices.filter((device) =>
    selectedDevicesParam?.split(",").includes(device.toLowerCase()),
  );
  const encodedDevices = selectedDevices.map((device) => device.toLowerCase()).join(",") || undefined;

  useEffect(() => {
    if (selectedDevicesParam !== encodedDevices) {
      setSelectedDevicesParam(encodedDevices);
      setPageParam(undefined);
    }
  }, [selectedDevicesParam, encodedDevices]);

  const hasActiveFilters =
    selectedDomain !== ALL_DOMAINS ||
    selectedChipsets.length > 0 ||
    selectedDevices.length > 0 ||
    Boolean(selectedCategoryParam) ||
    Boolean(searchQuery.trim());

  const encodeChipsets = (chipsets: string[]): string | undefined => {
    if (chipsets.length === 0) {
      return undefined;
    }
    return allChipsetAliases
      .filter((alias) => chipsets.includes(alias))
      .join(",");
  };

  const selectedCategory = selectedCategoryParam ?? undefined;

  const setSelectedCategory = (category: string | undefined) => {
    setSelectedCategoryParam(category ?? undefined);
    setPageParam(undefined);
  };

  const setSearchQuery = (query: string) => {
    setSearchQueryParam(query.trim() ? query : undefined);
    setPageParam(undefined);
  };

  const setSelectedDomain = (domain: string | undefined) => {
    setSelectedDomainParam(domain === ALL_DOMAINS ? undefined : domain);
    setPageParam(undefined);
  };

  const toggleChipset = (chipset: string) => {
    const next = selectedChipsets.includes(chipset)
      ? selectedChipsets.filter((v) => v !== chipset)
      : [...selectedChipsets, chipset];
    setSelectedChipsetsParam(encodeChipsets(next));
    const nextDevices = getAvailableDevices(next.length > 0 ? next : allChipsetAliases);
    setSelectedDevicesParam(
      selectedDevices.filter((device) => nextDevices.includes(device))
        .map((device) => device.toLowerCase()).join(",") || undefined,
    );
    setPageParam(undefined);
  };

  const toggleDevice = (device: Device) => {
    if (!availableDevices.includes(device)) return;
    const next = selectedDevices.includes(device)
      ? selectedDevices.filter((value) => value !== device)
      : [...selectedDevices, device];
    setSelectedDevicesParam(next.map((value) => value.toLowerCase()).join(",") || undefined);
    setPageParam(undefined);
  };

  const clearFilters = () => {
    setSelectedDomainParam(undefined);
    setSelectedChipsetsParam(undefined);
    setSelectedDevicesParam(undefined);
    setSelectedCategoryParam(undefined);
    setSearchQueryParam(undefined);
    setPageParam(undefined);
  };

  return {
    searchQuery,
    selectedDomain,
    selectedDomainTag:
      selectedDomain === ALL_DOMAINS ? undefined : selectedDomain,
    selectedCategory,
    selectedChipsets,
    selectedDevices,
    availableDevices,
    hasActiveFilters,
    setSearchQuery,
    setSelectedDomain,
    setSelectedCategory,
    toggleChipset,
    toggleDevice,
    clearFilters,
  };
};
