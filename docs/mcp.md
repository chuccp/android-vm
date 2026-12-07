# DexVM Host HTTP MCP

DexVM Host runs a Streamable HTTP MCP server inside the Android app process.
The server controls the VM directly and implements the useful ADB automation
capabilities as readable, semantic tools. It deliberately does not wrap the
workstation `adb` executable and does not require callers to learn a second
command-line grammar.

- Bind address: `0.0.0.0` (all device network interfaces)
- Port: `18765`
- MCP endpoint: `/mcp`
- Health endpoint: `/health`
- Binary upload endpoint: `/upload?filename=app.apk`

The server is started by `MainActivity` through `McpServerService`. The activity
provides the live guest display and session controller used by input, screenshot,
wait, and UI inspection tools.

All APK imports pass through this MCP service. The Android file picker is only a
source selector: after selection, the app uploads a temporary APK to `/upload`
and calls `install_app`. The catalog is never populated by copying picker output
directly.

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

### Device and app management

| Tool | Capability |
| --- | --- |
| `device_status` | Device, display, runtime and active session status |
| `list_apps` | Installed package, label, version, UID, path and active state |
| `app_info` | Metadata for one app |
| `install_app` | Install from upload id or base64, optionally replace and launch |
| `uninstall_app` | Stop if needed and remove an app |
| `pull_app` | Return an installed APK as base64 |
| `launch_app` | Launch by package, APK filename or label |
| `stop_app` | Stop the active VM app |
| `wait_for_ui` | Wait for running UI and optionally wait for text |

### Input and inspection

| Tool | Capability |
| --- | --- |
| `input_tap` | Tap guest coordinates |
| `input_swipe` | Swipe between guest coordinates |
| `input_text` | Append or replace text in a guest input |
| `input_key` | Dispatch an Android key event |
| `dump_ui` | Return the UI tree as JSON or XML |
| `find_ui` | Find nodes by object id, text or content description |
| `tap_ui` | Tap the nearest clickable node selected by text/object id |
| `screenshot` | Return a PNG MCP image |
| `read_logs` | Read VM run progress logs |
| `get_properties` | Read device/display/package properties |
| `bug_report` | Collect status, properties, UI and logs in one call |

## End-to-End Workflow

1. Upload an APK to `/upload`.
2. Call `install_app` with the returned `upload_id`.
3. Call `launch_app` with `wait_for_ui: true`.
4. Use `dump_ui` or `find_ui` to locate controls.
5. Use `tap_ui`, `input_text`, or coordinate input.
6. Call `screenshot` to inspect the rendered VM.

Example install:

```json
{
  "name": "install_app",
  "arguments": {
    "upload_id": "...",
    "replace": true,
    "launch": true,
    "wait_for_ui": true,
    "timeout_ms": 60000
  }
}
```

Example launch:

```json
{
  "name": "launch_app",
  "arguments": {
    "package": "com.example.demo",
    "wait_for_ui": true
  }
}
```

## Input Coordinates

Coordinates are guest display pixels from `device_status` or `dump_ui`, not host
screen pixels. A portrait session is commonly `720 x <height>` and a landscape
session is `1920 x 1080`.

```json
{
  "name": "input_tap",
  "arguments": { "x": 360, "y": 1200 }
}
```

```json
{
  "name": "input_swipe",
  "arguments": {
    "x1": 360,
    "y1": 1200,
    "x2": 360,
    "y2": 300,
    "duration_ms": 300
  }
}
```

`input_text` targets the focused field by default. Prefer `tap_ui` first to
focus a control, or pass `object_id`.

## UI Tree

`dump_ui` returns flat nodes with:

- stable `object_id` and `parent_id`
- class, text and content description
- visible, clickable, focusable, focused, enabled, checkable and selected state
- guest-pixel bounds
- child object ids

`find_ui` can select by exact or substring text, content description or object
id. `tap_ui` applies the same selector and walks to the nearest clickable
ancestor.

## Upload Large APKs

Upload first to avoid embedding a large file in JSON:

```powershell
curl.exe -X POST --data-binary "@C:\path\to\app.apk" `
  "http://127.0.0.1:18765/upload?filename=app.apk"
```

The response contains `upload_id`. Pass it to `install_app`.

`install_app` also accepts `{ "apk_base64": "...", "filename": "app.apk" }`.

## Smoke Test

```powershell
tools/mcp_http_tests.ps1
tools/mcp_http_tests.ps1 -Apk target-app/build/outputs/apk/debug/target-app-debug.apk
tools/mcp_http_tests.ps1 `
  -Apk target-app/build/outputs/apk/debug/target-app-debug.apk -ExerciseUi
```

The server listens on all device network interfaces. Use `adb forward` when the
workstation should connect through USB, or use the device's reachable IP address
when both sides share a trusted network. The MCP currently has no authentication
and grants VM installation, input, screenshot and inspection authority.
