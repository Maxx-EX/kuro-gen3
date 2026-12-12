/* KURO Engine Gen3 — 引擎核心（固定步长主循环 + 游戏钩子） */
#ifndef KURO_ENGINE_H
#define KURO_ENGINE_H

#include "k_common.h"
#include "render/k_gfx.h"

#define KURO_VIRTUAL_W 480
#define KURO_VIRTUAL_H 270

typedef struct {
    const char* name;
    void (*init)(void);
    void (*resize)(int w, int h);
    void (*update)(float dt);
    void (*render)(float alpha);   /* alpha: 插值系数 0..1 */
    void (*set_paused)(bool paused);
} k_game_hooks;

void k_engine_set_game(const k_game_hooks* hooks);
void k_engine_start(void);         /* 置位运行标志（须在拉起线程前调用） */
void k_engine_run(void);           /* 阻塞运行，直到 k_engine_stop */
void k_engine_stop(void);
void k_engine_toggle_pause(void);
void k_engine_set_paused(bool paused);
bool k_engine_is_paused(void);

/* 供游戏层读取的引擎状态 */
float k_engine_time(void);
float k_engine_fps(void);
int   k_engine_frame(void);
int   k_engine_draw_calls(void);

/* ------------------------------------------------------------------
 * AI 内容注入（大模型由 Kotlin 侧调用，这里只接收校验后的 JSON 文本）
 * 在 k_engine_start 之前调用即可生效；传 NULL 表示恢复内置关卡。
 * ------------------------------------------------------------------ */
void k_engine_set_ai_world(const char* json, int len);
const char* k_engine_ai_world(int* len);

/* 跳过标题菜单直接进战斗（QA / 冒烟测试用） */
void k_engine_set_autostart(bool on);
bool k_engine_autostart(void);

/* 设置画质档位 0 高 / 1 均衡 / 2 省电 */
void k_engine_set_quality(int q);
/* 后处理参数（游戏层可写 flash / hurt 做打击反馈） */
k_post* k_engine_post(void);
int  k_engine_quality(void);

#endif