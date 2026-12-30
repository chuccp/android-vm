**README 語言：** [简体中文](README.md) · [English](README.en.md) · [日本語](README.ja.md) · **繁體中文**

**直執行方案：** [简体中文](docs/direct-execution-plan.md) · [English](docs/direct-execution-plan.en.md) · [日本語](docs/direct-execution-plan.ja.md) · [繁體中文](docs/direct-execution-plan.zh-TW.md)

# nestVM

NestVM 是一個在 Android 應用程式處理程序內執行的 Guest APK 執行期。它不會將
Guest APK 交給宿主 ART 直接執行，而是自行提供 DEX 解譯執行、物件與 GC、JNI、
Guest Native、Android Framework 語意與 UI 場景橋接。

專案的最終相容目標是執行未經修改的 Android APK。不得依賴修改 APK、套件名稱特判、
類別名稱特判或提前注入應用程式專用補丁來取得執行能力；未涵蓋的 API、syscall、
Native ABI 與 UI 行為一律作為相容性缺口持續補齊。

```text
Guest APK
  -> DEX / Manifest / Resources 解析
  -> Application / Provider / Activity 生命週期
  -> DEX 執行與 Guest Native 執行
  -> SceneFrame / ScenePatch
  -> 宿主 Canvas 與平台 View 代理
  <- 觸控 / 鍵盤 / IME / 控制項事件
```

目前儲存庫是可運作的 VM 宿主、Guest 基礎執行期、目標測試 APK 與一組裝置驗收
工具的集合。實作邊界與擴充方式請見 [框架文件](docs/framework.md)。

## 目前能力

- APK 匯入、替換、解除安裝與應用程式目錄管理。
- Guest DEX 解析、類別載入、解譯執行、例外、物件模型、堆積與 mark-sweep GC。
- Application、Provider 與 launcher Activity 生命週期。
- Guest ELF 載入、AArch64 執行器、JNIEnv/JavaVM、pthread、TLS、signal 與常用
  syscall。
- 一個 Guest Java 執行緒對應一個宿主 OS 執行緒，支援阻塞式 native handoff、JNI
  attach 與 GC safepoint。
- Guest View 遍歷、measure/layout/draw、Scene 全量幀與增量 patch。
- 點擊、長按、文字、IME、捲動、抽屜、選擇器、Surface 與平台控制項回注。
- TCP/UDP/DNS/TLS、NetworkInterface、Connectivity 與 Wi-Fi 狀態投影。
- 宿主藍牙 adapter 與 bonded device 快照，以及真實感測器事件橋。
- 字型、Skia path、Toast、通知、Popup 等宿主能力橋。
- 裝置內 MCP HTTP 服務，用於安裝、啟動、輸入、UI 查詢、截圖與日誌讀取。
- `arm64-v8a` 與 `x86_64` 建置目標。

目前能力由已建模 API、相容性矩陣、fixture 與裝置回歸共同衡量。未通過項目屬於待
補齊的實作缺口，不會被視為專案範圍外的 APK 而排除。

## 架構概覽

```text
com.nestvm.host
  MainActivity / HostShell
  ApkCatalog
  SurfaceHost / SceneView
  宿主平台橋接
  MCP 控制平面
          |
          | NativeBridge + JNI
          v
libnestvm.so
  AppProcessManager / SessionState
    |
    +-- DEX 執行期
    |     DexFile / ClassLinker / Interpreter
    |     物件模型 / 堆積 / GC
    |     Guest OS 執行緒 / Looper
    |
    +-- Guest Native
    |     ELF / 位址空間 / A64 CPU
    |     JNIEnv / pthread / TLS / signal
    |     fd / vfs / io / event / net syscall
    |
    +-- Android Framework
          生命週期 / View / Resources
          LayoutInflater / Canvas / Dialog
          ViewSnapshot -> Scene 協定
```

宿主透過 `SCN1` Scene 協定取得 Guest UI。首幀為全量場景，後續通常為增量補丁；
宿主在 revision 不匹配時重新請求全量 snapshot。

## 儲存庫結構

