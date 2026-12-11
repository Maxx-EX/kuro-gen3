/* KURO Engine Gen3 — 图形设备层
 *
 * 职责：
 *  1. EGL / GLES3 上下文生命周期
 *  2. 480x270（可配）虚拟分辨率离屏帧缓冲 —— 保证像素风在不同 DPI 下一致
 *  3. 后处理管线（扫描线 / 暗角 / 色散 / 颗粒 / 闪白 / 受伤红边 / 淡入淡出）
 *  4. 纹理对象封装
 */
#ifndef KURO_GFX_H
#define KURO_GFX_H

#include "k_common.h"
#include <GLES3/gl3.h>
#include <android/native_window.h>

typedef struct {
    float flash;     /* 全屏闪光 0..1 */
    float hurt;      /* 受伤脉冲 0..1 */
    float aberr;     /* 色散强度（像素） */
    float vignette;  /* 暗角 0..1 */
    float scan;      /* 扫描线 0..1 */
    float grain;     /* 噪点 0..1 */
    float fade;      /* 黑场 0..1 */
    float time;      /* 秒，用于噪点动画 */
} k_post;

bool k_gfx_init(ANativeWindow* window);
void k_gfx_shutdown(void);
void k_gfx_resize(int surface_w, int surface_h);
int  k_gfx_surface_w(void);
int  k_gfx_surface_h(void);

void k_gfx_begin(int virtual_w, int virtual_h);
void k_gfx_end(const k_post* post);
void k_gfx_swap(void);

GLuint k_gfx_make_texture(int w, int h, const void* rgba);
void   k_gfx_free_texture(GLuint tex);
GLuint k_gfx_white_texture(void);

/* 探测 GPU 信息（可在无游戏上下文时调用，内部创建临时 EGL 上下文） */
bool k_gfx_probe(char* out, int out_size);

#endif