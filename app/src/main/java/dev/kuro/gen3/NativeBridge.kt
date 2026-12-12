package dev.kuro.gen3

import android.content.res.AssetManager
import android.view.Surface

/**
 * KURO Engine Gen3 — JNI 桥接层。
 *
 * 所有声明的方法都在 `libkuro.so` 中实现（见 app/src/main/cpp/engine/platform/k_platform_android.c）。
 * 该层刻意保持"薄"：Kotlin 只负责窗口/触摸/生命周期，渲染循环与游戏逻辑全部在 C 侧。
 */
object NativeBridge {

    init {
        System.loadLibrary("kuro")
    }

    // ---- 元信息 ----
    external fun engineVersion(): String
    external fun engineSpec(): String
    external fun deviceInfo(): String

    // ---- 生命周期 ----
    external fun setAssetManager(am: AssetManager)
    external fun setHost(host: Any?)
    external fun attachWindow(surface: Surface): Boolean
    external fun resizeWindow(width: Int, height: Int)
    external fun detachWindow()
    external fun pause()
    external fun resume()
    external fun back()

    // ---- 输入 ----
    external fun touch(action: Int, pointerId: Int, x: Float, y: Float)

    /** 跳过标题菜单直接进战斗（QA / 自动化冒烟） */
    external fun setAutostart(on: Boolean)

    // ---- AI 内容注入（须在 attachWindow 之前调用）----
    external fun setAiWorld(json: String?)

    // ---- 配置 ----
    external fun setConfig(quality: Int, sfx: Boolean)
    external fun isRunning(): Boolean
}