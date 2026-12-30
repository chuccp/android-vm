# Guest Native Direct Execution: Current State and Migration Plan

> Status: Partially implemented; this document records the latest code state and remaining work  
> Date: 2026-12-30  
> Baseline: `528f7160`, `a5774175`, `ae7ede4f`, and the current working tree  
> Scope: Execution backend for AArch64 Guest ELF (Guest Native)  
> Host: AArch64 (arm64); no other hosts  
> Security boundary: Preventing untrusted APKs from damaging the host is not required; hardened modules only need to run  
> Language: [简体中文](direct-execution-plan.md) · **English** · [日本語](direct-execution-plan.ja.md) · [繁體中文](direct-execution-plan.zh-TW.md)
>
> Related documents: [Guest Native Runtime](native-runtime.md),
> [Framework Overview](framework.md), [Guest Runtime Implementation Document](runtime-implementation.md)

In this document, "direct execution" means that the machine code of a Guest AArch64 `.so`
executes directly on the AArch64 host CPU, without interpretation by `A64Cpu` or A64 block
JIT translation. The DEX/Java execution path (including the newly added Java JIT) is outside
the scope of this migration plan.

## 0. Summary

- The latest code is no longer just a "direct execution pilot": on Android arm64,
  module-level direct execution (`debug.nestvm.moduledirect`) and automatic direct execution
  of hot functions (`debug.nestvm.autodirect`) are enabled by default. Ordinary modules that
  pass capability analysis execute directly as native code; modules that do not meet the
  conditions remain on A64 JIT.
- Direct execution and JIT now have a **hybrid execution** relationship rather than an
  either-or choice:
  - JIT/JIT-only modules can call direct-execution functions;
  - direct-execution code can call modules that remain on JIT, entering nested `A64Cpu`
    execution through a guest-call stub;
  - function calls within ordinary modules use native `bl`/the new calling convention
    directly, and no longer go through A64 JIT block dispatch.
- **The product goal is unchanged**: ordinary APKs should use direct execution wherever
  possible; hardened, self-modifying, runtime-code-generating, or statically uncoverable
  modules fall back to JIT, where being able to run is sufficient. There is no process
  isolation, separate UID, in-house or kernel seccomp security layer, and the architecture
  is not changed to defend against malicious APKs.
- The focus of the remaining work has shifted from "can it direct-execute" to
  correctness/stability:
  1. How synchronous faults in direct-execution code are converted into Guest fault/signal;
  2. How GC STW, session suspend, and cancellation affect long loops that are
     direct-executing;
  3. Verification of C++ exceptions, `setjmp`/`longjmp`, TLS boundaries, and mixed atomic
     semantics;
  4. Lifecycle issues such as module unloading, fork, initialization, and hardened-module
     detection;
  5. Module-level direct-execution regressions with measurable parameters.

## 1. Scope and Boundaries

- Only the execution backend for Guest Native (ELF64 AArch64) is discussed. The DEX
  interpreter, Java objects/GC, and Android Framework semantics are out of scope.
- The current repository also has a DEX-level Java JIT
  ([java_jit.cc](../app/src/main/cpp/core/java_jit.cc), enabled by default on arm64 with a
  threshold of 200 calls, and can be disabled with `debug.nestvm.javajit`). It generates Java
  method code; it is a separate path from the Guest Native ELF direct execution described
  here, and the two only share the threading/GC system.
- Security isolation is not a goal. Direct-executed Guest Native can access the host
  process's address space; memory corruption in an APK may affect the host or other Guests,
  which is an accepted product risk (see Section 8).
- Hardened modules are not required to direct-execute. When runtime decryption,
  self-modification, runtime code generation, absence of `.eh_frame`, or unverifiable
  imports/system instructions are detected, the whole module stays on the existing JIT path.
- System-call interception is still required, but its purpose is only to maintain
  Android/Bionic semantic compatibility, not to defend against malicious code. Linux seccomp
  is not currently relied upon; `svc` inside a direct-execution module is handled during
  module scanning, or the module falls back to JIT (see 2.2).

