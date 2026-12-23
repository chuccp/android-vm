#!/usr/bin/env bash
# VM-owned app process/task isolation smoke.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CPP="$ROOT/app/src/main/cpp"
CXX="${CXX:-c++}"
OUT="${TMPDIR:-/tmp}/nestvm_app_process_manager_smoke"

"$CXX" -std=c++20 -O1 -pthread -I "$CPP" \
  "$CPP/runtime_session/app_process_manager.cc" \
  "$CPP/runtime_session/session_state.cc" \
  "$CPP/runtime_session/window_runtime.cc" \
  "$CPP/tests/core/app_process_manager_smoke.cc" \
  -o "$OUT"

"$OUT"
echo "PASS: app process/task isolation"
