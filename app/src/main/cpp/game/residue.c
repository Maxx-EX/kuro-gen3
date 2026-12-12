/* ============================================================================
 * 《残响 RESIDUE》— KURO Engine Gen3 演示工程
 *
 * 玩法：横版清屏（beat'em up）式竞技场。左侧虚拟摇杆移动（X 轴 + 纵深 Z 轴），
 *       右侧 CUT 挥刀、DASH 冲刺（无敌帧）。敌人分三类，波次递进。
 *
 * 该文件同时充当引擎的"集成测试"：批量渲染、摄像机震动、命中停顿、
 * 粒子、后处理、JSON 数据驱动、音频合成、跨线程输入全都在这里被调用。
 * ==========================================================================*/
#include "k_engine.h"
#include <stdio.h>

#include "core/k_json.h"
#include "core/k_log.h"
#include "core/k_math.h"
#include "io/k_asset.h"
#include "platform/k_audio.h"
#include "platform/k_input.h"
#include "platform/k_platform.h"
#include "render/k_batch.h"
#include "render/k_camera.h"
#include "render/k_font.h"
#include "render/k_gfx.h"
#include "render/k_ui.h"

#define VW KURO_VIRTUAL_W
#define VH KURO_VIRTUAL_H

/* ------------------------------------------------------------------ */
/* 常量                                                               */
/* ------------------------------------------------------------------ */
#define MAX_ENEMIES   40
#define MAX_PROJ      24
#define MAX_PARTICLES 640
#define MAX_TEXTS     12

#define ARENA_X0 18.0f
#define ARENA_X1 462.0f
#define ARENA_Z0 152.0f
#define ARENA_Z1 258.0f

enum { ST_MENU = 0, ST_PLAY, ST_PAUSE, ST_DEAD };
enum { EN_GRUNT = 0, EN_ARCHER, EN_BRUTE };

typedef struct { float u0, v0, u1, v1; int w, h; } kspr;

typedef struct {
    kspr ronin_idle[2];
    kspr ronin_run[4];
    kspr ronin_slash[2];
    kspr ronin_dash;
    kspr grunt[2];
    kspr archer[2];
    kspr brute[2];
    kspr arrow, orb, fx_arc;
    kspr prop_lantern, prop_bamboo, prop_stone;
} sprite_set;

typedef struct {
    float speed;
    float hp;
    float hw;        /* 碰撞半宽 */
    float hz;        /* 纵深容差 */
    float atk_cd;
    int   dmg;
} enemy_def;

static const enemy_def EDEF[3] = {
    { 38.0f, 2.0f, 11.0f, 9.0f, 1.05f, 1 },
    { 26.0f, 1.0f, 10.0f, 8.0f, 2.10f, 1 },
    { 22.0f, 5.0f, 16.0f, 11.0f, 2.60f, 1 },
};

typedef struct {
    kvec2 pos, vel;
    int hp, hp_max;
    float invuln;
    float anim_t;
    int anim;
    float slash_t, slash_cd;
    float dash_t, dash_cd;
    kvec2 dash_dir;
    int facing;
    float hurt_flash;
} player_t;

typedef struct {
    bool alive;
    int type;
    kvec2 pos, vel;
    float hp, hp_max;
    float t;
    float atk_cd;
    float flash;
    float stun;
    float windup;
    float spawn_t;
    int facing;
    bool hit_flag;
    float bob;
} enemy_t;

typedef struct {
    bool alive;
    kvec2 pos, vel;
    float life;
    int type;
    float spin;
} proj_t;

typedef struct {
    bool alive;
    kvec2 pos, vel;
    float life, max_life;
    float size;
    kcolor col;
    float grav;
    int additive;
    float drag;
} particle_t;

typedef struct {
    bool alive;
    kvec2 pos;
    float life;
    char text[24];
    kcolor col;
    float scale;
} ftext_t;

/* ------------------------------------------------------------------ */
/* 全局状态                                                           */
/* ------------------------------------------------------------------ */
static struct {
    int state;
    float t;
    float freeze;      /* 命中停顿剩余时间 */
    float flash;       /* 全屏闪白 */
    float hurt;        /* 受伤红边 */
    float time;        /* 本局时间 */

    int wave;
    int kills;
    int score;
    int best;
    int spawn_left;
    float spawn_t;
    int spawn_type_cycle;
    float wave_gap;

    int combo;
    float comboT;
    int combo_best;

    char banner[32];
    float banner_t;

    int quality;
    bool sfx;
    int ai;            /* 1 = 当前关卡由大模型生成 */
} G;

static k_camera CAM;

static void start_run(void);   /* 前置声明：菜单开始 / QA autostart 共用 */
static player_t  P;
static enemy_t   E[MAX_ENEMIES];
static proj_t    PR[MAX_PROJ];
static particle_t PA[MAX_PARTICLES];
static ftext_t   FT[MAX_TEXTS];

static GLuint g_atlas_tex = 0;
static int    g_atlas_w = 1, g_atlas_h = 1;
static GLuint g_bg_tex = 0;
static GLuint g_dot_tex = 0;
static GLuint g_arc_tex = 0;
static GLuint g_shadow_tex = 0;
static sprite_set SP;

static k_arena g_arena;
static krng    g_rng;

/* 摇杆 */
static int   g_stick_id = -999;
static kvec2 g_stick_base, g_stick_dir;
static bool  g_stick_active = false;

/* 波次配置 */
typedef struct { int count; int types[8]; int ntypes; } wave_def;
static wave_def g_waves[16];
static int g_wave_count = 0;

/* ------------------------------------------------------------------ */
/* 工具                                                               */
/* ------------------------------------------------------------------ */
static float node_num(const kjson* n, float def) {
    return (n && n->type == KJSON_NUM) ? (float)n->v.num : def;
}

static bool load_sprite(const kjson* frames, const char* name, kspr* out) {
    const kjson* f = k_json_get(frames, name);
    if (!f || f->type != KJSON_ARR) {
        KLOGW("图集缺少帧: %s", name);
        memset(out, 0, sizeof(*out));
        return false;
    }
    float x = node_num(k_json_at(f, 0), 0.f);
    float y = node_num(k_json_at(f, 1), 0.f);
    float w = node_num(k_json_at(f, 2), 0.f);
    float h = node_num(k_json_at(f, 3), 0.f);
    out->w = (int)w;
    out->h = (int)h;
    out->u0 = x / (float)g_atlas_w;
    out->v0 = y / (float)g_atlas_h;
    out->u1 = (x + w) / (float)g_atlas_w;
    out->v1 = (y + h) / (float)g_atlas_h;
    return true;
}

static void draw_spr(const kspr* s, float cx, float bottom, float scale, int flip, kcolor c) {
    if (!s || s->w <= 0) return;
    float w = (float)s->w * scale;
    float h = (float)s->h * scale;
    float x0 = cx - w * 0.5f;
    float y0 = bottom - h;
    float u0 = s->u0, u1 = s->u1;
    if (flip) { float t = u0; u0 = u1; u1 = t; }
    k_batch_uv(g_atlas_tex, x0, y0, w, h, u0, s->v0, u1, s->v1, c);
}

static void draw_tex_center(GLuint tex, float cx, float cy, float w, float h, float rot, kcolor c) {
    k_batch_uv_pivot(tex, cx - w * 0.5f, cy - h * 0.5f, w, h, 0.f, 0.f, 1.f, 1.f,
                     w * 0.5f, h * 0.5f, rot, c);
}

static void draw_glow(float cx, float cy, float radius, kcolor c) {
    k_batch_set_blend(KBLEND_ADD);
    draw_tex_center(g_dot_tex, cx, cy, radius * 2.0f, radius * 2.0f, 0.0f, c);
    k_batch_set_blend(KBLEND_ALPHA);
}

