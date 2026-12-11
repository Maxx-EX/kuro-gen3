package dev.kuro.gen3

import android.content.Intent
import android.os.Build
import android.os.Bundle
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityOptionsCompat
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import dev.kuro.gen3.databinding.ActivityMainBinding

class MainActivity : AppCompatActivity() {

    private lateinit var binding: ActivityMainBinding

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

        val abi = Build.SUPPORTED_ABIS.firstOrNull() ?: "unknown"
        binding.tvAbi.text = abi.uppercase()

        binding.tvGlInfo.text = runCatching { NativeBridge.deviceInfo() }
            .getOrElse { "NATIVE LIB 未加载\n$it" }

        binding.tvSpec.text = runCatching {
            "ENGINE  ${NativeBridge.engineVersion()}\n" +
                "BEST    ${SettingsStore.bestScore(this)}\n" +
                "QUALITY ${qualityName(SettingsStore.quality(this))}   SFX ${onOff(SettingsStore.sfx(this))}"
        }.getOrElse { "—" }

        binding.btnPlay.setOnClickListener { launchGame() }
        binding.btnSpec.setOnClickListener { showSpec() }
        binding.btnAbout.setOnClickListener { showAbout() }
    }

    override fun onResume() {
        super.onResume()
        binding.tvSpec.text = runCatching {
            "ENGINE  ${NativeBridge.engineVersion()}\n" +
                "BEST    ${SettingsStore.bestScore(this)}\n" +
                "QUALITY ${qualityName(SettingsStore.quality(this))}   SFX ${onOff(SettingsStore.sfx(this))}"
        }.getOrElse { "—" }
    }

    private fun launchGame() {
        val opts = ActivityOptionsCompat.makeCustomAnimation(this, android.R.anim.fade_in, android.R.anim.fade_out)
        startActivity(Intent(this, GameActivity::class.java), opts.toBundle())
    }

    private fun showSpec() {
        val spec = runCatching { NativeBridge.engineSpec() }.getOrElse { "无法读取引擎信息：$it" }
        MaterialAlertDialogBuilder(this)
            .setTitle("引擎能力矩阵")
            .setMessage(spec)
            .setPositiveButton("关闭", null)
            .show()
    }

    private fun showAbout() {
        MaterialAlertDialogBuilder(this)
            .setTitle("KURO ENGINE · GEN3")
            .setMessage(
                """
                第三代自研 2D 引擎，纯 C11 内核 + Kotlin 宿主外壳。

                · 渲染：OpenGL ES 3.0 批量精灵 / 480×270 虚拟像素 / 后处理（扫描线·暗角·色散·闪白）
                · 资源：QOI 解码器 + JSON 数据驱动 + 自研资源打包流水线
                · 表现：命中停顿、屏幕震动、组合计数、粒子与残影
                · 构建：CMake 交叉编译 → AGP → NDK，GitHub Actions 自动出包

                示例作品《残响 RESIDUE》为引擎的可玩性验证工程。
                """.trimIndent()
            )
            .setPositiveButton("了解") { d, _ -> d.dismiss() }
            .show()
    }

    private fun qualityName(q: Int) = when (q) {
        0 -> "HIGH"
        2 -> "LOW"
        else -> "BALANCED"
    }

    private fun onOff(v: Boolean) = if (v) "ON" else "OFF"
}