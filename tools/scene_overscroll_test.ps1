param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$Package = "com.coke.target"
)

# Historically this script waited for guest-owned ScrollView overscroll.
# Host viewport take-over now sends raw CANCEL to the guest and syncs the final
# offset back through the scroll semantic channel, so verify that current
# owner/CANCEL/feedback path instead of the obsolete guest overscroll field.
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
    Start-Sleep -Milliseconds 600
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
    Start-Sleep -Milliseconds 900
}

function MainScrollable($Dump) {
    $candidates = @($Dump.nodes | Where-Object {
        $null -ne $_.scroll -and
        $_.scroll.range[1] -gt 0
    })
    if ($candidates.Count -eq 0) { return $null }
    return $candidates |
        Sort-Object { $_.scroll.range[1] } -Descending |
        Select-Object -First 1
}

try {
    Mcp "stop_app" @{ package = $Package } | Out-Null
    Start-Sleep -Milliseconds 400
} catch {
}
$launched = Mcp "launch_app" @{
    package = $Package
    wait_for_ui = $true
    timeout_ms = 120000
}
if (-not $launched.wait.ready) { throw "Scene first frame was not presented" }

NavigateTo "Selection"
Start-Sleep -Milliseconds 1200
$dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
$scrollable = MainScrollable $dump
if ($null -eq $scrollable) {
    throw "Scene did not expose a scrollable viewport on the Selection page"
}
if ($scrollable.scroll.offset[1] -ne 0) {
    throw "Selection viewport did not start at its top edge"
}
$before = [int]$scrollable.scroll.offset[1]
$scrollableId = [int]$scrollable.object_id

# Start on Canvas content so the guest sees the raw down/moves before the
# host viewport takes over and sends CANCEL.
$swipe = Mcp "input_swipe" @{
    x1 = 200; y1 = 220; x2 = 200; y2 = 60; duration_ms = 600
}
if (-not $swipe.completed) { throw "Scene swipe did not complete" }

$after = $before
for ($attempt = 0; $attempt -lt 30 -and $after -le $before; $attempt++) {
    Start-Sleep -Milliseconds 100
    $dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
    $scrollable = MainScrollable $dump
    if ($null -ne $scrollable -and
            [int]$scrollable.object_id -eq $scrollableId) {
        $after = [int]$scrollable.scroll.offset[1]
    }
}
if ($after -le $before) {
    throw "Host viewport scroll did not reach the guest scroll offset"
}

$scrollLogs = Mcp "read_logs" @{ lines = 1000; filter = "session scroll" }
if ($scrollLogs.text -notmatch ("session scroll objectId=" + $scrollableId)) {
    throw "Viewport owner did not sync the final offset back to the guest"
}
$cancelLogs = Mcp "read_logs" @{ lines = 1000; filter = "session touch action=3" }
if ($cancelLogs.text -notmatch "session touch action=3") {
    throw "Viewport take-over did not send raw CANCEL to the guest"
}

Write-Output ("SCENE SCROLL OWNER TEST PASS object={0} before={1} after={2}" -f
    $scrollableId, $before, $after)
