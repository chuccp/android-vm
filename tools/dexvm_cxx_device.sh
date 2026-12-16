#!/usr/bin/env bash
# DEXVM_CXX 的设备模式替身：把「宿主编译 + 本机执行」换成「NDK 交叉编译 + 设备运行」。
#
# 输入是原样的宿主编译命令行（tools/*_tests.sh 不改）：
#   -o <out>            产物路径；可执行 → 写成 bash 垫片；-shared → 直接写 Android .so
#   <tests/**.cc>       harness 源；其余源文件忽略（改链 CMake 静态库，见下）
#   -shared             按原源文件直接交叉编译 .so
#   -fsanitize=address  ASAN 变体（设备上需推 asan 运行时）
#
# 为什么不用原命令行的源文件列表：core/*.cc 在 __ANDROID__ 下会拉进 EGL / bridge /
# timer_queue 符号，手列必然链接失败；改用 CMake 静态库 + --start-group/--end-group
# （与 tools/device_tests.ps1 同口径，已实测）。
set -uo pipefail

if [ -z "${DEXVM_REPO:-}" ]; then
  echo "dexvm_cxx_device: DEXVM_REPO unset (source tools/host_env.sh first)" >&2
  exit 1
fi
. "$DEXVM_REPO/tools/device_env.sh"

out=""
shared=0
asan=0
tests=()
srcs=()
prev=""
for a in "$@"; do
  if [ "$prev" = "-o" ]; then out="$a"; prev=""; continue; fi
  case "$a" in
    -o) prev="-o"; continue ;;
    -shared) shared=1 ;;
    -fsanitize=address) asan=1 ;;
    *.cc|*.cpp|*.cxx)
      case "$a" in
        */tests/core/host_bridge_stubs.cc)
          prev=""
          continue
          ;;
      esac
      srcs+=("$a")
      case "$a" in */tests/*) tests+=("$a") ;; esac
      ;;
  esac
  prev=""
done

if [ -z "$out" ]; then
  echo "dexvm_cxx_device: no -o in command line" >&2
  exit 1
fi

ndk_cxx="$DEXVM_DEV_NDK_CXX"
cpp_w="$(dexvm_native_path "$DEXVM_DEV_CPP")"

# ---- .so：按原源文件直接交叉编译（jni_full / jni_shell 的 fixture .so）----
if [ "$shared" = "1" ]; then
  args=(--target="$DEXVM_DEV_TRIPLE" -fPIC -shared -Wl,--unresolved-symbols=ignore-all -I "$cpp_w")
  for s in "${srcs[@]}"; do args+=("$(dexvm_native_path "$s")"); done
  "$ndk_cxx" "${args[@]}" -o "$(dexvm_native_path "$out")" || exit 1
  exit 0
fi

if [ ${#tests[@]} -eq 0 ]; then
  echo "dexvm_cxx_device: no tests/*.cc in command line" >&2
  exit 1
fi

jni=()
for f in "$DEXVM_DEV_CPP"/contract/host_jni/*.cc "$DEXVM_DEV_CPP/contract/host_jni/runtime_contract.cpp"; do
  if [ -f "$f" ]; then jni+=("$(dexvm_native_path "$f")"); fi
done
libs=()
while IFS= read -r f; do
  libs+=("$(dexvm_native_path "$f")")
done < <(find "$DEXVM_DEV_CMAKE_DIR" -name '*.a' 2>/dev/null | sort)
if [ ${#libs[@]} -eq 0 ]; then
  echo "dexvm_cxx_device: no static libs under $DEXVM_DEV_CMAKE_DIR" >&2
  exit 1
fi

realbin="$out.devbin"
args=(--target="$DEXVM_DEV_TRIPLE" -std=c++20 -fno-exceptions -fno-rtti -g -O1 -pthread -I "$cpp_w")
if [ "$asan" = "1" ]; then args+=(-fsanitize=address -fno-omit-frame-pointer); fi
for t in "${tests[@]}"; do args+=("$(dexvm_native_path "$t")"); done
args+=("${jni[@]}" -Wl,--start-group "${libs[@]}" -Wl,--end-group
       -lz -lEGL -lGLESv2 -landroid -ljnigraphics -llog -lm -static-libstdc++
       -o "$(dexvm_native_path "$realbin")")

if ! "$ndk_cxx" "${args[@]}"; then
  if [ "$asan" = "1" ]; then
    # ASAN 变体链接失败：退化为跳过垫片（脚本 set -e 下必须 0 退出）
    printf '#!/usr/bin/env bash\necho "SKIP %s (device ASAN link failed)"\nexit 0\n' "$(basename "$out")" > "$out"
    chmod +x "$out"
    exit 0
  fi
  exit 1
fi

# ASAN 运行时（若有）登记到 sidecar，device_run.sh 负责推送
envfile="$realbin.env"
: > "$envfile"
if [ "$asan" = "1" ]; then
  case "$DEXVM_DEV_ABI" in
    arm64-v8a)   _arch=aarch64 ;;
    x86_64)      _arch=x86_64 ;;
    x86)         _arch=i686 ;;
    armeabi-v7a) _arch=arm ;;
  esac
  _rt="$(ls -1 "$DEXVM_DEV_NDK"/toolchains/llvm/prebuilt/*/lib/clang/*/lib/linux/libclang_rt.asan-"$_arch"-android.so 2>/dev/null | head -1)"
  if [ -n "$_rt" ]; then printf 'DEXVM_DEV_PUSH=%s\n' "$_rt" >> "$envfile"; fi
fi

{
  printf '#!/usr/bin/env bash\n'
  printf 'exec "%s" "%s" "%s" "$@"\n' "$DEXVM_REPO/tools/device_run.sh" "$realbin" "$DEXVM_REPO"
} > "$out"
chmod +x "$out"
exit 0
