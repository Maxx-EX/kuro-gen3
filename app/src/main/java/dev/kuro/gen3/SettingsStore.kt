package dev.kuro.gen3

import android.content.Context

/** 轻量配置（SharedPreferences），由 UI 与引擎共享。 */
object SettingsStore {

    private const val FILE = "kuro_gen3"
    private const val K_QUALITY = "quality"   // 0 = 高, 1 = 均衡, 2 = 省电
    private const val K_SFX = "sfx"
    private const val K_HAPTICS = "haptics"
    private const val K_BEST = "best_score"
    private const val K_AI_KEY = "ai_key"
    private const val K_AI_BASE = "ai_base"
    private const val K_AI_MODEL = "ai_model"
    private const val K_AI_WORLD = "ai_world"

    private fun sp(c: Context) = c.getSharedPreferences(FILE, Context.MODE_PRIVATE)

    fun quality(c: Context): Int = sp(c).getInt(K_QUALITY, 1)
    fun setQuality(c: Context, v: Int) = sp(c).edit().putInt(K_QUALITY, v.coerceIn(0, 2)).apply()

    fun sfx(c: Context): Boolean = sp(c).getBoolean(K_SFX, true)
    fun setSfx(c: Context, v: Boolean) = sp(c).edit().putBoolean(K_SFX, v).apply()

    fun haptics(c: Context): Boolean = sp(c).getBoolean(K_HAPTICS, true)
    fun setHaptics(c: Context, v: Boolean) = sp(c).edit().putBoolean(K_HAPTICS, v).apply()

    fun bestScore(c: Context): Int = sp(c).getInt(K_BEST, 0)
    fun setBestScore(c: Context, v: Int) = sp(c).edit().putInt(K_BEST, v).apply()

    // ---- AI 关卡编剧 ----
    /** 优先用用户在 App 内填写的 Key，其次用构建期注入的 Key。 */
    fun aiKey(c: Context): String =
        sp(c).getString(K_AI_KEY, null)?.takeIf { it.isNotBlank() } ?: BuildConfig.AI_KEY

    fun setAiKey(c: Context, v: String?) =
        sp(c).edit().apply { if (v.isNullOrBlank()) remove(K_AI_KEY) else putString(K_AI_KEY, v.trim()) }.apply()

    fun aiBase(c: Context): String =
        sp(c).getString(K_AI_BASE, null)?.takeIf { it.isNotBlank() } ?: BuildConfig.AI_BASE

    fun aiModel(c: Context): String =
        sp(c).getString(K_AI_MODEL, null)?.takeIf { it.isNotBlank() } ?: BuildConfig.AI_MODEL

    /** 已生成并校验通过的 AI 关卡；空串表示用内置关卡。 */
    fun aiWorld(c: Context): String = sp(c).getString(K_AI_WORLD, "").orEmpty()
    fun setAiWorld(c: Context, v: String?) =
        sp(c).edit().apply { if (v.isNullOrBlank()) remove(K_AI_WORLD) else putString(K_AI_WORLD, v) }.apply()
}