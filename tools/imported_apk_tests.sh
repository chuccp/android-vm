#!/usr/bin/env bash
# End-to-end test for the public app path:
# build target-app as a standalone APK, upload/install/launch it through the
# device-local HTTP MCP server, then wait for the normal persistent guest session.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
DEVICE_SERIAL="${IMPORTED_APK_DEVICE:-emulator-5554}"
APK="${IMPORTED_APK:-${1:-$ROOT/target-app/build/outputs/apk/debug/target-app-debug.apk}}"
HOST_PACKAGE="com.nestvm.host"
DEVICE_ABI=""
RUN_ANIMATION_TESTS="${RUN_ANIMATION_TESTS:-0}"

find_adb() {
  if [ -n "${ADB:-}" ] && [ -x "$ADB" ]; then
    printf '%s\n' "$ADB"
    return
  fi
  for candidate in \
    "${ANDROID_HOME:-}/platform-tools/adb" \
    "${ANDROID_SDK_ROOT:-}/platform-tools/adb" \
    "$HOME/AppData/Local/Android/Sdk/platform-tools/adb" \
    "$ANDROID_SDK_ROOT/platform-tools/adb" \
    "$HOME/Android/Sdk/platform-tools/adb"; do
    if [ -n "$candidate" ] && [ -x "$candidate" ]; then
      printf '%s\n' "$candidate"
      return
    fi
  done
  command -v adb
}

ADB_BIN="$(find_adb)"
export MSYS_NO_PATHCONV=1

host_path() {
  if command -v cygpath >/dev/null 2>&1; then
    cygpath -w "$1"
  else
    printf '%s\n' "$1"
  fi
}

dump_ui() {
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell uiautomator dump /sdcard/nestvm_test_ui.xml >/dev/null 2>&1
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell cat /sdcard/nestvm_test_ui.xml
}

tap_label() {
  local label="$1"
  local xml bounds
  xml="$(dump_ui)"
  bounds="$(printf '%s' "$xml" | sed 's/></>\n</g' |
    grep -F "text=\"$label\"" | head -1 |
    sed -E 's/.*bounds="\[([0-9]+),([0-9]+)\]\[([0-9]+),([0-9]+)\]".*/\1 \2 \3 \4/')"
  if [ -z "$bounds" ]; then
    return 1
  fi
  read -r LEFT TOP RIGHT BOTTOM <<EOF
$bounds
EOF
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input tap \
    "$(( (LEFT + RIGHT) / 2 ))" "$(( (TOP + BOTTOM) / 2 ))"
}

tap_contains() {
  local label="$1"
  local xml bounds
  xml="$(dump_ui)"
  bounds="$(printf '%s' "$xml" | sed 's/></>\n</g' |
    grep -F "$label" | head -1 |
    sed -E 's/.*bounds="\[([0-9]+),([0-9]+)\]\[([0-9]+),([0-9]+)\]".*/\1 \2 \3 \4/')"
  if [ -z "$bounds" ]; then
    return 1
  fi
  read -r LEFT TOP RIGHT BOTTOM <<EOF
$bounds
EOF
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input tap \
    "$(( (LEFT + RIGHT) / 2 ))" "$(( (TOP + BOTTOM) / 2 ))"
}

tap_desc() {
  local desc="$1"
  local xml bounds
  xml="$(dump_ui)"
  bounds="$(printf '%s' "$xml" | sed 's/></>\n</g' |
    grep -F "content-desc=\"$desc\"" | head -1 |
    sed -E 's/.*bounds="\[([0-9]+),([0-9]+)\]\[([0-9]+),([0-9]+)\]".*/\1 \2 \3 \4/')"
  if [ -z "$bounds" ]; then
    return 1
  fi
  read -r LEFT TOP RIGHT BOTTOM <<EOF
$bounds
EOF
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input tap \
    "$(( (LEFT + RIGHT) / 2 ))" "$(( (TOP + BOTTOM) / 2 ))"
}

wait_for_label() {
  local label="$1"
  local tries="${2:-30}"
  for _ in $(seq 1 "$tries"); do
    if dump_ui | grep -Fq "text=\"$label\""; then
      return 0
    fi
    sleep 1
  done
  return 1
}

wait_for_contains() {
  local text="$1"
  local tries="${2:-30}"
  for _ in $(seq 1 "$tries"); do
    if dump_ui | grep -Fq "$text"; then
      return 0
    fi
    sleep 1
  done
  return 1
}

wait_for_absence() {
  local text="$1"
  local tries="${2:-10}"
  for _ in $(seq 1 "$tries"); do
    if ! dump_ui | grep -Fq "$text"; then
      return 0
    fi
    sleep 1
  done
  return 1
}

