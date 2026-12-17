// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import { useCopyToClipboard } from "@site/src/hooks/useCopyToClipboard.hook";
import clsx from "clsx";
import { Highlight, type PrismTheme } from "prism-react-renderer";
import styles from "./MarkdownCodeBlock.module.css";

type MarkdownCodeBlockProps = {
  code: string;
  language?: string;
};

const LANGUAGE_ALIASES: Record<string, string> = {
  py: "python",
  py3: "python",
  python3: "python",
  sh: "bash",
  shell: "bash",
  console: "bash",
  zsh: "bash",
};

const LANGUAGE_LABELS: Record<string, string> = {
  python: "Python",
  bash: "Bash",
  json: "JSON",
  yaml: "YAML",
  text: "Text",
};

const PYTHON_HINT =
  /^\s*(from\s+[\w.]+\s+import\s|import\s+[\w.]+|def\s+\w+\s*\(|class\s+\w+\s*[(:]|@\w+|print\()/m;
const SHELL_HINT =
  /^\s*(\$\s|pip3?\s|uv\s|git\s|cd\s|export\s|optimum-cli\s|huggingface-cli\s|wget\s|curl\s)/m;

// Built from the model page palette (navy background, energy-blue accents).
const pageTheme: PrismTheme = {
  plain: { color: "#e6edf7", backgroundColor: "#121316" },
  styles: [
    {
      types: ["comment", "prolog", "doctype", "cdata"],
      style: { color: "#7f8db0", fontStyle: "italic" },
    },
    { types: ["keyword", "boolean", "important"], style: { color: "#00c7fd" } },
    { types: ["builtin", "class-name"], style: { color: "#16cfb1" } },
    { types: ["function"], style: { color: "#a5b4fc" } },
    {
      types: ["string", "char", "triple-quoted-string", "attr-value"],
      style: { color: "#b8d96e" },
    },
    { types: ["number", "constant"], style: { color: "#edb200" } },
    { types: ["decorator", "annotation"], style: { color: "#ffb86b" } },
    { types: ["operator", "punctuation"], style: { color: "#9fb3d9" } },
    { types: ["variable", "parameter"], style: { color: "#e6edf7" } },
  ],
};

const resolveLanguage = (
  language: string | undefined,
  code: string,
): string => {
  const normalized = language?.toLowerCase();
  if (normalized && normalized !== "text") {
    return Object.prototype.hasOwnProperty.call(LANGUAGE_ALIASES, normalized)
      ? LANGUAGE_ALIASES[normalized]
      : normalized;
  }

  if (PYTHON_HINT.test(code)) return "python";
  if (SHELL_HINT.test(code)) return "bash";

  return "text";
};

const getLanguageLabel = (language: string): string =>
  Object.prototype.hasOwnProperty.call(LANGUAGE_LABELS, language)
    ? LANGUAGE_LABELS[language]
    : language.toUpperCase();

export const MarkdownCodeBlock = ({
  code,
  language,
}: MarkdownCodeBlockProps) => {
  const { copied, copy } = useCopyToClipboard();
  const resolvedLanguage = resolveLanguage(language, code);

  return (
    <figure className={styles.codeBlock}>
      <figcaption className={styles.header}>
        <span className={styles.language}>
          {getLanguageLabel(resolvedLanguage)}
        </span>
        <button
          type="button"
          className={styles.copyButton}
          onClick={() => void copy(code)}
          aria-label={copied ? "Code copied" : "Copy code"}
        >
          <span aria-live="polite">{copied ? "Copied" : "Copy"}</span>
        </button>
      </figcaption>

      <Highlight theme={pageTheme} code={code} language={resolvedLanguage}>
        {({ className, style, tokens, getLineProps, getTokenProps }) => (
          <pre className={clsx(className, styles.pre)} style={style}>
            <code className={styles.code}>
              {tokens.map((line, lineIndex) => (
                <span
                  key={lineIndex}
                  {...getLineProps({ line, className: styles.line })}
                >
                  {tokens.length > 1 && (
                    <span className={styles.lineNumber} aria-hidden="true">
                      {lineIndex + 1}
                    </span>
                  )}
                  <span className={styles.lineContent}>
                    {line.map((token, tokenIndex) => (
                      <span key={tokenIndex} {...getTokenProps({ token })} />
                    ))}
                  </span>
                </span>
              ))}
            </code>
          </pre>
        )}
      </Highlight>
    </figure>
  );
};
