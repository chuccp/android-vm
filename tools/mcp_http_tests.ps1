param(
    [string]$Serial = "emulator-5554",
    [int]$Port = 18765,
    [string]$Apk = ""
)

$ErrorActionPreference = "Stop"

$forwardScript = Join-Path $PSScriptRoot "mcp_forward.ps1"
& $forwardScript -Serial $Serial -Port $Port

$baseUrl = "http://127.0.0.1:$Port"
$mcpUrl = "$baseUrl/mcp"

$health = Invoke-RestMethod -Method Get -Uri "$baseUrl/health"
if (-not $health.ok) {
    throw "MCP health check failed"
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
if (($tools.result.tools | Measure-Object).Count -lt 4) {
    throw "MCP tools/list is incomplete"
}
Write-Output "PASS: HTTP MCP initialize/tools/list"

if ($Apk) {
    $apkPath = (Resolve-Path -LiteralPath $Apk).Path
    $encodedName = [Uri]::EscapeDataString((Split-Path -Leaf $apkPath))
    $uploadText = curl.exe -sS --max-time 300 -X POST `
        --data-binary "@$apkPath" "$baseUrl/upload?filename=$encodedName"
    $upload = $uploadText | ConvertFrom-Json
    if (-not $upload.upload_id) {
        throw "APK upload failed: $uploadText"
    }
    $installRequest = @{
        jsonrpc = "2.0"
        id = 3
        method = "tools/call"
        params = @{
            name = "install_apk"
            arguments = @{ upload_id = $upload.upload_id; launch = $false }
        }
    } | ConvertTo-Json -Depth 10 -Compress
    $installed = Invoke-RestMethod -Method Post -Uri $mcpUrl `
        -ContentType "application/json" -Body $installRequest
    if ($installed.result.isError) {
        throw "MCP install failed: $($installed.result.content[0].text)"
    }
    Write-Output "PASS: MCP APK upload/install"
}

Write-Output "MCP HTTP TESTS PASS"