/* ------------------------------------------------------------------ */
/* 程序化纹理                                                         */
/* ------------------------------------------------------------------ */
static GLuint make_soft_dot(int size, float power) {
    unsigned char* px = (unsigned char*)malloc((size_t)size * size * 4);
    if (!px) return 0;
    float half = size * 0.5f;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float dx = (x + 0.5f - half) / half;
            float dy = (y + 0.5f - half) / half;
            float d = sqrtf(dx * dx + dy * dy);
            float a = d >= 1.0f ? 0.0f : powf(1.0f - d, power);
            int o = (y * size + x) * 4;
            px[o + 0] = 255; px[o + 1] = 255; px[o + 2] = 255;
            px[o + 3] = (unsigned char)(a * 255.0f);
        }
    }
    GLuint t = k_gfx_make_texture(size, size, px);
    free(px);
    return t;
}

static GLuint make_slash_arc(int size) {
    unsigned char* px = (unsigned char*)calloc((size_t)size * size * 4, 1);
    if (!px) return 0;
    float half = size * 0.5f;
    float r_in = size * 0.30f, r_out = size * 0.49f;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float dx = (x + 0.5f - half) / half;
            float dy = (y + 0.5f - half) / half;
            float r = sqrtf(dx * dx + dy * dy) * half;
            float ang = atan2f(dy, dx);
            float a = 0.0f;
            if (r >= r_in && r <= r_out && fabsf(ang) <= 1.15f) {
                float angk = 1.0f - powf(fabsf(ang) / 1.15f, 1.7f);
                float rk = 1.0f - fabsf((r - (r_in + r_out) * 0.5f) / ((r_out - r_in) * 0.5f));
                a = angk * rk;
                a = a * a;
            }
            int o = (y * size + x) * 4;
            px[o + 0] = 255; px[o + 1] = 255; px[o + 2] = 255;
            px[o + 3] = (unsigned char)(k_saturate(a) * 255.0f);
        }
    }
    GLuint t = k_gfx_make_texture(size, size, px);
    free(px);
    return t;
}

/* ------------------------------------------------------------------ */
/* 资源加载                                                           */
/* ------------------------------------------------------------------ */
static void load_world(void) {
    int size = 0;
    unsigned char* raw = NULL;
    int ai_len = 0;
    const char* ai = k_engine_ai_world(&ai_len);

    /* 优先使用 AI 生成（Kotlin 侧请求大模型 → 校验 → 注入）的关卡数据 */
    if (ai && ai_len > 0) {
        raw = (unsigned char*)malloc((size_t)ai_len + 1);
        if (raw) {
            memcpy(raw, ai, (size_t)ai_len);
            raw[ai_len] = 0;
            size = ai_len;
            G.ai = 1;
        }
    }
    if (!raw) {
        size = 0;
        raw = k_asset_read("world.json", &size);
        G.ai = 0;
    }
    if (!raw) { KLOGW("world.json 缺失，使用内置波次"); return; }
    kjson* root = k_json_parse((const char*)raw, size, &g_arena);
    free(raw);
    if (!root) { KLOGW("world.json 解析失败"); G.ai = 0; return; }

    const kjson* waves = k_json_get(root, "waves");
    int n = k_json_count(waves);
    for (int i = 0; i < n && i < 16; i++) {
        const kjson* w = k_json_at(waves, i);
        wave_def* d = &g_waves[i];
        d->count = k_json_int(w, "count", 4);
        d->ntypes = 0;
        const kjson* types = k_json_get(w, "types");
        int tn = k_json_count(types);
        for (int k = 0; k < tn && k < 8; k++) {
            d->types[d->ntypes++] = (int)node_num(k_json_at(types, k), 0.f);
        }
        if (d->ntypes == 0) { d->types[0] = EN_GRUNT; d->ntypes = 1; }
    }
    g_wave_count = n > 0 ? (n < 16 ? n : 16) : 0;
    KLOGI("%s 载入 %d 个波次", G.ai ? "AI 关卡" : "world.json", g_wave_count);
}

static void load_assets(void) {
    k_arena_init(&g_arena, 64 * 1024);
    krng_seed(&g_rng, 0x5EED1234ull);

    /* 图集 */
    unsigned char* rgba = NULL;
    if (k_asset_load_qoi("atlas.qoi", &rgba, &g_atlas_w, &g_atlas_h)) {
        g_atlas_tex = k_gfx_make_texture(g_atlas_w, g_atlas_h, rgba);
        free(rgba);
    } else {
        KLOGE("atlas.qoi 载入失败");
    }

    int jsize = 0;
    unsigned char* jraw = k_asset_read("atlas.json", &jsize);
    kjson* root = jraw ? k_json_parse((const char*)jraw, jsize, &g_arena) : NULL;
    if (jraw) free(jraw);
    const kjson* frames = k_json_get(root, "frames");
    if (frames) {
        load_sprite(frames, "ronin_idle0", &SP.ronin_idle[0]);
        load_sprite(frames, "ronin_idle1", &SP.ronin_idle[1]);
        for (int i = 0; i < 4; i++) {
            char nm[32];
            snprintf(nm, sizeof(nm), "ronin_run%d", i);
            load_sprite(frames, nm, &SP.ronin_run[i]);
        }
        load_sprite(frames, "ronin_slash0", &SP.ronin_slash[0]);
        load_sprite(frames, "ronin_slash1", &SP.ronin_slash[1]);
        load_sprite(frames, "ronin_dash", &SP.ronin_dash);
        load_sprite(frames, "grunt0", &SP.grunt[0]);
        load_sprite(frames, "grunt1", &SP.grunt[1]);
        load_sprite(frames, "archer0", &SP.archer[0]);
        load_sprite(frames, "archer1", &SP.archer[1]);
        load_sprite(frames, "brute0", &SP.brute[0]);
        load_sprite(frames, "brute1", &SP.brute[1]);
        load_sprite(frames, "arrow", &SP.arrow);
        load_sprite(frames, "orb", &SP.orb);
        load_sprite(frames, "fx_arc", &SP.fx_arc);
        load_sprite(frames, "prop_lantern", &SP.prop_lantern);
        load_sprite(frames, "prop_bamboo", &SP.prop_bamboo);
        load_sprite(frames, "prop_stone", &SP.prop_stone);
    } else {
        KLOGE("atlas.json 缺少 frames");
    }

    /* 背景 */
    rgba = NULL;
    int bw = 0, bh = 0;
    if (k_asset_load_qoi("bg.qoi", &rgba, &bw, &bh)) {
        g_bg_tex = k_gfx_make_texture(bw, bh, rgba);
        free(rgba);
    }

    g_dot_tex = make_soft_dot(64, 2.2f);
    g_shadow_tex = make_soft_dot(64, 1.1f);
    g_arc_tex = make_slash_arc(96);

    load_world();
}

/* ------------------------------------------------------------------ */
/* 粒子 / 文本                                                        */
/* ------------------------------------------------------------------ */
static particle_t* particle_spawn(void) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (!PA[i].alive) return &PA[i];
    }
    return &PA[0];
}

static void burst(kvec2 pos, int n, kcolor col, float spd, float life, int additive, float size) {
    for (int i = 0; i < n; i++) {
        particle_t* p = particle_spawn();
        p->alive = true;
        p->pos = pos;
        float a = krng_range(&g_rng, 0.0f, KURO_TAU);
        float s = krng_range(&g_rng, spd * 0.25f, spd);
        p->vel = kv2(cosf(a) * s, sinf(a) * s * 0.7f);
        p->life = p->max_life = krng_range(&g_rng, life * 0.6f, life);
        p->size = size * krng_range(&g_rng, 0.6f, 1.4f);
        p->col = col;
        p->grav = 60.0f;
        p->additive = additive;
        p->drag = 3.2f;
    }
}

static void spawn_text(kvec2 pos, const char* txt, kcolor col, float scale) {
    for (int i = 0; i < MAX_TEXTS; i++) {
        if (!FT[i].alive) {
            FT[i].alive = true;
            FT[i].pos = pos;
            FT[i].life = 0.85f;
            FT[i].col = col;
            FT[i].scale = scale;
            snprintf(FT[i].text, sizeof(FT[i].text), "%s", txt);
            return;
        }
    }
}

