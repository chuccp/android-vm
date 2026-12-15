#!/usr/bin/env bash
# JNI 最小面（M1）宿主测试：编译并跑 tests/core/jni_smoke.cc。
# 独立脚本（不改 tools/host_tests.sh / core_tests.sh）。
# 用法: tools/jni_tests.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
CPP="$ROOT/app/src/main/cpp"
OUT="${TMPDIR:-/tmp}/dexvm_jni_tests"

# fixture（jni_smoke 复用 tests/fixture-src 产物 fixture.dex）
if [ ! -f "$CPP/tests/out/fixture.dex" ]; then
  "$ROOT/tools/make_fixture.sh"
fi

"$DEXVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -pthread \
  -I "$CPP" \
  "$CPP/guest_jni/handle_table.cc" \
  "$CPP/guest_jni/jni_env.cc" \
  "$CPP/native_binding/native_manager.cc" \
  "$CPP/native_binding/guest_native_search.cc" \
  "$CPP/native_binding/guest_native_jni_runtime.cc" \
  "$CPP/guest_jni/reflection.cc" \
  "$CPP"/nativevm/*.cc \
  "$CPP"/core/*.cc \
  "$CPP/runtime_lib/timer_queue.cc" \
  "$CPP/tests/core/host_bridge_stubs.cc" \
  "$CPP/tests/core/guest_task_hooks_stub.cc" \
  "$CPP/classpath/loader_registry.cc" \
  "$CPP/apk_resources/session.cc" \
  "$CPP/memory/heap.cc" \
  "$CPP/dex/dex_file.cc" \
  "$CPP/dex/dex_verify.cc" \
  "$CPP/dex/leb128.cc" \
  "$CPP/dex/mutf8.cc" \
  "$CPP/dex/opcodes.cc" \
  "$ROOT/app/src/main/cpp/tests/core/jni_smoke.cc" \
  -lz \
  -o "$OUT"

exec "$OUT" "$CPP/tests/out/fixture.dex"
