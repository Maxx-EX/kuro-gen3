#include "k_engine.h"
#include "core/k_log.h"
#include "core/k_math.h"
#include "platform/k_input.h"
#include "render/k_batch.h"
#include "render/k_font.h"
#include "render/k_gfx.h"
#include "render/k_ui.h"
#include <time.h>
#include <unistd.h>

static const k_game_hooks* g_game = NULL;
static k_font g_font;
static volatile bool g_running = false;
static volatile bool g_paused = false;

static double g_time = 0.0;
static float g_fps = 0.0f;
static int g_frame = 0;
static int g_quality = 1;
static k_post g_post;
static float g_q_accum = 0.0f;
static int g_q_frames = 0;

static volatile bool g_autostart = false;

void k_engine_set_autostart(bool on) { g_autostart = on; }
bool k_engine_autostart(void) { return g_autostart; }

static char* g_ai_world = NULL;
static int g_ai_world_len = 0;

void k_engine_set_ai_world(const char* json, int len) {
    if (g_ai_world) { free(g_ai_world); g_ai_world = NULL; g_ai_world_len = 0; }
    if (!json) return;
    if (len <= 0) len = (int)strlen(json);
    if (len <= 0) return;
    if (len > 64 * 1024) len = 64 * 1024;
    g_ai_world = (char*)malloc((size_t)len + 1);
    if (!g_ai_world) { len = 0; return; }
    memcpy(g_ai_world, json, (size_t)len);
    g_ai_world[len] = 0;
    g_ai_world_len = len;
    KLOGI("AI 关卡数据已注入: %d 字节", len);
}

const char* k_engine_ai_world(int* len) {
    if (len) *len = g_ai_world_len;
    return g_ai_world;
}

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

void k_engine_set_game(const k_game_hooks* hooks) { g_game = hooks; }
float k_engine_time(void) { return (float)g_time; }
float k_engine_fps(void) { return g_fps; }
int k_engine_frame(void) { return g_frame; }
int k_engine_draw_calls(void) { return k_batch_draw_calls(); }
bool k_engine_is_paused(void) { return g_paused; }
void k_engine_stop(void) { g_running = false; }

void k_engine_set_paused(bool paused) {
    if (g_paused == paused) return;
    g_paused = paused;
    if (g_game && g_game->set_paused) g_game->set_paused(paused);
}

void k_engine_toggle_pause(void) { k_engine_set_paused(!g_paused); }

void k_engine_set_quality(int q) { g_quality = KURO_CLAMP(q, 0, 2); }
k_post* k_engine_post(void) { return &g_post; }
int k_engine_quality(void) { return g_quality; }

void k_engine_start(void) {
    g_running = true;
    g_paused = false;
}

void k_engine_run(void) {
    /* 注意：运行标志由 k_engine_start 设置，避免"创建线程后立刻 surfaceDestroyed"
     * 时把 stop 请求覆盖掉，造成 join 永久阻塞。 */
    g_paused = false;
    g_time = 0.0;

    k_input_set_viewport(k_gfx_surface_w(), k_gfx_surface_h(), KURO_VIRTUAL_W, KURO_VIRTUAL_H);

    if (!k_batch_init()) {
        KLOGE("批量渲染器初始化失败");
        return;
    }
    if (!k_font_load(&g_font, "font.qoi", 6, 8, 16, 96)) {
        KLOGW("字体缺失，HUD 将不可见");
    }
    k_ui_init(&g_font);

    k_post* post = &g_post;
    memset(post, 0, sizeof(*post));
    post->vignette = 0.55f;
    post->scan = 0.22f;
    post->grain = 0.03f;
    post->aberr = 1.2f;

    if (g_game && g_game->init) g_game->init();
    if (g_game && g_game->resize) g_game->resize(KURO_VIRTUAL_W, KURO_VIRTUAL_H);

    const float STEP = 1.0f / 120.0f;
    double last = now_seconds();
    double acc = 0.0;
    g_frame = 0;

    while (g_running) {
        double t0 = now_seconds();
        float dt = (float)(t0 - last);
        last = t0;
        if (dt > 0.25f) dt = 0.25f;

        if (g_paused) {
            /* 暂停时不做逻辑，也不重绘，降低功耗 */
            usleep(16000);
            continue;
        }

        /* 输入每"渲染帧"只 drain 一次：这样一帧内跑多个逻辑步时，
         * just_down / just_up 不会被中间步清掉（否则点击会丢）。 */
        k_input_set_viewport(k_gfx_surface_w(), k_gfx_surface_h(), KURO_VIRTUAL_W, KURO_VIRTUAL_H);
        k_input_begin_frame(dt);

        acc += dt;
        int steps = 0;
        while (acc >= STEP && steps < 8) {
            if (g_game && g_game->update) g_game->update(STEP);
            acc -= STEP;
            g_time += STEP;
            steps++;
        }
        if (steps == 8) acc = 0.0;

        float alpha = (float)(acc / STEP);

        k_gfx_begin(KURO_VIRTUAL_W, KURO_VIRTUAL_H);
        k_batch_begin(KURO_VIRTUAL_W, KURO_VIRTUAL_H);
        if (g_game && g_game->render) g_game->render(alpha);
        k_batch_end();

        /* 画质档位影响后处理开销 */
        if (g_quality == 2) { post->grain = 0.0f; post->aberr = 0.6f; post->scan = 0.12f; }
        else if (g_quality == 0) { post->grain = 0.045f; post->aberr = 1.8f; post->scan = 0.3f; }
        else { post->grain = 0.03f; post->aberr = 1.2f; post->scan = 0.22f; }
        post->time = (float)g_time;
        /* 游戏层每帧写 flash/hurt，引擎不重置，由游戏自己衰减 */
        k_gfx_end(post);
        k_gfx_swap();
        k_input_end_frame();

        g_frame++;
        g_q_frames++;
        g_q_accum += dt;
        if (g_q_accum >= 0.5f) {
            g_fps = (float)g_q_frames / g_q_accum;
            g_q_accum = 0.0f;
            g_q_frames = 0;
        }

        /* 限帧：目标 60Hz，省电档 30Hz */
        double target = (g_quality == 2) ? (1.0 / 30.0) : (1.0 / 61.0);
        double spent = now_seconds() - t0;
        if (spent < target) {
            double sleep_s = target - spent;
            usleep((useconds_t)(sleep_s * 1e6));
        }
    }

    k_batch_end();
    k_font_free(&g_font);
    k_batch_shutdown();
    KLOGI("引擎循环退出，共 %d 帧", g_frame);
}