/* ------------------------------------------------------------------ */
/* 音频 & 反馈                                                        */
/* ------------------------------------------------------------------ */
static void sfx(ksnd id, float vol, float pitch) {
    if (!G.sfx) return;
    k_audio_play(id, vol, pitch);
}

static void hit_stop(float sec) {
    if (sec > G.freeze) G.freeze = sec;
}

static void screen_shake(float amp, float dur) { k_cam_shake(&CAM, amp, dur); }

/* ------------------------------------------------------------------ */
/* 敌人                                                               */
/* ------------------------------------------------------------------ */
static void spawn_enemy(int type, kvec2 pos) {
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!E[i].alive) {
            enemy_t* e = &E[i];
            memset(e, 0, sizeof(*e));
            e->alive = true;
            e->type = type;
            e->pos = pos;
            e->hp = e->hp_max = EDEF[type].hp + (G.wave > 6 ? 1.0f : 0.0f);
            e->atk_cd = krng_range(&g_rng, 0.4f, 1.2f);
            e->spawn_t = 0.0f;
            e->facing = pos.x < 240.0f ? 1 : -1;
            burst(pos, 10, kcolor_hex(0xE5484DAA), 70.0f, 0.4f, 1, 4.0f);
            sfx(KSND_SPAWN, 0.35f, krng_range(&g_rng, 0.85f, 1.15f));
            return;
        }
    }
}

static void kill_enemy(enemy_t* e, bool by_player) {
    e->alive = false;
    G.kills++;
    if (by_player) {
        G.combo++;
        G.comboT = 2.6f;
        if (G.combo > G.combo_best) G.combo_best = G.combo;
        G.score += 100 * KURO_MAX(G.combo, 1);
        char buf[24];
        snprintf(buf, sizeof(buf), "+%d", 100 * KURO_MAX(G.combo, 1));
        spawn_text(kv2(e->pos.x, e->pos.y - 34.0f), buf, kcolor_hex(0xE8A33DFF), 1.0f);
    }
    burst(kv2(e->pos.x, e->pos.y - 12.0f), 26, kcolor_hex(0xE5484DFF), 130.0f, 0.6f, 1, 5.0f);
    burst(kv2(e->pos.x, e->pos.y - 12.0f), 14, kcolor_hex(0x2B3340FF), 90.0f, 0.9f, 0, 4.0f);
    sfx(KSND_DEATH, 0.5f, krng_range(&g_rng, 0.9f, 1.1f));
    screen_shake(3.5f, 0.18f);
}

static void damage_enemy(enemy_t* e, float dmg) {
    e->hp -= dmg;
    e->flash = 1.0f;
    e->stun = 0.16f;
    e->vel.x += (float)P.facing * 60.0f;
    if (e->hp <= 0.0f) kill_enemy(e, true);
}

/* ------------------------------------------------------------------ */
/* 玩家                                                               */
/* ------------------------------------------------------------------ */
static void player_reset(void) {
    memset(&P, 0, sizeof(P));
    P.pos = kv2(140.0f, 212.0f);
    P.hp = P.hp_max = 4;
    P.facing = 1;
    P.slash_cd = 0.0f;
}

static void try_slash(void) {
    if (P.slash_cd > 0.0f || P.dash_t > 0.0f) return;
    P.slash_cd = 0.30f;
    P.slash_t = 0.20f;
    P.anim = 2;
    P.anim_t = 0.0f;
    for (int i = 0; i < MAX_ENEMIES; i++) E[i].hit_flag = false;
    sfx(KSND_SLASH, 0.6f, krng_range(&g_rng, 0.92f, 1.12f));
    k_cam_punch(&CAM, 0.012f);
}

static void try_dash(void) {
    if (P.dash_cd > 0.0f || P.dash_t > 0.0f) return;
    P.dash_cd = 0.85f;
    P.dash_t = 0.20f;
    P.dash_dir = kv2((float)P.facing, 0.0f);
    if (g_stick_active && (fabsf(g_stick_dir.x) > 0.2f || fabsf(g_stick_dir.y) > 0.2f)) {
        P.dash_dir = kv2(g_stick_dir.x, g_stick_dir.y * 0.5f);
        P.dash_dir = kv2_norm(P.dash_dir);
    }
    P.invuln = KURO_MAX(P.invuln, 0.30f);
    sfx(KSND_DASH, 0.45f, krng_range(&g_rng, 0.95f, 1.1f));
    burst(P.pos, 12, kcolor_hex(0x8FA6BFFF), 90.0f, 0.35f, 1, 4.0f);
}

static void damage_player(int dmg) {
    if (P.invuln > 0.0f || G.state != ST_PLAY) return;
    P.hp -= dmg;
    KLOGI("[DAMAGE] hp=%d/-%d wave=%d t=%.2f player=(%.0f,%.0f)", P.hp, dmg, G.wave + 1, G.t, P.pos.x, P.pos.y);
    P.invuln = 1.1f;
    P.hurt_flash = 1.0f;
    G.hurt = 1.0f;
    G.flash = 0.35f;
    G.combo = 0;
    hit_stop(0.10f);
    screen_shake(7.0f, 0.35f);
    burst(P.pos, 18, kcolor_hex(0xE5484DFF), 120.0f, 0.55f, 1, 5.0f);
    k_platform_haptic(28);
    sfx(KSND_HURT, 0.8f, 1.0f);

    if (P.hp <= 0) {
        G.state = ST_DEAD;
        G.t = 0.0f;
        if (G.score > G.best) G.best = G.score;
        screen_shake(10.0f, 0.8f);
        sfx(KSND_DEATH, 0.9f, 0.7f);
        k_platform_haptic(60);
    }
}

/* ------------------------------------------------------------------ */
/* 波次                                                               */
/* ------------------------------------------------------------------ */
static void wave_def_for(int index, int* count, int* types, int* ntypes) {
    if (g_wave_count > 0) {
        const wave_def* d = &g_waves[index % g_wave_count];
        *count = d->count + (index / g_wave_count) * 2;
        *ntypes = d->ntypes;
        for (int i = 0; i < d->ntypes; i++) types[i] = d->types[i];
        return;
    }
    *count = 3 + index * 2;
    if (*count > 14) *count = 14;
    *ntypes = index < 2 ? 1 : (index < 4 ? 2 : 3);
    types[0] = EN_GRUNT;
    types[1] = EN_ARCHER;
    types[2] = EN_BRUTE;
}

static void start_wave(int index) {
    G.wave = index;
    int count = 0, types[8] = {0}, ntypes = 1;
    wave_def_for(index, &count, types, &ntypes);
    G.spawn_left = count;
    G.spawn_t = 0.2f;
    G.spawn_type_cycle = 0;
    G.wave_gap = 0.0f;
    snprintf(G.banner, sizeof(G.banner), "WAVE %d", index + 1);
    G.banner_t = 1.6f;
    sfx(KSND_WAVE, 0.6f, 1.0f);
}

