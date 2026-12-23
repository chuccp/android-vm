#!/usr/bin/env bash
# ClassLoader/DexFile（M2）宿主测试：编译并跑 tests/core/classloader_smoke.cc，
# 覆盖 byte[]/byte[][]/heap ByteBuffer/direct ByteBuffer 内存 DEX。
# 独立脚本（不动既有 tools/*.sh）。
# 用法: tools/classloader_tests.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
CPP="$ROOT/app/src/main/cpp"
OUT="${TMPDIR:-/tmp}/nestvm_classloader_tests"

mkdir -p "$OUT"

RUNTIME_DEX="$ROOT/runtime-libs/build/runtime-dex/runtime.dex"
if [ ! -f "$RUNTIME_DEX" ] || [ -n "$(find "$ROOT/runtime-lib/src/main/java" "$ROOT/runtime-lib/build.gradle.kts" -newer "$RUNTIME_DEX" 2>/dev/null | head -1)" ]; then
  echo "==== build runtime-lib (runtime.dex) ===="
  "$ROOT/tools/build_runtime_dex.sh"
fi
if [ ! -f "$RUNTIME_DEX" ]; then
  echo "classloader_tests: runtime.dex missing: $RUNTIME_DEX" >&2
  exit 1
fi

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -DNESTVM_SESSION_IO \
  -I "$CPP" \
  "$CPP"/core/*.cc \
  "$CPP/runtime_lib/timer_queue.cc" \
  "$CPP/tests/core/host_bridge_stubs.cc" \
  "$CPP/memory/heap.cc" \
  "$CPP/apk_resources/session.cc" \
  "$CPP/classpath/loader_registry.cc" \
  "$CPP"/dex/*.cc \
  "$CPP/tests/core/classloader_smoke.cc" \
  -lz \
  -o "$OUT/classloader_smoke"

exec "$OUT/classloader_smoke" "$RUNTIME_DEX"
