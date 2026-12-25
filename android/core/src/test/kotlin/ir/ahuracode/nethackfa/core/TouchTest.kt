package ir.ahuracode.nethackfa.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class TouchTest {
    private fun geo(w: Int = 800, h: Int = 400, cw: Float = 10f, ch: Float = 20f) = MapGeometry().apply {
        width = w; height = h; cellW = cw; cellH = ch; cols = 80; rows = 21
        clamp()
    }

    @Test
    fun pixelToCellWhenTheMapFits() {
        val g = geo() // 800 x 420 map in 800 x 400: x fits, y scrolls
        assertEquals(0f, g.offX)
        assertEquals(0 to 0, g.cellAt(0f, 0f))
        assertEquals(79 to 0, g.cellAt(799.9f, 5f))
        assertEquals(12 to 3, g.cellAt(125f, 70f))
        assertNull(g.cellAt(800f, 5f))
    }

    @Test
    fun tapInTheMarginBesideACenteredMapIsOutside() {
        val g = geo(w = 1000, h = 600) // map 800 x 420 centered: offX 100, offY 90
        assertEquals(100f, g.offX); assertEquals(90f, g.offY)
        // less than one cell left of / above the map: not column 0 / row 0
        assertNull(g.cellAt(95f, 200f))
        assertNull(g.cellAt(300f, 85f))
        assertEquals(0 to 0, g.cellAt(100f, 90f))
        assertEquals(79 to 20, g.cellAt(899f, 509f))
        assertNull(g.cellAt(900f, 200f))
    }

    @Test
    fun panStopsAtTheEdgesAndKeepsTheMapping() {
        val g = geo(w = 400, h = 200) // map 800 x 420 larger than the view
        g.pan(-50f, -50f) // drag right/down beyond the top-left edge
        assertEquals(0f, g.offX); assertEquals(0f, g.offY)
        g.pan(10000f, 10000f)
        assertEquals(-400f, g.offX); assertEquals(-220f, g.offY)
        assertEquals(79 to 20, g.cellAt(399f, 199f))
        assertEquals(40 to 11, g.cellAt(0f, 0f))
    }

    @Test
    fun zoomKeepsTheCellUnderTheFingers() {
        val g = geo(w = 400, h = 200)
        g.pan(200f, 100f)
        val focusX = 155f; val focusY = 95f
        val before = g.cellAt(focusX, focusY)
        g.cellW = 15f; g.cellH = 30f // 1.5x
        g.zoomed(focusX, focusY, 10f, 20f)
        assertEquals(before, g.cellAt(focusX, focusY))
    }

    @Test
    fun followBringsTheHeroIntoView() {
        val g = geo(w = 400, h = 200)
        g.follow(70, 18)
        val px = 70 * g.cellW + g.cellW / 2 + g.offX
        val py = 18 * g.cellH + g.cellH / 2 + g.offY
        assertTrue("px=$px", px in 0f..400f)
        assertTrue("py=$py", py in 0f..200f)
        assertEquals(70 to 18, g.cellAt(px, py))
        g.follow(2, 1) // and back to the top-left corner
        assertEquals(0f, g.offX); assertEquals(0f, g.offY)
    }

    @Test
    fun noCellBeforeTheFontIsMeasured() {
        val g = MapGeometry()
        assertNull(g.cellAt(10f, 10f))
    }

    @Test
    fun directionCodesMatchTheNativePort() {
        // winandroid.h: NHA_KEY_DIR | (dx + 1) | (dy + 1) << 2 | run << 4
        assertEquals(0x10100 or 2 or (1 shl 2), Keys.dir(1, 0))
        assertEquals(0x10100 or 0 or (0 shl 2), Keys.dir(-1, -1))
        assertEquals(0x10100 or 1 or (1 shl 2), Keys.dir(0, 0))
        assertEquals(0x10100 or 1 or (2 shl 2) or 0x10, Keys.dir(0, 1, true))
        for (dx in -1..1) for (dy in -1..1) for (r in listOf(false, true)) {
            val k = Keys.dir(dx, dy, r)
            assertTrue(Keys.isDir(k)); assertFalse(Keys.isClick(k))
            assertTrue(k != Keys.SAVE && k != Keys.HANGUP)
        }
        assertFalse(Keys.isDir('h'.code))
        assertFalse(Keys.isDir(Keys.SAVE))
    }

    @Test
    fun mapTapIsAClickExceptAtMore() {
        assertEquals(' '.code, TouchInput.mapTap(Modes.MORE, 3, 4, false, false))
        val cmd = Modes.POS or Modes.CMD
        assertEquals(Keys.click(3, 4, Keys.CLICK_1), TouchInput.mapTap(cmd, 3, 4, false, false))
        assertEquals(Keys.click(3, 4, Keys.CLICK_2), TouchInput.mapTap(cmd, 3, 4, true, false))
        assertEquals(Keys.click(3, 4, Keys.CLICK_1 or Keys.CLICK_RUN), TouchInput.mapTap(cmd, 3, 4, false, true))
        // a direction question gets the click too: the port knows where the hero is
        assertEquals(Keys.click(9, 1, Keys.CLICK_1), TouchInput.mapTap(Modes.KEY or Modes.DIR, 9, 1, false, false))
        assertEquals(Keys.click(79, 20, Keys.CLICK_1), TouchInput.mapTap(Modes.POS, 79, 20, false, false))
        val v = -Keys.click(79, 20, Keys.CLICK_1 or Keys.CLICK_RUN) - 1
        assertEquals(79, v and 0xFF); assertEquals(20, (v shr 8) and 0xFF); assertEquals(5, v shr 16)
    }

    @Test
    fun shiftRunsDirectionsOnly() {
        assertEquals(Keys.dir(1, 0, true), TouchInput.withRun(Keys.dir(1, 0)))
        assertEquals(Keys.dir(0, 0), TouchInput.withRun(Keys.dir(0, 0)))
        assertEquals('H'.code, TouchInput.withRun('h'.code))
        assertEquals('<'.code, TouchInput.withRun('<'.code))
        assertEquals('s'.code, TouchInput.withRun('s'.code))
        assertFalse(TouchInput.runs('s'.code))
        assertTrue(TouchInput.runs(Keys.dir(-1, 1)))
    }

    @Test
    fun padAndTapsNeverAnswerYesNo() {
        assertTrue(TouchInput.answersYesNo('y'.code))
        assertTrue(TouchInput.answersYesNo(Keys.ESC))
        assertFalse(TouchInput.answersYesNo(Keys.dir(-1, -1)))
        assertFalse(TouchInput.answersYesNo(Keys.click(1, 1, Keys.CLICK_1)))
    }

    @Test
    fun keyNamesStayLeftToRight() {
        val s = TouchInput.isolateAscii("پایین >")
        assertEquals("پایین \u2066>\u2069", s)
        assertEquals("\u2066<\u2069", TouchInput.isolateAscii("<"))
        assertEquals("بله \u2066(y)\u2069", TouchInput.isolateAscii("بله (y)"))
        assertEquals("\u2066Ctrl-D\u2069 — لگد", TouchInput.isolateAscii("Ctrl-D — لگد"))
        assertEquals("↖", TouchInput.isolateAscii("↖"))
    }
}
