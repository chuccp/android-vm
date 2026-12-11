#!/usr/bin/env bash
# 设备模式底座（DEXVM_DEVICE=1）：解析 adb / NDK clang++ / cmake / ninja，按在线
# 设备 ABI 建一套 CMake 静态库，供 tools/dexvm_cxx_device.sh 链接。
#
# 目标：tools/*_tests.sh 零改动。它们照旧调 "$DEXVM_CXX" 编 tests/core/*.cc、照旧
# 执行 "$OUT/<bin>" <宿主路径参数>；设备模式下 DEXVM_CXX 换成包装器，产物是 bash
# 垫片（推送 + adb shell 运行 + 回传退出码与输出文件）。
#
# 可覆盖环境变量：
#   DEXVM_DEV_API(31) DEXVM_DEV_ABI DEXVM_DEV_DIR DEXVM_DEV_BUILD
#   DEXVM_DEV_ADB DEXVM_DEV_NDK DEXVM_DEV_CMAKE DEXVM_DEV_NINJA
#   DEXVM_DEV_NO_BUILD=1  只解析工具链，不建静态库（device_run.sh 用）

DEXVM_DEV_API="${DEXVM_DEV_API:-31}"
DEXVM_DEV_DIR="${DEXVM_DEV_DIR:-/data/local/tmp/dexvm_dev}"
DEXVM_DEV_BUILD="${DEXVM_DEV_BUILD:-${TMPDIR:-/tmp}/dexvm-device-build}"

# 宿主形态：msys（Git Bash/Cygwin）/ wsl / native —— 决定是否把 POSIX 路径转成
# Windows 路径再喂给 SDK 的 .exe 工具。
case "$(uname -s 2>/dev/null || echo unknown)" in
  MINGW*|MSYS*|CYGWIN*) DEXVM_HOST_KIND=msys ;;
  Linux)
    if [ -n "${WSL_DISTRO_NAME:-}" ]; then DEXVM_HOST_KIND=wsl; else DEXVM_HOST_KIND=native; fi
    ;;
  *) DEXVM_HOST_KIND=native ;;
esac

dexvm_native_path() {
  case "$DEXVM_HOST_KIND" in
    msys) cygpath -w "$1" 2>/dev/null || printf '%s' "$1" ;;
    wsl)  wslpath -w "$1" 2>/dev/null || printf '%s' "$1" ;;
    *)    printf '%s' "$1" ;;
  esac
}

# adb 调用必须按命令关掉 MSYS 路径改写：设备路径 /data/local/tmp/... 会被改成
# C:/Program Files/Git/data/local/tmp/...，推送直接失败。源路径已由
# dexvm_native_path 显式转换过，这里只需要保护设备侧路径。
dexvm_adb() {
  if [ "$DEXVM_HOST_KIND" = "msys" ]; then
    MSYS_NO_PATHCONV=1 "$DEXVM_DEV_ADB" "$@"
  else
    "$DEXVM_DEV_ADB" "$@"
  fi
}

DEXVM_DEV_CPP="$DEXVM_REPO/app/src/main/cpp"

# ---- adb ----
if [ -z "${DEXVM_DEV_ADB:-}" ]; then
  for _c in "$ANDROID_SDK_ROOT/platform-tools/adb.exe" "$ANDROID_SDK_ROOT/platform-tools/adb"; do
    if [ -x "$_c" ]; then DEXVM_DEV_ADB="$_c"; break; fi
  done
fi
if [ -z "${DEXVM_DEV_ADB:-}" ]; then
  _p="$(command -v adb 2>/dev/null || true)"
  if [ -n "$_p" ]; then DEXVM_DEV_ADB="$_p"; fi
fi
if [ -z "${DEXVM_DEV_ADB:-}" ]; then
  echo "device_env: adb not found (set DEXVM_DEV_ADB)" >&2
  exit 1
fi

# ---- 设备 ABI ----
if [ -z "${DEXVM_DEV_ABI:-}" ]; then
  _abi="$(dexvm_adb shell getprop ro.product.cpu.abilist 2>/dev/null | tr -d '\r' | head -1)"
  DEXVM_DEV_ABI="${_abi%%,*}"
fi
if [ -z "$DEXVM_DEV_ABI" ]; then
  echo "device_env: no online device (check adb devices)" >&2
  exit 1
fi
case "$DEXVM_DEV_ABI" in
  arm64-v8a)   DEXVM_DEV_TRIPLE="aarch64-linux-android$DEXVM_DEV_API" ;;
  x86_64)      DEXVM_DEV_TRIPLE="x86_64-linux-android$DEXVM_DEV_API" ;;
  x86)         DEXVM_DEV_TRIPLE="i686-linux-android$DEXVM_DEV_API" ;;
  armeabi-v7a) DEXVM_DEV_TRIPLE="armv7a-linux-androideabi$DEXVM_DEV_API" ;;
  *) echo "device_env: unsupported ABI: $DEXVM_DEV_ABI" >&2; exit 1 ;;
