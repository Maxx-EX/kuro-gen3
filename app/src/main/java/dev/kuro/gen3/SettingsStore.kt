package dev.kuro.gen3

import android.content.Context

/** 轻量配置（SharedPreferences），由 UI 与引擎共享。 */
object SettingsStore {

    private const val FILE = "kuro_gen3"
    private const val K_QUALITY = "quality"   // 0 = 高, 1 = 均衡, 2 = 省电
    private const val K_SFX = "sfx"
    private const val K_HAPTICS = "haptics"
    private const val K_BEST = "best_score"

    private fun sp(c: Context) = c.getSharedPreferences(FILE, Context.MODE_PRIVATE)

    fun quality(c: Context): Int = sp(c).getInt(K_QUALITY, 1)
    fun setQuality(c: Context, v: Int) = sp(c).edit().putInt(K_QUALITY, v.coerceIn(0, 2)).apply()

    fun sfx(c: Context): Boolean = sp(c).getBoolean(K_SFX, true)
    fun setSfx(c: Context, v: Boolean) = sp(c).edit().putBoolean(K_SFX, v).apply()

    fun haptics(c: Context): Boolean = sp(c).getBoolean(K_HAPTICS, true)
    fun setHaptics(c: Context, v: Boolean) = sp(c).edit().putBoolean(K_HAPTICS, v).apply()

    fun bestScore(c: Context): Int = sp(c).getInt(K_BEST, 0)
    fun setBestScore(c: Context, v: Int) = sp(c).edit().putInt(K_BEST, v).apply()
}