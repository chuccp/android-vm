param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$Package = "com.coke.target",
    [int]$TimeoutSeconds = 20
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

try {
    Mcp "stop_app" @{ package = $Package } | Out-Null
    Start-Sleep -Milliseconds 300
} catch {
}

& $adb -s $Serial logcat -c
$launched = Mcp "launch_app" @{
    package = $Package
    wait_for_ui = $true
    timeout_ms = 120000
}
if (-not $launched.wait.ready) {
    throw "Guest app did not present its first frame"
}

$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
$logs = ""
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 200
    $logs = (& $adb -s $Serial logcat -d -v brief -s NestVmChoreographerProbe:I) -join "`n"
    if ($logs -match "CHOREOGRAPHER PROBE PASS") {
        Write-Output "CHOREOGRAPHER TESTS PASS"
        exit 0
    }
    if ($logs -match "CHOREOGRAPHER PROBE FAIL") {
        throw "Choreographer probe failed:`n$logs"
    }
}

throw "Choreographer probe timed out:`n$logs"
