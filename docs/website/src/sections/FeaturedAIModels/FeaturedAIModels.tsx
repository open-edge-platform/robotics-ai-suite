import useBaseUrl from "@docusaurus/useBaseUrl";
import { IndexedModel } from "@site/src/components/IndexedModel";
import type { IndexModel } from "@site/src/data/models/utils";
import { useIndexedModels } from "@site/src/hooks/useIndexedModels.hook";
import { sortModelsByLikes } from "@site/src/utils/sortModels";
import modelHighlights from "@site/static/models/highlights.json";
import { Link } from "../../components/Link";
import { Section } from "../../components/Section";
import styles from "./FeaturedAIModels.module.css";

const FEATURED_LIMIT = 4;
const FEATURED_CATEGORY = "Physical AI/Robotics";

const selectFeaturedModels = (
  models: IndexModel[],
  limit: number,
): IndexModel[] =>
  sortModelsByLikes(
    models.filter(
      ({ id, category }) =>
        Object.prototype.hasOwnProperty.call(modelHighlights, id) &&
        category.includes(FEATURED_CATEGORY),
    ),
  ).slice(0, limit);

export const FeaturedAIModels = () => {
  const allModelsHref = useBaseUrl("/models/");
  const {
    models: indexedModels,
    isLoading,
    isError,
  } = useIndexedModels();

  const models = selectFeaturedModels(indexedModels, FEATURED_LIMIT);

  return (
    <Section className={styles.container} id="featured-ai-models">
      <Section.Title>Featured AI Models</Section.Title>

      <Section.Description>
        Explore our library of pre-trained models optimized for Intel edge
        hardware. Browse a wide range of robotics use cases, compare performance
        benchmarks, and quickly deploy models on your edge system. Need more
        customization? Fine-tune your model in just a click with Physical AI
        Studio.
      </Section.Description>

      <div className={styles.cards}>
        {isLoading ? (
          <p role="status">Loading featured AI models…</p>
        ) : isError ? (
          <p role="alert">Featured AI models are temporarily unavailable.</p>
        ) : models.length === 0 ? (
          <p>No featured models are available right now.</p>
        ) : (
          models.map((model) => (
            <IndexedModel key={model.id} model={model} className={styles.card} />
          ))
        )}
      </div>

      <Link
        className={styles.exploreMore}
        label="Explore more AI models"
        href={allModelsHref}
      />
    </Section>
  );
};
