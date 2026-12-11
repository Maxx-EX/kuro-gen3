/* KURO Engine Gen3 — 极简 JSON 解析器
 *
 * 目标：读取游戏数据（关卡 / 图集 / 波次配置），不追求 RFC 完备，
 * 只保证：对象、数组、字符串（含 \" \\ \n \uXXXX 基础转义）、数字、布尔、null。
 * 解析结果分配在 arena 上，整棵树可一次性 reset。
 */
#ifndef KURO_JSON_H
#define KURO_JSON_H

#include "k_common.h"
#include "k_arena.h"

typedef enum {
    KJSON_NULL = 0,
    KJSON_BOOL,
    KJSON_NUM,
    KJSON_STR,
    KJSON_ARR,
    KJSON_OBJ
} kjson_type;

typedef struct kjson {
    kjson_type type;
    const char* key;      /* 父对象中的键（若是对象成员） */
    union {
        bool b;
        double num;
        struct { const char* ptr; int len; } str;
    } v;
    struct kjson* child;  /* 第一个子节点 */
    struct kjson* next;   /* 同级下一个节点 */
} kjson;

kjson* k_json_parse(const char* text, int len, k_arena* arena);

/* 取值辅助 —— 全部容忍 NULL 与类型不符 */
const kjson* k_json_get(const kjson* obj, const char* key);
const kjson* k_json_at(const kjson* arr, int index);
int          k_json_count(const kjson* arr);
float        k_json_num(const kjson* obj, const char* key, float def);
int          k_json_int(const kjson* obj, const char* key, int def);
bool         k_json_bool(const kjson* obj, const char* key, bool def);
const char*  k_json_str(const kjson* obj, const char* key, const char* def);

#endif