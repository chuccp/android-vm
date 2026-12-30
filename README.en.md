**README languages:** [简体中文](README.md) · **English** · [日本語](README.ja.md) · [繁體中文](README.zh-TW.md)

# NestVM

**Run Android apps inside an Android app.**

NestVM is a Guest APK runtime that runs inside an ordinary Android app process.
Guest APKs need no modification and are not handed to the host ART for
execution; NestVM provides its own DEX parsing and execution, object model and
GC, JNI, Guest Native, Android Framework semantics, and UI scene bridging.

It is not a cross-architecture emulator: on an ARM64 host, Guest Java runs in
the VM, eligible Guest Native code can run directly on the phone CPU, and the
rest falls back to the A64 JIT.

## Features

- **Run unmodified APKs**: imported in-app, without relying on APK
  modification, package-name special cases, class-name special cases, or
  pre-injected app-specific patches.
- **Self-contained runtime**: DEX parsing, class loading, interpreted
  execution, Java JIT, exceptions, the object model, the object heap, and
  mark-sweep GC are all provided by NestVM.
- **Guest Native support**: loads ELF and provides AArch64 execution,
  JNIEnv/JavaVM, pthread, TLS, signals, and common syscalls; ordinary modules
  run directly, while hardened modules or modules that generate code at
  runtime fall back to the A64 JIT.
- **Android Framework semantics**: Application, Provider, and Activity
  lifecycle; View tree, resources, Canvas, fonts, dialogs, and more.
- **Complete UI loop**: Guest View measure/layout/draw is emitted through the
  Scene protocol, with a full first frame and incremental patches afterward;
  taps, long press, text, IME, scrolling, Surface, and platform control events
  are routed back to the Guest.
- **System capability bridging**: TCP/UDP/DNS/TLS, NetworkInterface,
  Connectivity, Wi-Fi state, Bluetooth, sensors, notifications, Toast, Popup,
  and more.
- **Multitasking**: multiple Guest Apps can retain sessions and be switched,
  while the host has only one foreground display slot.
- **Automation control plane**: a built-in in-device MCP HTTP service for
  installation, launch, input, UI queries, screenshots, and log reading.

## How it works

```text
Guest APK
  -> Manifest / Resources / DEX / Native ELF parsing
  -> NestVM runtime
       DEX interpreter + Java JIT
       object model / GC / threads / JNI
       Guest Native: direct execution or A64 JIT
  -> Android Framework semantics
  -> SceneFrame / ScenePatch
  -> host Canvas and platform View proxy
  <- touch / keyboard / IME / control events
```

- Guest Java and Guest Native both run inside the host app process; the host
  ART does not execute Guest APK code.
- Guest Native picks its execution mode based on the module's capabilities:
  modules that meet the direct-execution requirements run directly as ARM64 machine code, while
  modules involving hardening, self-modification, or runtime-generated code
  stay on the A64 JIT path.
- Guest UI does not manipulate the host UI directly; the Guest generates a
  Scene, and the host handles display and feeds input back. Capabilities such
  as networking, Bluetooth, and sensors are provided by host platform bridges.
- Compatibility is closed through broad API coverage and regression tests,
  with no special branches for specific apps.

## Current boundaries

- The project is still under active development. The current test pass rate
  represents staged coverage; uncovered APIs, syscalls, Native ABI, and UI
  behaviors are compatibility gaps to be closed over time.
- Guest Apps are not independent OS processes; Guest PID, UID, parent/child
  processes, and PGID are mainly VM semantic projections. This project is not
  a security sandbox for isolating untrusted apps.
- Multiple Guest Apps can retain tasks, but the host currently has only one
  foreground display slot.
- The target host is an ARM64 device running Android 12 (API 31) or later.

## Quick start

Building requires the Android SDK/NDK and JDK 17 or later.

```bash
./gradlew :runtime-lib:assembleDebug
./gradlew :app:assembleDebug
```

`runtime-lib` produces the base Guest APK, and `app` packages it as the host
asset `android-base.apk` when built.

Install the host:

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

Usage flow: launch `NestVM Host`, tap `+` to select an APK, then tap the app
icon after import to start it. VM progress logs are shown while the Guest
starts, and the Guest UI appears once the first frame is ready.

## Repository structure

| Path | Contents |
| --- | --- |
| `app/` | Android host, MCP, UI, platform bridges, and `libnestvm.so` |
| `runtime-lib/` | Basic Guest Java/Android APIs, built as `android-base.apk` |
| `target-app/` | Test APK with AndroidX, third-party libraries, and Native fixtures |
| `tools/` | Build, boundary-check, device test, and diagnostic scripts |
| `mcp.example.json` | Example MCP client configuration |

See [`mcp.example.json`](mcp.example.json) for the automation configuration. Do
not expose the MCP service port to untrusted networks; it can install APKs,
send input, take screenshots, and read logs, among other device-control
capabilities.
