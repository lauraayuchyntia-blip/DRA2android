package com.dra2.launcher
import android.content.Context
import android.graphics.*
import android.view.MotionEvent
import android.view.View

/** On-screen PS2 pad. Bit values follow the PS2 button order (bit set = pressed). */
class PadView(ctx: Context) : View(ctx) {
    private class Btn(val label: String, val mask: Int, var cx: Float = 0f, var cy: Float = 0f, var r: Float = 0f)
    private val btns = listOf(
        Btn("▲", 0x1000), Btn("●", 0x2000), Btn("✕", 0x4000), Btn("■", 0x8000),
        Btn("L1", 0x400), Btn("R1", 0x800), Btn("L2", 0x100), Btn("R2", 0x200),
        Btn("START", 0x8), Btn("SELECT", 0x1))
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(60, 255, 255, 255) }
    private val fillOn = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(140, 255, 255, 255) }
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(120, 255, 255, 255); style = Paint.Style.STROKE; strokeWidth = 3f }
    private val txt = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(200, 255, 255, 255); textAlign = Paint.Align.CENTER }
    private var held = 0
    private var pointerMask = HashMap<Int, Int>()
    @Volatile var keyMask = 0
    // virtual analog stick (left)
    private var sx = 0f; private var sy = 0f; private var sr = 1f; private var kr = 1f
    private var stickPtr = -1
    private var nx = 0f; private var ny = 0f   // -1..1

    override fun onSizeChanged(w: Int, h: Int, ow: Int, oh: Int) {
        val u = minOf(w, h) / 9f
        fun put(i: Int, x: Float, y: Float, r: Float) { btns[i].cx = x; btns[i].cy = y; btns[i].r = r }
        val dy = h - u * 2.6f
        sx = u * 2.6f; sy = dy; sr = u * 1.9f; kr = u * 0.8f
        val fx = w - u * 2.3f
        put(0, fx, dy - u * 1.25f, u * .7f); put(1, fx + u * 1.25f, dy, u * .7f); put(2, fx, dy + u * 1.25f, u * .7f); put(3, fx - u * 1.25f, dy, u * .7f)
        put(4, u * 1.2f, u * 0.9f, u * .65f); put(6, u * 2.7f, u * 0.9f, u * .65f)
        put(5, w - u * 1.2f, u * 0.9f, u * .65f); put(7, w - u * 2.7f, u * 0.9f, u * .65f)
        put(8, w / 2f + u * 1.1f, h - u * 0.9f, u * .6f); put(9, w / 2f - u * 1.1f, h - u * 0.9f, u * .6f)
        txt.textSize = u * 0.5f
    }

    override fun onDraw(c: Canvas) {
        c.drawCircle(sx, sy, sr, fill); c.drawCircle(sx, sy, sr, line)
        c.drawCircle(sx + nx * (sr - kr * 0.4f), sy + ny * (sr - kr * 0.4f), kr, if (stickPtr >= 0) fillOn else fill)
        for (b in btns) {
            val on = (held or keyMask) and b.mask != 0
            c.drawCircle(b.cx, b.cy, b.r, if (on) fillOn else fill); c.drawCircle(b.cx, b.cy, b.r, line)
            val t = if (b.label.length > 3) { txt.textSize = b.r * 0.5f; b.label } else { txt.textSize = b.r * 0.9f; b.label }
            c.drawText(t, b.cx, b.cy + txt.textSize * 0.35f, txt)
        }
    }

    private fun hit(x: Float, y: Float): Int {
        var m = 0
        for (b in btns) { val dx = x - b.cx; val dy = y - b.cy; val rr = b.r * 1.35f; if (dx * dx + dy * dy <= rr * rr) m = m or b.mask }
        return m
    }

    private fun stickAt(x: Float, y: Float) {
        var dx = (x - sx) / sr; var dy = (y - sy) / sr
        val l = Math.hypot(dx.toDouble(), dy.toDouble()).toFloat()
        if (l > 1f) { dx /= l; dy /= l }
        nx = dx; ny = dy
    }
    private fun releaseStick() { stickPtr = -1; nx = 0f; ny = 0f }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val i = e.actionIndex; val x = e.getX(i); val y = e.getY(i)
                val ddx = x - sx; val ddy = y - sy
                if (stickPtr < 0 && ddx * ddx + ddy * ddy <= sr * sr * 1.8f) { stickPtr = e.getPointerId(i); stickAt(x, y) }
                else pointerMask[e.getPointerId(i)] = hit(x, y)
            }
            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until e.pointerCount) { val id = e.getPointerId(i)
                    if (id == stickPtr) stickAt(e.getX(i), e.getY(i)) else pointerMask[id] = hit(e.getX(i), e.getY(i)) }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> { pointerMask.clear(); releaseStick() }
            MotionEvent.ACTION_POINTER_UP -> { val id = e.getPointerId(e.actionIndex); if (id == stickPtr) releaseStick() else pointerMask.remove(id) }
        }
        var m = 0; for (v in pointerMask.values) m = m or v
        held = m; push(); invalidate(); return true
    }
    /** D-pad bits derived from the stick too, so menus that only read the digital pad still work. */
    private fun stickDpad(): Int {
        var m = 0; val t = 0.45f
        if (ny < -t) m = m or 0x10; if (nx > t) m = m or 0x20; if (ny > t) m = m or 0x40; if (nx < -t) m = m or 0x80
        return m
    }
    fun push() {
        Native.nativeStick(((nx * 127f) + 128f).toInt().coerceIn(0, 255), ((ny * 127f) + 128f).toInt().coerceIn(0, 255))
        Native.nativeButtons(held or keyMask or stickDpad())
    }
}