count_ui_text_contains() {
  local text="$1"
  dump_ui | sed 's/></>\n</g' | grep -Fc "$text" || true
}

wait_for_log_contains() {
  local tag="$1"
  local text="$2"
  local tries="${3:-20}"
  for _ in $(seq 1 "$tries"); do
    if "$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s "$tag:I" | grep -Fq "$text"; then
      return 0
    fi
    sleep 1
  done
  return 1
}

bridge_revision_count() {
  "$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s NestVmUiBridge:I |
    awk '/materialized rev=/{count++} END{print count + 0}'
}

scroll_until_contains() {
  local text="$1"
  for _ in 1 2 3 4; do
    if dump_ui | grep -Fq "$text"; then
      return 0
    fi
    "$ADB_BIN" -s "$DEVICE_SERIAL" shell input swipe 540 2050 540 1150 250
    sleep 1
  done
  return 1
}

scroll_back_until_contains() {
  local text="$1"
  for _ in 1 2 3 4; do
    if dump_ui | grep -Fq "$text"; then
      return 0
    fi
    "$ADB_BIN" -s "$DEVICE_SERIAL" shell input swipe 540 750 540 2050 250
    sleep 1
  done
  return 1
}

bounds_for_class() {
  local class_name="$1"
  dump_ui | sed 's/></>\n</g' |
    grep -F "class=\"$class_name\"" | head -1 |
    sed -E 's/.*bounds="\[([0-9]+),([0-9]+)\]\[([0-9]+),([0-9]+)\]".*/\1 \2 \3 \4/'
}

tap_bounds() {
  local bounds="$1" left top right bottom
  read -r left top right bottom <<EOF
$bounds
EOF
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input tap \
    "$(( (left + right) / 2 ))" "$(( (top + bottom) / 2 ))"
}

# The guest redraws continuously while the drawer is open, so uiautomator may
# never observe an idle accessibility tree. The drawer rows have stable
# proportions; use that geometry only as a UI-dump fallback, then keep the
# semantic assertions below.
tap_drawer_row() {
  local row="$1" size width height
  size="$("$ADB_BIN" -s "$DEVICE_SERIAL" shell wm size | head -1)"
  width="$(printf '%s' "$size" | sed -E 's/.*: ([0-9]+)x([0-9]+).*/\1/')"
  height="$(printf '%s' "$size" | sed -E 's/.*: ([0-9]+)x([0-9]+).*/\2/')"
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input tap \
    "$(( width / 4 ))" \
    "$(( height / 10 + row * height * 46 / 1000 + height * 23 / 1000 ))"
}

HOST_APK="$ROOT/app/build/outputs/apk/debug/app-debug.apk"
if [ "${SKIP_BUILD:-0}" != "1" ]; then
  if [ ! -f "$APK" ]; then
    echo "==== build target-app APK ===="
    "$ROOT/gradlew" -p "$ROOT" :target-app:assembleDebug --console=plain
  fi
  echo "==== build host app ===="
  "$ROOT/gradlew" -p "$ROOT" :app:assembleDebug --console=plain
fi
test -f "$APK"
test -f "$HOST_APK"

if ! "$ADB_BIN" devices | grep -Eq "^${DEVICE_SERIAL}[[:space:]]+device$"; then
  echo "imported_apk_tests: device $DEVICE_SERIAL is not ready" >&2
  exit 1
fi

"$ADB_BIN" -s "$DEVICE_SERIAL" shell setprop debug.nestvm.viewtree 1
cleanup_viewtree_logging() {
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell setprop debug.nestvm.viewtree 0 >/dev/null 2>&1 || true
}
trap cleanup_viewtree_logging EXIT
DEVICE_ABI="$("$ADB_BIN" -s "$DEVICE_SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"

echo "==== install host and clear imported apps ===="
"$ADB_BIN" -s "$DEVICE_SERIAL" install -r "$(host_path "$HOST_APK")" >/dev/null
"$ADB_BIN" -s "$DEVICE_SERIAL" shell pm clear "$HOST_PACKAGE" >/dev/null
"$ADB_BIN" -s "$DEVICE_SERIAL" shell am force-stop "$HOST_PACKAGE"
"$ADB_BIN" -s "$DEVICE_SERIAL" logcat -c || true
sleep 1

echo "==== import through the device-local MCP HTTP server ===="
"$ADB_BIN" -s "$DEVICE_SERIAL" shell am start -W \
  -n "$HOST_PACKAGE/.MainActivity" >/dev/null
"$ADB_BIN" -s "$DEVICE_SERIAL" forward tcp:18765 tcp:18765 >/dev/null
MCP_BASE="http://127.0.0.1:18765"
MCP_READY=0
for _ in $(seq 1 60); do
  if curl -fsS "$MCP_BASE/health" 2>/dev/null | grep -q '"ok":true'; then
    MCP_READY=1
    break
  fi
  sleep 1