## 2. Capabilities Already Implemented in the Latest Code

### 2.1 Switches and Defaults

| Capability | Entry point | Default |
| --- | --- | --- |
| Module-level whole-module direct execution | `TryEnableModuleDirect` | Enabled by default via `debug.nestvm.moduledirect` on Android |
| Automatic direct execution of hot functions | `DirectGuestAutoOptimizer` | Enabled by default via `debug.nestvm.autodirect` on Android |
| Explicit module/function/address/page entry points | `EnableDirectNativeModule`, `EnableDirectGuestFunction`, `EnableDirectGuestAddress(es)`, `EnableDirectGuestPage` | Must be called explicitly |
| Batch entry points and call bridge | `EnableDirectGuestModule`, `EnsureDirectGuestCallStub`, `EnableDirectGuestCallImport` | Internal use |
| Debug output | `debug.nestvm.autodirect.verbose` | Off |

On Android, both automatic switches are on by default; they are off by default in the host
test environment, and tests enable them through explicit APIs or by setting properties. Any
module direct-execution failure should fall back to JIT, and a fallback path should be
retained.

### 2.2 Module-Level Direct Execution Flow

[direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc) currently does the
following:

1. After the module is loaded and relocated, `RegisterDirectGuestModule` is called by the
   loader (by default before the initializer; `NativeRuntime::Load` provides a
   `defer_direct_registration` parameter for paths that need deferred analysis).
2. Resolve module imports:
   - When a section table is present, resolve them from `.rela.plt`/`.dynsym`, etc.;
   - When the section table is corrupted or absent, fall back to `PT_DYNAMIC`'s
     `DT_JMPREL`/`DT_SYMTAB`/`DT_STRTAB` and scan standard AArch64 PLT sequences;
   - Does not depend on library names, package names, or special-casing of a specific
     hardening shell.
3. Parse `.eh_frame` to obtain FDE function ranges; modules without a valid `.eh_frame` do
   not get whole-module direct execution and continue on JIT.
4. Skip modules that cannot be direct-executed:
   - executable segments themselves have W+X;
   - segment ranges are invalid;
   - depend on runtime code generation: imports `mmap`/`mprotect` and has
     `__clear_cache`/`__aarch64_sync_cache_range` or `memfd_create`, or the module defines
     its own cache-invalidation helper;
   - contain unhandled instructions (currently, for example, `msr tpidr_el0`,
     `mrs tpidrro_el0`);
   - token/import rewriting or page snapshot fails.
5. Scan instructions within FDE functions. The following instructions in dead code of
   hardened libraries are currently sanitized in place:
   - `svc`, `smc` → `movn x0, #37` (returns `-ENOSYS`);
   - `hlt` → `nop`;
   Only instruction slots within FDE function ranges are rewritten; data/literal pools are
   not scanned.
6. Only after the direct-executability check passes are the module's PLT/GOT rewritten:
   - pure memory/string imports go through host libc or a compat stub;
   - the remaining bionic/libm/liblog/JNI/GL/pthread imports go through the unified compat
     bridge;
   - PLTs whose targets are Guest module functions keep native calls; when the target is a
     JIT-only module, they are rewritten to a guest-call stub, letting direct-execution code
     enter nested JIT execution.
7. Replace values in the Guest data segment that point to external symbol tokens with Guest
   executable stubs; function pointers that point to JIT-only module code are replaced with
   the guest-call stub.
8. Use `EnableDirectGuestModule` to snapshot all purely executable pages as RX and register
   FDE function entry points and PLT stubs; modules that fail keep the original JIT path, and
   their code pages are not rewritten.

Additional notes:

- After module scanning, the automatic hot-function promotion path is still retained as a
  fallback outside the whole-module path.
- JIT-only modules are recorded in `NoteNonDirectGuestModule`/`NonDirectCodeRange` in
  [module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc), so that function
  pointers passed to the Guest can be rewritten at the direct-execution entry.
