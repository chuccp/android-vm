# Guest Native 直接実行：現状と移行計画

> 状態：一部実装済み。本文は最新のコード状態と残作業を記録する  
> 日付：2026-12-30  
> ベースライン：`528f7160`、`a5774175`、`ae7ede4f` および現在の作業ツリー  
> 範囲：AArch64 Guest ELF（Guest Native）の実行バックエンド  
> ホスト：AArch64（arm64）。他のホストは対象外  
> セキュリティ境界：信頼できない APK によるホスト破壊への防御は要求しない。強化モジュールは実行できることのみを要求する  
> 言語：[简体中文](direct-execution-plan.md) · [English](direct-execution-plan.en.md) · **日本語** · [繁體中文](direct-execution-plan.zh-TW.md)
>
> 関連ドキュメント：[Guest Native ランタイム](native-runtime.md)、
> [フレームワーク説明](framework.md)、[Guest ランタイム実装ドキュメント](runtime-implementation.md)

本稿でいう「直接実行」とは、Guest AArch64 `.so` のマシンコードを AArch64 ホスト
CPU 上で直接実行し、`A64Cpu` による解釈や A64 ブロック JIT 変換を経由しないことを
指す。DEX/Java の実行パス（新たに加わった Java JIT を含む）は本計画の移行範囲外
である。

## 0. 概要

- 最新のコードはもはや「直接実行の試作」にとどまらない。Android arm64 では
  モジュール単位の直接実行（`debug.nestvm.moduledirect`）とホット関数の自動直接
  実行（`debug.nestvm.autodirect`）がデフォルトで有効になっている。能力分析を
  通過した通常のモジュールはネイティブコードで直接実行され、条件を満たさない
  モジュールは A64 JIT のままとなる。
- 直接実行と JIT はすでに二者択一ではなく**混在実行**の関係にある：
  - JIT/JIT-only モジュールは直接実行関数を呼び出せる；
  - 直接実行コードは JIT に残るモジュールを呼び出せ、guest-call stub を介して
    入れ子の `A64Cpu` 実行へ入る；
  - 通常モジュール内部の関数呼び出しはネイティブの `bl`/新呼び出し規約を直接
    使用し、A64 JIT のブロックディスパッチを経由しない。
- **製品目標は変わらない**：通常の APK は可能な限り直接実行する。強化、
  自己書き換え、実行時コード生成、あるいは静的に網羅できないモジュールは JIT
  へフォールバックさせ、実行できさえすればよいとする。プロセス分離、独立 UID、
  自作またはカーネル seccomp によるセキュリティ層は行わず、悪意のある APK の
  防御のためにアーキテクチャを改変することもない。
- 残作業の重心はすでに「直接実行できるか」から「正確性/安定性」へ移っている：
  1. 直接実行コードで同期障害が発生した場合に、どう Guest fault/signal へ変換
     するか；
  2. GC STW、session suspend、キャンセルが、直接実行中の長いループにどう作用
     するか；
  3. C++ 例外、`setjmp`/`longjmp`、TLS 境界、混在時のアトミックセマンティクスの
     検証；
  4. モジュールのアンロード、fork、初期化、強化モジュールの識別などの
     ライフサイクル問題；
  5. パラメータで計測可能なモジュール単位の直接実行のリグレッション。

## 1. 範囲と境界

- Guest Native（ELF64 AArch64）の実行バックエンドのみを議論する。DEX
  インタプリタ、Java オブジェクト/GC、Android Framework のセマンティクスは
  対象外である。
- 現在のリポジトリには DEX レベルの Java JIT
  （[java_jit.cc](../app/src/main/cpp/core/java_jit.cc)、arm64 ではデフォルトで
  有効、しきい値は 200 回呼び出し、`debug.nestvm.javajit` で無効化可能）も存在
  する。これは Java メソッドのコードを生成するもので、本稿の Guest Native ELF
  直接実行とは別のパスであり、スレッド/GC の仕組みだけを共有する。
- セキュリティ分離は目標としない。直接実行された Guest Native はホストプロセスの
  アドレス空間にアクセスできる。APK によるメモリ破壊がホストや他の Guest に
  影響し得ることは、受け入れた製品リスクである（第 8 節参照）。
