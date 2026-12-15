// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import Link from "@docusaurus/Link";
import type { PropSidebarBreadcrumbsItem } from "@docusaurus/plugin-content-docs";
import {
  useActiveDocContext,
  useSidebarBreadcrumbs,
} from "@docusaurus/plugin-content-docs/client";
import { ThemeClassNames } from "@docusaurus/theme-common";
import { useHomePageRoute } from "@docusaurus/theme-common/internal";
import { translate } from "@docusaurus/Translate";
import HomeBreadcrumbItem from "@theme/DocBreadcrumbs/Items/Home";
import DocBreadcrumbsStructuredData from "@theme/DocBreadcrumbs/StructuredData";
import clsx from "clsx";
import type { ReactNode } from "react";

import styles from "./styles.module.css";

const PRODUCT_BREADCRUMB_LABELS: Record<string, string> = {
  physicalAiStudioSidebar: "Physical AI Studio",
  physicalAiTrainingSidebar: "Physical AI Learning",
  physicalAiRuntimeSidebar: "Physical AI Runtime",
};

function BreadcrumbsItemLink({
  children,
  href,
  isLast,
}: {
  children: ReactNode;
  href: string | undefined;
  isLast: boolean;
}) {
  const className = "breadcrumbs__link";
  if (isLast) {
    return <span className={className}>{children}</span>;
  }
  return href ? (
    <Link className={className} href={href}>
      <span>{children}</span>
    </Link>
  ) : (
    <span className={className}>{children}</span>
  );
}

function BreadcrumbsItem({
  children,
  active,
}: {
  children: ReactNode;
  active?: boolean;
}) {
  return (
    <li
      className={clsx("breadcrumbs__item", {
        "breadcrumbs__item--active": active,
      })}
    >
      {children}
    </li>
  );
}

export default function DocBreadcrumbs() {
  const sidebarBreadcrumbs = useSidebarBreadcrumbs();
  const homePageRoute = useHomePageRoute();
  const { activeDoc, activeVersion } = useActiveDocContext(undefined);

  if (!sidebarBreadcrumbs) {
    return null;
  }

  let breadcrumbs: PropSidebarBreadcrumbsItem[] = sidebarBreadcrumbs;
  const sidebarId = activeDoc?.sidebar;
  const productLabel = sidebarId ? PRODUCT_BREADCRUMB_LABELS[sidebarId] : undefined;

  if (productLabel && sidebarId) {
    const rootHref = activeVersion?.sidebars?.[sidebarId]?.link?.path;
    const alreadyStartsWithProduct =
      breadcrumbs.length > 0 &&
      ((rootHref != null && breadcrumbs[0].href === rootHref) ||
        breadcrumbs[0].label === productLabel);

    if (!alreadyStartsWithProduct) {
      breadcrumbs = [
        {
          type: "link",
          label: productLabel,
          href: rootHref ?? "",
        },
        ...breadcrumbs,
      ];
    }
  }

  return (
    <>
      <DocBreadcrumbsStructuredData breadcrumbs={breadcrumbs} />
      <nav
        className={clsx(
          ThemeClassNames.docs.docBreadcrumbs,
          styles.breadcrumbsContainer,
        )}
        aria-label={translate({
          id: "theme.docs.breadcrumbs.navAriaLabel",
          message: "Breadcrumbs",
          description: "The ARIA label for the breadcrumbs",
        })}
      >
        <ul className="breadcrumbs">
          {homePageRoute && <HomeBreadcrumbItem />}
          {breadcrumbs.map((item, idx) => {
            const isLast = idx === breadcrumbs.length - 1;
            const href =
              item.type === "category" && item.linkUnlisted
                ? undefined
                : item.href;
            return (
              <BreadcrumbsItem key={idx} active={isLast}>
                <BreadcrumbsItemLink href={href} isLast={isLast}>
                  {item.label}
                </BreadcrumbsItemLink>
              </BreadcrumbsItem>
            );
          })}
        </ul>
      </nav>
    </>
  );
}
