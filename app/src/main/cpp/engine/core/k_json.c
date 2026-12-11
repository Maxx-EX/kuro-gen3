#include "k_json.h"

typedef struct {
    const char* p;
    const char* end;
    k_arena* arena;
    int depth;
} jparser;

static void jskip(jparser* s) {
    while (s->p < s->end) {
        char c = *s->p;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { s->p++; continue; }
        if (c == '/' && s->p + 1 < s->end && s->p[1] == '/') {          /* 容错：行注释 */
            s->p += 2;
            while (s->p < s->end && *s->p != '\n') s->p++;
            continue;
        }
        break;
    }
}

static kjson* jnew(jparser* s) {
    kjson* n = (kjson*)k_arena_calloc(s->arena, sizeof(kjson));
    return n;
}

static kjson* jparse_value(jparser* s);

static kjson* jparse_string_node(jparser* s) {
    /* 调用前 *s->p == '"' */
    s->p++;
    const char* start = s->p;
    int raw = 0;
    bool esc = false;
    while (s->p < s->end) {
        char c = *s->p;
        if (esc) { esc = false; s->p++; raw++; continue; }
        if (c == '\\') { esc = true; s->p++; continue; }
        if (c == '"') break;
        s->p++; raw++;
    }
    int consumed = (int)(s->p - start);
    if (s->p < s->end) s->p++; /* 跳过结尾引号 */

    char* out = (char*)k_arena_alloc(s->arena, (size_t)consumed + 1);
    if (!out) return NULL;
    int w = 0;
    for (int i = 0; i < consumed; i++) {
        char c = start[i];
        if (c == '\\' && i + 1 < consumed) {
            char e = start[++i];
            switch (e) {
                case 'n': out[w++] = '\n'; break;
                case 't': out[w++] = '\t'; break;
                case 'r': out[w++] = '\r'; break;
                case 'b': out[w++] = '\b'; break;
                case 'f': out[w++] = '\f'; break;
                case 'u': {
                    /* 简化：仅支持 \u00XX（ASCII 范围），其余替换为 '?' */
                    unsigned v = 0;
                    int k = 0;
                    for (; k < 4 && i + 1 < consumed; k++) {
                        char h = start[++i];
                        v <<= 4;
                        if (h >= '0' && h <= '9') v |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') v |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') v |= (unsigned)(h - 'A' + 10);
                    }
                    out[w++] = (v < 128) ? (char)v : '?';
                    break;
                }
                default: out[w++] = e; break;
            }
        } else {
            out[w++] = c;
        }
    }
    out[w] = 0;

    kjson* n = jnew(s);
    if (!n) return NULL;
    n->type = KJSON_STR;
    n->v.str.ptr = out;
    n->v.str.len = w;
    (void)raw;
    return n;
}

static kjson* jparse_value(jparser* s) {
    jskip(s);
    if (s->p >= s->end) return NULL;
    if (++s->depth > 64) return NULL; /* 防御性深度限制 */

    kjson* n = NULL;
    char c = *s->p;

    if (c == '{') {
        s->p++;
        n = jnew(s);
        n->type = KJSON_OBJ;
        kjson* tail = NULL;
        for (;;) {
            jskip(s);
            if (s->p >= s->end) break;
            if (*s->p == '}') { s->p++; break; }
            if (*s->p != '"') { s->p++; continue; }
            kjson* key = jparse_string_node(s);
            jskip(s);
            if (s->p < s->end && *s->p == ':') s->p++;
            kjson* val = jparse_value(s);
            if (!val) break;
            val->key = key ? key->v.str.ptr : "";
            if (!n->child) n->child = val; else tail->next = val;
            tail = val;
            jskip(s);
            if (s->p < s->end && *s->p == ',') { s->p++; continue; }
        }
    } else if (c == '[') {
        s->p++;
        n = jnew(s);
        n->type = KJSON_ARR;
        kjson* tail = NULL;
        for (;;) {
            jskip(s);
            if (s->p >= s->end) break;
            if (*s->p == ']') { s->p++; break; }
            kjson* val = jparse_value(s);
            if (!val) break;
            if (!n->child) n->child = val; else tail->next = val;
            tail = val;
            jskip(s);
            if (s->p < s->end && *s->p == ',') { s->p++; continue; }
        }
    } else if (c == '"') {
        n = jparse_string_node(s);
    } else if (c == 't' && s->end - s->p >= 4) {
        s->p += 4;
        n = jnew(s); n->type = KJSON_BOOL; n->v.b = true;
    } else if (c == 'f' && s->end - s->p >= 5) {
        s->p += 5;
        n = jnew(s); n->type = KJSON_BOOL; n->v.b = false;
    } else if (c == 'n' && s->end - s->p >= 4) {
        s->p += 4;
        n = jnew(s); n->type = KJSON_NULL;
    } else {
        /* 数字 */
        char* endp = NULL;
        double v = strtod(s->p, &endp);
        if (endp == s->p) { s->p++; return NULL; }
        s->p = endp;
        n = jnew(s); n->type = KJSON_NUM; n->v.num = v;
    }
    s->depth--;
    return n;
}

kjson* k_json_parse(const char* text, int len, k_arena* arena) {
    jparser s;
    s.p = text;
    s.end = text + len;
    s.arena = arena;
    s.depth = 0;
    return jparse_value(&s);
}

const kjson* k_json_get(const kjson* obj, const char* key) {
    if (!obj || obj->type != KJSON_OBJ || !key) return NULL;
    for (const kjson* c = obj->child; c; c = c->next) {
        if (c->key && strcmp(c->key, key) == 0) return c;
    }
    return NULL;
}

const kjson* k_json_at(const kjson* arr, int index) {
    if (!arr || arr->type != KJSON_ARR || index < 0) return NULL;
    const kjson* c = arr->child;
    while (c && index-- > 0) c = c->next;
    return c;
}

int k_json_count(const kjson* arr) {
    if (!arr || (arr->type != KJSON_ARR && arr->type != KJSON_OBJ)) return 0;
    int n = 0;
    for (const kjson* c = arr->child; c; c = c->next) n++;
    return n;
}

float k_json_num(const kjson* obj, const char* key, float def) {
    const kjson* n = k_json_get(obj, key);
    if (!n || n->type != KJSON_NUM) return def;
    return (float)n->v.num;
}

int k_json_int(const kjson* obj, const char* key, int def) {
    const kjson* n = k_json_get(obj, key);
    if (!n || n->type != KJSON_NUM) return def;
    return (int)n->v.num;
}

bool k_json_bool(const kjson* obj, const char* key, bool def) {
    const kjson* n = k_json_get(obj, key);
    if (!n || n->type != KJSON_BOOL) return def;
    return n->v.b;
}

const char* k_json_str(const kjson* obj, const char* key, const char* def) {
    const kjson* n = k_json_get(obj, key);
    if (!n || n->type != KJSON_STR) return def;
    return n->v.str.ptr;
}