- 強化モジュールには直接実行を要求しない。実行時の復号、自己書き換え、実行時
  コード生成、`.eh_frame` の不在、確認できないインポート/システム命令などが
  検出された場合、モジュール全体を既存の JIT パスに残す。
- システムコールのインターセプトは引き続き必要だが、その目的は Android/Bionic
  のセマンティクス互換を保つことのみで、悪意のあるコードへの防御ではない。現在は
  Linux seccomp に依存しない。直接実行モジュール内の `svc` はモジュールスキャン
  段階で処理するか、そのモジュールを JIT にフォールバックさせる（2.2 参照）。

## 2. 最新のコードで実装済みの機能

### 2.1 スイッチとデフォルト値

| 機能 | エントリ | デフォルト値 |
| --- | --- | --- |
| モジュール単位の全体直接実行 | `TryEnableModuleDirect` | Android では `debug.nestvm.moduledirect` がデフォルトで有効 |
| ホット関数の自動直接実行 | `DirectGuestAutoOptimizer` | Android では `debug.nestvm.autodirect` がデフォルトで有効 |
| 明示的なモジュール/関数/アドレス/ページのエントリ | `EnableDirectNativeModule`、`EnableDirectGuestFunction`、`EnableDirectGuestAddress(es)`、`EnableDirectGuestPage` | 明示的な呼び出しが必要 |
| 一括エントリと呼び出しブリッジ | `EnableDirectGuestModule`、`EnsureDirectGuestCallStub`、`EnableDirectGuestCallImport` | 内部モジュールが使用 |
| デバッグ出力 | `debug.nestvm.autodirect.verbose` | 無効 |

Android では 2 つの自動スイッチがデフォルトで有効である。ホストのテスト環境では
デフォルトで無効であり、テストは明示的な API かプロパティ設定で有効化する。
モジュールの直接実行が失敗した場合は常に JIT へフォールバックし、フォールバック
可能な経路を残すべきである。

### 2.2 モジュール単位の直接実行の流れ

[direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc) が現在
行っていること：

1. モジュールのロードとリロケーション完了後、loader から
   `RegisterDirectGuestModule` が呼ばれる（デフォルトでは initializer の前。
   `NativeRuntime::Load` は遅延分析が必要なパスのために
   `defer_direct_registration` パラメータを提供する）。
2. モジュールのインポートを解析する：
   - section table がある場合は `.rela.plt`/`.dynsym` などから解析する；
   - section table が壊れているか存在しない場合は、`PT_DYNAMIC` の
     `DT_JMPREL`/`DT_SYMTAB`/`DT_STRTAB` に退避し、標準的な AArch64 PLT
     シーケンスをスキャンする；
   - ライブラリ名、パッケージ名、特定の強化シェルを想定した特例には依存しない。
3. `.eh_frame` を解析して FDE の関数範囲を得る。有効な `.eh_frame` がない
   モジュールはモジュール全体の直接実行を行わず、JIT のままとする。
4. 直接実行できないモジュールを除外する：
   - 実行可能セグメント自体が W+X を持つ；
   - セグメント範囲が不正である；
   - 実行時コード生成に依存する：`mmap`/`mprotect` をインポートし、かつ
     `__clear_cache`/`__aarch64_sync_cache_range` または `memfd_create` を持つ、
     あるいはモジュール自身がキャッシュ無効化の helper を定義している；
   - 処理できない命令が存在する（現在は `msr tpidr_el0`、`mrs tpidrro_el0`
     など）；
   - token/インポートの書き換えまたはページスナップショットが失敗した。
5. FDE 関数内の命令をスキャンする。現在、強化ライブラリのデッドコード内にある
   以下の命令をその場で無害化する：
   - `svc`、`smc` → `movn x0, #37`（`-ENOSYS` を返す）；
   - `hlt` → `nop`；
   FDE 関数範囲内の命令スロットのみを書き換え、データ/リテラルプールは
   スキャンしない。
