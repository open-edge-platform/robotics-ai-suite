// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import styles from "./ClickableWrapper.module.css";

export const replaceSvgLink = (link: SVGAElement) => {
  const href = link.getAttributeNS("http://www.w3.org/1999/xlink", "href");
  if (href === null) return null;

  const group = document.createElementNS("http://www.w3.org/2000/svg", "g");
  for (const attribute of Array.from(link.attributes)) {
    if (attribute.name !== "xlink:href") {
      group.setAttributeNS(
        attribute.namespaceURI,
        attribute.name,
        attribute.value,
      );
    }
  }

  group.setAttribute("data-clickable-href", href);
  group.setAttribute("role", "button");
  group.setAttribute("tabindex", "0");
  group.classList.add(styles.clickable);

  while (link.firstChild) {
    group.appendChild(link.firstChild);
  }

  link.replaceWith(group);

  return { link, group };
};
