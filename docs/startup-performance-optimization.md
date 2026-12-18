# DexVM 启动性能优化（Android 通用语义）

## 目标与验收口径

- 目标：guest App 从启动到首帧的耗时接近同设备直装 Android（历史基线 `am start -W -n com.zhihu.android/.app/ui.activity.LauncherActivity` 中位数约 921ms）。
- 当前 VM 的 `firstFrame.marked` 覆盖到 MainActivity 内容首帧；直装单次 `am start -W LauncherActivity` 可能只覆盖 LauncherActivity/闪屏首帧。后续验收必须统一为同一 Activity 的 TTID/TTFD 或同一 `am start -W` 口径后再比较绝对值。
- 原则：只做 Android/Dalvik/nativevm 通用语义优化和普惠优化；不做按包名、类名、域名、APK hash、versionCode、ABI、壳版本分支，不做专用缓存、零值桩或专用诊断；`debug.dexvm.verbose` 保持默认 0。

## 已落地执行方案

| 模块 | 通用优化 | 作用 |
| --- | --- | --- |
| 解释器热路径 | 取消每条字节码的取消/安全点轮询，改为仅在回边检查；`DexCacheLoad` 缓存原子读降为 relaxed；热点判定内联 | 降低每条 Dalvik 指令固定开销与原子读成本 |
| 方法调用 | 参数校验、栈保护快路径、`context->owner` 优先、解释器 dispatch cache 移入 `ExecutionContext` | 降低解释器调用、反射/虚派发与 TLS 访问开销 |
| Dalvik 堆 | 扁平分配表初始容量一次到位、首次查询懒分配 identity、堆锁内 bitmap load/store、`MADV_HUGEPAGE` | 减少启动期分配表 rehash、原子 RMW 和缺页清零 |
| nativevm 地址空间 | 增加每线程最近映射 range 缓存（配合 generation 失效）；`Read/Write` 小尺寸快路径 | 将 guest native 每次访存的多次原子读/全局 range cache 查找降为一次 TLS 命中 |
| nativevm 写路径 | 写内存不再无条件 `memory_epoch_.fetch_add`，仅当存在 LDXR/STXR exclusive monitor 时推进 epoch | 消除多线程 guest native 代码的全局原子写竞争 |
| nativevm mmap | 只读、私有、整文件范围内的文件映射改用 host `mmap(MAP_PRIVATE)` + `Adopt`，避免 `Reserve+pread` 整段复制；匿名大映射启用 `MADV_HUGEPAGE` | 降低启动期 native 库 mmap、缺页和页清零开销 |
| 已有通用优化 | vreg 不零初始化、shorty 参数铺入、样式/字体度量缓存、runtime-lib 集合/数组/ZipFile 优化、宿主浮窗日志断行与更新去重等 | 保留普惠收益 |


## SQLite 桥接（借用宿主真实引擎）

- 路线：guest 侧 `android.database.sqlite.SQLiteDatabase` 及 `SQLiteOpenHelper`/`SQLiteStatement`/`SQLiteCursor`/`ContentValues` 保持 Android API 语义，内部只序列化请求与反序列化结果；不在 VM 内实现 SQL 解释器或数据库文件格式。
- 协议与线程：所有请求走统一小端队列（`id | lane | op | payloadLen | payload`）；guest 线程按 `CurrentGuestThreadHandle()` 映射 lane，宿主 `SqliteBridge` 为每个 lane 建立独立工作线程与连接表，保证事务/连接线程亲和，多 guest 线程可并发访问 SQLite。
- 宿主执行：宿主 `SqliteBridge` 通过 `BridgePump` 消费 `NativeBridge.nativeSqliteTake()`，在独立 Java 线程调用宿主 `android.database.sqlite.SQLiteDatabase` 执行，再以 `nativeSqliteComplete` 回填响应并唤醒 guest；lane 空闲 60 秒自动关闭该 lane 的连接。
- 路径映射：guest 数据库路径经 `GuestPathToHost` 映射到宿主应用目录；`Context.openOrCreateDatabase` 转调 `SQLiteDatabase.openOrCreateDatabase`，`deleteDatabase` 同步映射宿主文件。
- 覆盖操作：OPEN/CLOSE、`execSQL`、INSERT/UPDATE/DELETE、`rawQuery`/`query`、`compileStatement` 的 execute/executeInsert/executeUpdateDelete/simpleQueryForLong/simpleQueryForString、事务 BEGIN/END_TRANSACTION（含 rollback）、版本读写、WAL、外键、最大大小/页大小、完整性检查、yield、`:memory:` 与 deleteDatabase。
- 异常映射：宿主 `SQLiteConstraintException`/`SQLiteFullException`/`SQLiteException`/`IllegalArgumentException`/`IllegalStateException` 映射回 guest 对应异常类型。

### 验证（build153）