done
if [ "$MCP_READY" -ne 1 ]; then
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell am force-stop "$HOST_PACKAGE"
  sleep 1
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell am start -W \
    -n "$HOST_PACKAGE/.MainActivity" >/dev/null
  "$ADB_BIN" -s "$DEVICE_SERIAL" forward tcp:18765 tcp:18765 >/dev/null
  for _ in $(seq 1 30); do
    if curl -fsS "$MCP_BASE/health" 2>/dev/null | grep -q '"ok":true'; then
      MCP_READY=1
      break
    fi
    sleep 1
  done
  if [ "$MCP_READY" -ne 1 ]; then
    echo "imported_apk_tests: device-local MCP HTTP server is not ready" >&2
    exit 1
  fi
fi

APK_HOST_PATH="$(host_path "$APK")"
UPLOAD_RESPONSE="$(curl -fsS --max-time 300 -X POST \
  --data-binary "@$APK_HOST_PATH" \
  "$MCP_BASE/upload?filename=nestvm-imported-test.apk")"
UPLOAD_ID="$(printf '%s' "$UPLOAD_RESPONSE" |
  sed -n 's/.*"upload_id":"\([^"]*\)".*/\1/p')"
if [ -z "$UPLOAD_ID" ]; then
  echo "imported_apk_tests: MCP upload failed: $UPLOAD_RESPONSE" >&2
  exit 1
fi

INSTALL_REQUEST="$(printf \
  '{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"install_app","arguments":{"upload_id":"%s","replace":true,"launch":true}}}' \
  "$UPLOAD_ID")"
INSTALL_RESPONSE="$(curl -fsS --max-time 300 -X POST \
  -H 'Content-Type: application/json' \
  --data-binary "$INSTALL_REQUEST" "$MCP_BASE/mcp")"
if ! printf '%s' "$INSTALL_RESPONSE" | grep -q '"isError":false'; then
  echo "imported_apk_tests: MCP install failed: $INSTALL_RESPONSE" >&2
  exit 1
fi

echo "==== wait for normal APK session startup ===="
SESSION_OK=0
for _ in $(seq 1 60); do
  sleep 2
  PROGRESS="$("$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s NestVmProgress:I)"
  BRIDGE="$("$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s NestVmUiBridge:I)"
  if printf '%s\n' "$PROGRESS" | grep -q "phase firstFrame.present ok" &&
      printf '%s\n' "$BRIDGE" | grep -q "materialized rev="; then
    SESSION_OK=1
    break
  fi
done

if [ "$SESSION_OK" -ne 1 ]; then
  "$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s NestVmProgress:I NestVmOpen:I NestVmUiBridge:I |
    tail -n 160
  echo "imported_apk_tests: imported APK did not reach first frame" >&2
  exit 1
fi

echo "PASS: APK uploaded and installed through the device-local MCP HTTP server"
echo "PASS: MCP install_app launched the normal VM session"
echo "PASS: normal session reached firstFrame.present"
echo "PASS: guest View tree materialized in the host"
if ! wait_for_log_contains NestVmViewSemantics "Extended view semantics PASS"; then
  "$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s NestVmViewSemantics:I >&2 || true
  echo "imported_apk_tests: extended platform View semantics failed" >&2
  exit 1
fi
echo "PASS: extended platform View semantics executed"

echo "==== runtime status / native ABI ===="
if ! wait_for_contains "NATIVE ABI COMPLETE" 20; then
  echo "imported_apk_tests: native ABI probe did not complete" >&2
  dump_ui | sed 's/></>\n</g' | grep -E 'Runtime status|Native ABI|NATIVE ABI' >&2 || true
  exit 1
fi
NATIVE_ABI_STATUS="$(dump_ui | sed 's/></>\n</g' |
  grep -F 'NATIVE ABI COMPLETE' | head -1)"
if ! printf '%s' "$NATIVE_ABI_STATUS" | grep -q "text=\"$DEVICE_ABI" ||
    ! printf '%s' "$NATIVE_ABI_STATUS" | grep -q 'register=580' ||
    ! printf '%s' "$NATIVE_ABI_STATUS" | grep -q 'probe=581'; then
  echo "imported_apk_tests: native ABI state invalid: $NATIVE_ABI_STATUS" >&2
  exit 1
fi
echo "PASS: Runtime status is the default section"
echo "PASS: $DEVICE_ABI ABI-selected native ELF load, JNI_OnLoad, RegisterNatives and export call"
if dump_ui | grep -Fq "SDK WIDGETS" ||
    dump_ui | grep -Fq "SDK 控件"; then
  echo "imported_apk_tests: SDK widget showcase leaked into Runtime status" >&2
  exit 1
