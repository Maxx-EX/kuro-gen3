#include "k_arena.h"
#include <stdlib.h>

#define KA_ALIGN 16

static size_t ka_round(size_t n) { return (n + (KA_ALIGN - 1)) & ~(size_t)(KA_ALIGN - 1); }

void k_arena_init(k_arena* a, size_t chunk) {
    a->head = NULL;
    a->chunk = chunk < 4096 ? 4096 : chunk;
    a->total = 0;
}

void* k_arena_alloc(k_arena* a, size_t size) {
    size = ka_round(size);
    k_arena_block* b = a->head;
    if (!b || b->used + size > b->cap) {
        size_t cap = a->chunk;
        if (size > cap) cap = size;
        b = (k_arena_block*)malloc(sizeof(k_arena_block) + cap);
        if (!b) return NULL;
        b->cap = cap;
        b->used = 0;
        b->next = a->head;
        a->head = b;
        a->total += cap;
    }
    unsigned char* base = (unsigned char*)(b + 1);
    void* p = base + b->used;
    b->used += size;
    return p;
}

void* k_arena_calloc(k_arena* a, size_t size) {
    void* p = k_arena_alloc(a, size);
    if (p) memset(p, 0, size);
    return p;
}

char* k_arena_strdup(k_arena* a, const char* s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char* p = (char*)k_arena_alloc(a, n);
    if (p) memcpy(p, s, n);
    return p;
}

void k_arena_reset(k_arena* a) {
    for (k_arena_block* b = a->head; b; b = b->next) b->used = 0;
}

void k_arena_destroy(k_arena* a) {
    k_arena_block* b = a->head;
    while (b) {
        k_arena_block* next = b->next;
        free(b);
        b = next;
    }
    a->head = NULL;
    a->total = 0;
}