#!/usr/bin/env bash
# P0 Guest Native VM ABI census: JNI slots, Bionic symbols, target ELF needs,
# A64 instructions, device public libraries and Guest ABI layouts.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${NATIVE_MANIFEST_OUT:-$ROOT/build/native-manifests}"
TARGET_APK="$ROOT/target-app/build/outputs/apk/debug/target-app-debug.apk"

if [ ! -f "$TARGET_APK" ]; then
  GRADLE="$(ls "$HOME"/.gradle/wrapper/dists/gradle-9.6.0-bin/*/gradle-9.6.0/bin/gradle 2>/dev/null | head -1 || true)"
  if [ -z "$GRADLE" ]; then
    echo "native_abi_audit: gradle 9.6.0 distribution not found" >&2
    exit 1
  fi
  "$GRADLE" -p "$ROOT" :target-app:assembleDebug --console=plain
fi

ARGS=(--root "$ROOT" --out "$OUT" --apk "$TARGET_APK")
if [ -n "${NATIVE_ABI_DEVICE:-}" ]; then
  ARGS+=(--device "$NATIVE_ABI_DEVICE")
fi
python3 "$ROOT/tools/generate_native_manifests.py" "${ARGS[@]}"
python3 "$ROOT/tools/bionic_symbol_audit.py" \
  --root "$ROOT" \
  --manifest "$OUT/bionic_symbols.generated.tsv" \
  --output "$OUT/bionic_symbol_coverage.tsv"

python3 - "$OUT" <<'PY'
import json
import pathlib
import sys

out = pathlib.Path(sys.argv[1])
platform = json.loads((out / "native_platform_manifest.json").read_text())
target = json.loads((out / "target_native_requirements.json").read_text())

expected = {
    "env_total": 233,
    "env_reserved": 4,
    "env_callable": 229,
    "vm_total": 8,
    "vm_reserved": 3,
    "vm_callable": 5,
}
for key, value in expected.items():
    actual = platform["jni"][key]
    if actual != value:
        raise SystemExit(f"FAIL: JNI {key}={actual}, expected {value}")

if not target["modules"]:
    raise SystemExit("FAIL: target APK has no arm64 native modules")
if target["unresolved_symbols"]:
    names = ", ".join(
        f"{row['module']}:{row['symbol']}" for row in target["unresolved_symbols"]
    )
    raise SystemExit(f"FAIL: unresolved target native symbols: {names}")

for module in target["modules"]:
    for align in module["load_alignments"]:
        if int(align, 16) < 0x1000:
            raise SystemExit(f"FAIL: invalid LOAD alignment {align} in {module['path']}")

import re

slot_text = (out / "jni_slots.generated.inc").read_text()
slot_rows = re.findall(
    r"^NESTVM_JNI_SLOT\((env|vm), (\w+), (\d+), ([01])\)$",
    slot_text,
    re.MULTILINE,
)
if len(slot_rows) != 241:
    raise SystemExit(f"FAIL: generated JNI slot rows={len(slot_rows)}, expected 241")
for interface, expected_count in (("env", 233), ("vm", 8)):
    rows = [row for row in slot_rows if row[0] == interface]
    offsets = [int(row[2]) for row in rows]
    if len(rows) != expected_count:
        raise SystemExit(f"FAIL: {interface} slot rows={len(rows)}")
    if offsets != list(range(0, expected_count * 8, 8)):
        raise SystemExit(f"FAIL: {interface} slot offsets are not contiguous")
reserved = [row for row in slot_rows if row[3] == "0"]
if len(reserved) != 7:
    raise SystemExit(f"FAIL: reserved JNI slots={len(reserved)}, expected 7")

device = platform.get("device", {})
if device.get("available"):
    public_count = sum(
        len(entries) for entries in device.get("public_libraries", {}).values()
    )
    if public_count == 0:
        raise SystemExit("FAIL: device public.libraries manifest is empty")
    layout = platform.get("guest_abi_layout_available")
    if not layout:
        raise SystemExit("FAIL: Guest ABI layout probe unavailable on requested device")

print("PASS: JNI ABI 233 + 8 slots")
print("PASS: target native undefined symbols resolved or classified")
print(f"PASS: target native modules={len(target['modules'])}")
print(f"PASS: target unique undefined={target['unique_undefined_symbol_count']}")
print(f"PASS: native manifests written to {out}")
PY

if command -v rg >/dev/null 2>&1; then
  if rg -n '\b(dlopen|dlsym)\s*\(' "$ROOT/app/src/main/cpp/nativevm"; then
    echo "FAIL: nativevm source references host dlopen/dlsym" >&2
    exit 1
  fi
else
  if grep -RInE '(^|[^[:alnum:]_])(dlopen|dlsym)[[:space:]]*\(' \
      "$ROOT/app/src/main/cpp/nativevm"; then
    echo "FAIL: nativevm source references host dlopen/dlsym" >&2
    exit 1
  fi
fi
echo "PASS: nativevm source has no host dlopen/dlsym"

HOST_LOADER_FILE="$ROOT/app/src/main/cpp/native_binding/native_manager.cc"
if command -v rg >/dev/null 2>&1; then
  HOST_LOADER_FILES="$(rg -l '\b(dlopen|dlsym|dlclose)\s*\(' \
    "$ROOT/app/src/main/cpp" -g '*.cc' -g '*.h' -g '!**/tests/**' || true)"
else
  HOST_LOADER_FILES="$(grep -RIlE \
    '(^|[^[:alnum:]_])(dlopen|dlsym|dlclose)[[:space:]]*\(' \
    "$ROOT/app/src/main/cpp" --include='*.cc' --include='*.h' |
    grep -v '/tests/' || true)"
fi
if [ -n "$HOST_LOADER_FILES" ]; then
  while IFS= read -r file; do
    if [ -n "$file" ] && [ "$file" != "$HOST_LOADER_FILE" ]; then
      echo "FAIL: unexpected host loader reference: $file" >&2
      exit 1
    fi
  done <<< "$HOST_LOADER_FILES"
fi
if ! grep -Fq '#if NESTVM_ALLOW_HOST_ABI_GUEST' "$HOST_LOADER_FILE" ||
   ! grep -Eq 'option\(NESTVM_ALLOW_HOST_ABI_GUEST[[:space:]].*[[:space:]]OFF\)' \
     "$ROOT/app/src/main/cpp/CMakeLists.txt"; then
  echo "FAIL: x86_64 host-ABI guest backend is not build-gated with default OFF" >&2
  exit 1
fi
echo "PASS: production host loader calls confined to native_binding/native_manager.cc"
echo "PASS: x86_64 host-ABI guest backend is opt-in; CMake default OFF"

echo "PASS: native ABI audit"
