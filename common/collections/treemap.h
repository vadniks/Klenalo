// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../defs.h"

// Red-Black Tree (self-balancing binary search tree), only works with non-null and unique values

typedef struct Treemap Treemap;
typedef struct TreemapIterator TreemapIterator;

Treemap* treemapCreate(Deallocator nullable deallocator);
int treemapCount(const Treemap* restrict map);
int treemapIteratorSize(const Treemap* restrict map);
void treemapInsert(Treemap* restrict map, ulong key, void* restrict value);
void* nullable treemapSearchKey(const Treemap* restrict map, ulong key);
void* nullable treemapSearchMinOrMax(const Treemap* restrict map, bool minOrMax, ulong* nullable restrict key);
void treemapDelete(Treemap* restrict map, ulong key);
void treemapIterateBegin(Treemap* restrict map, TreemapIterator* restrict iterator);
#define treemapIterateBegin(x, y) treemapIterateBegin(x, (y = xalloca2(treemapIteratorSize(x))))
void* nullable treemapIterate(TreemapIterator* restrict iterator); // assumed readonly - don't do any write operations while iterating, iteration involves mutex read-locking
void treemapIterateEnd(TreemapIterator* restrict iterator);
void treemapDestroy(Treemap* restrict map);
