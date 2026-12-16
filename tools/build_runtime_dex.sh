#!/usr/bin/env bash
# Build the guest boot classpath snapshot from the current :runtime-lib module.
# Compatibility output paths kept for host smoke tools:
#   runtime-libs/build/runtime-dex/runtime.dex   (single merged boot dex)
#   runtime-libs/build/runtime-classes/          (javac class snapshot for --patch-module)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"

RUNTIME_DEX="$ROOT/runtime-libs/build/runtime-dex/runtime.dex"
RUNTIME_CLASSES="$ROOT/runtime-libs/build/runtime-classes"
JAVAC_CLASSES="$ROOT/runtime-lib/build/intermediates/javac/debug/compileDebugJavaWithJavac/classes"
GUEST_CORE_JAR="$ROOT/runtime-lib/build/guest-java-core/guest-java-core.jar"

if [ -f "$RUNTIME_DEX" ] && [ -d "$RUNTIME_CLASSES" ] && [ -f "$GUEST_CORE_JAR" ] && [ -d "$JAVAC_CLASSES" ]; then
  if [ -z "$(find "$ROOT/runtime-lib/src/main/java" "$ROOT/runtime-lib/build.gradle.kts" "$JAVAC_CLASSES" "$GUEST_CORE_JAR" \
      -newer "$RUNTIME_DEX" 2>/dev/null | head -1)" ]; then
    exit 0
  fi
fi

echo "==== build runtime-lib (boot dex) ===="
if [ -x "/Applications/Android Studio.app/Contents/jbr/Contents/Home/bin/java" ]; then
  export JAVA_HOME="/Applications/Android Studio.app/Contents/jbr/Contents/Home"
else
  export JAVA_HOME="${JAVA_HOME_DIR:-${JAVA_HOME:-}}"
fi
export PATH="$JAVA_HOME/bin:$PATH"
"$ROOT/gradlew" -p "$ROOT" :runtime-lib:assembleDebug --offline -q

if [ ! -d "$JAVAC_CLASSES" ] || [ ! -f "$GUEST_CORE_JAR" ]; then
  echo "build_runtime_dex: runtime-lib build outputs missing" >&2
  exit 1
fi

TMP="$(mktemp -d "${TMPDIR:-/tmp}/dexvm_boot_dex.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/out" "$TMP/fw"
jar cf "$TMP/framework.jar" -C "$JAVAC_CLASSES" .

python3 - "$TMP" "$GUEST_CORE_JAR" <<'PY'
import sys, zipfile
tmp, guest = sys.argv[1], sys.argv[2]
fw = set(zipfile.ZipFile(tmp + '/framework.jar').namelist())
src = zipfile.ZipFile(guest)
dst = zipfile.ZipFile(tmp + '/guest-core-dedup.jar', 'w')
for info in src.infolist():
    if info.filename in fw:
        continue
    dst.writestr(info, src.read(info.filename))
dst.close()
PY

RE2J="$(find "$HOME/.gradle/caches" -name 're2j-1.8.jar' 2>/dev/null | head -1 || true)"
INPUTS=("$TMP/framework.jar" "$TMP/guest-core-dedup.jar")
if [ -n "$RE2J" ]; then INPUTS+=("$RE2J"); fi
JAVA_HOME="$JAVA_HOME_DIR" "$D8" --release --min-api 31 --lib "$ANDROID_JAR" \
  --output "$TMP/out" "${INPUTS[@]}"
if [ ! -f "$TMP/out/classes.dex" ]; then
  echo "build_runtime_dex: d8 produced multiple/no dex; cannot form single boot dex" >&2
  exit 1
fi

mkdir -p "$(dirname "$RUNTIME_DEX")"
cp "$TMP/out/classes.dex" "$RUNTIME_DEX"
rm -rf "$RUNTIME_CLASSES"
mkdir -p "$RUNTIME_CLASSES"
cp -R "$JAVAC_CLASSES/." "$RUNTIME_CLASSES/"
(cd "$RUNTIME_CLASSES" && jar xf "$GUEST_CORE_JAR")
# Mark just-built snapshot newer than inputs.
touch "$RUNTIME_DEX"