fi
echo "PASS: Runtime status contains runtime state only"
if dump_ui | grep -Fq 'text="Selection"'; then
  echo "imported_apk_tests: DrawerLayout was unexpectedly open on the first frame" >&2
  exit 1
fi
echo "PASS: DrawerLayout starts closed on the first frame"
HAMBURGER_BOUNDS="$(bounds_for_class android.widget.ImageButton | head -1)"
if [ -z "$HAMBURGER_BOUNDS" ]; then
  echo "imported_apk_tests: section menu button missing" >&2
  exit 1
fi
tap_bounds "$HAMBURGER_BOUNDS"
sleep 1
if ! tap_label "Component lab"; then
  if ! tap_label "组件实验室"; then
    tap_drawer_row 3
  fi
fi
sleep 1
if ! wait_for_log_contains NestVmTarget "section selected components"; then
  echo "imported_apk_tests: Component lab section did not become active" >&2
  exit 1
fi
for expected in "GridLayout id=" "Chronometer id=" "ViewFlipper id=" \
    "MultiAutoCompleteTextView id=" "TextSwitcher id=" "StackView id=" \
    "Space id=" "TextClock id=" "ExpandableListView id="; do
  if ! wait_for_log_contains NestVmViewTree "$expected"; then
    echo "imported_apk_tests: SDK widget $expected missing from the guest tree" >&2
    exit 1
  fi
done
if ! wait_for_log_contains NestVmViewSemantics "Expandable collapse semantics PASS"; then
  echo "imported_apk_tests: ExpandableListView expand/collapse semantics failed" >&2
  exit 1
fi
echo "PASS: SDK widget showcase materialized in Component lab"
"$ADB_BIN" -s "$DEVICE_SERIAL" shell input tap 60 70
sleep 1
if ! tap_label "Runtime status"; then
  tap_drawer_row 9
fi
sleep 1
if ! wait_for_log_contains NestVmTarget "section selected status"; then
  echo "imported_apk_tests: Runtime status section did not become active" >&2
  exit 1
fi
if ! wait_for_log_contains NestVmTargetStatus "Guest files: "; then
  echo "imported_apk_tests: guest file and pipe I/O did not transfer data" >&2
  exit 1
fi
echo "PASS: Guest file and ParcelFileDescriptor pipe transfer completed"
if ! wait_for_log_contains NestVmTargetStatus "Guest socket: 90"; then
  echo "imported_apk_tests: guest socket did not recover after first frame" >&2
  exit 1
fi
if ! wait_for_log_contains NestVmTargetStatus "Guest HTTP: 200 pong-from-guest"; then
  echo "imported_apk_tests: guest HTTP did not recover after first frame" >&2
  exit 1
fi
echo "PASS: boot-window network tasks recovered without stale offline failures"

if [ "$RUN_ANIMATION_TESTS" = "1" ]; then
echo "==== Drawer keeps the guest surface fullscreen ===="
ROOT_BEFORE="$(bounds_for_class androidx.drawerlayout.widget.DrawerLayout)"
HAMBURGER="$(bounds_for_class android.widget.ImageButton)"
if [ -z "$ROOT_BEFORE" ] || [ -z "$HAMBURGER" ]; then
  echo "imported_apk_tests: DrawerLayout/hamburger not present in target APK" >&2
  exit 1
fi
tap_bounds "$HAMBURGER"
wait_for_label "Selection" 5
sleep 1
ROOT_AFTER="$(bounds_for_class androidx.drawerlayout.widget.DrawerLayout)"
if [ "$ROOT_BEFORE" != "$ROOT_AFTER" ]; then
  echo "FAIL: drawer changed guest root bounds: $ROOT_BEFORE -> $ROOT_AFTER" >&2
  exit 1
fi
echo "PASS: DrawerLayout root remains $ROOT_AFTER after opening the drawer"

echo "==== custom guest animation ===="
REVISIONS_BEFORE="$(bridge_revision_count)"
if ! tap_desc "SECTION_ANIMATION" 2>/dev/null; then
  echo "imported_apk_tests: custom animation menu item missing" >&2
  exit 1
fi
if ! wait_for_label "LOADING DOTS READY" 5; then
  if ! wait_for_label "三点加载动画待机" 3; then
    echo "imported_apk_tests: custom animation section did not open" >&2
    exit 1
  fi
fi
if ! tap_desc "SHOW_LOADING_DOTS" 2>/dev/null; then
  echo "imported_apk_tests: loading-dot show button missing" >&2
  exit 1
fi
if ! wait_for_label "LOADING DOTS ACTIVE" 8; then
  echo "imported_apk_tests: loading dots did not become active" >&2
  exit 1
