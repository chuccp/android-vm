param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$Package = "com.coke.target",
    [int]$FrameBudgetUs = 16670
)

# Scene steady-frame performance acceptance. Enables the host Scene probe for
# this run, drives a short section/navigation sequence, and checks the SCN1
# commit log for the architectural performance invariants:
#   - one FULL baseline, then PATCH frames only
#   - stable host adapter count
#   - steady PATCH frames under the 16.7 ms frame budget
#   - render-order reuse is actually exercised on property patches
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "mcp_defaults.ps1")
if (-not $Port) { $Port = $McpDefaultPort }
$adb = Join-Path $HOME "AppData\Local\Android\Sdk\platform-tools\adb.exe"
if (-not (Test-Path -LiteralPath $adb)) {
    $adb = (Get-Command adb -ErrorAction Stop).Source
}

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

function FindMenuRow([string]$Label) {
    $menu = Mcp "find_ui" @{ text = $Label; contains = $true; limit = 20 }
    return @($menu.nodes | Where-Object { $_.clickable -eq $true }) |
        Select-Object -First 1
}

function OpenDrawer {
    $toolbar = Mcp "find_ui" @{
        text = "NestVM Gallery"
        contains = $true
        limit = 1
    }
    if ($toolbar.match_count -lt 1) { throw "Scene toolbar was not found" }
    $bounds = $toolbar.nodes[0].bounds
    $height = [Math]::Max(1, [int]$bounds.bottom - [int]$bounds.top)
    $x = [int]$bounds.left + [int]($height / 2)
    $y = [int]$bounds.top + [int]($height / 2)
    Mcp "input_tap" @{ x = $x; y = $y; duration_ms = 50 } | Out-Null
    Start-Sleep -Milliseconds 550
}

function NavigateTo([string]$Label) {
    $row = FindMenuRow $Label
    if ($null -eq $row) {
        for ($attempt = 0; $attempt -lt 2 -and $null -eq $row; $attempt++) {
            OpenDrawer
            for ($wait = 0; $wait -lt 15 -and $null -eq $row; $wait++) {
                $row = FindMenuRow $Label
                if ($null -eq $row) { Start-Sleep -Milliseconds 100 }
            }
        }
    }
    if ($null -eq $row) { throw "Scene drawer row was not found: $Label" }
    Mcp "tap_ui" @{ object_id = $row.object_id; index = 0 } | Out-Null
    Start-Sleep -Milliseconds 800
}

function TapLabel([string]$Label) {
    $found = Mcp "find_ui" @{ text = $Label; contains = $false; limit = 10 }
    $row = @($found.nodes | Where-Object { $_.clickable -eq $true }) |
        Select-Object -First 1
    if ($null -eq $row) { throw "Scene clickable node was not found: $Label" }
    Mcp "tap_ui" @{ object_id = $row.object_id; index = 0 } | Out-Null
    Start-Sleep -Milliseconds 350
}

