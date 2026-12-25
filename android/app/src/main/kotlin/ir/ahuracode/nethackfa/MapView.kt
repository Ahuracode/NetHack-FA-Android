package ir.ahuracode.nethackfa

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Typeface
import android.view.GestureDetector
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import ir.ahuracode.nethackfa.core.MapCell
import ir.ahuracode.nethackfa.core.MapGeometry

/**
 * The dungeon map: a fixed grid of cells drawn one by one with a monospace
 * font, so it is always laid out left to right whatever the UI direction.
 * Pinch to zoom, drag to pan; the view follows the cursor (the hero).
 * Taps and long presses report map coordinates.
 */
class MapView(context: Context) : View(context) {
    var onTap: ((x: Int, y: Int) -> Unit)? = null
    var onLongPress: ((x: Int, y: Int) -> Unit)? = null

    private var cells = IntArray(0)
    private var curX = -1
    private var curY = -1
    private val geo = MapGeometry()

    private val density = resources.displayMetrics.density
    private var textSize = 14f * density
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.MONOSPACE
        textAlign = Paint.Align.CENTER
    }
    private val bgPaint = Paint()
    private val cursorPaint = Paint().apply {
        style = Paint.Style.STROKE
        strokeWidth = 1.5f * density
        color = 0xFFFFB300.toInt()
    }
    private var baseline = 0f
    private var userPanned = false
    private var fitted = false

    init {
        setBackgroundColor(Color.BLACK)
        isFocusable = false
        contentDescription = "map"
        updateMetrics()
    }

    private fun updateMetrics() {
        paint.textSize = textSize
        val fm = paint.fontMetrics
        geo.cellW = paint.measureText("M")
        geo.cellH = (fm.descent - fm.ascent)
        baseline = -fm.ascent
    }

    fun setMap(cells: IntArray, cols: Int, rows: Int, curX: Int, curY: Int) {
        val moved = curX != this.curX || curY != this.curY
        this.cells = cells; geo.cols = cols; geo.rows = rows
        this.curX = curX; this.curY = curY
        if (moved) userPanned = false
        if (!userPanned) followCursor()
        invalidate()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        geo.width = w; geo.height = h
        if (!fitted && w > 0) {
            // initial zoom: the whole width of the map, but readable
            val fit = w / (80f * paint.measureText("M") / paint.textSize)
            textSize = fit.coerceIn(9f * density, 22f * density)
            updateMetrics()
            fitted = true
        }
        geo.clamp()
        followCursor()
    }

    private fun followCursor() {
        if (curX < 0) return
        geo.follow(curX, curY)
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        if (cells.isEmpty()) return
        val cols = geo.cols; val rows = geo.rows
        val cellW = geo.cellW; val cellH = geo.cellH
        val offX = geo.offX; val offY = geo.offY
        if (cells.size < cols * rows || cellW <= 0f) return
        val x0 = ((-offX) / cellW).toInt().coerceAtLeast(0)
        val x1 = ((width - offX) / cellW).toInt().coerceAtMost(cols - 1)
        val y0 = ((-offY) / cellH).toInt().coerceAtLeast(0)
        val y1 = ((height - offY) / cellH).toInt().coerceAtMost(rows - 1)
        for (y in y0..y1) {
            val top = offY + y * cellH
            for (x in x0..x1) {
                val c = cells[y * cols + x]
                val cp = MapCell.codePoint(c)
                if (cp == ' '.code && !MapCell.inverse(c)) continue
                val left = offX + x * cellW
                val fg = MapCell.PALETTE[MapCell.color(c)]
                if (MapCell.inverse(c)) {
                    bgPaint.color = fg
                    canvas.drawRect(left, top, left + cellW, top + cellH, bgPaint)
                    paint.color = Color.BLACK
                } else {
                    paint.color = fg
                }
                canvas.drawText(MapCell.text(c), left + cellW / 2, top + baseline, paint)
                if (MapCell.underline(c)) {
                    canvas.drawLine(left, top + cellH - density, left + cellW, top + cellH - density, paint)
                }
            }
        }
        if (curX >= 0) {
            val l = offX + curX * cellW
            val t = offY + curY * cellH
            canvas.drawRect(l, t, l + cellW, t + cellH, cursorPaint)
        }
    }

    private val gestures = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(e: MotionEvent) = true
        override fun onSingleTapUp(e: MotionEvent): Boolean {
            geo.cellAt(e.x, e.y)?.let { (x, y) -> onTap?.invoke(x, y) }
            return true
        }

        override fun onLongPress(e: MotionEvent) {
            if (scaling) return
            geo.cellAt(e.x, e.y)?.let { (x, y) -> onLongPress?.invoke(x, y) }
        }

        override fun onScroll(e1: MotionEvent?, e2: MotionEvent, dx: Float, dy: Float): Boolean {
            geo.pan(dx, dy)
            userPanned = true
            invalidate()
            return true
        }
    }).apply {
        // no double-tap detection: the second of two quick taps (two steps,
        // two blows at a monster) must be a tap too, not swallowed
        setOnDoubleTapListener(null)
    }

    private var scaling = false

    private val scaler = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScale(d: ScaleGestureDetector): Boolean {
            val oldW = geo.cellW
            val oldH = geo.cellH
            textSize = (textSize * d.scaleFactor).coerceIn(7f * density, 48f * density)
            updateMetrics()
            // keep the map point under the fingers still
            geo.zoomed(d.focusX, d.focusY, oldW, oldH)
            userPanned = true
            invalidate()
            return true
        }
    }).apply {
        // double-tap-and-drag zoom off: quick taps on the map are moves
        isQuickScaleEnabled = false
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        scaler.onTouchEvent(event)
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> scaling = false
            MotionEvent.ACTION_POINTER_DOWN -> scaling = true
        }
        if (scaler.isInProgress) scaling = true
        if (scaling) {
            // a pinch is never a tap or a long press, even when one finger
            // lifts first: give the detector a cancel instead
            if (event.actionMasked != MotionEvent.ACTION_CANCEL) {
                val c = MotionEvent.obtain(event)
                c.action = MotionEvent.ACTION_CANCEL
                gestures.onTouchEvent(c)
                c.recycle()
            }
            return true
        }
        gestures.onTouchEvent(event)
        return true
    }
}
