#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
KURO Engine Gen3 — 资源流水线
=============================
把"美术源"（这里的纯 Python 像素画）编译成引擎运行时认识的格式：

  atlas.qoi + atlas.json   精灵图集（QOI 压缩 + JSON 帧表）
  bg.qoi                   480x270 场景背景
  font.qoi                 5x7 位图字体（16x6 网格）
  world.json               波次数据（数据驱动关卡）

QOI 编码器是自写的，解码端见 app/src/main/cpp/engine/io/k_qoi.c。
运行：  python3 tools/pack_assets.py
"""

import json
import math
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "app", "src", "main", "assets")

# ---------------------------------------------------------------- 调色板
INK      = (8, 10, 14, 255)
DARK     = (22, 27, 36, 255)
DARK2    = (33, 40, 52, 255)
STEEL    = (58, 68, 84, 255)
LIGHT    = (124, 138, 158, 255)
BONE     = (232, 230, 223, 255)
RED      = (185, 50, 58, 255)
RED_HI   = (232, 72, 77, 255)
EMBER    = (232, 163, 61, 255)
JADE     = (79, 214, 176, 255)
CLEAR    = (0, 0, 0, 0)


class Img:
    def __init__(self, w, h, fill=CLEAR):
        self.w = w
        self.h = h
        self.d = bytearray(bytes(fill) * (w * h))

    def p(self, x, y, c):
        x = int(x)
        y = int(y)
        if 0 <= x < self.w and 0 <= y < self.h:
            i = (y * self.w + x) * 4
            a = c[3]
            if a >= 255:
                self.d[i:i + 4] = bytes(c)
            elif a > 0:
                ia = 255 - a
                self.d[i] = (c[0] * a + self.d[i] * ia) // 255
                self.d[i + 1] = (c[1] * a + self.d[i + 1] * ia) // 255
                self.d[i + 2] = (c[2] * a + self.d[i + 2] * ia) // 255
                self.d[i + 3] = min(255, a + self.d[i + 3] * ia // 255)

    def box(self, x, y, w, h, c):
        for yy in range(int(y), int(y + h)):
            for xx in range(int(x), int(x + w)):
                self.p(xx, yy, c)

    def hline(self, x0, x1, y, c):
        for x in range(int(x0), int(x1) + 1):
            self.p(x, y, c)

    def vline(self, x, y0, y1, c):
        for y in range(int(y0), int(y1) + 1):
            self.p(x, y, c)

    def ellipse(self, cx, cy, rx, ry, c):
        for yy in range(int(cy - ry), int(cy + ry) + 1):
            for xx in range(int(cx - rx), int(cx + rx) + 1):
                dx = (xx - cx) / max(rx, 0.001)
                dy = (yy - cy) / max(ry, 0.001)
                if dx * dx + dy * dy <= 1.0:
                    self.p(xx, yy, c)

    def line(self, x0, y0, x1, y1, c):
        x0, y0, x1, y1 = int(x0), int(y0), int(x1), int(y1)
        dx = abs(x1 - x0)
        dy = -abs(y1 - y0)
        sx = 1 if x0 < x1 else -1
        sy = 1 if y0 < y1 else -1
        err = dx + dy
        while True:
            self.p(x0, y0, c)
            if x0 == x1 and y0 == y1:
                break
            e2 = 2 * err
            if e2 >= dy:
                err += dy
                x0 += sx
            if e2 <= dx:
                err += dx
                y0 += sy

    def blit(self, src, ox, oy):
        for y in range(src.h):
            for x in range(src.w):
                i = (y * src.w + x) * 4
                c = tuple(src.d[i:i + 4])
                if c[3] > 0:
                    self.p(ox + x, oy + y, c)


# ---------------------------------------------------------------- QOI
def qoi_encode(img):
    w, h, data = img.w, img.h, img.d
    out = bytearray(b"qoif")
    out += struct.pack(">II", w, h)
    out += bytes([4, 0])              # 4 channels, sRGB

    index = [(0, 0, 0, 0)] * 64
    px = (0, 0, 0, 255)
    run = 0

    for i in range(w * h):
        r, g, b, a = data[i * 4:i * 4 + 4]
        if (r, g, b, a) == px:
            run += 1
            if run == 62:
                out.append(0xC0 | (run - 1))
                run = 0
            continue
        if run > 0:
            out.append(0xC0 | (run - 1))
            run = 0
        idx = (r * 3 + g * 5 + b * 7 + a * 11) % 64
        if index[idx] == (r, g, b, a):
            out.append(idx)
        else:
            index[idx] = (r, g, b, a)
            if a == px[3]:
                dr, dg, db = r - px[0], g - px[1], b - px[2]
                if -2 <= dr <= 1 and -2 <= dg <= 1 and -2 <= db <= 1:
                    out.append(0x40 | ((dr + 2) << 4) | ((dg + 2) << 2) | (db + 2))
                else:
                    drdg, dbdg = dr - dg, db - dg
                    if -8 <= drdg <= 7 and -32 <= dg <= 31 and -8 <= dbdg <= 7:
                        out.append(0x80 | (dg + 32))
                        out.append(((drdg + 8) << 4) | (dbdg + 8))
                    else:
                        out.append(0xFE)
                        out += bytes([r, g, b])
            else:
                out.append(0xFF)
                out += bytes([r, g, b, a])
        px = (r, g, b, a)

    if run > 0:
        out.append(0xC0 | (run - 1))
    out += b"\x00" * 7 + b"\x01"
    return bytes(out)


# ---------------------------------------------------------------- 字体
FONT = {
    " ": "00000/00000/00000/00000/00000/00000/00000",
    "!": "00100/00100/00100/00100/00100/00000/00100",
    "'": "00100/00100/00000/00000/00000/00000/00000",
    "(": "00010/00100/01000/01000/01000/00100/00010",
    ")": "01000/00100/00010/00010/00010/00100/01000",
    "+": "00000/00100/00100/11111/00100/00100/00000",
    ",": "00000/00000/00000/00000/00110/00110/00100",
    "-": "00000/00000/00000/11111/00000/00000/00000",
    ".": "00000/00000/00000/00000/00000/00110/00110",
    "/": "00001/00010/00010/00100/01000/01000/10000",
    ":": "00000/00100/00100/00000/00100/00100/00000",
    "<": "00010/00100/01000/10000/01000/00100/00010",
    "=": "00000/00000/11111/00000/11111/00000/00000",
    ">": "01000/00100/00010/00001/00010/00100/01000",
    "?": "01110/10001/00001/00010/00100/00000/00100",
    "%": "11001/11010/00010/00100/01000/01011/10011",
    "0": "01110/10001/10011/10101/11001/10001/01110",
    "1": "00100/01100/00100/00100/00100/00100/01110",
    "2": "01110/10001/00001/00010/00100/01000/11111",
    "3": "11111/00010/00100/00010/00001/10001/01110",
    "4": "00010/00110/01010/10010/11111/00010/00010",
    "5": "11111/10000/11110/00001/00001/10001/01110",
    "6": "00110/01000/10000/11110/10001/10001/01110",
    "7": "11111/00001/00010/00100/01000/01000/01000",
    "8": "01110/10001/10001/01110/10001/10001/01110",
    "9": "01110/10001/10001/01111/00001/00010/01100",
    "A": "01110/10001/10001/11111/10001/10001/10001",
    "B": "11110/10001/10001/11110/10001/10001/11110",
    "C": "01110/10001/10000/10000/10000/10001/01110",
    "D": "11110/10001/10001/10001/10001/10001/11110",
    "E": "11111/10000/10000/11110/10000/10000/11111",
    "F": "11111/10000/10000/11110/10000/10000/10000",
    "G": "01110/10001/10000/10111/10001/10001/01110",
    "H": "10001/10001/10001/11111/10001/10001/10001",
    "I": "11111/00100/00100/00100/00100/00100/11111",
    "J": "00111/00010/00010/00010/00010/10010/01100",
    "K": "10001/10010/10100/11000/10100/10010/10001",
    "L": "10000/10000/10000/10000/10000/10000/11111",
    "M": "10001/11011/10101/10101/10001/10001/10001",
    "N": "10001/11001/10101/10011/10001/10001/10001",
    "O": "01110/10001/10001/10001/10001/10001/01110",
    "P": "11110/10001/10001/11110/10000/10000/10000",
    "Q": "01110/10001/10001/10001/10101/10010/01101",
    "R": "11110/10001/10001/11110/10100/10010/10001",
    "S": "01111/10000/10000/01110/00001/00001/11110",
    "T": "11111/00100/00100/00100/00100/00100/00100",
    "U": "10001/10001/10001/10001/10001/10001/01110",
    "V": "10001/10001/10001/10001/10001/01010/00100",
    "W": "10001/10001/10001/10101/10101/11011/10001",
    "X": "10001/10001/01010/00100/01010/10001/10001",
    "Y": "10001/10001/01010/00100/00100/00100/00100",
    "Z": "11111/00001/00010/00100/01000/10000/11111",
}


def build_font():
    cols, rows = 16, 6
    cw, ch = 6, 8
    img = Img(cols * cw, rows * ch)
    for code in range(32, 128):
        ch_ = chr(code).upper() if code != 32 else " "
        glyph = FONT.get(ch_, FONT[" "])
        idx = code - 32
        ox = (idx % cols) * cw
        oy = (idx // cols) * ch
        for ry, row in enumerate(glyph.split("/")):
            for rx, bit in enumerate(row):
                if bit == "1":
                    img.p(ox + rx, oy + ry, (255, 255, 255, 255))
    return img


# ---------------------------------------------------------------- 角色
def ronin(frame=0, anim="idle"):
    """24x36，脚底在 y=35，朝右。"""
    im = Img(24, 36)
    # 参数
    if anim == "run":
        swing = [(-1, 1), (1, -1), (1, 1), (-1, -1)][frame % 4]
        leg_l, leg_r = swing[0], swing[1]
        body_dy = -1 if frame % 2 else 0
    else:
        leg_l = leg_r = 0
        body_dy = 0

    # 腿
    im.box(9, 24, 3, 10 + leg_l * 2, DARK)
    im.box(13, 24, 3, 10 + leg_r * 2, DARK)
    im.hline(9, 11, 34 - leg_l, INK)
    im.hline(13, 15, 34 - leg_r, INK)

    # 身体
    top = 13 + body_dy
    im.box(8, top, 10, 13, DARK2)
    im.box(8, top, 3, 13, DARK)
    # 腰带
    im.hline(8, 17, top + 9, RED)
    im.hline(8, 17, top + 10, (120, 30, 38, 255))

    # 围巾（拖向左后方）
    im.box(4, top + 1, 5, 2, RED)
    im.box(2, top + 2, 3, 2, (140, 36, 44, 255))
    im.p(3, top + 4, RED_HI)

    # 头
    im.box(9, 4 + body_dy, 7, 8, DARK)
    im.box(10, 5 + body_dy, 5, 3, (40, 47, 60, 255))
    # 面罩
    im.hline(10, 15, 8 + body_dy, BONE)
    im.p(14, 8 + body_dy, INK)
    im.p(15, 8 + body_dy, RED_HI)
    # 发髻
    im.box(11, 1 + body_dy, 3, 3, DARK)
    im.p(12, 0 + body_dy, (40, 47, 60, 255))

    # 手臂 + 刀
    if anim == "slash0":
        im.line(16, top + 4, 21, top - 1, DARK)
        im.line(21, top - 1, 23, top + 6, BONE)
        im.line(22, top + 5, 23, top + 11, STEEL)
    elif anim == "slash1":
        im.line(16, top + 5, 22, top + 6, DARK)
        im.line(21, top + 6, 23, top + 2, BONE)
    elif anim == "dash":
        im.line(15, top + 4, 19, top + 8, DARK)
        im.line(18, top + 7, 23, top + 4, BONE)
    else:
        im.line(16, top + 4, 19, top + 7, DARK)
        im.line(18, top + 6, 23, top + 2, BONE)
        im.line(19, top + 7, 21, top + 10, STEEL)

    # 右侧轮廓光
    im.vline(17, top, top + 12, (52, 62, 78, 255))
    im.p(15, 4 + body_dy, (70, 82, 100, 255))
    im.p(15, 5 + body_dy, (70, 82, 100, 255))
    return im


def grunt(frame=0):
    """20x30"""
    im = Img(20, 30)
    dy = 0 if frame == 0 else 1
    im.box(6, 14 + dy, 8, 12, DARK2)
    im.box(6, 14 + dy, 2, 12, DARK)
    im.box(7, 26, 2, 4, DARK)
    im.box(11, 26, 2, 4, DARK)
    # 头 + 面具
    im.box(6, 6 + dy, 7, 8, DARK)
    im.hline(7, 11, 9 + dy, BONE)
    im.p(8, 9 + dy, RED_HI)
    im.p(10, 9 + dy, RED_HI)
    # 破布
    im.box(5, 15 + dy, 2, 6, (96, 40, 44, 255))
    # 长枪
    im.vline(16, 3, 27, STEEL)
    im.vline(17, 4, 26, DARK2)
    im.box(15, 1, 3, 3, EMBER)
    im.p(16, 0, (255, 236, 190, 255))
    return im


def archer(frame=0):
    """20x30"""
    im = Img(20, 30)
    dy = 0 if frame == 0 else 1
    im.box(6, 14 + dy, 7, 12, DARK2)
    im.box(6, 14 + dy, 2, 12, DARK)
    im.box(7, 26, 2, 4, DARK)
    im.box(10, 26, 2, 4, DARK)
    im.box(6, 6 + dy, 6, 8, DARK)
    im.hline(7, 10, 9 + dy, BONE)
    im.p(9, 9 + dy, RED_HI)
    # 弓
    for i in range(-6, 7):
        x = 15 + int(1.6 * math.cos(i / 7.0 * math.pi))
        im.p(x, 12 + dy + i, (150, 110, 60, 255))
    im.line(16, 7 + dy, 16, 18 + dy, (180, 180, 180, 120))
    # 兜帽尖
    im.p(9, 5 + dy, DARK)
    im.p(9, 4 + dy, DARK)
    return im


def brute(frame=0):
    """30x38"""
    im = Img(30, 38)
    dy = 0 if frame == 0 else 1
    im.box(8, 16 + dy, 14, 16, DARK2)
    im.box(8, 16 + dy, 3, 16, DARK)
    im.box(19, 16 + dy, 3, 16, DARK)
    im.box(10, 32, 4, 6, DARK)
    im.box(16, 32, 4, 6, DARK)
    # 肩甲
    im.box(5, 15 + dy, 6, 6, (44, 52, 66, 255))
    im.box(19, 15 + dy, 6, 6, (44, 52, 66, 255))
    # 头
    im.box(11, 7 + dy, 8, 9, DARK)
    im.hline(12, 18, 11 + dy, BONE)
    im.p(14, 11 + dy, RED_HI)
    im.p(17, 11 + dy, RED_HI)
    # 角
    im.p(11, 6 + dy, BONE)
    im.p(19, 6 + dy, BONE)
    # 大槌
    im.vline(24, 8, 30, (70, 60, 50, 255))
    im.box(21, 2, 9, 8, (76, 66, 56, 255))
    im.box(21, 2, 9, 2, (110, 96, 80, 255))
    im.p(25, 4, EMBER)
    return im


def arrow():
    im = Img(14, 5)
    im.hline(0, 10, 2, (210, 200, 180, 255))
    im.p(11, 1, BONE); im.p(11, 3, BONE); im.p(12, 2, (255, 255, 255, 255))
    im.p(9, 1, (90, 40, 44, 255)); im.p(9, 3, (90, 40, 44, 255))
    return im


def orb():
    im = Img(10, 10)
    im.ellipse(4.5, 4.5, 4, 4, (232, 120, 90, 255))
    im.ellipse(4.5, 4.5, 2, 2, (255, 240, 210, 255))
    return im


def fx_arc():
    im = Img(64, 64)
    for y in range(64):
        for x in range(64):
            dx = (x - 32) / 32.0
            dy = (y - 32) / 32.0
            r = math.hypot(dx, dy)
            a = math.atan2(dy, dx)
            if 0.55 < r < 0.95 and abs(a) < 1.1:
                k = (1 - abs(a) / 1.1) * (1 - abs(r - 0.75) / 0.2)
                v = max(0, min(255, int(k * 255)))
                im.p(x, y, (255, 246, 232, v))
    return im


def prop_bamboo():
    im = Img(24, 60)
    for (bx, hgt, c) in ((6, 56, (44, 58, 46, 255)), (12, 60, (58, 76, 58, 255)), (18, 48, (36, 48, 38, 255))):
        im.vline(bx, 60 - hgt, 59, c)
        for seg in range(60 - hgt, 60, 9):
            im.p(bx, seg, (86, 104, 84, 255))
        # 叶
        for i in range(3):
            lx = bx + (4 if i % 2 == 0 else -5)
            im.line(bx, 60 - hgt + 6 + i * 8, lx, 60 - hgt + 2 + i * 8, (52, 70, 52, 255))
    return im


def prop_lantern():
    im = Img(14, 22)
    im.vline(7, 0, 4, (60, 50, 40, 255))
    im.box(3, 4, 8, 3, (70, 58, 44, 255))
    im.ellipse(6.5, 11, 5.5, 6, (196, 58, 44, 255))
    im.ellipse(6.5, 11, 3.0, 4, (255, 150, 90, 255))
    im.box(3, 16, 8, 2, (70, 58, 44, 255))
    im.vline(6, 18, 21, (200, 60, 48, 255))
    return im


def prop_stone():
    im = Img(20, 12)
    im.ellipse(9, 8, 9, 4, (36, 40, 46, 255))
    im.ellipse(8, 7, 7, 3, (48, 54, 62, 255))
    im.hline(4, 10, 5, (66, 74, 84, 255))
    return im


# ---------------------------------------------------------------- 背景
def build_bg(w=480, h=270):
    """夜战庭院：月亮 / 远山 / 鸟居 / 透视地面。"""
    HORIZON = 146
    im = Img(w, h, (8, 9, 13, 255))

    # 天空
    for y in range(0, HORIZON):
        k = y / float(HORIZON)
        c = (int(7 + 20 * k * k), int(9 + 17 * k * k), int(14 + 24 * k * k), 255)
        im.hline(0, w - 1, y, c)

    # 月亮（在远山之上）
    mx, my, mr = 382, 44, 19
    for i in range(mr * 3, mr, -1):
        a = int(16 * (1 - (i - mr) / (mr * 2.0)))
        if a > 0:
            im.ellipse(mx, my, i, i, (190, 180, 165, a))
    im.ellipse(mx, my, mr, mr, (224, 218, 204, 255))
    im.ellipse(mx - 4, my - 4, mr - 3, mr - 3, (240, 235, 222, 255))

    # 远山（两层）
    def ridge(base_y, amp, color, seed):
        ph = seed
        for x in range(w):
            yy = base_y + int(amp * (0.55 * math.sin(x * 0.009 + ph) + 0.35 * math.sin(x * 0.027 + ph * 2.3)))
            im.vline(x, yy, HORIZON - 1, color)

    ridge(112, 22, (23, 28, 38, 255), 0.7)
    ridge(126, 14, (17, 21, 29, 255), 2.1)

    # 鸟居
    tx, ty = 96, 84
    im.box(tx, ty, 4, 62, (10, 12, 16, 255))
    im.box(tx + 46, ty, 4, 62, (10, 12, 16, 255))
    im.box(tx - 9, ty - 4, 68, 5, (10, 12, 16, 255))
    im.box(tx - 3, ty + 10, 56, 3, (10, 12, 16, 255))

    # 地平线雾气
    for y in range(HORIZON - 10, HORIZON + 8):
        k = 1.0 - abs(y - HORIZON) / 10.0
        a = int(7 * max(0.0, k))
        im.hline(0, w - 1, y, (70, 76, 92, a))

    # 地面：竖向渐变
    for y in range(HORIZON, h):
        k = (y - HORIZON) / float(h - HORIZON)
        base = int(19 - 9 * k)
        im.hline(0, w - 1, y, (base, base + 2, base + 5, 255))

    # 透视横缝（越近越疏）
    for i in range(1, 14):
        k = (i / 13.0) ** 1.7
        y = HORIZON + int(k * (h - HORIZON))
        im.hline(0, w - 1, y, (26, 29, 35, 255))
        if y + 1 < h:
            im.hline(0, w - 1, y + 1, (13, 15, 20, 255))

    # 透视竖缝（汇聚到消失点）
    vpx, vpy = 240, HORIZON
    for gx in range(-560, 1120, 44):
        x_top = vpx + (gx - vpx) * 0.06
        im.line(x_top, vpy, gx, h - 1, (24, 27, 33, 255))

    # 中央战斗区微光（叠加在地面纹理之上）
    for r in range(240, 0, -3):
        a = int(9 * (1 - r / 240.0) ** 1.2)
        if a > 0:
            im.ellipse(240, 228, r, int(r * 0.42), (108, 78, 50, a))

    # 地平线以上的石墙压条，避免"墙"感
    im.hline(0, w - 1, HORIZON, (30, 34, 42, 255))
    im.hline(0, w - 1, HORIZON + 1, (22, 25, 31, 255))

    # 四周压暗
    for x in range(w):
        dx = abs(x - w / 2) / (w / 2)
        for y in range(h):
            dy = abs(y - h / 2) / (h / 2)
            k = (dx ** 2 * 0.85 + dy ** 2 * 0.55) * 0.34
            if k > 0.02:
                i = (y * w + x) * 4
                f = max(0.0, 1.0 - k)
                im.d[i] = int(im.d[i] * f)
                im.d[i + 1] = int(im.d[i + 1] * f)
                im.d[i + 2] = int(im.d[i + 2] * f)
    return im


# ---------------------------------------------------------------- 打包
def pack(sprites, pad=1):
    """货架式装箱。返回 (atlas_img, frames_dict)"""
    size = 256
    order = sorted(sprites.items(), key=lambda kv: -kv[1].h)
    x = y = pad
    shelf_h = 0
    placed = {}
    for name, im in order:
        if x + im.w + pad > size:
            x = pad
            y += shelf_h + pad
            shelf_h = 0
        if y + im.h + pad > size:
            raise RuntimeError("atlas 放不下: " + name)
        placed[name] = (x, y)
        x += im.w + pad
        shelf_h = max(shelf_h, im.h)

    atlas = Img(size, size, CLEAR)
    frames = {}
    for name, im in sprites.items():
        px, py = placed[name]
        atlas.blit(im, px, py)
        frames[name] = [px, py, im.w, im.h]
    return atlas, frames, size


def main():
    os.makedirs(OUT, exist_ok=True)

    sprites = {
        "ronin_idle0": ronin(0, "idle"),
        "ronin_idle1": ronin(1, "idle"),
        "ronin_run0": ronin(0, "run"),
        "ronin_run1": ronin(1, "run"),
        "ronin_run2": ronin(2, "run"),
        "ronin_run3": ronin(3, "run"),
        "ronin_slash0": ronin(0, "slash0"),
        "ronin_slash1": ronin(1, "slash1"),
        "ronin_dash": ronin(0, "dash"),
        "grunt0": grunt(0),
        "grunt1": grunt(1),
        "archer0": archer(0),
        "archer1": archer(1),
        "brute0": brute(0),
        "brute1": brute(1),
        "arrow": arrow(),
        "orb": orb(),
        "fx_arc": fx_arc(),
        "prop_lantern": prop_lantern(),
        "prop_bamboo": prop_bamboo(),
        "prop_stone": prop_stone(),
    }

    atlas, frames, size = pack(sprites)
    with open(os.path.join(OUT, "atlas.qoi"), "wb") as f:
        f.write(qoi_encode(atlas))
    with open(os.path.join(OUT, "atlas.json"), "w", encoding="utf-8") as f:
        json.dump({"texture": "atlas.qoi", "size": size, "frames": frames}, f, indent=1)

    font = build_font()
    with open(os.path.join(OUT, "font.qoi"), "wb") as f:
        f.write(qoi_encode(font))

    bg = build_bg()
    with open(os.path.join(OUT, "bg.qoi"), "wb") as f:
        f.write(qoi_encode(bg))

    world = {
        "arena": {"x0": 18, "x1": 462, "z0": 152, "z1": 258},
        "waves": [
            {"count": 3, "types": [0]},
            {"count": 4, "types": [0, 0, 1]},
            {"count": 5, "types": [0, 1, 0]},
            {"count": 6, "types": [0, 1, 2]},
            {"count": 7, "types": [0, 0, 1, 2]},
            {"count": 8, "types": [1, 0, 2]},
            {"count": 9, "types": [0, 1, 2, 2]},
        ],
    }
    with open(os.path.join(OUT, "world.json"), "w", encoding="utf-8") as f:
        json.dump(world, f, indent=1)

    total = 0
    for name in ("atlas.qoi", "font.qoi", "bg.qoi"):
        p = os.path.join(OUT, name)
        total += os.path.getsize(p)
        print("  %-10s %7d bytes" % (name, os.path.getsize(p)))
    print("资源打包完成，总大小 %.1f KB，图集 %dx%d" % (total / 1024.0, size, size))


if __name__ == "__main__":
    main()