- Direct-execution entry points also continue to support fine-grained per-address/per-page
  enabling APIs; these APIs are mainly used for debugging and testing and no longer need to
  carry all the capabilities of the default path.

### 2.3 Calls, JNI, and Symbols

- **Calling ABI**: The direct-execution entry still uses `A64ThreadContext` as the source of
  truth at the boundary; the trampoline saves host callee-saved/FP state, switches Guest
  registers, SP, TP, and FPCR/FPSR, and writes them back to the context on return. Before
  entering a registered direct-execution PC, the JIT dispatch loop checks for cancellation
  and rewrites function pointers in the arguments that point to JIT-only modules.
- **JNIEnv/JavaVM function tables**: At initialization, the latest code in
  [native_jni_runtime.cc](../app/src/main/cpp/native_binding/native_jni_runtime.cc) replaces
  the token in each slot with an executable stub in the Guest address space. This lets both
  JIT and direct execution call JNI through real function pointers; JIT intercepts at the
  host bridge address and enters compatibility dispatch, while direct execution executes the
  stub directly to enter the same bridge.
- **External symbols**: `EnsureExternalGuestStubs` generates a Guest executable stub for a
  token; known tokens in module data are replaced in bulk before direct execution is
  enabled. After `DispatchDirectExternal` returns an external function pointer (such as a
  `dlsym`/GL procedure address), it is also replaced with a stub.
- **JIT-only interop**: `EnsureDirectGuestCallStub` generates a host stub that saves the
  Guest argument stack and enters `NestVmDirectGuestCallBridge`; when direct-execution code
  calls a JIT-only module, or when a JIT-only code pointer is passed in through an argument,
  the Guest never needs to jump to a non-executable page.
- **`CallExportDirect` API**: Still a narrow interface for debugging/testing (up to 8 integer
  arguments); regular Java→native, JNI, and Guest-internal calls go through the context entry
  and do not depend on this interface.
- **Guest TLS (covered base path)**: The entry trampoline switches `TPIDR_EL0` to Guest TLS;
  [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)
  verifies that a direct-execution function reading `TPIDR_EL0` obtains Guest TLS and that
  the host TP is restored after return. Module scanning still rejects functions that write
  `TPIDR_EL0`/read `TPIDRRO_EL0`; complex dynamic TLS, TLSDESC, and TLS destructor paths
  still need dedicated regressions.
- **RWX/runtime-generated code**: The current working tree preserves Guest semantics
  compatibility for guest `mprotect` RWX requests: host pages are still mapped RX only,
  `GuestAddressSpace` records the guest write permission, and Guest writes temporarily
  switch to RW and restore RX once the write completes. This path serves JIT/runtime-generated
  code; hardened modules that need to write code at runtime remain on JIT.

### 2.4 Hardened Modules and Known Fallbacks

The current detection rules are based entirely on module capabilities and do not hard-code
special cases by APK/library name. In the following cases, whole-module direct execution is
not performed, and the module continues to use the existing JIT:

- no usable `.eh_frame`, so reliable function boundaries cannot be obtained;
- contains runtime code generation characteristics (executable mmap + cache
  flush/executable memfd);
- the ELF itself has W+X segments or invalid segments;
- contains system-register instructions that currently cannot be direct-executed;
- import/token rewriting, page snapshot, or entry registration fails.

Under these rules, ordinary native modules in a hardened APK may also be direct-executed;
they fall back only when their runtime behavior actually breaks the static assumptions.
Current device run logs already cover real hardened libraries, but there are still no
dedicated module-level direct-execution test cases (see Section 4).

## 3. Target Strategy

1. **Ordinary modules direct-execute first**: Modules that pass capability analysis are
   handled as `kDirect`; internal `bl`/function-pointer calls execute natively, and JIT
   serves only as an external fallback.
2. **Hardened/unsupported modules retain JIT**: Hardened packages are not required to
   direct-execute; JIT is a long-term compatibility path that is not removed, and the
   existing hardening flow must not be broken on the grounds of "direct-executing later".
3. **Keep fallback switches**: Any module can return to JIT when direct execution fails or
   conditions are not satisfied; no new special cases by package name/class name/APK hash are
   added.
