// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "deque.h"

typedef struct Node {
    struct Node* nullable restrict prev, * nullable restrict next;
    void* restrict value;
} Node;

struct Deque {
    const Deallocator nullable deallocator;
    Node* nullable restrict head, * nullable restrict tail;
    int count;
};

static constexpr int MAX_SIZE = ~0u / 2u; // 0x7fffffff

Deque* dequeCreate(const Deallocator nullable deallocator) {
    Deque* restrict const deque = malloc(sizeof *deque);
    unconst(deque->deallocator) = deallocator;
    deque->head = nullptr;
    deque->tail = nullptr;
    return deque;
}

static void deallocateValue(const Deque* restrict const deque, void* restrict const value) {
    if (deque->deallocator) deque->deallocator(value);
}

static Node* nodeCreate(void* nullable restrict const value) {
    Node* restrict const node = malloc(sizeof *node);
    node->prev = node->next = nullptr;
    node->value = value;
    return node;
}

static Node* nullable nodePrevOrNull(const Node* nullable restrict const node) {
    if (!node || !node->prev) return nullptr; // TODO: seriously? where the fuck is ternary?
    return node->prev;
}

static void nodeTrySetPrev(Node* nullable restrict const target, Node* nullable restrict const prev) {
    if (target && target->prev) target->prev = prev;
}

static Node* nullable nodeNextOrNull(const Node* nullable restrict const node) {
    if (!node || !node->next) return nullptr;
    return node->next;
}

static void nodeTrySetNext(Node* nullable restrict const target, Node* nullable restrict const next) {
    if (target && target->next) target->next = next;
}

static void* nullable nodeValueOrNull(const Node* nullable restrict const node) {
    return node ? node->value : nullptr;
}

void dequePushBack(Deque* restrict const deque, void* restrict const value) {
    assert(deque->count < MAX_SIZE);
    Node* restrict const new = nodeCreate(value);

    Node* restrict const prev = deque->tail;
    nodeTrySetNext(prev, new);
    new->prev = prev;

    deque->tail = new;
    deque->count++;
}

void dequePushFront(Deque* restrict const deque, void* restrict const value) {
    assert(deque->count < MAX_SIZE);
    Node* restrict const new = nodeCreate(value);

    Node* restrict const next = deque->head;
    nodeTrySetPrev(next, new);
    new->next = next;

    deque->head = new;
    deque->count++;
}

int dequeSize(const Deque* restrict const deque) {
    return deque->count;
}

void* nullable dequePopFirst(Deque* restrict const deque, const bool delete) {
    Node* restrict const first = deque->head;
    if (!first) return nullptr;

    Node* restrict const next = first->next;
    deque->head = next;
    nodeTrySetPrev(next, nullptr);

    deque->count--;

    void* restrict const value = first->value;
    free(first);

    if (delete) {
        deallocateValue(deque, value);
        return nullptr;
    }
    return value;
}

void* nullable dequePopLast(Deque* restrict const deque, const bool delete) {
    Node* restrict const last = deque->tail;
    if (!last) return nullptr;

    Node* restrict const prev = last->prev;
    deque->tail = prev;
    nodeTrySetNext(prev, nullptr);

    deque->count--;

    void* restrict const value = last->value;
    free(last);

    if (delete) {
        deallocateValue(deque, value);
        return nullptr;
    }
    return value;
}

void* nullable dequePeekFirst(const Deque* restrict const deque) {
    const Node* restrict const node = deque->head;
    return node ? node->value : nullptr;
}

void* nullable dequePeekLast(const Deque* restrict const deque) {
    const Node* restrict const node = deque->tail;
    return node ? node->value : nullptr;
}

static void split(const Deque* restrict const source, Deque* restrict const left, Deque* restrict const right) {
    if (source->count <= 1) return;

    Node* restrict slow = source->head;
    const Node* restrict fast = source->head;
    while (nodeNextOrNull(fast)) {
        slow = nodeNextOrNull(slow);
        fast = nodeNextOrNull(nodeNextOrNull(fast));
    }

    Node* restrict const mid = slow, * restrict const nextMid = nodeNextOrNull(mid);
    nodeTrySetNext(mid, nullptr);
    nodeTrySetPrev(nextMid, nullptr);

    left->head = source->head;
    left->tail = mid;
    left->count = source->count / 2;

    right->head = nextMid;
    right->tail = source->tail;
    right->count = source->count - left->count;

    nodeTrySetPrev(left->head, nullptr);
    nodeTrySetPrev(right->head, nullptr);
    nodeTrySetNext(left->tail, nullptr);
    nodeTrySetNext(right->tail, nullptr);
}

