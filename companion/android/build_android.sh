#!/usr/bin/env bash
# Warehouser Companion for Android (arm64 phones + x86_64 emulator), with the SDK + NDK and no Gradle: raylib from
# source (Pinguus Pocket's copy), the firmware's DSP and dice, the app, the Java activity, then aapt2 / d8 /
# zipalign / apksigner.
#   bash android/build_android.sh            -> android/WarehousePlanet.apk
#   bash android/build_android.sh install    and install it (adb)
set -e
cd "$(dirname "$0")"
HERE="$(pwd)"; ROOT="$HERE/../.."
SDK="${ANDROID_HOME:-$LOCALAPPDATA/Android/Sdk}"
NDK="$SDK/ndk/android-ndk-r27c"
BT="$SDK/build-tools/34.0.0"
JAR="$SDK/platforms/android-36/android.jar"
JDK="${JAVA_HOME:-/c/Program Files/Eclipse Adoptium/jdk-17.0.18.8-hotspot}"
export JAVA_HOME="$JDK"; export PATH="$JDK/bin:$PATH"
PY="${PYTHON:-/c/Users/raulf/AppData/Local/Programs/Python/Python310/python.exe}"
API=29
RL="${RAYLIB_SRC:-/m/PinguusMV/android/deps/raylib-5.5/src}"
GLUE="$NDK/sources/android/native_app_glue"
TC="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin"
OUT="$HERE/build_apk"
mkdir -p "$OUT"
for ABI in arm64-v8a x86_64; do
    case $ABI in arm64-v8a) TRIPLE=aarch64-linux-android ;; x86_64) TRIPLE=x86_64-linux-android ;; esac
    CC="$TC/clang.exe --target=$TRIPLE$API"; CXX="$TC/clang++.exe --target=$TRIPLE$API"
    O="$OUT/obj/$ABI"; mkdir -p "$O"
    FLAGS="-O2 -fPIC -DPLATFORM_ANDROID -DGRAPHICS_API_OPENGL_ES2 -I$RL -I$RL/external/glfw/include -I$GLUE -ffunction-sections -fdata-sections"
    if [ ! -f "$O/libraylib.a" ]; then
        echo "[raylib $ABI]"
        for f in rcore rshapes rtextures rtext rmodels raudio utils; do $CC -std=c99 $FLAGS -c "$RL/$f.c" -o "$O/$f.o"; done
        $CC -std=c99 $FLAGS -c "$GLUE/android_native_app_glue.c" -o "$O/glue.o"
        "$TC/llvm-ar.exe" rcs "$O/libraylib.a" "$O"/rcore.o "$O"/rshapes.o "$O"/rtextures.o "$O"/rtext.o "$O"/rmodels.o "$O"/raudio.o "$O"/utils.o "$O"/glue.o
    fi
    echo "[core $ABI]"
    # the firmware's own DSP and dice (no x86 cycle counter here)
    CF="-O2 -fPIC -ffast-math -ffunction-sections -fdata-sections -I$ROOT/app -I$ROOT/app/dsp -I$ROOT/fm1-base/include -DPLAT_HOST=1 -D__builtin_ia32_rdtsc()=0ULL -Wno-everything"
    for u in engine nodes bus smp; do $CC -std=gnu11 $CF -c "$ROOT/app/dsp/$u.c" -o "$O/$u.o"; done
    $CC -std=gnu11 $CF -c "$ROOT/companion/src/core.c" -o "$O/core.o"
    for u in wpcode modcard cards_img; do $CC -std=gnu11 -O2 -fPIC -ffunction-sections -fdata-sections -I$ROOT/companion/src -c "$ROOT/companion/src/$u.c" -o "$O/$u.o"; done
    echo "[app $ABI]"
    AF="$FLAGS -std=c++17 -I$ROOT/app -I$ROOT/app/dsp -I$ROOT/fm1-base/include -I$ROOT/companion/src -DPLAT_HOST=1 -Wno-unused-function"
    $CXX $AF -c "$ROOT/companion/src/main.cpp" -o "$O/main.o"
    $CXX $AF -c "$ROOT/companion/src/link_android.cpp" -o "$O/link.o"
    mkdir -p "$OUT/apk/lib/$ABI"
    $CXX -shared -o "$OUT/apk/lib/$ABI/libwarehouser.so" "$O/main.o" "$O/link.o" "$O"/engine.o "$O"/nodes.o "$O"/bus.o "$O"/smp.o "$O"/core.o "$O"/wpcode.o "$O"/modcard.o "$O"/cards_img.o "$O/libraylib.a" \
        -u ANativeActivity_onCreate -static-libstdc++ -Wl,--gc-sections -Wl,--no-undefined -Wl,-z,max-page-size=16384 \
        -landroid -llog -lEGL -lGLESv2 -lOpenSLES -lm
done
echo "[resources]"
rm -rf "$OUT/res_c"; mkdir -p "$OUT/res_c"
"$BT/aapt2.exe" compile --dir "$HERE/res" -o "$OUT/res_c/res.zip"
"$BT/aapt2.exe" link -o "$OUT/base.apk" -I "$JAR" --manifest AndroidManifest.xml "$OUT/res_c/res.zip" --min-sdk-version 29 --target-sdk-version 34
echo "[java]"
rm -rf "$OUT/classes"; mkdir -p "$OUT/classes" "$OUT/dex"
"$JDK/bin/javac.exe" -source 8 -target 8 -classpath "$JAR" -d "$OUT/classes" ../java/com/viron/warehouser/*.java 2>&1 | grep -v "warning: \[options\]" || true
"$BT/d8.bat" --release --min-api 29 --lib "$JAR" --output "$OUT/dex" $(find "$OUT/classes" -name "*.class")
echo "[apk]"
"$PY" - "$OUT" <<'PYEOF'
import sys, zipfile, os
out = sys.argv[1]
with zipfile.ZipFile(os.path.join(out, "base.apk")) as zi, zipfile.ZipFile(os.path.join(out, "unsigned.apk"), "w") as zo:
    for it in zi.infolist(): zo.writestr(it, zi.read(it.filename))
    zo.write(os.path.join(out, "dex", "classes.dex"), "classes.dex", compress_type=zipfile.ZIP_DEFLATED)
    for root, _, files in os.walk(os.path.join(out, "apk", "lib")):
        for f in files:
            p = os.path.join(root, f)
            zo.write(p, os.path.relpath(p, os.path.join(out, "apk")).replace("\\", "/"), compress_type=zipfile.ZIP_STORED)
PYEOF
"$BT/zipalign.exe" -f -p 16 "$OUT/unsigned.apk" "$OUT/aligned.apk"
KS="$HERE/debug.keystore"
[ -f "$KS" ] || "$JDK/bin/keytool.exe" -genkeypair -keystore "$KS" -storepass android -keypass android -alias wh -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Warehouser Companion" >/dev/null
"$BT/apksigner.bat" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android --out "$HERE/WarehousePlanet.apk" "$OUT/aligned.apk"
ls -la "$HERE/WarehousePlanet.apk"
if [ "$1" = "install" ]; then "$SDK/platform-tools/adb.exe" install -r "$HERE/WarehousePlanet.apk"; fi
