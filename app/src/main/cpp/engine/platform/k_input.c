#include "k_input.h"
#include "k_math.h"
#include <pthread.h>

typedef struct { int action, id; float x, y; } kevent;

#define KQ_CAP 128
static kevent g_q[KQ_CAP];
static int g_q_head = 0, g_q_tail = 0;
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;

static k_pointer g_ptrs[KINPUT_MAX_POINTERS];
static int g_n = 0;

static int g_sw = 1, g_sh = 1, g_vw = 480, g_vh = 270;
static int g_back = 0;

void k_input_init(void) {
    memset(g_ptrs, 0, sizeof(g_ptrs));
    g_n = 0;
    g_q_head = g_q_tail = 0;
    g_back = 0;
}

void k_input_set_viewport(int surface_w, int surface_h, int virtual_w, int virtual_h) {
    if (surface_w > 0) g_sw = surface_w;
    if (surface_h > 0) g_sh = surface_h;
    g_vw = virtual_w;
    g_vh = virtual_h;
}

void k_input_queue_event(int action, int id, float px, float py) {
    pthread_mutex_lock(&g_mtx);
    int next = (g_q_head + 1) % KQ_CAP;
    if (next != g_q_tail) {
        g_q[g_q_head].action = action;
        g_q[g_q_head].id = id;
        g_q[g_q_head].x = px;
        g_q[g_q_head].y = py;
        g_q_head = next;
    }
    pthread_mutex_unlock(&g_mtx);
}

void k_input_back_event(void) {
    pthread_mutex_lock(&g_mtx);
    g_back = 1;
    pthread_mutex_unlock(&g_mtx);
}

bool k_input_take_back(void) {
    bool v = false;
    pthread_mutex_lock(&g_mtx);
    if (g_back) { g_back = 0; v = true; }
    pthread_mutex_unlock(&g_mtx);
    return v;
}

/* 屏幕像素 -> 虚拟像素（含信箱变换的逆运算） */
static kvec2 to_virtual(float px, float py) {
    float sx = (float)g_sw / (float)g_vw;
    float sy = (float)g_sh / (float)g_vh;
    float s = sx < sy ? sx : sy;
    if (s <= 0.0f) s = 1.0f;
    float offx = (g_sw - g_vw * s) * 0.5f;
    float offy = (g_sh - g_vh * s) * 0.5f;
    return kv2((px - offx) / s, (py - offy) / s);
}

static int find(int id) {
    for (int i = 0; i < g_n; i++) if (g_ptrs[i].id == id) return i;
    return -1;
}

static void on_down(int id, kvec2 v) {
    if (g_n >= KINPUT_MAX_POINTERS) return;
    int i = find(id);
    if (i < 0) {
        i = g_n++;
        g_ptrs[i].id = id;
        g_ptrs[i].down_time = 0.0f;
    }
    g_ptrs[i].pos = v;
    g_ptrs[i].start = v;
    g_ptrs[i].down = true;
    g_ptrs[i].just_down = true;
    g_ptrs[i].just_up = false;
}

static void on_move(int id, kvec2 v) {
    int i = find(id);
    if (i >= 0) g_ptrs[i].pos = v;
}

static void on_up(int id, kvec2 v) {
    int i = find(id);
    if (i >= 0) {
        g_ptrs[i].pos = v;
        g_ptrs[i].down = false;
        g_ptrs[i].just_up = true;
    }
}

void k_input_begin_frame(float dt) {
    /* 清掉上一帧的瞬态 */
    for (int i = 0; i < g_n; i++) {
        g_ptrs[i].just_down = false;
        g_ptrs[i].just_up = false;
    }

    /* drain */
    for (;;) {
        kevent e;
        bool has = false;
        pthread_mutex_lock(&g_mtx);
        if (g_q_tail != g_q_head) {
            e = g_q[g_q_tail];
            g_q_tail = (g_q_tail + 1) % KQ_CAP;
            has = true;
        }
        pthread_mutex_unlock(&g_mtx);
        if (!has) break;

        kvec2 v = to_virtual(e.x, e.y);
        switch (e.action) {
            case 0: on_down(e.id, v); break;
            case 1: on_up(e.id, v); break;
            case 2: on_move(e.id, v); break;
            case 3:
                for (int i = 0; i < g_n; i++) {
                    if (g_ptrs[i].down) { g_ptrs[i].down = false; g_ptrs[i].just_up = true; }
                }
                break;
            default: break;
        }
    }

    /* 计时 + 移除已抬起且空闲的指针 */
    for (int i = 0; i < g_n; i++) {
        if (g_ptrs[i].down) g_ptrs[i].down_time += dt;
    }
}

void k_input_end_frame(void) {
    int w = 0;
    for (int i = 0; i < g_n; i++) {
        if (g_ptrs[i].down || g_ptrs[i].just_up) g_ptrs[w++] = g_ptrs[i];
    }
    g_n = w;
}

int k_input_count(void) { return g_n; }

const k_pointer* k_input_at(int index) {
    if (index < 0 || index >= g_n) return NULL;
    return &g_ptrs[index];
}

const k_pointer* k_input_first_down(void) {
    for (int i = 0; i < g_n; i++) if (g_ptrs[i].down) return &g_ptrs[i];
    return NULL;
}

bool k_input_tapped(const krect* r) {
    for (int i = 0; i < g_n; i++) {
        if (g_ptrs[i].just_down && krect_contains(*r, g_ptrs[i].pos)) return true;
    }
    return false;
}

bool k_input_held(const krect* r) {
    for (int i = 0; i < g_n; i++) {
        if (g_ptrs[i].down && krect_contains(*r, g_ptrs[i].pos)) return true;
    }
    return false;
}

bool k_input_released(const krect* r) {
    for (int i = 0; i < g_n; i++) {
        if (g_ptrs[i].just_up && krect_contains(*r, g_ptrs[i].pos)) return true;
    }
    return false;
}