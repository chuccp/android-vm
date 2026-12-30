# Guest Native 直執行：現況與遷移方案

> 狀態：部分實作；本文記錄最新程式碼狀態與剩餘工作  
> 日期：2026-12-30  
> 基準：`528f7160`、`a5774175`、`ae7ede4f` 及目前工作樹  
> 範圍：AArch64 Guest ELF（Guest Native）的執行後端  
> 宿主：AArch64（arm64）；不涉及其他宿主  
> 安全邊界：不要求防範不可信 APK 破壞宿主；加固模組只要求能執行  
> 語言：[简体中文](direct-execution-plan.md) · [English](direct-execution-plan.en.md) · [日本語](direct-execution-plan.ja.md) · **繁體中文**
>
> 相關文件：[Guest Native 執行期](native-runtime.md)、[框架說明](framework.md)、[Guest 執行期實作文件](runtime-implementation.md)

本文所說的「直執行」，是指 Guest AArch64 `.so` 的機器碼直接在 AArch64 宿主 CPU 上執行，不再經過 `A64Cpu` 的解譯或 A64 區塊 JIT 轉譯。DEX/Java 的執行路徑（包括新加入的 Java JIT）不在本方案的遷移範圍內。

## 0. 摘要

- 最新程式碼已經不只是「直執行試點」：Android arm64 上預設開啟模組級直執行（`debug.nestvm.moduledirect`）與熱點函式自動直執行（`debug.nestvm.autodirect`）。能通過能力分析的普通模組會直接以原生程式碼執行；不符合條件的模組維持 A64 JIT。
- 直執行與 JIT 已經是**混合執行**關係，而不是二選一：
  - JIT/JIT-only 模組可以呼叫直執行函式；
  - 直執行程式碼可以呼叫仍留在 JIT 的模組，經由 guest-call stub 進入巢狀的 `A64Cpu` 執行；
  - 普通模組內部的函式呼叫直接使用原生 `bl`／新呼叫約定，不再經過 A64 JIT 的區塊分派。
- **產品目標不變**：普通 APK 盡量直執行；加固、自修改、執行期產生程式碼或無法靜態涵蓋的模組回退 JIT，保證能執行即可。不做處理程序隔離、獨立 UID、自行研發或核心 seccomp 安全層，也不為防範惡意 APK 而改造架構。
- 剩餘工作的重心已經從「能不能直執行」轉向正確性／穩定性：
  1. 直執行程式碼發生同步故障時如何轉成 Guest 故障／訊號；
  2. GC STW、工作階段暫停、取消如何作用於正在直執行的長迴圈；
  3. C++ 例外、`setjmp`/`longjmp`、TLS 邊界和混合原子語意的驗證；
  4. 模組卸載、fork、初始化和加固識別等生命週期問題；
  5. 可量測參數的模組級直執行回歸。

## 1. 範圍與邊界

- 只討論 Guest Native（ELF64 AArch64）的執行後端。DEX 解譯器、Java 物件／GC、Android Framework 語意不在範圍內。
- 目前儲存庫另有 DEX 層級的 Java JIT（[java_jit.cc](../app/src/main/cpp/core/java_jit.cc)，預設在 arm64 上開啟，門檻為 200 次呼叫，`debug.nestvm.javajit` 可關閉）。它產生的是 Java 方法程式碼，與本文的 Guest Native ELF 直執行是兩條路徑，只共用執行緒／GC 體系。
- 安全隔離不列為目標。直執行後的 Guest Native 可以存取宿主處理程序的位址空間；APK 的記憶體破壞可能影響宿主或其他 Guest，這是已接受的產品風險（見第 8 節）。
- 加固模組不要求直執行。識別到執行期解密、自修改、執行期產生程式碼、無 `.eh_frame`、無法確認的匯入／系統指令等情況時，整個模組保留在現有 JIT 路徑。
- 系統呼叫攔截仍然需要，但目的只是維持 Android/Bionic 語意相容，不是為了防範惡意程式碼。目前不依賴 Linux seccomp；直執行模組內的 `svc` 由模組掃描階段處理或該模組回退 JIT（見 2.2）。

