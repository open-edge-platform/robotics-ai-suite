import React from "react";
import { useModelFilters } from "../_hooks/useModelFilters";
import styles from "./FiltersSidebar.module.css";
import { ModelCategories } from "./ModelCategories";
import { PlatformCategories } from "./PlatformCategories";
import { HfConfig } from "@site/src/data/models/utils";
import { DEVICES, type Device } from "@site/src/data/models/hardware";

type FiltersSidebarProps = {
  cfg: HfConfig;
};

export const FiltersSidebar = ({
  cfg,
}: FiltersSidebarProps): React.JSX.Element => {
  const {
    hasActiveFilters,
    selectedDomain,
    selectedChipsets,
    selectedCategory,
    selectedDevices,
    availableDevices,
    toggleDevice,
    toggleChipset,
    setSelectedDomain,
    clearFilters,
    setSelectedCategory,
  } = useModelFilters(cfg);

  return (
    <aside className={styles.sidebar}>
      <div className={styles.filterHeader}>
        <span className={styles.filterLabel}>Filter by</span>
        <button
          type="button"
          onClick={clearFilters}
          disabled={!hasActiveFilters}
          className={styles.clearBtn}
        >
          Clear filters
        </button>
      </div>

      <PlatformCategories
        items={cfg.chipsets.map((chipset) => ({
          value: chipset.alias,
          label: chipset.label,
        }))}
        selectedItems={selectedChipsets}
        onSelectionChange={toggleChipset}
      />

      <PlatformCategories
        title="Device"
        showTier={false}
        items={DEVICES.map((device) => ({
          value: device,
          label: device,
          disabled: !availableDevices.includes(device),
        }))}
        selectedItems={selectedDevices}
        onSelectionChange={(device) => toggleDevice(device as Device)}
      />

      <ModelCategories
        domains={cfg.domains}
        onToggle={setSelectedDomain}
        selectedDomain={selectedDomain}
        selectedCategory={selectedCategory}
        onCategoryToggle={setSelectedCategory}
      />
    </aside>
  );
};
