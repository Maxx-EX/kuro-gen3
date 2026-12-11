package dev.kuro.gen3

import android.content.Intent
import android.os.Build
import android.os.Bundle
import android.text.InputType
import android.widget.EditText
import android.widget.FrameLayout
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

        binding.btnAi.setOnClickListener { onAiGenerate() }
        binding.btnAiReset.setOnClickListener { onAiReset() }
        binding.btnAi.setOnLongClickListener {
            showAiSettings()
            true
        }

        binding.btnPlay.setOnClickListener { launchGame() }
        binding.btnSpec.setOnClickListener { showSpec() }
        binding.btnAbout.setOnClickListener { showAbout() }
    }

    override fun onResume() {
        super.onResume()
        refreshAiStatus()
        binding.tvSpec.text = runCatching {
            "ENGINE  ${NativeBridge.engineVersion()}\n" +
                "BEST    ${SettingsStore.bestScore(this)}\n" +
                "QUALITY ${qualityName(SettingsStore.quality(this))}   SFX ${onOff(SettingsStore.sfx(this))}"
        }.getOrElse { "—" }
    }

    /* ------------------------------------------------------------------
     * AI 关卡编剧
     * ---------------------------------------------------------------- */
    private fun refreshAiStatus() {
        val world = SettingsStore.aiWorld(this)
        if (world.isBlank()) {
            binding.tvAiTag.text = "IDLE"
            binding.tvAiStatus.text = "当前使用内置关卡 world.json\n长按上方按钮可设置 API Key"
            binding.btnAiReset.isEnabled = false
        } else {
            binding.tvAiTag.text = "READY"
            binding.tvAiStatus.text = AiDirector.summarize(world) +
                "\n进入游戏即生效 · 长按可改 Key"
            binding.btnAiReset.isEnabled = true
        }
    }

    private fun onAiGenerate() {
        if (SettingsStore.aiKey(this).isBlank()) {
            showAiSettings(askThenGenerate = true)
            return
        }
        binding.btnAi.isEnabled = false
        binding.tvAiTag.text = "THINK"
        binding.tvAiStatus.text = "正在请求 ${SettingsStore.aiModel(this)} …\n（首次冷启动可能需要数秒）"
        AiDirector.generate(this, "") { result ->
            runOnUiThread {
                binding.btnAi.isEnabled = true
                result.onSuccess { json ->
                    SettingsStore.setAiWorld(this, json)
                    refreshAiStatus()
                    MaterialAlertDialogBuilder(this)
                        .setTitle("关卡已生成")
                        .setMessage(
                            AiDirector.summarize(json) +
                                "\n\n进入《残响 RESIDUE》后，HUD 右上角会显示 AI 徽标。"
                        )
                        .setPositiveButton("立即开打") { _, _ -> launchGame() }
                        .setNegativeButton("稍后", null)
                        .show()
                }.onFailure { e ->
                    binding.tvAiTag.text = "FAIL"
                    binding.tvAiStatus.text = "生成失败：${e.message ?: "未知错误"}\n已保留上一份关卡"
                }
            }
        }
    }

    private fun onAiReset() {
        SettingsStore.setAiWorld(this, null)
        refreshAiStatus()
    }

    private fun showAiSettings(askThenGenerate: Boolean = false) {
        val input = EditText(this).apply {
            hint = "sk-..."
            setText(SettingsStore.aiKey(this@MainActivity))
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
            setPadding(48, 36, 48, 36)
        }
        val box = FrameLayout(this).apply { addView(input) }
        MaterialAlertDialogBuilder(this)
            .setTitle("大模型 API Key")
            .setMessage(
                "端点 ${SettingsStore.aiBase(this)}\n模型 ${SettingsStore.aiModel(this)}\n\n" +
                    "Key 只存在本机 SharedPreferences，不会写入安装包或仓库。"
            )
            .setView(box)
            .setPositiveButton("保存") { _, _ ->
                SettingsStore.setAiKey(this, input.text?.toString())
                refreshAiStatus()
                if (askThenGenerate) onAiGenerate()
            }
            .setNegativeButton("取消", null)
            .show()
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