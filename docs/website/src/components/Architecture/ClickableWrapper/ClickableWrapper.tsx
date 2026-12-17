// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import {
  type KeyboardEvent,
  type MouseEvent,
  type ReactElement,
  useEffect,
  useRef,
} from "react";

import { replaceSvgLink } from "./util";

type ClickableWrapperProps = {
  onSelected: (value: string, element: SVGGElement) => void;
  children: ReactElement;
};

const removeSvgPrefix = (text: string) => text.replace(/svg:\/\//g, "");

export const ClickableWrapper = ({
  children,
  onSelected,
}: ClickableWrapperProps) => {
  const containerRef = useRef<HTMLSpanElement>(null);

  useEffect(() => {
    const replacements: { link: SVGAElement; group: SVGGElement }[] = [];
    const container = containerRef.current;

    container?.querySelectorAll<SVGAElement>("svg a").forEach((link) => {
      const replacement = replaceSvgLink(link);
      if (replacement) {
        replacements.push(replacement);
      }
    });

    return () => {
      replacements.forEach(({ link, group }) => {
        while (group.firstChild) {
          link.appendChild(group.firstChild);
        }

        group.replaceWith(link);
      });
    };
  }, [children]);

  const selectLink = (target: EventTarget) => {
    if (!(target instanceof Element)) {
      return false;
    }

    const group = target.closest<SVGGElement>("g[data-clickable-href]");
    if (!group || !containerRef.current?.contains(group)) {
      return false;
    }

    const href = group.dataset.clickableHref;
    if (href) {
      onSelected(removeSvgPrefix(href), group);
    }
    return true;
  };

  const handleClick = (event: MouseEvent<HTMLSpanElement>) => {
    if (selectLink(event.target)) {
      event.stopPropagation();
    }
  };

  const handleKeyDown = (event: KeyboardEvent<HTMLSpanElement>) => {
    if (event.key !== "Enter" && event.key !== " ") return;

    if (selectLink(event.target)) {
      event.preventDefault();
      event.stopPropagation();
    }
  };

  return (
    <span
      ref={containerRef}
      style={{ display: "contents" }}
      onClick={handleClick}
      onKeyDown={handleKeyDown}
    >
      {children}
    </span>
  );
};
