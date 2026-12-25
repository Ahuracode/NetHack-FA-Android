package ir.ahuracode.nethackfa.core

/**
 * Callbacks from the native window port (win/android/winandroid.c through
 * nha_jni.c).  All of them are called on the game thread, the thread that
 * called [NetHackNative.run]; the blocking ones ([waitKey], [yesNo],
 * [getLine], [selectMenu], blocking [showText]) must not return until the
 * player has answered.
 *
 * Text arrives as UTF-8 byte arrays (see [Utf8]); it is never reordered on
 * the native side, so a UI must lay it out with a bidi-aware text engine
 * (Android's TextView/StaticLayout).  The map is a grid of [MapCell]s and
 * always stays left to right.
 */
interface NativeUi {
    /** Whole map, [cols] x [rows] cells (row-major), cursor at ([curX],[curY]). */
    fun onMap(cells: IntArray, cols: Int, rows: Int, curX: Int, curY: Int)

    /** One message line for the message window. */
    fun onMessage(msg: ByteArray, attr: Int)

    /** The game cleared its message window (a new turn starts). */
    fun onClearMessages()

    /** Status lines; [hpPercent] is 0..100 or -1 when unknown. */
    fun onStatus(lines: Array<ByteArray>, hpPercent: Int)

    /**
     * Wait for a key.  [mode] is one of [Modes.KEY], [Modes.POS],
     * [Modes.MORE] possibly or-ed with [Modes.CMD] / [Modes.DIR].
     * Returns a key code (>= 0), [Keys.SAVE] / [Keys.HANGUP], or a map tap
     * encoded with [Keys.click].
     */
    fun waitKey(mode: Int, prompt: ByteArray?): Int

    /** A y/n style question; [choices] null means "any key". */
    fun yesNo(query: ByteArray, choices: ByteArray?, def: Int): Int

    /** A line of text (Persian or Latin), or null when cancelled. */
    fun getLine(prompt: ByteArray): ByteArray?

    /**
     * A menu.  [how] is [Menus.PICK_NONE], [Menus.PICK_ONE] or
     * [Menus.PICK_ANY].  [flags] hold [Menus.SELECTABLE] etc., [glyphs]
     * a [MapCell] for items that show an object symbol (0 otherwise).
     * Returns the indices of the chosen items, or null when cancelled.
     */
    fun selectMenu(
        prompt: ByteArray?, how: Int, texts: Array<ByteArray>,
        accels: IntArray, flags: IntArray, glyphs: IntArray,
    ): IntArray?

    /** A text window (help, inventory list, tombstone, ...). */
    fun showText(title: ByteArray?, lines: Array<ByteArray>, blocking: Boolean)

    /** Output outside any window (errors, "Be seeing you..."). */
    fun rawPrint(msg: ByteArray)

    /** The hero's name, once the game is running. */
    fun onPlayer(name: ByteArray)

    fun bell()
}

object Modes {
    const val KEY = 0
    const val POS = 1
    const val MORE = 2
    const val CMD = 0x10
    const val DIR = 0x20
    fun base(mode: Int) = mode and 0x0F
}

object Keys {
    const val SAVE = 0x10000
    const val HANGUP = 0x10001
    const val ESC = 27
    const val CLICK_1 = 1
    const val CLICK_2 = 2

    /** Click flag: run towards the tapped cell (Shift armed). */
    const val CLICK_RUN = 4

    /**
     * Direction-pad codes (winandroid.h NHA_KEY_DIR): the native port turns
     * them into the movement key of the current key set, so the pad works
     * with number_pad on or off, and never answers a y/n question.
     */
    const val DIR = 0x10100
    const val DIR_RUN = 0x10

    /** Encode a map tap for [NativeUi.waitKey]. */
    fun click(x: Int, y: Int, mod: Int): Int = -(1 + (x or (y shl 8) or (mod shl 16)))

