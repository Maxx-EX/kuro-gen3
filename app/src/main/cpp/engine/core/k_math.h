/* KURO Engine Gen3 — 数学库（全 inline，零依赖） */
#ifndef KURO_MATH_H
#define KURO_MATH_H

#include "k_common.h"

/* ---------------- 标量 ---------------- */
static inline float k_lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline float k_clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float k_saturate(float v) { return k_clampf(v, 0.0f, 1.0f); }
static inline float k_sign(float v) { return v < 0.0f ? -1.0f : 1.0f; }
static inline float k_absf(float v) { return v < 0.0f ? -v : v; }
static inline float k_smoothstep(float e0, float e1, float x) {
    float t = k_saturate((x - e0) / (e1 - e0 + 1e-6f));
    return t * t * (3.0f - 2.0f * t);
}
/* 指数衰减插值：帧率无关的平滑跟随 */
static inline float k_damp(float cur, float target, float speed, float dt) {
    return k_lerp(cur, target, 1.0f - expf(-speed * dt));
}
static inline float k_ease_out_cubic(float t) { t = 1.0f - t; return 1.0f - t * t * t; }
static inline float k_ease_in_cubic(float t) { return t * t * t; }
static inline float k_ease_out_back(float t) {
    const float c = 1.70158f;
    t -= 1.0f;
    return 1.0f + (c + 1.0f) * t * t * t + c * t * t;
}

/* ---------------- 向量 ---------------- */
static inline kvec2 kv2(float x, float y) { kvec2 v; v.x = x; v.y = y; return v; }
static inline kvec2 kv2_add(kvec2 a, kvec2 b) { return kv2(a.x + b.x, a.y + b.y); }
static inline kvec2 kv2_sub(kvec2 a, kvec2 b) { return kv2(a.x - b.x, a.y - b.y); }
static inline kvec2 kv2_mul(kvec2 a, float s) { return kv2(a.x * s, a.y * s); }
static inline kvec2 kv2_hadamard(kvec2 a, kvec2 b) { return kv2(a.x * b.x, a.y * b.y); }
static inline float kv2_dot(kvec2 a, kvec2 b) { return a.x * b.x + a.y * b.y; }
static inline float kv2_len2(kvec2 a) { return a.x * a.x + a.y * a.y; }
static inline float kv2_len(kvec2 a) { return sqrtf(kv2_len2(a)); }
static inline kvec2 kv2_norm(kvec2 a) {
    float l = kv2_len(a);
    return l > 1e-6f ? kv2(a.x / l, a.y / l) : kv2(0.0f, 0.0f);
}
static inline kvec2 kv2_lerp(kvec2 a, kvec2 b, float t) {
    return kv2(k_lerp(a.x, b.x, t), k_lerp(a.y, b.y, t));
}
static inline kvec2 kv2_damp(kvec2 a, kvec2 b, float speed, float dt) {
    return kv2(k_damp(a.x, b.x, speed, dt), k_damp(a.y, b.y, speed, dt));
}
static inline float k_dist2(kvec2 a, kvec2 b) { return kv2_len2(kv2_sub(b, a)); }

/* ---------------- 颜色（线性空间 lib 觉得没必要，直接用 sRGB 数值） --------- */
static inline kcolor kcolor_rgba(float r, float g, float b, float a) {
    kcolor c; c.r = r; c.g = g; c.b = b; c.a = a; return c;
}
static inline kcolor kcolor_hex(uint32_t rgba) {
    kcolor c;
    c.r = ((rgba >> 24) & 0xFF) / 255.0f;
    c.g = ((rgba >> 16) & 0xFF) / 255.0f;
    c.b = ((rgba >> 8) & 0xFF) / 255.0f;
    c.a = (rgba & 0xFF) / 255.0f;
    return c;
}
static inline kcolor kcolor_a(kcolor c, float a) { c.a = a; return c; }
static inline kcolor kcolor_mul(kcolor c, float s) {
    return kcolor_rgba(c.r * s, c.g * s, c.b * s, c.a);
}
static inline kcolor kcolor_lerp(kcolor a, kcolor b, float t) {
    kcolor c;
    c.r = k_lerp(a.r, b.r, t); c.g = k_lerp(a.g, b.g, t);
    c.b = k_lerp(a.b, b.b, t); c.a = k_lerp(a.a, b.a, t);
    return c;
}

/* ---------------- 矩形 ---------------- */
static inline krect krect_make(float x, float y, float w, float h) {
    krect r; r.x = x; r.y = y; r.w = w; r.h = h; return r;
}
static inline bool krect_contains(krect r, kvec2 p) {
    return p.x >= r.x && p.x <= r.x + r.w && p.y >= r.y && p.y <= r.y + r.h;
}
static inline bool krect_overlap(krect a, krect b) {
    return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}

/* ---------------- 随机数（splitmix64，确定性、可回放） ---------------- */
typedef struct { uint64_t state; } krng;

static inline void krng_seed(krng* r, uint64_t s) { r->state = s ? s : 0x9E3779B97F4A7C15ull; }
static inline uint32_t krng_u32(krng* r) {
    uint64_t z = (r->state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z = z ^ (z >> 31);
    return (uint32_t)(z >> 32);
}
static inline float krng_f(krng* r) { return (float)(krng_u32(r) >> 8) / 16777216.0f; }
static inline float krng_range(krng* r, float a, float b) { return a + (b - a) * krng_f(r); }
static inline int krng_int(krng* r, int a, int b) { /* [a, b] */
    if (b <= a) return a;
    return a + (int)(krng_u32(r) % (uint32_t)(b - a + 1));
}
static inline bool krng_chance(krng* r, float p) { return krng_f(r) < p; }

#endif /* KURO_MATH_H */