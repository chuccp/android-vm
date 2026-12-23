param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$Package = "com.coke.target"
)

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "mcp_defaults.ps1")
if (-not $Port) { $Port = $McpDefaultPort }
$adb = Join-Path $HOME "AppData\Local\Android\Sdk\platform-tools\adb.exe"
if (-not (Test-Path -LiteralPath $adb)) {
    $adb = (Get-Command adb -ErrorAction Stop).Source
}
& $adb -s $Serial forward "tcp:$Port" "tcp:$Port" | Out-Null
& $adb -s $Serial shell run-as com.nestvm.host touch files/files/run_completion_probe
& $adb -s $Serial shell run-as com.nestvm.host touch files/apps/files/run_completion_probe
& $adb -s $Serial logcat -b all -c

$url = "http://127.0.0.1:$Port/mcp"
$nextId = 1
function Mcp([string]$Name, [hashtable]$Arguments = @{}) {
    $request = @{
        jsonrpc = "2.0"
        id = $script:nextId++
        method = "tools/call"
        params = @{ name = $Name; arguments = $Arguments }
    } | ConvertTo-Json -Depth 16 -Compress
    $response = Invoke-RestMethod -Method Post -Uri $url `
        -ContentType "application/json" -Body $request
    if ($response.result.isError) {
        throw "MCP $Name failed: $($response.result.content[0].text)"
    }
    return $response.result.content[0].text | ConvertFrom-Json
}

try {
    Mcp "stop_app" @{ package = $Package } | Out-Null
} catch {
}
$launched = Mcp "launch_app" @{
    package = $Package
    wait_for_ui = $true
    timeout_ms = 120000
}
if (-not $launched.wait.ready) { throw "Scene first frame was not presented" }

$lastLogs = $null
$activeScene = $false
$readbackPassed = $false
$externalPassed = $false
for ($attempt = 0; $attempt -lt 120; $attempt++) {
    Start-Sleep -Milliseconds 500
    $dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $true }
    $activeScene = @($dump.nodes | Where-Object {
        $_.surface_external_active -eq $true -and $_.guest_surface_id -ne 0
    }).Count -gt 0
    $lastLogs = (& $adb -s $Serial logcat -d -v brief |
        Select-String -Pattern "graphics\.egl_window_surface_readback|graphics\.egl_external_window") `
        -join "`n"
    if ($lastLogs -match "id=graphics\.egl_window_surface_readback status=FAIL") {
        throw "EGL window surface readback probe failed: $lastLogs"
    }
    if ($lastLogs -match "id=graphics\.egl_external_window status=FAIL") {
        throw "EGL external window surface probe failed: $lastLogs"
    }
    $readbackPassed =
        $lastLogs -match "id=graphics\.egl_window_surface_readback status=PASS"
    $externalPassed =
        $lastLogs -match "id=graphics\.egl_external_window status=PASS"
    if ($activeScene -and $readbackPassed -and $externalPassed) {
        break
    }
}
if (-not $activeScene -or -not $readbackPassed -or -not $externalPassed) {
    throw "External window surface was not fully verified: activeScene=$activeScene readback=$readbackPassed external=$externalPassed logs=$lastLogs"
}

Write-Output "RUNTIME GRAPHICS EXTERNAL WINDOW SURFACE PASS"
