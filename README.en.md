**README languages:** [简体中文](README.md) · **English** · [日本語](README.ja.md) · [繁體中文](README.zh-TW.md)

**Direct execution plan:** [简体中文](docs/direct-execution-plan.md) · [English](docs/direct-execution-plan.en.md) · [日本語](docs/direct-execution-plan.ja.md) · [繁體中文](docs/direct-execution-plan.zh-TW.md)

# nestVM

NestVM is a Guest APK runtime that runs inside an Android application process. Instead of handing the Guest APK to the host ART for direct execution, it provides its own DEX interpretation, object model and GC, JNI, Guest Native, Android Framework semantics, and UI scene bridging.

The project's ultimate compatibility goal is to run unmodified Android APKs. Runtime capability must not depend on modifying APKs, special-casing package names or class names, or pre-injecting app-specific patches; uncovered APIs, syscalls, Native ABIs, and UI behaviors are uniformly treated as compatibility gaps and closed over time.

```text
Guest APK
  -> DEX / Manifest / Resources parsing
  -> Application / Provider / Activity lifecycle
  -> DEX execution and Guest Native execution
  -> SceneFrame / ScenePatch
  -> Host Canvas and platform View proxy
  <- Touch / keyboard / IME / control events
```

This repository is a collection of a runnable VM host, the basic Guest runtime, a target test APK, and a set of device acceptance tools. See the [framework documentation](docs/framework.md) for implementation boundaries and extension points.

## Current capabilities

- APK import, replacement, uninstallation, and app directory management.
- Guest DEX parsing, class loading, interpreted execution, exceptions, the object model, the heap, and mark-sweep GC.
- Application, Provider, and launcher Activity lifecycle.
- Guest ELF loading, the AArch64 executor, JNIEnv/JavaVM, pthread, TLS, signals, and common syscalls.
- One Guest Java thread corresponds to one host OS thread, supporting blocking native handoff, JNI attach, and GC safepoints.
- Guest View traversal, measure/layout/draw, full Scene frames, and incremental patches.
- Tap, long press, text, IME, scrolling, drawer, picker, Surface, and platform control event injection.
- TCP/UDP/DNS/TLS, NetworkInterface, Connectivity, and Wi-Fi state projection.
- Host Bluetooth adapter and bonded device snapshots, plus a bridge for real sensor events.
- Host capability bridges for fonts, Skia paths, Toast, notifications, Popup, and more.
- An in-device MCP HTTP service for installation, launch, input, UI queries, screenshots, and log reading.
- `arm64-v8a` and `x86_64` build targets.

Current capabilities are measured jointly by modeled APIs, compatibility matrices, fixtures, and device regression. Failing items are implementation gaps to be filled, not grounds for excluding APKs from the project's scope.

## Architecture overview

```text
com.nestvm.host
  MainActivity / HostShell
  ApkCatalog
  SurfaceHost / SceneView
  Host platform bridges
  MCP control plane
          |
          | NativeBridge + JNI
          v
libnestvm.so
  AppProcessManager / SessionState
    |
    +-- DEX runtime
    |     DexFile / ClassLinker / Interpreter
    |     Object Model / Heap / GC
    |     Guest OS thread / Looper
    |
    +-- Guest Native
    |     ELF / Address Space / A64 CPU
    |     JNIEnv / pthread / TLS / signal
    |     fd / vfs / io / event / net syscall
    |
    +-- Android Framework
          Lifecycle / View / Resources
          LayoutInflater / Canvas / Dialog
          ViewSnapshot -> Scene protocol
```

The host obtains the Guest UI through the `SCN1` Scene protocol. The first frame is a full scene, and subsequent frames are usually incremental patches; the host re-requests a full snapshot when the revision does not match.

## Repository layout