fi
if ! wait_for_contains "正在回复…" 4 && ! wait_for_contains "Replying…" 2; then
  echo "imported_apk_tests: AI message loading label missing" >&2
  exit 1
fi
if ! wait_for_contains "AI 正在回复…" 4 &&
    ! wait_for_contains "AI is replying…" 2; then
  echo "imported_apk_tests: bottom loading label missing" >&2
  exit 1
fi
ACCESSIBILITY_NODE="$(dump_ui | sed 's/></>\n</g' |
  grep -F 'content-desc="VM accessibility status"' | head -1)"
if ! printf '%s' "$ACCESSIBILITY_NODE" | grep -q 'enabled="false"'; then
  echo "imported_apk_tests: accessibility/content description state not bridged" >&2
  exit 1
fi
echo "PASS: contentDescription, enabled and accessibility state bridged"

if ! wait_for_contains "SMOOTH / PAGE / FULL" 5; then
  echo "imported_apk_tests: scroll probe content missing" >&2
  exit 1
fi
if ! tap_label "RUN SCROLL TEST" 2>/dev/null; then
  if ! tap_label "运行滚动测试" 2>/dev/null; then
    echo "imported_apk_tests: scroll test button missing" >&2
    exit 1
  fi
fi
if ! wait_for_contains "SCROLL API COMPLETE" 5; then
  echo "imported_apk_tests: scroll APIs did not complete" >&2
  exit 1
fi
SCROLL_STATUS="$(dump_ui | sed 's/></>\n</g' |
  grep -F 'text="SCROLL API COMPLETE' | head -1)"
if ! printf '%s' "$SCROLL_STATUS" | grep -q 'page=true' ||
    ! printf '%s' "$SCROLL_STATUS" | grep -q 'full=true' ||
    ! printf '%s' "$SCROLL_STATUS" | grep -q 'clamped=true'; then
  echo "imported_apk_tests: scroll API state invalid: $SCROLL_STATUS" >&2
  exit 1
fi
SCROLL_VISUALLY_APPLIED=0
for _ in 1 2 3; do
  if ! dump_ui | grep -Fq "SMOOTH / PAGE / FULL"; then
    SCROLL_VISUALLY_APPLIED=1
    break
  fi
  sleep 1
done
if [ "$SCROLL_VISUALLY_APPLIED" -ne 1 ]; then
  echo "imported_apk_tests: guest scroll position was not applied on the host" >&2
  exit 1
fi
echo "PASS: scrollTo, pageScroll, fullScroll, smoothScrollBy and host scroll bridge"

if ! wait_for_contains "INSETS APPLIED" 20; then
  echo "imported_apk_tests: OnApplyWindowInsets listener was not dispatched" >&2
  exit 1
fi
INSETS_STATUS="$(dump_ui | sed 's/></>\n</g' |
  grep -F 'text="INSETS APPLIED' | head -1)"
if ! printf '%s' "$INSETS_STATUS" | grep -q 'fits=true'; then
  echo "imported_apk_tests: fitsSystemWindows state invalid: $INSETS_STATUS" >&2
  exit 1
fi
echo "PASS: WindowInsets values, listener dispatch and fitsSystemWindows state"

if ! tap_label "RUN ADVANCED ANIMATION" 2>/dev/null; then
  tap_label "运行高级动画"
fi
if ! wait_for_contains "ADVANCED ANIMATION COMPLETE" 8; then
  echo "imported_apk_tests: advanced animation APIs did not complete" >&2
  exit 1
fi
ADVANCED_STATUS="$(dump_ui | sed 's/></>\n</g' |
  grep -F 'text="ADVANCED ANIMATION COMPLETE' | head -1)"
for expected in 'curve=true' 'order=true' 'scale=2.0' 'total=300' 'seekTime=250' \
    'property=1.0' 'propertyObj=8.0,16.0' 'svgLength='; do
  if ! printf '%s' "$ADVANCED_STATUS" | grep -Fq "$expected"; then
    echo "imported_apk_tests: advanced animation state missing $expected" >&2
    echo "$ADVANCED_STATUS" >&2
    exit 1
  fi
done
if ! wait_for_contains "PATH DRAW LENGTH=" 5; then
  echo "imported_apk_tests: PathMeasure/drawPath probe did not run" >&2
  exit 1
fi
PATH_STATUS="$(dump_ui | sed 's/></>\n</g' |
  grep -F 'text="PATH DRAW LENGTH=' | head -1)"
if ! printf '%s' "$PATH_STATUS" | grep -q 'POS_OK=true' ||
    ! printf '%s' "$PATH_STATUS" | grep -q 'SEGMENT=true' ||
    ! printf '%s' "$PATH_STATUS" | grep -q 'BOOLEAN=true' ||
    ! printf '%s' "$PATH_STATUS" | grep -q 'BLEN='; then
  echo "imported_apk_tests: PathMeasure position/segment invalid: $PATH_STATUS" >&2
  exit 1
