#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CPP="$ROOT/app/src/main/cpp"
OUT="${TMPDIR:-/tmp}/nestvm_scene_protocol_tests"
CXX="${CXX:-clang++}"

mkdir -p "$OUT"
"$CXX" -std=c++20 -O1 -g \
  -I "$CPP" \
  "$CPP/bridge/scene_protocol.cc" \
  "$CPP/bridge/ui_bridge_protocol.cc" \
  "$CPP/tests/core/scene_protocol_smoke.cc" \
  -o "$OUT/scene_protocol_smoke"

exec "$OUT/scene_protocol_smoke"
