package ir.ahuracode.nethackfa

import android.content.Context
import java.io.File

/**
 * Copies the NetHack data files (APK assets/nethackdir, built by
 * sys/android/prepare-data.sh) into the app's private files directory on
 * first run and whenever the data changes (data.version).  The player's
 * own files are never touched: save/, record, logfile, and nethackrc once
 * it exists.
 */
object DataInstaller {
    private val keepIfPresent = setOf("nethackrc")

    fun dataDir(ctx: Context): File = File(ctx.filesDir, "nethackdir")

    fun ensure(ctx: Context): File {
        val dir = dataDir(ctx)
        dir.mkdirs()
        File(dir, "save").mkdirs()
        val am = ctx.assets
        val shipped = am.open("nethackdir/data.version").bufferedReader().use { it.readText().trim() }
        val stamp = File(dir, "data.version")
        val installed = if (stamp.isFile) stamp.readText().trim() else ""
        if (shipped != installed) {
            for (name in am.list("nethackdir").orEmpty()) {
                val out = File(dir, name)
                if (name in keepIfPresent && out.exists()) continue
                val tmp = File(dir, "$name.tmp")
                am.open("nethackdir/$name").use { inp -> tmp.outputStream().use { inp.copyTo(it) } }
                if (!tmp.renameTo(out)) throw java.io.IOException("cannot install $name")
            }
        }
        return dir
    }

    /** Save file of a hero (unix naming: <uid><name>[.gz]), if any. */
    fun hasSave(ctx: Context, name: String): Boolean {
        val save = File(dataDir(ctx), "save")
        return save.listFiles().orEmpty().any {
            val n = it.name.removeSuffix(".gz")
            n.endsWith(name) && n.dropLast(name.length).all { c -> c.isDigit() }
        }
    }
}
