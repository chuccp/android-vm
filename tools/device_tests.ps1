#!/usr/bin/env pwsh
<#
.SYNOPSIS
  设备回归：Android NDK 交叉编译 + adb 推送执行（不依赖 macOS）。

.DESCRIPTION
  tools/*_tests.sh 写死 xcrun clang++，只能在 macOS 上跑。本脚本用 Android NDK
  交叉编译同一份 C++ 核心，推到在线 Android 设备上执行，因此 Windows / Linux /
  macOS 都能跑。

  构建分两步：
    1) CMake + NDK 工具链把 core/memory/dex/coroutine/bridge 等编成静态库；
    2) 每个套件只编译 tests/core/<suite>.cc，再与静态库组链接。
  第 2 步不能像宿主脚本那样手列源文件：Android 下 __ANDROID__ 路径会额外引用
  bridge / hostbridge / timer_queue 符号，手列必然链接失败。

  用法:
    powershell -ExecutionPolicy Bypass -File tools/device_tests.ps1
    powershell -ExecutionPolicy Bypass -File tools/device_tests.ps1 -Suites gc_smoke
    powershell -ExecutionPolicy Bypass -File tools/device_tests.ps1 -ListSuites
#>
[CmdletBinding()]
param(
  [string[]]$Suites = @('coroutine_smoke', 'gc_smoke', 'gc_auto_smoke', 'thread_wait_smoke'),
  [string]$Abi = '',
  [int]$Api = 31,
  [string]$Ndk = '',
  [string]$Adb = '',
  [string]$SdkRoot = '',
  [string]$BuildDir = '',
  [string]$DeviceDir = '/data/local/tmp/dexvm_tests',
  [switch]$SkipBuild,
  [switch]$ListSuites
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Cpp = Join-Path $Root 'app/src/main/cpp'
$IsWin = ([System.Environment]::OSVersion.Platform -eq 'Win32NT')

function Resolve-SdkRoot {
  if ($SdkRoot) { return $SdkRoot }
  if ($env:ANDROID_SDK_ROOT) { return $env:ANDROID_SDK_ROOT }
  if ($env:ANDROID_HOME) { return $env:ANDROID_HOME }
  $lp = Join-Path $Root 'local.properties'
  if (Test-Path $lp) {
    foreach ($line in Get-Content $lp) {
      if ($line -match '^sdk\.dir=(.+)$') {
        $v = $Matches[1]
        $v = $v -replace '\\:', ':'
        $v = $v -replace '\\\\', '\'
        return $v
      }
    }
  }
  return ''
}

function Resolve-Tool {
  param([string]$Explicit, [string[]]$Candidates, [string]$Name)
  if ($Explicit) { return $Explicit }
  foreach ($c in $Candidates) { if ($c -and (Test-Path $c)) { return $c } }
  $cmd = Get-Command $Name -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  throw "$Name not found: pass explicit path or install Android SDK cmdline-tools"
}

function Get-Triple {
  param([string]$AbiName, [int]$ApiLevel)
  switch ($AbiName) {
    'arm64-v8a'   { return "aarch64-linux-android$ApiLevel" }
    'x86_64'      { return "x86_64-linux-android$ApiLevel" }
    'x86'         { return "i686-linux-android$ApiLevel" }
    'armeabi-v7a' { return "armv7a-linux-androideabi$ApiLevel" }
    default       { throw "unsupported ABI: $AbiName" }
  }
}

function Get-SuiteDefs {
  $boot = Join-Path $Root 'runtime-lib/build/outputs/apk/debug/runtime-lib-debug.apk'
  $tw = Join-Path $Cpp 'tests/out/thread_wait.dex'
  return @{
    'gc_smoke' = @{
      Test     = (Join-Path $Cpp 'tests/core/gc_smoke.cc')
      Inputs   = @()
      ArgNames = @()
    }
    'coroutine_smoke' = @{
      Test     = (Join-Path $Cpp 'tests/core/coroutine_smoke.cc')
      Inputs   = @()
      ArgNames = @()
    }
    'gc_auto_smoke' = @{
      Test     = (Join-Path $Cpp 'tests/core/gc_auto_smoke.cc')
      Inputs   = @()
      ArgNames = @()
    }
    'thread_wait_smoke' = @{
      Test     = (Join-Path $Cpp 'tests/core/thread_wait_smoke.cc')
      Inputs   = @($boot, $tw)
      ArgNames = @('runtime-lib-debug.apk', 'thread_wait.dex')
    }
  }
}

$defs = Get-SuiteDefs
if ($ListSuites) {
  Write-Host 'available suites:'
  foreach ($k in ($defs.Keys | Sort-Object)) { Write-Host "  $k" }
  exit 0
}

$SdkRoot = Resolve-SdkRoot
$exe = if ($IsWin) { '.exe' } else { '' }
$adb = Resolve-Tool -Explicit $Adb -Name 'adb' -Candidates @(
  (Join-Path $SdkRoot "platform-tools/adb$exe"))

# adb 调用封装：原生程序写 stderr 会被 PowerShell 记成错误记录，配合脚本顶部的
# $ErrorActionPreference='Stop' 会把「push 进度行」升级成终止错误。这里临时放宽
# 偏好并合并 stderr，返回纯文本。
function Invoke-Adb {
  param([Parameter(ValueFromRemainingArguments = $true)][string[]]$AdbArgs)
  $prev = $ErrorActionPreference
  $ErrorActionPreference = 'Continue'
  try { (& $adb @AdbArgs 2>&1 | Out-String) } finally { $ErrorActionPreference = $prev }
}

if (-not $Ndk) {
  if ($env:ANDROID_NDK_HOME) { $Ndk = $env:ANDROID_NDK_HOME }
  else {
    $ndkRoot = Join-Path $SdkRoot 'ndk'
    if (-not (Test-Path $ndkRoot)) { throw "no NDK under $ndkRoot (pass -Ndk)" }
    $dirs = @(Get-ChildItem $ndkRoot -Directory | Sort-Object Name -Descending)
    if ($dirs.Count -eq 0) { throw "no NDK version under $ndkRoot" }
    $Ndk = $dirs[0].FullName
  }
}

if (-not $Abi) {
  $abiList = (Invoke-Adb shell getprop ro.product.cpu.abilist).Trim()
  if (-not $abiList) { throw 'no online device: check adb devices' }
  $Abi = ($abiList -split ',')[0].Trim()
}
$triple = Get-Triple -AbiName $Abi -ApiLevel $Api

$prebuilt = Join-Path $Ndk 'toolchains/llvm/prebuilt'
$hostTag = @('windows-x86_64', 'linux-x86_64', 'darwin-x86_64') |
  Where-Object { Test-Path (Join-Path $prebuilt $_) } | Select-Object -First 1
if (-not $hostTag) { throw "no prebuilt toolchain under $prebuilt" }
$cxx = Join-Path (Join-Path $prebuilt $hostTag) "bin/clang++$exe"
if (-not (Test-Path $cxx)) { throw "clang++ not found: $cxx" }

$toolchainFile = Join-Path $Ndk 'build/cmake/android.toolchain.cmake'
$cmake = Resolve-Tool -Explicit '' -Name 'cmake' -Candidates @(
  (Join-Path $SdkRoot "cmake/3.22.1/bin/cmake$exe"))
$ninja = Resolve-Tool -Explicit '' -Name 'ninja' -Candidates @(
  (Join-Path $SdkRoot "cmake/3.22.1/bin/ninja$exe"))

if (-not $BuildDir) { $BuildDir = Join-Path ([System.IO.Path]::GetTempPath()) 'dexvm-device-tests' }
# 按 ABI/API 分目录：避免复用上一次失败配置留下的坏 CMakeCache.txt。
$cmakeDir = Join-Path $BuildDir "cmake-$Abi-$Api"
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

Write-Host "ndk     : $Ndk"
Write-Host "device  : abi=$Abi api=$Api triple=$triple"
Write-Host "builddir: $BuildDir"
Write-Host ''

if (-not $SkipBuild) {
  Write-Host '==== cmake configure ===='
  # 注意：PowerShell 不会展开 -DX=$var 形式，必须整体加引号，否则 CMake 收到字面量。
  & $cmake -S $Cpp -B $cmakeDir -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_TOOLCHAIN_FILE=$toolchainFile" "-DANDROID_ABI=$Abi" "-DANDROID_PLATFORM=android-$Api" -DCMAKE_BUILD_TYPE=Debug
  if ($LASTEXITCODE -ne 0) { throw 'cmake configure failed' }
  if (-not (Test-Path (Join-Path $cmakeDir 'build.ninja'))) {
    throw "cmake configure produced no build.ninja in $cmakeDir (stale cache? delete the dir and retry)"
  }
  Write-Host '==== cmake build (static libs) ===='
  & $ninja -C $cmakeDir
  if ($LASTEXITCODE -ne 0) { throw 'cmake build failed' }
  Write-Host ''
}

$libs = @(Get-ChildItem $cmakeDir -Recurse -Filter '*.a' -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
if ($libs.Count -eq 0) { throw "no static libs under $cmakeDir (run without -SkipBuild)" }

# 与 CMake 设备目标同口径：contract/host_jni/*.cc 提供静态库引用的宿主接线符号。
$jniSrc = @((Get-ChildItem (Join-Path $Cpp 'contract/host_jni') -Filter '*.cc').FullName) +
            @((Join-Path $Cpp 'contract/host_jni/runtime_contract.cpp'))
$common = @("--target=$triple", '-std=c++20', '-fno-exceptions', '-fno-rtti',
             '-g', '-O1', '-pthread', '-I', $Cpp)
# -static-libstdc++：CMake 侧默认静态链 libc++（设备上无需 libc++_shared.so），
# 手工 clang++ 链接默认走共享版，必须显式对齐，否则设备报 CANNOT LINK EXECUTABLE。
$linkLibs = @('-lz', '-lEGL', '-lGLESv2', '-landroid', '-llog', '-static-libstdc++')
$results = @()

foreach ($suite in $Suites) {
  if (-not $defs.ContainsKey($suite)) {
    Write-Host "SKIP $suite (unknown suite)"
    $results += [pscustomobject]@{ Suite = $suite; Ok = $false; Note = 'unknown suite' }
    continue
  }
  $def = $defs[$suite]
  $bin = Join-Path $BuildDir $suite
  Write-Host "==== $suite ===="

  # 套件本身总是重新编译链接（只有一个 TU + 链接，很快）；
  # -SkipBuild 只跳过 CMake 静态库构建。
  if ($true) {
    & $cxx @common @($def.Test) @jniSrc '-Wl,--start-group' @libs '-Wl,--end-group' @linkLibs '-o' $bin
    if ($LASTEXITCODE -ne 0) {
      Write-Host "FAIL $suite (compile)"
      $results += [pscustomobject]@{ Suite = $suite; Ok = $false; Note = 'compile failed' }
      continue
    }
  }

  $missing = @($def.Inputs | Where-Object { -not (Test-Path $_) })
  if ($missing.Count -gt 0) {
    Write-Host "FAIL $suite (missing input: $($missing -join ', '))"
    $results += [pscustomobject]@{ Suite = $suite; Ok = $false; Note = 'missing input' }
    continue
  }

  Invoke-Adb shell "mkdir -p $DeviceDir" | Out-Null
  foreach ($in in $def.Inputs) { Invoke-Adb push $in "$DeviceDir/" | Out-Null }
  Invoke-Adb push $bin "$DeviceDir/" | Out-Null
  Invoke-Adb shell "chmod 755 $DeviceDir/$suite" | Out-Null

  $remoteArgs = (($def.ArgNames | ForEach-Object { "$DeviceDir/$_" }) -join ' ')
  # 注意：$? 必须用单引号拼接——放在双引号串里会被 PowerShell 展开成 True/False，
  # 远端 shell 拿到的就不是退出码了。
  $cmdline = "$DeviceDir/$suite $remoteArgs; echo __DEXVM_EXIT__=" + '$?'
  $out = Invoke-Adb shell $cmdline
  Write-Host $out

  $m = [regex]::Match($out, '__DEXVM_EXIT__=(\d+)')
  $code = if ($m.Success) { [int]$m.Groups[1].Value } else { 1 }
  $ok = ($code -eq 0)
  if ($ok) { Write-Host "PASS $suite" } else { Write-Host "FAIL $suite (exit=$code)" }
  $results += [pscustomobject]@{ Suite = $suite; Ok = $ok; Note = "exit=$code" }
  Write-Host ''
}

Write-Host '==== summary ===='
foreach ($r in $results) {
  $tag = if ($r.Ok) { 'PASS' } else { 'FAIL' }
  Write-Host ("{0,-22} {1}  {2}" -f $r.Suite, $tag, $r.Note)
}
$failed = @($results | Where-Object { -not $_.Ok })
if ($failed.Count -gt 0) { exit 1 }
exit 0