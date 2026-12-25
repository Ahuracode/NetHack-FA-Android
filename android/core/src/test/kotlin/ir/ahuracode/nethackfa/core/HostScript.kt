package ir.ahuracode.nethackfa.core

import java.io.File

/**
 * A scripted, headless player for the real native window port, run on a
 * desktop JVM against the host build of libnethackfa (same C sources and
 * JNI glue as the APK).  Used by [HeadlessGameTest] in a child JVM, because
 * the game core runs once per process.
 *
 *   HostScript <libpath> <dataDir> new|restore <name> <keys>
 *
 * Prints one event per line (MSG:, STATUS:, MENU:, YN:, LINE:, TEXT:,
 * MAP:, PLAYER:, EXIT:) for the test to check.  When the scripted keys
 * run out at a command prompt it answers with [Keys.SAVE], like the app
 * does when it goes to the background.
 *
 * Touch input in the keys, each followed by two offset letters relative
 * to the hero ('m' = 0, 'n' = +1, 'l' = -1): '{' a map tap, '}' a long
 * press, '|' a tap with Shift (run), '[' a direction-pad press, ']' a
 * direction-pad press with Shift.  At a command prompt it prints
 * HERO: x,y (the map cursor).
 */
class ScriptUi(private val name: String, keys: String) : NativeUi {
    private val keys = ArrayDeque(keys.toList())
    var lastMap: IntArray? = null
    var cols = 0
    var rows = 0
    var commandWaits = 0
    private var moreCount = 0
    private var heroX = 0
    private var heroY = 0

    private fun offset(): Int = (keys.removeFirstOrNull() ?: 'm') - 'm'

    /** A touch token ('{', '}', '|', '[', ']') as the app would send it, else null. */
    private fun touch(k: Char, mode: Int): Int? {
        if (k !in "{}|[]") return null
        val dx = offset()
        val dy = offset()
        return when (k) {
            '[', ']' -> {
                out("DPAD", "$dx,$dy run=${k == ']'} mode=$mode")
                Keys.dir(dx, dy, k == ']')
            }
            else -> {
                out("CLICK", "hero=$heroX,$heroY at ${heroX + dx},${heroY + dy} kind=$k mode=$mode")
                TouchInput.mapTap(mode, heroX + dx, heroY + dy, k == '}', k == '|')
            }
        }
    }

    private fun out(tag: String, s: String) {
        println("$tag: " + s.replace('\n', ' '))
        System.out.flush()
    }

    override fun onMap(cells: IntArray, cols: Int, rows: Int, curX: Int, curY: Int) {
        lastMap = cells; this.cols = cols; this.rows = rows
        heroX = curX; heroY = curY
    }

    override fun onMessage(msg: ByteArray, attr: Int) = out("MSG", Utf8.decode(msg))
    override fun onClearMessages() {}
    override fun onStatus(lines: Array<ByteArray>, hpPercent: Int) =
        out("STATUS", lines.joinToString(" | ") { Utf8.decode(it) } + " | hp%=" + hpPercent)

    override fun waitKey(mode: Int, prompt: ByteArray?): Int {
        if (Modes.base(mode) == Modes.MORE) {
            if (++moreCount > 500) return Keys.HANGUP
            return ' '.code
        }
        if ((mode and Modes.CMD) != 0) {
            commandWaits++
            dumpMap()
            out("HERO", "$heroX,$heroY")
            if (keys.isEmpty()) {
                out("KEY", "SAVE")
                return Keys.SAVE
            }
        }
        val k = keys.removeFirstOrNull() ?: return Keys.HANGUP
        touch(k, mode)?.let { return it }
        out("KEY", "'" + k + "' mode=" + mode)
        return k.code
    }

    override fun yesNo(query: ByteArray, choices: ByteArray?, def: Int): Int {
        val q = Utf8.decode(query)
        val ch = Utf8.decode(choices)
        val inPrompt = YnChoices.fromPrompt(q)
        val ans = when {
            ch.isNotEmpty() && keys.firstOrNull() == '[' -> {
                keys.removeFirst()
                val dx = offset()
                val dy = offset()
                out("YNDPAD", "$dx,$dy")
                Keys.dir(dx, dy)
            }
            ch.isEmpty() && inPrompt.contains('y') -> 'y'.code
            ch.isEmpty() -> keys.removeFirstOrNull()?.code ?: Keys.ESC
            ch.contains('y') -> 'y'.code
            def != 0 -> def
            else -> Keys.ESC
        }
        out("YN", "$q [$ch] -> " + (if (ans in 32..126) ans.toChar() else ans))
        return ans
    }

    override fun getLine(prompt: ByteArray): ByteArray? {
        val p = Utf8.decode(prompt)
        out("LINE", p)
        return if (p.isNotBlank() && commandWaits == 0) Utf8.encode(name) else null
    }

    override fun selectMenu(
        prompt: ByteArray?, how: Int, texts: Array<ByteArray>,
        accels: IntArray, flags: IntArray, glyphs: IntArray,
    ): IntArray? {
        out("MENU", "how=$how prompt=" + Utf8.decode(prompt) + " items=" + texts.size)
        texts.forEachIndexed { i, t ->
            out("ITEM", (if (accels[i] != 0) accels[i].toChar() + " - " else "    ") + Utf8.decode(t))
        }
        if (how == Menus.PICK_ONE) {
            // decline the tutorial (no saving inside it), else the first item
            val tut = Utf8.decode(prompt).contains("آموزش")
            val n = accels.indexOfFirst { it == 'n'.code }
            if (tut && n >= 0) return intArrayOf(n)
            val i = flags.indexOfFirst { (it and Menus.SELECTABLE) != 0 }
            return if (i >= 0) intArrayOf(i) else null
        }
        return IntArray(0)
    }

    override fun showText(title: ByteArray?, lines: Array<ByteArray>, blocking: Boolean) {
        out("TEXT", Utf8.decode(title) + " (" + lines.size + " lines)")
        lines.forEach { out("TEXTLINE", Utf8.decode(it)) }
    }

    override fun rawPrint(msg: ByteArray) = out("RAW", Utf8.decode(msg))
    override fun onPlayer(name: ByteArray) = out("PLAYER", Utf8.decode(name))
    override fun bell() {}

    fun dumpMap() {
        val m = lastMap ?: return
        val sb = StringBuilder()
        for (y in 0 until rows) {
            val row = StringBuilder()
            for (x in 0 until cols) row.append(MapCell.text(m[y * cols + x]))
            if (row.isNotBlank()) sb.append("MAP: ").append(row.trimEnd()).append('\n')
        }
        print(sb)
    }
}

object HostScript {
    @JvmStatic
    fun main(args: Array<String>) {
        val (lib, dataDir, mode, name) = args
        val keys = if (args.size > 4) args[4] else ""
        NetHackNative.load(lib)
        println("VERSION: " + NetHackNative.version())
        val ui = ScriptUi(name, keys)
        val gameArgs = if (mode == "restore") arrayOf("-u", name) else emptyArray()
        val st = NetHackNative.run(File(dataDir).absolutePath, ui, gameArgs)
        println("EXIT: $st commandWaits=${ui.commandWaits}")
    }
}
