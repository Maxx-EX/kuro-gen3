/* KURO Engine Gen3 — 精灵批量渲染器
 *
 * 一次 draw call 提交最多 4096 个四边形（16k 顶点 / 24k 索引）。
 * 坐标为"虚拟像素"，原点左上，y 向下；顶点着色器里换算到 NDC。
 */
#ifndef KURO_BATCH_H
#define KURO_BATCH_H

#include "k_common.h"
#include <GLES3/gl3.h>

typedef enum { KBLEND_ALPHA = 0, KBLEND_ADD = 1, KBLEND_NONE = 2 } kblend;

bool k_batch_init(void);
void k_batch_shutdown(void);

void k_batch_begin(int virtual_w, int virtual_h);
void k_batch_end(void);                 /* 提交剩余顶点 */
void k_batch_flush(void);

void k_batch_set_blend(kblend mode);

/* 纹理整图（uv = 0..1） */
void k_batch_quad(GLuint tex, float x, float y, float w, float h, kcolor c);
/* 纹理子区域（uv 为 0..1 归一化） */
void k_batch_uv(GLuint tex, float x, float y, float w, float h,
                float u0, float v0, float u1, float v1, kcolor c);
/* 以 (ox,oy) 为轴心旋转（像素，相对左上角） */
void k_batch_uv_pivot(GLuint tex, float x, float y, float w, float h,
                      float u0, float v0, float u1, float v1,
                      float ox, float oy, float rot, kcolor c);

/* 统计 */
int k_batch_draw_calls(void);
int k_batch_quads(void);

#endif