| 路徑 | 內容 |
| --- | --- |
| `app/` | Android 宿主、MCP、UI、平台橋與 `libnestvm.so` 原始碼 |
| `runtime-lib/` | Guest Java/Android 基礎 API，建置為 `android-base.apk` |
| `target-app/` | 帶 AndroidX、第三方函式庫與 Native fixture 的目標測試 APK |
| `app/src/main/cpp/dex/` | DEX 檔案、指令與 MUTF-8 |
| `app/src/main/cpp/core/` | 物件、類別載入、解譯器、內建類別與 Framework 語意 |
| `app/src/main/cpp/nativevm/` | Guest ELF、A64 CPU、syscall、執行緒與 TLS |
| `app/src/main/cpp/vm_jni/` | Guest JNIEnv、JavaVM、handle 與反射 |
| `app/src/main/cpp/bridge/` | ViewSnapshot、輸入橋與 Scene 編解碼 |
| `app/src/main/cpp/runtime_session/` | App 處理程序、視窗、工作階段與展示狀態 |
| `tools/` | 建置、邊界檢查、裝置測試與診斷腳本 |
| `docs/framework.md` | 目前實作的詳細框架說明 |
| `docs/ui-architecture.md` | UI 最終架構規範、元件邊界與相容性驗收要求 |
| `docs/platform-capabilities.md` | 網路、藍牙、感測器、GPS 與系統能力規範 |
| `docs/runtime-implementation.md` | Guest 執行期實作文件：去協程化、OS 執行緒與目前已知缺口 |
| `docs/direct-execution-plan.md` | Guest Native 直執行現況與遷移方案（簡體中文；可切換 English / 日本語 / 繁體中文） |

頂層 `multi-app-a/`、`multi-app-b/` 目前沒有加入根
`settings.gradle.kts`，不屬於預設 Gradle 建置圖。

## 環境需求

- Android Studio 或可用的 Android Gradle Plugin 9.3.0 工具鏈。
- Android SDK Platform 35（宿主模組）與 SDK Platform 37（`target-app`）。
- Android NDK 與 CMake 3.22.1。
- JDK 17 或更高版本，具體下限以目前 Android Gradle Plugin 的要求為準。
- 執行裝置最低為 Android 12（API 31）。
- PowerShell 或 Bash，用於執行對應平台的工具腳本。

專案使用 Gradle 9.6.0，並啟用 Gradle 並行建置與快取。SDK 路徑由
`local.properties`、`ANDROID_SDK_ROOT` 或 `ANDROID_HOME` 提供。

## 建置

Windows PowerShell：

```powershell
.\gradlew.bat :runtime-lib:assembleDebug
.\gradlew.bat :app:assembleDebug
.\gradlew.bat :target-app:assembleDebug
```

Linux/macOS：

```bash
./gradlew :runtime-lib:assembleDebug
./gradlew :app:assembleDebug
./gradlew :target-app:assembleDebug
```

`runtime-lib` 會先產生 Guest 基礎 APK，`app` 再將它複製為宿主 asset
`android-base.apk`。建置或安裝 `:app` 時通常不需要另外安裝 `runtime-lib`。

安裝宿主：

```powershell
adb install -r .\app\build\outputs\apk\debug\app-debug.apk
```

預設應用程式 ID 為 `com.nestvm.host`，桌面名稱為 `NestVM Host`。

## 執行 Guest APK

1. 啟動 `NestVM Host`。
2. 點擊桌面上的 `+`，透過系統檔案選擇器匯入 APK。
3. 匯入完成後點擊應用程式圖示。
4. 啟動階段會顯示 VM 進度日誌；首幀就緒後切換到 Guest Scene。
5. 回到桌面會保留仍存活的 Guest 任務，再次點擊即可切回。

匯入的 APK 存放於宿主應用程式目錄 `files/apps/`。UI 匯入最終也透過裝置內 MCP 的
`/upload` 與 `install_app` 鏈路完成，避免繞過 VM 的應用程式目錄管理。

## MCP 自動化

宿主啟動後會在本機啟動 MCP HTTP 服務，預設監聽：

```text
http://0.0.0.0:18765/mcp
```

透過 USB 轉發到工作站：

```powershell
adb forward tcp:18765 tcp:18765
Invoke-RestMethod http://127.0.0.1:18765/health
```

Linux/macOS 對應命令：

```bash
adb forward tcp:18765 tcp:18765
curl http://127.0.0.1:18765/health
```

常見 MCP 工具：

| 工具 | 用途 |
| --- | --- |
| `device_status` | VM、顯示與目前工作階段狀態 |
| `list_apps` / `app_info` | 應用目錄與中繼資料 |
| `install_app` / `uninstall_app` | 安裝與解除安裝 |
| `launch_app` / `stop_app` | 啟動與停止 Guest 應用 |
| `input_tap` / `input_swipe` / `input_text` | 輸入自動化 |
| `dump_ui` / `find_ui` / `tap_ui` / `accessibility_action` | UI 樹查詢、操作與無障礙 action 回注 |
| `screenshot` / `read_logs` / `bug_report` | 截圖、日誌與診斷 |

範例用戶端設定請見 [`mcp.example.json`](mcp.example.json)：

```json
{
  "mcpServers": {
    "android-vm": {
      "url": "http://127.0.0.1:18765/mcp"
    }
  }
}
```

請勿將 `18765` 連接埠直接暴露到不受信任的網路。MCP 服務具備安裝 APK、傳送輸入、
讀取截圖與日誌等裝置控制能力。

## 測試

