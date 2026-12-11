#!/usr/bin/env bash
# Native VM runtime primitive smoke tests.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/host_env.sh"
CPP="$ROOT/app/src/main/cpp"
OUT_REL="build/runtime-primitives-test"
OUT="$ROOT/$OUT_REL"
EXE_SUFFIX=""

if [[ -z "${CXX:-}" ]]; then
  if command -v xcrun >/dev/null 2>&1; then
    CXX="$(xcrun --find clang++)"
  elif command -v clang++ >/dev/null 2>&1; then
    CXX="$(command -v clang++)"
  elif command -v c++ >/dev/null 2>&1; then
    CXX="$(command -v c++)"
  elif command -v g++ >/dev/null 2>&1; then
    CXX="$(command -v g++)"
  elif command -v where.exe >/dev/null 2>&1 && where.exe g++ >/dev/null 2>&1; then
    CXX="$(where.exe g++ | head -1 | tr -d '\r')"
    if command -v cygpath >/dev/null 2>&1; then
      CXX="$(cygpath -u "$CXX")"
    elif [[ "$CXX" =~ ^[A-Za-z]:\\ ]]; then
      drive="$(printf '%s' "${CXX:0:1}" | tr 'A-Z' 'a-z')"
      rest="${CXX:2}"
      rest="${rest//\\//}"
      CXX="/mnt/${drive}${rest}"
    fi
    EXE_SUFFIX=".exe"
  else
    echo "runtime_primitives_tests: no C++ compiler found" >&2
    exit 1
  fi
fi

mkdir -p "$OUT"
cd "$ROOT"
"$CXX" -std=c++20 -O2 -g -pthread \
  -Wall -Wextra -Wno-unused-parameter \
  -I app/src/main/cpp \
  app/src/main/cpp/runtime_lib/timer_queue.cc \
  app/src/main/cpp/tests/core/runtime_primitives_smoke.cc \
  -o "$OUT_REL/runtime_primitives_smoke${EXE_SUFFIX}"

"$OUT/runtime_primitives_smoke${EXE_SUFFIX}"

if [[ -z "${JAVAC:-}" ]]; then
  if command -v javac >/dev/null 2>&1; then
    JAVAC="$(command -v javac)"
  elif [[ -n "${JAVA_HOME:-}" && -x "$JAVA_HOME/bin/javac" ]]; then
    JAVAC="$JAVA_HOME/bin/javac"
  elif command -v where.exe >/dev/null 2>&1 && where.exe javac >/dev/null 2>&1; then
    JAVAC="$(where.exe javac | head -1 | tr -d '\r')"
    if command -v cygpath >/dev/null 2>&1; then
      JAVAC="$(cygpath -u "$JAVAC")"
    elif [[ "$JAVAC" =~ ^[A-Za-z]:\\ ]]; then
      drive="$(printf '%s' "${JAVAC:0:1}" | tr 'A-Z' 'a-z')"
      rest="${JAVAC:2}"
      rest="${rest//\\//}"
      JAVAC="/mnt/${drive}${rest}"
    fi
  fi
fi

if [[ -n "${JAVAC:-}" ]]; then
  mkdir -p "$OUT_REL/java"
  "$JAVAC" -encoding UTF-8 --release 17 \
    --patch-module java.base=runtime-lib/src/main/java \
    -d "$OUT_REL/java" \
    runtime-lib/src/main/java/java/lang/VmAtomic.java \
    runtime-lib/src/main/java/java/lang/VmFence.java \
    runtime-lib/src/main/java/java/lang/VmMutex.java \
    runtime-lib/src/main/java/java/lang/VmCondVar.java \
    runtime-lib/src/main/java/java/lang/VmSharedMutex.java \
    runtime-lib/src/main/java/java/lang/VmTimerQueue.java \
    runtime-lib/src/main/java/java/lang/CarrierThreadHandle.java \
    runtime-lib/src/main/java/java/lang/VmThreadHost.java \
    runtime-lib/src/main/java/java/lang/VmMonitorHost.java \
    runtime-lib/src/main/java/java/util/concurrent/locks/VmParkHost.java
  echo "[PASS] Guest Java primitive facades compile"
else
  echo "[SKIP] Guest Java primitive facades: javac not found"
fi