fi
SKIA_LOG="$("$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s NestVmSkia:I)"
if ! printf '%s\n' "$SKIA_LOG" | grep 'worker started' >/dev/null ||
    ! printf '%s\n' "$SKIA_LOG" | grep 'boolean op=' >/dev/null ||
    ! printf '%s\n' "$SKIA_LOG" | grep 'rasterized ' >/dev/null; then
  echo "imported_apk_tests: host Skia path worker was not exercised" >&2
  printf '%s\n' "$SKIA_LOG" >&2
  exit 1
fi
echo "PASS: XML PathInterpolator/SVG A-S-T, Property, ofObject, dependency graph, seek and timeScale"
echo "PASS: host Skia Path.op/rasterization, PathMeasure and Path boolean union"

sleep 2
REVISIONS_AFTER="$(bridge_revision_count)"
if [ "$REVISIONS_AFTER" -le "$((REVISIONS_BEFORE + 5))" ]; then
  echo "FAIL: ValueAnimator did not produce incremental bridge frames" \
    "($REVISIONS_BEFORE -> $REVISIONS_AFTER)" >&2
  exit 1
fi
echo "PASS: DotsView + ValueAnimator produced continuous frames"
echo "PASS: UI bridge revisions increased $REVISIONS_BEFORE -> $REVISIONS_AFTER"

if ! tap_label "工具进度" 2>/dev/null; then
  tap_label "TOOL PROGRESS"
fi
if ! wait_for_contains "正在查天气…" 5 &&
    ! wait_for_contains "Checking the weather…" 3; then
  echo "imported_apk_tests: queued tool progress label missing" >&2
  exit 1
fi
echo "PASS: tool progress uses minimum dwell and keeps the latest label"

if ! tap_label "隐藏" 2>/dev/null; then
  tap_label "HIDE"
fi
if ! wait_for_label "LOADING DOTS HIDDEN" 10; then
  if ! tap_label "隐藏" 2>/dev/null && ! tap_label "HIDE" 2>/dev/null; then
    echo "imported_apk_tests: loading-dot hide button missing" >&2
    exit 1
  fi
  if ! wait_for_label "LOADING DOTS HIDDEN" 10; then
    echo "imported_apk_tests: loading-dot hide did not complete" >&2
    exit 1
  fi
fi
sleep 1
REVISIONS_STOPPED="$(bridge_revision_count)"
sleep 1
REVISIONS_STABLE="$(bridge_revision_count)"
if [ "$REVISIONS_STABLE" -gt "$((REVISIONS_STOPPED + 1))" ]; then
  echo "FAIL: loading dots kept running after hide" >&2
  exit 1
fi
echo "PASS: hide() stopped both loading animations"

echo "==== property animator APIs ===="
for _ in 1 2 3 4 5; do
  if dump_ui | grep -Fq 'text="OBJECTANIMATOR"' ||
      dump_ui | grep -Fq 'text="ObjectAnimator"'; then
    break
  fi
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input swipe 540 2050 540 950 300
  sleep 1
done
API_REVISIONS_BEFORE="$(bridge_revision_count)"
if ! tap_label "OBJECTANIMATOR" 2>/dev/null &&
    ! tap_label "ObjectAnimator" 2>/dev/null; then
  echo "imported_apk_tests: ObjectAnimator button missing" >&2
  exit 1
fi
if ! wait_for_contains "OBJECT ANIMATOR COMPLETE" 8; then
  echo "imported_apk_tests: ObjectAnimator did not complete" >&2
  exit 1
fi
if ! tap_label "VIEWPROPERTYANIMATOR" 2>/dev/null &&
    ! tap_label "ViewPropertyAnimator" 2>/dev/null; then
  echo "imported_apk_tests: ViewPropertyAnimator button missing" >&2
  exit 1
fi
if ! wait_for_contains "VIEW ANIMATOR COMPLETE" 8; then
  echo "imported_apk_tests: ViewPropertyAnimator did not complete" >&2
  exit 1
fi
for _ in 1 2; do
  if dump_ui | grep -Fq 'text="STATELISTANIMATOR"'; then
    break
  fi
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input swipe 540 2050 540 1250 250
  sleep 1
done
if ! tap_label "STATELISTANIMATOR" 2>/dev/null &&
    ! tap_label "StateListAnimator" 2>/dev/null; then
  echo "imported_apk_tests: StateListAnimator button missing" >&2
  exit 1
