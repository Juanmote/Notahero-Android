#!/bin/bash
# Compila SDL2, gl4es (con parche) y OpenAL para arm64 Android. Uso: build_deps.sh <dir_salida>
set -e
OUT=$(realpath -m "${1:-deps}"); mkdir -p "$OUT/src" "$OUT/libs"
NDK=${ANDROID_NDK_HOME:?falta ANDROID_NDK_HOME}
TC="-DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -G Ninja"
HERE=$(cd "$(dirname "$0")/.." && pwd)
cd "$OUT/src"
[ -d sdl2 ]   || git clone --depth 1 -b release-2.30.9 https://github.com/libsdl-org/SDL sdl2
[ -d openal ] || git clone --depth 1 -b 1.23.1 https://github.com/kcat/openal-soft openal
if [ ! -d gl4es ]; then
  git clone https://github.com/ptitSeb/gl4es gl4es
  (cd gl4es && git checkout 8b1a3da5d2331d0f88b70be25963182d46eed857 && git apply "$HERE/patches/gl4es-hardext-fallback.patch")
fi
cmake -S sdl2 -B b-sdl2 $TC -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF
ninja -C b-sdl2
cmake -S gl4es -B b-gl4es $TC -DANDROID=ON -DUSE_ANDROID_LOG=ON
ninja -C b-gl4es
cmake -S openal -B b-openal $TC -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_TESTS=OFF -DALSOFT_INSTALL=OFF
ninja -C b-openal
cp b-sdl2/libSDL2.so b-openal/libopenal.so "$OUT/libs/"
cp gl4es/lib/libGL.so.1 "$OUT/libs/libGL.so" && patchelf --set-soname libGL.so "$OUT/libs/libGL.so"
echo "SDL2_INCLUDE=\"$OUT/src/b-sdl2/include-config-release/SDL2;$OUT/src/sdl2/include\"" > "$OUT/paths.env"
echo DEPS_OK
