#!/usr/bin/env bash
# 设备运行垫片（由 tools/nestvm_cxx_device.sh 生成的垫片调用）：
# 推送二进制与输入 → adb shell 执行 → 回传退出码与输出文件。
#
# 参数：<realbin> <repo> [原脚本传给 harness 的参数...]
# 参数分类：已存在的文件/目录 → 推送并改写成设备路径；含 / 但宿主不存在 → 视为
# 输出路径（设备侧写 $devdir/out/，跑完 pull 回原路径）；其余按字面透传。
set -uo pipefail

realbin="$1"
repo="$2"
shift 2

NESTVM_REPO="$repo"
NESTVM_DEV_NO_BUILD=1
. "$repo/tools/device_env.sh"

binname="$(basename "$realbin")"
suite="${binname%.devbin}"
devdir="$NESTVM_DEV_DIR/$suite"

push_one() {
  local err
  err="$(nestvm_adb push "$(nestvm_native_path "$1")" "$2" 2>&1)" || {
    printf '%s\n' "$err" >&2
    return 1
  }
}

nestvm_adb shell "mkdir -p $devdir/out" >/dev/null 2>&1

devargs=()
outs=()
for a in "$@"; do
  if [ -f "$a" ]; then
    b="$(basename "$a")"
    push_one "$a" "$devdir/$b" || { echo "device_run: push failed: $a" >&2; exit 1; }
    devargs+=("$devdir/$b")
  elif [ -d "$a" ]; then
    b="$(basename "$a")"
    push_one "$a" "$devdir/" || { echo "device_run: push failed: $a" >&2; exit 1; }
    devargs+=("$devdir/$b")
  else
    case "$a" in
      */*)
        b="$(basename "$a")"
        devargs+=("$devdir/out/$b")
        outs+=("$a")
        ;;
      *) devargs+=("$a") ;;
    esac
  fi
done

ldpath=""
envfile="$realbin.env"
if [ -f "$envfile" ]; then
  while IFS= read -r line; do
    case "$line" in
      NESTVM_DEV_PUSH=*)
        rt="${line#NESTVM_DEV_PUSH=}"
        rb="$(basename "$rt")"
        push_one "$rt" "$devdir/$rb" || true
        ldpath="$devdir"
        ;;
    esac
  done < "$envfile"
fi

push_one "$realbin" "$devdir/$binname" || { echo "device_run: push binary failed" >&2; exit 1; }
nestvm_adb shell "chmod 755 $devdir/$binname" >/dev/null 2>&1

cmd="cd $devdir"
if [ -n "$ldpath" ]; then cmd="$cmd && LD_LIBRARY_PATH=$ldpath"; fi
cmd="$cmd && ./$binname"
for a in ${devargs[@]+"${devargs[@]}"}; do cmd="$cmd $a"; done
cmd="$cmd; echo __NESTVM_EXIT__=\$?"

out="$(nestvm_adb shell "$cmd" 2>&1 | tr -d '\r')"
printf '%s\n' "$out"

code=1
case "$out" in
  *__NESTVM_EXIT__=0*) code=0 ;;
esac

if [ ${#outs[@]+x} = x ]; then
  for o in "${outs[@]}"; do
    b="$(basename "$o")"
    nestvm_adb pull "$devdir/out/$b" "$(nestvm_native_path "$o")" >/dev/null 2>&1 || true
  done
fi

exit "$code"
