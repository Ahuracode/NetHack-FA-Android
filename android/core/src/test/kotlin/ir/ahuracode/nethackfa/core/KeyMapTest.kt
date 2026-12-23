package ir.ahuracode.nethackfa.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class KeyMapTest {
    @Test
    fun persianLettersMapToCommandKeys() {
        assertEquals('s'.code, KeyMap.commandKey('س'))   // search
        assertEquals('i'.code, KeyMap.commandKey('ه'))   // inventory
        assertEquals('e'.code, KeyMap.commandKey('ث'))   // eat
        assertEquals(','.code, KeyMap.commandKey('و'))   // pick up
        assertEquals('5'.code, KeyMap.commandKey('۵'))
        assertEquals('?'.code, KeyMap.commandKey('؟'))
        assertEquals('S'.code, KeyMap.commandKey('S'))
    }

    @Test
    fun directionsTowardsTap() {
        assertEquals('l', KeyMap.directionTowards(10, 10, 15, 10))
        assertEquals('h', KeyMap.directionTowards(10, 10, 3, 11))
        assertEquals('j', KeyMap.directionTowards(10, 10, 10, 14))
        assertEquals('u', KeyMap.directionTowards(10, 10, 13, 7))
        assertEquals('b', KeyMap.directionTowards(10, 10, 8, 12))
        assertEquals('.', KeyMap.directionTowards(10, 10, 10, 10))
    }

    @Test
    fun cellsAndClicks() {
        val cell = '@'.code or (15 shl 21) or (1 shl 27)
        assertEquals('@'.code, MapCell.codePoint(cell))
        assertEquals(15, MapCell.color(cell))
        assertTrue(MapCell.hero(cell))
        val c = Keys.click(12, 5, Keys.CLICK_2)
        val v = -c - 1
        assertEquals(12, v and 0xFF); assertEquals(5, (v shr 8) and 0xFF); assertEquals(2, v shr 16)
        assertTrue(Utf8.hasPersian("سلام @"))
    }

    @Test
    fun choicesFromPersianPrompt() {
        assertEquals("bcdef", YnChoices.fromPrompt("چه چیزی را برای خوردن انتخاب می‌کنی؟ [b-f یا ?*]"))
        assertEquals("ynq", YnChoices.fromPrompt("بخوری‌اش؟ [ynq] (n)"))
        assertEquals("abcdghklmnpqrstuvw", YnChoices.fromPrompt("x? [a-dghk-np-tuvw or ?*]"))
    }
}
