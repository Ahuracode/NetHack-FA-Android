import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

val nhTop: File = rootDir.parentFile
val localProps = Properties().apply {
    val f = rootProject.file("local.properties")
    if (f.isFile) f.inputStream().use { load(it) }
}
fun prop(name: String): String? =
    (project.findProperty(name) as String?) ?: localProps.getProperty(name) ?: System.getenv(name.uppercase().replace('.', '_'))

android {
    namespace = "ir.ahuracode.nethackfa"
    compileSdk = 35
    // NDK r27c; a different NDK install can be given with -Pnha.ndkPath=...
    ndkVersion = "27.2.12479018"
    prop("nha.ndkPath")?.let { ndkPath = it }

    defaultConfig {
        applicationId = "ir.ahuracode.nethackfa"
        minSdk = 24
        targetSdk = 35
        versionCode = 1
        versionName = "5.0.0-fa.android.1"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64") }
        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=none")
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = File(nhTop, "sys/android/CMakeLists.txt")
        }
    }

    signingConfigs {
        // Release signing from the environment / gradle properties
        // (CI: repository secrets), else the debug key (see README).
        create("release") {
            val ks = prop("nha.keystore")
            if (ks != null && File(ks).isFile) {
                storeFile = File(ks)
                storePassword = prop("nha.keystorePassword")
                keyAlias = prop("nha.keyAlias")
                keyPassword = prop("nha.keyPassword") ?: prop("nha.keystorePassword")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            val rel = signingConfigs.getByName("release")
            signingConfig = if (rel.storeFile != null) rel else signingConfigs.getByName("debug")
        }
    }

    sourceSets["main"].assets.srcDirs(
        rootProject.layout.buildDirectory.dir("nhassets"),
        layout.buildDirectory.dir("generated/fontassets"),
    )

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    packaging { jniLibs { useLegacyPackaging = false } }
    testOptions {
        unitTests {
            isIncludeAndroidResources = true
            all {
                // the UI test drives the real game core built for the host
                it.dependsOn(":core:hostNative")
                it.systemProperty(
                    "nha.hostlib",
                    project(":core").layout.buildDirectory.file("host-native/libnethackfa.so").get().asFile.path,
                )
                it.maxHeapSize = "1g"
            }
        }
    }
    lint { abortOnError = false; checkReleaseBuilds = false }
}

/** Vazirmatn from the repository's fonts/ directory, as APK assets. */
val copyFonts by tasks.registering(Copy::class) {
    from(File(nhTop, "fonts")) { include("*.ttf", "OFL.txt") }
    into(layout.buildDirectory.dir("generated/fontassets/fonts"))
}

tasks.named("preBuild") {
    dependsOn(rootProject.tasks.named("prepareNetHackData"), copyFonts)
}

dependencies {
    implementation(project(":core"))
    testImplementation("junit:junit:4.13.2")
}
