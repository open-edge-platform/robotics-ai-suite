// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import Link from "@docusaurus/Link";
import useBaseUrl from "@docusaurus/useBaseUrl";
import { IndexModel } from "@site/src/data/models/utils";
import modelHighlights from "@site/static/models/highlights.json";
import { ModelThumbnail } from "../ModelThumbnail/ModelThumbnail";
import { getModelThumbnail } from "../ModelThumbnail/utils";
import styles from "./styles.module.css";
import { DEFAULT_TAG, TAG_STYLES } from "./util";

type IndexedModelProps = {
  model: IndexModel;
  className?: string;
};

const highlights: Partial<Record<string, { highlight: string }>> =
  modelHighlights;

const TagBadge = ({ label }: { label: string }) => {
  const tag = TAG_STYLES[label] ?? DEFAULT_TAG;
  return (
    <span
      className={styles.tagBadge}
      style={{ color: tag.color, border: `var(--size-1) solid ${tag.border}` }}
    >
      {label}
    </span>
  );
};

export const IndexedModel = ({ model, className = "" }: IndexedModelProps) => {
  const rawId = model.id.split("/").pop() ?? "";
  const modelHref = useBaseUrl(`/models/${encodeURIComponent(model.id)}`);
  const thumbnailSrc = useBaseUrl(
    getModelThumbnail(model.id, model.pipelineTag),
  );
  const description = highlights[model.id]?.highlight ?? model.summary;
  const modelTags = [...new Set([...model.domains, ...model.modelTypes])];

  return (
    <Link to={modelHref} className={`${styles.card} ${className}`}>
      <div className={styles.cardImageWrap}>
        <span className={styles.imageFrame}>
          <ModelThumbnail
            alt={rawId}
            modelName={model.id}
            src={thumbnailSrc}
            className={styles.cardImage}
          />
        </span>

        <div className={styles.cardTags}>
          {modelTags.map((label) => (
            <TagBadge key={label} label={label} />
          ))}
        </div>
      </div>
      <div className={styles.cardBody}>
        <h3 className={styles.cardTitle}>{rawId}</h3>
        <p className={styles.cardRepository}>{model.id}</p>
        {description && <p className={styles.cardDesc}>{description}</p>}
      </div>
    </Link>
  );
};
