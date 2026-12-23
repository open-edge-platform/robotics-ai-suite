// SPDX-FileCopyrightText: (C) 2026 Intel Corporation
// SPDX-License-Identifier: Apache-2.0

export const sortModelsByLikes = <T extends { id: string; likes?: number }>(
  models: readonly T[],
): T[] =>
  [...models].sort(
    (a, b) => (b.likes ?? 0) - (a.likes ?? 0) || a.id.localeCompare(b.id),
  );
