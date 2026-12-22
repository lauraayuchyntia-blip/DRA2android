package com.dra2.nativeport

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.view.MotionEvent
import android.view.View
import kotlin.math.hypot
import kotlin.math.min

/**
 * Custom-drawn DualShock 2 virtual controller overlay built purely on Canvas.
 * Renders crisp anti-aliased PS2 symbols (Triangle, Circle, Cross, Square),
 * a 4-way rounded D-Pad cross, L1/R1 triggers, and SELECT/START pills.
 */
class Ps2ControllerView(context: Context) : View(context) {

    data class PadButton(
        val id: String,
        val actionBit: Int,
        var cx: Float, // normalized [0..1]
        var cy: Float, // normalized [0..1]
        val baseRadiusDp: Float,
        val shape: Shape,
        val accent: Int,
        var pressed: Boolean = false
    )

    enum class Shape {
        DPAD_UP, DPAD_DOWN, DPAD_LEFT, DPAD_RIGHT,
        FACE_TRIANGLE, FACE_CIRCLE, FACE_CROSS, FACE_SQUARE,
        SHOULDER_L1, SHOULDER_R1,
        SELECT, START
    }

    var padScale: Float = 1.0f
        set(value) { field = value.coerceIn(0.6f, 1.4f); invalidate() }
    var padOpacity: Float = 0.78f
        set(value) { field = value.coerceIn(0.2f, 1.0f); invalidate() }
    var editLayout: Boolean = false
        set(value) { field = value; draggingIdx = -1; invalidate() }
    var showPad: Boolean = true
        set(value) { field = value; visibility = if (value) VISIBLE else GONE; invalidate() }

    var onButtonLayoutChanged: ((List<PadButton>) -> Unit)? = null
    var onButtonTouch: ((actionMasked: Int, pointerId: Int, normX: Float, normY: Float) -> Unit)? = null

    private val density = context.resources.displayMetrics.density
    private fun dp(v: Float): Float = v * density

    private val buttons = mutableListOf(
        // Left D-Pad (centered around x=0.145, y=0.66)
        PadButton("UP",       1 shl 4,  0.145f, 0.545f, 24f, Shape.DPAD_UP,       Color.parseColor("#CBD5E1")),
        PadButton("DOWN",     1 shl 6,  0.145f, 0.775f, 24f, Shape.DPAD_DOWN,     Color.parseColor("#CBD5E1")),
        PadButton("LEFT",     1 shl 7,  0.075f, 0.660f, 24f, Shape.DPAD_LEFT,     Color.parseColor("#CBD5E1")),
        PadButton("RIGHT",    1 shl 5,  0.215f, 0.660f, 24f, Shape.DPAD_RIGHT,    Color.parseColor("#CBD5E1")),
        // Right Face Buttons (PS2 DualShock 2 diamond around x=0.855, y=0.66)
        PadButton("TRIANGLE", 1 shl 12, 0.855f, 0.525f, 26f, Shape.FACE_TRIANGLE, Color.parseColor("#22C55E")),
        PadButton("CIRCLE",   1 shl 13, 0.930f, 0.660f, 26f, Shape.FACE_CIRCLE,   Color.parseColor("#EF4444")),
        PadButton("CROSS",    1 shl 14, 0.855f, 0.795f, 26f, Shape.FACE_CROSS,    Color.parseColor("#3B82F6")),
        PadButton("SQUARE",   1 shl 15, 0.780f, 0.660f, 26f, Shape.FACE_SQUARE,   Color.parseColor("#EC4899")),
        // Shoulders
        PadButton("L1",       1 shl 10, 0.145f, 0.275f, 26f, Shape.SHOULDER_L1,   Color.parseColor("#94A3B8")),
        PadButton("R1",       1 shl 11, 0.855f, 0.275f, 26f, Shape.SHOULDER_R1,   Color.parseColor("#94A3B8")),
        // Center DualShock 2 pills
        PadButton("SELECT",   1 shl 0,  0.420f, 0.865f, 22f, Shape.SELECT,        Color.parseColor("#94A3B8")),
        PadButton("START",    1 shl 3,  0.580f, 0.865f, 22f, Shape.START,         Color.parseColor("#F59E0B")),
    )