6. 直接実行可能性のチェックを通過した後にのみ、モジュールの PLT/GOT を
   書き換える：
   - 純粋なメモリ/文字列インポートはホスト libc または compat stub を通る；
   - その他の bionic/libm/liblog/JNI/GL/pthread インポートは統一 compat
     bridge を経由する；
   - 宛先が Guest モジュール関数の PLT はネイティブ呼び出しを維持する；宛先が
     JIT-only モジュールの場合は guest-call stub に書き換え、直接実行コードを
     入れ子の JIT 実行へ入れる。
7. Guest データセグメント内で外部シンボルの token を指す値を、Guest 内の
   実行可能な stub に置き換える。JIT-only モジュールのコードを指す関数ポインタは
   guest-call stub に置き換える。
8. `EnableDirectGuestModule` によって、すべての純粋な実行可能ページを RX として
   スナップショットし、FDE 関数エントリと PLT stub を登録する。失敗した
   モジュールは既存の JIT パスを維持し、そのコードページを書き換えない。

補足：

- モジュールスキャンの後にも、モジュール全体のパスとは別のフォールバックとして、
  ホット関数の自動昇格パスを残す。
- JIT-only モジュールの記録は
  [module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc) の
  `NoteNonDirectGuestModule`/`NonDirectCodeRange` にあり、直接実行のエントリで
  Guest に渡す関数ポインタを書き換えるために使う。
- 直接実行のエントリは引き続きアドレス/ページ単位の細粒度な有効化 API を
  サポートする。これらの API は主にデバッグとテスト向けであり、デフォルトパスの
  能力全体を担う必要はなくなった。

### 2.3 呼び出し、JNI、シンボル

- **呼び出し ABI**：直接実行のエントリは引き続き `A64ThreadContext` を境界の
  基準とし、トランポリンがホストの callee-saved/FP 状態を保存し、Guest の
  レジスタ、SP、TP、FPCR/FPSR を切り替えて、復帰時にコンテキストへ書き戻す。
  JIT ディスパッチループは登録済みの直接実行 PC へ入る前にキャンセルを確認し、
  引数内で JIT-only モジュールを指す関数ポインタを書き換える。
- **JNIEnv/JavaVM 関数テーブル**：最新のコードは
  [native_jni_runtime.cc](../app/src/main/cpp/native_binding/native_jni_runtime.cc)
  の初期化時に、各スロットの token を Guest アドレス空間内の実行可能な stub に
  置き換える。これにより JIT と直接実行の双方が実際の関数ポインタで JNI を
  呼び出せる。JIT はホストブリッジのアドレスでインターセプトして互換
  ディスパッチへ入り、直接実行は stub を直接実行して同じブリッジへ入る。
- **外部シンボル**：`EnsureExternalGuestStubs` は token のために Guest 内の
  実行可能 stub を生成し、モジュールデータ内の既知の token は直接実行の
  有効化前に一括置換される。`DispatchDirectExternal` が外部関数ポインタ
  （`dlsym`/GL のプロシージャアドレスなど）を返した場合も、stub へ置き換える。
- **JIT-only との相互呼び出し**：`EnsureDirectGuestCallStub` は Guest の引数
  スタックを保存して `NestVmDirectGuestCallBridge` へ入るホスト stub を生成
  する。直接実行コードが JIT-only モジュールを呼ぶ場合や、JIT-only のコード
  ポインタが引数として渡される場合でも、Guest が実行不能なページへジャンプする
  必要はない。
- **`CallExportDirect` API**：引き続きデバッグ/テスト用の限定的な
  インターフェース（整数引数は最大 8 個）である。通常の Java→native、JNI、
  Guest 内部呼び出しはコンテキストのエントリを通り、このインターフェースに
  依存しない。
- **Guest TLS（網羅済みの基本パス）**：エントリのトランポリンは `TPIDR_EL0`
  を Guest TLS に切り替える。
  [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)
  は、直接実行関数が `TPIDR_EL0` を読み取って Guest TLS を得ること、復帰後に
  ホストの TP が復元されることを検証している。モジュールスキャンは依然として
  `TPIDR_EL0` への書き込み/`TPIDRRO_EL0` の読み取りを行う関数を拒否する。
  複雑な動的 TLS、TLSDESC、TLS destructor のパスには専用のリグレッションがまだ
  必要である。
