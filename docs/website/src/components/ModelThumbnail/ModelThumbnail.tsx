// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import useBaseUrl from "@docusaurus/useBaseUrl";
import { useState } from "react";
import styles from "./styles.module.css";
import { clsx } from "clsx";
import { getUnknownCategoryThumbnail } from "./utils";

type ModelThumbnailProps = {
  src: string;
  alt: string;
  modelName?: string;
  className?: string;
};

export const ModelThumbnail = ({
  src,
  alt,
  modelName = alt,
  className,
}: ModelThumbnailProps) => {
  const fallbackSrc = useBaseUrl(getUnknownCategoryThumbnail(modelName));
  const [imageState, setImageState] = useState<{
    src: string;
    status: "loaded" | "error";
  } | null>(null);

  const isError = imageState?.src === src && imageState.status === "error";
  const isFetching = Boolean(src) && imageState?.src !== src;

  const handleLoad = () => {
    if (!isError) setImageState({ src, status: "loaded" });
  };

  const handleError = () => {
    setImageState({ src, status: "error" });
  };

  return (
    <div className={clsx(className)}>
      {isFetching && (
        <span className={styles.spinnerWrap} aria-hidden="true">
          <span className={styles.spinner} />
        </span>
      )}
      <img
        alt={alt}
        src={isError ? fallbackSrc : src}
        onLoad={handleLoad}
        onError={handleError}
        className={clsx(styles.image, { [styles.imageHidden]: isFetching })}
      />
    </div>
  );
};
