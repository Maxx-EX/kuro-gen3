# 架构说明

引擎代号 **Gen3（玄铁）**。设计目标只有三条：

1. **能跑在真机上**：单 `.so`、无第三方依赖、冷启动到第一帧 < 500 ms。
2. **手感优先**：固定步长逻辑、命中停顿、屏幕震动这一层必须是一等公民。
3. **可读**：任何人 `git clone` 后能在半小时内看懂一个完整帧是怎么走完的。

---

## 1. 线程模型

```
UI 线程 (Kotlin)                    渲染线程 (C, pthread)
─────────────────                   ─────────────────────
surfaceCreated                      eglInitialize / GLES3
  └ ANativeWindow_fromSurface  ──▶  k_gfx_init
  └ k_engine_start + pthread_create
MotionEvent                         while (running)
  └ k_input_queue_event  ──队列──▶    ├ k_input_begin_frame  (drain)
onEngineHaptic ◀── JNI 回调 ────     ├ game_update(1/120)
onEngineConfig ◀── JNI 回调 ────     ├ game_render(alpha)
                                     └ k_gfx_end → eglSwapBuffers
surfaceDestroyed
  └ k_engine_stop + pthread_join
```

**为什么输入要过队列**：Android 的 `MotionEvent` 一定在 UI 线程，而游戏逻辑在渲染线程。
共享内存 + 环形队列（`k_input.c`）比加锁读结构体安全，也让"一帧内多次 MOVE"能被正确合并。

**启动/停止竞态**：`k_engine_start()` 在 `pthread_create` **之前**置位运行标志，
配合 `g_abort`，避免"刚创建线程就 surfaceDestroyed"导致 `join` 永久阻塞。

---

## 2. 主循环

```c
dt = clamp(now - last, 0, 0.25)
acc += dt
while (acc >= 1/120 && steps < 8) { update(1/120); acc -= 1/120; }
render(acc * 120)      // 插值系数，供未来做位置插值
```

- 逻辑 120 Hz：挥刀判定窗口（0.03~0.16 s）在这个精度下不会漏帧。
- 渲染 60 Hz（省电档 30 Hz）：`usleep` 补齐剩余时间，避免空转烧电。
- 卡顿保护：一帧最多追 8 个逻辑步，超出直接丢弃累积时间（防"死亡螺旋"）。

---

## 3. 渲染管线

```
虚拟 480×270  ──▶  FBO(RGBA8, NEAREST)
                     ├ 背景（bg.qoi 全屏 quad）
                     ├ 雾/光晕（程序化软圆，ADD 混合）
                     ├ 道具 / 实体（按 z 插入排序）
                     ├ 粒子（ADD）
                     ├ HUD（白纹理矩形 + 位图字体）
                     └
                  ──▶  后处理 quad → 屏幕（整数/等比缩放 + 信箱）
```

**批量器**（`k_batch.c`）：
- 顶点格式 `pos.xy uv.xy rgba` = 32 B，单批 4096 quad（16k 顶点 / 24k 索引，`GL_UNSIGNED_SHORT`）。
- 纹理或混合模式变化时自动 `flush`。实际一帧 6~10 个 draw call。
- 坐标是"虚拟像素、左上原点、y 向下"，换算 NDC 放在顶点着色器里，CPU 不做矩阵乘法。

**后处理**（`k_gfx.c` 的 `POST_FS`）：
色散（按半径加权的 RGB 偏移）、扫描线、暗角、噪点、闪白、受伤红边、黑场，
全部由 `k_post` 结构体驱动，游戏层每帧只写 `flash` / `hurt` 两个字段。

---

## 4. 内存与资源

- **Arena**：启动时按 64 KB 分块 malloc，之后所有临时对象（JSON 树、字符串）都从中切分；
  一整局结束 `k_arena_reset` 即可，游戏中没有 `malloc/free`。
- **QOI**：解码器 70 行，支持 INDEX/DIFF/LUMA/RUN 全操作码，解码后垂直翻转，
  让 UV 的 v 轴与图像的 y 轴同向（画精灵时不用再算 `1-v`）。
- **资源流水线**：`tools/pack_assets.py` 用纯 Python 画像素画（带 alpha 混合），
  再用货架算法装进 256×256 图集，输出 `.qoi` + `.json`。改美术只要改脚本再跑一次。
- **程序化纹理**：软圆（粒子/光晕）、刀光弧（极坐标半径+角度衰减）在启动时用代码生成。

---

## 5. 游戏层（《残响》）

- 坐标系：`x` 横向、`z` 纵深（映射到屏幕 y），`depth_scale(z)` 让远处的人小、近处的人大。
- 实体：固定数组（40 敌人 / 24 投射物 / 640 粒子），零分配。
- 打击：挥刀开启 0.13 s 判定窗，命中给 `hit_stop(0.055)` + `shake(3.2)` + 火花 + 震动。
- 敌人：步卒（贴身）、弓手（保持 110 px 射箭）、铁卫（0.62 s 前摇后 AOE）。
- 波次：`world.json` 数据驱动（`count` + `types`），缺失时回落到内置公式。

---

## 6. 已知取舍

| 取舍 | 原因 |
| --- | --- |
| 逐帧图集，无骨骼动画 | 先把手感与管线打通；骨骼留给 Gen3.2 |
| 逻辑分辨率固定 480×270 | 保证像素完美；更高分辨率应做 2× 资源而不是缩放 |
| 无场景图，实体是扁平数组 | 本项目实体规模 < 100，扁平数组比树更快也更好调试 |
| AAudio 合成音效 | 省掉音频资源与解码；音乐后续接 Oboe + 流式 ogg |
| 音频回调单声道复制到双声道 | 目前没有声像需求，保持简单 |