param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$TargetPackage = "com.coke.target"
)

# Multi-app Scene clearing and plugin Surface input acceptance. The test
# builds a tiny second guest APK (tests/minimal-second-app), installs it into
# the host catalog, then switches target -> second -> target -> second without
# stopping the previous app first. The host must clean each Scene, stay alive,
# and deliver touch input to the plugin view itself.
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "mcp_defaults.ps1")
if (-not $Port) { $Port = $McpDefaultPort }
$adb = Join-Path $HOME "AppData\Local\Android\Sdk\platform-tools\adb.exe"
if (-not (Test-Path -LiteralPath $adb)) {
    $adb = (Get-Command adb -ErrorAction Stop).Source
}
& $adb -s $Serial forward "tcp:$Port" "tcp:$Port" | Out-Null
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

function HostPid {
    return ((& $adb -s $Serial shell pidof com.nestvm.host 2>$null) -join "").Trim()
}

function Tombstones {
    return @(& $adb -s $Serial shell ls /data/tombstones 2>$null |
        ForEach-Object { $_.Trim() } |
        Where-Object { $_ -match '^tombstone_[0-9]+$' })
}

function Dump {
    return Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
}

function HasText([object]$Dump, [string]$Text) {
    return @($Dump.nodes | Where-Object { [string]$_.text -eq $Text }).Count -gt 0
}

function Launch([string]$Package) {
    $launched = Mcp "launch_app" @{
        package = $Package
        wait_for_ui = $true
        timeout_ms = 120000
    }
    if (-not $launched.wait.ready) {
        throw "Scene first frame was not presented for $Package"
    }
    Start-Sleep -Milliseconds 500
    $dump = Dump
    if ([string]$dump.package -ne $Package) {
        throw "Scene package mismatch: expected $Package, got $($dump.package)"
    }
    return $dump
}

$bash = (Get-Command bash -ErrorAction Stop).Source
$builder = Join-Path $PSScriptRoot "build_minimal_second_app.sh"
$buildOutput = & $bash $builder 2>&1
if ($LASTEXITCODE -ne 0) {
    throw ("Failed to build second guest APK: {0}" -f ($buildOutput -join "`n"))
}
$apkLine = @($buildOutput | Where-Object { [string]$_ -like "APK=*" }) |
    Select-Object -First 1
if ($null -eq $apkLine) {
    throw "Second guest APK path was not reported by build_minimal_second_app.sh"
}
$apkPath = ([string]$apkLine).Substring(4)
if (-not (Test-Path -LiteralPath $apkPath)) {
    throw "Second guest APK missing: $apkPath"
}
Mcp "install_app" @{
    apk_base64 = [Convert]::ToBase64String([System.IO.File]::ReadAllBytes($apkPath))
    filename = "Second-Test.apk"
    replace = $true
    launch = $false
} | Out-Null

$initialPid = HostPid
if ($initialPid -eq "") { throw "Host process is not running" }
$initialTombstones = Tombstones

try { Mcp "stop_app" @{} | Out-Null } catch { }
Start-Sleep -Milliseconds 400

$targetDump = Launch $TargetPackage
if ($targetDump.node_count -lt 1 -or -not (HasText $targetDump "NestVM Gallery")) {
    throw "Target Scene did not render"
}

$secondDump = Launch "com.nestvm.second"
if (-not (HasText $secondDump "SECOND APP READY")) {
    throw "Second app Scene did not render"
}
if (HasText $secondDump "NestVM Gallery") {
    throw "Previous target Scene survived switching to second app"
}
$plugin = @($secondDump.nodes | Where-Object {
            [string]$_.render_path -eq "PLUGIN" -and $null -ne $_.host_view
        }) | Select-Object -First 1
if ($null -eq $plugin) { throw "Second app plugin Surface node was not found" }
$downBefore = [int]$plugin.host_view.surface_touch_down
$upBefore = [int]$plugin.host_view.surface_touch_up
$width = [int]$plugin.bounds.right - [int]$plugin.bounds.left
$height = [int]$plugin.bounds.bottom - [int]$plugin.bounds.top
$x = [int]$plugin.scene_origin_x + [int]($width / 2)
$y = [int]$plugin.scene_origin_y + [int]($height / 2)
Mcp "input_tap" @{ x = $x; y = $y; duration_ms = 50 } | Out-Null
Start-Sleep -Milliseconds 500
$afterTap = Dump
$pluginAfter = @($afterTap.nodes | Where-Object {
            [int]$_.object_id -eq [int]$plugin.object_id
        }) | Select-Object -First 1
if ($null -eq $pluginAfter) { throw "Plugin node disappeared after tap" }
$downAfter = [int]$pluginAfter.host_view.surface_touch_down
$upAfter = [int]$pluginAfter.host_view.surface_touch_up
if ($downAfter -le $downBefore -or $upAfter -le $upBefore) {
    throw ("Plugin Surface did not receive the tap: down={0}->{1} up={2}->{3}" -f
        $downBefore, $downAfter, $upBefore, $upAfter)
}

$action = @($afterTap.nodes | Where-Object {
            [string]$_.text -eq "SECOND ACTION"
        }) | Select-Object -First 1
if ($null -eq $action) { throw "Second app action button was not found" }
$clickResult = Mcp "accessibility_action" @{
    object_id = $action.object_id
    action = "click"
}
if (-not $clickResult.accepted) {
    throw "Accessibility click action was rejected by the provider"
}
Start-Sleep -Milliseconds 600
$afterClick = Dump
if (-not (HasText $afterClick "SECOND CLICKED")) {
    throw "Accessibility click action did not feed back to guest"
}

$backTarget = Launch $TargetPackage
if (-not (HasText $backTarget "NestVM Gallery")) {
    throw "Target Scene did not restore after switching back"
}
if ((HasText $backTarget "SECOND APP READY") -or
        (HasText $backTarget "SECOND CLICKED")) {
    throw "Second app Scene survived switching back to target"
}
$backSecond = Launch "com.nestvm.second"
if (-not (HasText $backSecond "SECOND APP READY")) {
    throw "Second app Scene did not restore after the second switch"
}
if (HasText $backSecond "NestVM Gallery") {
    throw "Target Scene survived switching to second app again"
}
try { Mcp "stop_app" @{} | Out-Null } catch { }
Start-Sleep -Milliseconds 300

$finalPid = HostPid
if ($finalPid -ne $initialPid) {
    throw ("Host process changed: {0} -> {1}" -f $initialPid, $finalPid)
}
$finalTombstones = Tombstones
$newTombstones = @($finalTombstones | Where-Object {
        $initialTombstones -notcontains $_
    })
if ($newTombstones.Count -gt 0) {
    throw ("New tombstones appeared: {0}" -f ($newTombstones -join ", "))
}
Write-Output ("SCENE MULTI-APP TESTS PASS switch_cycles=3 surface_down={0}->{1} surface_up={2}->{3} a11y_click=true pid={4}" -f
    $downBefore, $downAfter, $upBefore, $upAfter, $finalPid)
