#!/usr/bin/env bash
# 宿主测试公共环境：工具链解析。
#
# 背景：tools/*_tests.sh 原本写死 macOS 的编译器调用（xcrun）与 javac/d8/
# android.jar 路径，只能在 macOS 上跑。改为在这里统一解析，各脚本只 source 本文件。
#
# 用法（在各脚本 ROOT/REPO_ROOT 定义之后）:
#   . "$ROOT/tools/host_env.sh"
#
# 可用环境变量覆盖（都可省略）:
#   DEXVM_CXX / DEXVM_CC        C++ / C 编译器（默认 clang++ > g++）
#   DEXVM_JAVAC / JAVA_HOME_DIR javac 及其 JDK 根
#   DEXVM_D8 / DEXVM_AAPT2      d8 / aapt2 可执行文件
#   DEXVM_ANDROID_JAR           android.jar
#   DEXVM_NDK_INCLUDE           NDK sysroot include（含 jni.h）
#   ANDROID_SDK_ROOT            Android SDK 根（否则读 local.properties）

DEXVM_REPO="${ROOT:-${REPO_ROOT:-}}"

# ---- C++ / C 编译器 ----
# 设备模式（DEXVM_DEVICE=1）不需要宿主编译器：DEXVM_CXX 会被换成 NDK 交叉编译
# 包装器，见文件末尾的设备模式段。
if [ "${DEXVM_DEVICE:-0}" != "1" ] && [ -z "${DEXVM_CXX:-}" ]; then
  if command -v clang++ >/dev/null 2>&1; then
    DEXVM_CXX=clang++
  elif command -v g++ >/dev/null 2>&1; then
    DEXVM_CXX=g++
  else
    echo "host_env: 未找到 C++ 编译器（设置 DEXVM_CXX）" >&2
    exit 1
  fi
fi
if [ "${DEXVM_DEVICE:-0}" != "1" ] && [ -z "${DEXVM_CC:-}" ]; then
  if command -v clang >/dev/null 2>&1; then
    DEXVM_CC=clang
  elif command -v gcc >/dev/null 2>&1; then
    DEXVM_CC=gcc
  else
    DEXVM_CC="$DEXVM_CXX"
  fi
fi

# ---- Android SDK 根 ----
if [ -z "${ANDROID_SDK_ROOT:-}" ]; then
  if [ -n "${ANDROID_HOME:-}" ]; then
    ANDROID_SDK_ROOT="$ANDROID_HOME"
  elif [ -n "$DEXVM_REPO" ] && [ -f "$DEXVM_REPO/local.properties" ]; then
    ANDROID_SDK_ROOT="$(sed -n 's/^sdk\.dir=//p' "$DEXVM_REPO/local.properties" | head -1 \
      | sed -e 's/\\:/:/g' -e 's/\\\\/\//g')"
  fi
fi

# ---- javac / JDK ----
if [ -z "${DEXVM_JAVAC:-}" ]; then
  if [ -n "${JAVA_HOME:-}" ] && [ -x "$JAVA_HOME/bin/javac" ]; then
    DEXVM_JAVAC="$JAVA_HOME/bin/javac"
  elif command -v javac >/dev/null 2>&1; then
    DEXVM_JAVAC="$(command -v javac)"
  fi
fi
JAVAC="${DEXVM_JAVAC:-}"
if [ -z "${JAVA_HOME_DIR:-}" ] && [ -n "$JAVAC" ]; then
  JAVA_HOME_DIR="$(cd "$(dirname "$JAVAC")/.." 2>/dev/null && pwd)"
fi

# ---- build-tools（d8 / aapt2，取最新）----
# 注意：必须「后命中覆盖」才算最新。旧写法用 ${DEXVM_D8:-$_d/d8}（首个命中即固定），
# 实际取到的是最旧版本——本机就踩到 build-tools 30.0.3 的旧 R8，解析不了新 class，
# D8 内部 NPE。环境变量显式覆盖仍然优先（循环结束后回填）。
_d8_env="${DEXVM_D8:-}"
_aapt2_env="${DEXVM_AAPT2:-}"
if [ -n "$ANDROID_SDK_ROOT" ]; then
  _bt="$(ls -1d "$ANDROID_SDK_ROOT"/build-tools/* 2>/dev/null | sort -V 2>/dev/null || ls -1d "$ANDROID_SDK_ROOT"/build-tools/* 2>/dev/null | sort)"
  for _d in $_bt; do
    # Windows 变体用 -f：MSYS 下 .bat 不带可执行位，-x 会漏判；同目录内 .bat 优先。
    if [ -x "$_d/d8" ]; then DEXVM_D8="$_d/d8"; fi
    if [ -f "$_d/d8.bat" ]; then DEXVM_D8="$_d/d8.bat"; fi
    if [ -x "$_d/aapt2" ]; then DEXVM_AAPT2="$_d/aapt2"; fi
    if [ -f "$_d/aapt2.exe" ]; then DEXVM_AAPT2="$_d/aapt2.exe"; fi
  done
fi
if [ -n "$_d8_env" ]; then DEXVM_D8="$_d8_env"; fi
if [ -n "$_aapt2_env" ]; then DEXVM_AAPT2="$_aapt2_env"; fi
D8="${DEXVM_D8:-}"

