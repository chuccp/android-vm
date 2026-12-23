#!/usr/bin/env bash
# java.util.ServiceLoader（M5）宿主测试：编译并跑 tests/core/serviceloader_smoke.cc。
# 独立脚本（不动既有 tools/*.sh）。
# 用法: tools/serviceloader_tests.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
CPP="$ROOT/app/src/main/cpp"
OUT="${TMPDIR:-/tmp}/nestvm_serviceloader_tests"

mkdir -p "$OUT"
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
  "$CPP/tests/core/serviceloader_smoke.cc" \
  -lz \
  -o "$OUT/serviceloader_smoke"

exec "$OUT/serviceloader_smoke" "$ROOT/runtime-libs/build/runtime-dex/runtime.dex"