static void mergeSort(Deque* restrict const merged, const Deque* restrict const left, const Deque* restrict const right, const Comparator comparator) {
    Node* restrict l = left->head, * restrict r = right->head;

    while (l && r) {
        if (comparator(nodeValueOrNull(l), nodeValueOrNull(r)) <= 0) { // less or equal
            if (!merged->head) {
                merged->head = l;
                nodeTrySetPrev(l, nullptr);
                merged->tail = l;
            } else {
                nodeTrySetNext(merged->tail, l);
                nodeTrySetPrev(l, merged->tail);
                merged->tail = l;
            }
            l = nodeNextOrNull(l);
        } else {
            if (!merged->head) {
                merged->head = r;
                nodeTrySetPrev(r, nullptr);
                merged->tail = r;
            } else {
                nodeTrySetNext(merged->tail, r);
                nodeTrySetPrev(r, merged->tail);
                merged->tail = r;
            }
            r = nodeNextOrNull(r);
        }
    }

    while (l) {
        if (!merged->head) {
            merged->head = l;
            nodeTrySetPrev(l, nullptr);
            merged->tail = l;
        } else {
            nodeTrySetNext(merged->tail, l);
            nodeTrySetPrev(l, merged->tail);
            merged->tail = l;
        }
        l = nodeNextOrNull(l);
    }

    while (r) {
        if (!merged->head) {
            merged->head = r;
            nodeTrySetPrev(r, nullptr);
            merged->tail = r;
        } else {
            nodeTrySetNext(merged->tail, r);
            nodeTrySetPrev(r, merged->tail);
            merged->tail = r;
        }
        r = nodeNextOrNull(r);
    }

    merged->count = left->count + right->count;
    nodeTrySetPrev(merged->head, nullptr);
    nodeTrySetNext(merged->tail, nullptr);
}

void dequeueMergeSort(Deque* restrict const deque, const Comparator comparator) {
    if (!deque->count) return;

    Deque left = {}, right = {};
    split(deque, &left, &right);

    dequeueMergeSort(&left, comparator);
    dequeueMergeSort(&right, comparator);

    Deque merged = {};
    mergeSort(&merged, &left, &right, comparator);

    deque->head = merged.head;
    deque->tail = merged.tail;
    deque->count = merged.count;

    nodeTrySetPrev(deque->head, nullptr);
    nodeTrySetNext(deque->tail, nullptr);
}

static Node* nullable nodeAtIndex(const Deque* restrict const deque, const int index) {
    assert(index > 0);
    if (index >= deque->count) return nullptr;

    Node* restrict node = deque->head;
    int i = 0;

    while (node) {
        node = node->next;
        if (i++ == index) return node;
    }
    return nullptr;
}

void* nullable dequeBinarySearch(const Deque* restrict const deque, const void* restrict const key, const Comparator comparator) {
    if (!deque->count) return nullptr;
    int left = 0, right = deque->count - 1;

    while (left <= right) {
        const int mid = left + (right - left) / 2;

        Node* restrict const midNode = nodeAtIndex(deque, mid);
        if (!midNode) return nullptr;

        switch (comparator(midNode->value, key)) {
            case COMPARED_LESS: left = mid + 1; break;
            case COMPARED_EQUAL: return midNode->value;
            case COMPARED_GREATER: right = mid - 1; break;
        }
    }

    return nullptr;
}

void dequeClear(Deque* restrict const deque) {
    if (!deque->count) return;

    Node* restrict node = deque->head;
    while (node) {
        deallocateValue(deque, node->value);
        free(node);
        node = node->next;
    }

    deque->count = 0;
}

void dequeDestroy(Deque* restrict const deque) {
    dequeClear(deque);
    free(deque);
}
