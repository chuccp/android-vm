# APK 启动优化实施清单

> 状态：待实施
>
> 日期：2026-12-10
>
> 输入：[APK 启动性能优化与兼容能力补齐清单](apk-launch-optimization-and-capability-gaps.md)

## 1. 实施顺序

1. 启动阶段计时。
2. 关闭默认方法采样，移除热路径格式化。
3. `ZipArchive` 和 DEX 字节所有权。
4. UI 帧脏位和 full snapshot。
5. Native 阻塞等待帧，删除 200 ms 轮询。
6. 安装缓存和预验证 DEX。
7. 资源、字段、vtable、Heap 索引。
8. Guest Native JIT 和浮点返回。
9. SQLite、Theme、Reference、Split。

每项单独提交、单独开关、单独回归。

## 2. 启动阶段计时

新增：

```text
app/src/main/cpp/diagnostics/launch_trace.h/.cc
app/src/main/cpp/tests/core/launch_trace_smoke.cc
tools/launch_trace_tests.sh
tools/apk_launch_benchmark.sh
```

将 `launch_trace.cc` 加入 `dexvm_diagnostics`。

实现 `LaunchTrace::Begin/End/MarkFirstFrame/FormatSummary`，在 `RunApkLifecycleImpl` 记录：

```text
source.open
zip.index
manifest.parse
boot.open
boot.register
app.open
dex.verify
dex.parse
provider.create
activity.create
inflate
native.load
first.traversal
first.frame
```

`MainActivity.startGuestSession()` 用 `System.nanoTime()` 记录 click 起点；Native 首帧输出绝对 `CLOCK_MONOTONIC` 时间。Benchmark 统计 p50/p90、RSS/PSS、CPU、读取字节和 DEX/类数量。

验收：同设备同 APK 连续 5 次可比较；Release 计时回退不超过 3%。

## 3. 热路径快赢

### 3.1 方法采样

修改：

```text
app/src/main/cpp/core/interpreter.h/.cc
app/src/main/cpp/contract/host_jni/runtime_contract.cpp
app/src/main/cpp/diagnostics/device_exam/device_exam.cc
```

新增 `diagnostics/method_profiler.h/.cc`。

将 `method_profiler.cc` 加入 `dexvm_diagnostics`。

具体修改：

- 将 `method_profile_enabled` 和 `current_method` 放进 `VMState`，不要使用跨线程不可见的 thread-local 开关。
- API 改为 `SetGuestMethodProfile(VMState&, bool)` 和 `FormatCurrentGuestMethod(VMState&, string*)`。
- `MethodProfilerScope` 在 profile 构建时创建，覆盖整个会话；首帧后只关闭采样窗口，`ResumePendingActivities()` 仍可临时打开。
- 默认不创建采样线程；会话结束先关闭采样，再 join。
- Gradle 参数 `dexvmMethodProfile` 映射到 `DEXVM_METHOD_PROFILE_DEFAULT`。

### 3.2 延迟诊断字符串

在 `interpreter.cc` 的 `iget-object`、`sget-object` 路径中：

- 正常引用只调用 `CheckRef`。
- 仅在 `IsHeapStart` 失败时构造 declaring/name/descriptor/offset note。
- `CheckRef` 的失败语义不变。

验收：`tools/core_tests.sh` 和脏引用 smoke 通过；默认启动无采样线程、无 `DexVmProfile` 输出。

## 4. APK 映射与所有权

新增：

```text
app/src/main/cpp/model/byte_view.h
app/src/main/cpp/apk_resources/mapped_file.h/.cc
app/src/main/cpp/apk_resources/zip_archive.h/.cc
app/src/main/cpp/tests/core/zip_archive_smoke.cc
tools/zip_archive_tests.sh
```

将 `mapped_file.cc`、`zip_archive.cc` 加入 `dexvm_apk_resources`。

`ByteView` 放在 `model/`，持有 `shared_ptr<const void> owner_`、`data_` 和 `size_`。APK 与 DEX 都可使用，避免 `dex` 反向依赖 `apk_resources`。

`ZipArchive` 实现：

