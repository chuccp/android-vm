#!/usr/bin/env bash
# Retired legacy host UI bridge acceptance.
#
# The old test booted runtime-libs/build/runtime-dex/runtime.dex, materialized
# guest text as real Android Views and asserted uiautomator output/logcat for
# the P1 bridge. The current Scene architecture has no runtime-libs module and
# drives Canvas/HostView/Plugin nodes through SceneStore instead, so those
# assertions are no longer meaningful.
set -euo pipefail

cat >&2 <<'EOF'
ui_bridge_tests.sh is retired.

The legacy runtime-libs/runtime.dex boot path and the old materialized-View
bridge it validated were removed with the Scene architecture. Use the current
acceptance instead:

  Host only:
    tools/render_tests.sh
    tools/scene_protocol_tests.sh
    tools/scene_runtime_tests.sh

  Device (PowerShell + adb + host app running):
    tools/scene_runtime_tests.ps1
    tools/scene_accessibility_tests.ps1
    tools/scene_plugin_tests.ps1
    tools/scene_multiapp_tests.ps1
    tools/scene_performance_tests.ps1
    tools/mcp_http_tests.ps1
EOF
exit 2
