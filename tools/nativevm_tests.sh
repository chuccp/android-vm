#!/usr/bin/env bash
# Guest Native Machine baseline tests: generated ABI manifests, session-owned
# module metadata, ELF loading and AArch64 execution. Guest ELF never uses host
# dlopen/dlsym.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
CPP="$ROOT/app/src/main/cpp"
TARGET_APK="$ROOT/target-app/build/outputs/apk/debug/target-app-debug.apk"
OUT="${TMPDIR:-/tmp}/nestvm_nativevm_tests"
PAYLOAD="$OUT/libhardened_payload.so"
SECTIONLESS="$OUT/libhardened_sectionless.so"
FIXTURE="$OUT/libhardened_fixture.so"
ADVANCED="$OUT/libhardened_advanced.so"
IFUNC_PROVIDER="$OUT/libhardened_ifunc_provider.so"
ANDROID_PACKED="$OUT/libhardened_android_packed.so"
TLS_LIBRARY="$OUT/libhardened_tls.so"
SMC_LIBRARY="$OUT/libhardened_smc.so"
SIGNAL_LIBRARY="$OUT/libhardened_signal.so"
CYCLE_A="$OUT/libcycle_a.so"
CYCLE_B="$OUT/libcycle_b.so"
DIRECT_LIBRARY="$OUT/libdirect_native_fixture.so"
CYCLE_STUBS="$OUT/cycle-stubs"

NDK_CLANG="$(find "$ANDROID_SDK_ROOT/ndk" \
  -path '*/toolchains/llvm/prebuilt/*/bin/clang++' |
  sort -V | tail -1)"
NDK_OBJCOPY="$(dirname "$NDK_CLANG")/llvm-objcopy"
if [ -z "$NDK_CLANG" ]; then
  echo "nativevm_tests: Android NDK clang++ not found" >&2
  exit 1
fi

mkdir -p "$OUT"
mkdir -p "$CYCLE_STUBS"

"$NDK_CLANG" --target=aarch64-linux-android26 -fPIC -shared -nostdlib++ \
  -Wl,-soname,libcycle_a.so \
  "$CPP/tests/nativevm/fixtures/cycle_a_stub.cpp" \
  -o "$CYCLE_STUBS/libcycle_a.so"
"$NDK_CLANG" --target=aarch64-linux-android26 -fPIC -shared -nostdlib++ \
  -Wl,-soname,libcycle_b.so \
  "$CPP/tests/nativevm/fixtures/cycle_b_stub.cpp" \
  -o "$CYCLE_STUBS/libcycle_b.so"

"$NDK_CLANG" --target=aarch64-linux-android26 -fPIC -shared -nostdlib++ \
  -Wl,-soname,libcycle_a.so -L"$CYCLE_STUBS" -Wl,--no-as-needed -lcycle_b \
  "$CPP/tests/nativevm/fixtures/cycle_a.cpp" -o "$CYCLE_A"
"$NDK_CLANG" --target=aarch64-linux-android26 -fPIC -shared -nostdlib++ \
  -Wl,-soname,libcycle_b.so -L"$CYCLE_STUBS" -Wl,--no-as-needed -lcycle_a \
  "$CPP/tests/nativevm/fixtures/cycle_b.cpp" -o "$CYCLE_B"

# 原生直执行试点 fixture：纯 C，无 libc/外部符号/TLS/栈保护。
"$NDK_CLANG" -x c --target=aarch64-linux-android26 -O2 -fPIC -shared -nostdlib \
  -ffreestanding -fno-stack-protector \
  -Wl,-soname,libdirect_native_fixture.so \
  "$CPP/tests/nativevm/fixtures/direct_native_fixture.c" -o "$DIRECT_LIBRARY"
test -s "$DIRECT_LIBRARY"

if [ ! -f "$TARGET_APK" ]; then
  echo "==== build target-app ===="
  (cd "$ROOT" && ./gradlew :target-app:assembleDebug --console=plain)
fi

echo "==== extract arm64 payload ===="
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_payload.so > "$PAYLOAD"
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_fixture.so > "$FIXTURE"
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_advanced.so > "$ADVANCED"
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_ifunc_provider.so > "$IFUNC_PROVIDER"
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_android_packed.so > "$ANDROID_PACKED"
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_tls.so > "$TLS_LIBRARY"
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_smc.so > "$SMC_LIBRARY"
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_signal.so > "$SIGNAL_LIBRARY"
"$NDK_OBJCOPY" --strip-sections "$PAYLOAD" "$SECTIONLESS"
test -s "$PAYLOAD"
test -s "$FIXTURE"
test -s "$ADVANCED"
test -s "$IFUNC_PROVIDER"
test -s "$ANDROID_PACKED"
test -s "$TLS_LIBRARY"
test -s "$SMC_LIBRARY"
test -s "$SIGNAL_LIBRARY"
test -s "$SECTIONLESS"

echo "==== source compliance ===="
if command -v rg >/dev/null 2>&1; then
  if rg -n '\b(dlopen|dlsym)\s*\(' "$CPP/nativevm"; then
    echo "FAIL: nativevm source references host dlopen/dlsym" >&2
    exit 1
  fi
