#!/bin/sh
# NetHack-FA for Android: host-side preparation.
#
#   sys/android/prepare-data.sh [ASSET_OUT_DIR]
#
# 1. fetches Lua 5.4.8 into lib/lua-5.4.8 (checksum from submodules/CHKSUMS)
#    unless it is already there; the native build (CMakeLists.txt) needs it;
# 2. does the regular Unix host build of the game with NH_L10N=1
#    (sys/unix/hints/linux.500) to run makedefs, the Lua level files and
#    dlb, exactly like the Linux CI job does;
# 3. copies the platform-independent data into ASSET_OUT_DIR/nethackdir
#    (default: android/app/build/generated/nhassets/nethackdir):
#    nhdat, symbols, license, nhl10n-fa.mo (compiled from localization/fa),
#    plus the Android sysconf and default nethackrc, and a data.version
#    stamp the app uses to know when to re-extract.  Fonts are added to the
#    APK straight from fonts/ by Gradle.
#
# Needs: cc, make, python3, curl, ncurses headers (libncurses-dev) - the
# host build includes the tty port.  Outputs are git-ignored build files.
set -e
TOP=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:-$TOP/android/app/build/generated/nhassets}
JOBS=${JOBS:-$( (nproc || echo 2) 2>/dev/null)}
cd "$TOP"

if [ ! -f lib/lua-5.4.8/src/lua.h ]; then
    ( cd sys/unix && sh setup.sh hints/linux.500 >/dev/null )
    make fetch-lua
fi
test -f lib/lua-5.4.8/src/lua.h

if [ ! -f dat/nhdat ] || [ "${NHA_REBUILD_DATA:-0}" = 1 ] \
   || [ -n "$(find dat localization src -newer dat/nhdat \( -name '*.lua' -o -name '*.po' -o -name '*.txt' -o -name 'makedefs.c' \) 2>/dev/null | head -1)" ]; then
    ( cd sys/unix && sh setup.sh hints/linux.500 >/dev/null )
    # Lua's own Makefile is not safe for parallel make: build it first
    make WANT_WIN_TTY=1 NH_L10N=1 PREFIX="$TOP/build-host" lua_support
    make -j"$JOBS" WANT_WIN_TTY=1 NH_L10N=1 PREFIX="$TOP/build-host" all
fi
test -f dat/nhdat

D="$OUT/nethackdir"
rm -rf "$D"
mkdir -p "$D"
cp dat/nhdat dat/symbols dat/license "$D/"
python3 tools/l10n/compile.py -o "$D/nhl10n-fa.mo" localization/fa/*.po
cp sys/android/sysconf "$D/sysconf"
cp sys/android/nethackrc "$D/nethackrc"
( cd "$D" && cat nhdat symbols license nhl10n-fa.mo sysconf nethackrc \
    | (sha256sum 2>/dev/null || shasum -a 256) | cut -c1-16 ) > "$D/data.version"
echo "NetHack-FA data ready in $D ($(cat "$D/data.version"))"
ls -l "$D"
