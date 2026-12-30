**README の言語：** [简体中文](README.md) · [English](README.en.md) · **日本語** · [繁體中文](README.zh-TW.md)

# NestVM

**Android アプリの中で Android アプリを動かす。**

NestVM は、通常の Android アプリプロセス内で動作する Guest APK ランタイムです。
Guest APK は改変不要で、ホストの ART で実行されることもありません。NestVM が
DEX の解析と実行、オブジェクトと GC、JNI、Guest Native、Android Framework の
セマンティクス、UI シーンブリッジを独自に提供します。

これは異なるアーキテクチャ間のエミュレーターではありません。ARM64 ホストでは、
Guest Java は VM が実行し、条件を満たす Guest Native コードはスマートフォンの
CPU 上で直接実行できます。残りの部分は A64 JIT にフォールバックします。

## 機能

- **未改変の APK を実行**：アプリ内でインポートして実行でき、APK の改変、
  パッケージ名による特別扱い、クラス名による特別扱い、事前に注入された専用
  パッチには依存しません。
- **独立したランタイム**：DEX の解析、クラスローディング、解釈実行、Java JIT、
  例外、オブジェクトモデル、オブジェクトヒープ、mark-sweep GC をすべて
  NestVM が提供します。
- **Guest Native のサポート**：ELF をロードし、AArch64 の実行、JNIEnv/JavaVM、
  pthread、TLS、signal、よく使われる syscall を提供します。通常のモジュールは
  直接実行でき、保護されたモジュールや実行時にコードを生成するモジュールは
  A64 JIT にフォールバックします。
- **Android Framework のセマンティクス**：Application、Provider、Activity の
  ライフサイクル、View ツリー、リソース、Canvas、フォント、ダイアログなど。
- **完全な UI ループ**：Guest View の measure/layout/draw は Scene プロトコルを
  通じて出力され、初回フレームのフル出力と以降の増分パッチに対応します。
  タップ、長押し、テキスト、IME、スクロール、Surface、プラットフォームコントロールの
  イベントは Guest に戻されます。
- **システム機能のブリッジ**：TCP/UDP/DNS/TLS、NetworkInterface、Connectivity、
  Wi-Fi 状態、Bluetooth、センサー、通知、Toast、Popup など。
- **マルチタスク**：複数の Guest App がセッションを保持したまま切り替えられ、
  ホストのフォアグラウンド表示スロットは 1 つだけです。
- **自動化制御プレーン**：デバイス内蔵の MCP HTTP サービスにより、インストール、
  起動、入力、UI クエリ、スクリーンショット、ログの読み取りが可能です。

## 動作の仕組み

```text
Guest APK
  -> Manifest / Resources / DEX / Native ELF の解析
  -> NestVM ランタイム
       DEX 解釈実行 + Java JIT
       オブジェクトモデル / GC / スレッド / JNI
       Guest Native：直接実行または A64 JIT
  -> Android Framework のセマンティクス
  -> SceneFrame / ScenePatch
  -> ホスト Canvas とプラットフォーム View プロキシ
  <- タッチ / キーボード / IME / コントロールイベント
```

- Guest Java と Guest Native はどちらもホストアプリのプロセス内で動作します。
  ホストの ART は Guest APK のコードを実行しません。
- Guest Native はモジュールの能力に応じて実行方式を選びます。直接実行の条件を
  満たすモジュールは ARM64 マシンコードとして直接実行し、保護、自己書き換え、
  実行時のコード生成に関わるモジュールは A64 JIT パスに残します。
- Guest UI はホストの UI を直接操作しません。Guest が Scene を生成し、ホストが
  表示と入力のフィードバックを担当します。ネットワーク、Bluetooth、センサーなど
  の機能はホストのプラットフォームブリッジが提供します。
- 互換性は汎用 API のカバレッジと回帰テストを通じて継続的に補完し、特定の
  アプリ向けの特別な分岐は作りません。

## 現在の境界

- プロジェクトは現在も開発を続けています。現在のテスト通過率は段階的なカバレッジを
  表しており、未カバーの API、syscall、Native ABI、UI の挙動はすべて互換性ギャップ
  であり、今後も引き続き補完していきます。
- Guest App は独立した OS プロセスではありません。Guest PID、UID、親子プロセス、
  PGID は主に VM セマンティクスの投影です。本プロジェクトは、信頼できないアプリを
  隔離するためのセキュリティサンドボックスではありません。
- 複数の Guest App がタスクを保持できますが、現在のホストのフォアグラウンド表示
  スロットは 1 つだけです。
- ターゲットホストは Android 12（API 31）以降の ARM64 デバイスです。

## クイックスタート

ビルドには Android SDK/NDK と JDK 17 以降が必要です。

```bash
./gradlew :runtime-lib:assembleDebug
./gradlew :app:assembleDebug
```

`runtime-lib` が Guest 基本 APK を生成し、`app` のビルド時にそれをホストのアセット
`android-base.apk` としてパッケージします。

ホストのインストール：

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

使い方：`NestVM Host` を起動し、`+` をタップして APK を選択します。インポート後に
アプリアイコンをタップすると起動します。Guest の起動中は VM の進捗ログが表示され、
初回フレームの準備ができると Guest UI に移行します。

## リポジトリ構成

| パス | 内容 |
| --- | --- |
| `app/` | Android ホスト、MCP、UI、プラットフォームブリッジ、`libnestvm.so` |
| `runtime-lib/` | Guest Java/Android の基本 API。`android-base.apk` としてビルド |
| `target-app/` | AndroidX、サードパーティライブラリ、Native fixture を含むテスト APK |
| `tools/` | ビルド、境界チェック、デバイステスト、診断スクリプト |
| `mcp.example.json` | MCP クライアント設定の例 |

自動化で呼び出す際の設定は [`mcp.example.json`](mcp.example.json) を参照してください。
MCP サービスのポートを信頼できないネットワークに公開しないでください。APK の
インストール、入力、スクリーンショット、ログの読み取りなどのデバイス制御機能を
備えています。
