param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 18765,
    [string]$Package = "com.coke.target"
)

$ErrorActionPreference = "Stop"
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

$swipeRequest = @{
    jsonrpc = "2.0"
    id = 9001
    method = "tools/call"
    params = @{
        name = "input_swipe"
        arguments = @{
            x1 = 500
            y1 = 620
            x2 = 500
            y2 = 1180
            duration_ms = 1400
        }
    }
} | ConvertTo-Json -Depth 12 -Compress
$job = Start-ThreadJob -ScriptBlock {
    param($Target, $Body)
    Invoke-RestMethod -Method Post -Uri $Target -ContentType "application/json" `
        -Body $Body
} -ArgumentList $url, $swipeRequest

$over = $null
for ($attempt = 0; $attempt -lt 20 -and $null -eq $over; $attempt++) {
    Start-Sleep -Milliseconds 90
    $dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
    $over = @($dump.nodes | Where-Object { $null -ne $_.overscroll }) |
        Select-Object -First 1
}
Wait-Job $job | Out-Null
$swipeResponse = Receive-Job $job
Remove-Job $job
if ($swipeResponse.result.isError) {
    throw "Overscroll swipe failed"
}
if ($null -eq $over) {
    $logs = Mcp "read_logs" @{
        lines = 300
        filter = "DexVmOverscroll"
    }
    $nativeLogs = & $adb -s $Serial logcat -d -v brief |
        Select-String -Pattern "DexVmOverscroll"
    if ($logs.text -notmatch "DexVmOverscroll" -and
            @($nativeLogs).Count -eq 0) {
        throw "Overscroll dispatch was not observable during edge swipe"
    }
    Write-Output "SCENE OVERSCROLL TEST PASS source=native"
    exit 0
}

Write-Output ("SCENE OVERSCROLL TEST PASS object={0} x={1} y={2}" -f
    $over.object_id, $over.overscroll.x, $over.overscroll.y)