- **RWX/実行時コード生成**：現在の作業ツリーは guest の `mprotect` による RWX
  要求について Guest のセマンティクス互換を維持する。ホストページは RX のみとして
  マップされ、`GuestAddressSpace` が guest の書き込み権限を記録し、Guest が
  書き込む間だけ一時的に RW に切り替えて書き込み後に RX へ戻す。このパスは
  JIT/実行時コード生成に使われ、実行時にコードを書き込む必要のある強化
  モジュールは引き続き JIT に残る。

### 2.4 強化モジュールと既知のフォールバック

現在の識別ルールは完全にモジュールの能力に基づき、APK/ライブラリ名による特例は
書かない。以下の場合、モジュール全体の直接実行は行わず、モジュールは既存の JIT
を引き続き使用する：

- 利用可能な `.eh_frame` がなく、信頼できる関数境界が得られない；
- 実行時コード生成の特徴を含む（実行可能 mmap + キャッシュフラッシュ/実行可能
  memfd）；
- ELF 自体に W+X セグメントまたは不正なセグメントがある；
- 現在直接実行できないシステムレジスタ命令を含む；
- インポート/token の書き換え、ページスナップショット、エントリ登録のいずれかが
  失敗した。

このルールの下では、強化 APK の通常の native モジュールも直接実行され得る。
その実行時の振る舞いが静的仮定を実際に破る場合にのみフォールバックする。現在、
実機の実行ログは実際の強化ライブラリをカバーしているが、モジュール単位の直接
実行専用のテストケースはまだない（第 4 節参照）。

## 3. 目標戦略

1. **通常モジュールを優先して直接実行**：能力分析を通過したモジュールは
   `kDirect` として扱い、内部の `bl`/関数ポインタ呼び出しはネイティブ実行し、
   JIT は外部のフォールバックだけを担う。
2. **強化/非対応モジュールは JIT を維持**：強化パッケージの直接実行は要求しない。
   JIT は長期にわたって維持する互換パスであり、削除せず、「将来直接実行するから」
   という理由で既存の強化フローを壊さない。
3. **フォールバック可能なスイッチを残す**：どのモジュールも直接実行の失敗または
   条件不成立時に JIT へ戻れる。パッケージ名/クラス名/APK hash による特例は
   新たに追加しない。
4. **セキュリティ分離は行わない**：多プロセス分割、独立 UID/namespace、seccomp
   セキュリティ層は行わず、syscall 処理は Android/Bionic の互換セマンティクスのみに
   資する。
5. **JIT を廃止するために JIT を廃止しない**：JIT は引き続き強化モジュール、
   実行時コード生成、非対応機能の実行バックエンドである。カバレッジ、安定性、
   性能のすべてが目標に達した後にのみ、ホット JIT の無効化やコード予算の縮小を
   評価する（第 5 節参照）。

## 4. 未完了の項目

以下は正確性リスクの高い順に並べる。

### 4.1 直接実行の障害と Guest シグナル

現在、[vm_signal.cc](../app/src/main/cpp/nativevm/vm_signal.cc) の Guest fault
パスは主に A64Cpu のエミュレーション実行に使われている。直接実行コードは
ホスト VA に直接アクセスするため、ページフォールト、NULL ポインタ、不正命令、
ゼロ除算はホストのシグナルハンドラへ渡る。既存のパスは、直接実行 PC の範囲内で
発生した同期障害を Guest シグナルに変換しない。

完了すべき項目：

- 統一されたホストシグナル調停：JIT ブロック、直接実行コード、ホスト/Android
  自身の障害を区別する；
- 直接実行障害のレジスタスナップショット、Guest fault の分類、Guest signal
  frame；
- Guest signal handler の配送と `sigreturn`/復元パス。成功時・失敗時のいずれも
  ホストプロセスを直接終了させてはならない；
- 直接実行セッションの異常終了パス。

### 4.2 GC、session suspend、キャンセル

直接実行のエントリは JIT のディスパッチ点でキャンセルをチェックする。直接実行
関数へ入った後は、長いループが A64 ブロック境界も `GuestSafepointPoll` も通過
しないため、GC STW、session suspend、キャンセルに応答できない。このリスクは
JNI 呼び出しの有無とは無関係である。

