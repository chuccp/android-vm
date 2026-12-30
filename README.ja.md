**README の言語：** [简体中文](README.md) · [English](README.en.md) · **日本語** · [繁體中文](README.zh-TW.md)

**直接実行計画：** [简体中文](docs/direct-execution-plan.md) · [English](docs/direct-execution-plan.en.md) · [日本語](docs/direct-execution-plan.ja.md) · [繁體中文](docs/direct-execution-plan.zh-TW.md)

# nestVM

NestVM は Android アプリプロセス内で動作する Guest APK ランタイムです。Guest APK
をホストの ART に直接実行させるのではなく、DEX の解釈実行、オブジェクトと GC、JNI、
Guest Native、Android Framework のセマンティクス、UI シーンブリッジを独自に提供します。

プロジェクトの最終的な互換性目標は、未改変の Android APK を実行することです。APK の改変、
パッケージ名による特別扱い、クラス名による特別扱い、アプリ専用パッチの事前注入によって
実行能力を得ることに依存してはなりません。未カバーの API、syscall、Native ABI、UI 動作は、
一律に互換性ギャップとして扱い、継続的に補完していきます。

```text
Guest APK
  -> DEX / Manifest / Resources の解析
  -> Application / Provider / Activity のライフサイクル
  -> DEX 実行と Guest Native 実行
  -> SceneFrame / ScenePatch
  -> ホスト Canvas とプラットフォーム View プロキシ
  <- タッチ / キーボード / IME / コントロールイベント
```

現在のリポジトリは、実行可能な VM ホスト、Guest 基本ランタイム、ターゲットテスト APK、
一連のデバイス受け入れツールの集合です。実装の境界と拡張方法は
[フレームワークドキュメント](docs/framework.md) を参照してください。

## 現在の能力

- APK のインポート、置換、アンインストール、アプリディレクトリ管理。
- Guest DEX の解析、クラスローディング、インタープリター実行、例外、オブジェクトモデル、
  ヒープ、mark-sweep GC。
- Application、Provider、ランチャー Activity のライフサイクル。
- Guest ELF のロード、AArch64 実行エンジン、JNIEnv/JavaVM、pthread、TLS、signal、
  よく使われる syscall。
- 1 つの Guest Java スレッドが 1 つのホスト OS スレッドに対応し、ブロッキング native
  handoff、JNI attach、GC セーフポイントをサポートします。
- Guest View の走査、measure/layout/draw、Scene のフルフレームと増分パッチ。
- タップ、長押し、テキスト、IME、スクロール、ドロワー、ピッカー、Surface、
  プラットフォームコントロールのフィードバック。
- TCP/UDP/DNS/TLS、NetworkInterface、Connectivity、Wi-Fi 状態の投影。
- ホスト Bluetooth adapter と bonded device のスナップショット、および実際の
  センサーイベントブリッジ。
- フォント、Skia path、Toast、通知、Popup などのホスト機能ブリッジ。
- デバイス内 MCP HTTP サービス。インストール、起動、入力、UI クエリ、スクリーンショット、
  ログ読み取りに使用します。
- `arm64-v8a` と `x86_64` のビルドターゲット。

現在の能力は、モデル化済み API、互換性マトリクス、fixture、デバイス回帰テストによって
評価されます。未通過の項目は補完すべき実装ギャップに属し、プロジェクト範囲外の APK として
除外されるものではありません。

## アーキテクチャ概要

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
    +-- DEX ランタイム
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

ホストは `SCN1` Scene プロトコルを通じて Guest UI を取得します。初回フレームは
フルシーンで、以降は通常、増分パッチです。ホストは revision が一致しない場合、
フルスナップショットを再要求します。

## リポジトリ構成

| パス | 内容 |
| --- | --- |
| `app/` | Android ホスト、MCP、UI、プラットフォームブリッジ、`libnestvm.so` のソース |
| `runtime-lib/` | Guest Java/Android の基本 API。`android-base.apk` としてビルド |
| `target-app/` | AndroidX、サードパーティライブラリ、Native fixture を含むターゲットテスト APK |
| `app/src/main/cpp/dex/` | DEX ファイル、命令、MUTF-8 |
| `app/src/main/cpp/core/` | オブジェクト、クラスローディング、インタープリター、組み込みクラス、Framework セマンティクス |
| `app/src/main/cpp/nativevm/` | Guest ELF、A64 CPU、syscall、スレッド、TLS |
| `app/src/main/cpp/vm_jni/` | Guest JNIEnv、JavaVM、handle、リフレクション |
| `app/src/main/cpp/bridge/` | ViewSnapshot、入力ブリッジ、Scene のエンコード/デコード |
| `app/src/main/cpp/runtime_session/` | App プロセス、ウィンドウ、セッション、表示状態 |
| `tools/` | ビルド、境界チェック、デバイステスト、診断スクリプト |
| `docs/framework.md` | 現在の実装の詳細なフレームワーク説明 |
| `docs/ui-architecture.md` | UI の最終アーキテクチャ仕様、コンポーネント境界、互換性受け入れ要件 |
| `docs/platform-capabilities.md` | ネットワーク、Bluetooth、センサー、GPS、システム機能の仕様 |
| `docs/runtime-implementation.md` | Guest ランタイム実装ドキュメント：コルーチン除去、OS スレッド、現在の既知のギャップ |
| `docs/direct-execution-plan.md` | Guest Native 直接実行の現状と移行計画（簡体字中国語；English / 日本語 / 繁體中文 に切替可能） |

