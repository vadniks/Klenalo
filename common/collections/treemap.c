// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "treemap.h"

typedef enum : byte {
    COLOR_RED,
    COLOR_BLACK
} Color;

typedef struct Node {
    const ulong key;
    void* restrict const value;
    struct Node
        * nullable restrict left, // or could have used NIL instead - nonullable stub node to avoid numerous null checks
        * nullable restrict parent,
        * nullable restrict right;
    Color color;
} Node;

struct Treemap {
    const Deallocator nullable deallocator;
    Node* nullable restrict root;
    int count;
};

struct TreemapIterator {
    Treemap* restrict const map;
    int currentStackTop;
    int depth;
    Node* nullable restrict stack[];
};

static constexpr int MAX_SIZE = ~0u / 2u; // 0x7fffffff

Treemap* treemapCreate(const Deallocator nullable deallocator) {
    Treemap* restrict const map = malloc(sizeof *map);
    unconst(map->deallocator) = deallocator;
    map->root = nullptr;
    map->count = 0;
    return map;
}

int treemapCount(const Treemap* restrict const map) {
    return map->count;
}

static int iteratorSize(const Treemap* restrict const map) {
    return (int) sizeof(TreemapIterator) + (int) sizeof(Node*) * map->count;
}

int treemapIteratorSize(const Treemap* restrict const map) {
    return iteratorSize(map);
}

static Node* nodeCreate(Treemap* restrict const map, const ulong key, void* restrict const value) {
    Node* restrict const node = malloc(sizeof *node);

    unconst(node->key) = key;
    unconst(node->value) = value;
    node->parent = node->left = node->right = nullptr;
    node->color = COLOR_RED;

    map->count++;

    return node;
}

static void nodeDestroy(Treemap* restrict const map, Node* nullable restrict const node) {
    if (!node) return;

    assert(map->count >= 0);
    map->count--;

    if (map->deallocator) map->deallocator(node->value);
    free(node);
}

static Node* nullable parentOf(const Node* restrict nullable const node) {
    return node ? node->parent : nullptr;
}

static Node* nullable leftOf(const Node* restrict nullable const node) {
    return node ? node->left : nullptr;
}

static Node* nullable rightOf(const Node* restrict nullable const node) {
    return node ? node->right : nullptr;
}

static void setParentOf(Node* nullable restrict const node, Node* nullable restrict const other) {
    if (node) node->parent = other;
}

static void setLeftOf(Node* nullable restrict const node, Node* nullable restrict const other) {
    if (node) node->left = other;
}

static void setRightOf(Node* nullable restrict const node, Node* nullable restrict const other) {
    if (node) node->right = other;
}

static Color colorOf(const Node* nullable restrict const node) {
    return node ? node->color : COLOR_BLACK;
}

static void setColorOf(Node* nullable restrict const node, const Color color) {
    if (node) node->color = color;
}

xdeprecated static Node* doCopy(const Node* nullable restrict const src, const Duplicator duplicator) {
    if (!src) return nullptr;

    Node* restrict const dst = malloc(sizeof *dst);
    unconst(dst->key) = src->key;
    unconst(dst->value) = duplicator(src->value);
    dst->color = src->color;
    dst->parent = nullptr;

    dst->left = doCopy(src->left, duplicator);
    setParentOf(dst->left, dst);

    dst->right = doCopy(src->right, duplicator);
    setParentOf(dst->right, dst);

    return dst;
}

Treemap* treemapCopy(const Treemap* restrict const map, const Duplicator duplicator) {
    Treemap* restrict const copy = treemapCreate(map->deallocator);
    copy->root = doCopy(map->root, duplicator);
    copy->count = map->count;
    return copy;
}

static void doPrint(const Node* nullable restrict const src, const int depth) {
    for (int i = 0; i < depth * 4; i++) printf(" ");

    if (!src) {
        puts("null");
        return;
    }

    if (src->parent)
        printf("%p (%p) %s\n", (const void* restrict) src, src->value, src->color == COLOR_RED ? "red" : "black");
    else
        printf("%p (%p) root\n", (const void* restrict) src, src->value);

    doPrint(src->left, depth + 1);
    doPrint(src->right, depth + 1);
}

void treemapPrint(const Treemap* const restrict map) {
    printf("treemap %p count=%d\n", (const void* restrict) map, map->count);
    doPrint(map->root, 0);
}

static void rotateLeft(Treemap* restrict const map, Node* nullable restrict const x) {
    if (!x) return;

    Node* restrict const y = x->right;
    x->right = leftOf(y);
    if (leftOf(y)) y->left->parent = x;

    setParentOf(y, x->parent);
    if (!x->parent) map->root = y;
    else if (x == leftOf(parentOf(x))) setLeftOf(x->parent, y);
    else setRightOf(x->parent, y);

    setLeftOf(y, x);
    x->parent = y;
}