## 2. 最新程式碼已實作的能力

### 2.1 開關與預設值

| 能力 | 入口 | 預設值 |
| --- | --- | --- |
| 模組級整模組直執行 | `TryEnableModuleDirect` | Android 上 `debug.nestvm.moduledirect` 預設開啟 |
| 熱點函式自動直執行 | `DirectGuestAutoOptimizer` | Android 上 `debug.nestvm.autodirect` 預設開啟 |
| 顯式模組／函式／位址／頁面入口 | `EnableDirectNativeModule`、`EnableDirectGuestFunction`、`EnableDirectGuestAddress(es)`、`EnableDirectGuestPage` | 需顯式呼叫 |
| 批次入口與呼叫橋接 | `EnableDirectGuestModule`、`EnsureDirectGuestCallStub`、`EnableDirectGuestCallImport` | 內部模組使用 |
| 除錯輸出 | `debug.nestvm.autodirect.verbose` | 關閉 |

Android 上兩個自動開關預設都開啟；主機測試環境預設關閉，測試透過顯式 API 或設定屬性開啟。任何模組直執行失敗都應回退至 JIT，並保留可回退路徑。

### 2.2 模組級直執行的流程

[direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc) 目前做的事：

1. 模組載入並完成重定位後，`RegisterDirectGuestModule` 由載入器呼叫（預設在 initializer 之前；`NativeRuntime::Load` 提供 `defer_direct_registration` 參數，供需要延遲分析的路徑使用）。
2. 解析模組匯入：
   - 有區段表時從 `.rela.plt`/`.dynsym` 等解析；
   - 區段表被破壞或不存在時，退回到 `PT_DYNAMIC` 的 `DT_JMPREL`/`DT_SYMTAB`/`DT_STRTAB`，並掃描標準 AArch64 PLT 序列；
   - 不依賴函式庫名稱、套件名稱或特定加固殼的特判。
3. 解析 `.eh_frame` 得到 FDE 函式範圍；沒有有效 `.eh_frame` 的模組不做整模組直執行，繼續走 JIT。
4. 忽略無法直執行的模組：
   - 可執行區段自身帶 W+X；
   - 區段範圍非法；
   - 依賴執行期程式碼產生：匯入 `mmap`/`mprotect` 且具備 `__clear_cache`/`__aarch64_sync_cache_range` 或 `memfd_create`，或模組自行定義了快取失效輔助函式；
   - 存在無法處理的指令（目前如 `msr tpidr_el0`、`mrs tpidrro_el0`）；
   - token／匯入改寫或頁面快照失敗。
5. 掃描 FDE 函式內的指令。目前對加固函式庫中死程式碼裡的以下指令進行就地淨化：
   - `svc`、`smc` → `movn x0, #37`（傳回 `-ENOSYS`）；
   - `hlt` → `nop`；
   僅改寫 FDE 函式範圍內的指令槽，不掃描資料／常值池。
6. 只有在通過可直執行性檢查後，才改寫模組的 PLT/GOT：
   - 純記憶體／字串匯入走宿主 libc 或相容性 stub；
   - 其餘 bionic/libm/liblog/JNI/GL/pthread 匯入經由統一相容性橋接；
   - 目標為 Guest 模組函式的 PLT 保留原生呼叫；目標為 JIT-only 模組時改寫成 guest-call stub，讓直執行程式碼進入巢狀 JIT 執行。
7. 把 Guest 資料段中指向外部符號 token 的值替換為 Guest 可執行 stub；指向 JIT-only 模組程式碼的函式指標替換為 guest-call stub。
8. 透過 `EnableDirectGuestModule` 將所有純可執行頁面快照為 RX，並登記 FDE 函式入口與 PLT stub；失敗的模組維持原有 JIT 路徑，不改寫其程式碼頁面。

補充：

- 模組掃描之後仍然保留熱點函式自動提升路徑，作為整模組路徑之外的備援。
- JIT-only 模組的記錄在 [module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc) 的 `NoteNonDirectGuestModule`/`NonDirectCodeRange` 中，便於在直執行入口處改寫傳給 Guest 的函式指標。
- 直執行入口仍然支援依位址／頁面的細粒度啟用 API；這些 API 主要用於除錯和測試，不再需要承擔預設路徑的全部能力。

