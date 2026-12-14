#!/usr/bin/env bash
# Compatibility entry for the retired M4.2 host render/P1 bridge smoke.
# That smoke depended on runtime-libs/runtime.dex and the pre-Scene
# materializer; current host UI coverage is the SCN1 protocol/runtime suite.
# Device render, input, plugin, accessibility and performance coverage lives
# in the scene_* PowerShell scripts.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
echo "render_tests.sh: legacy host bridge/render smoke retired; running current Scene host acceptance."
bash "$ROOT/tools/scene_protocol_tests.sh"
bash "$ROOT/tools/scene_runtime_tests.sh"
