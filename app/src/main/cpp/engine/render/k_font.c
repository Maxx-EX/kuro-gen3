#include "k_font.h"
#include "k_batch.h"
#include "k_asset.h"
#include "k_gfx.h"
#include "k_log.h"
#include <stdio.h>

bool k_font_load(k_font* f, const char* asset_path, int cell_w, int cell_h, int cols, int count) {
    memset(f, 0, sizeof(*f));
    unsigned char* rgba = NULL;
    int w = 0, h = 0;
    if (!k_asset_load_qoi(asset_path, &rgba, &w, &h)) return false;

    f->tex = k_gfx_make_texture(w, h, rgba);
    free(rgba);
    f->tex_w = w;
    f->tex_h = h;
    f->cell_w = cell_w;
    f->cell_h = cell_h;
    f->cols = cols;
    f->first_char = 32;
    f->count = count;
    KLOGI("font 载入 %s (%dx%d, %d 字形)", asset_path, w, h, count);
    return f->tex != 0;
}

void k_font_free(k_font* f) {
    if (f->tex) k_gfx_free_texture(f->tex);
    memset(f, 0, sizeof(*f));
}

/* 位图字体只允许整数倍放大：
 * NEAREST 采样下 0.8x / 1.33x 这类比例会漏列，字会被"啃"掉一笔（N 看成 M）。
 * 所以所有调用点的小数比例统一归一到 >=1 的整数倍。 */
static float norm_scale(float scale) {
    if (!(scale > 0.0f)) return 1.0f;
    if (scale < 1.0f) return 1.0f;
    return floorf(scale + 0.5f);
}

float k_font_measure(const k_font* f, float scale, const char* text) {
    if (!f || !text) return 0.0f;
    scale = norm_scale(scale);
    int n = 0;
    for (const char* p = text; *p; p++) n++;
    return (float)n * (float)f->cell_w * scale;
}

float k_font_draw(const k_font* f, float x, float y, float scale, kcolor c, const char* text) {
    if (!f || !f->tex || !text) return x;
    scale = norm_scale(scale);
    float cw = (float)f->cell_w * scale;
    float ch = (float)f->cell_h * scale;
    float u = (float)f->cell_w / (float)f->tex_w;
    float v = (float)f->cell_h / (float)f->tex_h;
    float px = x;

    for (const char* p = text; *p; p++) {
        int ch_index = (int)(unsigned char)*p;
        if (ch_index < f->first_char) { px += cw; continue; }
        int idx = ch_index - f->first_char;
        if (idx >= f->count) { px += cw; continue; }
        if (ch_index != ' ') {
            int col = idx % f->cols;
            int row = idx / f->cols;
            float u0 = (float)col * u;
            float v0 = (float)row * v;
            k_batch_uv(f->tex, px, y, cw, ch, u0, v0, u0 + u, v0 + v, c);
        }
        px += cw;
    }
    return px - x;
}

float k_font_draw_center(const k_font* f, float cx, float cy, float scale, kcolor c, const char* text) {
    float w = k_font_measure(f, scale, text);
    float h = (float)f->cell_h * scale;
    k_font_draw(f, cx - w * 0.5f, cy - h * 0.5f, scale, c, text);
    return w;
}

float k_font_draw_right(const k_font* f, float rx, float y, float scale, kcolor c, const char* text) {
    float w = k_font_measure(f, scale, text);
    k_font_draw(f, rx - w, y, scale, c, text);
    return w;
}

void k_font_format_int(char* out, int cap, int value) {
    snprintf(out, (size_t)cap, "%d", value);
}