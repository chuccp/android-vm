#!/usr/bin/env bash
# Java DEX JIT 宿主/设备冒烟：热点编译 + ARM64 执行 + 解释器兜底。
# 宿主 macOS 上 core/*.cc 含 Android 依赖时，请用设备模式：
#   NESTVM_DEVICE=1 tools/java_jit_tests.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
CPP="$ROOT/app/src/main/cpp"
OUT="${TMPDIR:-/tmp}/nestvm_java_jit_tests"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -I "$CPP" \
  "$CPP"/core/*.cc \
  "$CPP/runtime_lib/timer_queue.cc" \
  "$CPP/tests/core/host_bridge_stubs.cc" \
  "$CPP/memory/heap.cc" \
  "$CPP/dex/dex_file.cc" \
  "$CPP/dex/dex_verify.cc" \
  "$CPP/dex/leb128.cc" \
  "$CPP/dex/mutf8.cc" \
  "$CPP/dex/opcodes.cc" \
  "$CPP/tests/core/java_jit_smoke.cc" \
  -lz \
  -o "$OUT"

exec "$OUT"
