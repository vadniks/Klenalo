// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../defs.h"

// Linear vector (dynamically resizable array), queue and stack operations support [deprecated], only works with non-null values

typedef struct Vector Vector;

Vector* vectorCreate(Deallocator nullable deallocator);
Vector* nullable vectorCopy(const Vector* restrict old, Duplicator nullable duplicator);
void vectorAddBack(Vector* restrict vector, void* restrict value); // vectorAdd, stackPush
[[deprecated]] void vectorAddFront(Vector* restrict vector, void* restrict value); // queuePush
void* nullable vectorGet(const Vector* restrict vector, int index);
void vectorSwap(const Vector* restrict vector, int index1, int index2); // swap places items with corresponding indexes - first goes to second's position and v.v.
[[deprecated]] void* nullable vectorPopFirst(Vector* restrict vector); // queuePop // TODO: rename to remove(First|Last)
[[deprecated]] void* nullable vectorPopLast(Vector* restrict vector); // stackPop
void vectorRemove(Vector* restrict vector, int index); // don't use in a loop - ConcurrentModificationException - or each iteration adjust loop counter
[[deprecated]] void* nullable vectorPeekFirst(const Vector* restrict vector); // queuePeek
[[deprecated]] void* nullable vectorPeekLast(const Vector* restrict vector); // stackPeek
int vectorSize(const Vector* restrict vector);
void* nullable vectorBinarySearch(const Vector* restrict vector, const void* restrict key, Comparator comparator);
void vectorQuickSort(Vector* restrict vector, Comparator comparator);
void vectorClear(Vector* restrict vector);
void vectorDestroy(Vector* restrict vector);
