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
    if (!node || !node->prev) return nullptr;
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