### 2.3 呼叫、JNI 和符號

- **呼叫 ABI**：直執行入口仍以 `A64ThreadContext` 作為邊界狀態的事實來源，呼叫跳板儲存宿主 callee-saved/FP 狀態，切換 Guest 暫存器、SP、TP、FPCR/FPSR，返回時寫回上下文。JIT 分派迴圈在進入已登記的直執行 PC 前會檢查取消，並改寫參數中指向 JIT-only 模組的函式指標。
- **JNIEnv/JavaVM 函式表**：最新程式碼在 [native_jni_runtime.cc](../app/src/main/cpp/native_binding/native_jni_runtime.cc) 初始化時，把各槽位 token 替換成 Guest 位址空間內的可執行 stub。如此一來，JIT 和直執行都能透過真實函式指標呼叫 JNI；JIT 在宿主橋接位址處攔截進入相容性分派，直執行則直接執行 stub 進入同一橋接。
- **外部符號**：`EnsureExternalGuestStubs` 為 token 產生 Guest 可執行 stub；模組資料中的已知 token 在啟用直執行前批次替換。`DispatchDirectExternal` 傳回外部函式指標（如 `dlsym`/GL 程序位址）後，也會替換成 stub。
- **JIT-only 互調**：`EnsureDirectGuestCallStub` 產生一個會儲存 Guest 參數堆疊並進入 `NestVmDirectGuestCallBridge` 的宿主 stub；直執行程式碼呼叫 JIT-only 模組，或 JIT-only 程式碼指標經參數傳入時，都不需要讓 Guest 跳至不可執行頁面。
- **`CallExportDirect` API**：仍是除錯／測試用的窄介面（最多 8 個整數參數）；一般 Java→native、JNI 和 Guest 內部呼叫走上下文入口，不依賴這個介面。
- **Guest TLS（已涵蓋的基礎路徑）**：入口呼叫跳板將 `TPIDR_EL0` 切換至 Guest TLS；[direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc) 驗證了直執行函式讀取 `TPIDR_EL0` 可取得 Guest TLS、返回後宿主 TP 會恢復。模組掃描仍拒絕會寫入 `TPIDR_EL0`／讀取 `TPIDRRO_EL0` 的函式，複雜的動態 TLS、TLSDESC 和 TLS destructor 路徑還需要專門的回歸測試。
- **RWX／執行期產生程式碼**：目前工作樹對 guest `mprotect` 的 RWX 請求維持 Guest 語意相容：宿主頁面仍只映射為 RX，`GuestAddressSpace` 記錄 guest 寫入權限，Guest 寫入時暫時切換為 RW，寫完後恢復為 RX。這條路徑服務於 JIT／執行期產生程式碼；需要執行期寫入程式碼的加固模組仍留在 JIT。

### 2.4 加固模組與已知回退

目前識別規則完全基於模組能力，不按 APK／函式庫名稱寫特例。下列情況不會做整模組直執行，模組繼續使用現有 JIT：

- 沒有可用 `.eh_frame`，無法得到可靠的函式邊界；
- 含執行期程式碼產生特徵（可執行 mmap + 快取刷新／可執行 memfd）；
- ELF 自身帶 W+X 區段或非法區段；
- 含目前無法直執行的系統暫存器指令；
- 匯入／token 改寫、頁面快照或入口登記失敗。

在這套規則下，加固 APK 的普通 native 模組也可能直執行；只有其執行期行為真正打破靜態假設時才回退。目前已有裝置執行日誌涵蓋真實加固函式庫，但還沒有專門的模組級直執行測試案例（見第 4 節）。

## 3. 目標策略