- 真实 App 路径：知乎 `AccountOauthProvider` 调用 `SQLiteOpenHelper.getWritableDatabase()`，经桥接在宿主生成 `account_provider.db`，成功执行建表与版本事务，provider 初始化由失败变为成功。
- 桥接自测 APK：覆盖建表、版本、ContentValues 多类型 insert、update、delete、query/rawQuery、BLOB、SQLiteStatement 插入与查询、事务 rollback/commit、绝对路径只读打开、`deleteDatabase`，全部通过。

### SQLite 桥接清理结果

- 已移除临时 verbose 日志：宿主 `SqliteBridge` 的逐条 op 计数日志、`execSQL sql=` 日志与 `open dbId=` 日志；保留 op 失败时的单行告警。
- 未保留任何按包名/类名/数据库名分支或专用缓存，桥接逻辑只依赖 Android SQLite API 通用语义；默认 WAL 未变化时不再发送多余 SET_WAL 请求。

## 清理结果

- 已移除/不采用任何以 APK 内容 hash、versionCode、ABI、壳版本为 key 的缓存方案。
- 代码与文档中不保留按知乎包名/类名/域名/特定 APK 的分支、专用缓存、零值桩或专用诊断。
- 清理掉启动专用特殊处理，只保留 Android 通用语义优化。
- 本轮已移除 `Bitmap.java` 的 `DexVmImg` 日志/`raw_dump` 转储及 `framework_canvas.cc` 的位图 PPM 转储诊断代码；并清除 `render.cc`、`builtins_bitmapfactory.cc`、`guest_native_jni_runtime.cc`、`ui_bridge_protocol.cc` 中遗留的 `DexVmImg` 像素诊断日志。设备端 `guest_dump_*.ppm`、`raw_dump_*.bin`、`/data/local/tmp` 临时文件与主机 `/tmp` 差分诊断文件一并清理，仅保留 nativevm SIMD 通用语义修复。

## 最新测量（build87，通用优化后）

命令：`bash /tmp/profile_startup.sh`（clean 启动，simpleperf 到 `firstFrame.marked` 自动停止）。

- 单次 `total_ms`：2764 / 2393 / 1985ms（3 次普通启动，受宿主 load 波动影响）；clean profile 单次 2550ms。
- 阶段拆解（clean profile）：`application.create` 47ms，`application.attachBaseContext` 367ms，providers 合计约 279ms，`application.onCreate` 460ms，`activity.create/attach/onCreate/onStart/onResume` 合计约 175ms，`MainActivity launch` 966ms，`firstFrame.traversal` 223ms，`firstFrame.marked` 22ms。
- 主线程 wall 中有明显等待：`clinit_wait_ns` 达 532ms（slow clinit 等待，如 `Lcom/zhihu/router/p3$a` 单次等待 919ms，verbose 临时观测）；clean profile 中主线程 CPU 约 1198ms、总 wall 2550ms。
- 进程总 CPU：主线程约 17.9%，另有 3 个 guest native 后台线程分别约 17.4%/14.1%/9.5%；它们经 `A64Cpu::TryExecuteNativeBlock`/`Step` 执行 guest native 代码，并大量触发 `GuestAddressSpace::Read`、syscall、futex/锁和页清零，与主线程竞争 CPU，是当前 wall 远大于主线程 CPU 的主要原因。
- 主线程启动热点（clean profile，按 samples）：`ExecuteFrameWithSlots` 7.1%（4.3% 主线程），`inflate_fast` 8.2%（含启动线程资源解压），`__pi_clear_page` 6.7%，`GuestAddressSpace::Read` 2.5%，`A64Cpu::TryExecuteNativeBlock` 2.6%，`GuestSyscallDispatcher`/syscall 约 4%，锁/原子（`__aarch64_swp2_rel`、`cas2`、pthread_mutex）约 7%，`tlsdesc_resolver_dynamic` 约 1.6%。

## 当前结论与下一步执行重点

- 尚未达到直装约 921ms：build87 最好约 1.99s，clean 约 2.55s，差距仍在。
- 当前最大瓶颈不是单个 Dalvik 热函数，而是：
  1. 3 个 guest native 后台线程在 A64Cpu 解释/JIT 下消耗约 2.5 核 CPU，抢占主线程和 clinit 线程，导致 clinit 等待 0.5–0.9s；
  2. nativevm 访问/锁/页清零的固定开销（已做 range 缓存、exclusive epoch 优化和只读 mmap，但 `__pi_clear_page`、syscall、锁竞争仍显著）；
  3. 启动路径中资源解压 `inflate_fast`（约 8%）、解释器 `ExecuteFrameWithSlots`（主线程约 4.3% samples）和类初始化等待；
  4. VM `firstFrame` 口径覆盖到 MainActivity，而直装 921ms 口径需统一后才能做最终达标判断。
- 下一步继续做通用优化：提升 A64Cpu 原生块执行/内存访问与 syscall 热路径效率、减少启动期 native 线程 CPU 竞争；优化 `inflate` 重复解压缓存；优化主线程解释器 dispatch/类初始化；最后统一 TTID/TTFD 口径复测，直到接近直装。

## 启动后渲染链路补齐（Android 通用语义）

