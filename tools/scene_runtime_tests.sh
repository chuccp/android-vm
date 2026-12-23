#!/usr/bin/env bash
# Java SCN1 v12 codec/model/store self-test (no Android device required).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
OUT="${TMPDIR:-/tmp}/nestvm_scene_runtime_tests"
JAVAC="${NESTVM_JAVAC:-javac}"
JAVA="${JAVA_HOME_DIR:+$JAVA_HOME_DIR/bin/}java"

rm -rf "$OUT"
mkdir -p "$OUT/src" "$OUT/classes" "$OUT/src/android/util"
cat > "$OUT/src/android/util/Log.java" <<'JAVA'
package android.util;

/** Host-side no-op stub used only by this pure-JVM codec self-test. */
public final class Log {
    private Log() {}
    public static int w(String tag, String msg) { return 0; }
    public static int i(String tag, String msg) { return 0; }
}
JAVA
cp "$ROOT/app/src/main/java/com/nestvm/host/scene/model/"*.java "$OUT/src/"
cp "$ROOT/app/src/main/java/com/nestvm/host/scene/codec/SceneCodec.java" "$OUT/src/"
cp "$ROOT/app/src/main/java/com/nestvm/host/scene/codec/SceneReader.java" "$OUT/src/"
cp "$ROOT/app/src/main/java/com/nestvm/host/scene/codec/SceneWriter.java" "$OUT/src/"
cp "$ROOT/tests/scene-runtime-src/SceneRuntimeSelfTest.java" "$OUT/src/"

"$JAVAC" -encoding UTF-8 -source 17 -target 17 -nowarn -d "$OUT/classes" \
  "$OUT/src"/*.java "$OUT/src/android/util/Log.java"
"$JAVA" -cp "$OUT/classes" SceneRuntimeSelfTest
