package com.tanmay.deskmascot

import android.content.Context
import android.graphics.*
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

val THEMES = listOf("Amber" to 0xFFFFA51E.toInt(), "Blue" to 0xFF3CAAFF.toInt(), "Coral" to 0xFFFF6E5A.toInt(),
                    "Lilac" to 0xFFC896FF.toInt(), "Green" to 0xFF78F08C.toInt())
val SCARED = intArrayOf(0xFFAAD2FF.toInt(), 0xFFFFF096.toInt(), 0xFFA0F0FF.toInt(), 0xFFB4FFD2.toInt(), 0xFFE1BEFF.toInt())
val MOOD_NAMES = listOf("Normal", "Happy", "Love", "Sleepy", "Hot", "Cold", "Surprised", "Dizzy", "Confused",
                        "Scared", "Hiding", "Bored", "Listening")

/** Round preview of the mascot's face, drawn from the mood and colour the board reports. */
class FaceView(ctx: Context) : View(ctx) {
    var mood = 0; set(v) { field = v; invalidate() }
    var theme = 0; set(v) { field = v; invalidate() }
    var subtitle = ""; private set
    private var subStart = 0L
    private val p = Paint(Paint.ANTI_ALIAS_FLAG)

    fun showSubtitle(text: String) { subtitle = text; subStart = System.currentTimeMillis(); invalidate() }

    override fun onDraw(c: Canvas) {
        val s = min(width, height).toFloat(); val k = s / 240f
        c.save(); c.translate((width - s) / 2, (height - s) / 2); c.scale(k, k)
        p.style = Paint.Style.FILL; p.color = Color.BLACK; c.drawCircle(120f, 120f, 120f, p)
        val col = THEMES[theme].second
        fun eye(cx: Float, w: Float, h: Float, dy: Float = 0f, color: Int = col) {
            p.color = color; c.drawRoundRect(cx - w / 2, 115 - h / 2 + dy, cx + w / 2, 115 + h / 2 + dy, min(14f, h / 2), min(14f, h / 2), p)
        }
        fun both(w: Float, h: Float, color: Int = col) { eye(75f, w, h, 0f, color); eye(165f, w, h, 0f, color) }
        when (mood) {
            1 -> both(64f, 22f)
            2 -> for (cx in floatArrayOf(75f, 165f)) {
                p.color = 0xFFFF5A96.toInt()
                val path = Path().apply { moveTo(cx, 134f); cubicTo(cx - 34, 112f, cx - 24, 86f, cx, 102f); cubicTo(cx + 24, 86f, cx + 34, 112f, cx, 134f); close() }
                c.drawPath(path, p)
            }
            3 -> { both(58f, 26f); p.color = col; p.textSize = 28f; c.drawText("z Z", 150f, 58f, p) }
            6 -> both(66f, 78f)
            7 -> for (cx in floatArrayOf(75f, 165f)) {
                p.color = col; var a = 0f
                while (a < 12.5f) { val r = 2.6f * a; c.drawCircle(cx + r * cos(a), 115 + r * sin(a), 2.5f, p); a += 0.25f }
            }
            8 -> { eye(75f, 56f, 64f); eye(165f, 56f, 22f, -14f); p.color = col; p.textSize = 34f; c.drawText("?", 160f, 60f, p) }
            9 -> both(44f, 54f, SCARED[theme])
            10 -> both(56f, 4f)
            11 -> both(60f, 34f, (col and 0x00FFFFFF) or 0xB0000000.toInt())
            12 -> { eye(75f, 60f, 74f, -4f); eye(165f, 60f, 74f, -4f) }
            else -> both(56f, 64f)
        }
        if (subtitle.isNotEmpty()) {                                   // typed out like on the mascot
            val n = ((System.currentTimeMillis() - subStart) / 40).toInt()
            if (n > subtitle.length + 100) subtitle = "" else {
                p.color = Color.WHITE; p.textSize = 13f; p.textAlign = Paint.Align.CENTER
                val shown = subtitle.take(n)
                val lines = wrap(shown, 26).take(3)
                lines.forEachIndexed { i, l -> c.drawText(l, 120f, 180f + i * 15, p) }
                p.textAlign = Paint.Align.LEFT
                postInvalidateDelayed(40)
            }
        }
        c.restore()
    }
    private fun wrap(t: String, n: Int): List<String> {
        val out = mutableListOf<String>(); var line = ""
        for (w in t.split(" ")) { if ((line + " " + w).trim().length > n && line.isNotEmpty()) { out += line; line = w } else line = (line + " " + w).trim() }
        if (line.isNotEmpty()) out += line
        return out
    }
}