$probeTouched = $false
try {
    & $adb -s $Serial shell run-as com.nestvm.host touch files/host_scene_probe | Out-Null
    $probeTouched = $true
    & $adb -s $Serial shell am force-stop com.nestvm.host | Out-Null
    & $adb -s $Serial shell am start -n com.nestvm.host/com.nestvm.host.ui.MainActivity | Out-Null
    Start-Sleep -Seconds 4
    & $adb -s $Serial forward "tcp:$Port" "tcp:$Port" | Out-Null
    & $adb -s $Serial logcat -c | Out-Null

    $launched = Mcp "launch_app" @{
        package = $Package
        wait_for_ui = $true
        timeout_ms = 120000
    }
    if (-not $launched.wait.ready) { throw "Scene first frame was not presented" }
    Start-Sleep -Milliseconds 1000

    NavigateTo "Basics"
    TapLabel "TAP THE VIRTUAL LAYOUT"
    NavigateTo "Selection"
    TapLabel "CHECKBOX CHECKED"
    TapLabel "RADIO A"
    NavigateTo "Lists & grids"
    Start-Sleep -Milliseconds 400
    NavigateTo "Runtime status"
    Start-Sleep -Milliseconds 800

    $lines = @(& $adb -s $Serial logcat -d -v brief |
        Where-Object { $_ -match "scene committed" })
    $frames = @()
    $pattern = 'scene committed revision=(?<rev>\d+) kind=(?<kind>\w+) nodes=(?<nodes>\d+).*?adapterCreate=(?<ac>\d+).*?renderReuse=(?<rr>\d+) decodeUs=(?<dec>\d+) storeUs=(?<store>\d+) updateUs=(?<upd>\d+).*?protocolErrors=(?<perr>\d+) adapterMissing=(?<miss>\d+)'
    foreach ($line in $lines) {
        $m = [regex]::Match($line, $pattern)
        if (-not $m.Success) { continue }
        $frames += [pscustomobject]@{
            revision = [int]$m.Groups['rev'].Value
            kind = $m.Groups['kind'].Value
            nodes = [int]$m.Groups['nodes'].Value
            adapterCreate = [int]$m.Groups['ac'].Value
            renderReuse = [int]$m.Groups['rr'].Value
            decodeUs = [int]$m.Groups['dec'].Value
            storeUs = [int]$m.Groups['store'].Value
            updateUs = [int]$m.Groups['upd'].Value
            protocolErrors = [int]$m.Groups['perr'].Value
            adapterMissing = [int]$m.Groups['miss'].Value
        }
    }

    if ($frames.Count -lt 20) {
        throw "Too few Scene commits captured: $($frames.Count)"
    }
    $fullFrames = @($frames | Where-Object { $_.kind -eq "FULL" })
    if ($fullFrames.Count -ne 1 -or $frames[0].kind -ne "FULL") {
        throw "Expected exactly one FULL baseline frame, got $($fullFrames.Count)"
    }
    $steady = @($frames | Select-Object -Skip 1)
    $nonPatch = @($steady | Where-Object { $_.kind -ne "PATCH" })
    if ($nonPatch.Count -gt 0) {
        throw "Steady Scene frames must be PATCH, got $($nonPatch.Count) FULL frames"
    }
    if ($steady.Count -lt 20) {
        throw "Too few steady PATCH frames: $($steady.Count)"
    }
    $protocolErrors = ($frames | Measure-Object -Property protocolErrors -Sum).Sum
    $adapterMissing = ($frames | Measure-Object -Property adapterMissing -Sum).Sum
    if ($protocolErrors -ne 0 -or $adapterMissing -ne 0) {
        throw "Scene protocol errors=$protocolErrors adapterMissing=$adapterMissing"
    }
    $baselineAdapters = $frames[0].adapterCreate
    $adapterDrift = @($frames | Where-Object {
        $_.adapterCreate -ne $baselineAdapters
    })
    if ($adapterDrift.Count -gt 0) {
        throw "Host adapter count changed during steady frames: $baselineAdapters -> $($adapterDrift[0].adapterCreate)"
    }
    $reuseFrames = 0
    for ($i = 1; $i -lt $frames.Count; $i++) {
        if ($frames[$i].renderReuse -gt $frames[$i - 1].renderReuse) {
            $reuseFrames++
        }
    }
    if ($reuseFrames -lt 5) {
        throw "Render-order reuse was not exercised enough: $reuseFrames frames"
    }
    $overBudget = @($steady | Where-Object {
        ($_.decodeUs + $_.storeUs + $_.updateUs) -gt $FrameBudgetUs
    })
    if ($overBudget.Count -gt 0) {
        $first = $overBudget[0]
        $detail = ($overBudget | Select-Object -First 5 | ForEach-Object {
            "rev={0} dec={1} store={2} upd={3}" -f
                $_.revision, $_.decodeUs, $_.storeUs, $_.updateUs
        }) -join "; "
        throw ("Steady frame over budget: revision={0} totalUs={1} budgetUs={2}" -f
            $first.revision,
            ($first.decodeUs + $first.storeUs + $first.updateUs),
            $FrameBudgetUs) + " [$detail]"
    }
    $maxSteadyUs = ($steady | ForEach-Object {
        $_.decodeUs + $_.storeUs + $_.updateUs
    } | Measure-Object -Maximum).Maximum
    $maxFullUs = ($fullFrames | ForEach-Object {
        $_.decodeUs + $_.storeUs + $_.updateUs
    } | Measure-Object -Maximum).Maximum
    Write-Output ("SCENE PERFORMANCE TESTS PASS frames={0} steady={1} maxSteadyUs={2} maxFullUs={3} reuseFrames={4} adapters={5}" -f
        $frames.Count, $steady.Count, $maxSteadyUs, $maxFullUs, $reuseFrames, $baselineAdapters)
} finally {
    if ($probeTouched) {
        & $adb -s $Serial shell run-as com.nestvm.host rm -f files/host_scene_probe 2>$null | Out-Null
    }
    & $adb -s $Serial shell am force-stop com.nestvm.host 2>$null | Out-Null
    & $adb -s $Serial shell am start -n com.nestvm.host/com.nestvm.host.ui.MainActivity 2>$null | Out-Null
    Start-Sleep -Seconds 4
    & $adb -s $Serial forward "tcp:$Port" "tcp:$Port" 2>$null | Out-Null
}
