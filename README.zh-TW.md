**README 語言：** [简体中文](README.md) · [English](README.en.md) · [日本語](README.ja.md) · **繁體中文**

# NestVM

**在 Android 應用程式裡執行 Android 應用程式。**

NestVM 是一個在一般 Android 應用程式處理程序內執行的 Guest APK 執行期。Guest APK
不需要修改，也不會交給宿主 ART 執行；NestVM 自行提供 DEX 解析與執行、物件與
GC、JNI、Guest Native、Android Framework 語意與 UI 場景橋接。

它不是跨架構模擬器：在 ARM64 宿主上，Guest Java 由 VM 執行，符合條件的
Guest Native 程式碼可直接在手機 CPU 上執行，其餘部分則以 A64 JIT 作為備援。

## 功能特色

- **執行未經修改的 APK**：透過應用程式內匯入，不依賴修改 APK、套件名稱特判、
  類別名稱特判或事先注入的專用補丁。
- **獨立執行期**：DEX 解析、類別載入、解譯執行、Java JIT、例外、物件模型、
  物件堆與 mark-sweep GC 皆由 NestVM 提供。
- **Guest Native 支援**：載入 ELF，提供 AArch64 執行、JNIEnv/JavaVM、
  pthread、TLS、signal 與常用 syscall；一般模組可直接執行，加固或於執行期
  產生程式碼的模組則退回至 A64 JIT。
- **Android Framework 語意**：Application、Provider、Activity 生命週期，
  以及 View 樹、資源、Canvas、字型、對話框等。
- **完整 UI 迴路**：Guest View 的 measure/layout/draw 透過 Scene 協定輸出，
  支援首幀全量與後續增量補丁；點擊、長按、文字、IME、捲動、Surface 與
  平台控制項事件回傳至 Guest。
- **系統能力橋接**：TCP/UDP/DNS/TLS、NetworkInterface、Connectivity、
  Wi-Fi 狀態、藍牙、感測器、通知、Toast、Popup 等。
- **多工**：多個 Guest App 可以保留工作階段並切換，宿主只有一個前景顯示槽。
- **自動化控制平面**：內建於裝置內的 MCP HTTP 服務，可用於安裝、啟動、輸入、
  UI 查詢、截圖與日誌讀取。

## 運作原理

```text
Guest APK
  -> Manifest / Resources / DEX / Native ELF 解析
  -> NestVM 執行期
       DEX 解譯執行 + Java JIT
       物件模型 / GC / 執行緒 / JNI
       Guest Native：直執行或 A64 JIT
  -> Android Framework 語意
  -> SceneFrame / ScenePatch
  -> 宿主 Canvas 與平台 View 代理
  <- 觸控 / 鍵盤 / IME / 控制項事件
```

- Guest Java 與 Guest Native 都執行於宿主應用程式處理程序內；宿主 ART 不執行
  Guest APK 的程式碼。
- Guest Native 會依據模組能力選擇執行方式：符合直執行條件的模組直接以 ARM64
  機器碼執行，涉及加固、自我修改或於執行期產生程式碼的模組則保留在 A64 JIT 路徑。
- Guest UI 不直接操作宿主介面；Guest 產生 Scene 場景，宿主負責顯示與輸入
  回注。網路、藍牙、感測器等能力由宿主平台橋接提供。
- 相容性透過通用 API 涵蓋與回歸測試持續補齊，不針對特定應用程式做特殊分支。

## 目前邊界

- 專案仍在持續開發中。目前的測試通過率代表階段性涵蓋，未涵蓋的 API、syscall、
  Native ABI 與 UI 行為都屬於相容性缺口，後續持續補齊。
- Guest App 不是獨立的 OS 處理程序；Guest PID、UID、父子處理程序與 PGID 主要屬於
  VM 的語意投影。本專案不是用於隔離不受信任應用程式的安全沙箱。
- 多個 Guest App 可以保留任務，但目前宿主只有一個前景顯示槽。
- 目標宿主為 Android 12（API 31）及以上的 ARM64 裝置。

## 快速開始

建置需要 Android SDK/NDK 與 JDK 17 或更高版本。

```bash
./gradlew :runtime-lib:assembleDebug
./gradlew :app:assembleDebug
```

`runtime-lib` 會產生 Guest 基礎 APK，`app` 在建置時會將其打包為宿主資源
`android-base.apk`。

安裝宿主：

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

使用流程：啟動 `NestVM Host`，點擊 `+` 選擇 APK，匯入後點擊應用程式圖示啟動。
Guest 啟動期間顯示 VM 進度日誌，首幀就緒後進入 Guest UI。

## 儲存庫結構

| 路徑 | 內容 |
| --- | --- |
| `app/` | Android 宿主、MCP、UI、平台橋接與 `libnestvm.so` |
| `runtime-lib/` | Guest Java/Android 基礎 API，建置為 `android-base.apk` |
| `target-app/` | 含 AndroidX、第三方函式庫與 Native fixture 的測試 APK |
| `tools/` | 建置、邊界檢查、裝置測試與診斷腳本 |
| `mcp.example.json` | MCP 用戶端設定範例 |

自動化呼叫設定請見 [`mcp.example.json`](mcp.example.json)。請勿將 MCP 服務連接埠
暴露於不受信任的網路；它具備安裝 APK、輸入、截圖與讀取日誌等裝置控制能力。
