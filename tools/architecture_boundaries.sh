#!/usr/bin/env bash
# Mechanical include-boundary checks for the current module boundaries.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CPP="$ROOT/app/src/main/cpp"
status=0

check_forbidden() {
  local directory="$1"
  shift
  local pattern="$1"
  shift
  local matches
  matches="$(rg -n "$pattern" "$CPP/$directory" --glob '*.h' --glob '*.cc' || true)"
  if [ -n "$matches" ]; then
    printf 'boundary violation: %s\n%s\n' "$directory" "$matches" >&2
    status=1
  fi
}

check_forbidden "core" '#include "(framework|bridge|runtime_session|contract|vm_jni|native_binding|diagnostics)/'
check_forbidden "bridge" '#include "(core|framework|runtime_session|contract|vm_jni|native_binding|diagnostics|nativevm|apk_resources|classpath|dex|hostbridge|memory)/'
check_forbidden "model" '#include "(vm|builtins|framework|bridge|contract|vm_jni|native_binding|runtime_session|diagnostics|nativevm|core)/'
check_forbidden "render_contract" '#include "(model|vm|builtins|framework|bridge|contract|vm_jni|native_binding)/'
check_forbidden "apk_resources" '#include "(vm|builtins|framework|bridge|contract|vm_jni|native_binding)/'
check_forbidden "classpath" '#include "(vm|builtins|framework|bridge|contract|vm_jni|native_binding)/'
check_forbidden "nativevm" '#include "(model|vm|builtins|framework|bridge|contract|vm_jni|native_binding)/'
check_forbidden "vm_jni" '#include "(nativevm)/'
check_forbidden "framework" '#include "(bridge/ui_bridge_protocol|contract)/'
check_forbidden "diagnostics" '#include "contract/'
check_forbidden "runtime_session" '#include "(contract|guest_jni|diagnostics)/'

source_splicing="$(
  rg -n '#include ".*\.inc"' "$CPP" \
    --glob '!**/tests/**' --glob '!**/framework/intrinsics/framework_builtins.cc' || true
)"
if [ -n "$source_splicing" ]; then
  printf 'boundary violation: cross-module source splicing\n%s\n' "$source_splicing" >&2
  status=1
fi

if [ -e "$CPP/core/builtins_internal.h" ] ||
   [ -e "$CPP/framework/intrinsics/framework_builtins_internal.h" ]; then
  echo "boundary violation: include-all internal headers still exist" >&2
  status=1
fi

legacy_syscall_files="$(
  find "$CPP/nativevm" "$CPP/tests/nativevm" -maxdepth 1 \
    -name '*guest*' -o -name '*Guest*' -print
)"
if [ -n "$legacy_syscall_files" ]; then
  printf 'boundary violation: legacy Guest syscall files still exist\n%s\n' \
    "$legacy_syscall_files" >&2
  status=1
fi

a64_modules=(
  "$CPP/nativevm/a64_cpu.cc"
  "$CPP/nativevm/a64_cpu_fp.cc"
  "$CPP/nativevm/a64_cpu_jit.cc"
  "$CPP/nativevm/a64_cpu_memory.cc"
  "$CPP/nativevm/a64_cpu_state.cc"
  "$CPP/nativevm/a64_cpu_vector.cc"
  "$CPP/nativevm/a64_cpu_internal.h"
)
for module in "${a64_modules[@]}"; do
  if [ ! -f "$module" ]; then
    echo "boundary violation: missing A64 module $module" >&2
    status=1
  fi
done

for moved_symbol in \
  'A64Cpu::CompileNativeBlock' \
  'A64Cpu::TryExecuteNativeBlock' \
  'A64Cpu::ExecuteVectorPairwise' \
  'A64Cpu::ExecuteAtomicMemory' \
  'A64Cpu::ExecuteFloatingPointSimd' \
  'A64Cpu::A64Cpu('; do
  if rg -F -q -- "$moved_symbol" "$CPP/nativevm/a64_cpu.cc"; then
    echo "boundary violation: $moved_symbol returned to a64_cpu.cc" >&2
    status=1
  fi
done

if [ "$(wc -l < "$CPP/nativevm/a64_cpu.cc")" -gt 1000 ]; then
  echo "boundary violation: a64_cpu.cc exceeded the core dispatcher limit" >&2
  status=1
fi

stale="$(
  rg -n 'src/main/cpp/(jni|session)/|#include "(jni|session)/(session|class_loader|jni_env|native_manager)|nestvm::session::(Session::|LoaderState\b|LoaderRegistry\b|DescriptorToDot\b|DotToDescriptor\b|ReadResource|ReadZip|LookupResource|ParseResource|ReadAsset)' \
    "$CPP" "$ROOT/tools" "$ROOT/README.md" \
    --glob '!**/tests/out/**' --glob '!architecture_boundaries.sh' || true
)"
if [ -n "$stale" ]; then
  printf 'stale module path or namespace:\n%s\n' "$stale" >&2
  status=1
fi

guest_paths="$(
  git -C "$ROOT" ls-files | grep -i 'guest' || true
)"
if [ -n "$guest_paths" ]; then
  printf 'boundary violation: tracked paths still contain guest:\n%s\n' "$guest_paths" >&2
  status=1
fi

if [ "$status" -ne 0 ]; then
  exit 1
fi
echo "PASS: module include boundaries"
