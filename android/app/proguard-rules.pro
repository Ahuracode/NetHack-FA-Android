# JNI: the native window port calls these by name (win/android/nha_jni.c)
-keep class ir.ahuracode.nethackfa.core.NativeUi { *; }
-keep class * implements ir.ahuracode.nethackfa.core.NativeUi { *; }
-keep class ir.ahuracode.nethackfa.core.NetHackNative { *; }
