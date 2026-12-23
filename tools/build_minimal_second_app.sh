#!/usr/bin/env bash
# Build the tiny second guest APK used by tools/scene_multiapp_tests.ps1.
# The output stays under /tmp (never a committed build artifact).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/tests/minimal-second-app"
OUT="${1:-/tmp/nestvm_second_app}"
SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Library/Android/sdk}}"

if [ ! -d "$SDK" ]; then
  echo "build_minimal_second_app: Android SDK not found at $SDK" >&2
  exit 1
fi

if [ -n "${JAVA_HOME:-}" ] && [ -x "$JAVA_HOME/bin/javac" ]; then
  :
elif [ -x "/Applications/Android Studio.app/Contents/jbr/Contents/Home/bin/javac" ]; then
  JAVA_HOME="/Applications/Android Studio.app/Contents/jbr/Contents/Home"
elif command -v javac >/dev/null 2>&1; then
  JAVA_HOME="$(cd "$(dirname "$(command -v javac)")/.." && pwd)"
else
  echo "build_minimal_second_app: no JDK found (set JAVA_HOME)" >&2
  exit 1
fi
export JAVA_HOME
export PATH="$JAVA_HOME/bin:$PATH"

BUILD_TOOLS="$SDK/build-tools/$(ls -1 "$SDK/build-tools" | sort -V | tail -1)"
PLATFORM_DIR="$(ls -d "$SDK"/platforms/android-* 2>/dev/null | sort -V | tail -1)"
PLATFORM_JAR="$PLATFORM_DIR/android.jar"
if [ ! -x "$BUILD_TOOLS/aapt2" ] || [ ! -f "$PLATFORM_JAR" ]; then
  echo "build_minimal_second_app: build-tools/platform jar missing" >&2
  exit 1
fi

KEYSTORE="$HOME/.android/debug.keystore"
if [ ! -f "$KEYSTORE" ]; then
  mkdir -p "$(dirname "$KEYSTORE")"
  keytool -genkeypair -keystore "$KEYSTORE" -storepass android \
    -keypass android -alias androiddebugkey -keyalg RSA -keysize 2048 \
    -validity 10000 -dname "CN=Android Debug,O=Android,C=US" >/dev/null 2>&1
fi

rm -rf "$OUT/classes" "$OUT/dex"
mkdir -p "$OUT/classes" "$OUT/dex"

javac -source 11 -target 11 -Xlint:-options -classpath "$PLATFORM_JAR" \
  -d "$OUT/classes" $(find "$SRC/src" -name '*.java')
(cd "$OUT/classes" && jar cf "$OUT/classes.jar" .)
"$BUILD_TOOLS/d8" --debug --min-api 26 --lib "$PLATFORM_JAR" \
  --output "$OUT/dex" "$OUT/classes.jar"
"$BUILD_TOOLS/aapt2" link -o "$OUT/unsigned.apk" -I "$PLATFORM_JAR" \
  --manifest "$SRC/AndroidManifest.xml" --min-sdk-version 26 \
  --target-sdk-version 37 --version-code 1 --version-name 1.0
(cd "$OUT/dex" && zip -q -j "$OUT/unsigned.apk" classes.dex)
"$BUILD_TOOLS/zipalign" -f 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"
"$BUILD_TOOLS/apksigner" sign --ks "$KEYSTORE" --ks-pass pass:android \
  --ks-key-alias androiddebugkey --key-pass pass:android \
  --out "$OUT/second-app-debug.apk" "$OUT/aligned.apk" >/dev/null 2>&1

echo "APK=$OUT/second-app-debug.apk"