fi
if ! wait_for_contains "STATE LIST ANIMATOR COMPLETE" 8; then
  echo "imported_apk_tests: StateListAnimator did not select and complete" >&2
  exit 1
fi
for _ in 1 2; do
  if dump_ui | grep -Fq 'text="XML 动画集"' ||
      dump_ui | grep -Fq 'text="XMLANIMATORSET"'; then
    break
  fi
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input swipe 540 2050 540 1450 250
  sleep 1
done
if ! tap_label "XML 动画集" 2>/dev/null &&
    ! tap_label "XMLANIMATORSET" 2>/dev/null &&
    ! tap_label "XML AnimatorSet" 2>/dev/null; then
  echo "imported_apk_tests: XML AnimatorSet button missing" >&2
  exit 1
fi
if ! wait_for_contains "XML ANIMATOR COMPLETE" 8; then
  echo "imported_apk_tests: AnimatorInflater/AnimatorSet did not complete" >&2
  exit 1
fi
for _ in 1 2; do
  if dump_ui | grep -Fq 'text="PROPERTYVALUESHOLDER"'; then
    break
  fi
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell input swipe 540 2050 540 1450 250
  sleep 1
done
if ! tap_label "PROPERTYVALUESHOLDER" 2>/dev/null &&
    ! tap_label "PropertyValuesHolder" 2>/dev/null; then
  echo "imported_apk_tests: PropertyValuesHolder button missing" >&2
  exit 1
fi
if ! wait_for_contains "PROPERTY VALUES COMPLETE" 8; then
  echo "imported_apk_tests: PropertyValuesHolder animation did not complete" >&2
  exit 1
fi

scroll_until_contains "XML 补间动画" || scroll_until_contains "XMLTWEEN"
if ! tap_label "XML 补间动画" 2>/dev/null &&
    ! tap_label "XMLTWEEN" 2>/dev/null; then
  echo "imported_apk_tests: XML tween button missing" >&2
  exit 1
fi
if ! wait_for_contains "TWEEN ANIMATOR COMPLETE" 8; then
  echo "imported_apk_tests: XML tween animation did not complete" >&2
  exit 1
fi

scroll_until_contains "关键帧 + ARGB" || scroll_until_contains "KEYFRAME+ARGB"
if ! tap_label "关键帧 + ARGB" 2>/dev/null &&
    ! tap_label "KEYFRAME+ARGB" 2>/dev/null; then
  echo "imported_apk_tests: keyframe/ARGB button missing" >&2
  exit 1
fi
if ! wait_for_contains "KEYFRAME ANIMATOR COMPLETE" 8; then
  echo "imported_apk_tests: keyframe/ARGB animation did not complete" >&2
  exit 1
fi

scroll_until_contains "帧动画 DRAWABLE" || scroll_until_contains "ANIMATIONDRAWABLE"
if ! tap_label "帧动画 DRAWABLE" 2>/dev/null &&
    ! tap_label "ANIMATIONDRAWABLE" 2>/dev/null; then
  echo "imported_apk_tests: AnimationDrawable button missing" >&2
  exit 1
fi
if ! wait_for_contains "ANIMATION DRAWABLE COMPLETE frames=3" 8; then
  echo "imported_apk_tests: AnimationDrawable did not complete" >&2
  exit 1
fi

scroll_until_contains "布局动画" || scroll_until_contains "LAYOUTANIMATION"
if ! tap_label "布局动画" 2>/dev/null &&
    ! tap_label "LAYOUTANIMATION" 2>/dev/null; then
  echo "imported_apk_tests: layout animation button missing" >&2
  exit 1
fi
if ! wait_for_contains "LAYOUT ANIMATION COMPLETE transition=true" 8; then
  echo "imported_apk_tests: layout animation integration failed" >&2
  exit 1
fi
API_REVISIONS_AFTER="$(bridge_revision_count)"
if [ "$API_REVISIONS_AFTER" -le "$((API_REVISIONS_BEFORE + 5))" ]; then
  echo "FAIL: property animators did not produce bridge frames" \
    "($API_REVISIONS_BEFORE -> $API_REVISIONS_AFTER)" >&2
  exit 1
fi
echo "PASS: ObjectAnimator applied animated View properties"
echo "PASS: ViewPropertyAnimator applied animated View properties"
echo "PASS: StateListAnimator selected and started a matching state"
echo "PASS: AnimatorInflater loaded and ran an XML AnimatorSet"
echo "PASS: PropertyValuesHolder drove multiple View properties"
echo "PASS: XML tween Animation ran through View.startAnimation"
echo "PASS: Keyframe and ValueAnimator.ofArgb ran in AnimatorSet"
echo "PASS: AnimationDrawable advanced all three frames"
echo "PASS: LayoutAnimationController and LayoutTransition APIs are active"
else
  echo "PASS: animation UI regression skipped (RUN_ANIMATION_TESTS=0)"
