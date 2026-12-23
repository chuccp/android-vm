param(
    [string]$Serial = "emulator-5554",
    [int]$Port = 0,
    [string]$Apk = "",
    [switch]$ExerciseUi
)

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "mcp_defaults.ps1")
if (-not $Port) { $Port = $McpDefaultPort }

$forwardScript = Join-Path $PSScriptRoot "mcp_forward.ps1"
& $forwardScript -Serial $Serial -Port $Port

$baseUrl = "http://127.0.0.1:$Port"
$mcpUrl = "$baseUrl/mcp"

$health = Invoke-RestMethod -Method Get -Uri "$baseUrl/health"
if (-not $health.ok) {
    throw "MCP health check failed"
}

function Invoke-McpTool {
    param(
        [int]$Id,
        [string]$Name,
        [hashtable]$Arguments = @{}
    )
    $request = @{
        jsonrpc = "2.0"
        id = $Id
        method = "tools/call"
        params = @{ name = $Name; arguments = $Arguments }
    } | ConvertTo-Json -Depth 12 -Compress
    $response = Invoke-RestMethod -Method Post -Uri $mcpUrl `
        -ContentType "application/json" -Body $request
    if ($response.result.isError) {
        throw "MCP $Name failed: $($response.result.content[0].text)"
    }
    return $response
}

function Convert-McpText {
    param($Response)
    return $Response.result.content[0].text | ConvertFrom-Json
}

$initialize = @{
    jsonrpc = "2.0"
    id = 1
    method = "initialize"
    params = @{
        protocolVersion = "2024-11-05"
        capabilities = @{}
        clientInfo = @{ name = "android-vm-test"; version = "1" }
    }
} | ConvertTo-Json -Depth 8 -Compress

$initialized = Invoke-RestMethod -Method Post -Uri $mcpUrl `
    -ContentType "application/json" -Body $initialize
if (-not $initialized.result.serverInfo.name) {
    throw "MCP initialize returned no server identity"
}

$toolsRequest = @{
    jsonrpc = "2.0"
    id = 2
    method = "tools/list"
    params = @{}
} | ConvertTo-Json -Depth 8 -Compress
$tools = Invoke-RestMethod -Method Post -Uri $mcpUrl `
    -ContentType "application/json" -Body $toolsRequest

$toolNames = @($tools.result.tools | ForEach-Object { $_.name })
foreach ($requiredTool in @(
    "device_status", "list_apps", "app_info", "install_app",
    "uninstall_app", "pull_app", "launch_app", "stop_app",
    "input_tap", "input_swipe", "input_text", "input_key",
    "input_gamepad",
    "dump_ui", "find_ui", "tap_ui", "screenshot",
    "read_logs", "get_properties", "wait_for_ui", "bug_report"
)) {
    if ($toolNames -notcontains $requiredTool) {
        throw "MCP tools/list missing $requiredTool"
    }
}
foreach ($oldTool in @("install_apk", "list_apks", "device_info", "ui_dump", "adb")) {
    if ($toolNames -contains $oldTool) {
        throw "MCP still exposes obsolete tool $oldTool"
    }
}
Write-Output "PASS: HTTP MCP initialize/tools/list"

$status = Convert-McpText (Invoke-McpTool -Id 3 -Name "device_status")
if (-not $status.vm.device.model -or -not $status.vm.session) {
    throw "MCP device_status returned incomplete VM state"
}

$properties = Convert-McpText (Invoke-McpTool -Id 4 -Name "get_properties")
if (-not $properties.properties.'ro.product.model') {
    throw "MCP get_properties returned no device model"
}

$apps = Convert-McpText (Invoke-McpTool -Id 5 -Name "list_apps")
if ($apps.PSObject.Properties.Name -notcontains "apps") {
    throw "MCP list_apps returned no app array"
}
Write-Output "PASS: MCP device_status/get_properties/list_apps"

if ($Apk) {
    $apkPath = (Resolve-Path -LiteralPath $Apk).Path
    $encodedName = [Uri]::EscapeDataString((Split-Path -Leaf $apkPath))
    $uploadText = curl.exe -sS --max-time 300 -X POST `
        --data-binary "@$apkPath" "$baseUrl/upload?filename=$encodedName"
    $upload = $uploadText | ConvertFrom-Json
    if (-not $upload.upload_id) {
        throw "APK upload failed: $uploadText"
    }

    $installed = Convert-McpText (Invoke-McpTool -Id 6 -Name "install_app" `
        -Arguments @{
            upload_id = $upload.upload_id
            replace = $true
            launch = $false
        })
    if (-not $installed.path -or -not $installed.package) {
        throw "MCP install_app did not return a catalog path"
    }
    Write-Output "PASS: MCP APK upload/install_app"

    if ($ExerciseUi) {
        if (-not $installed.package) {
            throw "Installed APK did not expose a package name"
        }
        $launched = Convert-McpText (Invoke-McpTool -Id 7 -Name "launch_app" `
            -Arguments @{
                package = $installed.package
                wait_for_ui = $true
                timeout_ms = 60000
            })
        if (-not $launched.wait.ready) {
            throw "MCP launch_app did not report a ready UI"
        }

        $dump = Convert-McpText (Invoke-McpTool -Id 8 -Name "dump_ui" `
            -Arguments @{ format = "xml" })
        if ($dump.node_count -lt 1 -or -not $dump.xml) {
            throw "MCP dump_ui returned no hierarchy"
        }

        $capture = Invoke-McpTool -Id 9 -Name "screenshot" `
            -Arguments @{ scale = 0.5 }
        if ($capture.result.content[0].type -ne "image") {
            throw "MCP screenshot did not return an image"
        }
        Write-Output "PASS: MCP launch_app/wait_for_ui/dump_ui/screenshot"
    }
}

Write-Output "MCP HTTP TESTS PASS"
