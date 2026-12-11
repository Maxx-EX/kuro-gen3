/* KURO Engine Gen3 — 位图字体（5x7 字形，6x8 网格，ASCII 32..127） */
#ifndef KURO_FONT_H
#define KURO_FONT_H

#include "k_common.h"
#include <GLES3/gl3.h>

typedef struct {
    GLuint tex;
    int tex_w, tex_h;
    int cell_w, cell_h;
    int cols;
    int first_char;
    int count;
} k_font;

bool  k_font_load(k_font* f, const char* asset_path, int cell_w, int cell_h, int cols, int count);
void  k_font_free(k_font* f);

float k_font_draw(const k_font* f, float x, float y, float scale, kcolor c, const char* text);
float k_font_measure(const k_font* f, float scale, const char* text);
/* 以 (cx, cy) 为中心绘制 */
float k_font_draw_center(const k_font* f, float cx, float cy, float scale, kcolor c, const char* text);
/* 以 (rx, ry) 为右端绘制 */
float k_font_draw_right(const k_font* f, float rx, float y, float scale, kcolor c, const char* text);

/* 数字/文本小工具 */
void k_font_format_int(char* out, int cap, int value);

#endif