    /** Direction-pad code for ([dx],[dy]) in -1..1; (0,0) is "self" / rest. */
    fun dir(dx: Int, dy: Int, run: Boolean = false): Int =
        DIR or (dx.coerceIn(-1, 1) + 1) or ((dy.coerceIn(-1, 1) + 1) shl 2) or (if (run) DIR_RUN else 0)

    fun isDir(k: Int): Boolean = k in DIR until DIR + 0x20

    fun isClick(k: Int): Boolean = k < 0

    fun ctrl(c: Char): Int = c.code and 0x1F
}

object Menus {
    const val PICK_NONE = 0
    const val PICK_ONE = 1
    const val PICK_ANY = 2
    const val SELECTABLE = 1
    const val PRESELECTED = 2
    const val HEADING = 4
    fun attr(flags: Int) = (flags shr 8) and 0xFF
    fun hasColor(flags: Int) = (flags and (1 shl 20)) != 0
    fun color(flags: Int) = (flags shr 16) and 0xF
}

/** Decoding of the packed map cells (see winandroid.h). */
object MapCell {
    fun codePoint(cell: Int) = cell and 0x1FFFFF
    fun color(cell: Int) = (cell ushr 21) and 0xF
    fun inverse(cell: Int) = (cell and (1 shl 25)) != 0
    fun underline(cell: Int) = (cell and (1 shl 26)) != 0
    fun hero(cell: Int) = (cell and (1 shl 27)) != 0
    fun text(cell: Int): String = String(Character.toChars(codePoint(cell).coerceAtLeast(32)))

    /** NetHack's 16 colors (CLR_BLACK .. CLR_WHITE) as ARGB for a dark background. */
    val PALETTE = intArrayOf(
        0xFF5A5A5A.toInt(), // black (shown dark gray, like WC2_DARKGRAY)
        0xFFC62828.toInt(), // red
        0xFF2E9D32.toInt(), // green
        0xFF9C6B30.toInt(), // brown
        0xFF3F6FE0.toInt(), // blue
        0xFFB33DC6.toInt(), // magenta
        0xFF00A5B5.toInt(), // cyan
        0xFFBDBDBD.toInt(), // gray
        0xFFBDBDBD.toInt(), // no color
        0xFFFF8F00.toInt(), // orange
        0xFF76FF03.toInt(), // bright green
        0xFFFFEB3B.toInt(), // yellow
        0xFF82B1FF.toInt(), // bright blue
        0xFFFF80AB.toInt(), // bright magenta
        0xFF84FFFF.toInt(), // bright cyan
        0xFFFFFFFF.toInt(), // white
    )
}

object Utf8 {
    fun decode(b: ByteArray?): String = if (b == null) "" else String(b, Charsets.UTF_8)
    fun encode(s: String): ByteArray = s.toByteArray(Charsets.UTF_8)

    /** True when the text holds Arabic-script (Persian) letters. */
    fun hasPersian(s: String): Boolean = s.any { it in '\u0600'..'\u06FF' || it in '\uFB50'..'\uFDFF' || it in '\uFE70'..'\uFEFF' }
}

/** Choices of a y/n question. */
object YnChoices {
    private val bracket = Regex("""\[([^\[\]]{1,60})]\s*(\(.\))?\s*$""")

    /**
     * Choices shown at the end of a prompt ("... [ynaq] (y)") for questions
     * asked with "any key" (the core validates the answer itself).
     * Ranges like "a-e" are expanded; "or ?*" style suffixes are dropped.
     */
    fun fromPrompt(prompt: String): String {
        val m = bracket.find(prompt) ?: return ""
        val raw = m.groupValues[1].substringBefore(" or ").substringBefore(" یا ").replace(" ", "")
        val sb = StringBuilder()
        var i = 0
        while (i < raw.length) {
            if (i + 2 < raw.length && raw[i + 1] == '-') {
                for (c in raw[i]..raw[i + 2]) sb.append(c)
                i += 3
            } else {
                sb.append(raw[i]); i++
            }
        }
        return sb.toString().filter { it.code in 33..126 }
    }
}
