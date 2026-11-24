#!/bin/bash
# Compilación completa sin GitHub Actions (sesiones de Claude o cualquier Linux x86-64).
# Descarga el NDK r27c y las herramientas del SDK de dl.google.com en ~/sdk la primera vez.
# Uso: scripts/build_local.sh   (deja la APK en android/out/NotAHero.apk, firmada con android/debug.keystore)
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
S=${SDK_DIR:-$HOME/sdk}
mkdir -p "$S"
if [ ! -d "$S/android-ndk-r27c" ]; then
  (cd "$S" && curl -sL -o ndk.zip https://dl.google.com/android/repository/android-ndk-r27c-linux.zip && unzip -q ndk.zip && rm ndk.zip)
fi
if [ ! -d "$S/build-tools/35.0.0" ]; then
  (cd "$S" && curl -sL -o clt.zip https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip \
    && unzip -q clt.zip && mkdir -p cmdline-tools/latest && mv cmdline-tools/bin cmdline-tools/lib cmdline-tools/NOTICE.txt cmdline-tools/source.properties cmdline-tools/latest/ \
    && yes | cmdline-tools/latest/bin/sdkmanager --sdk_root="$S" "build-tools;35.0.0" "platforms;android-34" > /dev/null)
fi
pip install -q --break-system-packages capstone==5.0.9 pyelftools==0.33 patchelf 2>/dev/null || true
export ANDROID_NDK_HOME="$S/android-ndk-r27c" ANDROID_HOME="$S"
cd "$ROOT" && scripts/build_apk_all.sh game/bin64/Chowdren
