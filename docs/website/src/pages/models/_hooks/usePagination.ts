// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

import { useUrlQueryParam } from "@site/src/hooks/useUrlQueryParam.hook";
import { useMemo } from "react";
import { PAGE_PARAM } from "./utils";

export type UsePaginationResult<T> = {
  pageItems: T[];
  page: number;
  totalPages: number;
  totalItems: number;
  firstItemIndex: number;
  lastItemIndex: number;
  hasPrev: boolean;
  hasNext: boolean;
  setPage: (page: number) => void;
};

export const usePagination = <T>(
  items: T[],
  pageSize: number,
): UsePaginationResult<T> => {
  const { value, setValue } = useUrlQueryParam(PAGE_PARAM);

  const totalItems = items.length;
  const totalPages = Math.max(1, Math.ceil(totalItems / pageSize));

  const parsed = Number.parseInt(value ?? "", 10);
  const requested = Number.isFinite(parsed) ? parsed : 1;
  const page = Math.min(Math.max(requested, 1), totalPages);

  const pageItems = useMemo(
    () => items.slice((page - 1) * pageSize, page * pageSize),
    [items, page, pageSize],
  );

  const setPage = (next: number) => {
    const clamped = Math.min(Math.max(next, 1), totalPages);
    setValue(clamped === 1 ? undefined : String(clamped));
  };

  return {
    pageItems,
    page,
    totalPages,
    totalItems,
    firstItemIndex: totalItems === 0 ? 0 : (page - 1) * pageSize + 1,
    lastItemIndex: Math.min(page * pageSize, totalItems),
    hasPrev: page > 1,
    hasNext: page < totalPages,
    setPage,
  };
};
