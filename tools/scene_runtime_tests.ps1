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

function ImeShown {
    $ime = & $adb -s $Serial shell dumpsys input_method 2>$null
    return [bool]($ime -match "mInputShown=true")
}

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

function FindMenuRow([string]$Label) {
    $found = Mcp "find_ui" @{ text = $Label; contains = $true; limit = 20 }
    return @($found.nodes | Where-Object { $_.clickable -eq $true }) |
        Select-Object -First 1
}

function FindMenuRowDump([string]$Label) {
    $dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $true }
    foreach ($node in @($dump.nodes)) {
        if ($node.clickable -eq $true -and $node.text -eq $Label) {
            return $node
        }
    }
    return $null
}

function NavigateTo([string]$Label, [string]$Alternate = "") {
    $row = FindMenuRow $Label
    if ($null -eq $row -and $Alternate) { $row = FindMenuRowDump $Alternate }
    if ($null -eq $row) {
        for ($attempt = 0; $attempt -lt 2 -and $null -eq $row; $attempt++) {
            OpenDrawer
            for ($wait = 0; $wait -lt 15 -and $null -eq $row; $wait++) {
                $row = FindMenuRow $Label
                if ($null -eq $row -and $Alternate) {
                    $row = FindMenuRowDump $Alternate
                }
                if ($null -eq $row) { Start-Sleep -Milliseconds 100 }
            }
        }
    }
    if ($null -eq $row) { throw "Scene drawer row was not found: $Label" }
    Mcp "tap_ui" @{ object_id = $row.object_id; index = 0 } | Out-Null
    Start-Sleep -Milliseconds 800
}

try {
    Mcp "stop_app" @{ package = $Package } | Out-Null
    Start-Sleep -Milliseconds 500
} catch {
}
$launched = Mcp "launch_app" @{
    package = $Package
    wait_for_ui = $true
    timeout_ms = 120000
}
if (-not $launched.wait.ready) { throw "Scene first frame was not presented" }

$dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
if ($dump.node_count -lt 1) { throw "Scene dump is empty" }
$sceneNodes = @($dump.nodes | Where-Object { $_.class -like "Scene*" })
if ($sceneNodes.Count -eq 0) { throw "dump_ui did not return Scene nodes" }

NavigateTo "Basics"

$tap = Mcp "input_tap" @{ x = 200; y = 220; duration_ms = 60 }
if (-not $tap.completed) { throw "raw Scene tap did not complete" }
$swipe = Mcp "input_swipe" @{
    x1 = 500; y1 = 1100; x2 = 500; y2 = 400; duration_ms = 180
}
if (-not $swipe.completed) { throw "raw Scene swipe did not complete" }
$key = Mcp "input_key" @{ keycode = "KEYCODE_ENTER" }
if (-not $key.handled) { throw "raw key event was not dispatched" }
$gamepad = Mcp "input_gamepad" @{ axis_x = 0.5; axis_y = -0.25; hat_x = 1 }
if (-not $gamepad.dispatched) { throw "gamepad axes were not dispatched" }

$zhComponents = -join ([char[]](0x7EC4,0x4EF6,0x5B9E,0x9A8C,0x5BA4))
NavigateTo "Component lab" $zhComponents

$editable = Mcp "find_ui" @{
    role = "edit_text"
    limit = 5
}
if ($editable.match_count -lt 1) { throw "Scene editable node was not found" }
$editNode = $editable.nodes[0]
$tappedEdit = Mcp "tap_ui" @{ object_id = $editNode.object_id; index = 0 }
if (-not $tappedEdit.result) { throw "Scene editable tap was not queued" }
$editFocused = $false
for ($attempt = 0; $attempt -lt 20 -and -not $editFocused; $attempt++) {
    Start-Sleep -Milliseconds 100
    $focusedDump = Mcp "dump_ui" @{ format = "json"; include_invisible = $true }
    $editFocused = @($focusedDump.nodes | Where-Object {
        $_.object_id -eq $editNode.object_id -and $_.focused -eq $true
    }).Count -gt 0
}
if (-not $editFocused) { throw "Scene editable node did not receive focus" }

$text = Mcp "input_text" @{ text = "SceneIME"; clear = $true }
if ($text.object_id -ne $editNode.object_id) { throw "text input did not use focused node" }
Start-Sleep -Milliseconds 500
$after = Mcp "dump_ui" @{ format = "json"; include_invisible = $true }
$updated = @($after.nodes | Where-Object {
    $_.object_id -eq $editNode.object_id -and $_.text -eq "SceneIME"
})
if ($updated.Count -ne 1) { throw "Guest text did not update from Scene IME path" }

$image = Mcp "screenshot" @{ scale = 1.0 }
if ($image.type -ne "image" -or -not $image.data) {
    throw "Scene screenshot did not return PNG data"
}

$logs = Mcp "read_logs" @{ lines = 500; filter = "session touch" }
if ($logs.text -notmatch "session touch") { throw "raw touch did not reach Guest" }
$keyLogs = Mcp "read_logs" @{ lines = 500; filter = "session key" }
if ($keyLogs.text -notmatch "session key") { throw "raw key did not reach Guest" }
$motionLogs = Mcp "read_logs" @{ lines = 500; filter = "session generic-motion" }
if ($motionLogs.text -notmatch "session generic-motion") {
    throw "generic motion did not reach Guest"
}

# A stale focused editable must not make the IME pop up on navigation. The
# user can dismiss the IME, open the drawer/menu, and switch sections without
# the keyboard returning; switching away also clears the guest focus.
& $adb -s $Serial shell input keyevent 4 | Out-Null
Start-Sleep -Milliseconds 500
if (ImeShown) { throw "IME did not hide after BACK" }
OpenDrawer
if (ImeShown) { throw "IME re-appeared after opening the navigation drawer" }
NavigateTo "Basics"
Start-Sleep -Milliseconds 400
$finalDump = Mcp "dump_ui" @{ format = "json"; include_invisible = $true }
$stillFocused = @($finalDump.nodes | Where-Object {
    $_.semantic_role -eq "TEXT_EDITABLE" -and $_.focused -eq $true
})
if ($stillFocused.Count -gt 0) {
    throw "Hidden editable kept guest focus after section change"
}
if (ImeShown) { throw "IME re-appeared after section change" }

Write-Output "SCENE RUNTIME TESTS PASS"
