/* KURO Engine Gen3 — 输入（多指 + 事件队列，跨线程安全）
 *
 * Kotlin 在 UI 线程把 MotionEvent 塞进队列，渲染线程每帧 drain 一次，
 * 因此游戏逻辑永远只看到"这一帧"的快照，不会撕裂。
 */
#ifndef KURO_INPUT_H
#define KURO_INPUT_H

#include "k_common.h"

#define KINPUT_MAX_POINTERS 8

typedef struct {
    int id;
    kvec2 pos;      /* 虚拟像素坐标 */
    kvec2 start;    /* 按下时的位置 */
    bool down;
    bool just_down;
    bool just_up;
    float down_time;
} k_pointer;

void k_input_init(void);
void k_input_set_viewport(int surface_w, int surface_h, int virtual_w, int virtual_h);
void k_input_queue_event(int action, int id, float px, float py);
void k_input_begin_frame(float dt);
void k_input_end_frame(void);

int  k_input_count(void);
const k_pointer* k_input_at(int index);
const k_pointer* k_input_first_down(void);

bool k_input_tapped(const krect* r);      /* 本帧在 r 内按下 */
bool k_input_held(const krect* r);        /* 有手指在 r 内按住 */
bool k_input_released(const krect* r);    /* 本帧在 r 内抬起 */

void k_input_back_event(void);
bool k_input_take_back(void);

#endif