static void rotateRight(Treemap* restrict const map, Node* nullable restrict const y) {
    if (!y) return;

    Node* restrict const x = y->left;
    y->left = rightOf(x);
    if (rightOf(x)) x->right->parent = y;

    setParentOf(x, y->parent);
    if (!y->parent) map->root = x;
    else if (y == rightOf(parentOf(y))) setRightOf(y->parent, x);
    else setLeftOf(y->parent, x);

    setRightOf(x, y);
    y->parent = x;
}

static void insertFixup(Treemap* restrict const map, Node* restrict nullable z) {
    if (!z) return;
    while (colorOf(parentOf(z)) == COLOR_RED) {
        if (parentOf(z) == leftOf(parentOf(parentOf(z)))) {
            Node* const y = rightOf(parentOf(parentOf(z)));
            if (colorOf(y) == COLOR_RED) {
                setColorOf(parentOf(z), COLOR_BLACK);
                setColorOf(y, COLOR_BLACK);
                setColorOf(parentOf(parentOf(z)), COLOR_RED);
                z = parentOf(parentOf(z));
            } else {
                if (z == rightOf(parentOf(z))) {
                    z = parentOf(z);
                    rotateLeft(map, z);
                }
                setColorOf(parentOf(z), COLOR_BLACK);
                setColorOf(parentOf(parentOf(z)), COLOR_RED);
                rotateRight(map, parentOf(parentOf(z)));
            }
        } else {
            Node* const y = leftOf(parentOf(parentOf(z)));
            if (colorOf(y) == COLOR_RED) {
                setColorOf(parentOf(z), COLOR_BLACK);
                setColorOf(y, COLOR_BLACK);
                setColorOf(parentOf(parentOf(z)), COLOR_RED);
                z = parentOf(parentOf(z));
            } else {
                if (z == leftOf(parentOf(z))) {
                    z = parentOf(z);
                    rotateRight(map, z);
                }
                setColorOf(parentOf(z), COLOR_BLACK);
                setColorOf(parentOf(parentOf(z)), COLOR_RED);
                rotateLeft(map, parentOf(parentOf(z)));
            }
        }
    }
    map->root->color = COLOR_BLACK;
}

void* nullable treemapInsert(Treemap* restrict const map, const ulong key, void* restrict const value) {
    assert(map->count < MAX_SIZE);

    Node* restrict x = map->root, * restrict y = nullptr;

    while (x) {
        y = x;
        if (key < x->key) x = x->left;
        else if (key > x->key) x = x->right;
        else return x->value; // return false; // assert(false);
    }

    Node* restrict const new = nodeCreate(map, key, value);

    if (!y) map->root = new;
    else {
        if (key < y->key) y->left = new;
        else if (key > y->key) y->right = new;
        else assert(false);
        new->parent = y;
    }

    insertFixup(map, new);
    return nullptr;
}

static Node* nullable searchKey(const Treemap* restrict const map, const ulong key) {
    Node* restrict node = map->root;
    while (node) {
        if (key < node->key) node = node->left;
        else if (key > node->key) node = node->right;
        else return node;
    }
    return nullptr;
}

void* nullable treemapSearchKey(const Treemap* restrict const map, const ulong key) {
    const Node* restrict const node = searchKey(map, key);
    return node ? node->value : nullptr;
}

static Node* nullable searchMinOrMax(Node* nullable restrict node, const bool minOrMax) {
    if (!node) return nullptr;
    while (minOrMax ? node->left : node->right)
        minOrMax ? (node = node->left) : (node = node->right);
    return node;
}

void* nullable treemapSearchMinOrMax(const Treemap* restrict const map, const bool minOrMax, ulong* nullable restrict const key) {
    const Node* restrict const node = searchMinOrMax(map->root, minOrMax);

    if (node) {
        if (key) *key = node->key;
        return node->value;
    } else {
        if (key) *key = 0;
        return nullptr;
    }
}

static void transplant(Treemap* restrict const map, const Node* restrict nullable const u, Node* restrict nullable const v) {
    if (!parentOf(u)) map->root = v;
    else if (u == leftOf(parentOf(u))) setLeftOf(parentOf(u), v);
    else setRightOf(parentOf(u), v);
    setParentOf(v, parentOf(u));
}