static void update_waves(float dt) {
    if (G.wave_gap > 0.0f) {
        G.wave_gap -= dt;
        if (G.wave_gap <= 0.0f) start_wave(G.wave + 1);
        return;
    }

    if (G.spawn_left > 0) {
        G.spawn_t -= dt;
        if (G.spawn_t <= 0.0f) {
            int alive = 0;
            for (int i = 0; i < MAX_ENEMIES; i++) if (E[i].alive) alive++;
            if (alive < 9) {
                int count = 0, types[8] = {0}, ntypes = 1;
                wave_def_for(G.wave, &count, types, &ntypes);
                int type = types[G.spawn_type_cycle % ntypes];
                G.spawn_type_cycle++;

                kvec2 pos;
                for (int tries = 0; tries < 12; tries++) {
                    int side = krng_int(&g_rng, 0, 3);
                    if (side == 0) pos = kv2(ARENA_X0 + 6.0f, krng_range(&g_rng, ARENA_Z0, ARENA_Z1));
                    else if (side == 1) pos = kv2(ARENA_X1 - 6.0f, krng_range(&g_rng, ARENA_Z0, ARENA_Z1));
                    else pos = kv2(krng_range(&g_rng, 40.0f, 440.0f), krng_range(&g_rng, ARENA_Z0, ARENA_Z0 + 26.0f));
                    if (k_dist2(pos, P.pos) > 90.0f * 90.0f) break;
                }
                spawn_enemy(type, pos);
                G.spawn_left--;
                G.spawn_t = 0.55f;
            } else {
                G.spawn_t = 0.35f;
            }
        }
    } else {
        int alive = 0;
        for (int i = 0; i < MAX_ENEMIES; i++) if (E[i].alive) alive++;
        if (alive == 0) {
            G.wave_gap = 1.8f;
            G.score += 250 * KURO_MAX(G.wave + 1, 1);
            snprintf(G.banner, sizeof(G.banner), "CLEAR +%d", 250 * (G.wave + 1));
            G.banner_t = 1.4f;
        }
    }
}

/* ------------------------------------------------------------------ */
/* 更新                                                               */
/* ------------------------------------------------------------------ */
static void update_player(float dt) {
    kvec2 move = kv2(0.0f, 0.0f);
    if (g_stick_active) move = g_stick_dir;

    /* 键盘无关：全触摸。摇杆区域外的手指不参与移动 */
    float speed = 96.0f;
    kvec2 wish = kv2(move.x * speed, move.y * speed * 0.55f);

    if (P.dash_t > 0.0f) {
        P.dash_t -= dt;
        P.vel = kv2(P.dash_dir.x * 330.0f, P.dash_dir.y * 165.0f);
        P.anim = 3;
    } else {
        P.vel = kv2_damp(P.vel, wish, 14.0f, dt);
    }

    P.pos.x += P.vel.x * dt;
    P.pos.y += P.vel.y * dt;
    P.pos.x = KURO_CLAMP(P.pos.x, ARENA_X0, ARENA_X1);
    P.pos.y = KURO_CLAMP(P.pos.y, ARENA_Z0, ARENA_Z1);

    if (move.x > 0.25f) P.facing = 1;
    else if (move.x < -0.25f) P.facing = -1;

    P.slash_cd = KURO_MAX(0.0f, P.slash_cd - dt);
    P.dash_cd = KURO_MAX(0.0f, P.dash_cd - dt);
    P.invuln = KURO_MAX(0.0f, P.invuln - dt);
    P.hurt_flash = KURO_MAX(0.0f, P.hurt_flash - dt * 3.0f);
    P.anim_t += dt;

    if (P.slash_t > 0.0f) {
        P.slash_t -= dt;
        if (P.slash_t <= 0.0f) P.anim = 0;

        /* 斩击判定：面前扇形（用矩形近似） */
        if (P.slash_t > 0.03f && P.slash_t < 0.16f) {
            for (int i = 0; i < MAX_ENEMIES; i++) {
                enemy_t* e = &E[i];
                if (!e->alive || e->hit_flag) continue;
                float dx = (e->pos.x - P.pos.x) * (float)P.facing;
                float dz = e->pos.y - P.pos.y;
                if (dx > -6.0f && dx < 48.0f && fabsf(dz) < 17.0f) {
                    e->hit_flag = true;
                    damage_enemy(e, 1.0f);
                    hit_stop(0.055f);
                    screen_shake(3.2f, 0.14f);
                    k_platform_haptic(12);
                    sfx(KSND_HIT, 0.7f, krng_range(&g_rng, 0.9f, 1.15f));
                    burst(kv2(e->pos.x, e->pos.y - 16.0f), 14, kcolor_hex(0xFFE9C4FF), 150.0f, 0.35f, 1, 3.5f);
                }
            }
        }
    } else if (P.dash_t <= 0.0f) {
        P.anim = (kv2_len(P.vel) > 12.0f) ? 1 : 0;
    }

    /* 冲刺残影 */
    if (P.dash_t > 0.0f) {
        particle_t* p = particle_spawn();
        p->alive = true;
        p->pos = P.pos;
        p->vel = kv2(0.0f, 0.0f);
        p->life = p->max_life = 0.22f;
        p->size = 12.0f;
        p->col = kcolor_hex(0x8FA6BF66);
        p->grav = 0.0f;
        p->additive = 1;
        p->drag = 1.0f;
    }
}

static void update_enemies(float dt) {
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t* e = &E[i];
        if (!e->alive) continue;

        e->t += dt;
        e->spawn_t = KURO_MIN(e->spawn_t + dt, 1.0f);
        e->flash = KURO_MAX(0.0f, e->flash - dt * 4.0f);
        e->stun = KURO_MAX(0.0f, e->stun - dt);
        e->bob += dt;
        e->facing = (P.pos.x >= e->pos.x) ? 1 : -1;

        float dx = P.pos.x - e->pos.x;
        float dz = P.pos.y - e->pos.y;
        float dist = sqrtf(dx * dx + dz * dz);
        const enemy_def* def = &EDEF[e->type];

        if (e->stun > 0.0f) {
            e->vel = kv2_damp(e->vel, kv2(0.0f, 0.0f), 8.0f, dt);
        } else if (e->windup > 0.0f) {
            e->windup -= dt;
            e->vel = kv2_damp(e->vel, kv2(0.0f, 0.0f), 12.0f, dt);
            if (e->windup <= 0.0f) {
                /* 重锤落地 */
                float r = 42.0f;
                if (k_dist2(e->pos, P.pos) < r * r) damage_player(def->dmg);
                burst(kv2(e->pos.x, e->pos.y), 22, kcolor_hex(0xE8A33DFF), 140.0f, 0.4f, 1, 4.0f);
                screen_shake(6.0f, 0.28f);
                hit_stop(0.05f);
                sfx(KSND_HIT, 0.6f, 0.65f);
            }
        } else if (e->type == EN_ARCHER) {
            /* 保持距离 + 射击 */
            float keep = 110.0f;
            kvec2 dir = kv2_norm(kv2(dx, dz));
            if (dist < keep - 12.0f) dir = kv2_mul(dir, -1.0f);
            else if (dist < keep + 18.0f) dir = kv2(0.0f, 0.0f);
            e->vel = kv2_damp(e->vel, kv2(dir.x * def->speed, dir.y * def->speed * 0.5f), 6.0f, dt);

            e->atk_cd -= dt;
            if (e->atk_cd <= 0.0f && dist < 220.0f) {
                e->atk_cd = def->atk_cd;
                for (int k = 0; k < MAX_PROJ; k++) {
                    if (!PR[k].alive) {
                        PR[k].alive = true;
                        PR[k].pos = kv2(e->pos.x, e->pos.y - 18.0f);
                        PR[k].vel = kv2_norm(kv2(dx, dz * 0.8f));
                        PR[k].vel = kv2_mul(PR[k].vel, 130.0f);
                        PR[k].life = 3.0f;
                        PR[k].type = 0;
                        PR[k].spin = 0.0f;
                        break;
                    }
                }
                sfx(KSND_SLASH, 0.25f, 1.6f);
            }
        } else {
            kvec2 dir = kv2_norm(kv2(dx, dz * 1.6f));
            e->vel = kv2_damp(e->vel, kv2(dir.x * def->speed, dir.y * def->speed * 0.5f), 5.0f, dt);

            e->atk_cd -= dt;
            bool in_range = fabsf(dx) < 26.0f && fabsf(dz) < 12.0f;
            if (e->type == EN_BRUTE) in_range = dist < 34.0f;

            if (in_range && e->atk_cd <= 0.0f) {
                e->atk_cd = def->atk_cd;
                if (e->type == EN_BRUTE) {
                    e->windup = 0.62f;
                    screen_shake(1.6f, 0.2f);
                } else {
                    damage_player(def->dmg);
                    e->vel = kv2_mul(kv2_norm(kv2(dx, dz)), -40.0f);
                }
            }
        }

        e->pos.x += e->vel.x * dt;
        e->pos.y += e->vel.y * dt;
        e->pos.x = KURO_CLAMP(e->pos.x, ARENA_X0, ARENA_X1);
        e->pos.y = KURO_CLAMP(e->pos.y, ARENA_Z0, ARENA_Z1);

        /* 敌人之间简单分离 */
        for (int k = i + 1; k < MAX_ENEMIES; k++) {
            enemy_t* o = &E[k];
            if (!o->alive) continue;
            float ddx = o->pos.x - e->pos.x;
            float ddz = (o->pos.y - e->pos.y) * 2.0f;
            float d2 = ddx * ddx + ddz * ddz;
            if (d2 < 18.0f * 18.0f && d2 > 0.01f) {
                float d = sqrtf(d2);
                float push = (18.0f - d) * 0.5f;
                e->pos.x -= (ddx / d) * push;
                o->pos.x += (ddx / d) * push;
                e->pos.y -= (ddz / d) * push * 0.5f;
                o->pos.y += (ddz / d) * push * 0.5f;
            }
        }
    }
}