- `OpenCached(path, error)`，缓存身份用 `dev/inode/size/mtime_ns`。
- 支持 ZIP64 locator、64 位 count/offset/size。
- 中央目录只扫一次，建立 `name -> vector<entry index>`。
- 同名 entry 保持原始顺序。
- `StoredView` 返回 APK 映射子视图。
- `ReadView` 用有字节上限的 entry-index LRU 缓存 Deflate 结果；首次读取时解压，后续复用同一 `shared_ptr<vector<uint8_t>>`。
- 并发只发布完整 archive/entry 对象。

修改 `session.h/.cc`：

- `DexBlob.bytes` 改为 `ByteView`。
- `ParseApk` 接收 `ZipArchive`，`ParseManifest` 接收 `data/size`。
- `Session` 只前向声明 `ZipArchive`，持有 `shared_ptr<const ZipArchive>`。
- 删除 `RetiredBytes()`。

`Session::Open(path)` 先读取 4 字节 magic：

- `dex\n`：`MappedFile` 包装成单 DEX `ByteView`。
- ZIP：`ZipArchive::OpenCached` 后调用 `ParseApk`。
- 其他：明确报错。

`DexFile` 自己保存输入 `ByteView bytes_`，新增 `Open(ByteView)`、`OpenPreverified(ByteView)`；保留 raw-pointer `Open` 兼容测试，但调用方负责寿命。

`RunApkLifecycleImpl` 改为 `DexFile::Open(blob.bytes, &error)`。

资源、asset、manifest 和 Lookup API 全部改走 `ZipArchive`，不再每次扫描中央目录。

验收：Stored/Deflate、同名 entry、ZIP64、截断文件、并发打开、Session 先销毁后 DexFile 继续解析均通过；20 轮打开/关闭后保留字节不增长。

## 5. UI 帧脏位

修改：

```text
app/src/main/cpp/vm/runtime_state.h
app/src/main/cpp/core/framework_api/misc.h
app/src/main/cpp/core/framework_view.cc
app/src/main/cpp/core/framework_inflate.cc
app/src/main/cpp/core/framework_collections.cc
app/src/main/cpp/core/framework_dialog.cc
app/src/main/cpp/diagnostics/device_exam/device_exam.cc
```

新增 `FrameDirty`：

```text
kLayout
kDraw
kTree
kWindow
kFullSnapshot
```

提供 `RequestGuestFrame(state, flags)` 和 `TakeGuestFrameRequest(state)`。请求位：

新增 `tests/core/frame_state_smoke.cc` 和 `tools/frame_state_tests.sh`。

| 调用 | 请求 |
| --- | --- |
| `requestLayout` | layout |
| `invalidate` | draw |
| `addView/removeView/removeAll` | tree + layout + draw |
| 文本/图片/背景/滚动 | draw，必要时 layout |
| adapter 变化 | tree + layout + draw |
| Popup/Dialog | tree + layout + draw |
| resize/rotation/Insets | window + layout + draw |
| App 切换/reset_ui/Activity resume | full + layout + draw |

`NativeRequestAppProcessSnapshot` 只在线程安全地设置 `SessionState.reset_ui_requested` 并唤醒等待；Guest 循环消费该标志后调用 `RequestGuestFrame(s, full | layout | draw)`。不要让 Host 线程直接修改 `VMState`。

`device_exam.cc` 主循环：

1. `TakeGuestFrameRequest`。
2. Debug 模式在“无请求等待”之前执行 probe，发现漏脏位。
3. 无请求时用 `GuestSched()->wait` 等 frame generation、输入或 16 ms 截止时间。
4. 有 full 请求时重置 UI mirror 并清空 `last_snap`。
5. 执行一次 `PerformTraversals`、global layout、predraw。
6. 构树一次。
7. full 请求直接导出 full；否则 `DiffSnapshots` 后导出 patch。

`reset_ui`、resize、Activity resume 分支只更新状态和请求，不再提前构树或重复 traversal。

首期保留 combined traversal：`invalidate` 仍要执行 `PerformTraversals`，否则自定义 `onDraw` 不会重新生成。

验收：静止 1 秒无 `BuildSnapshotFromGuest`；同帧 layout+draw 只导出一次；动态 View、adapter、Popup、resize、App 切换和 resume 都正确出帧。