1. **普通模組優先直執行**：能通過能力分析的模組按 `kDirect` 處理，內部的 `bl`／函式指標呼叫以原生方式執行，JIT 只做外部備援。
2. **加固／不支援模組保留 JIT**：不要求加固 APK 直執行；JIT 是長期保留的相容路徑，不刪除，也不因「日後要直執行」而破壞現有加固流程。
3. **保留可回退開關**：任何模組在直執行失敗或不符合條件時都可以回到 JIT；不新增依套件名稱／類別名稱／APK hash 而定的特判。
4. **安全隔離不做**：不拆成多個處理程序、不做獨立 UID／namespace、不做 seccomp 安全層；syscall 處理只服務 Android/Bionic 相容語意。
5. **不為淘汰 JIT 而淘汰 JIT**：JIT 繼續作為加固模組、執行期產生程式碼和不支援特性的執行後端；只有覆蓋率、穩定性和效能都達標後，才評估關閉熱點 JIT 或縮減程式碼預算（見第 5 節）。

## 4. 尚未完成

以下按正確性風險由高到低排列。

### 4.1 直執行故障與 Guest 訊號

目前 [vm_signal.cc](../app/src/main/cpp/nativevm/vm_signal.cc) 的 Guest 故障路徑主要服務於 A64Cpu 模擬執行；直執行程式碼直接存取宿主 VA，缺頁、空指標、非法指令、除以零會進入宿主訊號處理常式，現有路徑沒有把直執行 PC 範圍內的同步故障轉換為 Guest 訊號。

需要完成：

- 統一的宿主訊號仲裁：區分 JIT 區塊、直執行程式碼、宿主／Android 自身故障；
- 直執行故障的暫存器快照、Guest 故障分類和 Guest 訊號框架；
- 將訊號交付給 Guest 訊號處理常式，以及 `sigreturn`／恢復路徑；成功／失敗均不能直接終止宿主處理程序；
- 直執行工作階段的異常終止路徑。

### 4.2 GC、工作階段暫停與取消

直執行入口在 JIT 分派點檢查取消；進入直執行函式後，長迴圈不經過 A64 區塊邊界，也不經過 `GuestSafepointPoll`，因此無法回應 GC STW、工作階段暫停或取消。這個風險與是否有 JNI 呼叫無關。

需要完成：

- 為直執行框架登記 native 狀態，並與 [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc) 的 `BeginGcStw`/`VmStackProvider`/`GuestSafepointPoll` 協定保持一致；
- 直執行長迴圈的搶佔機制（訊號、固定檢查點或模組准入限制），以及 `fork`、模組卸載、工作階段結束時的退出路徑；
- 工作階段暫停／取消在直執行中的可觀察行為與 JIT 一致。

### 4.3 例外與非局部控制流

- C++ 例外、`setjmp`/`longjmp`、`pthread_exit`、`exit`/`abort` 在目前直執行入口沒有專用協定；模組掃描也沒有排除可能拋出例外的 C++ 模組。
- 需要明確直執行函式中 Guest unwinder 的堆疊展開、`jmp_buf`/返回位址保存和宿主橋接邊界；無法證明支援的模組先回退 JIT。
- 直執行程式碼呼叫 JIT-only 模組再例外返回的組合也要涵蓋。

### 4.4 TLS 與執行期特性涵蓋

- 已驗證 `MRS TPIDR_EL0` 的直接路徑；`MSR TPIDR_EL0`、`MRS TPIDRRO_EL0` 被模組掃描拒絕。
- 需要驗證 PT_TLS 模組直接執行、動態 TLS 模組、TLSDESC resolver、TLS destructor、pthread identity、每執行緒 errno/stack guard 的完整組合。
- 需要確認執行期 `mmap`/`mprotect` 產生程式碼的模組不會誤入整模組直執行。

### 4.5 原子、記憶體模型與模組准入

- 直執行程式碼使用真實硬體原子／一般記憶體存取；JIT 端仍有軟體獨佔監視器與 `GuestAddressSpace` 的 memory epoch。直執行寫入不會經過 VM 寫入路徑，混合執行相同共享狀態時可能破壞 `ldxr/stxr`、SMC 和程式碼版本語意。
- 目前整模組准入沒有區分所有原子／SMC 組合，需要建立模組／執行域准入和 direct↔JIT 並行測試；無法證明時，模組回退 JIT。
- 模組卸載、`fork`、`dlclose` 和活躍直執行框架之間還缺引用計數／延遲釋放協定。