トップレベルの `multi-app-a/`、`multi-app-b/` は現在、ルートの `settings.gradle.kts` に
含まれておらず、デフォルトの Gradle ビルドグラフには属していません。

## 環境要件

- Android Studio または利用可能な Android Gradle Plugin 9.3.0 ツールチェーン。
- Android SDK Platform 35（ホストモジュール）と SDK Platform 37（`target-app`）。
- Android NDK と CMake 3.22.1。
- JDK 17 以上。具体的な下限は現在の Android Gradle Plugin の要件に従います。
- 実行デバイスの最低要件は Android 12（API 31）。
- 対応プラットフォームのツールスクリプトを実行するための PowerShell または Bash。

プロジェクトは Gradle 9.6.0 を使用し、Gradle の並列ビルドとキャッシュを有効にしています。
SDK のパスは `local.properties`、`ANDROID_SDK_ROOT`、または `ANDROID_HOME` から
提供されます。

## ビルド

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

`runtime-lib` は先に Guest 基本 APK を生成し、`app` はそれをホストの asset
`android-base.apk` としてコピーします。`:app` をビルドまたはインストールする際に、
`runtime-lib` を個別にインストールする必要は通常ありません。

ホストをインストール：

```powershell
adb install -r .\app\build\outputs\apk\debug\app-debug.apk
```

デフォルトのアプリケーション ID は `com.nestvm.host`、ランチャー上の表示名は
`NestVM Host` です。

## Guest APK の実行

1. `NestVM Host` を起動します。
2. ランチャーの `+` をタップし、システムのファイルピッカーから APK をインポートします。
3. インポート完了後、アプリアイコンをタップします。
4. 起動フェーズでは VM の進捗ログが表示されます。初回フレームの準備が完了すると
   Guest Scene に切り替わります。
5. ランチャーに戻っても、生存中の Guest タスクは保持され、再度タップすると
   切り替えられます。

インポートされた APK は、ホストのアプリディレクトリ `files/apps/` に保存されます。
UI からのインポートも最終的にはデバイス内 MCP の `/upload` と `install_app` を経由して
完了し、VM のアプリディレクトリ管理を迂回しないようになっています。

## MCP 自動化

ホストは起動後にローカルの MCP HTTP サービスを開始し、デフォルトでは次のアドレスを
待ち受けます：

```text
http://0.0.0.0:18765/mcp
```

USB 経由でワークステーションに転送：

```powershell
adb forward tcp:18765 tcp:18765
Invoke-RestMethod http://127.0.0.1:18765/health
```

Linux/macOS の対応コマンド：

```bash
adb forward tcp:18765 tcp:18765
curl http://127.0.0.1:18765/health
```

よく使う MCP ツール：

| ツール | 用途 |
| --- | --- |
| `device_status` | VM、ディスプレイ、現在のセッションの状態 |
| `list_apps` / `app_info` | アプリディレクトリとメタデータ |
| `install_app` / `uninstall_app` | インストールとアンインストール |
| `launch_app` / `stop_app` | Guest アプリの起動と停止 |
| `input_tap` / `input_swipe` / `input_text` | 入力自動化 |
| `dump_ui` / `find_ui` / `tap_ui` / `accessibility_action` | UI ツリーのクエリ、操作、アクセシビリティ action のフィードバック |
| `screenshot` / `read_logs` / `bug_report` | スクリーンショット、ログ、診断 |

クライアント設定例は [`mcp.example.json`](mcp.example.json) を参照してください：

```json
{
  "mcpServers": {
    "android-vm": {
      "url": "http://127.0.0.1:18765/mcp"
    }
  }
}
```

`18765` ポートを信頼できないネットワークに直接公開しないでください。MCP サービスは、
APK のインストール、入力の送信、スクリーンショットやログの読み取りなどのデバイス制御機能を
備えています。

## テスト

関連する APK がビルド済みであることを確認してから、テスト範囲を選択してください：

```powershell
# プッシュ可能な NativeVM デバイステストスイートを一覧表示
powershell -ExecutionPolicy Bypass -File .\tools\device_tests.ps1 -ListSuites

# デフォルトのデバイススイートを実行
powershell -ExecutionPolicy Bypass -File .\tools\device_tests.ps1
```

よく使うスクリプトは `tools/` にあります：

