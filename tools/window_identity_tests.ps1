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

function LaunchTarget {
    try { Mcp "stop_app" @{ package = $Package } | Out-Null } catch { }
    Start-Sleep -Milliseconds 400
    $launched = Mcp "launch_app" @{
        package = $Package
        wait_for_ui = $true
        timeout_ms = 120000
    }
    if (-not $launched.wait.ready) { throw "Guest app did not present a frame" }
}

function CheckNodeIdentity([object[]]$Nodes) {
    if ($Nodes.Count -eq 0) { throw "No Scene nodes returned" }
    foreach ($node in $Nodes) {
        if ([int]$node.process_id -le 0) {
            throw "Scene node has no process_id: object_id=$($node.object_id)"
        }
        if ([int]$node.window_id -le 0) {
            throw "Scene node has no window_id: object_id=$($node.object_id)"
        }
        if ([int]$node.content_kind -lt 1 -or [int]$node.content_kind -gt 6) {
            throw "Scene node has bad content_kind: object_id=$($node.object_id)"
        }
    }
}

LaunchTarget
$dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
$nodes = @($dump.nodes)
CheckNodeIdentity $nodes
$mainRoots = @($nodes | Where-Object { [int]$_.parent_id -eq -1 })
if ($mainRoots.Count -lt 1) { throw "Scene root window was not found" }
$mainRoot = $mainRoots[0]
$mainWindow = [int]$mainRoot.window_id

$toolbar = @($nodes | Where-Object {
    $_.text -eq "NestVM Gallery" -and $_.clickable -eq $true
}) | Select-Object -First 1
if ($null -eq $toolbar) { throw "Scene toolbar was not found" }
$height = [Math]::Max(1, [int]$toolbar.bounds.bottom - [int]$toolbar.bounds.top)
$x = [int]$toolbar.bounds.left + [int]($height / 2)
$y = [int]$toolbar.bounds.top + [int]($height / 2)
Mcp "input_tap" @{ x = $x; y = $y; duration_ms = 60 } | Out-Null
Start-Sleep -Milliseconds 700

$drawer = Mcp "find_ui" @{ text = "Dialogs & feedback"; contains = $false; limit = 10 }
$row = @($drawer.nodes | Where-Object { $_.clickable -eq $true }) | Select-Object -First 1
if ($null -eq $row) { throw "Dialogs section row was not found" }
Mcp "tap_ui" @{ object_id = $row.object_id; index = 0 } | Out-Null
Start-Sleep -Milliseconds 700

$dialogButton = Mcp "find_ui" @{ text = "SHOW VM DIALOG"; contains = $false; limit = 10 }
$button = @($dialogButton.nodes | Where-Object { $_.clickable -eq $true }) |
    Select-Object -First 1
if ($null -eq $button) { throw "SHOW VM DIALOG button was not found" }
Mcp "tap_ui" @{ object_id = $button.object_id; index = 0 } | Out-Null
Start-Sleep -Milliseconds 700

$dialogDump = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
$dialogNodes = @($dialogDump.nodes)
CheckNodeIdentity $dialogNodes
$dialogRoot = @($dialogNodes | Where-Object {
    [int]$_.parent_id -eq -1 -and [int]$_.window_id -ne $mainWindow
}) | Select-Object -First 1
if ($null -eq $dialogRoot) { throw "Dialog window was not created" }
$dialogText = @($dialogNodes | Where-Object {
    $_.text -eq "Dialog bridged from guest VM"
}) | Select-Object -First 1
if ($null -eq $dialogText) { throw "Dialog content node was not found" }
if ([int]$dialogText.process_id -ne [int]$mainRoot.process_id) {
    throw "Dialog process_id differs from Activity process_id"
}
if ([int]$dialogText.window_id -ne [int]$dialogRoot.window_id) {
    throw "Dialog node window_id differs from dialog root"
}

LaunchTarget
$relaunch = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
if ($relaunch.node_count -lt 1) { throw "Relaunch produced an empty Scene" }
Write-Output "WINDOW IDENTITY TESTS PASS"
