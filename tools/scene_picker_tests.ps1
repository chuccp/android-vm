param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$Package = "com.coke.target"
)

# Drives the host DatePicker and TimePicker on the Selection page and verifies
# the guest receives the field feedback (the target reports the selected value
# through its capability status TextView). This exercises the host picker touch
# forwarding, the DatePicker/TimePicker adapters and the guest field callback.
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
    Start-Sleep -Milliseconds 1000
}

function GetNodes {
    $dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $true }
    return @($dump.nodes)
}

function FindWidget([int]$Widget) {
    $nodes = GetNodes
    return @($nodes | Where-Object { [int]$_.platform_widget -eq $Widget }) |
        Select-Object -First 1
}

function WaitForText([string]$Needle, [int]$Attempts = 30) {
    for ($i = 0; $i -lt $Attempts; $i++) {
        $nodes = GetNodes
        if (@($nodes | Where-Object {
                    ($_.text -as [string]) -like "*$Needle*"
                }).Count -gt 0) {
            return $true
        }
        Start-Sleep -Milliseconds 100
    }
    return $false
}

function WaitForWidgetProgress([int]$Widget, [int]$Expected, [int]$Attempts = 30) {
    for ($i = 0; $i -lt $Attempts; $i++) {
        $node = FindWidget $Widget
        if ($null -ne $node -and [int]$node.progress -eq $Expected) {
            return $true
        }
        Start-Sleep -Milliseconds 100
    }
    return $false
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

NavigateTo "Selection"
$swipe = Mcp "input_swipe" @{
    x1 = $width - 60
    y1 = [int]($height * 0.75)
    x2 = $width - 60
    y2 = [int]($height * 0.375)
    duration_ms = 500
}
if (-not $swipe.completed) { throw "Scene page swipe did not complete" }
Start-Sleep -Milliseconds 900

$datePicker = FindWidget 14
if ($null -eq $datePicker) { throw "DatePicker node was not found" }
$dateWidth = [int]$datePicker.bounds.right - [int]$datePicker.bounds.left
$dateHeight = [int]$datePicker.bounds.bottom - [int]$datePicker.bounds.top
$dateX = [int]$datePicker.scene_origin_x + [int][Math]::Round($dateWidth * 0.378)
$dateY = [int]$datePicker.scene_origin_y + [int][Math]::Round($dateHeight * 0.675)
$dateTap = Mcp "input_tap" @{ x = $dateX; y = $dateY; duration_ms = 50 }
if (-not $dateTap.completed) { throw "DatePicker tap did not complete" }
$dateExpected = "DatePicker 2026-11-10"
if (-not (WaitForText $dateExpected)) {
    throw "Guest did not receive DatePicker field feedback: $dateExpected"
}
if (-not (WaitForWidgetProgress 14 20261010)) {
    throw "DatePicker Scene progress did not reach 20261010"
}

$timePicker = FindWidget 24
if ($null -eq $timePicker) { throw "TimePicker node was not found" }
$timeWidth = [int]$timePicker.bounds.right - [int]$timePicker.bounds.left
$timeHeight = [int]$timePicker.bounds.bottom - [int]$timePicker.bounds.top
$timeX = [int]$timePicker.scene_origin_x + [int][Math]::Round($timeWidth * 0.275)
$timeY = [int]$timePicker.scene_origin_y + [int][Math]::Round($timeHeight * 0.601)
$timeTap = Mcp "input_tap" @{ x = $timeX; y = $timeY; duration_ms = 50 }
if (-not $timeTap.completed) { throw "TimePicker tap did not complete" }
$timeExpected = "TimePicker 10:30"
if (-not (WaitForText $timeExpected)) {
    throw "Guest did not receive TimePicker field feedback: $timeExpected"
}
if (-not (WaitForWidgetProgress 24 631)) {
    throw "TimePicker Scene progress did not reach 631"
}

NavigateTo "Basics"
$calendar = $null
for ($attempt = 0; $attempt -lt 3; $attempt++) {
    $calendar = FindWidget 15
    if ($null -ne $calendar) {
        $calendarTop = [int]$calendar.scene_origin_y
        $calendarHeight = [int]$calendar.bounds.bottom - [int]$calendar.bounds.top
        if ($calendarTop -ge 0 -and $calendarTop + $calendarHeight -le $height) {
            break
        }
    }
    $swipe = Mcp "input_swipe" @{
        x1 = $width - 60
        y1 = [int]($height * 0.75)
        x2 = $width - 60
        y2 = [int]($height * 0.3333)
        duration_ms = 500
    }
    if (-not $swipe.completed) { throw "Basics page swipe did not complete" }
    Start-Sleep -Milliseconds 800
    $calendar = FindWidget 15
}
if ($null -eq $calendar) { throw "CalendarView node was not found" }
$calendarWidth = [int]$calendar.bounds.right - [int]$calendar.bounds.left
$calendarHeight = [int]$calendar.bounds.bottom - [int]$calendar.bounds.top
$calendarX = [int]$calendar.scene_origin_x + [int][Math]::Round($calendarWidth * 0.358)
$calendarY = [int]$calendar.scene_origin_y + [int][Math]::Round($calendarHeight * 0.561)
$calendarTap = Mcp "input_tap" @{ x = $calendarX; y = $calendarY; duration_ms = 50 }
if (-not $calendarTap.completed) { throw "CalendarView tap did not complete" }
if (-not (WaitForWidgetProgress 15 20760)) {
    throw "CalendarView Scene progress did not reach 20760"
}

Write-Output ("SCENE PICKER TESTS PASS date='{0}' time='{1}' calendar=20760" -f $dateExpected, $timeExpected)