### 4.6 初始化順序與測試缺口

- 預設路徑在 initializer 前登記直執行；對會在 `init_array` 中解密／改寫程式碼的模組，需要有足夠保守的辨識或使用 `defer_direct_registration` 延後分析。目前該參數已存在，但呼叫端接入和回歸仍需確認。
- 現有 smoke 主要涵蓋顯式直執行 API、JIT／直執行結果一致、呼叫計數和 `TPIDR_EL0`；**模組級自動直執行沒有獨立的主機／裝置 Python smoke**，需要補充：普通模組命中、加固模組回退、JNIEnv stub、資料 token 改寫、JIT-only 互呼、頁面淨化、RWX／JIT 回退等。
- `NativeRuntime`/`A64Cpu` 的日誌欄位目前足以定位失敗原因，但缺少穩定、可彙總的直執行／回退計數器。

## 5. 建議的後續順序

### P0：固定現況並補齊測試

- 增加模組級直執行 fixture：普通模組自動直執行；無 `.eh_frame`、執行期程式碼產生、W+X、系統暫存器、token 改寫失敗等回退 JIT。
- 涵蓋 JNIEnv/JavaVM 可執行 stub、JIT-only 模組互呼、資料段 token 改寫、JIT 入口到直執行的呼叫。
- 把模組級直執行統計納入裝置日誌／回歸報告。
- 驗收不改變預設行為，所有現有 smoke 和真實 APK 回歸通過。

### P1：故障與 Guest 訊號

- 實作宿主訊號仲裁和直執行故障到 Guest 故障的轉換。
- 涵蓋空指標、非法指令、缺頁、除以零、訊號處理常式返回和未處理故障。
- 驗收直執行模式和 JIT 模式下的 Guest 故障行為一致，宿主處理程序不因一般 Guest 故障直接崩潰。

### P2：GC／安全點／工作階段生命週期

- 為直執行框架增加 native 狀態、安全點／暫停／取消協定。
- 涵蓋長迴圈、STW、工作階段暫停、工作階段銷毀、fork、模組卸載。
- 驗收不會因直執行長迴圈導致 STW 逾時、工作階段無法退出或卸載崩潰。

### P3：例外、TLS、記憶體模型與加固邊界

- 明確 C++ 例外／`setjmp`/`longjmp` 的直執行支援或強制回退規則。
- 補齊動態 TLS、TLSDESC 和 TLS destructor 回歸。
- 統一／隔離直執行與 JIT 的原子和 memory epoch 語意。
- 驗證加固模組在 `init_array` 程式碼解密、執行期 RWX、SMC 等情境下的分類；無法保證時優先回退 JIT。

### P4：效能與 JIT 保留策略

- 比較 Host 端直接呼叫、JIT 區塊分派、JIT-only 互呼和 JNI 路徑的開銷。
- 評估是否關閉熱點 JIT、調整 A64 JIT 程式碼預算；JIT 仍必須保留為加固／不支援模組的後端。
- 只有在直執行覆蓋率、故障／GC／例外回歸和真實 APK 效能／記憶體資料都達標後，才討論刪除 JIT 程式碼預算或 memfd 路徑。

## 6. 驗證

- 既有測試：
  - [nativevm_tests.sh](../tools/nativevm_tests.sh)：A64 解譯／JIT、載入、TLS、SMC、訊號、執行緒、nativevm smoke；
  - [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc) 和 [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)：顯式直執行、JIT／直執行差異比對、呼叫開銷、TLS `TPIDR_EL0`；
  - JNI 套件、Java JIT smoke 和 target-app／真實 APK 裝置驗收。
- 需要新增的驗證面向：
  - 模組級自動直執行和回退原因；
  - 直執行故障／訊號、GC STW、工作階段暫停、取消；
  - C++ 例外、`longjmp`、動態 TLS/TLSDESC；
  - direct↔JIT 互呼、函式指標改寫、資料 token 改寫；
  - 加固模組（無 FDE、程式碼解密、RWX、SMC）走 JIT 且不產生回歸；
  - fork、dlclose、活躍框架卸載。