esac

# ---- NDK / cmake / ninja ----
if [ -z "${DEXVM_DEV_NDK:-}" ]; then
  _ndk="$(ls -1d "$ANDROID_SDK_ROOT"/ndk/* 2>/dev/null | sort -V | tail -1)"
  if [ -n "$_ndk" ]; then DEXVM_DEV_NDK="$_ndk"; fi
fi
if [ -z "${DEXVM_DEV_NDK_CXX:-}" ]; then
  for _h in windows-x86_64 linux-x86_64 darwin-x86_64; do
    for _c in "$DEXVM_DEV_NDK/toolchains/llvm/prebuilt/$_h/bin/clang++.exe" \
              "$DEXVM_DEV_NDK/toolchains/llvm/prebuilt/$_h/bin/clang++"; do
      if [ -x "$_c" ]; then DEXVM_DEV_NDK_CXX="$_c"; break; fi
    done
    if [ -n "${DEXVM_DEV_NDK_CXX:-}" ]; then break; fi
  done
fi
if [ -z "${DEXVM_DEV_CMAKE:-}" ]; then
  for _c in "$ANDROID_SDK_ROOT/cmake/3.22.1/bin/cmake.exe" "$ANDROID_SDK_ROOT/cmake/3.22.1/bin/cmake"; do
    if [ -x "$_c" ]; then DEXVM_DEV_CMAKE="$_c"; break; fi
  done
fi
if [ -z "${DEXVM_DEV_CMAKE:-}" ]; then
  _p="$(command -v cmake 2>/dev/null || true)"
  if [ -n "$_p" ]; then DEXVM_DEV_CMAKE="$_p"; fi
fi
if [ -z "${DEXVM_DEV_NINJA:-}" ]; then
  for _c in "$ANDROID_SDK_ROOT/cmake/3.22.1/bin/ninja.exe" "$ANDROID_SDK_ROOT/cmake/3.22.1/bin/ninja"; do
    if [ -x "$_c" ]; then DEXVM_DEV_NINJA="$_c"; break; fi
  done
fi
if [ -z "${DEXVM_DEV_NINJA:-}" ]; then
  _p="$(command -v ninja 2>/dev/null || true)"
  if [ -n "$_p" ]; then DEXVM_DEV_NINJA="$_p"; fi
fi
for _need in DEXVM_DEV_NDK DEXVM_DEV_NDK_CXX DEXVM_DEV_CMAKE DEXVM_DEV_NINJA; do
  eval "_v=\$$_need"
  if [ -z "$_v" ]; then
    echo "device_env: $_need not resolved (set it explicitly)" >&2
    exit 1
  fi
done

DEXVM_DEV_CMAKE_DIR="$DEXVM_DEV_BUILD/cmake-$DEXVM_DEV_ABI-$DEXVM_DEV_API"

if [ "${DEXVM_DEV_NO_BUILD:-0}" != "1" ]; then
  mkdir -p "$DEXVM_DEV_BUILD"
  if [ ! -f "$DEXVM_DEV_CMAKE_DIR/build.ninja" ]; then
    _tc="$(dexvm_native_path "$DEXVM_DEV_NDK/build/cmake/android.toolchain.cmake")"
    _nj="$(dexvm_native_path "$DEXVM_DEV_NINJA")"
    "$DEXVM_DEV_CMAKE" -S "$(dexvm_native_path "$DEXVM_DEV_CPP")" \
      -B "$(dexvm_native_path "$DEXVM_DEV_CMAKE_DIR")" -G Ninja \
      "-DCMAKE_MAKE_PROGRAM=$_nj" "-DCMAKE_TOOLCHAIN_FILE=$_tc" \
      "-DANDROID_ABI=$DEXVM_DEV_ABI" "-DANDROID_PLATFORM=android-$DEXVM_DEV_API" \
      -DCMAKE_BUILD_TYPE=Debug || { echo "device_env: cmake configure failed" >&2; exit 1; }
  fi
  "$DEXVM_DEV_NINJA" -C "$(dexvm_native_path "$DEXVM_DEV_CMAKE_DIR")" || {
    echo "device_env: static lib build failed" >&2; exit 1; }
fi

export DEXVM_DEV_API DEXVM_DEV_ABI DEXVM_DEV_TRIPLE DEXVM_DEV_DIR DEXVM_DEV_BUILD \
       DEXVM_DEV_ADB DEXVM_DEV_NDK DEXVM_DEV_NDK_CXX DEXVM_DEV_CMAKE DEXVM_DEV_NINJA \
       DEXVM_DEV_CMAKE_DIR DEXVM_DEV_CPP DEXVM_HOST_KIND