/** Shows a photo with a round mask. Drag to move, pinch to zoom. crop120() gives what the eye will show. */
class CropView(ctx: Context) : View(ctx) {
    var bitmap: Bitmap? = null; set(v) { field = v; zoom = 1f; px = 0f; py = 0f; invalidate() }
    private var zoom = 1f
    private var px = 0f; private var py = 0f                     // picture centre offset, in view pixels
    private var lastX = 0f; private var lastY = 0f
    private val p = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private val scaler = ScaleGestureDetector(ctx, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScale(d: ScaleGestureDetector): Boolean { zoom = (zoom * d.scaleFactor).coerceIn(1f, 5f); invalidate(); return true }
    })

    override fun onMeasure(w: Int, h: Int) { val s = MeasureSpec.getSize(w); setMeasuredDimension(s, s) }

    private fun baseScale(b: Bitmap, size: Float) = max(size / b.width, size / b.height)
    private fun clamp(b: Bitmap) {
        val s = baseScale(b, width.toFloat()) * zoom
        val hw = (b.width * s - width) / 2; val hh = (b.height * s - height) / 2
        px = px.coerceIn(-hw, hw); py = py.coerceIn(-hh, hh)
    }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        scaler.onTouchEvent(e)
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> { lastX = e.x; lastY = e.y; parent.requestDisallowInterceptTouchEvent(true) }
            MotionEvent.ACTION_MOVE -> if (!scaler.isInProgress && e.pointerCount == 1) {
                px += e.x - lastX; py += e.y - lastY; lastX = e.x; lastY = e.y; invalidate()
            } else { lastX = e.x; lastY = e.y }
            MotionEvent.ACTION_POINTER_UP -> { val i = if (e.actionIndex == 0) 1 else 0; lastX = e.getX(i); lastY = e.getY(i) }
        }
        return true
    }

    private fun drawPicture(c: Canvas, b: Bitmap, size: Float, offX: Float, offY: Float) {
        val s = baseScale(b, size) * zoom
        val w = b.width * s; val h = b.height * s
        val l = size / 2 + offX - w / 2; val t = size / 2 + offY - h / 2
        c.drawBitmap(b, null, RectF(l, t, l + w, t + h), p)
    }

    override fun onDraw(c: Canvas) {
        val b = bitmap ?: return
        clamp(b)
        c.drawColor(Color.BLACK)
        drawPicture(c, b, width.toFloat(), px, py)
        val r = width / 2f - 4
        val shade = Path().apply { addRect(0f, 0f, width.toFloat(), height.toFloat(), Path.Direction.CW)
                                   addCircle(width / 2f, height / 2f, r, Path.Direction.CCW); fillType = Path.FillType.EVEN_ODD }
        p.color = 0x8C000000.toInt(); c.drawPath(shade, p)
        p.style = Paint.Style.STROKE; p.strokeWidth = 4f; p.color = 0xCCFFFFFF.toInt()
        c.drawCircle(width / 2f, height / 2f, r, p); p.style = Paint.Style.FILL
    }

    /** The crop at 120x120, as 16-bit colour bytes (high byte first), ready for the board. */
    fun crop565(): ByteArray? {
        val b = bitmap ?: return null
        if (width == 0) return null
        clamp(b)
        val out = Bitmap.createBitmap(120, 120, Bitmap.Config.ARGB_8888)
        val c = Canvas(out); c.drawColor(Color.BLACK)
        val k = 120f / width
        drawPicture(c, b, 120f, px * k, py * k)
        val px = IntArray(120 * 120); out.getPixels(px, 0, 120, 0, 0, 120, 120)
        val bytes = ByteArray(px.size * 2)
        for (i in px.indices) {
            val v = px[i]; val r = (v shr 16) and 255; val g = (v shr 8) and 255; val bl = v and 255
            val c565 = ((r and 248) shl 8) or ((g and 252) shl 3) or (bl shr 3)
            bytes[2 * i] = (c565 shr 8).toByte(); bytes[2 * i + 1] = c565.toByte()
        }
        return bytes
    }
}
