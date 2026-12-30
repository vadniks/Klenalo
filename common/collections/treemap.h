// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../defs.h"

// Red-Black Tree (self-balancing binary search tree), only works with non-null and unique values

typedef struct Treemap Treemap;
typedef struct TreemapIterator TreemapIterator;
typedef struct {int depth; bool leftOrRight; bool redOrBlack;} TreemapNodeInfo;

Treemap* treemapCreate(Deallocator nullable deallocator);
int treemapCount(const Treemap* restrict map);
int treemapIteratorSize(const Treemap* restrict map);
Treemap* treemapCopy(const Treemap* restrict map, Duplicator duplicator);
void treemapPrint(const Treemap* restrict map);
void* nullable treemapInsert(Treemap* restrict map, ulong key, void* restrict value); // returns the previously inserted value it any and discards the new value, returns null and inserts the value otherwise
void* nullable treemapSearchKey(const Treemap* restrict map, ulong key);
void* nullable treemapSearchMinOrMax(const Treemap* restrict map, bool minOrMax, ulong* nullable restrict key);
void treemapRemove(Treemap* restrict map, ulong key);
void treemapIterateBegin(Treemap* restrict map, TreemapIterator* restrict iterator);
#define treemapIterateBegin(x, y) treemapIterateBegin(x, (y = xalloca2(treemapIteratorSize(x))))
void* nullable treemapIterate(TreemapIterator* restrict iterator, TreemapNodeInfo* nullable restrict nodeInfo); // iterates in order, assumed readonly - don't do any write operations while iterating
void treemapIterateEnd(TreemapIterator* restrict iterator);
void treemapDestroy(Treemap* restrict map); // destroys all the nodes inside as well (with the values if the deallocator is supplied)