## 6. Native 等待帧

修改：

```text
app/src/main/cpp/runtime_session/session_state.h
app/src/main/cpp/contract/host_jni/runtime_contract.cpp
app/src/main/java/com/dexvm/host/NativeBridge.java
app/src/main/java/com/dexvm/host/runtime/GuestSessionPump.java
app/src/main/java/com/dexvm/host/ui/MainActivity.java
```

`SessionState` 增加：

```cpp
std::condition_variable frame_cv;
uint64_t cancelled_frame_wait_generation = 0;
```

新增：

```java
nativeAwaitAppProcessFrames(int id, long generation, long timeoutMs)
nativeAwaitSessionFrames(long generation, long timeoutMs)
nativeWakeAppProcessFrameWait(int id, long generation)
nativeWakeSessionFrameWait(long generation)
```

Native 等待谓词：

```text
stop_requested
or frames 非空
or cancelled_frame_wait_generation >= consumer_generation
```

`NativeStopAppProcess`、切 active process、清 frames 和会话结束时，锁内置 stop 或提升 cancel generation，再 `notify_all()`。

Java `GuestSessionPump`：

- 使用单个固定 `frameWorker`，不每 200 ms post 主线程。
- `start` 停止旧 wait、递增 generation、提交新 worker。
- `stop` 取旧 generation、递增 generation、调用对应 native wake。
- worker 仅在自身 generation 仍有效时循环。
- 收到帧后 `handler.post(onFrames)`。
- `MainActivity.onDestroy()` 调用 `sessionPump.close()`，执行 stop 和 `shutdownNow`。

验收：无帧时不产生定时 Java 轮询；stop/切 App 时旧 worker 退出；wake 早于 await 不会多等完整超时。

## 7. 安装缓存与预验证 DEX

新增：

```text
apk_resources/package_image.h/.cc
apk_resources/install_cache.h/.cc
runtime_session/boot_image.h/.cc
```

将 `package_image.cc`、`install_cache.cc`、`boot_image.cc` 加入对应 target；`dexvm_runtime_session` 在 `dexvm_dex` 和 `dexvm_apk_resources` 定义后链接两者。

缓存布局：

```text
cache/<key>/
  manifest.bin
  dex/classes.dex
  dex/classes2.dex
  native/arm64-v8a/libfoo.so
```

Key 包含：base/split digest、runtime.dex digest、ABI、SDK/config、cache schema、DEX verifier version。

写入顺序：temp dir → artifacts → 文件 fsync → `manifest.bin` fsync → atomic rename → parent dir fsync。`manifest.bin` 使用固定 magic、schema、record count 和长度前缀，不引入 JSON 依赖。

源 APK 首次导入时计算 SHA-256 并写 `source-seal.bin`；后续先比较 `dev/inode/size/mtime_ns`，变化才重算。

`DexFile::OpenPreverified`：

- 只执行 header、table offset/size、映射范围检查和 `ParseTables`。
- 安装期执行完整 `VerifyDexFile`。
- `-PdexvmFullDexVerify=true` 时热启动也执行完整验证。
- 只能用于 cache key 与 manifest 一致的 sealed artifact。

`BootImage::Load` 只加载一次 runtime.dex：

- 共享 runtime.dex `ByteView` 和不可变 `DexMetadata`。
- 每个 App 调用 `CreateDexView` 创建独立 `DexFile` mutable cache。
- 每个 App 仍有独立 ClassLinker、VClass、static_storage、VMState。
- 初版仍执行内建注册，只复用 DEX 映射和元数据。

验收：冷缓存生成产物，热启动不再全量校验；key 任一字段变化均 miss；损坏缓存自动回退重建；两个 App 静态状态隔离。

## 8. 资源与运行时索引

### 8.1 AXML/Asset

修改 `session.h/.cc`、`core/framework_inflate.cc`：

