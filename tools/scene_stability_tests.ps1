param(
    [string]$Serial = "127.0.0.1:16384",
    [int]$Port = 0,
    [string]$Package = "com.coke.target",
    [int]$Sessions = 20
)

# Session-churn stability acceptance. The target app spawns background guest
# threads during Activity.onCreate; repeated stop/launch cycles exercise the
# multi-Carrier scheduler, class initialization and dispatch-cache paths that
# previously showed up as intermittent native heap corruption. The host process
# must stay identical and no new tombstone may appear.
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

$initialPid = HostPid
if ($initialPid -eq "") { throw "Host process is not running" }
$initialTombstones = Tombstones
& $adb -s $Serial logcat -c | Out-Null
for ($session = 1; $session -le $Sessions; $session++) {
    try {
        Mcp "stop_app" @{ package = $Package } | Out-Null
    } catch {
    }
    Start-Sleep -Milliseconds 250
    $launched = Mcp "launch_app" @{
        package = $Package
        wait_for_ui = $true
        timeout_ms = 120000
    }
    if (-not $launched.wait.ready) {
        throw "Scene first frame was not presented in session $session"
    }
    $dump = Mcp "dump_ui" @{ format = "json"; include_invisible = $false }
    if ([int]$dump.node_count -lt 1) {
        throw "Scene dump was empty in session $session"
    }
    Start-Sleep -Milliseconds 150
    $hostPid = HostPid
    if ($hostPid -ne $initialPid) {
        throw ("Host process changed in session {0}: {1} -> {2}" -f
            $session, $initialPid, $hostPid)
    }
    if ($session % 5 -eq 0) {
        Write-Output ("stability session {0}/{1} pid={2}" -f
            $session, $Sessions, $hostPid)
    }
}
$finalPid = HostPid
if ($finalPid -ne $initialPid) {
    throw ("Host process changed at end: {0} -> {1}" -f $initialPid, $finalPid)
}
$finalTombstones = Tombstones
$newTombstones = @($finalTombstones | Where-Object {
        $initialTombstones -notcontains $_
    })
if ($newTombstones.Count -gt 0) {
    throw ("New tombstones appeared: {0}" -f ($newTombstones -join ", "))
}
$identityErrors = @(& $adb -s $Serial logcat -d -v brief |
    Where-Object {
        $_ -match 'getPackageInfo: no info|getApplicationInfo: no info|AppModePackageInfo .* failed|AppModeApplicationInfo .* failed'
    })
if ($identityErrors.Count -gt 0) {
    throw ("App-mode PackageManager identity failure in logcat: {0}" -f
        ($identityErrors[-1]))
}
Write-Output ("SCENE STABILITY TESTS PASS sessions={0} tombstones_before={1} tombstones_after={2} identity_failures=0" -f
    $Sessions, $initialTombstones.Count, $finalTombstones.Count)