static void update_projectiles(float dt) {
    for (int i = 0; i < MAX_PROJ; i++) {
        proj_t* p = &PR[i];
        if (!p->alive) continue;
        p->life -= dt;
        p->pos.x += p->vel.x * dt;
        p->pos.y += p->vel.y * dt;
        p->spin += dt * 8.0f;
        if (p->life <= 0.0f || p->pos.x < -20.0f || p->pos.x > VW + 20.0f) {
            p->alive = false;
            continue;
        }
        if (k_dist2(p->pos, kv2(P.pos.x, P.pos.y - 12.0f)) < 14.0f * 14.0f) {
            p->alive = false;
            damage_player(1);
            burst(p->pos, 10, kcolor_hex(0xE5484DFF), 90.0f, 0.35f, 1, 3.5f);
        }
    }
}

static void update_particles(float dt) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        particle_t* p = &PA[i];
        if (!p->alive) continue;
        p->life -= dt;
        if (p->life <= 0.0f) { p->alive = false; continue; }
        p->vel.x -= p->vel.x * p->drag * dt;
        p->vel.y -= p->vel.y * p->drag * dt;
        p->vel.y += p->grav * dt;
        p->pos.x += p->vel.x * dt;
        p->pos.y += p->vel.y * dt;
    }
    for (int i = 0; i < MAX_TEXTS; i++) {
        ftext_t* f = &FT[i];
        if (!f->alive) continue;
        f->life -= dt;
        f->pos.y -= 26.0f * dt;
        if (f->life <= 0.0f) f->alive = false;
    }
}

static void update_stick(void) {
    if (g_stick_id == -999) {
        /* 找一根在摇杆区域按下的手指 */
        for (int i = 0; i < k_input_count(); i++) {
            const k_pointer* p = k_input_at(i);
            if (!p || !p->down) continue;
            float dx = p->pos.x - 66.0f;
            float dy = p->pos.y - (VH - 66.0f);
            if (dx * dx + dy * dy < 74.0f * 74.0f) {
                g_stick_id = p->id;
                g_stick_base = p->pos;
                g_stick_dir = kv2(0.0f, 0.0f);
                g_stick_active = true;
                break;
            }
        }
        return;
    }

    const k_pointer* p = NULL;
    for (int i = 0; i < k_input_count(); i++) {
        const k_pointer* q = k_input_at(i);
        if (q && q->id == g_stick_id) { p = q; break; }
    }
    if (!p || !p->down) {
        g_stick_id = -999;
        g_stick_active = false;
        g_stick_dir = kv2(0.0f, 0.0f);
        return;
    }
    kvec2 d = kv2_sub(p->pos, g_stick_base);
    float len = kv2_len(d);
    float maxr = 34.0f;
    if (len > maxr) {
        g_stick_base = kv2_add(g_stick_base, kv2_mul(kv2_norm(d), len - maxr));
        d = kv2_mul(kv2_norm(d), maxr);
        len = maxr;
    }
    g_stick_dir = kv2(len > 4.0f ? d.x / maxr : 0.0f, len > 4.0f ? d.y / maxr : 0.0f);
}

/* ------------------------------------------------------------------ */
/* 渲染                                                               */
/* ------------------------------------------------------------------ */
static float depth_scale(float z) {
    return 0.86f + (z - ARENA_Z0) / (ARENA_Z1 - ARENA_Z0) * 0.30f;
}

static void draw_shadow(float x, float z, float w) {
    float s = depth_scale(z);
    k_batch_set_blend(KBLEND_ALPHA);
    k_batch_uv(g_shadow_tex, x - w * 0.5f * s, z - 4.0f * s, w * s, 8.0f * s,
               0.f, 0.f, 1.f, 1.f, kcolor_rgba(0.0f, 0.0f, 0.0f, 0.55f));
}

static void draw_background(float t) {
    if (g_bg_tex) {
        k_batch_quad(g_bg_tex, 0, 0, VW, VH, kcolor_rgba(1, 1, 1, 1));
    } else {
        for (int i = 0; i < 8; i++) {
            float k = (float)i / 8.0f;
            k_ui_rect(0, i * (VH / 8.0f), VW, VH / 8.0f + 1, kcolor_rgba(0.03f + k * 0.03f, 0.035f, 0.05f, 1));
        }
    }

    /* 呼吸感的雾 */
    float pulse = 0.5f + 0.5f * sinf(t * 0.6f);
    k_batch_set_blend(KBLEND_ADD);
    k_batch_uv(g_dot_tex, -60.0f, 60.0f, 300.0f, 160.0f, 0, 0, 1, 1,
               kcolor_rgba(0.12f, 0.16f, 0.22f, 0.10f + pulse * 0.05f));
    k_batch_uv(g_dot_tex, 260.0f, 90.0f, 320.0f, 170.0f, 0, 0, 1, 1,
               kcolor_rgba(0.22f, 0.12f, 0.10f, 0.08f + pulse * 0.04f));
    k_batch_set_blend(KBLEND_ALPHA);
}

static void draw_props(void) {
    draw_spr(&SP.prop_bamboo, 44.0f, 176.0f, 1.0f, 0, kcolor_rgba(0.35f, 0.4f, 0.44f, 1));
    draw_spr(&SP.prop_bamboo, 74.0f, 168.0f, 0.86f, 1, kcolor_rgba(0.28f, 0.32f, 0.37f, 1));
    draw_spr(&SP.prop_bamboo, 428.0f, 172.0f, 0.95f, 0, kcolor_rgba(0.32f, 0.36f, 0.41f, 1));
    draw_spr(&SP.prop_stone, 200.0f, 250.0f, 1.0f, 0, kcolor_rgba(0.9f, 0.9f, 0.92f, 1));
    draw_spr(&SP.prop_stone, 340.0f, 236.0f, 0.8f, 1, kcolor_rgba(0.8f, 0.8f, 0.85f, 1));

    /* 灯笼 + 光晕 */
    float flick = 0.85f + 0.15f * sinf(G.time * 7.3f) * sinf(G.time * 3.1f);
    draw_spr(&SP.prop_lantern, 120.0f, 96.0f, 1.0f, 0, kcolor_rgba(1, 1, 1, 1));
    draw_glow(120.0f, 84.0f, 40.0f * flick, kcolor_rgba(0.95f, 0.42f, 0.20f, 0.30f));
    draw_spr(&SP.prop_lantern, 372.0f, 92.0f, 1.0f, 1, kcolor_rgba(1, 1, 1, 1));
    draw_glow(372.0f, 80.0f, 34.0f * flick, kcolor_rgba(0.95f, 0.42f, 0.20f, 0.26f));
}