完了すべき項目：

- 直接実行フレームに native 状態を登録し、
  [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc) の
  `BeginGcStw`/`VmStackProvider`/`GuestSafepointPoll` の規約と整合させる；
- 直接実行の長いループのプリエンプション機構（シグナル、固定チェックポイント、
  モジュールの受け入れ制限）と、`fork`、モジュールのアンロード、セッション終了時
  の終了パス；
- 直接実行における session suspend/cancel の観測可能な動作を JIT と一致させる。

### 4.3 例外と非局所制御フロー

- C++ 例外、`setjmp`/`longjmp`、`pthread_exit`、`exit`/`abort` に対する専用
  プロトコルは現在の直接実行エントリにない。モジュールスキャンも、例外を送出
  し得る C++ モジュールを除外していない。
- 直接実行関数における Guest unwinder のスタックアンワインド、`jmp_buf`/復帰
  アドレスの保存、ホストブリッジの境界を明確にする必要がある。サポートを証明
  できないモジュールは先に JIT へフォールバックする。
- 直接実行コードが JIT-only モジュールを呼び出して例外で戻る組み合わせも
  カバーする。

### 4.4 TLS と実行時機能のカバレッジ

- `MRS TPIDR_EL0` の直接パスは検証済みである。`MSR TPIDR_EL0`、
  `MRS TPIDRRO_EL0` はモジュールスキャンで拒否される。
- PT_TLS モジュールの直接実行、動的 TLS モジュール、TLSDESC resolver、TLS
  destructor、pthread identity、スレッドごとの errno/stack guard の完全な
  組み合わせを検証する必要がある。
- 実行時に `mmap`/`mprotect` でコードを生成するモジュールが、誤ってモジュール
  全体の直接実行に入らないことを確認する必要がある。

### 4.5 アトミック、メモリモデル、モジュールの受け入れ

- 直接実行コードは実際のハードウェアアトミック/通常のメモリアクセスを使用する。
  JIT 側には依然としてソフトウェアのエクスクルーシブモニターと
  `GuestAddressSpace` の memory epoch がある。直接実行の書き込みは VM の書き込み
  パスを通らないため、同じ共有状態を混在実行すると `ldxr/stxr`、SMC、コード
  バージョンのセマンティクスを壊し得る。
- 現在のモジュール全体の受け入れはすべてのアトミック/SMC の組み合わせを区別して
  いない。モジュール/実行ドメインの受け入れと direct↔JIT の並行テストを確立する
  必要がある。証明できない場合はモジュールを JIT へフォールバックさせる。
- モジュールのアンロード、`fork`、`dlclose` とアクティブな直接実行フレームの
  間に、参照カウント/遅延解放のプロトコルがまだ欠けている。

### 4.6 初期化順序とテストの不足

- デフォルトパスは initializer の前に直接実行を登録する。`init_array` でコードを
  復号/書き換えるモジュールに対しては、十分に保守的な識別を行うか、
  `defer_direct_registration` で分析を遅延させる必要がある。現在このパラメータは
  存在するが、呼び出し側の接続とリグレッションはまだ確認が必要である。
- 既存の smoke は主に明示的な直接実行 API、JIT/直接実行の結果一致、呼び出し
  回数、`TPIDR_EL0` をカバーしている。**モジュール単位の自動直接実行には独立
  したホスト/デバイス向け Python smoke がない**ため、通常モジュールのヒット、
  強化モジュールのフォールバック、JNIEnv stub、データ token の書き換え、
  JIT-only との相互呼び出し、ページの無害化、RWX/JIT フォールバックなどを追加
  する必要がある。
- `NativeRuntime`/`A64Cpu` のログフィールドは現在、失敗原因の特定には十分だが、
  安定して集計可能な直接実行/フォールバックのカウンタがない。

## 5. 推奨される今後の順序

### P0：現状を固定しテストを補完する

- モジュール単位の直接実行 fixture を追加する：通常モジュールの自動直接実行、
  `.eh_frame` なし、実行時コード生成、W+X、システムレジスタ、token 書き換え
  失敗などの JIT フォールバック。