- `core_tests.sh`：インタープリターとコア VM のスモークテスト。
- `gc_tests.sh`、`gc_auto_tests.sh`：GC 回帰テスト。
- `jni_full_tests.sh`、`jni_deep_tests.sh`：JNI ABI と機能。
- `nativevm_tests.sh`：ELF、A64、スレッド、syscall、signal。
- `thread_wait_tests.sh`：OS スレッドと待機プリミティブの回帰テスト。
- `lifecycle_tests.sh`、`scene_protocol_tests.sh`：ライフサイクルと Scene プロトコル。
- `render_tests.sh` は互換エントリとして残されており、Scene host の受け入れテストへ
  委譲します。
- `scene_runtime_tests.sh`：SCN1 v12 の Java エンコード/デコード、モデル、SceneStore の
  セルフテスト。
- `scene_runtime_tests.ps1`、`scene_accessibility_tests.ps1`、`scene_overscroll_test.ps1`、`scene_plugin_tests.ps1`、`scene_picker_tests.ps1`、`scene_performance_tests.ps1`、`scene_stability_tests.ps1`：Scene のデバイス上での実行状態、アクセシビリティ、スクロール制御権、プラグインの位置決め、ピッカー入力、パフォーマンス、セッション安定性の受け入れテスト（PowerShell が必要）。
- `choreographer_tests.ps1`：Guest Choreographer のフレームコールバック、キャンセル、遅延、
  `View.postOnAnimation` のデバイス受け入れテスト（PowerShell が必要）。
- `window_identity_tests.ps1`：Activity/Dialog ウィンドウのアイデンティティ、processId/windowId/contentKind、
  ウィンドウ切替時のクリーンアップに関するデバイス受け入れテスト（PowerShell が必要）。
- `scene_multiapp_tests.ps1`：複数 App 切替後の Scene クリア、Surface プラグイン入力、
  AccessibilityNodeProvider action のフィードバックの受け入れテスト。
  `build_minimal_second_app.sh` を自動的に呼び出して一時的な第 2 の App をビルドします
  （PowerShell、bash、Android SDK が必要）。
- `mcp_http_tests.ps1`：MCP のインストール、起動、UI クエリ、スクリーンショットの経路。
- `architecture_boundaries.sh`：モジュールの include 境界チェック。実行環境には `rg` が必要です。

一部のスクリプトは、ローカルの C++ コンパイラー、Android SDK/NDK、接続済みのデバイス、
または `app/src/main/cpp/tests/out/` にある事前生成済み fixture に依存します。具体的な入力は、
各スクリプトの先頭を直接確認してください。

## 現在の境界

- プロジェクトの目標は、未改変の APK を直接実行することです。現在のテスト通過率は
  段階的なカバレッジを表すものであり、未通過の項目は必ず互換性ギャップ一覧に入れ、
  補完しなければなりません。
- Guest App は独立した OS プロセスではありません。PID、UID、親子プロセス、PGID は
  主に VM セマンティクスの投影に属します。
- 複数の Guest App がタスクを保持できますが、ホストには現在 1 つのフォアグラウンド表示
  スロットしかありません。真の並列実行を強化するには、プロセスバインディングと共有状態を
  引き続き厳しく締める必要があります。
- ホストの最低 API は 31、ターゲット API は 35 です。`target-app` の API 26 設定は、
  ホストのサポート範囲を表すものではありません。
- モデル化されていない API、syscall、Native セマンティクスは明示的に失敗すべきであり、
  ホストの ART/JVM に黙ってフォールバックしてはなりません。
- Scene、JNI、入力、プラットフォームブリッジにはバージョンや長さの制約があり、
  プロトコルを変更する際は C++、Java、テストを同期させる必要があります。

## 参考資料

- [現在のフレームワーク説明](docs/framework.md)
- [Guest Native ランタイム](docs/native-runtime.md)
- [Guest ランタイム実装ドキュメント（コルーチン除去と既知のギャップ）](docs/runtime-implementation.md)
- [Guest Native 直接実行の現状と移行計画](docs/direct-execution-plan.ja.md)（[简体中文](docs/direct-execution-plan.md) · [English](docs/direct-execution-plan.en.md) · [繁體中文](docs/direct-execution-plan.zh-TW.md)）
- [UI アーキテクチャ仕様（最終版）](docs/ui-architecture.md)
- [プラットフォーム機能フレームワーク](docs/platform-capabilities.md)
- [Native インターフェース](app/src/main/java/com/nestvm/host/NativeBridge.java)
- [ホストエントリーポイント](app/src/main/java/com/nestvm/host/ui/MainActivity.java)
- [VM の初期化とライフサイクル](app/src/main/cpp/contract/host_jni/runtime_contract.cpp)
- [複数 App と SessionState](app/src/main/cpp/runtime_session/app_process_manager.h)
- [DEX インタープリター](app/src/main/cpp/core/interpreter.cc)
- [Scene プロトコル](app/src/main/cpp/bridge/scene_protocol.h)
- [MCP ツールカタログ](app/src/main/java/com/nestvm/host/mcp/McpToolCatalog.java)