typedef struct { float z; int kind; int idx; } draw_item;

static const kspr* player_sprite(void) {
    if (P.anim == 2) return &SP.ronin_slash[P.slash_t > 0.10f ? 0 : 1];
    if (P.anim == 3) return &SP.ronin_dash;
    if (P.anim == 1) {
        int f = (int)(P.anim_t * 10.0f) & 3;
        return &SP.ronin_run[f];
    }
    return &SP.ronin_idle[((int)(P.anim_t * 2.4f)) & 1];
}

static const kspr* enemy_sprite(const enemy_t* e) {
    int f = ((int)(e->bob * 5.0f)) & 1;
    if (e->type == EN_ARCHER) return &SP.archer[f];
    if (e->type == EN_BRUTE) return &SP.brute[f];
    return &SP.grunt[f];
}

static void draw_entities(void) {
    draw_item items[MAX_ENEMIES + 1];
    int n = 0;
    items[n].z = P.pos.y; items[n].kind = 0; items[n].idx = 0; n++;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!E[i].alive) continue;
        items[n].z = E[i].pos.y; items[n].kind = 1; items[n].idx = i; n++;
    }
    /* 深度排序（插入排序，n 很小） */
    for (int i = 1; i < n; i++) {
        draw_item key = items[i];
        int j = i - 1;
        while (j >= 0 && items[j].z > key.z) { items[j + 1] = items[j]; j--; }
        items[j + 1] = key;
    }

    for (int i = 0; i < n; i++) {
        if (items[i].kind == 0) {
            float s = depth_scale(P.pos.y);
            draw_shadow(P.pos.x, P.pos.y, 26.0f);
            kcolor tint = kcolor_rgba(1, 1, 1, 1);
            if (P.invuln > 0.0f) {
                float blink = 0.55f + 0.45f * sinf(G.time * 40.0f);
                tint = kcolor_rgba(1.0f, blink, blink, 1.0f);
            }
            if (P.hurt_flash > 0.0f) {
                tint = kcolor_rgba(1.0f, 1.0f - P.hurt_flash * 0.6f, 1.0f - P.hurt_flash * 0.6f, 1);
            }
            draw_spr(player_sprite(), P.pos.x, P.pos.y, s, P.facing < 0, tint);
        } else {
            enemy_t* e = &E[items[i].idx];
            float s = depth_scale(e->pos.y);
            float sp = k_ease_out_back(KURO_MIN(1.0f, e->spawn_t * 3.0f));
            s *= 0.6f + 0.4f * sp;

            draw_shadow(e->pos.x, e->pos.y, e->type == EN_BRUTE ? 40.0f : 30.0f);

            kcolor tint = kcolor_rgba(1, 1, 1, 1);
            if (e->flash > 0.0f) {
                tint = kcolor_rgba(1.0f, 1.0f - e->flash * 0.35f, 1.0f - e->flash * 0.35f, 1);
            }
            if (e->type == EN_BRUTE && e->windup > 0.0f) {
                float k = 1.0f - e->windup / 0.62f;
                tint = kcolor_lerp(tint, kcolor_rgba(1.0f, 0.55f, 0.4f, 1.0f), k);
                /* 预警圈 */
                k_batch_set_blend(KBLEND_ADD);
                k_batch_uv(g_dot_tex, e->pos.x - 30.0f * k, e->pos.y - 8.0f * k,
                           60.0f * k, 16.0f * k, 0, 0, 1, 1, kcolor_rgba(0.9f, 0.2f, 0.15f, 0.35f));
                k_batch_set_blend(KBLEND_ALPHA);
            }
            if (e->type == EN_ARCHER) {
                /* 弓手的红色视线 */
                k_batch_set_blend(KBLEND_ADD);
                k_batch_uv(g_dot_tex, e->pos.x - 2.0f, e->pos.y - 22.0f, 4.0f, 4.0f, 0, 0, 1, 1,
                           kcolor_rgba(1.0f, 0.3f, 0.25f, 0.8f));
                k_batch_set_blend(KBLEND_ALPHA);
            }
            draw_spr(enemy_sprite(e), e->pos.x, e->pos.y, s, e->facing < 0, tint);

            /* 血条（受伤后短暂显示） */
            if (e->hp < e->hp_max) {
                float w = 22.0f * s;
                k_ui_rect(e->pos.x - w * 0.5f, e->pos.y - 44.0f * s, w, 2.0f, kcolor_hex(0x1A1F27CC));
                k_ui_rect(e->pos.x - w * 0.5f, e->pos.y - 44.0f * s, w * (e->hp / e->hp_max), 2.0f,
                          kcolor_hex(0xE5484DFF));
            }
        }
    }
}

static void draw_slash_fx(void) {
    if (P.slash_t <= 0.0f) return;
    float k = 1.0f - P.slash_t / 0.20f;      /* 0 -> 1 */
    float alpha = (1.0f - k) * 0.95f;
    float sc = 0.55f + k * 0.75f;
    float ang = P.facing > 0 ? KURO_DEG2RAD(8.0f) : KURO_DEG2RAD(172.0f);
    float cx = P.pos.x + (float)P.facing * (18.0f + k * 16.0f);
    float cy = P.pos.y - 18.0f * depth_scale(P.pos.y);
    k_batch_set_blend(KBLEND_ADD);
    draw_tex_center(g_arc_tex, cx, cy, 66.0f * sc, 66.0f * sc, ang,
                    kcolor_rgba(1.0f, 0.93f, 0.85f, alpha * 0.85f));
    draw_tex_center(g_arc_tex, cx, cy, 48.0f * sc, 48.0f * sc, ang,
                    kcolor_rgba(1.0f, 1.0f, 1.0f, alpha));
    k_batch_set_blend(KBLEND_ALPHA);
}

static void draw_projectiles(void) {
    const kspr* s = &SP.arrow;
    if (s->w <= 0) return;
    float w = (float)s->w;
    float h = (float)s->h;
    for (int i = 0; i < MAX_PROJ; i++) {
        proj_t* p = &PR[i];
        if (!p->alive) continue;
        float ang = atan2f(p->vel.y, p->vel.x);
        k_batch_uv_pivot(g_atlas_tex, p->pos.x - w * 0.5f, p->pos.y - h * 0.5f, w, h,
                         s->u0, s->v0, s->u1, s->v1, w * 0.5f, h * 0.5f, ang,
                         kcolor_rgba(1, 1, 1, 1));
        draw_glow(p->pos.x, p->pos.y, 6.0f, kcolor_rgba(0.9f, 0.35f, 0.25f, 0.35f));
    }
}

static void draw_particles(void) {
    k_batch_set_blend(KBLEND_ADD);
    for (int i = 0; i < MAX_PARTICLES; i++) {
        particle_t* p = &PA[i];
        if (!p->alive) continue;
        float k = k_saturate(p->life / p->max_life);
        kcolor c = p->col;
        c.a *= k;
        float sz = p->size * (0.4f + k * 0.9f);
        k_batch_uv(g_dot_tex, p->pos.x - sz * 0.5f, p->pos.y - sz * 0.5f, sz, sz,
                   0, 0, 1, 1, c);
    }
    k_batch_set_blend(KBLEND_ALPHA);

    for (int i = 0; i < MAX_TEXTS; i++) {
        ftext_t* f = &FT[i];
        if (!f->alive) continue;
        kcolor c = f->col;
        c.a *= k_saturate(f->life / 0.85f);
        k_ui_text_center(f->text, f->pos.x, f->pos.y, f->scale, c);
    }
}

