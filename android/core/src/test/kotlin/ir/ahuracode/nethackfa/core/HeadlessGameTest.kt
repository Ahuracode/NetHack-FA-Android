package ir.ahuracode.nethackfa.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.io.File
import java.util.concurrent.TimeUnit

/**
 * Plays NetHack-FA headlessly through the real Android window port and JNI
 * glue, built for the host (core:hostNative).  Skipped when the host
 * library or the prepared data are missing.
 */
class HeadlessGameTest {
    private val lib = System.getProperty("nha.hostlib")?.let(::File)
    private val data = System.getProperty("nha.data")?.let(::File)

    private fun runScript(dir: File, mode: String, name: String, keys: String): List<String> {
        val java = File(System.getProperty("java.home"), "bin/java").path
        val pb = ProcessBuilder(
            java, "-cp", System.getProperty("java.class.path"),
            "ir.ahuracode.nethackfa.core.HostScript",
            lib!!.path, dir.path, mode, name, keys,
        ).redirectErrorStream(true)
        val p = pb.start()
        val out = p.inputStream.bufferedReader(Charsets.UTF_8).readLines()
        assertTrue("game process timed out", p.waitFor(120, TimeUnit.SECONDS))
        val logDir = System.getProperty("nha.logdir")?.let(::File) ?: dir.parentFile
        logDir.mkdirs()
        val log = File(logDir, "headless-$mode.log")
        log.writeText(out.joinToString("\n"), Charsets.UTF_8)
        return out
    }

    private fun freshDataDir(): File {
        val dir = File(System.getProperty("java.io.tmpdir"), "nhfa-headless-" + System.nanoTime() + "/nethackdir")
        dir.mkdirs()
        data!!.listFiles()!!.forEach { it.copyTo(File(dir, it.name)) }
        return dir
    }

    @Test
    fun newGameThenSaveThenRestore() {
        assumeTrue("host native library not built", lib?.isFile == true)
        assumeTrue("game data not prepared", data?.resolve("nhdat")?.isFile == true)
        val dir = freshDataDir()
        val name = "آزمون"

        // 1. new game: name in Persian, random character, some turns, then
        //    the app's save request at the command prompt.
        val out1 = runScript(dir, "new", name, "s".repeat(10) + "hjkl" + "20s" + "i")
        val exit1 = out1.last { it.startsWith("EXIT:") }
        assertTrue(out1.joinToString("\n").takeLast(3000), exit1.startsWith("EXIT: 0"))
        val msgs = out1.filter { it.startsWith("MSG:") }
        assertTrue("no Persian message: $msgs", msgs.any { Utf8.hasPersian(it) })
        val status = out1.filter { it.startsWith("STATUS:") }
        assertTrue("no status", status.isNotEmpty())
        assertTrue("status not Persian: ${status.last()}", Utf8.hasPersian(status.last()))
        assertTrue("hero not on map", out1.any { it.startsWith("MAP:") && it.contains('@') })
        assertTrue("player name not reported", out1.contains("PLAYER: $name"))
        val saves = dir.resolve("save").listFiles().orEmpty()
        assertEquals("one save file expected: ${saves.toList()}", 1, saves.size)

        // 2. restore the same hero in a new process, move, save again.
        val out2 = runScript(dir, "restore", name, "s".repeat(5))
        assertTrue(out2.joinToString("\n").takeLast(3000), out2.last { it.startsWith("EXIT:") }.startsWith("EXIT: 0"))
        assertTrue("no character selection on restore", out2.none { it.startsWith("MENU:") && it.contains("how=1") })
        assertTrue("hero not on map after restore", out2.any { it.startsWith("MAP:") && it.contains('@') })
        assertEquals(1, dir.resolve("save").listFiles().orEmpty().size)
    }
}
