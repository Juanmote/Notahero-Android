#!/bin/bash
# Proceso completo: recomp del binario de Linux -> libmain.so -> APK
# Uso: scripts/build_apk_all.sh /ruta/a/bin64/Chowdren
set -e
BIN=$(realpath "${1:?ruta a bin64/Chowdren}")
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
[ -f deps/libs/libGL.so ] || scripts/build_deps.sh deps
source deps/paths.env
NCHUNKS=128 python3 tools/recomp.py "$BIN" gen
python3 tools/gen_imports.py "$BIN" gen
cmake -S android -B build-android -G Ninja -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  "-DSDL2_INCLUDE=$SDL2_INCLUDE" -DDEPS_LIBDIR=$ROOT/deps/libs
ninja -C build-android
SDL_JAVA=$ROOT/deps/src/sdl2/android-project/app/src/main/java LIBS=$ROOT/deps/libs MAINSO=$ROOT/build-android/libmain.so bash android/build_apk.sh
ls -la android/out/NotAHero.apk
