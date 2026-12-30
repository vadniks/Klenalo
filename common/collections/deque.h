// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../defs.h"

// Doubly linked list, queue and stack, only works with non-null values

typedef struct Deque Deque;

Deque* dequeCreate(Deallocator nullable deallocator); // if the deallocator isn't null then use it as free alternative, do nothing otherwise
void dequePushBack(Deque* restrict deque, void* restrict value);
#define dequeStackPush dequePushBack
void dequePushFront(Deque* restrict deque, void* restrict value);
#define dequeQueuePush dequePushFront
int dequeSize(const Deque* restrict deque);
void* nullable dequePopFirst(Deque* restrict deque, bool delete); // if delete then free the value and return null
#define dequeQueuePop dequePopFirst
void* nullable dequePopLast(Deque* restrict deque, bool delete);
#define dequeStackPop dequePopLast
void* nullable dequePeekFirst(const Deque* restrict deque);
#define dequeQueuePeek dequePeekFirst
void* nullable dequePeekLast(const Deque* restrict deque);
#define dequeStackPeek dequePeekLast
void dequeueMergeSort(Deque* restrict deque, Comparator comparator);
void* nullable dequeBinarySearch(const Deque* restrict deque, const void* restrict key, Comparator comparator);
void dequeClear(Deque* restrict deque);
void dequeDestroy(Deque* restrict deque);