4. **No security isolation**: No multi-process split, no independent UID/namespace, no
   seccomp security layer; syscall handling serves only Android/Bionic semantic
   compatibility.
5. **Do not eliminate JIT just to eliminate JIT**: JIT continues as the execution backend for
   hardened modules, runtime-generated code, and unsupported features; only after coverage,
   stability, and performance all meet the bar should shutting down the hot-function JIT or
   reducing the code budget be evaluated (see Section 5).

## 4. Remaining Work

The items below are ordered from highest to lowest correctness risk.

### 4.1 Direct-Execution Faults and Guest Signals

The current Guest fault path in
[vm_signal.cc](../app/src/main/cpp/nativevm/vm_signal.cc) mainly serves A64Cpu emulation;
direct-execution code accesses the host VA directly, so page faults, null pointers, illegal
instructions, and division by zero enter the host signal handler, and the existing path does
not convert synchronous faults within direct-execution PC ranges into Guest signals.

Work to be completed:

- unified host signal arbitration: distinguish JIT blocks, direct-execution code, and
  host/Android's own faults;
- register snapshots for direct-execution faults, Guest fault classification, and Guest
  signal frames;
- delivery of Guest signal handlers and the `sigreturn`/recovery path; neither success nor
  failure may directly kill the host process;
- abnormal termination paths for direct-execution sessions.

### 4.2 GC, Session Suspend, and Cancellation

Direct-execution entry checks cancellation at JIT dispatch points; after entering a
direct-execution function, long loops cross neither A64 block boundaries nor
`GuestSafepointPoll`, so they cannot respond to GC STW, session suspend, or cancellation.
This risk is independent of whether there are JNI calls.

Work to be completed:

- register native state for direct-execution frames, aligned with the
  `BeginGcStw`/`VmStackProvider`/`GuestSafepointPoll` conventions in
  [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc);
- a preemption mechanism for direct-execution long loops (signals, fixed checkpoints, or
  module admission restrictions), as well as exit paths on `fork`, module unloading, and
  session end;
- observable behavior of session suspend/cancel under direct execution must be consistent
  with JIT.

### 4.3 Exceptions and Non-local Control Flow

- C++ exceptions, `setjmp`/`longjmp`, `pthread_exit`, and `exit`/`abort` have no dedicated
  protocol at the current direct-execution entry; module scanning also does not exclude C++
  modules that may throw exceptions.
- Need to clarify stack unwinding by the Guest unwinder inside direct-execution functions,
  `jmp_buf`/return-address saving, and host bridge boundaries; modules whose support cannot
  be proven fall back to JIT first.
- The combination where direct-execution code calls a JIT-only module and then returns via
  an exception must also be covered.

### 4.4 TLS and Runtime Feature Coverage

- The direct path for `MRS TPIDR_EL0` has been verified; `MSR TPIDR_EL0` and
  `MRS TPIDRRO_EL0` are rejected by module scanning.
- Need to verify direct execution of PT_TLS modules, dynamic TLS modules, TLSDESC resolvers,
  TLS destructors, pthread identity, and per-thread errno/stack guard as a complete
  combination.
- Need to confirm that modules that generate code at runtime via `mmap`/`mprotect` do not
  mistakenly enter whole-module direct execution.

### 4.5 Atomics, Memory Model, and Module Admission

- Direct-execution code uses real hardware atomics/ordinary memory accesses; the JIT side
  still has the software exclusive monitor and `GuestAddressSpace`'s memory epoch.
  Direct-execution writes do not go through the VM write path; when execution of the same
  shared state is mixed, this may break `ldxr/stxr`, SMC, and code-version semantics.
- Current whole-module admission does not distinguish all atomic/SMC combinations;
  module/execution-domain admission and direct↔JIT concurrency tests need to be established;
  when support cannot be proven, the module falls back to JIT.
- A reference-counting/deferred-release protocol is still missing between module unloading,
  `fork`, `dlclose`, and active direct-execution frames.