- 新增 `ParseResourceXmlCached(apk_path, res_id, error)`。
- 缓存 key 使用“按当前 config 解析后的 entry path + 文件身份”，不能只用 `res_id`。
- 锁内不执行 inflate/parse；只发布完整 `shared_ptr<const vector<XmlResEvent>>`。
- 新增 `ReadAssetView`；Stored asset 返回映射视图，Deflate asset 使用有上限的 LRU。
- 旧 `ReadAssetFile(vector*)` 保留为复制兼容包装。

### 8.2 字段索引

修改 `core/vm_types.h`、`core/class_linker.cc`、`model/object_access.h`：

- `VClass` 保存惰性字段索引和已建索引时的 `fields.size()`。
- 每次查找先比较 count，不一致则重建。
- 保留“当前类优先，再父类”的顺序。
- `ResolveField` 使用 `name + ":" + type_descriptor` 索引。
- 同名重复声明仍取首次声明项，与当前线性查找一致。

### 8.3 vtable

- `VMethod` 增加 `vtable_index`，无效值 `0xFFFFFFFF`。
- `LinkClass` 在复制父 vtable、覆盖同签名方法、追加新方法时写入索引。
- `invoke-virtual` 直接读 `receiver->klass->vtable[vtable_index]`。
- `invoke-interface` 使用每类 `unordered_map<interface method, impl>`。
- 方法表变化时递增 generation 并清空接口 cache。

### 8.4 Heap 起点

- `Heap::Region` 增加每 16 字节一 bit 的 `start_bitmap`。
- `AllocRaw` 和 free-list 复用时置位；`Sweep` 回收时清位。
- `IsHeapStart` 先检查 region、`offset % 16 == 0`、word 范围，再读 bit。
- 暂不删除 `allocations_`；先用 profile 证明 bitmap 能替代其身份/GC用途。

### 8.5 帧 arena

暂不实施。先统计超过 31 vreg 的大帧比例、堆分配次数和清零耗时；只有 profile 证明收益后再做 per-`GuestTask` arena。

验收：二次 inflate 只 parse 一次；字段/vtable/反射行为与原实现一致；Heap interior/free/reclaimed 负向测试通过。

## 9. Guest Native

修改：

```text
nativevm/a64_cpu.h/.cc
nativevm/a64_cpu_jit.cc
nativevm/guest_thread.h/.cc
nativevm/thread_attributes.cc
nativevm/thread_cancel.cc
nativevm/thread_mutex.cc
nativevm/thread_condition.cc
nativevm/thread_rwlock.cc
nativevm/thread_barrier.cc
nativevm/native_runtime.h/.cc
nativevm/module_loader.cc
nativevm/process_fs.cc
nativevm/library_paths.h
nativevm/external_call_system.cc
nativevm/external_call_memory_io.cc
nativevm/external_call_pthread.cc
nativevm/external_call_platform.cc
nativevm/external_call_time.cc
nativevm/external_call_io.cc
nativevm/external_call_process.cc
native_binding/native_manager.cc
core/interpreter_diagnostics.cc
```

JIT：

- 固定 512 块改为 `max_blocks + code_byte_budget`。
- FIFO 改 LRU；命中移到 tail，淘汰 head。
- 统计 compile/hit/miss/evict/epoch-invalid/fallback。
- Chaining 在 code epoch、SMC、unload、cancellation 时统一拆链。
- 接入 `-PdexvmA64Jit` 到 `DEXVM_A64_JIT_DEFAULT`；`A64JitEnabledStorage` 用该值初始化，`SetA64JitEnabled(false)` 保持完整回退。

Guest Native 浮点返回：

- `GuestThreadResult` 和 `NativeCallResult` 增加 `uint64_t fp_value`。
- `GuestThread::Run` 返回前读取 `cpu.ReadDouble(0)` 的位型并存入 `fp_value`。
- `InvokeGuestNative` 对 `F` 取低 32 位，对 `D` 取 64 位写入 `Value.l`。
- Host JNI trampoline 已支持 `float/double`，不要重复修改。

验收：LRU 抖动、epoch 失效、JIT 关闭回退、Guest `float/double` 返回和超寄存器参数 fixture 通过。

## 10. 兼容能力

### SQLite

修改：

