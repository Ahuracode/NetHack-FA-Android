package ir.ahuracode.nethackfa.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Test
import java.io.File
import java.util.concurrent.TimeUnit

/**
 * Touch input through the real native window port (host build): map taps,
 * the direction pad, F + tap, "In what direction?" + tap, number_pad.
 * The dungeon is random, so each check looks for what must hold on any
 * map.  Token syntax: see [ScriptUi].
 */
class HeadlessTouchTest {
    private val lib = System.getProperty("nha.hostlib")?.let(::File)
    private val data = System.getProperty("nha.data")?.let(::File)

    @Before
    fun needs() {
        assumeTrue("host native library not built", lib?.isFile == true)
        assumeTrue("game data not prepared", data?.resolve("nhdat")?.isFile == true)
    }

    private fun play(tag: String, keys: String, rc: String = ""): List<String> {
        val dir = File(System.getProperty("java.io.tmpdir"), "nhfa-touch-" + System.nanoTime() + "/nethackdir")
        dir.mkdirs()
        data!!.listFiles()!!.forEach { it.copyRecursively(File(dir, it.name)) }
        if (rc.isNotEmpty()) File(dir, "nethackrc").appendText("\n$rc\n")
        val java = File(System.getProperty("java.home"), "bin/java").path
        val p = ProcessBuilder(
            java, "-cp", System.getProperty("java.class.path"),
            "ir.ahuracode.nethackfa.core.HostScript", lib!!.path, dir.path, "new", "Touch", keys,
        ).redirectErrorStream(true).start()
        val out = p.inputStream.bufferedReader(Charsets.UTF_8).readLines()
        assertTrue("game process timed out", p.waitFor(120, TimeUnit.SECONDS))
        val logDir = System.getProperty("nha.logdir")?.let(::File) ?: dir.parentFile
        logDir.mkdirs()
        File(logDir, "touch-$tag.log").writeText(out.joinToString("\n"), Charsets.UTF_8)
        assertTrue(out.takeLast(40).joinToString("\n"), out.last { it.startsWith("EXIT:") }.startsWith("EXIT: 0"))
        return out
    }

    private fun heroes(out: List<String>) = out.filter { it.startsWith("HERO: ") }.map { it.removePrefix("HERO: ") }
    private fun mode(line: String) = line.substringAfterLast("mode=").trim().toInt()
    private fun messages(out: List<String>) = out.filter { it.startsWith("MSG: ") }

    @Test
    fun directionPadMovesWithAndWithoutNumberPad() {
        // the 8 directions: from the up stairs at least one step is possible
        val pad = "[nm[lm[mn[ml[nn[ll[ln[nl"
        for ((tag, rc) in listOf("vikeys" to "", "numpad" to "OPTIONS=number_pad:1")) {
            val out = play("dpad-$tag", pad, rc)
            assertEquals(8, out.count { it.startsWith("DPAD:") })
            assertTrue("hero never moved ($tag): ${heroes(out)}", heroes(out).distinct().size > 1)
            // each press was one whole command (with number_pad on, a raw
            // 'k' would have started a kick and waited for its direction)
            assertTrue(heroes(out).toString(), heroes(out).size >= 9)
            assertTrue(out.none { it.contains("mode=") && mode(it) and Modes.DIR != 0 })
        }
    }

    @Test
    fun tapNextToHeroMovesOrActs() {
        // a tap on each neighbour at the command prompt: a click the core
        // turns into a move / attack / door action; the hero moves at least once
        val out = play("tap", "{nm{lm{mn{ml{nn{ll{ln{nl")
        val clicks = out.filter { it.startsWith("CLICK:") }
        assertEquals(8, clicks.size)
        assertTrue(clicks.all { mode(it) and Modes.CMD != 0 && Modes.base(mode(it)) == Modes.POS })
        assertTrue("hero never moved: ${heroes(out)}", heroes(out).distinct().size > 1)
    }

    @Test
    fun fightPrefixTakesATapAsItsDirection() {
        // F, then a tap east: the tap is the direction (no "prefix should be
        // followed by a movement command")
        val out = play("fight", "F{nmF{lm")
        val clicks = out.filter { it.startsWith("CLICK:") }
        assertEquals(2, clicks.size)
        assertTrue(clicks.toString(), clicks.all { mode(it) and Modes.DIR != 0 })
        assertTrue(messages(out).toString(), messages(out).none { it.contains("پیشوند") })
    }

    @Test
    fun directionQuestionTakesATapAndThePad() {
        // #chat (M-c): "In what direction?" arrives as a direction wait with
        // the question, answered by a tap, then by the direction pad
        val out = play("chat", "\u00e3{nm\u00e3[lm\u00e3.")
        val waits = out.filter { (it.startsWith("CLICK:") || it.startsWith("DPAD:") || it.startsWith("KEY: '.'")) }
        assertTrue(waits.toString(), waits.size == 3 && waits.all { mode(it) == (Modes.KEY or Modes.DIR) })
        assertTrue(messages(out).toString(), messages(out).none { it.contains("جهت عجیبی") })
        assertTrue("direction question went through yesNo", out.none { it.startsWith("YN:") && it.contains("به کدام سمت") })
    }

    @Test
    fun directionPadNeverAnswersAYesNoQuestion() {
        // "Really save? [yn]": a pad press (here ↗ would be 'u', ↖ 'y') is
        // ignored and the question is asked again
        val out = play("yn", "S[lm")
        val yn = out.filter { it.startsWith("YN:") && it.contains("[yn]") }
        assertTrue(yn.toString(), yn.size >= 2 && yn[0].endsWith("-> " + Keys.dir(-1, 0)) && yn[1].endsWith("-> y"))
    }

    @Test
    fun travelPicksTheTappedCell() {
        // _ then a tap: getpos() takes the tapped cell (a click in POS mode,
        // not a command), and the game goes on to the next command
        val out = play("travel", "_{nm")
        val click = out.single { it.startsWith("CLICK:") }
        assertEquals(Modes.POS, mode(click))
        assertTrue(out.count { it.startsWith("HERO:") } >= 2)
    }
}