| Path | Contents |
| --- | --- |
| `app/` | Android host, MCP, UI, platform bridges, and `libnestvm.so` sources |
| `runtime-lib/` | Basic Guest Java/Android APIs, built as `android-base.apk` |
| `target-app/` | Target test APK with AndroidX, third-party libraries, and Native fixtures |
| `app/src/main/cpp/dex/` | DEX files, instructions, and MUTF-8 |
| `app/src/main/cpp/core/` | Objects, class loading, interpreter, built-in classes, and Framework semantics |
| `app/src/main/cpp/nativevm/` | Guest ELF, A64 CPU, syscalls, threads, and TLS |
| `app/src/main/cpp/vm_jni/` | Guest JNIEnv, JavaVM, handles, and reflection |
| `app/src/main/cpp/bridge/` | ViewSnapshot, input bridge, and Scene codec |
| `app/src/main/cpp/runtime_session/` | App process, windows, sessions, and presentation state |
| `tools/` | Build, boundary check, device test, and diagnostic scripts |
| `docs/framework.md` | Detailed framework description of the current implementation |
| `docs/ui-architecture.md` | Final UI architecture specification, component boundaries, and compatibility acceptance requirements |
| `docs/platform-capabilities.md` | Network, Bluetooth, sensor, GPS, and system capability specifications |
| `docs/runtime-implementation.md` | Guest runtime implementation document: coroutine removal, OS threads, and currently known gaps |
| `docs/direct-execution-plan.md` | Current state and migration plan for Guest Native direct execution (Simplified Chinese; switchable to English / Japanese / Traditional Chinese) |

Top-level `multi-app-a/` and `multi-app-b/` are currently not included in the root `settings.gradle.kts` and are not part of the default Gradle build graph.

## Requirements

- Android Studio or a working Android Gradle Plugin 9.3.0 toolchain.
- Android SDK Platform 35 (host module) and SDK Platform 37 (`target-app`).
- Android NDK and CMake 3.22.1.
- JDK 17 or later; the exact minimum is governed by the current Android Gradle Plugin requirements.
- A device running at least Android 12 (API 31).
- PowerShell or Bash for running tool scripts for the corresponding platform.

The project uses Gradle 9.6.0 with Gradle parallel builds and caching enabled. The SDK path is provided by `local.properties`, `ANDROID_SDK_ROOT`, or `ANDROID_HOME`.

## Build

Windows PowerShell:

```powershell
.\gradlew.bat :runtime-lib:assembleDebug
.\gradlew.bat :app:assembleDebug
.\gradlew.bat :target-app:assembleDebug
```

Linux/macOS:

```bash
./gradlew :runtime-lib:assembleDebug
./gradlew :app:assembleDebug
./gradlew :target-app:assembleDebug
```

`runtime-lib` first generates the base Guest APK, and `app` then copies it as the host asset `android-base.apk`. Building or installing `:app` usually does not require installing `runtime-lib` separately.

Install the host:

```powershell
adb install -r .\app\build\outputs\apk\debug\app-debug.apk
```

The default application ID is `com.nestvm.host`, and the launcher name is `NestVM Host`.

## Running a Guest APK

1. Launch `NestVM Host`.
2. Tap `+` on the launcher and import an APK through the system file picker.
3. After the import completes, tap the app icon.
4. VM progress logs are shown during launch; once the first frame is ready, the view switches to the Guest Scene.
5. Returning to the launcher retains still-live Guest tasks; tapping again switches back.

Imported APKs are stored in the host app directory `files/apps/`. UI import ultimately also goes through the in-device MCP `/upload` and `install_app` chain, avoiding any bypass of the VM's app directory management.

## MCP automation

After the host starts, it brings up a local MCP HTTP service, listening by default on:

```text
http://0.0.0.0:18765/mcp
```

Forward it to the workstation over USB:

```powershell
adb forward tcp:18765 tcp:18765
Invoke-RestMethod http://127.0.0.1:18765/health
```

Equivalent commands on Linux/macOS:

```bash
adb forward tcp:18765 tcp:18765
curl http://127.0.0.1:18765/health
```

Common MCP tools:

| Tool | Purpose |
| --- | --- |
| `device_status` | VM, display, and current session status |
| `list_apps` / `app_info` | App directory and metadata |
| `install_app` / `uninstall_app` | Install and uninstall |
| `launch_app` / `stop_app` | Start and stop Guest apps |
| `input_tap` / `input_swipe` / `input_text` | Input automation |
| `dump_ui` / `find_ui` / `tap_ui` / `accessibility_action` | UI tree queries, interaction, and accessibility action injection |
| `screenshot` / `read_logs` / `bug_report` | Screenshots, logs, and diagnostics |

See [`mcp.example.json`](mcp.example.json) for an example client configuration:

```json
{
  "mcpServers": {
    "android-vm": {
      "url": "http://127.0.0.1:18765/mcp"
    }
  }
}
```

Do not expose port `18765` directly to untrusted networks. The MCP service can install APKs, send input, and read screenshots and logs, among other device-control capabilities.

## Testing

First confirm the relevant APKs are built, then choose the test scope:

```powershell
# List pushable NativeVM device test suites
powershell -ExecutionPolicy Bypass -File .\tools\device_tests.ps1 -ListSuites

# Run the default device suite
powershell -ExecutionPolicy Bypass -File .\tools\device_tests.ps1
```

Common scripts are located in `tools/`:

- `core_tests.sh`: interpreter and core VM smoke tests.
- `gc_tests.sh`, `gc_auto_tests.sh`: GC regression.
- `jni_full_tests.sh`, `jni_deep_tests.sh`: JNI ABI and functionality.
- `nativevm_tests.sh`: ELF, A64, threads, syscalls, and signals.
- `thread_wait_tests.sh`: OS thread and wait-primitive regression.
- `lifecycle_tests.sh`, `scene_protocol_tests.sh`: lifecycle and Scene protocol.
- `render_tests.sh`: retained as a compatibility entry point; delegates to Scene host acceptance.
- `scene_runtime_tests.sh`: SCN1 v12 Java codec, model, and SceneStore self-tests.
- `scene_runtime_tests.ps1`, `scene_accessibility_tests.ps1`, `scene_overscroll_test.ps1`, `scene_plugin_tests.ps1`, `scene_picker_tests.ps1`, `scene_performance_tests.ps1`, `scene_stability_tests.ps1`: Scene device-side runtime state, accessibility, scroll authority, plugin targeting, picker input, performance, and session stability acceptance (requires PowerShell).
- `choreographer_tests.ps1`: Guest Choreographer frame callbacks, cancellation, delays, and `View.postOnAnimation` device acceptance (requires PowerShell).
- `window_identity_tests.ps1`: device acceptance for Activity/Dialog window identity, processId/windowId/contentKind, and window-switch cleanup (requires PowerShell).
- `scene_multiapp_tests.ps1`: acceptance for Scene clearing after multi-app switching, Surface plugin input, and AccessibilityNodeProvider action injection; automatically invokes `build_minimal_second_app.sh` to build a temporary second app (requires PowerShell, bash, and the Android SDK).
- `mcp_http_tests.ps1`: MCP installation, launch, UI query, and screenshot chain.
- `architecture_boundaries.sh`: module include boundary check; the runtime environment requires `rg`.

Some scripts depend on a local C++ compiler, the Android SDK/NDK, an online device, or pre-generated fixtures in `app/src/main/cpp/tests/out/`. See each script's header for its specific inputs.

## Current boundaries

- The project goal is to run unmodified APKs directly; the current test pass rate represents staged coverage, and failing items must be added to the compatibility gap list and closed.
- Guest Apps are not independent OS processes; PID, UID, parent-child relationships, and PGID are mainly VM semantic projections.
- Multiple Guest Apps can retain tasks, but the host currently has only one foreground display slot; achieving genuine parallel progress still requires further tightening of process bindings and shared state.
- The host's minimum API is 31 and target API is 35; the API 26 configuration of `target-app` does not represent the host's supported range.
- Unmodeled APIs, syscalls, or Native semantics should fail explicitly and should not silently fall back to the host ART/JVM.
- Scene, JNI, input, and platform bridges all have version or length constraints; protocol changes require synchronizing C++, Java, and tests.

## Further reading

- [Current framework description](docs/framework.md)
- [Guest Native runtime](docs/native-runtime.md)
- [Guest runtime implementation document (coroutine removal and known gaps)](docs/runtime-implementation.md)
- [Guest Native direct execution: current state and migration plan](docs/direct-execution-plan.en.md) ([简体中文](docs/direct-execution-plan.md) · [日本語](docs/direct-execution-plan.ja.md) · [繁體中文](docs/direct-execution-plan.zh-TW.md))
- [UI architecture specification (final)](docs/ui-architecture.md)
- [Platform capability framework](docs/platform-capabilities.md)
- [Native interface](app/src/main/java/com/nestvm/host/NativeBridge.java)
- [Host entry point](app/src/main/java/com/nestvm/host/ui/MainActivity.java)
- [VM initialization and lifecycle](app/src/main/cpp/contract/host_jni/runtime_contract.cpp)
- [Multi-app and SessionState](app/src/main/cpp/runtime_session/app_process_manager.h)
- [DEX interpreter](app/src/main/cpp/core/interpreter.cc)
- [Scene protocol](app/src/main/cpp/bridge/scene_protocol.h)
- [MCP tool catalog](app/src/main/java/com/nestvm/host/mcp/McpToolCatalog.java)