static void deleteFixup(Treemap* restrict const map, Node* restrict nullable x) {
    if (!x) return;
    while (x != map->root && colorOf(x) == COLOR_BLACK) {
        if (x == leftOf(parentOf(x))) {
            Node* w = rightOf(parentOf(x));
            if (colorOf(w) == COLOR_RED) {
                setColorOf(w, COLOR_BLACK);
                setColorOf(parentOf(x), COLOR_RED);
                rotateLeft(map, parentOf(x));
                w = rightOf(parentOf(x));
            }
            if (colorOf(leftOf(w)) == COLOR_BLACK && colorOf(rightOf(w)) == COLOR_BLACK) {
                setColorOf(w, COLOR_RED);
                x = parentOf(x);
            } else {
                if (colorOf(rightOf(w)) == COLOR_BLACK) {
                    setColorOf(leftOf(w), COLOR_BLACK);
                    setColorOf(w, COLOR_RED);
                    rotateRight(map, w);
                    w = rightOf(parentOf(x));
                }
                setColorOf(w, colorOf(parentOf(x)));
                setColorOf(parentOf(x), COLOR_BLACK);
                setColorOf(rightOf(w), COLOR_BLACK);
                rotateLeft(map, parentOf(x));
                x = map->root;
            }
        } else {
            Node* w = leftOf(parentOf(x));
            if (colorOf(w) == COLOR_RED) {
                setColorOf(w, COLOR_BLACK);
                setColorOf(parentOf(x), COLOR_RED);
                rotateRight(map, parentOf(x));
                w = leftOf(parentOf(x));
            }
            if (colorOf(rightOf(w)) == COLOR_BLACK && colorOf(leftOf(w)) == COLOR_BLACK) {
                setColorOf(w, COLOR_RED);
                x = parentOf(x);
            } else {
                if (colorOf(leftOf(w)) == COLOR_BLACK) {
                    setColorOf(rightOf(w), COLOR_BLACK);
                    setColorOf(w, COLOR_RED);
                    rotateLeft(map, w);
                    w = leftOf(parentOf(x));
                }
                setColorOf(w, colorOf(parentOf(x)));
                setColorOf(parentOf(x), COLOR_BLACK);
                setColorOf(leftOf(w), COLOR_BLACK);
                rotateRight(map, parentOf(x));
                x = map->root;
            }
        }
    }
    setColorOf(x, COLOR_BLACK);
}

void treemapRemove(Treemap* restrict const map, const ulong key) {
    Node* restrict const found = searchKey(map, key);
    if (!found)
        return;

    Node* restrict y = found, * restrict x;
    Color color = y->color;

    if (!found->left) {
        x = found->right;
        transplant(map, found, found->right);
    } else if (!found->right) {
        x = found->left;
        transplant(map, found, found->left);
    } else {
        y = searchMinOrMax(found->right, true);
        color = y->color;
        x = y->right;

        if (y->parent == found)
            setParentOf(x, y);
        else {
            transplant(map, y, y->right);
            y->right = found->right;
            setParentOf(y->right, y);
        }

        transplant(map, found, y);
        y->left = found->left;
        setParentOf(y->left, y);
        y->color = found->color;
    }

    if (color == COLOR_BLACK)
        deleteFixup(map, x);

    nodeDestroy(map, found);
}

static void iteratePutLeftChildrenIntoStack(TreemapIterator* restrict const iterator, Node* nullable restrict node) {
    while (node) {
        assert(iterator->currentStackTop + 1 <= iterator->map->count);
        iterator->stack[++iterator->currentStackTop] = node;
        iterator->depth++; // TODO: test this
        node = node->left;
    }
}

static void clearIteratorStack(TreemapIterator* restrict const iterator) {
    memset((void* restrict) iterator->stack, 0, sizeof(Node*) * iterator->map->count);
}

#undef treemapIterateBegin
void treemapIterateBegin(Treemap* restrict const map, TreemapIterator* restrict const iterator) {
    unconst(iterator->map) = map;
    iterator->currentStackTop = -1;
    iterator->depth = 0;
    clearIteratorStack(iterator);

    iteratePutLeftChildrenIntoStack(iterator, map->root);
}

static Node* nullable iterate(TreemapIterator* restrict const iterator) {
    if (iterator->currentStackTop < 0) return nullptr;

    Node* restrict const node = iterator->stack[iterator->currentStackTop--];

    if (rightOf(node))
        iteratePutLeftChildrenIntoStack(iterator, node->right);

    return node;
}

void* nullable treemapIterate(TreemapIterator* restrict const iterator, TreemapNodeInfo* nullable restrict const nodeInfo) {
    const Node* restrict const node = iterate(iterator);
    if (nodeInfo) {
        nodeInfo->depth = iterator->depth;
        nodeInfo->leftOrRight = leftOf(parentOf(node)) == node;
        nodeInfo->redOrBlack = node->color == COLOR_RED;
    }
    return node ? node->value : nullptr;
}

void treemapIterateEnd(TreemapIterator* restrict const iterator) {
    unconst(iterator->map) = nullptr;
    iterator->currentStackTop = -1;
    iterator->depth = 0;
    clearIteratorStack(iterator);
}

void treemapDestroy(Treemap* restrict const map) {
    TreemapIterator* restrict const iterator = xalloca2(iteratorSize(map));
    treemapIterateBegin(map, iterator);

    Node* restrict node;
    while ((node = iterate(iterator)))
        nodeDestroy(map, node);

    treemapIterateEnd(iterator); // unnecessary

    free(map);
}
