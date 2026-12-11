/* KURO Engine Gen3 — Arena 分配器
 *
 * 引擎在启动时一次性申请若干大块内存，运行时所有临时对象（资源元数据、
 * 每帧的渲染指令、JSON 树）都从这里切分，避免游戏中 malloc 抖动。
 * 释放是 O(1)：整块 reset。
 */
#ifndef KURO_ARENA_H
#define KURO_ARENA_H

#include "k_common.h"

typedef struct k_arena_block {
    struct k_arena_block* next;
    size_t cap;
    size_t used;
    /* data[] 紧随其后 */
} k_arena_block;

typedef struct {
    k_arena_block* head;
    size_t chunk;      /* 单块默认大小 */
    size_t total;      /* 统计用 */
} k_arena;

void  k_arena_init(k_arena* a, size_t chunk);
void* k_arena_alloc(k_arena* a, size_t size);          /* 16 字节对齐 */
void* k_arena_calloc(k_arena* a, size_t size);
char* k_arena_strdup(k_arena* a, const char* s);
void  k_arena_reset(k_arena* a);
void  k_arena_destroy(k_arena* a);

#endif