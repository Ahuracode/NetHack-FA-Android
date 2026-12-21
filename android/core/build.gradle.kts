plugins {
    id("org.jetbrains.kotlin.jvm")
}

kotlin { jvmToolchain(17) }

dependencies {
    testImplementation("junit:junit:4.13.2")
}

val nhTop: File = rootDir.parentFile
val hostNativeDir = layout.buildDirectory.dir("host-native")

/**
 * The game core + Android window port + JNI glue built for this machine
 * (sys/android/CMakeLists.txt with -DNHA_HOST=ON), so the JVM tests drive
 * the same C code as the APK.  Needs cmake, a C compiler and a JDK.
 */
val hostNative by tasks.registering(Exec::class) {
    group = "nethack"
    description = "Builds libnethackfa for the host (headless tests)"
    dependsOn(rootProject.tasks.named("prepareNetHackData")) // fetches Lua
    val dir = hostNativeDir.get().asFile
    inputs.dir(File(nhTop, "src"))
    inputs.dir(File(nhTop, "include"))
    inputs.dir(File(nhTop, "win/android"))
    inputs.file(File(nhTop, "sys/android/CMakeLists.txt"))
    outputs.dir(dir)
    workingDir = nhTop
    val javaHome = System.getProperty("java.home")
    commandLine(
        "sh", "-c",
        "cmake -S sys/android -B '${dir.path}' -DNHA_HOST=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo " +
            "-DJAVA_HOME='$javaHome' >/dev/null && cmake --build '${dir.path}' -j 2",
    )
}

tasks.test {
    dependsOn(hostNative)
    systemProperty("nha.hostlib", hostNativeDir.get().file("libnethackfa.so").asFile.path)
    systemProperty(
        "nha.data",
        rootProject.layout.buildDirectory.dir("nhassets/nethackdir").get().asFile.path,
    )
    systemProperty("nha.logdir", layout.buildDirectory.dir("headless-logs").get().asFile.path)
    testLogging { events("passed", "failed", "skipped"); showStandardStreams = false }
}
