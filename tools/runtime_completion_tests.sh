#!/usr/bin/env bash
# Device-side capability probes hosted by target-app.
#
# Default: unexpected FAIL fails the run; known GAP entries are reported.
# REQUIRE_COMPLETE=1: both FAIL and GAP fail the run.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
DEVICE_SERIAL="${COMPLETION_DEVICE:-emulator-5554}"
ADB="${ADB:-$ANDROID_SDK_ROOT/platform-tools/adb}"
HOST_APK="$ROOT/app/build/outputs/apk/debug/app-debug.apk"
TARGET_APK="$ROOT/target-app/build/outputs/apk/debug/target-app-debug.apk"
MCP_BASE="http://127.0.0.1:18765"
REPORT_DIR="$ROOT/build/reports/runtime-completion"
REPORT="$REPORT_DIR/latest.log"

# JAVA_HOME 优先用环境变量，其次 host_env.sh 由 javac 反推的 JDK 根；
# 两者都没有时不传空值，交给 gradlew 自行探测。
_GRADLE_JAVA_HOME="${JAVA_HOME:-$JAVA_HOME_DIR}"
if [ -n "$_GRADLE_JAVA_HOME" ]; then
  JAVA_HOME="$_GRADLE_JAVA_HOME" "$ROOT/gradlew" -p "$ROOT" :app:assembleDebug :target-app:assembleDebug \
    --console=plain
else
  "$ROOT/gradlew" -p "$ROOT" :app:assembleDebug :target-app:assembleDebug \
    --console=plain
fi

if ! "$ADB" devices | grep -Eq "^${DEVICE_SERIAL}[[:space:]]+device$"; then
  echo "runtime_completion_tests: device $DEVICE_SERIAL is not ready" >&2
  exit 1
fi

"$ADB" -s "$DEVICE_SERIAL" install -r "$HOST_APK" >/dev/null
"$ADB" -s "$DEVICE_SERIAL" shell pm clear com.nestvm.host >/dev/null
"$ADB" -s "$DEVICE_SERIAL" shell am force-stop com.nestvm.host
sleep 5
"$ADB" -s "$DEVICE_SERIAL" logcat -c || true
"$ADB" -s "$DEVICE_SERIAL" forward tcp:18765 tcp:18765 >/dev/null

for _ in $(seq 1 12); do
  "$ADB" -s "$DEVICE_SERIAL" shell am start \
    -n com.nestvm.host/com.nestvm.host.ui.MainActivity >/dev/null 2>&1 || true
  for _ in $(seq 1 5); do
    if curl -fsS "$MCP_BASE/health" 2>/dev/null | grep -q '"ok":true'; then
      break 2
    fi
    sleep 1
  done
  sleep 1
done
if ! curl -fsS "$MCP_BASE/health" 2>/dev/null | grep -q '"ok":true'; then
  echo "runtime_completion_tests: MCP server not ready" >&2
  exit 1
fi

UPLOAD_RESPONSE="$(curl -fsS --max-time 300 -X POST \
  --data-binary "@$TARGET_APK" \
  "$MCP_BASE/upload?filename=runtime-completion.apk")"
UPLOAD_ID="$(printf '%s' "$UPLOAD_RESPONSE" |
  sed -n 's/.*"upload_id":"\([^"]*\)".*/\1/p')"
if [ -z "$UPLOAD_ID" ]; then
  echo "runtime_completion_tests: upload failed: $UPLOAD_RESPONSE" >&2
  exit 1
fi

INSTALL_REQUEST="$(printf \
  '{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"install_app","arguments":{"upload_id":"%s","replace":true,"launch":false}}}' \
  "$UPLOAD_ID")"
INSTALL_RESPONSE="$(curl -fsS --max-time 300 -X POST \
  -H 'Content-Type: application/json' \
  --data-binary "$INSTALL_REQUEST" "$MCP_BASE/mcp")"
if ! printf '%s' "$INSTALL_RESPONSE" | grep -q '"isError":false'; then
  echo "runtime_completion_tests: install failed: $INSTALL_RESPONSE" >&2
  exit 1
fi

"$ADB" -s "$DEVICE_SERIAL" shell run-as com.nestvm.host \
  mkdir -p files/apps/com.coke.target/files
"$ADB" -s "$DEVICE_SERIAL" shell run-as com.nestvm.host \
  touch files/apps/com.coke.target/files/run_completion_probe
"$ADB" -s "$DEVICE_SERIAL" logcat -c || true

LAUNCH_RESPONSE="$(curl -fsS --max-time 120 -X POST \
  -H 'Content-Type: application/json' \
  --data-binary '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"launch_app","arguments":{"package":"com.coke.target","wait_for_ui":true,"timeout_ms":60000}}}' \
  "$MCP_BASE/mcp")"
if ! printf '%s' "$LAUNCH_RESPONSE" | grep -q '"isError":false'; then
  echo "runtime_completion_tests: launch failed: $LAUNCH_RESPONSE" >&2
  exit 1
fi

SUMMARY=""
for _ in $(seq 1 180); do
  SUMMARY="$("$ADB" -s "$DEVICE_SERIAL" logcat -d -s NestVmCompletionProbe:I |
    grep 'SUMMARY ' | tail -1 || true)"
  if [ -n "$SUMMARY" ]; then
    break
  fi
  sleep 1
done

mkdir -p "$REPORT_DIR"
"$ADB" -s "$DEVICE_SERIAL" logcat -d -s NestVmCompletionProbe:I > "$REPORT"
if [ -z "$SUMMARY" ]; then
  echo "runtime_completion_tests: no completion summary" >&2
  tail -100 "$REPORT" >&2
  exit 1
fi

PASSED="$(printf '%s' "$SUMMARY" | sed -n 's/.*pass=\([0-9]*\).*/\1/p')"
GAPS="$(printf '%s' "$SUMMARY" | sed -n 's/.*gap=\([0-9]*\).*/\1/p')"
FAILED="$(printf '%s' "$SUMMARY" | sed -n 's/.*fail=\([0-9]*\).*/\1/p')"
RESULT_COUNT="$(grep -c 'RESULT id=' "$REPORT" || true)"
TOTAL="$((PASSED + GAPS + FAILED))"
DUPLICATES="$(sed -n 's/.*RESULT id=\([^ ]*\).*/\1/p' "$REPORT" | sort | uniq -d)"

printf 'runtime completion: pass=%s gap=%s fail=%s\n' "$PASSED" "$GAPS" "$FAILED"
grep 'status=GAP' "$REPORT" || true
if [ "$RESULT_COUNT" -ne "$TOTAL" ]; then
  echo "runtime_completion_tests: summary/result count mismatch" >&2
  exit 1
fi
if [ -n "$DUPLICATES" ]; then
  echo "runtime_completion_tests: duplicate case ids: $DUPLICATES" >&2
  exit 1
fi
if [ "$FAILED" -ne 0 ]; then
  grep 'status=FAIL' "$REPORT" >&2 || true
  exit 1
fi
if [ "${REQUIRE_COMPLETE:-0}" = "1" ] && [ "$GAPS" -ne 0 ]; then
  echo "runtime_completion_tests: capabilities still incomplete" >&2
  exit 1
fi

echo "RUNTIME COMPLETION BASELINE PASS"
echo "report: $REPORT"
