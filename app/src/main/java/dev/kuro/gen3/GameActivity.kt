package dev.kuro.gen3

import android.content.Context
import android.os.Build
import android.os.Bundle
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.WindowManager
import androidx.activity.OnBackPressedCallback
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import dev.kuro.gen3.databinding.ActivityGameBinding

/**
 * 游戏宿主 Activity：全屏沉浸 + 横屏 + 屏幕常亮。
 * 除震动反馈外不做任何渲染，全部交给 NativeBridge。
 */
class GameActivity : AppCompatActivity() {

    private lateinit var binding: ActivityGameBinding
    private var vibrator: Vibrator? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        binding = ActivityGameBinding.inflate(layoutInflater)
        setContentView(binding.root)

        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        goImmersive()

        NativeBridge.setHost(this)
        NativeBridge.setAssetManager(assets)
        NativeBridge.setConfig(SettingsStore.quality(this), SettingsStore.sfx(this))
        // 若本地已生成 AI 关卡，必须在渲染线程启动前注入
        NativeBridge.setAiWorld(SettingsStore.aiWorld(this).ifBlank { null })
        // adb: am start -n dev.kuro.gen3/.GameActivity --ez autostart true
        if (intent?.getBooleanExtra("autostart", false) == true) NativeBridge.setAutostart(true)

        vibrator = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            (getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager)?.defaultVibrator
        } else {
            @Suppress("DEPRECATION")
            getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
        }

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                NativeBridge.back()
            }
        })
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) goImmersive()
    }

    private fun goImmersive() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    override fun onResume() {
        super.onResume()
        NativeBridge.setAssetManager(assets)
        NativeBridge.resume()
    }

    override fun onPause() {
        NativeBridge.pause()
        super.onPause()
    }

    /** 由 C 侧跨线程回调，用于打击感震动。 */
    fun onEngineHaptic(millis: Int) {
        val v = vibrator ?: return
        if (!SettingsStore.haptics(this)) return
        val ms = millis.coerceIn(4, 60)
        runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                v.vibrate(VibrationEffect.createOneShot(ms.toLong(), VibrationEffect.DEFAULT_AMPLITUDE))
            } else {
                @Suppress("DEPRECATION")
                v.vibrate(ms.toLong())
            }
        }
    }

    /** 由 C 侧回调：玩家在游戏内改了画质/音效，持久化到本地。 */
    fun onEngineConfig(quality: Int, sfx: Boolean) {
        SettingsStore.setQuality(this, quality)
        SettingsStore.setSfx(this, sfx)
    }
}
