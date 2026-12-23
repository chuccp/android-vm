param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$Package = "com.coke.target",
    [switch]$NoLaunch,
    [switch]$QueryOnly,
    [string]$Section = ""
)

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
    if ($response.result.content[0].type -eq "image") {
        return $response.result.content[0]
    }
    return $response.result.content[0].text | ConvertFrom-Json
}

function DumpUi {
    return Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
}

function FindMenuRow([string]$Label) {
    $menu = Mcp "find_ui" @{
        text = $Label
        contains = $true
        limit = 20
    }
    return @($menu.nodes | Where-Object { $_.clickable -eq $true }) |
        Select-Object -First 1
}

function OpenDrawer {
    try {
        $toolbar = Mcp "find_ui" @{
            text = "NestVM Gallery"
            contains = $true
            limit = 1
        }
        if ($toolbar.match_count -lt 1) {
            throw "Scene toolbar was not found"
        }
        $bounds = $toolbar.nodes[0].bounds
        $height = [Math]::Max(1, [int]$bounds.bottom - [int]$bounds.top)
        $x = [int]$bounds.left + [int]($height / 2)
        $y = [int]$bounds.top + [int]($height / 2)
        Mcp "input_tap" @{ x = $x; y = $y; duration_ms = 50 } | Out-Null
        Start-Sleep -Milliseconds 550
    } catch {
    }
}

function NavigateTo([string]$Label, [object]$Dump) {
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
    if ($null -ne $row) {
        Mcp "tap_ui" @{ object_id = $row.object_id; index = 0 } | Out-Null
        Start-Sleep -Milliseconds 800
        return DumpUi
    }
    if ($null -eq $row) {
        Write-Warning "Scene drawer row was not found: $Label"
    }
    return $Dump
}

if (-not $NoLaunch) {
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
}

$dump = DumpUi
if (-not [string]::IsNullOrWhiteSpace($Section)) {
    $dump = NavigateTo $Section $dump
}
if ($QueryOnly) {
    Write-Output ($dump.accessibility | ConvertTo-Json -Compress)
    exit 0
}
if (-not $dump.accessibility.provider -or
        -not $dump.accessibility.root -or
        $dump.accessibility.root_child_count -lt 1) {
    throw "SceneView did not expose an accessibility node provider root"
}
if ($dump.render.band_count -lt 1) {
    throw "Scene render plan has no canvas band"
}
if (@($dump.nodes | Where-Object { $null -ne $_.range }).Count -eq 0) {
    $dump = NavigateTo "Basics" $dump
}
if (@($dump.nodes | Where-Object { $null -ne $_.range }).Count -eq 0) {
    $dump = NavigateTo "Component lab" $dump
}
$ranges = @($dump.nodes | Where-Object { $null -ne $_.range })
if ($ranges.Count -eq 0) {
    throw "Scene did not expose Accessibility range metadata"
}
$range = $ranges[0]
if ($range.accessibility_role -eq "none" -or
        $range.range.max -le $range.range.min -or
        $range.range.current -lt $range.range.min) {
    throw "Scene range metadata is incomplete"
}
$byRole = Mcp "find_ui" @{ role = $range.accessibility_role; limit = 20 }
if ($byRole.match_count -lt 1) {
    throw "Scene role filter did not find the ranged control"
}

$collections = @($dump.nodes | Where-Object {
    $null -ne $_.collection -and $_.collection.rows -gt 0
})
if ($collections.Count -eq 0) {
    $dump = NavigateTo "Lists & grids" $dump
    $collections = @($dump.nodes | Where-Object {
        $null -ne $_.collection -and $_.collection.rows -gt 0
    })
}
if ($collections.Count -eq 0) {
    $dump.nodes | Where-Object {
        $_.class -match "Recycler|List|Grid|Pager|Spinner|Stack" -or
        $_.text -match "Components|Recycler|Grid|List"
    } | Select-Object object_id, class, text, accessibility_role |
        Format-Table -AutoSize | Out-String | Write-Output
    throw "Scene did not expose Accessibility collection metadata"
}
$collectionItems = @($dump.nodes | Where-Object {
    $null -ne $_.collection -and $null -ne $_.collection.item_row_span
})
if ($collectionItems.Count -eq 0) {
    throw "Scene did not expose Accessibility collection item metadata"
}

Write-Output ("SCENE ACCESSIBILITY TESTS PASS range={0} role={1} collections={2} items={3} root={4}x{5} shown={6} parentImportant={7} queries={8} bands={9} proxies={10} interleaved={11}" -f
    $range.object_id, $range.accessibility_role, $collections.Count,
    $collectionItems.Count, $dump.accessibility.width, $dump.accessibility.height,
    $dump.accessibility.shown, $dump.accessibility.parent_important,
    $dump.accessibility.query_count, $dump.render.band_count,
    $dump.render.surface_proxy_count, $dump.render.interleaved)