/* --------------------------- HUD ---------------------------------- */
static void draw_hud(void) {
    /* 生命 */
    for (int i = 0; i < P.hp_max; i++) {
        kcolor c = i < P.hp ? kcolor_hex(0xE5484DFF) : kcolor_hex(0x2A313BFF);
        k_ui_rect(12.0f + i * 12.0f, 12.0f, 9.0f, 9.0f, c);
        k_ui_rect(12.0f + i * 12.0f, 12.0f, 9.0f, 2.0f, kcolor_rgba(1, 1, 1, 0.18f));
    }
    k_ui_text("HP", 12.0f, 24.0f, 0.7f, kcolor_hex(0x6E7987FF));

    /* 波次 / 分数 */
    char buf[48];
    if (G.ai) {
        k_ui_rect(VW - 12.0f - 22.0f, 34.0f, 22.0f, 9.0f, kcolor_rgba(0.20f, 0.55f, 0.62f, 0.85f));
        k_ui_text_right("AI", VW - 14.0f, 36.0f, 0.62f, kcolor_rgba(1, 1, 1, 1));
    }
    snprintf(buf, sizeof(buf), "WAVE %02d", G.wave + 1);
    k_ui_text_right(buf, VW - 12.0f, 10.0f, 1.0f, kcolor_hex(0xDCE1E8FF));
    snprintf(buf, sizeof(buf), "SCORE %d", G.score);
    k_ui_text_right(buf, VW - 12.0f, 22.0f, 0.9f, kcolor_hex(0xE8A33DFF));

    /* 连击 */
    if (G.combo >= 2) {
        float k = k_saturate(G.comboT / 2.6f);
        snprintf(buf, sizeof(buf), "COMBO x%d", G.combo);
        float sc = 1.2f;
        kcolor c = kcolor_lerp(kcolor_hex(0xE8A33DFF), kcolor_hex(0xE5484DFF), 1.0f - k);
        c.a = 0.45f + 0.55f * k;
        k_ui_text_center(buf, VW * 0.5f, 18.0f, sc, c);
    }

    /* 横幅 */
    if (G.banner_t > 0.0f) {
        float k = k_saturate(G.banner_t / 1.6f);
        float a = k > 0.8f ? (1.0f - k) * 5.0f : k / 0.8f;
        kcolor c = kcolor_rgba(1.0f, 0.97f, 0.93f, k_saturate(a));
        k_ui_text_center(G.banner, VW * 0.5f, 74.0f, 1.8f, c);
    }

    /* 摇杆 */
    {
        float bx = 66.0f, by = VH - 66.0f;
        k_batch_set_blend(KBLEND_ALPHA);
        k_batch_uv(g_dot_tex, bx - 40.0f, by - 40.0f, 80.0f, 80.0f, 0, 0, 1, 1,
                   kcolor_rgba(0.55f, 0.62f, 0.72f, 0.10f));
        k_ui_border(bx - 40.0f, by - 30.0f, 80.0f, 60.0f, 1.0f, kcolor_rgba(0.6f, 0.68f, 0.8f, 0.12f));
        float kx = g_stick_active ? g_stick_base.x + g_stick_dir.x * 26.0f : bx;
        float ky = g_stick_active ? g_stick_base.y + g_stick_dir.y * 26.0f : by;
        k_batch_uv(g_dot_tex, kx - 16.0f, ky - 16.0f, 32.0f, 32.0f, 0, 0, 1, 1,
                   kcolor_rgba(0.85f, 0.9f, 1.0f, 0.35f));
        k_ui_text_center("MOVE", bx, by + 36.0f, 0.6f, kcolor_rgba(0.6f, 0.68f, 0.8f, 0.45f));
    }

    /* 按钮 */
    {
        krect cut = krect_make(VW - 86.0f, VH - 66.0f, 64.0f, 54.0f);
        krect dash = krect_make(VW - 156.0f, VH - 54.0f, 60.0f, 42.0f);

        bool cut_down = k_ui_button_down("CUT", cut, 1.1f, true);
        bool dash_down = k_ui_button_down("DASH", dash, 0.9f, false);

        /* 冷却遮罩 */
        if (P.slash_cd > 0.0f) {
            float k = P.slash_cd / 0.30f;
            k_ui_rect(cut.x, cut.y, cut.w, cut.h * k, kcolor_rgba(0.0f, 0.0f, 0.0f, 0.55f));
        }
        if (P.dash_cd > 0.0f) {
            float k = P.dash_cd / 0.85f;
            k_ui_rect(dash.x, dash.y, dash.w, dash.h * k, kcolor_rgba(0.0f, 0.0f, 0.0f, 0.55f));
        }

        (void)cut_down;
        (void)dash_down;
    }

    /* 调试信息 */
    char dbg[64];
    snprintf(dbg, sizeof(dbg), "%d FPS  %d DC", (int)(k_engine_fps() + 0.5f), k_engine_draw_calls());
    k_ui_text(dbg, 12.0f, VH - 14.0f, 0.65f, kcolor_rgba(0.55f, 0.62f, 0.72f, 0.55f));
}

/* --------------------------- 菜单 ---------------------------------- */
/* 开新一局（菜单按钮与 QA autostart 共用） */
static void start_run(void) {
    G.state = ST_PLAY;
    G.t = 0.0f;
    G.wave = -1;
    G.score = 0;
    G.kills = 0;
    G.combo = 0;
    G.combo_best = 0;
    G.comboT = 0.0f;
    G.wave_gap = 0.6f;
    G.spawn_left = 0;
    G.freeze = 0.0f;
    G.flash = 0.0f;
    G.hurt = 0.0f;
    G.banner[0] = 0;
    G.banner_t = 0.0f;
    memset(E, 0, sizeof(E));
    memset(PR, 0, sizeof(PR));
    memset(PA, 0, sizeof(PA));
    memset(FT, 0, sizeof(FT));
    player_reset();
    P.invuln = 1.5f;          /* 开局无敌，避免一波刷脸 */
    KLOGI("[START] 开局 wave=1");
    snprintf(G.banner, sizeof(G.banner), "WAVE 01");
    G.banner_t = 1.2f;
  }

static void draw_menu(float t) {
    /* 压暗背景 */
    k_ui_rect(0, 0, VW, VH, kcolor_rgba(0.02f, 0.03f, 0.04f, 0.72f));

    float title_y = 62.0f;
    float bob = sinf(t * 1.2f) * 2.0f;
    k_ui_text_center("RESIDUE", VW * 0.5f, title_y + bob, 3.2f, kcolor_hex(0xF2F0EAFF));
    k_ui_text_center("KURO ENGINE // GEN3", VW * 0.5f, title_y + 34.0f + bob, 0.95f,
                     kcolor_hex(0xE5484DFF));
    k_ui_text_center("HARDCORE 2D / C11 + KOTLIN", VW * 0.5f, title_y + 46.0f + bob, 0.7f,
                     kcolor_hex(0x6E7987FF));

    krect start = krect_make(VW * 0.5f - 78.0f, 132.0f, 156.0f, 44.0f);
    if (k_ui_button("START", start, 1.2f, true)) {
        start_run();
        sfx(KSND_UI, 0.8f, 1.0f);
    }

    char qbuf[32];
    const char* qn = G.quality == 0 ? "HIGH" : (G.quality == 2 ? "LOW" : "BALANCED");
    snprintf(qbuf, sizeof(qbuf), "QUALITY: %s", qn);
    krect qr = krect_make(VW * 0.5f - 78.0f, 184.0f, 156.0f, 28.0f);
    if (k_ui_button(qbuf, qr, 0.8f, false)) {
        G.quality = (G.quality + 1) % 3;
        k_engine_set_quality(G.quality);
        k_platform_notify_config(G.quality, G.sfx);
        sfx(KSND_UI, 0.6f, 1.2f);
    }

    char sbuf[32];
    snprintf(sbuf, sizeof(sbuf), "SOUND: %s", G.sfx ? "ON" : "OFF");
    krect sr = krect_make(VW * 0.5f - 78.0f, 218.0f, 156.0f, 28.0f);
    if (k_ui_button(sbuf, sr, 0.8f, false)) {
        G.sfx = !G.sfx;
        k_audio_set_enabled(G.sfx);
        k_platform_notify_config(G.quality, G.sfx);
    }

    k_ui_text_center("MOVE: LEFT STICK   CUT: ATTACK   DASH: I-FRAMES", VW * 0.5f, 254.0f, 0.55f,
                     kcolor_rgba(0.45f, 0.52f, 0.62f, 0.9f));
}