else
  if grep -RInE '(^|[^[:alnum:]_])(dlopen|dlsym)[[:space:]]*\(' \
      "$CPP/nativevm"; then
    echo "FAIL: nativevm source references host dlopen/dlsym" >&2
    exit 1
  fi
fi
echo "PASS: nativevm source has no host dlopen/dlsym"

echo "==== native ABI manifests ===="
"$ROOT/tools/native_abi_audit.sh"

echo "==== compile nativevm payload smoke ===="
"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/a64_decode_smoke.cc" \
  -lm \
  -o "$OUT/a64_decode_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/a64_extended_smoke.cc" \
  -lm \
  -o "$OUT/a64_extended_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/tests/nativevm/sectionless_elf_smoke.cc" \
  -o "$OUT/sectionless_elf_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/a64_payload_smoke.cc" \
  -lm \
  -o "$OUT/a64_payload_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/fixture_load_smoke.cc" \
  -lm \
  -o "$OUT/fixture_load_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/vm_thread_smoke.cc" \
  -lm \
  -o "$OUT/vm_thread_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/tests/nativevm/runtime_pthread_smoke.cc" \
  -lm \
  -o "$OUT/runtime_pthread_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/advanced_load_smoke.cc" \
  -lm \
  -o "$OUT/advanced_load_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/tests/nativevm/direct_exec_smoke.cc" \
  -lm \
  -o "$OUT/direct_exec_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/tests/nativevm/direct_native_runtime_smoke.cc" \
  -lm \
  -o "$OUT/direct_native_runtime_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/native_binding/native_search.cc" \
  "$CPP/tests/nativevm/vm_native_search_smoke.cc" \
  -o "$OUT/vm_native_search_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/android_packed_load_smoke.cc" \
  -lm \
  -o "$OUT/android_packed_load_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/tls_load_smoke.cc" \
  -lm \
  -o "$OUT/tls_load_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/smc_load_smoke.cc" \
  -lm \
  -o "$OUT/smc_load_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/signal_smoke.cc" \
  -lm \
  -o "$OUT/signal_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/signal_load_smoke.cc" \
  -lm \
  -o "$OUT/signal_load_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/vm_format_smoke.cc" \
  -lm \
  -o "$OUT/vm_format_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/pthread_sync_smoke.cc" \
  -lm \
  -o "$OUT/pthread_sync_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/futex_queue_smoke.cc" \
  -lm \
  -o "$OUT/futex_queue_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/thread_identity_smoke.cc" \
  -lm \
  -o "$OUT/thread_identity_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/syscall_core_smoke.cc" \
  -lm \
  -o "$OUT/syscall_core_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/elf_image.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_format.cc" \
  "$CPP/nativevm/vm_math.cc" \
  "$CPP/nativevm/vm_string.cc" \
  "$CPP/nativevm/external_call_io.cc" \
  "$CPP/nativevm/external_call_memory_io.cc" \
  "$CPP/nativevm/external_call_platform.cc" \
  "$CPP/nativevm/external_call_process.cc" \
  "$CPP/nativevm/external_call_pthread.cc" \
  "$CPP/nativevm/external_call_system.cc" \
  "$CPP/nativevm/external_call_time.cc" \
  "$CPP/nativevm/native_runtime.cc" \
  "$CPP/nativevm/module_loader.cc" \
  "$CPP/nativevm/process_fs.cc" \
  "$CPP/nativevm/vm_signal.cc" \
  "$CPP/nativevm/syscall_dispatch.cc" \
  "$CPP/nativevm/syscall_event.cc" \
  "$CPP/nativevm/syscall_fd.cc" \
  "$CPP/nativevm/syscall_io.cc" \
  "$CPP/nativevm/syscall_net.cc" \
  "$CPP/nativevm/syscall_vfs.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/vm_libc_vfs_smoke.cc" \
  -lm \
  -o "$OUT/vm_libc_vfs_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/nativevm/a64_cpu.cc" \
  "$CPP/nativevm/a64_cpu_fp.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_wide.cc" \
  "$CPP/nativevm/a64_cpu_fp_byelem.cc" \
  "$CPP/nativevm/a64_cpu_fp_simd_fp.cc" \
  "$CPP/nativevm/a64_cpu_ctrl.cc" \
  "$CPP/nativevm/a64_cpu_alu.cc" \
  "$CPP/nativevm/a64_cpu_atomic.cc" \
  "$CPP/nativevm/a64_cpu_jit.cc" \
  "$CPP/nativevm/a64_cpu_state.cc" \
  "$CPP/nativevm/a64_cpu_vector.cc" \
  "$CPP/nativevm/a64_crypto.cc" \
  "$CPP/nativevm/a64_cpu_memory.cc" \
  "$CPP/nativevm/vm_futex.cc" \
  "$CPP/nativevm/vm_thread.cc" \
  "$CPP/nativevm/thread_attributes.cc" \
  "$CPP/nativevm/thread_barrier.cc" \
  "$CPP/nativevm/thread_cancel.cc" \
  "$CPP/nativevm/thread_condition.cc" \
  "$CPP/nativevm/thread_mutex.cc" \
  "$CPP/nativevm/thread_rwlock.cc" \
  "$CPP/tests/nativevm/carrier_stress_smoke.cc" \
  -lm \
  -o "$OUT/carrier_stress_smoke"

