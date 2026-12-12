package dev.kuro.gen3

import android.content.Context
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView

/**
 * 承载原生渲染线程的 SurfaceView。
 *
 * 生命周期约定：
 *  - surfaceCreated  -> attachWindow（C 侧创建 EGL + 渲染线程）
 *  - surfaceChanged  -> resizeWindow（重建交换链尺寸/信箱比例）
 *  - surfaceDestroyed-> detachWindow（阻塞等待渲染线程退出）
 */
class GameSurfaceView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null
) : SurfaceView(context, attrs), SurfaceHolder.Callback {

    init {
        holder.addCallback(this)
        isFocusable = true
        isClickable = true
        keepScreenOn = true
        setZOrderOnTop(false)
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        NativeBridge.attachWindow(holder.surface)
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        NativeBridge.resizeWindow(width, height)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        NativeBridge.detachWindow()
    }

    private var dbgTouch = 0

    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (dbgTouch < 8) {
            dbgTouch++
            android.util.Log.i(
                "KURO-TOUCH",
                "action=${event.actionMasked} x=${event.x} y=${event.y} view=${width}x${height}"
            )
        }
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val i = event.actionIndex
                NativeBridge.touch(ACTION_DOWN, event.getPointerId(i), event.getX(i), event.getY(i))
            }
            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until event.pointerCount) {
                    NativeBridge.touch(ACTION_MOVE, event.getPointerId(i), event.getX(i), event.getY(i))
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val i = event.actionIndex
                NativeBridge.touch(ACTION_UP, event.getPointerId(i), event.getX(i), event.getY(i))
            }
            MotionEvent.ACTION_CANCEL -> NativeBridge.touch(ACTION_CANCEL, -1, 0f, 0f)
        }
        return true
    }

    companion object {
        const val ACTION_DOWN = 0
        const val ACTION_UP = 1
        const val ACTION_MOVE = 2
        const val ACTION_CANCEL = 3
    }
}