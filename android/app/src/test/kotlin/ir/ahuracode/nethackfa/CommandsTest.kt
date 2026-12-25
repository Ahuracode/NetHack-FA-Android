package ir.ahuracode.nethackfa

import ir.ahuracode.nethackfa.core.Keys
import ir.ahuracode.nethackfa.core.TouchInput
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The on-screen controls: direction pad layout and command bar. */
class CommandsTest {
    @Test
    fun padRowsAndColumnsAreMapDirections() {
        // row 0 is north, column 0 is west: the pad is laid out left to
        // right in every UI direction, so h/west stays on the left
        assertEquals(3, Commands.dpad.size)
        Commands.dpad.forEachIndexed { r, row ->
            assertEquals(3, row.size)
            row.forEachIndexed { c, (_, k) ->
                assertEquals("pad key $k", (c - 1) to (r - 1), Commands.dpadDelta(k))
            }
        }
        assertEquals(-1 to 0, Commands.dpadDelta('h'))
        assertEquals(1 to 0, Commands.dpadDelta('l'))
    }

    @Test
    fun padSendsDirectionCodesNotLetters() {
        // the codes are mapped to the current key set by the native port
        // (number_pad on: 'k' would kick, 'l' would loot)
        val codes = Commands.dpad.flatten().map { (_, k) -> Commands.dpadDelta(k).let { (dx, dy) -> Keys.dir(dx, dy) } }
        assertEquals(9, codes.toSet().size)
        assertTrue(codes.all { Keys.isDir(it) })
        assertFalse(codes.any { TouchInput.answersYesNo(it) })
    }

    @Test
    fun commandBarHasFightAndNoDuplicates() {
        val keys = Commands.bar.map { it.keys.toList() }
        assertEquals(keys.size, keys.toSet().size)
        assertTrue("F (fight) button", Commands.bar.any { it.keys.contentEquals(intArrayOf('F'.code)) })
        Commands.bar.forEach {
            assertTrue(it.label.isNotBlank())
            assertTrue(it.help, it.help.contains(" — "))
        }
    }

    @Test
    fun stairsLabelsAreNotMirroredInPersian() {
        val bidiMirrored = "<>()[]{}"
        for (c in Commands.bar) for (text in listOf(c.label, c.help)) {
            val shown = TouchInput.isolateAscii(text)
            // every mirrored character sits inside an LRI..PDI isolate
            var depth = 0
            for (ch in shown) {
                when (ch) {
                    '\u2066' -> depth++
                    '\u2069' -> depth--
                    else -> if (ch in bidiMirrored) assertTrue("'$ch' outside an isolate in $text", depth > 0)
                }
            }
        }
    }
}
