# KURO Engine · Gen3 「玄铁」

**纯 C11 自研第三代 2D 游戏引擎 + 硬核竞技场 Demo《残响 RESIDUE》**
CMake · Android NDK · AGP · Gradle · Kotlin 外壳 · GitHub Actions 自动出包

[![android-ci](https://github.com/Maxx-EX/kuro-gen3/actions/workflows/android-ci.yml/badge.svg)](https://github.com/Maxx-EX/kuro-gen3/actions/workflows/android-ci.yml)

---

## 这是什么

一个**能直接装到手机上玩的 APK**，也是一个**完整的 2D 引擎骨架**：

- 渲染、资源、音频、输入、游戏循环全部在 **C11** 里实现，编译成单个 `libkuro.so`
- Kotlin 只做三件事：宿主 Activity、Surface 生命周期、触摸事件转发
- 没有任何第三方 C/C++ 依赖（不用 SDL / cocos / Godot / Unity）
- 资源不走 PNG：自研 **QOI 解码器** + Python 资源流水线，整个美术资产 **55 KB**

配套 Demo《残响》是一个**横版清屏（beat'em up）式硬核竞技场**：纵深走位、挥刀判定、
冲刺无敌帧、连击倍率、波次递增、命中停顿与屏幕震动。

---

## 快速开始

### 方式一：直接下载 APK（推荐）

```text
Actions → android-ci → 最新一次运行 → Artifacts → kuro-gen3-apk
```

解压得到 `app-debug.apk` / `app-release.apk`，安装即可（release 用仓库内 debug keystore 签名，可直接安装）。

### 方式二：本地构建

```bash
# 依赖：JDK 17、Android SDK（platform 35 / build-tools 35）、NDK 27.0.12077973、CMake 3.22.1
export ANDROID_HOME=$HOME/Android/Sdk
export ANDROID_NDK_HOME=$ANDROID_HOME/ndk/27.0.12077973

python3 tools/pack_assets.py          # 生成 QOI 资源（已提交，可跳过）
./gradlew :app:assembleDebug          # → app/build/outputs/apk/debug/app-debug.apk
./gradlew :app:installDebug           # 直接装到已连接设备
```

---

## AI DIRECTOR：大模型生成的关卡

主页卡片「大模型生成关卡」→ Kotlin 侧请求 `deepseek-v4.1-flash-1017` →
本地白名单校验 → JNI 注入 → C 引擎解析成波次表，HUD 右上角出现 `AI` 徽标。

- 模型输出必须过校验（`count` 1–20、`types` ∈ {0,1,2}、≤16 波），**脏数据不可能进引擎**
- 任何一步失败都回落到 `assets/world.json`，游戏照常可玩
- Key 不写进仓库：`kuro.ai.properties`（gitignore）或 CI Secrets，也可在 App 内长按按钮粘贴

细节见 [`docs/AI-DIRECTOR.md`](docs/AI-DIRECTOR.md)。

---

## 操作（全触屏，无虚拟键盘）

| 操作 | 说明 |
| --- | --- |
| 左下摇杆 | 移动。X 轴横移，Y 轴是**纵深**（人物会随深度缩放） |
| `CUT` | 挥刀，可在按住时自动连斩（0.30s 冷却） |
| `DASH` | 冲刺，0.3s **无敌帧**，可穿过敌人 |
| 系统返回键 | 暂停 / 继续 |

规则：4 点生命，敌人接触/重锤/箭矢扣 1 点。连击不断则分数倍率递增，
清空一波额外加分。被打中连击清零。

---

## 引擎架构

```text
┌──────────────────────────────────────────────────────────────┐
│ Kotlin 壳层  MainActivity(启动器) / GameActivity / SurfaceView │
│              只做：窗口、生命周期、MotionEvent → JNI 队列       │
└───────────────────────────┬──────────────────────────────────┘
                            │ JNI（薄桥接）
┌───────────────────────────▼──────────────────────────────────┐
│ 平台层 platform/  EGL 上下文 · 渲染线程 · 输入队列 · AAudio     │
├──────────────────────────────────────────────────────────────┤
│ 渲染层 render/   批量精灵(4096 quad/DC) · 位图字体 · 摄像机     │
│                  后处理：扫描线/暗角/色散/颗粒/闪白/受伤红边     │
├──────────────────────────────────────────────────────────────┤
│ 资源层 io/       QOI 解码器 · AAsset 读取 · 程序化纹理生成      │
│ 内核层 core/     Arena 分配器 · JSON 解析 · 数学/随机 · 日志     │
├──────────────────────────────────────────────────────────────┤
│ 游戏层 game/     《残响》实体/波次/AI/打击反馈（纯数据驱动）     │
└──────────────────────────────────────────────────────────────┘
```

### 关键设计

| 模块 | 做法 | 为什么 |
| --- | --- | --- |
| 主循环 | 固定步长 **120 Hz** 逻辑 + 插值渲染，`CLOCK_MONOTONIC` | 打击判定稳定，不同刷新率手感一致 |
| 分辨率 | 逻辑分辨率 **480×270**，离屏 FBO 后整倍数放大 | 像素风在任意 DPI 上都不糊、不变形 |
| 描边 | 单 shader + 动态顶点缓冲，按纹理/混合模式自动 flush | 一帧只有个位数 draw call |
| 内存 | Arena（bump allocator），整块 reset | 游戏中零 malloc 抖动 |
| 资源 | `.qoi` 图片 + `.json` 帧表/波次表 | 无 zlib/libpng 依赖，解码器 70 行 |
| 输入 | UI 线程写环形队列，渲染线程每帧 drain | 多指不断触，跨线程无锁竞争 |
| 音频 | AAudio 回调里实时合成方波/噪声/包络 | APK 内**零音频文件** |
| 反馈 | 命中停顿（时间缩放 0.08）+ 震动 + 闪白 + 色散 | 硬核手感的核心 |

---

## 目录结构

```text
kuro-gen3/
├── app/
│   ├── src/main/
│   │   ├── cpp/
│   │   │   ├── CMakeLists.txt          # 交叉编译脚本
│   │   │   ├── engine/
│   │   │   │   ├── k_engine.{h,c}      # 主循环 / 钩子 / 画质档位
│   │   │   │   ├── core/               # arena, json, math, log
│   │   │   │   ├── io/                 # qoi, asset
│   │   │   │   ├── render/             # gfx(FBO+post), batch, font, camera, ui
│   │   │   │   └── platform/           # android JNI, input, audio
│   │   │   └── game/                   # 《残响》DEMO + 装配入口
│   │   ├── java/dev/kuro/gen3/         # Kotlin：NativeBridge / SurfaceView / Activity
│   │   ├── assets/                     # atlas.qoi + atlas.json + bg.qoi + font.qoi + world.json
│   │   └── res/                        # Material3 暗色主题、自适应图标、布局
│   └── build.gradle.kts
├── tools/pack_assets.py                # 美术流水线：像素画 → QOI/JSON
├── docs/ARCHITECTURE.md                # 逐模块设计与取舍
├── docs/BUILD.md                       # 构建/签名/CI 说明
└── .github/workflows/android-ci.yml    # CI：构建 + 冒烟测试 + 产物
```

---

## 已验证

- CI 上 `assembleDebug` / `assembleRelease` 均通过，产物为 **arm64-v8a / armeabi-v7a / x86_64** 三 ABI
- `libkuro.so` ≈ 80 KB（arm64，含全部引擎与游戏逻辑）
- 资源总量 55 KB（图集 8 KB / 背景 45 KB / 字体 2 KB）

---

## 路线图

- [x] Gen3 内核：主循环、批量渲染、后处理、QOI、JSON、AAudio、多指输入
- [x] 硬核 Demo《残响》：波次 / 三系敌人 / 连击 / 打击反馈
- [ ] 关卡编辑器（把 `world.json` 变成可视化时间轴）
- [ ] 骨骼动画（当前是逐帧图集）
- [ ] 大模型驱动的 NPC 对白 / 关卡生成（接口预留，见 `docs/AIWIP.md`）

---

## 许可

代码 MIT。像素素材由 `tools/pack_assets.py` 程序化生成，同样 MIT。