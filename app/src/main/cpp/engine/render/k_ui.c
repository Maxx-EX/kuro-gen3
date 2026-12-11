#include "k_ui.h"
#include "k_batch.h"
#include "k_gfx.h"
#include "k_input.h"
#include "k_math.h"

static k_font* g_font = NULL;

void k_ui_init(k_font* font) { g_font = font; }
k_font* k_ui_font(void) { return g_font; }

void k_ui_rect(float x, float y, float w, float h, kcolor c) {
    k_batch_quad(k_gfx_white_texture(), x, y, w, h, c);
}

void k_ui_border(float x, float y, float w, float h, float t, kcolor c) {
    k_ui_rect(x, y, w, t, c);
    k_ui_rect(x, y + h - t, w, t, c);
    k_ui_rect(x, y, t, h, c);
    k_ui_rect(x + w - t, y, t, h, c);
}

void k_ui_bar(float x, float y, float w, float h, float frac, kcolor fg, kcolor bg) {
    frac = k_saturate(frac);
    k_ui_rect(x, y, w, h, bg);
    k_ui_rect(x, y, w * frac, h, fg);
}

void k_ui_text(const char* text, float x, float y, float scale, kcolor c) {
    if (g_font) k_font_draw(g_font, x, y, scale, c, text);
}

void k_ui_text_center(const char* text, float cx, float cy, float scale, kcolor c) {
    if (g_font) k_font_draw_center(g_font, cx, cy, scale, c, text);
}

void k_ui_text_right(const char* text, float rx, float y, float scale, kcolor c) {
    if (g_font) k_font_draw_right(g_font, rx, y, scale, c, text);
}

static void draw_button_frame(krect r, bool primary, bool pressed) {
    kcolor base = primary ? kcolor_hex(0xC23A40FF) : kcolor_hex(0x171C24E6);
    if (pressed) base = kcolor_mul(base, 0.72f);
    k_ui_rect(r.x, r.y, r.w, r.h, base);
    kcolor line = primary ? kcolor_hex(0xE5484DFF) : kcolor_hex(0x3A434FFF);
    k_ui_border(r.x, r.y, r.w, r.h, 1.0f, line);
    /* 左侧强调条 */
    k_ui_rect(r.x, r.y, 3.0f, r.h, primary ? kcolor_hex(0xFFD9D2FF) : kcolor_hex(0xE8A33DFF));
}

bool k_ui_button(const char* label, krect r, float scale, bool primary) {
    bool pressed = k_input_held(&r);
    draw_button_frame(r, primary, pressed);
    float isc = scale < 1.0f ? 1.0f : floorf(scale + 0.5f);
    float th = 8.0f * isc;
    k_ui_text_center(label, r.x + r.w * 0.5f, r.y + (r.h - th) * 0.5f, scale,
                     primary ? kcolor_hex(0xFFF6F2FF) : kcolor_hex(0xDCE1E8FF));
    return k_input_tapped(&r);
}

bool k_ui_button_down(const char* label, krect r, float scale, bool primary) {
    bool pressed = k_input_held(&r);
    draw_button_frame(r, primary, pressed);
    float isc = scale < 1.0f ? 1.0f : floorf(scale + 0.5f);
    float th = 8.0f * isc;
    k_ui_text_center(label, r.x + r.w * 0.5f, r.y + (r.h - th) * 0.5f, scale,
                     primary ? kcolor_hex(0xFFF6F2FF) : kcolor_hex(0xDCE1E8FF));
    return pressed;
}