- JNIEnv/JavaVM の実行可能 stub、JIT-only モジュールとの相互呼び出し、データ
  セグメントの token 書き換え、JIT エントリから直接実行への呼び出しをカバー
  する。
- モジュール単位の直接実行統計をデバイスログ/リグレッションレポートに組み込む。
- 受け入れ条件は、デフォルトの振る舞いを変えず、既存のすべての smoke と実際の
  APK のリグレッションが通ることとする。

### P1：障害と Guest シグナル

- ホストシグナル調停と、直接実行の障害から Guest fault への変換を実装する。
- NULL ポインタ、不正命令、ページフォールト、ゼロ除算、シグナル handler の
  復帰、未処理の障害をカバーする。
- 受け入れ条件は、直接実行モードと JIT モードで Guest 障害の動作が一致し、
  通常の Guest 障害でホストプロセスが直接クラッシュしないこととする。

### P2：GC/safepoint/session のライフサイクル

- 直接実行フレームに native 状態、safepoint/一時停止/キャンセルのプロトコルを
  追加する。
- 長いループ、STW、session suspend、セッション破棄、fork、モジュールの
  アンロードをカバーする。
- 受け入れ条件は、直接実行の長いループによって STW がタイムアウトしたり、
  セッションが終了できなくなったり、アンロードでクラッシュしたりしないことと
  する。

### P3：例外、TLS、メモリモデル、強化モジュールの境界

- C++ 例外/`setjmp`/`longjmp` に対する直接実行のサポートまたは強制フォール
  バックのルールを明確にする。
- 動的 TLS、TLSDESC、TLS destructor のリグレッションを補完する。
- 直接実行と JIT のアトミックおよび memory epoch のセマンティクスを統一/分離
  する。
- 強化モジュールが `init_array` でのコード復号、実行時 RWX、SMC などの場面で
  どう分類されるかを検証し、保証できない場合は優先的に JIT へフォールバック
  する。

### P4：性能と JIT 維持方針

- Host 側の直接呼び出し、JIT ブロックディスパッチ、JIT-only との相互呼び出し、
  JNI パスのオーバーヘッドを比較する。
- ホット JIT の無効化や A64 JIT コード予算の調整の可否を評価する。JIT は
  引き続き強化/非対応モジュールのバックエンドとして維持しなければならない。
- 直接実行のカバレッジ、障害/GC/例外のリグレッション、実際の APK の性能/
  メモリデータがすべて目標に達した後にのみ、JIT コード予算や memfd パスの削除を
  議論する。

## 6. 検証

- 既存のテスト：
  - [nativevm_tests.sh](../tools/nativevm_tests.sh)：A64 解釈/JIT、ロード、TLS、
    SMC、シグナル、スレッド、nativevm smoke；
  - [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc)
    と
    [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)：
    明示的な直接実行、JIT/直接実行の差分、呼び出しオーバーヘッド、TLS
    `TPIDR_EL0`；
  - JNI スイート、Java JIT smoke、target-app/実際の APK のデバイス受け入れ。
- 新たに追加する必要がある検証の観点：
  - モジュール単位の自動直接実行とフォールバック理由；
  - 直接実行の障害/シグナル、GC STW、session suspend、キャンセル；
  - C++ 例外、`longjmp`、動的 TLS/TLSDESC；
  - direct↔JIT の相互呼び出し、関数ポインタの書き換え、データ token の
    書き換え；
  - 強化モジュール（FDE なし、コード復号、RWX、SMC）が JIT を通り、
    リグレッションがないこと；
  - fork、dlclose、アクティブフレームのアンロード。
- デバイスは少なくとも arm64 API 35 エミュレータ（shell/run-as ドメイン）と
  arm64 実機 1 台をカバーする。強化モジュールの実機動作は、実際の APK 上で
  fallback 理由を記録する必要がある。
- 性能は相対的なリグレッションのみを見る：起動、呼び出しが密なパス、フレーム
  間隔、Native Heap、memfd、JIT code、直接実行ページの RSS。コードページの
  匿名スナップショットはファイルページの共有を失うため、PSS を比較しなければ
  ならない。