- `android.graphics.BitmapShader` 与 Skia path 光栅化链路补齐：`BitmapShader(bitmap, tileX, tileY)`、`Shader.setLocalMatrix` 语义、宿主 `SkiaPathBridge` 按位图像素 + tile mode + local matrix 构造真实 Android `BitmapShader` 后绘制 Path；Fresco `RoundedBitmapDrawable` 的圆角/图片绘制因此可显示真实像素，覆盖所有使用 `Canvas.drawPath` + `BitmapShader` 的 App，无按包名/类名特判。
- 补齐 `ImageView.onDraw`（`FIT_XY/CENTER_CROP/FIT_CENTER/CENTER_INSIDE/CENTER/MATRIX`、`mDrawMatrix`、`cropToPadding`）与 `GuestViewOwnsCanvasDraw` 对带 `mDrawable` 的 `ImageView` 捕获绘制流。
- 补齐 `Matrix.ScaleToFit` + `setRectToRect`、`EdgeEffect`、`PorterDuffColorFilter`，修复 RecyclerView 触摸 MOVE 抛 `NoClassDefFoundError`、Fresco 缩放抛 `NoSuchFieldError`、`traversal draw failed`；触摸事件已验证到达 RecyclerView。
- 补齐 `java.io.ObjectInputStream`（OpenJDK/Android 语义实现，适配 VM 的 jdk.internal.misc 反射接口），修复 `ViewPager2` 子节点布局 `NoClassDefFoundError`。
- 移除 `SceneDrawCommandDrawable` 的临时 `DexVmViewDiag` / `DexVmDrawDbg` 解码、像素、文字与 drawBitmap 诊断日志，恢复干净绘制路径。
- 补齐通用文字样式语义：`LayoutInflater` 展开 `android:textAppearance` 样式链并解析 `textStyle`/`fontFamily`/`fontWeight`/`textFontWeight`/`maxLines`/`singleLine`/`lineSpacingMultiplier`/`lineSpacingExtra`/`letterSpacing`/`includeFontPadding`/`ellipsize`/`textColorHint` 等属性；`fontFamily` 中的 medium/semibold/demibold、light/thin、bold 映射到 `text_style` 并使用对应系统 Typeface。
- 补齐通用图片缩放语义：`BitmapDrawable.draw()` 按 `bounds` 调用 `drawBitmap(bitmap, null, bounds, paint)` 缩放绘制；修正 `CanvasDrawBitmapRect` 按目标对象 descriptor 区分 `Rect`/`RectF`，避免按浮点读取 `Rect` 导致目标矩形错误。
- 修复绘制流 `clipRect` 语义：`clipRect` 在命令执行时按当前矩阵映射为节点局部（设备）坐标并保留，`begin()` 先应用 clip 再 `concat` 矩阵，避免先 clip 后 scale 的绘制（如 `ImageView` 缩放绘制）被错误裁剪为缩小后的区域；feed 网格图片恢复按 bounds 完整铺满显示。
- 移除宿主启动/切换 Activity 时的全屏“正在启动 Activity… 浮窗显示实时运行阶段”加载遮罩：不再遮挡 guest surface，切换期间直接展示已有画面/启动窗口，新 Activity 就绪后直接呈现首帧。
- 修复 nativevm Advanced SIMD 解释器语义（通用指令修复）：
  - `TRN1/TRN2` 按奇偶元素交错（原先误按上下半部取数）；`ZIP1/ZIP2` 与 `UZP1/UZP2` 分开实现。
  - `SSHL/USHL/SRSHL/URSHL` 的移位量取对应元素低字节的有符号 8 位值，而非整元素数值；`SRSHL` 右移量大于等于元素宽度时取整结果为 0。
  - `USUBL/UADDL` 等加宽/长型指令先快照源向量，支持 `Rd==Rn/Rm` 原地操作，避免写宽结果覆盖后续窄源数据。
  - Q=0（64-bit）向量目标寄存器写入时高 64 位清零，覆盖加/减/乘、成对运算、比较、单目、饱和/移位缩窄、饱和乘高、三同型等处理器。
- 修复 feed HEIC 解码输出颜色错乱：`libheif`/`ByteVC1` native 解码链路依赖上述 SIMD 语义；修复后 720x720 HEIC 解码输出与原图颜色/色度一致，图片与头像显示正常。

## 当前验证与剩余项

- 首页 feed 图片与头像已显示真实像素和正确颜色（非 headless 模拟器 `emulator-5554` 重新安装验证；720x720 HEIC 解码转储图颜色正常），无 `traversal draw failed` / `child layout failed`。
- 样式对齐已在模拟器重装验证：feed 标题字重/字号与直装接近，三列 feed 网格图片按 144×144 完整铺满显示；以上均为通用语义修复，无按包名/类名/APK 特判。
- 开屏广告与首页登录引导仍未出现：继续按通用 Android 语义排查隐私/AppMode 状态、`AdLogCachePool` 预加载及日期偏好逻辑，不做针对具体 App 的特殊处理。
- 启动速度复测需在清理设备环境、统一首帧口径后执行；当前日志仍可见启动期 JniLib 调用及网络超时等待，后续继续优化。
