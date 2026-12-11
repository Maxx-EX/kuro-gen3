/* KURO Engine Gen3 — 立即模式 UI 绘制（HUD / 菜单）
 * 所有控件都在渲染线程里即时绘制，没有 retained 控件树。
 */
#ifndef KURO_UI_H
#define KURO_UI_H

#include "k_common.h"
#include "k_font.h"

void k_ui_init(k_font* font);
k_font* k_ui_font(void);

void k_ui_rect(float x, float y, float w, float h, kcolor c);
void k_ui_border(float x, float y, float w, float h, float thickness, kcolor c);
void k_ui_bar(float x, float y, float w, float h, float frac, kcolor fg, kcolor bg);

/* 返回 true 表示本帧被点击 */
bool k_ui_button(const char* label, krect r, float scale, bool primary);
/* 返回 true 表示本帧被按下（用于需要持续按住的按钮） */
bool k_ui_button_down(const char* label, krect r, float scale, bool primary);

void k_ui_text(const char* text, float x, float y, float scale, kcolor c);
void k_ui_text_center(const char* text, float cx, float cy, float scale, kcolor c);
void k_ui_text_right(const char* text, float rx, float y, float scale, kcolor c);

#endif