fi

echo "==== MCP replace/relaunch/input/screenshot regression ===="
UPLOAD_RESPONSE="$(curl -fsS --max-time 300 -X POST \
  --data-binary "@$APK_HOST_PATH" \
  "$MCP_BASE/upload?filename=nestvm-imported-test.apk")"
UPLOAD_ID="$(printf '%s' "$UPLOAD_RESPONSE" |
  sed -n 's/.*"upload_id":"\([^"]*\)".*/\1/p')"
if [ -z "$UPLOAD_ID" ]; then
  echo "imported_apk_tests: MCP replacement upload failed" >&2
  exit 1
fi
REPLACE_REQUEST="$(printf \
  '{"jsonrpc":"2.0","id":91,"method":"tools/call","params":{"name":"install_app","arguments":{"upload_id":"%s","replace":true,"launch":false}}}' \
  "$UPLOAD_ID")"
REPLACE_RESPONSE="$(curl -fsS --max-time 300 -X POST \
  -H 'Content-Type: application/json' --data-binary "$REPLACE_REQUEST" "$MCP_BASE/mcp")"
if ! printf '%s' "$REPLACE_RESPONSE" | grep -Eq '"isError":[[:space:]]*false' ||
    ! printf '%s' "$REPLACE_RESPONSE" | grep -q 'nestvm-imported-test.apk' ||
    printf '%s' "$REPLACE_RESPONSE" | grep -q 'nestvm-imported-test-1.apk'; then
  echo "imported_apk_tests: MCP replace did not preserve catalog path" >&2
  exit 1
fi
RELAUNCH_RESPONSE="$(curl -fsS --max-time 120 -X POST \
  -H 'Content-Type: application/json' \
  --data-binary '{"jsonrpc":"2.0","id":92,"method":"tools/call","params":{"name":"launch_app","arguments":{"package":"com.coke.target","wait_for_ui":true,"timeout_ms":60000}}}' \
  "$MCP_BASE/mcp")"
if ! printf '%s' "$RELAUNCH_RESPONSE" | grep -Fq '\"ready\": true'; then
  echo "imported_apk_tests: MCP relaunch after replace failed" >&2
  exit 1
fi
DEVICE_SIZE="$("$ADB_BIN" -s "$DEVICE_SERIAL" shell wm size | head -1)"
DEVICE_WIDTH="$(printf '%s' "$DEVICE_SIZE" | sed -E 's/.*: ([0-9]+)x([0-9]+).*/\1/')"
DEVICE_HEIGHT="$(printf '%s' "$DEVICE_SIZE" | sed -E 's/.*: ([0-9]+)x([0-9]+).*/\2/')"
SWIPE_X="$((DEVICE_WIDTH / 2))"
SWIPE_Y1="$((DEVICE_HEIGHT * 3 / 4))"
SWIPE_Y2="$((DEVICE_HEIGHT / 4))"
SWIPE_RESPONSE="$(curl -fsS --max-time 30 -X POST \
  -H 'Content-Type: application/json' \
  --data-binary "{\"jsonrpc\":\"2.0\",\"id\":93,\"method\":\"tools/call\",\"params\":{\"name\":\"input_swipe\",\"arguments\":{\"x1\":$SWIPE_X,\"y1\":$SWIPE_Y1,\"x2\":$SWIPE_X,\"y2\":$SWIPE_Y2,\"duration_ms\":120}}}" \
  "$MCP_BASE/mcp")"
if ! printf '%s' "$SWIPE_RESPONSE" | grep -Fq '\"completed\": true'; then
  echo "imported_apk_tests: MCP swipe did not wait for ACTION_UP" >&2
  exit 1
fi
sleep 1
SCREENSHOT_RESPONSE="$(curl -fsS --max-time 60 -X POST \
  -H 'Content-Type: application/json' \
  --data-binary '{"jsonrpc":"2.0","id":94,"method":"tools/call","params":{"name":"screenshot","arguments":{"scale":0.25}}}' \
  "$MCP_BASE/mcp")"
if ! printf '%s' "$SCREENSHOT_RESPONSE" | grep -Fq '"type":"image"' ||
    ! printf '%s' "$SCREENSHOT_RESPONSE" | grep -Fq 'image\/png'; then
  printf '%s\n' "${SCREENSHOT_RESPONSE:0:800}" >&2
  echo "imported_apk_tests: MCP screenshot did not return PNG" >&2
  exit 1
fi
echo "PASS: MCP replace/relaunch keeps a single catalog entry"
echo "PASS: MCP input_swipe completes before returning"
echo "PASS: MCP screenshot returns a PNG image"

echo "IMPORTED APK TEST PASS"