先確認相關 APK 已建置，再選擇測試範圍：

```powershell
# 列出可推送的 NativeVM 裝置測試套件
powershell -ExecutionPolicy Bypass -File .\tools\device_tests.ps1 -ListSuites

# 執行預設裝置套件
powershell -ExecutionPolicy Bypass -File .\tools\device_tests.ps1
```

常用腳本位於 `tools/`：

- `core_tests.sh`：解譯器與核心 VM 冒煙測試。
- `gc_tests.sh`、`gc_auto_tests.sh`：GC 回歸。
- `jni_full_tests.sh`、`jni_deep_tests.sh`：JNI ABI 與功能。
- `nativevm_tests.sh`：ELF、A64、執行緒、syscall 與 signal。
- `thread_wait_tests.sh`：OS 執行緒與等待原語回歸。
- `lifecycle_tests.sh`、`scene_protocol_tests.sh`：生命週期與 Scene 協定。
- `render_tests.sh` 保留為相容入口，轉呼叫 Scene host 驗收。
- `scene_runtime_tests.sh`：SCN1 v12 Java 編解碼、模型與 SceneStore 自我測試。
- `scene_runtime_tests.ps1`、`scene_accessibility_tests.ps1`、`scene_overscroll_test.ps1`、`scene_plugin_tests.ps1`、`scene_picker_tests.ps1`、`scene_performance_tests.ps1`、`scene_stability_tests.ps1`：Scene 裝置端執行狀態、無障礙、捲動權威、外掛定位、選擇器輸入、效能與工作階段穩定性驗收（需要 PowerShell）。
- `choreographer_tests.ps1`：Guest Choreographer 幀回呼、取消、延遲與 `View.postOnAnimation` 裝置驗收（需要 PowerShell）。
- `window_identity_tests.ps1`：Activity/Dialog 視窗身分、processId/windowId/contentKind 與視窗切換清理的裝置驗收（需要 PowerShell）。
- `scene_multiapp_tests.ps1`：多 App 切換後的 Scene 清空、Surface 外掛輸入與 AccessibilityNodeProvider action 回注驗收；會自動呼叫 `build_minimal_second_app.sh` 建置暫時性第二 App（需要 PowerShell、bash 與 Android SDK）。
- `mcp_http_tests.ps1`：MCP 安裝、啟動、UI 查詢與截圖鏈路。
- `architecture_boundaries.sh`：模組 include 邊界檢查，執行環境需要 `rg`。

部分腳本相依本機 C++ 編譯器、Android SDK/NDK、線上裝置或
`app/src/main/cpp/tests/out/` 中預先生成的 fixture。具體輸入請直接查看腳本
開頭。

## 目前邊界

- 專案目標是直接執行未經修改的 APK；目前測試通過率代表階段性涵蓋，未通過項目
  必須列入相容性缺口清單並補齊。
- Guest App 不是獨立的 OS 處理程序；PID、UID、父子處理程序與 PGID 主要屬於 VM
  語意投影。
- 多個 Guest App 可以保留任務，但宿主目前只有一個前景顯示槽；若要強化真正的並行
  推進，還需要繼續收緊處理程序綁定與共用狀態。
- 宿主最低 API 為 31，目標 API 為 35；`target-app` 的 API 26 設定不代表宿主
  支援範圍。
- 未建模的 API、syscall 或 Native 語意應明確失敗，不應靜默回退到宿主 ART/JVM。
- Scene、JNI、輸入與平台橋都有版本或長度限制，修改協定時需要同步 C++、Java
  與測試。

## 進一步閱讀

- [目前框架說明](docs/framework.md)
- [Guest Native 執行期](docs/native-runtime.md)
- [Guest 執行期實作文件（去協程化與已知缺口）](docs/runtime-implementation.md)
- [Guest Native 直執行現況與遷移方案](docs/direct-execution-plan.zh-TW.md)（[简体中文](docs/direct-execution-plan.md) · [English](docs/direct-execution-plan.en.md) · [日本語](docs/direct-execution-plan.ja.md)）
- [UI 架構規範（最終版）](docs/ui-architecture.md)
- [平台能力框架](docs/platform-capabilities.md)
- [Native 介面](app/src/main/java/com/nestvm/host/NativeBridge.java)
- [宿主入口](app/src/main/java/com/nestvm/host/ui/MainActivity.java)
- [VM 初始化與生命週期](app/src/main/cpp/contract/host_jni/runtime_contract.cpp)
- [多 App 與 SessionState](app/src/main/cpp/runtime_session/app_process_manager.h)
- [DEX 解譯器](app/src/main/cpp/core/interpreter.cc)
- [Scene 協定](app/src/main/cpp/bridge/scene_protocol.h)
- [MCP 工具目錄](app/src/main/java/com/nestvm/host/mcp/McpToolCatalog.java)
