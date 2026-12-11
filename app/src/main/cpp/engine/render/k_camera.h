/* KURO Engine Gen3 — 摄像机（含冲击震动与缩放） */
#ifndef KURO_CAMERA_H
#define KURO_CAMERA_H

#include "k_common.h"
#include "k_math.h"

typedef struct {
    kvec2 pos;        /* 视野中心（世界坐标） */
    float zoom;
    int vw, vh;

    kvec2 shake_off;
    float shake_amp;
    float shake_t;
    float shake_dur;
    krng rng;

    float zoom_punch; /* 命中时的瞬时拉近 */
} k_camera;

void  k_cam_init(k_camera* c, int vw, int vh);
void  k_cam_target(k_camera* c, kvec2 center, float zoom);
void  k_cam_shake(k_camera* c, float amplitude, float duration);
void  k_cam_punch(k_camera* c, float amount);
void  k_cam_update(k_camera* c, float dt);

static inline kvec2 k_cam_to_screen(const k_camera* c, kvec2 world) {
    kvec2 s;
    s.x = (world.x - c->pos.x) * c->zoom + c->vw * 0.5f + c->shake_off.x;
    s.y = (world.y - c->pos.y) * c->zoom + c->vh * 0.5f + c->shake_off.y;
    return s;
}

#endif