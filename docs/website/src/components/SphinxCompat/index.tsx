// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import React from "react";
import Link from "@docusaurus/Link";
import clsx from "clsx";
import styles from "./styles.module.css";

export interface GridProps {
  columns?: number | string;
  children: React.ReactNode;
}

export function Grid({ columns = 2, children }: GridProps) {
  const cols =
    typeof columns === "number"
      ? columns
      : parseInt(String(columns).trim().split(/\s+/).pop() || "2", 10);
  const clamped = Math.min(Math.max(Number.isNaN(cols) ? 2 : cols, 1), 4);
  return (
    <div className={clsx(styles.grid, styles[`cols${clamped}`])}>
      {children}
    </div>
  );
}

export interface GridCardProps {
  title?: string;
  to?: string;
  href?: string;
  imgTop?: string | React.ComponentType<React.SVGProps<SVGSVGElement>>;
  imgAlt?: string;
  textAlign?: "left" | "center" | "right";
  className?: string;
  children?: React.ReactNode;
}

function renderInlineCode(text: string): React.ReactNode {
  if (!text.includes("`")) return text;
  return text.split(/(`[^`]+`)/g).map((part, idx) =>
    part.startsWith("`") && part.endsWith("`") ? (
      <code key={idx}>{part.slice(1, -1)}</code>
    ) : (
      <React.Fragment key={idx}>{part}</React.Fragment>
    ),
  );
}

export function GridCard({
  title,
  to,
  href,
  imgTop,
  imgAlt = "",
  textAlign,
  className,
  children,
}: GridCardProps) {
  const bodyId = React.useId();
  const renderImgTop = () => {
    if (!imgTop) return null;
    if (typeof imgTop === "function") {
      const SvgComponent = imgTop;
      return (
        <div className={styles.cardImageWrapper}>
          <SvgComponent
            className={styles.cardImage}
            role="img"
            aria-label={imgAlt || title || ""}
          />
        </div>
      );
    }
    return (
      <div className={styles.cardImageWrapper}>
        <img src={imgTop} alt={imgAlt} className={styles.cardImage} />
      </div>
    );
  };

  const content = (
    <>
      {renderImgTop()}
      {title && <div className={styles.cardTitle}>{renderInlineCode(title)}</div>}
      {children && <div id={bodyId} className={styles.cardBody}>{children}</div>}
    </>
  );

  const cardClass = clsx(
    styles.card,
    textAlign === "center" && styles.alignCenter,
    (to || href) && styles.clickable,
    className,
  );

  return (
    <div className={cardClass}>
      {(to || href) && (
        <Link
          to={to}
          href={href}
          className={styles.stretchedLink}
            aria-label={title}
            aria-labelledby={!title && children ? bodyId : undefined}
        />
      )}
      {content}
    </div>
  );
}

export interface BadgeProps {
  variant?: "primary" | "info" | "secondary" | "success" | "dark";
  children: React.ReactNode;
}

export function Badge({ variant = "primary", children }: BadgeProps) {
  return (
    <span className={clsx(styles.badge, styles[`badge_${variant}`])}>
      {children}
    </span>
  );
}
