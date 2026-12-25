package ir.ahuracode.nethackfa.core

import kotlin.math.floor

/**
 * Screen geometry of the map view: cell size, scroll offset and view size,
 * with the pixel to cell mapping, panning limits, cursor following and
 * pinch zoom.  Pure arithmetic, so it is unit-tested on the JVM; the
 * Android view only measures the font and draws.
 */
class MapGeometry {
    var cols = 80
    var rows = 21
    var cellW = 0f
    var cellH = 0f
    var width = 0
    var height = 0
    var offX = 0f
    var offY = 0f

    /** The map cell under view pixel ([px],[py]), or null outside the map. */
    fun cellAt(px: Float, py: Float): Pair<Int, Int>? {
        if (cellW <= 0f || cellH <= 0f) return null
        // floor, not toInt(): a tap just left of / above the map is outside
        val x = floor((px - offX) / cellW).toInt()
        val y = floor((py - offY) / cellH).toInt()
        return if (x in 0 until cols && y in 0 until rows) x to y else null
    }

    /** Keeps the map on screen: centered when it fits, else no gap at an edge. */
    fun clamp() {
        val mw = cols * cellW
        val mh = rows * cellH
        offX = if (mw <= width) (width - mw) / 2f else offX.coerceIn(width - mw, 0f)
        offY = if (mh <= height) (height - mh) / 2f else offY.coerceIn(height - mh, 0f)
    }

    /** Scrolls so that cell ([cx],[cy]) is away from the edges. */
    fun follow(cx: Int, cy: Int) {
        if (cx < 0 || cy < 0 || width == 0 || height == 0) return
        val px = cx * cellW + cellW / 2
        val py = cy * cellH + cellH / 2
        val sx = px + offX
        val sy = py + offY
        if (sx < width * 0.25f || sx > width * 0.75f) offX = width / 2f - px
        if (sy < height * 0.25f || sy > height * 0.75f) offY = height / 2f - py
        clamp()
    }

    /**
     * The cells were resized from [oldW] x [oldH] to the current size
     * (pinch zoom): keep the map point under the focus where it was.
     */
    fun zoomed(focusX: Float, focusY: Float, oldW: Float, oldH: Float) {
        if (oldW > 0f) offX = focusX - (focusX - offX) * (cellW / oldW)
        if (oldH > 0f) offY = focusY - (focusY - offY) * (cellH / oldH)
        clamp()
    }

    fun pan(dx: Float, dy: Float) {
        offX -= dx
        offY -= dy
        clamp()
    }
}

/**
 * What the on-screen controls send to the game.  Map taps are sent as
 * clicks and resolved by the native port, which knows where the hero is
 * and which key set (number_pad) is in use: at the command prompt a click
 * moves, attacks or travels; after F/m/G or at "In what direction?" it is
 * the direction towards the tapped cell; in getpos() it picks the cell.
 */
object TouchInput {
    /** The key for a map tap while the game waits in [mode] for a key. */
    fun mapTap(mode: Int, x: Int, y: Int, long: Boolean, run: Boolean): Int =
        if (Modes.base(mode) == Modes.MORE) {
            ' '.code // a tap acknowledges --More--
        } else {
            Keys.click(x, y, (if (long) Keys.CLICK_2 else Keys.CLICK_1) or (if (run) Keys.CLICK_RUN else 0))
        }

    /** A key with Shift (run) armed: a direction runs, other keys are unchanged. */
    fun withRun(k: Int): Int = when {
        Keys.isDir(k) && k != Keys.dir(0, 0) -> k or Keys.DIR_RUN
        k in 'a'.code..'z'.code && "hjklyubn".indexOf(k.toChar()) >= 0 -> k - 32
        else -> k
    }

    /** True when Shift has something to act on in [k]. */
    fun runs(k: Int): Boolean = withRun(k) != k

    /** May key [k] answer a y/n question? Direction-pad codes and taps never do. */
    fun answersYesNo(k: Int): Boolean = !Keys.isDir(k) && !Keys.isClick(k)

    /**
     * UI text with key names: every run of printable ASCII is isolated as
     * left-to-right, so in a Persian (RTL) line "<" and ">" are not shown
     * mirrored and "(y)" keeps its brackets the right way round.
     */
    fun isolateAscii(s: String): String {
        val sb = StringBuilder()
        var i = 0
        while (i < s.length) {
            if (s[i].code in 0x21..0x7E) {
                var j = i
                while (j < s.length && s[j].code in 0x21..0x7E) j++
                sb.append('\u2066').append(s, i, j).append('\u2069')
                i = j
            } else {
                sb.append(s[i]); i++
            }
        }
        return sb.toString()
    }
}
