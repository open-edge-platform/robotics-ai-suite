import { IndexModelDetails } from "@site/src/data/models/utils";
import { useUrlQueryParam } from "@site/src/hooks/useUrlQueryParam.hook";
import ReactMarkdown from "react-markdown";
import { Architecture } from "../Architecture/Architecture";
import { Tab, Tabs } from "../Tabs";
import { markdownComponents, remarkPlugins } from "./markdownComponents";
import styles from "./styles.module.css";

type ModelDetailsTabsProps = {
  model: IndexModelDetails;
};

export const ModelDetailsTabs = ({ model }: ModelDetailsTabsProps) => {
  const { value: initialActiveTabId, setValue: setTabInUrl } =
    useUrlQueryParam("tab");

  const handleTabChange = (tabId: string) => {
    setTabInUrl(tabId);
  };

  return (
    <Tabs
      className={styles.tabs}
      initialActiveTabId={initialActiveTabId}
      onTabChange={handleTabChange}
    >
      <Tab title="Quick Start" id="quick-start">
        {model.payload ? (
          <div className={styles.quickStart}>
            <ReactMarkdown
              remarkPlugins={remarkPlugins}
              components={markdownComponents}
              skipHtml
            >
              {model.payload}
            </ReactMarkdown>
          </div>
        ) : (
          <p className={styles.empty}>Quick start guide coming soon.</p>
        )}
      </Tab>

      {Boolean(model.modelGalleryId) && (
        <Tab title="Architecture" id="architecture">
          <Architecture model={model} />
        </Tab>
      )}

      {/*

      TODO: add benchmark tab once benchmarks are available

      <Tab title="Benchmark" id="benchmark">
        <ModelBenchmarks slug={model.id} />
      </Tab> */}
    </Tabs>
  );
};