"$NESTVM_CXX" -std=c++20 -fno-exceptions -fno-rtti -g -O1 \
  -Wall -Wextra -Wno-unused-parameter \
  -pthread \
  -I "$CPP" \
  "$CPP/nativevm/vm_address_space.cc" \
  "$CPP/tests/nativevm/address_space_thread_smoke.cc" \
  -lm \
  -o "$OUT/address_space_thread_smoke"

echo "==== host loader symbol audit ===="
if nm -u "$OUT/a64_payload_smoke" "$OUT/a64_decode_smoke" \
    "$OUT/a64_extended_smoke" "$OUT/fixture_load_smoke" \
    "$OUT/vm_thread_smoke" "$OUT/runtime_pthread_smoke" \
    "$OUT/advanced_load_smoke" \
    "$OUT/direct_native_runtime_smoke" \
    "$OUT/android_packed_load_smoke" \
    "$OUT/tls_load_smoke" \
    "$OUT/smc_load_smoke" \
    "$OUT/signal_smoke" \
    "$OUT/signal_load_smoke" \
    "$OUT/pthread_sync_smoke" "$OUT/futex_queue_smoke" \
    "$OUT/thread_identity_smoke" "$OUT/carrier_stress_smoke" \
    "$OUT/syscall_core_smoke" "$OUT/vm_libc_vfs_smoke" \
    "$OUT/address_space_thread_smoke" |
    awk '{print $NF}' | sed 's/^_//' | rg -q '^(dlopen|dlsym)$'; then
  echo "FAIL: nativevm smoke has a direct host loader import" >&2
  exit 1
fi
echo "PASS: payload smoke has no direct dlopen/dlsym import"

echo "==== execute A64 decode smoke ===="
"$OUT/a64_decode_smoke"

echo "==== execute extended A64 CPU/FP/SIMD smoke ===="
"$OUT/a64_extended_smoke"

echo "==== execute payload through guest VM ===="
"$OUT/a64_payload_smoke" "$PAYLOAD"

echo "==== execute sectionless ELF module ===="
"$OUT/sectionless_elf_smoke" "$SECTIONLESS" hp_alive_7f

echo "==== guest thread/TLS smoke ===="
"$OUT/vm_thread_smoke"

echo "==== guest pthread create/join through runtime ===="
"$OUT/runtime_pthread_smoke" "$PAYLOAD"

echo "==== guest pthread synchronization ===="
"$OUT/pthread_sync_smoke"

echo "==== Guest RELR/IFUNC/dynamic symbols ===="
"$OUT/advanced_load_smoke" "$IFUNC_PROVIDER" "$ADVANCED" "$ANDROID_PACKED" \
  "$CYCLE_A" "$CYCLE_B"
echo "==== direct native hot-library pilot ===="
"$OUT/direct_exec_smoke" "$DIRECT_LIBRARY"
"$OUT/direct_exec_smoke" "$DIRECT_LIBRARY" "$DIRECT_LIBRARY"
"$OUT/direct_native_runtime_smoke" "$DIRECT_LIBRARY"
echo "==== Guest native namespace search ===="
"$OUT/vm_native_search_smoke"

echo "==== Android packed RELA ===="
"$OUT/android_packed_load_smoke" "$IFUNC_PROVIDER" "$ANDROID_PACKED"

echo "==== PT_TLS / per-GuestThread TLS ===="
"$OUT/tls_load_smoke" "$TLS_LIBRARY"

echo "==== Guest self-modifying code / code epoch ===="
"$OUT/smc_load_smoke" "$SMC_LIBRARY"

echo "==== Guest signal handler / mask / pending ===="
"$OUT/signal_smoke"

echo "==== target Guest signal module ===="
"$OUT/signal_load_smoke" "$SIGNAL_LIBRARY"

echo "==== Guest printf/varargs/format ===="
"$OUT/vm_format_smoke"

echo "==== guest futex queue/requeue/wake-op ===="
"$OUT/futex_queue_smoke"

echo "==== guest thread attributes/identity ===="
"$OUT/thread_identity_smoke"

echo "==== carrier scheduling stress ===="
"$OUT/carrier_stress_smoke"

echo "==== Guest syscall/FD/mmap ===="
"$OUT/syscall_core_smoke"

echo "==== Guest libc VFS facade ===="
"$OUT/vm_libc_vfs_smoke"

echo "==== GuestAddressSpace concurrency ===="
"$OUT/address_space_thread_smoke"

echo "==== load payload+fixture module graph ===="
"$OUT/fixture_load_smoke" "$PAYLOAD" "$FIXTURE"

echo "NATIVEVM BASELINE + P0/P1/P2 CORE TESTS ALL PASS"
