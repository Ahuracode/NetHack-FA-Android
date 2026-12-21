package ir.ahuracode.nethackfa.core

/**
 * Entry points of libnethackfa.so (win/android/nha_jni.c).
 *
 * The game keeps global state in C, so [run] works once per process: the
 * app starts a fresh process for every game (after a save, a death or a
 * quit).
 */
object NetHackNative {
    @Volatile
    private var loaded = false

    /** Loads libnethackfa (System.loadLibrary on Android, a path on a host). */
    @JvmStatic
    fun load(path: String? = null) {
        if (loaded) return
        if (path != null) System.load(path) else System.loadLibrary("nethackfa")
        loaded = true
    }

    /**
     * Runs the game until it ends.  [dataDir] holds the extracted data
     * files and the save directory.  [args] are NetHack command line
     * arguments (for example "-u", name).  Returns the game's exit status.
     */
    @JvmStatic
    external fun run(dataDir: String, ui: NativeUi, args: Array<String>): Int

    @JvmStatic
    external fun version(): String
}