    private val defaultPositions = buttons.map { it.cx to it.cy }
    private val pointerToBtn = mutableMapOf<Int, Int>()
    private var draggingIdx = -1

    private val bodyPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val glyphPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
    }
    private val fillGlyphPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    private val labelPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
        textAlign = Paint.Align.CENTER
    }
    private val tmpRect = RectF()
    private val tmpPath = Path()

    fun getButtons(): List<PadButton> = buttons

    fun setButtonPosition(index: Int, cx: Float, cy: Float) {
        if (index in buttons.indices) {
            buttons[index].cx = cx.coerceIn(0.04f, 0.96f)
            buttons[index].cy = cy.coerceIn(0.12f, 0.94f)
            invalidate()
        }
    }

    fun resetPositions() {
        defaultPositions.forEachIndexed { idx, (x, y) ->
            buttons[idx].cx = x
            buttons[idx].cy = y
        }
        invalidate()
        onButtonLayoutChanged?.invoke(buttons)
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        if (!showPad) return
        val w = width.toFloat()
        val h = height.toFloat()
        if (w <= 0f || h <= 0f) return

        val masterAlpha = (padOpacity * 255f).toInt().coerceIn(40, 255)

        // Subtle DualShock 2 D-Pad base plate (centered between D-Pad buttons)
        val up = buttons[0]
        val down = buttons[1]
        val left = buttons[2]
        val right = buttons[3]
        val dcx = (left.cx + right.cx) * 0.5f * w
        val dcy = (up.cy + down.cy) * 0.5f * h
        val dOuter = min(w, h) * 0.145f * padScale
        bodyPaint.shader = RadialGradient(
            dcx, dcy, dOuter,
            Color.argb((masterAlpha * 0.34f).toInt(), 15, 23, 42),
            Color.argb((masterAlpha * 0.10f).toInt(), 2, 6, 23),
            Shader.TileMode.CLAMP
        )
        canvas.drawCircle(dcx, dcy, dOuter, bodyPaint)
        bodyPaint.shader = null
        strokePaint.color = Color.argb((masterAlpha * 0.35f).toInt(), 148, 163, 184)
        strokePaint.strokeWidth = dp(1f)
        canvas.drawCircle(dcx, dcy, dOuter, strokePaint)

        // Subtle DualShock 2 Face Button diamond base plate
        val tri = buttons[4]
        val cir = buttons[5]
        val crs = buttons[6]
        val sqr = buttons[7]
        val fcx = (sqr.cx + cir.cx) * 0.5f * w
        val fcy = (tri.cy + crs.cy) * 0.5f * h
        val fOuter = min(w, h) * 0.155f * padScale
        bodyPaint.shader = RadialGradient(
            fcx, fcy, fOuter,
            Color.argb((masterAlpha * 0.36f).toInt(), 15, 23, 42),
            Color.argb((masterAlpha * 0.10f).toInt(), 2, 6, 23),
            Shader.TileMode.CLAMP
        )
        canvas.drawCircle(fcx, fcy, fOuter, bodyPaint)
        bodyPaint.shader = null
        canvas.drawCircle(fcx, fcy, fOuter, strokePaint)

        // Draw each button
        for (btn in buttons) {
            val bx = btn.cx * w
            val by = btn.cy * h
            val r = dp(btn.baseRadiusDp) * padScale
            when (btn.shape) {
                Shape.DPAD_UP, Shape.DPAD_DOWN, Shape.DPAD_LEFT, Shape.DPAD_RIGHT ->
                    drawDpadArm(canvas, bx, by, r, btn, masterAlpha)
                Shape.FACE_TRIANGLE, Shape.FACE_CIRCLE, Shape.FACE_CROSS, Shape.FACE_SQUARE ->
                    drawFaceButton(canvas, bx, by, r, btn, masterAlpha)
                Shape.SHOULDER_L1, Shape.SHOULDER_R1 ->
                    drawShoulder(canvas, bx, by, r * 1.48f, r * 0.62f, btn, masterAlpha)
                Shape.SELECT, Shape.START ->
                    drawCenterPill(canvas, bx, by, r * 1.25f, r * 0.50f, btn, masterAlpha)
            }
            if (editLayout) {
                strokePaint.color = Color.argb(210, 245, 158, 11)
                strokePaint.strokeWidth = dp(1.5f)
                canvas.drawCircle(bx, by, r * 1.05f, strokePaint)
            }
        }
    }

    private fun drawDpadArm(canvas: Canvas, cx: Float, cy: Float, r: Float, btn: PadButton, alpha: Int) {
        val hw = r * 0.80f
        val hh = r * 0.80f
        tmpRect.set(cx - hw, cy - hh, cx + hw, cy + hh)
        val topCol = if (btn.pressed) Color.argb(alpha, 51, 65, 85) else Color.argb((alpha * 0.88f).toInt(), 30, 41, 59)
        val botCol = if (btn.pressed) Color.argb(alpha, 15, 23, 42) else Color.argb((alpha * 0.90f).toInt(), 15, 23, 42)
        bodyPaint.shader = LinearGradient(cx, cy - hh, cx, cy + hh, topCol, botCol, Shader.TileMode.CLAMP)
        canvas.drawRoundRect(tmpRect, dp(7f) * padScale, dp(7f) * padScale, bodyPaint)
        bodyPaint.shader = null

        strokePaint.strokeWidth = dp(if (btn.pressed) 2f else 1.1f)
        strokePaint.color = if (btn.pressed) Color.argb(alpha, 245, 158, 11) else Color.argb((alpha * 0.6f).toInt(), 100, 116, 139)
        canvas.drawRoundRect(tmpRect, dp(7f) * padScale, dp(7f) * padScale, strokePaint)

        // Direction arrow chevron
        val a = r * 0.34f
        tmpPath.reset()
        when (btn.shape) {
            Shape.DPAD_UP -> { tmpPath.moveTo(cx, cy - a); tmpPath.lineTo(cx - a * 0.85f, cy + a * 0.6f); tmpPath.lineTo(cx + a * 0.85f, cy + a * 0.6f) }
            Shape.DPAD_DOWN -> { tmpPath.moveTo(cx, cy + a); tmpPath.lineTo(cx - a * 0.85f, cy - a * 0.6f); tmpPath.lineTo(cx + a * 0.85f, cy - a * 0.6f) }
            Shape.DPAD_LEFT -> { tmpPath.moveTo(cx - a, cy); tmpPath.lineTo(cx + a * 0.6f, cy - a * 0.85f); tmpPath.lineTo(cx + a * 0.6f, cy + a * 0.85f) }
            Shape.DPAD_RIGHT -> { tmpPath.moveTo(cx + a, cy); tmpPath.lineTo(cx - a * 0.6f, cy - a * 0.85f); tmpPath.lineTo(cx - a * 0.6f, cy + a * 0.85f) }
            else -> {}
        }
        tmpPath.close()
        fillGlyphPaint.color = if (btn.pressed) Color.argb(alpha, 248, 250, 252) else Color.argb((alpha * 0.85f).toInt(), 203, 213, 225)
        canvas.drawPath(tmpPath, fillGlyphPaint)
    }

    private fun drawFaceButton(canvas: Canvas, cx: Float, cy: Float, r: Float, btn: PadButton, alpha: Int) {
        val top = if (btn.pressed) blendAlpha(btn.accent, (alpha * 0.42f).toInt()) else Color.argb((alpha * 0.90f).toInt(), 30, 35, 45)
        val bot = if (btn.pressed) Color.argb(alpha, 15, 23, 42) else Color.argb((alpha * 0.95f).toInt(), 11, 15, 22)
        bodyPaint.shader = RadialGradient(cx - r * 0.25f, cy - r * 0.28f, r * 1.15f, top, bot, Shader.TileMode.CLAMP)
        canvas.drawCircle(cx, cy, r, bodyPaint)
        bodyPaint.shader = null

        strokePaint.strokeWidth = dp(if (btn.pressed) 2.2f else 1.3f)
        strokePaint.color = if (btn.pressed) blendAlpha(btn.accent, alpha) else Color.argb((alpha * 0.65f).toInt(), 100, 116, 139)
        canvas.drawCircle(cx, cy, r, strokePaint)

        // Authentic DualShock 2 vector symbol
        val g = r * 0.44f
        glyphPaint.strokeWidth = dp(2.8f) * padScale
        glyphPaint.color = blendAlpha(btn.accent, alpha)
        when (btn.shape) {
            Shape.FACE_TRIANGLE -> {
                tmpPath.reset()
                tmpPath.moveTo(cx, cy - g)
                tmpPath.lineTo(cx - g * 0.95f, cy + g * 0.78f)
                tmpPath.lineTo(cx + g * 0.95f, cy + g * 0.78f)
                tmpPath.close()
                canvas.drawPath(tmpPath, glyphPaint)
            }
            Shape.FACE_CIRCLE -> {
                canvas.drawCircle(cx, cy, g * 0.92f, glyphPaint)
            }
            Shape.FACE_CROSS -> {
                val c = g * 0.82f
                canvas.drawLine(cx - c, cy - c, cx + c, cy + c, glyphPaint)
                canvas.drawLine(cx + c, cy - c, cx - c, cy + c, glyphPaint)
            }
            Shape.FACE_SQUARE -> {
                val s = g * 0.80f
                tmpRect.set(cx - s, cy - s, cx + s, cy + s)
                canvas.drawRect(tmpRect, glyphPaint)
            }
            else -> {}
        }
    }

    private fun drawShoulder(canvas: Canvas, cx: Float, cy: Float, hw: Float, hh: Float, btn: PadButton, alpha: Int) {
        tmpRect.set(cx - hw, cy - hh, cx + hw, cy + hh)
        val top = if (btn.pressed) Color.argb(alpha, 56, 189, 248) else Color.argb((alpha * 0.84f).toInt(), 30, 41, 59)
        val bot = Color.argb((alpha * 0.92f).toInt(), 11, 15, 22)
        bodyPaint.shader = LinearGradient(cx, cy - hh, cx, cy + hh, top, bot, Shader.TileMode.CLAMP)
        canvas.drawRoundRect(tmpRect, hh, hh, bodyPaint)
        bodyPaint.shader = null

        strokePaint.strokeWidth = dp(if (btn.pressed) 2f else 1.2f)
        strokePaint.color = if (btn.pressed) Color.argb(alpha, 56, 189, 248) else Color.argb((alpha * 0.65f).toInt(), 148, 163, 184)
        canvas.drawRoundRect(tmpRect, hh, hh, strokePaint)

        labelPaint.textSize = dp(12f) * padScale
        labelPaint.color = if (btn.pressed) Color.argb(alpha, 255, 255, 255) else Color.argb((alpha * 0.90f).toInt(), 226, 232, 240)
        canvas.drawText(btn.id, cx, cy + labelPaint.textSize * 0.35f, labelPaint)
    }

    private fun drawCenterPill(canvas: Canvas, cx: Float, cy: Float, hw: Float, hh: Float, btn: PadButton, alpha: Int) {
        tmpRect.set(cx - hw, cy - hh, cx + hw, cy + hh)
        bodyPaint.color = if (btn.pressed) blendAlpha(btn.accent, (alpha * 0.65f).toInt()) else Color.argb((alpha * 0.86f).toInt(), 17, 24, 39)
        canvas.drawRoundRect(tmpRect, hh, hh, bodyPaint)
        strokePaint.strokeWidth = dp(1.2f)
        strokePaint.color = if (btn.pressed) blendAlpha(btn.accent, alpha) else Color.argb((alpha * 0.65f).toInt(), 100, 116, 139)
        canvas.drawRoundRect(tmpRect, hh, hh, strokePaint)

        labelPaint.textSize = dp(8.5f) * padScale
        labelPaint.color = Color.argb((alpha * 0.92f).toInt(), 226, 232, 240)
        canvas.drawText(btn.id, cx, cy + labelPaint.textSize * 0.35f, labelPaint)
    }

    private fun blendAlpha(col: Int, alpha: Int): Int {
        return Color.argb(alpha.coerceIn(0, 255), Color.red(col), Color.green(col), Color.blue(col))
    }

    private fun hitTest(x: Float, y: Float): Int {
        val w = width.toFloat()
        val h = height.toFloat()
        for (i in buttons.indices.reversed()) {
            val b = buttons[i]
            val bx = b.cx * w
            val by = b.cy * h
            val r = dp(b.baseRadiusDp) * padScale * 1.25f
            if (hypot(x - bx, y - by) <= r) return i
        }
        return -1
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!showPad) return false
        val w = width.toFloat().coerceAtLeast(1f)
        val h = height.toFloat().coerceAtLeast(1f)
        val idx = event.actionIndex
        val pid = event.getPointerId(idx)
        val action = event.actionMasked

        if (editLayout) {
            when (action) {
                MotionEvent.ACTION_DOWN -> {
                    draggingIdx = hitTest(event.x, event.y)
                    return draggingIdx >= 0
                }
                MotionEvent.ACTION_MOVE -> {
                    if (draggingIdx >= 0) {
                        setButtonPosition(draggingIdx, event.x / w, event.y / h)
                        return true
                    }
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    if (draggingIdx >= 0) {
                        draggingIdx = -1
                        onButtonLayoutChanged?.invoke(buttons)
                        return true
                    }
                }
            }
            return false
        }

        when (action) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val hit = hitTest(event.getX(idx), event.getY(idx))
                if (hit >= 0) {
                    pointerToBtn[pid] = hit
                    buttons[hit].pressed = true
                    invalidate()
                    onButtonTouch?.invoke(action, pid, event.getX(idx), event.getY(idx))
                    return true
                }
            }
            MotionEvent.ACTION_MOVE -> {
                var handled = false
                for (p in 0 until event.pointerCount) {
                    val id = event.getPointerId(p)
                    if (pointerToBtn.containsKey(id)) {
                        val oldHit = pointerToBtn[id]!!
                        val newHit = hitTest(event.getX(p), event.getY(p))
                        if (newHit != oldHit) {
                            buttons[oldHit].pressed = false
                            if (newHit >= 0) {
                                buttons[newHit].pressed = true
                                pointerToBtn[id] = newHit
                            } else {
                                pointerToBtn.remove(id)
                            }
                            invalidate()
                        }
                        onButtonTouch?.invoke(action, id, event.getX(p), event.getY(p))
                        handled = true
                    }
                }
                if (handled) return true
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP, MotionEvent.ACTION_CANCEL -> {
                val prev = pointerToBtn.remove(pid)
                if (prev != null) {
                    buttons[prev].pressed = false
                    invalidate()
                    onButtonTouch?.invoke(action, pid, event.getX(idx), event.getY(idx))
                    return true
                }
                if (action == MotionEvent.ACTION_CANCEL) {
                    buttons.forEach { it.pressed = false }
                    pointerToBtn.clear()
                    invalidate()
                }
            }
        }
        return false
    }
}
