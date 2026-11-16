#!/bin/bash
# Empaqueta la APK sin Gradle: javac + d8 + aapt2 + zipalign + apksigner
set -e
SDK=${SDK:-${ANDROID_HOME:-/opt/android/sdk}}
BT=$SDK/build-tools/35.0.0
PLAT=$SDK/platforms/android-34/android.jar
SDL_JAVA=${SDL_JAVA:-/tmp/sdl2/android-project/app/src/main/java}
LIBS=${LIBS:-/opt/deps/libs}
MAINSO=${MAINSO:-../build-android/libmain.so}
OUT=${OUT:-out}
HERE=$(cd "$(dirname "$0")" && pwd)
cd "$HERE"
rm -rf $OUT && mkdir -p $OUT/classes $OUT/apk/lib/arm64-v8a

# recursos
$BT/aapt2 compile --dir res -o $OUT/res.zip
$BT/aapt2 link -o $OUT/base.apk -I $PLAT --manifest AndroidManifest.xml $OUT/res.zip --min-sdk-version 29 --target-sdk-version 34

# java
javac -nowarn --release 8 -cp $PLAT -d $OUT/classes \
    $(find $SDL_JAVA -name '*.java') $(find java -name '*.java') 2>&1 | grep -v "^warning\|^Note" || true
(cd $OUT/classes && jar cf ../classes.jar .)
$BT/d8 --release --min-api 29 --lib $PLAT --output $OUT/apk $OUT/classes.jar

# librerías nativas
cp $LIBS/libSDL2.so $LIBS/libGL.so $LIBS/libopenal.so $OUT/apk/lib/arm64-v8a/
cp $MAINSO $OUT/apk/lib/arm64-v8a/libmain.so
cp $OUT/base.apk $OUT/unsigned.apk
(cd $OUT/apk && zip -q -r ../unsigned.apk classes.dex lib)

$BT/zipalign -f -p 4 $OUT/unsigned.apk $OUT/aligned.apk
KS=${KS:-$HERE/debug.keystore}
if [ ! -f "$KS" ]; then
    keytool -genkeypair -keystore "$KS" -storepass android -keypass android -alias nah \
        -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=NotAHero Recomp" >/dev/null 2>&1
fi
KS_PASS=${KS_PASS:-android}; KEY_PASS=${KEY_PASS:-$KS_PASS}
ALIAS_OPT=""; [ -n "$KEY_ALIAS" ] && ALIAS_OPT="--ks-key-alias $KEY_ALIAS"
$BT/apksigner sign --ks "$KS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KEY_PASS" $ALIAS_OPT --out $OUT/NotAHero.apk $OUT/aligned.apk
ls -la $OUT/NotAHero.apk
