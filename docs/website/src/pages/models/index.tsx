import { SuiteHero } from "@site/src/components/SuiteHero";
import { Tab, Tabs } from "@site/src/components/Tabs";
import { useHfConfig } from "@site/src/data/models/useHfConfig";
import { useUrlQueryParam } from "@site/src/hooks/useUrlQueryParam.hook";
import Layout from "@theme/Layout";
import clsx from "clsx";
import React from "react";
import { FiltersSidebarLayout } from "./_FiltersSidebarLayout/FiltersSidebarLayout";
import { AllModelsTab } from "./_tabs/AllModelsTab";
import styles from "./index.module.css";

export default function Models(): React.JSX.Element {
  const cfg = useHfConfig();

  const { value: initialActiveTabId, setValue: setTabInUrl } =
    useUrlQueryParam("tab");

  const handleTabChange = (tabId: string) => {
    setTabInUrl(tabId);
  };

  return (
    <Layout
      title="AI Models"
      description="AI models for the Intel Robotics AI Suite."
    >
      <div className={styles.page}>
        <SuiteHero>
          <div className={clsx(styles.heroContent, "container")}>
            <h1 className={styles.heroTitle}>AI Models</h1>
            <p className={styles.heroText}>
              From training to deployment, robot policies can be developed with
              PyTorch and Physical AI Studio and seamlessly deployed with
              OpenVINO™. Intel® hardware provides flexible execution across
              integrated GPUs for balanced performance and energy efficiency,
              NPUs for ultra-low-power operation, and discrete GPUs for
              demanding, high-performance workloads
            </p>
          </div>
        </SuiteHero>

        <main className={styles.main}>
          <div className={clsx(styles.container, "container")}>
            <Tabs
              className={styles.tabs}
              initialActiveTabId={initialActiveTabId}
              onTabChange={handleTabChange}
            >
              <Tab title="All Models">
                <FiltersSidebarLayout cfg={cfg}>
                  <AllModelsTab />
                </FiltersSidebarLayout>
              </Tab>
              {/* TODO: restore once benchmarks are available
              <Tab title="Benchmarks">
                <FiltersSidebarLayout cfg={cfg}>
                  <BenchmarksTab />
                </FiltersSidebarLayout>
              </Tab> */}
            </Tabs>
          </div>
        </main>
      </div>
    </Layout>
  );
}
