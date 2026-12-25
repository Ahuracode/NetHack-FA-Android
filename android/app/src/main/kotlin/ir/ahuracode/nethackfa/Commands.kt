package ir.ahuracode.nethackfa

import ir.ahuracode.nethackfa.core.Keys

/** A command-bar button: Persian label, the key it sends, long-press help. */
data class Command(val label: String, val keys: IntArray, val help: String) {
    constructor(label: String, key: Char, help: String) : this(label, intArrayOf(key.code), help)
}

object Commands {
    private fun ctrl(c: Char) = intArrayOf(Keys.ctrl(c))

    /** The common NetHack commands (default key bindings, number_pad off). */
    val bar: List<Command> = listOf(
        Command("حمله F", 'F', "F — حمله به یک جهت (بعد جهت را بزن یا روی هیولا بزن)"),
        Command("جستجو", 's', "s — جستجوی اطراف برای درهای مخفی و تله‌ها"),
        Command("استراحت", '.', ". — یک نوبت صبر کن"),
        Command("برداشتن", ',', ", — برداشتن چیزهای روی زمین"),
        Command("کوله", 'i', "i — نمایش کوله‌بار"),
        Command("خوردن", 'e', "e — خوردن"),
        Command("نوشیدن", 'q', "q — نوشیدن معجون"),
        Command("خواندن", 'r', "r — خواندن طومار یا کتاب"),
        Command("پوشیدن", 'W', "W — پوشیدن زره"),
        Command("درآوردن", 'T', "T — درآوردن زره"),
        Command("انگشتر", 'P', "P — دستکردن انگشتر یا گردن‌آویز"),
        Command("سلاح", 'w', "w — به دست گرفتن سلاح"),
        Command("انداختن", 'd', "d — انداختن یک چیز"),
        Command("پرتاب", 't', "t — پرتاب کردن"),
        Command("شلیک", 'f', "f — شلیک از تیردان"),
        Command("زاپ", 'z', "z — زدن عصای جادویی"),
        Command("جادو", 'Z', "Z — خواندن ورد"),
        Command("به‌کاربردن", 'a', "a — به کار بردن ابزار"),
        Command("باز کردن", 'o', "o — باز کردن در"),
        Command("بستن", 'c', "c — بستن در"),
        Command("لگد", ctrl('d'), "Ctrl-D — لگد زدن"),
        Command("پایین >", '>', "> — رفتن به طبقهٔ پایین"),
        Command("بالا <", '<', "< — رفتن به طبقهٔ بالا"),
        Command("سفر", '_', "_ — سفر به یک نقطه روی نقشه"),
        Command("نگاه اینجا", ':', ": — دیدن چیزهای همین خانه"),
        Command("این چیست؟", ';', "; — شناسایی یک خانهٔ نقشه"),
        Command("بیشتر #", intArrayOf('#'.code), "# — فرمان‌های بیشتر (دعا، نشستن، ...)"),
        Command("تکرار", ctrl('a'), "Ctrl-A — تکرار آخرین فرمان"),
        Command("پیام‌ها", ctrl('p'), "Ctrl-P — پیام‌های قبلی"),
        Command("ویژگی‌ها", ctrl('x'), "Ctrl-X — ویژگی‌ها و وضعیت قهرمان"),
        Command("گزینه‌ها", 'O', "O — گزینه‌های بازی"),
        Command("راهنما", '?', "? — راهنمای بازی"),
        Command("ذخیره", 'S', "S — ذخیره و خروج"),
    )

    /**
     * Directions laid out as on a keypad, row by row.  The letters are the
     * vi-keys for the labels only: the pad sends [ir.ahuracode.nethackfa.core.Keys.dir]
     * codes (see [dpadDelta]), which the native port maps to the current
     * key set, so the pad also works with number_pad on.
     */
    val dpad: List<List<Pair<String, Char>>> = listOf(
        listOf("↖" to 'y', "↑" to 'k', "↗" to 'u'),
        listOf("←" to 'h', "•" to '.', "→" to 'l'),
        listOf("↙" to 'b', "↓" to 'j', "↘" to 'n'),
    )

    /** (dx, dy) of a pad key: west is -1, north is -1, whatever the UI direction. */
    fun dpadDelta(k: Char): Pair<Int, Int> = when (k) {
        'y' -> -1 to -1; 'k' -> 0 to -1; 'u' -> 1 to -1
        'h' -> -1 to 0; 'l' -> 1 to 0
        'b' -> -1 to 1; 'j' -> 0 to 1; 'n' -> 1 to 1
        else -> 0 to 0
    }
}