```text
runtime-libs/.../android/database/sqlite/SQLiteDatabase.java
runtime-libs/.../android/database/sqlite/SQLiteConnection.java
runtime-libs/.../android/database/sqlite/SQLiteStatement.java
runtime-libs/.../android/database/sqlite/SQLiteCursor.java
runtime-libs/.../android/database/CursorWindow.java
app/src/main/java/com/dexvm/host/SqliteBridge.java
app/src/main/cpp/core/framework_sqlite.cc
app/src/main/cpp/core/framework_api/sqlite.h
```

将 `framework_sqlite.cc` 加入 `dexvm_runtime`。

实现 `open/close/exec/insert/updateDelete/query/transaction`。`execSQL` 必须执行；query 返回真实行列；insert/update/delete 返回真实 row id/count；支持 upgrade、blob 和 close。Guest 路径先经 VFS。

新增 `tools/sqlite_tests.sh`，覆盖建表、CRUD、事务、升级、blob、关闭和 Guest data dir 映射。

### Theme/TypedArray

修改 `apk_resources/session.cc`、`framework_resources_theme.cc`、`framework_inflate.cc`、`TypedArray.java`。

补齐 `ResTable_map_entry`、style parent、`?attr/`、`defStyleAttr`、`defStyleRes`；构造器/factory 接收非空 `AttributeSet`；`obtainStyledAttributes` 返回真实 `TypedArray`。

扩展 `resource_tests.sh` 和 `ui_bridge_tests.sh`，覆盖 style 继承、`?attr/` 和非空 AttributeSet。

### Reference

修改 `core/gc.h/.cc`、`core/builtins_ref.cc`。

标记时区分 strong/soft/weak/phantom；live marking 后清除 weak/phantom referent，按注册顺序进入 `ReferenceQueue`。

### Split APK

修改 PackageSet、Session、ClassLoader、资源解析、Host API 和 AppProcess。

JNI 改为：

```java
nativeCreateAppProcess(String runtimeDexPath, String[] apkPaths)
nativeRunAppProcess(int id, String runtimeDexPath, String[] apkPaths)
```

旧单路径签名包装单元素。按 base + splits 固定顺序合并 DEX、Native、资源和 Manifest；`sourceDir` 指向 base，`splitSourceDirs` 指向 splits。

验收：SQLite 读写/升级、Theme/AppCompat 控件、WeakHashMap/ReferenceQueue、base+ABI+locale split 实际启动通过。

## 11. 合入与验收

提交顺序：

```text
perf(trace): add launch timeline and benchmark
perf(interpreter): disable default profiling and defer diagnostics formatting
refactor(apk): add zip archive and byte ownership
perf(ui): add frame generations and full snapshots
perf(ui): replace frame polling with native wait
feat(apk): add verified install cache and boot image
perf(runtime): add resource field and dispatch indexes
perf(nativevm): add observable JIT LRU
feat(sqlite|resources|gc|apk): compatibility tranche
```

新增测试脚本必须与被测代码同一提交加入。合并前运行：

```bash
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease
tools/architecture_boundaries.sh
tools/launch_trace_tests.sh
tools/core_tests.sh
tools/host_tests.sh
tools/zip_archive_tests.sh
tools/frame_state_tests.sh
tools/apk_run_tests.sh
tools/app_process_manager_tests.sh
tools/lifecycle_tests.sh
tools/resource_tests.sh
tools/sqlite_tests.sh
tools/generics_ref_tests.sh
tools/gc_tests.sh
tools/ui_bridge_tests.sh
tools/nativevm_tests.sh
```

设备测试按范围运行 `ui_bridge_tests.sh`、`imported_apk_tests.sh`、`runtime_completion_tests.sh`。

当前多个宿主脚本使用 macOS `xcrun` 和固定 SDK 路径。Windows/WSL 使用前必须先抽公共 `CXX/JAVA_HOME/ANDROID_HOME` 探测，或在 macOS CI 执行。

性能门槛：

- 小包首帧 p50 回退不超过 3%。
- 大包冷启 p50 改善至少 20%。
- 缓存热启 p50 改善至少 35%。
- 静止 1 秒 `BuildSnapshotFromGuest` 次数为 0。
- 二次 inflate 的 AXML parse 次数为 1。
- 20 轮会话后 DEX 保留字节不增长。
