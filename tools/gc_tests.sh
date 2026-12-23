#!/usr/bin/env bash
# GC 冒烟测试
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
CPP="$ROOT/app/src/main/cpp"
OUT="${TMPDIR:-/tmp}/nestvm_gc_tests"

mkdir -p "$OUT"
"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -I "$CPP" \
  "$CPP"/core/*.cc \
  "$CPP/runtime_lib/timer_queue.cc" \
  "$CPP/tests/core/host_bridge_stubs.cc" \
  "$CPP/memory/heap.cc" \
  "$CPP"/dex/*.cc \
  "$CPP/tests/core/gc_smoke.cc" \
  -lz \
  -o "$OUT/gc_smoke"
exec "$OUT/gc_smoke"
