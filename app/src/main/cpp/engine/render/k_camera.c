#include "k_camera.h"

void k_cam_init(k_camera* c, int vw, int vh) {
    memset(c, 0, sizeof(*c));
    c->vw = vw;
    c->vh = vh;
    c->zoom = 1.0f;
    c->pos = kv2(vw * 0.5f, vh * 0.5f);
    krng_seed(&c->rng, 0xC0FFEEull);
}

void k_cam_target(k_camera* c, kvec2 center, float zoom) {
    c->pos = center;
    c->zoom = zoom;
}

void k_cam_shake(k_camera* c, float amplitude, float duration) {
    if (amplitude > c->shake_amp || c->shake_t >= c->shake_dur) {
        c->shake_amp = amplitude;
        c->shake_dur = duration;
        c->shake_t = 0.0f;
    }
}

void k_cam_punch(k_camera* c, float amount) {
    c->zoom_punch = KURO_MAX(c->zoom_punch, amount);
}

void k_cam_update(k_camera* c, float dt) {
    if (c->shake_t < c->shake_dur) {
        c->shake_t += dt;
        float k = 1.0f - k_saturate(c->shake_t / c->shake_dur);
        k = k * k;
        c->shake_off.x = krng_range(&c->rng, -1.0f, 1.0f) * c->shake_amp * k;
        c->shake_off.y = krng_range(&c->rng, -1.0f, 1.0f) * c->shake_amp * k;
    } else {
        c->shake_off.x = k_damp(c->shake_off.x, 0.0f, 18.0f, dt);
        c->shake_off.y = k_damp(c->shake_off.y, 0.0f, 18.0f, dt);
        c->shake_amp = 0.0f;
    }
    c->zoom_punch = k_damp(c->zoom_punch, 0.0f, 9.0f, dt);
}