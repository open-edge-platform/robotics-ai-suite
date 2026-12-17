import { useLocation } from "@docusaurus/router";
import {
  indexedModelQueryOptions,
  latestSnapshotQueryOptions,
} from "@site/src/data/models/queryOptions";
import { useQuery } from "@tanstack/react-query";
import Layout from "@theme/Layout";
import { Divider } from "../Divider";

import useBaseUrl from "@docusaurus/useBaseUrl";
import ModelsPage from "@site/src/pages/models";
import clsx from "clsx";
import Link from "../Link";
import { ModelBreadcrumbs } from "../ModelBreadcrumbs";
import { ModelDetailsTabs } from "../ModelDetailsTabs";
import { ModelLinks } from "../ModelLinks";
import { ModelThumbnail } from "../ModelThumbnail/ModelThumbnail";
import { getModelThumbnail } from "../ModelThumbnail/utils";
import { TechnicalDetails } from "../TechnicalDetails";
import styles from "./styles.module.css";

const modelIdFromPath = (pathname: string) => {
  const modelPath = pathname.split("/models/").at(-1)?.replace(/\/+$/, "") ?? "";
  try {
    return decodeURIComponent(modelPath);
  } catch {
    return modelPath;
  }
};

// With `trailingSlash: true` the models list is emitted as the static file
// `models/index.html`, which the catch-all `/models/:slug` route also matches
// (slug === "index.html"). Treat that (and a bare `/models`) as the list page.
const isModelsIndexSlug = (slug: string) =>
  slug === "" || slug === "index" || slug === "index.html";

export default function ModelDetail() {
  const location = useLocation();
  const slug = modelIdFromPath(location.pathname);
  const isIndex = isModelsIndexSlug(slug);

  const {
    data: latestSnapshot,
    isError: isLatestSnapshotError,
    isLoading: isLatestSnapshotLoading,
  } = useQuery(latestSnapshotQueryOptions());

  const {
    data: model,
    isError,
    isLoading,
  } = useQuery({
    ...indexedModelQueryOptions(slug, latestSnapshot?.snapshot),
    enabled: Boolean(slug && latestSnapshot?.snapshot) && !isIndex,
  });

  const thumbnailSrc = useBaseUrl(
    getModelThumbnail(model?.id ?? slug, model?.pipelineTag),
  );

  if (isIndex) {
    return <ModelsPage />;
  }

  if (isLatestSnapshotError || isError) {
    return (
      <Layout
        title={slug}
        description={`AI model: ${slug}`}
        wrapperClassName={styles.layoutBackground}
      >
        <main className="container margin-vert--xl">
          <p className={styles.error}>Failed to load this model.</p>
          <ModelBreadcrumbs modelName={slug} />
        </main>
      </Layout>
    );
  }

  if (isLatestSnapshotLoading || isLoading || !model) {
    return (
      <Layout
        title={slug}
        description={`AI model: ${slug}`}
        wrapperClassName={styles.layoutBackground}
      >
        <main className="container margin-vert--xl">
          <p>Loading...</p>
        </main>
      </Layout>
    );
  }

  return (
    <Layout
      title={slug}
      description={`AI model: ${slug}`}
      wrapperClassName={styles.layoutBackground}
    >
      <main
        className={clsx("container", "margin-vert--xl", styles.heroContent)}
      >
        <ModelBreadcrumbs modelName={model.id} />
        <div className={styles.content}>
          <div>
            <header className={styles.header}>
              <h1 className={styles.title}>{model.id}</h1>

              <div className={styles.badges}>
                {model.category && (
                  <span className={styles.badge}>{model.category}</span>
                )}

                {model.collection.map((type) => (
                  <span key={type} className={styles.badgeSecondary}>
                    {type}
                  </span>
                ))}

              </div>
            </header>
          </div>

          <div>
            <ModelThumbnail
              src={thumbnailSrc}
              modelName={model.id}
              className={styles.taskImage}
              alt={`${model.id} task illustration`}
            />
          </div>
        </div>
        <ModelDetailsTabs model={model} />
        <Divider />
        <ModelLinks model={model} />
        <Divider />
        <TechnicalDetails model={model} />

        {model.baseModel.length > 0 && (
          <>
            <h2 className={styles.relatedModelsTitle}>Related models</h2>

            <div className={styles.relatedModels}>
              {model.baseModel.map((base) => (
                <div key={base}>
                  <Link
                    href={`https://huggingface.co/${base}`}
                    label={base}
                    className={styles.exploreMoreLink}
                  />
                </div>
              ))}
            </div>
          </>
        )}
      </main>
    </Layout>
  );
}