### 4.6 Initialization Order and Test Gaps

- The default path registers direct execution before initializers; for modules that
  decrypt/rewrite code in `init_array`, sufficiently conservative detection or the use of
  `defer_direct_registration` for deferred analysis is needed. The parameter currently
  exists, but caller integration and regressions still need confirmation.
- Existing smoke tests mainly cover explicit direct-execution APIs, JIT/direct-execution
  result consistency, call counts, and `TPIDR_EL0`; **there is no independent host/device
  Python smoke test for module-level automatic direct execution**, and the following need to
  be added: ordinary module hits, hardened module fallback, JNIEnv stubs, data token
  rewriting, JIT-only interop, page sanitization, RWX/JIT fallback, etc.
- The `NativeRuntime`/`A64Cpu` log fields are currently sufficient to locate failure causes,
  but stable, aggregatable direct-execution/fallback counters are missing.

## 5. Suggested Follow-up Order

### P0: Freeze the Current State and Fill Test Gaps

- Add module-level direct-execution fixtures: ordinary modules automatically direct-execute;
  modules with no `.eh_frame`, runtime code generation, W+X, system registers, token
  rewriting failure, etc. fall back to JIT.
- Cover JNIEnv/JavaVM executable stubs, JIT-only module interop, data-segment token
  rewriting, and calls from the JIT entry to direct execution.
- Include module-level direct-execution statistics in device logs/regression reports.
- Acceptance: default behavior is unchanged, and all existing smoke tests and real APK
  regressions pass.

### P1: Faults and Guest Signals

- Implement host signal arbitration and conversion of direct-execution faults to Guest
  faults.
- Cover null pointers, illegal instructions, page faults, division by zero, signal handler
  return, and unhandled faults.
- Acceptance: Guest fault behavior is consistent under direct-execution mode and JIT mode,
  and the host process does not crash directly due to ordinary Guest faults.

### P2: GC/Safepoint/Session Lifecycle

- Add native state and safepoint/suspend/cancellation protocols to direct-execution frames.
- Cover long loops, STW, session suspend, session destruction, fork, and module unloading.
- Acceptance: direct-execution long loops do not cause STW timeouts, sessions that cannot
  exit, or unloading crashes.

### P3: Exceptions, TLS, Memory Model, and Hardening Boundaries

- Clarify direct-execution support or mandatory fallback rules for C++
  exceptions/`setjmp`/`longjmp`.
- Complete dynamic TLS, TLSDESC, and TLS destructor regressions.
- Unify/isolate the atomic and memory epoch semantics of direct execution and JIT.
- Verify the classification of hardened modules in scenarios such as `init_array` code
  decryption, runtime RWX, and SMC; when support cannot be guaranteed, prefer falling back
  to JIT.

### P4: Performance and JIT Retention Strategy

- Compare the overhead of direct calls on the host side, JIT block dispatch, JIT-only
  interop, and the JNI path.
- Evaluate whether to disable the hot-function JIT or adjust the A64 JIT code budget; JIT
  must still be retained as the backend for hardened/unsupported modules.
- Only after direct-execution coverage, fault/GC/exception regressions, and real APK
  performance/memory data all meet the bar should removing the JIT code budget or the memfd
  path be discussed.

## 6. Verification

- Existing tests:
  - [nativevm_tests.sh](../tools/nativevm_tests.sh): A64 interpreter/JIT, loading, TLS, SMC,
    signals, threads, and nativevm smoke;
  - [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc) and
    [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc):
    explicit direct execution, JIT/direct-execution differential testing, call overhead, and
    TLS `TPIDR_EL0`;
  - JNI suite, Java JIT smoke, and target-app/real APK device acceptance.
- Verification dimensions to be added:
  - module-level automatic direct execution and fallback reasons;
  - direct-execution faults/signals, GC STW, session suspend, and cancellation;
  - C++ exceptions, `longjmp`, and dynamic TLS/TLSDESC;
  - direct↔JIT interop, function pointer rewriting, and data token rewriting;
  - hardened modules (no FDE, code decryption, RWX, SMC) use JIT and do not regress;
  - fork, dlclose, and unloading with active frames.
