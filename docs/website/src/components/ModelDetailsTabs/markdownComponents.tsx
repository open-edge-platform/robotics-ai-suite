// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import { isValidElement, type ReactNode } from "react";
import type { Components } from "react-markdown";
import remarkGfm from "remark-gfm";
import { MarkdownCodeBlock } from "./MarkdownCodeBlock";
import styles from "./styles.module.css";

type CodeElementProps = { className?: string; children?: ReactNode };

const LANGUAGE_PREFIX = "language-";
const EXTERNAL_URL = /^https?:\/\//i;

export const remarkPlugins = [remarkGfm];

const getLanguage = (className = ""): string | undefined =>
  className
    .split(" ")
    .find((name) => name.startsWith(LANGUAGE_PREFIX))
    ?.slice(LANGUAGE_PREFIX.length);

const toCodeString = (children: ReactNode): string =>
  String(children ?? "").replace(/\n$/, "");

const isExternalUrl = (href = ""): boolean => EXTERNAL_URL.test(href);

// The page header already owns the h1, so README headings shift down one level.
export const markdownComponents: Components = {
  pre: ({ children }) => {
    if (!isValidElement<CodeElementProps>(children)) {
      return <pre>{children}</pre>;
    }
    const { className, children: code } = children.props;
    return (
      <MarkdownCodeBlock
        code={toCodeString(code)}
        language={getLanguage(className)}
      />
    );
  },
  a: ({ node: _node, href, ...props }) =>
    isExternalUrl(href) ? (
      <a href={href} target="_blank" rel="noopener noreferrer" {...props} />
    ) : (
      <a href={href} {...props} />
    ),
  h1: ({ node: _node, ...props }) => <h2 {...props} />,
  h2: ({ node: _node, ...props }) => <h3 {...props} />,
  h3: ({ node: _node, ...props }) => <h4 {...props} />,
  h4: ({ node: _node, ...props }) => <h5 {...props} />,
  h5: ({ node: _node, ...props }) => <h6 {...props} />,
  table: ({ node: _node, ...props }) => (
    <div className={styles.tableWrapper}>
      <table {...props} />
    </div>
  ),
  img: ({ node: _node, alt = "", ...props }) => (
    <img alt={alt} loading="lazy" {...props} />
  ),
};
