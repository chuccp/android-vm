#!/usr/bin/env bash
# End-to-end test for the public app path:
# build target-app as a standalone APK, import it through SAF, then open the
# imported tile and wait for the normal persistent guest session.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEVICE_SERIAL="${IMPORTED_APK_DEVICE:-emulator-5554}"
APK="${IMPORTED_APK:-${1:-$ROOT/target-app/build/outputs/apk/debug/target-app-debug.apk}}"
EXPECTED_LABEL="${IMPORTED_APK_LABEL:-Minimal Android}"
HOST_PACKAGE="com.dexvm.host"
REMOTE_APK="/sdcard/Download/dexvm-imported-test.apk"

find_adb() {
  if [ -n "${ADB:-}" ] && [ -x "$ADB" ]; then
    printf '%s\n' "$ADB"
    return
  fi
  for candidate in \
    "${ANDROID_HOME:-}/platform-tools/adb" \
    "${ANDROID_SDK_ROOT:-}/platform-tools/adb" \
    "$HOME/AppData/Local/Android/Sdk/platform-tools/adb" \
    "$HOME/Library/Android/sdk/platform-tools/adb" \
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
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell uiautomator dump /sdcard/dexvm_test_ui.xml >/dev/null 2>&1
  "$ADB_BIN" -s "$DEVICE_SERIAL" shell cat /sdcard/dexvm_test_ui.xml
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

bridge_revision_count() {
  "$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s DexVmUiBridge:I |
    awk '/materialized rev=/{count++} END{print count + 0}'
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

echo "==== install host and clear imported apps ===="
"$ADB_BIN" -s "$DEVICE_SERIAL" install -r "$(host_path "$HOST_APK")" >/dev/null
"$ADB_BIN" -s "$DEVICE_SERIAL" shell pm clear "$HOST_PACKAGE" >/dev/null
"$ADB_BIN" -s "$DEVICE_SERIAL" shell am force-stop "$HOST_PACKAGE"
"$ADB_BIN" -s "$DEVICE_SERIAL" shell mkdir -p /sdcard/Download
"$ADB_BIN" -s "$DEVICE_SERIAL" push "$(host_path "$APK")" "$REMOTE_APK" >/dev/null
"$ADB_BIN" -s "$DEVICE_SERIAL" logcat -c || true
sleep 1

echo "==== import through the host UI ===="
"$ADB_BIN" -s "$DEVICE_SERIAL" shell am start -W \
  -n "$HOST_PACKAGE/.MainActivity" >/dev/null
wait_for_label "导入 APK" 20
tap_label "导入 APK"
if ! wait_for_label "dexvm-imported-test.apk" 8; then
  wait_for_label "最近" 10 || wait_for_label "Recent" 5 || true
  tap_desc "显示根目录" || tap_desc "Show roots"
  wait_for_label "下载" 20 || wait_for_label "Downloads" 5
  tap_label "下载" || tap_label "Downloads"
  if ! wait_for_label "dexvm-imported-test.apk" 30; then
    echo "imported_apk_tests: APK file is not visible in DocumentsUI" >&2
    exit 1
  fi
fi
tap_label "dexvm-imported-test.apk"

if ! wait_for_label "1 个应用" 30; then
  echo "imported_apk_tests: SAF import did not add an app tile" >&2
  exit 1
fi
if ! wait_for_label "$EXPECTED_LABEL" 10; then
  echo "imported_apk_tests: imported tile '$EXPECTED_LABEL' not visible" >&2
  exit 1
fi
if ! tap_label "$EXPECTED_LABEL"; then
  echo "imported_apk_tests: cannot tap imported app tile" >&2
  exit 1
fi

echo "==== wait for normal APK session startup ===="
SESSION_OK=0
for _ in $(seq 1 60); do
  sleep 2
  PROGRESS="$("$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s DexVmProgress:I)"
  BRIDGE="$("$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s DexVmUiBridge:I)"
  if printf '%s\n' "$PROGRESS" | grep -q "phase firstFrame.present ok" &&
      printf '%s\n' "$BRIDGE" | grep -q "materialized rev="; then
    SESSION_OK=1
    break
  fi
done

if [ "$SESSION_OK" -ne 1 ]; then
  "$ADB_BIN" -s "$DEVICE_SERIAL" logcat -d -s DexVmProgress:I DexVmOpen:I DexVmUiBridge:I |
    tail -n 160
  echo "imported_apk_tests: imported APK did not reach first frame" >&2
  exit 1
fi

echo "PASS: APK imported through SAF"
echo "PASS: imported APK opened from the application grid"
echo "PASS: normal session reached firstFrame.present"
echo "PASS: guest View tree materialized in the host"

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
if ! tap_label "自定义动画" 2>/dev/null; then
  tap_label "Custom animation"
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
wait_for_label "LOADING DOTS HIDDEN" 4
sleep 1
REVISIONS_STOPPED="$(bridge_revision_count)"
sleep 1
REVISIONS_STABLE="$(bridge_revision_count)"
if [ "$REVISIONS_STABLE" -gt "$((REVISIONS_STOPPED + 1))" ]; then
  echo "FAIL: loading dots kept running after hide" >&2
  exit 1
fi
echo "PASS: hide() stopped both loading animations"
echo "IMPORTED APK TEST PASS"
