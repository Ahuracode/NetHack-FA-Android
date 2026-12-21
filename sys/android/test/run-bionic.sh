#!/bin/sh
# Run the APK's arm64 libnethackfa.so on a real Android (bionic) userspace
# without an emulator, on an aarch64 Linux machine (needs sudo for chroot).
#
#   sys/android/test/run-bionic.sh <app.apk> <android-system-root> [keys]
#
# <android-system-root> holds system/bin/linker64 and system/lib64/{libc,
# libm,libdl,liblog,libz,libc++,ld-android}.so taken from an arm64 Android
# system image (for example system-images;android-28;default;arm64-v8a:
# system.img is GPT, partition 1 is ext4; extract with debugfs "dump").
# fakejni.c (built with the NDK) stands in for the Java VM.  Plays a new
# game with a Persian hero name, saves, then restores it in a new process.
set -e
APK=$1; R=$2; KEYS=${3:-sssshjkl20s}
TOP=$(cd "$(dirname "$0")/../../.." && pwd)
NDK=${ANDROID_NDK_HOME:-$TOP/../android-ndk-r27c}
CC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android24-clang
mkdir -p "$R/t" "$R/proc" "$R/dev"
$CC -O1 -Wall "$TOP/sys/android/test/fakejni.c" -o "$R/t/fakejni" -ldl
unzip -o -j -q "$APK" lib/arm64-v8a/libnethackfa.so -d "$R/t"
sudo rm -rf "$R/t/d"; mkdir -p "$R/t/d"
unzip -o -j -q "$APK" 'assets/nethackdir/*' -d "$R/t/d"
mountpoint -q "$R/proc" || sudo mount --bind /proc "$R/proc"
mountpoint -q "$R/dev" || sudo mount --bind /dev "$R/dev"
sudo chroot "$R" /t/fakejni /t/libnethackfa.so /t/d new 'آزمون' "$KEYS" > bionic-new.log 2>&1
sudo chroot "$R" /t/fakejni /t/libnethackfa.so /t/d restore 'آزمون' ss > bionic-restore.log 2>&1
grep -q '^EXIT: 0' bionic-new.log && grep -q '^PLAYER: آزمون' bionic-new.log
grep -q '^EXIT: 0' bionic-restore.log && ! grep -q '^MENU: how=1' bionic-restore.log
echo "bionic run OK (logs: bionic-new.log, bionic-restore.log)"
