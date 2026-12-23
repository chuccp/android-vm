#!/usr/bin/env bash
# android.os 消息循环宿主测试：Looper/Handler/MessageQueue/Message/
# Process/SystemClock 公开语义由 runtime-lib APK 提供。
# HandlerThread 的阻塞 Looper 生命周期由 thread_wait/HandlerThreadProbe 覆盖。
# 用法: tools/looper_tests.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
CPP="$ROOT/app/src/main/cpp"
OUT="${TMPDIR:-/tmp}/nestvm_looper_tests"

# 编译（core 内建 + framework 内建 + session IO + dex + zlib；不含 lifecycle_driver）
echo "==== compile looper_smoke ===="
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
  "$CPP/tests/core/looper_smoke.cc" \
  -lz \
  -o "$OUT/looper_smoke"

# 执行（默认 boot classpath = runtime-lib-debug.apk）
echo "==== run looper_smoke ===="
exec "$OUT/looper_smoke"
