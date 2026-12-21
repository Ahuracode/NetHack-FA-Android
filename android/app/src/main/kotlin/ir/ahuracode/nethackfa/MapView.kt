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
    private var cols = 80
    private var rows = 21
    private var curX = -1
    private var curY = -1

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
    private var cellW = 0f
    private var cellH = 0f
    private var baseline = 0f
    private var offX = 0f
    private var offY = 0f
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
        cellW = paint.measureText("M")
        cellH = (fm.descent - fm.ascent)
        baseline = -fm.ascent
    }

    fun setMap(cells: IntArray, cols: Int, rows: Int, curX: Int, curY: Int) {
        val moved = curX != this.curX || curY != this.curY
        this.cells = cells; this.cols = cols; this.rows = rows
        this.curX = curX; this.curY = curY
        if (moved) userPanned = false
        if (!userPanned) followCursor()
        invalidate()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        if (!fitted && w > 0) {
            // initial zoom: the whole width of the map, but readable
            val fit = w / (80f * paint.measureText("M") / paint.textSize)
            textSize = fit.coerceIn(9f * density, 22f * density)
            updateMetrics()
            fitted = true
        }
        clampOffsets()
        followCursor()
    }

    private fun clampOffsets() {
        val mw = cols * cellW
        val mh = rows * cellH
        offX = if (mw <= width) (width - mw) / 2f else offX.coerceIn(width - mw, 0f)
        offY = if (mh <= height) (height - mh) / 2f else offY.coerceIn(height - mh, 0f)
    }

    private fun followCursor() {
        if (curX < 0 || width == 0) return
        val cx = curX * cellW + cellW / 2
        val cy = curY * cellH + cellH / 2
        val marginX = width * 0.25f
        val marginY = height * 0.25f
        val sx = cx + offX
        val sy = cy + offY
        if (sx < marginX || sx > width - marginX) offX = width / 2f - cx
        if (sy < marginY || sy > height - marginY) offY = height / 2f - cy
        clampOffsets()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        if (cells.isEmpty()) return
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

    private fun cellAt(px: Float, py: Float): Pair<Int, Int>? {
        val x = ((px - offX) / cellW).toInt()
        val y = ((py - offY) / cellH).toInt()
        return if (x in 0 until cols && y in 0 until rows) x to y else null
    }

    private val gestures = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(e: MotionEvent) = true
        override fun onSingleTapUp(e: MotionEvent): Boolean {
            cellAt(e.x, e.y)?.let { (x, y) -> onTap?.invoke(x, y) }
            return true
        }

        override fun onLongPress(e: MotionEvent) {
            cellAt(e.x, e.y)?.let { (x, y) -> onLongPress?.invoke(x, y) }
        }

        override fun onScroll(e1: MotionEvent?, e2: MotionEvent, dx: Float, dy: Float): Boolean {
            offX -= dx; offY -= dy
            userPanned = true
            clampOffsets(); invalidate()
            return true
        }
    })

    private val scaler = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScale(d: ScaleGestureDetector): Boolean {
            val old = textSize
            textSize = (textSize * d.scaleFactor).coerceIn(7f * density, 48f * density)
            val f = textSize / old
            // keep the focus point still
            offX = d.focusX - (d.focusX - offX) * f
            offY = d.focusY - (d.focusY - offY) * f
            updateMetrics()
            userPanned = true
            clampOffsets(); invalidate()
            return true
        }
    })

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        scaler.onTouchEvent(event)
        if (!scaler.isInProgress) gestures.onTouchEvent(event)
        return true
    }
}
