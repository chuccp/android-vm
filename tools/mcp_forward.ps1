param(
    [string]$Serial = "emulator-5554",
    [int]$Port = 0
)

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "mcp_defaults.ps1")
if (-not $Port) { $Port = $McpDefaultPort }

$adbCandidates = @($env:ANDROID_ADB)
if ($env:ANDROID_HOME) {
    $adbCandidates += Join-Path $env:ANDROID_HOME "platform-tools\adb.exe"
}
if ($env:ANDROID_SDK_ROOT) {
    $adbCandidates += Join-Path $env:ANDROID_SDK_ROOT "platform-tools\adb.exe"
}
$adbCandidates += Join-Path $HOME "AppData\Local\Android\Sdk\platform-tools\adb.exe"

$adb = $adbCandidates |
    Where-Object { $_ -and (Test-Path -LiteralPath $_) } |
    Select-Object -First 1

if (-not $adb) {
    $adb = (Get-Command adb -ErrorAction Stop).Source
}

& $adb -s $Serial forward "tcp:$Port" "tcp:$Port"
if ($LASTEXITCODE -ne 0) {
    throw "adb forward failed"
}

Write-Output "NestVM MCP: http://127.0.0.1:$Port/mcp"