## 7. スイッチ、フォールバック、観測

- `debug.nestvm.moduledirect=0` でモジュール全体の直接実行を無効化する；
- `debug.nestvm.autodirect=0` で自動直接実行オプティマイザ（ホット昇格および
  モジュール登録時の自動直接実行パス）を無効化する；
- `debug.nestvm.autodirect.verbose=1` でモジュールインポート/直接実行の詳細を
  出力する；
- 明示的な API（`EnableDirectNativeModule` など）は引き続き診断とテストに使用
  できる；
- JIT 自身は `debug.nestvm.jit*` スイッチを保持する。直接実行の失敗は最終的に
  必ず JIT へ戻り、フォールバック理由は観測可能でなければならない。

## 8. リスク（いずれも受け入れ済みまたはフォールバック可能）

| リスク | 影響 | 対応 |
| --- | --- | --- |
| Guest Native がホストのメモリ/コードを破壊 | ホストまたは他の Guest プロセスがクラッシュ | 受け入れ済み；セキュリティ分離は行わない；JIT フォールバックを保持 |
| 直接実行の同期障害が変換されない | ホストプロセスが SIGSEGV/SIGILL を受ける | P1 完了前はフォールバックできないモジュールの有効化を避ける；障害パスは後続で実装 |
| 長いループが safepoint に応答しない | GC/一時停止/キャンセルがタイムアウトする | P2 で native 状態とプリエンプションを実装 |
| C++ 例外/`longjmp` が境界を越える | スタック破壊、クラッシュ | 検証前は JIT へフォールバック |
| 直接実行と JIT のアトミック/コードバージョンの不一致 | 偶発的なデータ破損 | モジュール実行ドメインの受け入れと並行リグレッション |
| 強化モジュールが誤分類される | 起動失敗 | 能力識別；モジュール全体を JIT；パッケージ名の特例は書かない |
| モジュール単位の直接実行のテスト不足 | 失敗原因をデバイスログに頼る | P0 でリグレッションを補完 |
| JIT code が誤って削除される | 強化/非対応モジュールが実行できない | JIT は長期維持し、カバレッジと安定性が目標に達してから縮小を評価する |

## 9. 主要ファイル

- 直接実行の方針とスキャン：
  [direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc)、
  [direct_guest_auto.h](../app/src/main/cpp/nativevm/direct_guest_auto.h)
- ロード、インポート、stub、呼び出しブリッジ：
  [module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc)、
  [native_runtime.h](../app/src/main/cpp/nativevm/native_runtime.h)
- A64 CPU/JIT/エントリトランポリン：
  [a64_cpu.cc](../app/src/main/cpp/nativevm/a64_cpu.cc)、
  [a64_cpu.h](../app/src/main/cpp/nativevm/a64_cpu.h)、
  [a64_cpu_jit_run.cc](../app/src/main/cpp/nativevm/a64_cpu_jit_run.cc)
- スレッド/TLS/シグナル/GC：
  [vm_thread.cc](../app/src/main/cpp/nativevm/vm_thread.cc)、
  [vm_signal.cc](../app/src/main/cpp/nativevm/vm_signal.cc)、
  [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc)
- JNI テーブルと native バインディング：
  [native_jni_runtime.cc](../app/src/main/cpp/native_binding/native_jni_runtime.cc)、
  [native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc)
- 直接実行のリグレッション：
  [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc)、
  [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)

## 10. 結論

最新のコードは「通常モジュールの直接実行 + 強化/非対応モジュールの JIT」という
混在パスをデフォルト機能とし、モジュールスキャン、インポート/JNI stub、混在
呼び出し、データ token の書き換えを実装している。現在まだ完了とは言えない部分は
主に実行時の正確性であり、直接実行の障害/シグナル、GC/一時停止/キャンセル、
C++ の非局所制御フロー、TLS 境界、アトミックメモリモデル、ライフサイクルで
ある。これらが今後の P0–P4 で補う内容である。セキュリティ分離とプロセスモデルは
計画に含まれず、JIT は強化モジュールと互換性のフォールバックとして長期に維持
する。
