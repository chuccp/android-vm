# DexVM Host HTTP MCP

DexVM Host runs a Streamable HTTP MCP server inside the Android app process.

- Bind address: `127.0.0.1`
- Port: `18765`
- MCP endpoint: `/mcp`
- Health endpoint: `/health`
- Binary upload endpoint: `/upload?filename=app.apk`

The server is started by `MainActivity` through `McpServerService`.

All APK imports must pass through this MCP service. The Android file picker is
only a source selector: after selection, the app uploads a temporary APK to
`/upload` and calls the `install_apk` tool. `tools/imported_apk_tests.sh` also
uploads and launches through MCP, so the catalog is never populated by copying
the picker result directly.

## Expose To Workstation

```powershell
tools/mcp_forward.ps1 -Serial emulator-5554
```

Equivalent adb command:

```powershell
adb -s emulator-5554 forward tcp:18765 tcp:18765
```

Use the MCP URL:

```text
http://127.0.0.1:18765/mcp
```

## Codex Registration

```powershell
codex mcp remove android-vm
codex mcp add android-vm --url http://127.0.0.1:18765/mcp
codex mcp list
```

New Codex chats pick up the HTTP MCP server. Re-run `mcp_forward.ps1` after an
emulator restart.

## Tools

| Tool | Purpose |
| --- | --- |
| `install_apk` | Import an uploaded APK or an `apk_base64` payload |
| `list_apks` | List imported APKs, labels and private paths |
| `launch_apk` | Launch an imported APK in the normal guest session |
| `remove_apk` | Remove an imported APK |
| `status` | Return MCP server status |

`install_apk` supports `{ "upload_id": "...", "launch": true }` or
`{ "apk_base64": "...", "filename": "app.apk", "launch": true }`.

## Upload Large APKs

Upload first to avoid embedding a large file in JSON:

```powershell
curl.exe -X POST --data-binary "@C:\path\to\app.apk" `
  "http://127.0.0.1:18765/upload?filename=app.apk"
```

The response contains `upload_id`. Pass it to MCP `install_apk`.

## Smoke Test

```powershell
tools/mcp_http_tests.ps1
tools/mcp_http_tests.ps1 -Apk target-app/build/outputs/apk/debug/target-app-debug.apk
```

The server is loopback-only and should be exposed through adb forwarding rather
than binding to the device network.