static void draw_pause(void) {
    k_ui_rect(0, 0, VW, VH, kcolor_rgba(0.01f, 0.02f, 0.03f, 0.78f));
    k_ui_text_center("PAUSED", VW * 0.5f, 78.0f, 2.4f, kcolor_hex(0xF2F0EAFF));

    krect r1 = krect_make(VW * 0.5f - 70.0f, 112.0f, 140.0f, 34.0f);
    if (k_ui_button("RESUME", r1, 1.0f, true)) {
        G.state = ST_PLAY;
        sfx(KSND_UI, 0.7f, 1.0f);
    }
    krect r2 = krect_make(VW * 0.5f - 70.0f, 152.0f, 140.0f, 30.0f);
    if (k_ui_button("RESTART", r2, 0.9f, false)) {
        G.state = ST_PLAY;
        G.t = 0.0f;
        G.wave = -1;
        G.score = 0;
        G.kills = 0;
        G.combo = 0;
        G.wave_gap = 0.6f;
        G.spawn_left = 0;
        memset(E, 0, sizeof(E));
        memset(PR, 0, sizeof(PR));
        player_reset();
        sfx(KSND_UI, 0.7f, 0.9f);
    }
    krect r3 = krect_make(VW * 0.5f - 70.0f, 188.0f, 140.0f, 30.0f);
    if (k_ui_button("QUIT", r3, 0.9f, false)) {
        G.state = ST_MENU;
        G.t = 0.0f;
        sfx(KSND_UI, 0.7f, 0.8f);
    }

    char buf[48];
    snprintf(buf, sizeof(buf), "WAVE %d   KILLS %d   SCORE %d", G.wave + 1, G.kills, G.score);
    k_ui_text_center(buf, VW * 0.5f, 232.0f, 0.7f, kcolor_hex(0x7C8794FF));
}

static void draw_dead(void) {
    k_ui_rect(0, 0, VW, VH, kcolor_rgba(0.08f, 0.01f, 0.02f, 0.72f));
    k_ui_text_center("SEALED", VW * 0.5f, 76.0f, 3.0f, kcolor_hex(0xE5484DFF));
    k_ui_text_center("THE BLADE FALLS SILENT", VW * 0.5f, 100.0f, 0.7f, kcolor_hex(0x7C8794FF));

    char buf[64];
    snprintf(buf, sizeof(buf), "SCORE %d", G.score);
    k_ui_text_center(buf, VW * 0.5f, 132.0f, 1.6f, kcolor_hex(0xF2F0EAFF));
    snprintf(buf, sizeof(buf), "WAVE %d   KILLS %d   MAX COMBO %d", G.wave + 1, G.kills, G.combo_best);
    k_ui_text_center(buf, VW * 0.5f, 150.0f, 0.7f, kcolor_hex(0x7C8794FF));

    krect r1 = krect_make(VW * 0.5f - 70.0f, 178.0f, 140.0f, 36.0f);
    if (k_ui_button("RETRY", r1, 1.1f, true)) {
        G.state = ST_PLAY;
        G.t = 0.0f;
        G.wave = -1;
        G.score = 0;
        G.kills = 0;
        G.combo = 0;
        G.combo_best = 0;
        G.wave_gap = 0.6f;
        G.spawn_left = 0;
        memset(E, 0, sizeof(E));
        memset(PR, 0, sizeof(PR));
        player_reset();
        sfx(KSND_UI, 0.8f, 1.1f);
    }
    krect r2 = krect_make(VW * 0.5f - 70.0f, 222.0f, 140.0f, 30.0f);
    if (k_ui_button("MENU", r2, 0.9f, false)) {
        G.state = ST_MENU;
        G.t = 0.0f;
        sfx(KSND_UI, 0.7f, 0.9f);
    }
}

/* ------------------------------------------------------------------ */
/* 钩子实现                                                           */
/* ------------------------------------------------------------------ */
static void game_init(void) {
    memset(&G, 0, sizeof(G));
    memset(E, 0, sizeof(E));
    memset(PR, 0, sizeof(PR));
    memset(PA, 0, sizeof(PA));
    memset(FT, 0, sizeof(FT));

    G.state = ST_MENU;
    G.quality = k_engine_quality();
    G.sfx = k_audio_enabled();

    k_cam_init(&CAM, VW, VH);
    player_reset();
    load_assets();

    G.best = 0;
    KLOGI("《残响》初始化完成");
}

static void game_resize(int w, int h) {
    (void)w; (void)h;
    CAM.vw = VW;
    CAM.vh = VH;
}

static void game_update(float dt) {
    /* QA / 冒烟测试：带 --ez autostart true 启动时直接进战斗 */
    if (G.state == ST_MENU && k_engine_autostart() && G.t > 0.25f) start_run();
    G.t += dt;
    G.flash = KURO_MAX(0.0f, G.flash - dt * 4.5f);
    G.hurt = KURO_MAX(0.0f, G.hurt - dt * 2.6f);
    if (G.banner_t > 0.0f) G.banner_t -= dt;

    /* 命中停顿：几乎冻结时间，但保留极小推进，避免完全静止感 */
    if (G.freeze > 0.0f) {
        G.freeze -= dt;
        dt *= 0.08f;
    }

    k_cam_update(&CAM, dt);

    if (G.state == ST_PLAY) {
        update_stick();

        /* 按钮判定放在渲染里会晚一帧，这里复用渲染层的按钮矩形做逻辑判定 */
        bool cut_held = false, dash_held = false;
        for (int i = 0; i < k_input_count(); i++) {
            const k_pointer* p = k_input_at(i);
            if (!p || !p->down) continue;
            if (krect_contains(krect_make(VW - 86.0f, VH - 66.0f, 64.0f, 54.0f), p->pos)) cut_held = true;
            if (krect_contains(krect_make(VW - 156.0f, VH - 54.0f, 60.0f, 42.0f), p->pos)) dash_held = true;
        }
        if (cut_held) try_slash();
        if (dash_held) try_dash();

        update_player(dt);
        update_enemies(dt);
        update_projectiles(dt);
        update_waves(dt);

        G.comboT -= dt;
        if (G.comboT <= 0.0f) G.combo = 0;
    } else {
        G.comboT -= dt;
        if (G.comboT <= 0.0f) G.combo = 0;
    }

    if (G.state == ST_DEAD) {
        update_particles(dt);
    } else if (G.state == ST_PLAY) {
        update_particles(dt);
    }

    /* 系统返回键 */
    if (k_input_take_back()) {
        if (G.state == ST_PLAY) G.state = ST_PAUSE;
        else if (G.state == ST_PAUSE) G.state = ST_PLAY;
        else if (G.state == ST_DEAD) G.state = ST_MENU;
    }
}

static void game_render(float alpha) {
    (void)alpha;
    k_post* post = k_engine_post();
    post->flash = G.flash;
    post->hurt = G.hurt;

    draw_background(G.time);

    if (G.state == ST_MENU) {
        draw_props();
        draw_menu(G.t);
        return;
    }

    draw_props();
    draw_entities();
    draw_projectiles();
    draw_slash_fx();
    draw_particles();
    draw_hud();

    if (G.state == ST_PAUSE) draw_pause();
    else if (G.state == ST_DEAD) draw_dead();
}

static void game_set_paused(bool paused) {
    if (paused && G.state == ST_PLAY) G.state = ST_PAUSE;
}

static const k_game_hooks HOOKS = {
    "RESIDUE",
    game_init,
    game_resize,
    game_update,
    game_render,
    game_set_paused
};

const k_game_hooks* residue_game(void) { return &HOOKS; }