- Devices must cover at least an arm64 API 35 emulator (shell/run-as domain) and one arm64
  physical device; hardened real-device behavior must have fallback reasons recorded on real
  APKs.
- Performance is judged only by relative regression: startup, call-intensive paths, frame
  interval, Native Heap, memfd, JIT code, and direct-execution page RSS; anonymous snapshots
  of code pages lose file-page sharing, so PSS must be compared.

## 7. Switches, Fallback, and Observability

- `debug.nestvm.moduledirect=0` disables whole-module direct execution;
- `debug.nestvm.autodirect=0` disables the automatic direct-execution optimizer (hot-function
  promotion and automatic direct-execution paths during module registration);
- `debug.nestvm.autodirect.verbose=1` outputs module import/direct-execution details;
- explicit APIs (`EnableDirectNativeModule`, etc.) remain available for diagnostics and
  testing;
- JIT retains its own `debug.nestvm.jit*` switches. Any direct-execution failure must
  ultimately return to JIT, and fallback reasons are observable.

## 8. Risks (All Accepted or Reversible)

| Risk | Impact | Handling |
| --- | --- | --- |
| Guest Native corrupts host memory/code | Host or other Guest processes crash | Accepted; no security isolation; retain JIT fallback |
| Direct-execution synchronous faults are not converted | Host process receives SIGSEGV/SIGILL | Avoid enabling modules that cannot fall back until P1 is complete; implement the fault path later |
| Long loops do not respond to safepoints | GC/suspend/cancel timeouts | Implement native state and preemption in P2 |
| C++ exceptions/`longjmp` crossing boundaries | Stack corruption, crash | Fall back to JIT until verified |
| Direct-execution and JIT atomic/code-version mismatch | Occasional data corruption | Module execution-domain admission and concurrency regressions |
| Hardened module misclassified | Startup failure | Capability detection; whole-module JIT; no package-name special cases |
| Module-level direct execution lacks tests | Failure causes rely on device logs | Add regressions in P0 |
| JIT code mistakenly removed | Hardened/unsupported modules cannot run | Retain JIT long-term; evaluate reduction only after coverage and stability meet the bar |

## 9. Key Files

- Direct-execution policy and scanning:
  [direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc),
  [direct_guest_auto.h](../app/src/main/cpp/nativevm/direct_guest_auto.h)
- Loading, imports, stubs, and call bridge:
  [module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc),
  [native_runtime.h](../app/src/main/cpp/nativevm/native_runtime.h)
- A64 CPU/JIT/entry trampoline:
  [a64_cpu.cc](../app/src/main/cpp/nativevm/a64_cpu.cc),
  [a64_cpu.h](../app/src/main/cpp/nativevm/a64_cpu.h),
  [a64_cpu_jit_run.cc](../app/src/main/cpp/nativevm/a64_cpu_jit_run.cc)
- Threads/TLS/signals/GC:
  [vm_thread.cc](../app/src/main/cpp/nativevm/vm_thread.cc),
  [vm_signal.cc](../app/src/main/cpp/nativevm/vm_signal.cc),
  [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc)
- JNI tables and native binding:
  [native_jni_runtime.cc](../app/src/main/cpp/native_binding/native_jni_runtime.cc),
  [native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc)
- Direct-execution regressions:
  [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc),
  [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)

## 10. Conclusion

The latest code has made the hybrid path of "ordinary modules direct-execute +
hardened/unsupported modules use JIT" a default capability, and has implemented module
scanning, import/JNI stubs, hybrid calls, and data token rewriting. The parts that cannot
yet be considered complete are mainly runtime correctness: direct-execution faults/signals,
GC/suspend/cancel, C++ non-local control flow, TLS boundaries, the atomic memory model, and
lifecycle; these are exactly what the follow-up P0–P4 work is to complete. Security
isolation and the process model are not in the plan; JIT continues to be retained long-term
as the hardening and compatibility fallback.