# Windows SDK 的 d8 是 .bat：MSYS 下不带可执行位，而各脚本自身用 [[ ! -x "$D8" ]]
# 做校验（脚本零改动，不能改它们）——生成 bash 垫片直调同目录 lib/d8.jar。
case "$D8" in
  *.bat)
    if [ ! -x "$D8" ]; then
      _d8jar="$(dirname "$D8")/lib/d8.jar"
      _shimdir="${TMPDIR:-/tmp}/dexvm-host-bin"
      if [ -f "$_d8jar" ] && command -v java >/dev/null 2>&1; then
        mkdir -p "$_shimdir"
        cat > "$_shimdir/d8" <<EOF
#!/usr/bin/env bash
# d8 垫片：--classpath/--lib 的 a:b 列表在 Windows JVM 上必须拆成重复标志
#（MSYS 会把 a:b 改写成 a;b，而 D8 不按分隔符拆分，直接 Paths.get 报
# InvalidPathException）。
jar="$_d8jar"
args=()
# 按 ':' 拆分路径列表，但 Windows 盘符（单字母 + 下一段以 / 或 \\ 开头）要合并回去。
split_paths() {
  local v="\$1" i=0 seg next
  local -a raw
  IFS=':' read -r -a raw <<< "\$v"
  while [ \$i -lt \${#raw[@]} ]; do
    seg="\${raw[\$i]}"
    if [ \${#seg} -eq 1 ] && [ \$((i+1)) -lt \${#raw[@]} ]; then
      next="\${raw[\$((i+1))]}"
      case "\$next" in
        /*|\\*) seg="\$seg:\$next"; i=\$((i+1)) ;;
      esac
    fi
    if [ -n "\$seg" ]; then printf '%s\n' "\$seg"; fi
    i=\$((i+1))
  done
}
while [ \$# -gt 0 ]; do
  case "\$1" in
    --classpath|--lib)
      flag="\$1"; shift
      while IFS= read -r p; do args+=("\$flag" "\$p"); done < <(split_paths "\$1")
      ;;
    *) args+=("\$1") ;;
  esac
  shift
done
exec java -cp "\$jar" com.android.tools.r8.D8 "\${args[@]}"
EOF
        chmod +x "$_shimdir/d8"
        D8="$_shimdir/d8"
      fi
    fi
    ;;
esac

AAPT2="${DEXVM_AAPT2:-}"

# ---- android.jar（取最新 platform）----
if [ -z "${DEXVM_ANDROID_JAR:-}" ] && [ -n "$ANDROID_SDK_ROOT" ]; then
  _pf="$(ls -1d "$ANDROID_SDK_ROOT"/platforms/android-* 2>/dev/null | sort -V 2>/dev/null || ls -1d "$ANDROID_SDK_ROOT"/platforms/android-* 2>/dev/null | sort)"
  for _d in $_pf; do
    if [ -f "$_d/android.jar" ]; then DEXVM_ANDROID_JAR="$_d/android.jar"; fi
  done
fi
ANDROID_JAR="${DEXVM_ANDROID_JAR:-}"

# ---- NDK sysroot include（jni.h）----
if [ -z "${DEXVM_NDK_INCLUDE:-}" ] && [ -n "$ANDROID_SDK_ROOT" ]; then
  _nk="$(ls -1d "$ANDROID_SDK_ROOT"/ndk/* 2>/dev/null | sort -V 2>/dev/null || ls -1d "$ANDROID_SDK_ROOT"/ndk/* 2>/dev/null | sort)"
  for _d in $_nk; do
    for _h in "$_d"/toolchains/llvm/prebuilt/*/sysroot/usr/include; do
      if [ -f "$_h/jni.h" ]; then DEXVM_NDK_INCLUDE="$_h"; fi
    done
  done
fi
NDK_INCLUDE="${DEXVM_NDK_INCLUDE:-}"

# ---- 设备模式（DEXVM_DEVICE=1）----
# 脚本零改动：tools/*_tests.sh 照旧调 "$DEXVM_CXX" 编 tests/core/*.cc、照旧执行
# "$OUT/<bin>" <参数>；这里只把编译器换成 NDK 交叉编译 + adb 运行包装器，产物是
# bash 垫片。fixture 链（javac/d8/aapt2/gradle）仍在宿主跑，不受影响。
if [ "${DEXVM_DEVICE:-0}" = "1" ]; then
  if [ -z "$DEXVM_REPO" ]; then
    echo "host_env: DEXVM_DEVICE=1 需要先定义 ROOT/REPO_ROOT" >&2
    exit 1
  fi
  . "$DEXVM_REPO/tools/device_env.sh"
  DEXVM_CXX="$DEXVM_REPO/tools/dexvm_cxx_device.sh"
  DEXVM_CC="$DEXVM_REPO/tools/dexvm_cxx_device.sh"
fi

export DEXVM_REPO DEXVM_CXX DEXVM_CC ANDROID_SDK_ROOT JAVAC JAVA_HOME_DIR D8 AAPT2 ANDROID_JAR NDK_INCLUDE

# ---- 动态链接器标志（macOS 与 ELF 平台不同）----
# jni_full_tests.sh 造测试 .so 时用：macOS 需 -undefined dynamic_lookup，
# Linux/Android 用 --unresolved-symbols=ignore-all。
case "$(uname -s 2>/dev/null || echo unknown)" in
  Darwin) DEXVM_SO_LINK_FLAGS="-Wl,-undefined,dynamic_lookup" ;;
  *)     DEXVM_SO_LINK_FLAGS="-Wl,--unresolved-symbols=ignore-all" ;;
esac
export DEXVM_SO_LINK_FLAGS
