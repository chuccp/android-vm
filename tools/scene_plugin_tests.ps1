param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$Package = "com.coke.target"
)

# Verifies that plugin views (VideoView/WebView/Surface) are placed at their
# Scene node origins. This catches the historical bug where
# SurfaceHostView.applyNode overwrote SurfaceController's resolved origin
# with the node-local matrix translation, pinning plugin content to (0, 0).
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
    $found = Mcp "find_ui" @{ text = $Label; contains = $true; limit = 20 }
    return @($found.nodes | Where-Object { $_.clickable -eq $true }) |
        Select-Object -First 1
}

function TapToolbar([int]$Width, [int]$Height) {
    $toolbar = Mcp "find_ui" @{ text = "NestVM Gallery"; contains = $true; limit = 1 }
    if ($toolbar.match_count -lt 1) { return }
    $bounds = $toolbar.nodes[0].bounds
    $h = [Math]::Max(1, [int]$bounds.bottom - [int]$bounds.top)
    Mcp "input_tap" @{
        x = [int]$bounds.left + [int]($h / 2)
        y = [int]$bounds.top + [int]($h / 2)
        duration_ms = 50
    } | Out-Null
}

function OpenDrawerBySwipe([int]$Width, [int]$Height) {
    Mcp "input_swipe" @{
        x1 = 5
        y1 = [int]($Height / 2)
        x2 = [int]($Width * 0.65)
        y2 = [int]($Height / 2)
        duration_ms = 300
    } | Out-Null
    Start-Sleep -Milliseconds 700
}

function NavigateTo([string]$Label, [int]$Width, [int]$Height) {
    $row = FindMenuRow $Label
    if ($null -eq $row) {
        OpenDrawerBySwipe $Width $Height
        for ($wait = 0; $wait -lt 15 -and $null -eq $row; $wait++) {
            $row = FindMenuRow $Label
            if ($null -eq $row) { Start-Sleep -Milliseconds 100 }
        }
    }
    if ($null -eq $row) {
        # Fallback for hosts whose edge gesture is consumed by system navigation.
        TapToolbar $Width $Height
        Start-Sleep -Milliseconds 600
        for ($wait = 0; $wait -lt 15 -and $null -eq $row; $wait++) {
            $row = FindMenuRow $Label
            if ($null -eq $row) { Start-Sleep -Milliseconds 100 }
        }
    }
    if ($null -eq $row) { throw "Scene drawer row was not found: $Label" }
    Mcp "tap_ui" @{ object_id = $row.object_id; index = 0 } | Out-Null
    Start-Sleep -Milliseconds 1000
}

function GetNodes {
    $dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $true }
    return @($dump.nodes)
}

function AssertPlaced([object]$Node, [string]$Label) {
    if ($null -eq $Node.host_view) {
        throw "$Label host view was not found"
    }
    $hostView = $Node.host_view
    $dx = [Math]::Abs([double]$hostView.x - [double]$Node.scene_origin_x)
    $dy = [Math]::Abs([double]$hostView.y - [double]$Node.scene_origin_y)
    if ($dx -gt 1.5 -or $dy -gt 1.5) {
        throw ("{0} host view misplaced: origin=({1},{2}) host=({3},{4})" -f
            $Label, $Node.scene_origin_x, $Node.scene_origin_y, $hostView.x, $hostView.y)
    }
    $width = [int]$Node.bounds.right - [int]$Node.bounds.left
    $height = [int]$Node.bounds.bottom - [int]$Node.bounds.top
    if ([int]$hostView.width -ne $width -or [int]$hostView.height -ne $height) {
        throw ("{0} host view size mismatch: scene={1}x{2} host={3}x{4}" -f
            $Label, $width, $height, $hostView.width, $hostView.height)
    }
    return ("{0}=({1},{2}) {3}x{4}" -f $Label, $Node.scene_origin_x,
        $Node.scene_origin_y, $width, $height)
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
Start-Sleep -Milliseconds 800

$dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
$width = [int]$dump.width
$height = [int]$dump.height
if ($width -lt 320 -or $height -lt 480) { throw "Invalid Scene viewport" }

NavigateTo "Media" $width $height
$nodes = GetNodes
$video = @($nodes | Where-Object {
            [int]$_.platform_widget -eq 21 -and $_.visible -eq $true -and
            ([int]$_.bounds.right - [int]$_.bounds.left) -gt 1
        }) | Select-Object -First 1
if ($null -eq $video) { throw "Visible VideoView node was not found" }
$videoResult = AssertPlaced $video "video"

NavigateTo "Basics" $width $height
$nodes = GetNodes
$web = @($nodes | Where-Object {
            [int]$_.platform_widget -eq 20 -and
            ([string]$_.text).Contains("Offline WebView") -and
            ([int]$_.bounds.right - [int]$_.bounds.left) -gt 1
        }) | Select-Object -First 1
if ($null -eq $web) { throw "WebView node was not found" }
$webResult = AssertPlaced $web "webview"

Write-Output ("SCENE PLUGIN PLACEMENT TESTS PASS {0} {1}" -f $videoResult, $webResult)