- 裝置至少涵蓋 arm64 API 35 模擬器（shell/run-as 網域）和一臺 arm64 實體裝置；加固實機行為需在真實 APK 上記錄回退原因。
- 效能只看相對回歸：啟動、呼叫密集路徑、影格間隔、Native Heap、memfd、JIT code、直執行頁面 RSS；程式碼頁面的匿名快照會失去檔案頁面共享，必須比較 PSS。

## 7. 開關、回退與觀測

- `debug.nestvm.moduledirect=0` 關閉整模組直執行；
- `debug.nestvm.autodirect=0` 關閉自動直執行最佳化器（熱點提升及模組註冊時的自動直執行路徑）；
- `debug.nestvm.autodirect.verbose=1` 輸出模組匯入／直執行細節；
- 顯式 API（`EnableDirectNativeModule` 等）仍可供診斷與測試使用；
- JIT 自身保留 `debug.nestvm.jit*` 開關。任何直執行失敗最終都必須回到 JIT，且回退原因可觀察。

## 8. 風險（均已接受或可回退）

| 風險 | 影響 | 處理 |
| --- | --- | --- |
| Guest Native 破壞宿主記憶體／程式碼 | 宿主或其他 Guest 處理程序崩潰 | 已接受；不做安全隔離；保留 JIT 回退 |
| 直執行同步故障未轉換 | 宿主處理程序收到 SIGSEGV/SIGILL | P1 未完成前避免啟用無法回退的模組；後續實作故障路徑 |
| 長迴圈不回應安全點 | GC／暫停／取消逾時 | P2 實作 native 狀態與搶佔 |
| C++ 例外／`longjmp` 越界 | 堆疊損壞、崩潰 | 驗證前回退 JIT |
| 直執行與 JIT 原子／程式碼版本失配 | 偶發資料損壞 | 模組執行域准入與並行回歸 |
| 加固模組被誤分類 | 啟動失敗 | 能力辨識；整模組 JIT；不寫套件名稱特判 |
| 模組級直執行缺測試 | 失敗原因靠裝置日誌 | P0 補回歸 |
| JIT code 被錯誤刪除 | 加固／不支援模組無法執行 | JIT 長期保留，待覆蓋率與穩定性達標才評估縮減 |

## 9. 關鍵檔案

- 直執行策略與掃描：
  [direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc)、
  [direct_guest_auto.h](../app/src/main/cpp/nativevm/direct_guest_auto.h)
- 載入、匯入、stub、呼叫橋接：
  [module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc)、
  [native_runtime.h](../app/src/main/cpp/nativevm/native_runtime.h)
- A64 CPU/JIT/入口呼叫跳板：
  [a64_cpu.cc](../app/src/main/cpp/nativevm/a64_cpu.cc)、
  [a64_cpu.h](../app/src/main/cpp/nativevm/a64_cpu.h)、
  [a64_cpu_jit_run.cc](../app/src/main/cpp/nativevm/a64_cpu_jit_run.cc)
- 執行緒/TLS/訊號/GC：
  [vm_thread.cc](../app/src/main/cpp/nativevm/vm_thread.cc)、
  [vm_signal.cc](../app/src/main/cpp/nativevm/vm_signal.cc)、
  [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc)
- JNI 表與 native 繫結：
  [native_jni_runtime.cc](../app/src/main/cpp/native_binding/native_jni_runtime.cc)、
  [native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc)
- 直執行回歸：
  [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc)、
  [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)

## 10. 結論

最新程式碼已經把「普通模組直執行 + 加固／不支援模組 JIT」的混合路徑做成預設能力，並實作了模組掃描、匯入／JNI stub、混合呼叫和資料 token 改寫。目前不能算完成的部分主要是執行期正確性：直執行故障／訊號、GC／暫停／取消、C++ 非局部控制流、TLS 邊界、原子記憶體模型和生命週期；這些正是後續 P0–P4 要補齊的內容。安全隔離和處理程序模型不在計畫內；JIT 繼續作為加固與相容備援長期保留。
