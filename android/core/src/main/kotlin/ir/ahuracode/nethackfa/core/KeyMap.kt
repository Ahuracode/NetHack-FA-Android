package ir.ahuracode.nethackfa.core

/**
 * Keyboard helpers shared by the app and its tests.
 *
 * A Persian (ISIRI 9147 / standard Android Persian) keyboard types Persian
 * letters where NetHack expects Latin command keys.  While the game waits
 * for a command or a menu letter, the app maps a Persian letter to the
 * Latin key at the same position, like the Windows port of NetHack-FA
 * does; text entry (names, wishes, engravings) keeps the Persian text.
 */
object KeyMap {
    private val faToLatin: Map<Char, Char> = buildMap {
        val fa = "ضصثقفغعهخحجچشسیبلاتنمکگظطزرذدپو"
        val en = "qwertyuiop[]asdfghjkl;'zxcvbnm,"
        // the standard layout: ض=q ص=w ث=e ق=r ف=t غ=y ع=u ه=i خ=o ح=p ج=[ چ=]
        // ش=a س=s ی=d ب=f ل=g ا=h ت=j ن=k م=l ک=; گ=' ظ=z ط=x ز=c ر=v ذ=b د=n پ=m و=,
        for (i in fa.indices) put(fa[i], en[i])
        put('ي', 'd'); put('ك', ';'); put('ئ', 'm'); put('ژ', 'C')
        put('۰', '0'); put('۱', '1'); put('۲', '2'); put('۳', '3'); put('۴', '4')
        put('۵', '5'); put('۶', '6'); put('۷', '7'); put('۸', '8'); put('۹', '9')
        put('،', ','); put('؟', '?'); put('٫', '.')
    }

    /** Latin command key for a typed character (identity for ASCII). */
    fun commandKey(c: Char): Int? = when {
        c.code in 1..0x7F -> c.code
        else -> faToLatin[c]?.code
    }

    /** vi-keys for the 8 directions, indexed by (dx+1) + 3*(dy+1); center '.'. */
    private val dirKeys = charArrayOf('y', 'k', 'u', 'h', '.', 'l', 'b', 'j', 'n')

    fun directionKey(dx: Int, dy: Int): Char =
        dirKeys[(dx.coerceIn(-1, 1) + 1) + 3 * (dy.coerceIn(-1, 1) + 1)]

    /** Direction key from the hero at ([hx],[hy]) towards a tapped cell. */
    fun directionTowards(hx: Int, hy: Int, tx: Int, ty: Int): Char {
        val dx = tx - hx
        val dy = ty - hy
        if (dx == 0 && dy == 0) return '.'
        // snap to the nearest of the 8 directions
        val ax = Math.abs(dx).toDouble()
        val ay = Math.abs(dy).toDouble()
        val sx = if (ax >= ay / 2.414) Integer.signum(dx) else 0
        val sy = if (ay >= ax / 2.414) Integer.signum(dy) else 0
        return directionKey(sx, sy)
    }
}
