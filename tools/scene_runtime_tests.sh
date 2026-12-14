#!/usr/bin/env bash
# Java SCN1 v10 codec/model/store self-test (no Android device required).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/dexvm_scene_runtime_tests"
JAVA_HOME_DEFAULT="/Applications/Android Studio.app/Contents/jbr/Contents/Home"
if [ -z "${JAVA_HOME:-}" ] && [ -x "$JAVA_HOME_DEFAULT/bin/javac" ]; then
  JAVA_HOME="$JAVA_HOME_DEFAULT"
fi
JAVAC="${JAVAC:-${JAVA_HOME:+$JAVA_HOME/bin/}javac}"
JAVA="${JAVA:-${JAVA_HOME:+$JAVA_HOME/bin/}java}"

rm -rf "$OUT"
mkdir -p "$OUT/src" "$OUT/classes"
cp "$ROOT/app/src/main/java/com/dexvm/host/scene/model/"*.java "$OUT/src/"
cp "$ROOT/app/src/main/java/com/dexvm/host/scene/codec/SceneCodec.java" "$OUT/src/"
cp "$ROOT/app/src/main/java/com/dexvm/host/scene/codec/SceneReader.java" "$OUT/src/"
cp "$ROOT/app/src/main/java/com/dexvm/host/scene/codec/SceneWriter.java" "$OUT/src/"
cp "$ROOT/tests/scene-runtime-src/SceneRuntimeSelfTest.java" "$OUT/src/"

"$JAVAC" -encoding UTF-8 -source 17 -target 17 -nowarn -d "$OUT/classes" \
  "$OUT/src"/*.java
"$JAVA" -cp "$OUT/classes" SceneRuntimeSelfTest
