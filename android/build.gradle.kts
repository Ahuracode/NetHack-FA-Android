plugins {
    id("com.android.application") version "8.7.3" apply false
    id("org.jetbrains.kotlin.android") version "2.0.21" apply false
    id("org.jetbrains.kotlin.jvm") version "2.0.21" apply false
}

/** Repository root (NetHack-FA sources). */
val nhTop: File = rootDir.parentFile

/**
 * Host-side data: Lua download, makedefs, Lua level files, dlb archive and
 * the Persian catalog (sys/android/prepare-data.sh).  Shared by the app
 * (APK assets) and core (headless tests).
 */
val prepareNetHackData by tasks.registering(Exec::class) {
    group = "nethack"
    description = "Builds the NetHack-FA data files (nhdat, nhl10n-fa.mo, ...)"
    val out = layout.buildDirectory.dir("nhassets")
    inputs.dir(File(nhTop, "dat"))
    inputs.dir(File(nhTop, "localization"))
    inputs.dir(File(nhTop, "src"))
    inputs.file(File(nhTop, "sys/android/prepare-data.sh"))
    inputs.file(File(nhTop, "sys/android/sysconf"))
    inputs.file(File(nhTop, "sys/android/nethackrc"))
    outputs.dir(out)
    workingDir = nhTop
    commandLine("sh", "sys/android/prepare-data.sh", out.get().asFile.absolutePath)
}
