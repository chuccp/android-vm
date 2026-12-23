# SQLite 宿主能力桥接方案

本文回答“nestVM 的 SQLite 能否桥接、借用宿主的能力”，并给出可落地的架构、协议、API 映射、并发语义和分阶段实施计划。本文为设计文档，尚未实施。

## 结论

可以桥接，且建议优先桥接宿主 Android 的 `android.database.sqlite.SQLiteDatabase`。

理由：

1. nestVM 宿主运行在真实 Android 进程中，宿主自带与模拟器 Android 版本一致的 SQLite 实现；桥接后 guest 获得真实 SQL 解析、索引、事务、持久化、WAL 和类型语义，而不是当前 runtime-lib 里的空实现兼容桩。
2. nestVM 已有成熟的“宿主 worker 线程 + native 请求队列”桥接模式（`FontBridge`、`TlsBridge`、`SkiaPathBridge`、`ToastBridge` 等）。guest fiber 不能直接调用宿主 JNI，因为 ART 的 JNI 入口会按 Java 线程栈边界判定栈溢出；必须由普通宿主 Java 线程执行宿主调用。
3. 当前 runtime-lib 的 `android.database.sqlite.*` 只是启动兼容层：`SQLiteDatabase.execSQL/CRUD` 基本为空操作，`rawQuery/query` 返回空游标。继续只补 Java 桩无法满足 Room/ContentProvider/业务查询语义，必须接入真实引擎。

不建议的路线：

- 在 guest 内用 Java 再实现一遍 SQLite：性能、语义、BLOB/编码/锁/事务都难以和 Android 对齐。
- 从 guest fiber 直接 JNI 调宿主 `SQLiteDatabase`：违反现有 fiber/JNI 栈约束，且容易与宿主主线程死锁。
- 直接依赖宿主私有 `libsqlite.so` 的非公开符号：平台版本差异大、稳定性差。

## 总体架构

沿用现有宿主 worker 桥接模式：

```text
guest Java (runtime-lib)
  SQLiteDatabase / SQLiteOpenHelper / SQLiteStatement / SQLiteCursor
            │
            ▼
guest C++ intrinsic (framework_content_storage / framework_sqlite)
  路径映射 VmPathToHost + 请求编解码 + 等待 condvar
            │  请求队列（按 guest 线程分流）
            ▼
宿主 Java worker 线程（SqliteBridge）
  真实 android.database.sqlite.SQLiteDatabase
  rawQuery / insert / update / delete / execSQL / beginTransaction...
            │
            ▼
宿主私有目录中的真实数据库文件
  <CtxDataRoot>/databases/<name>
```

关键约束：

- **请求方向**：guest → native 队列（不涉及宿主 JNI）；宿主 Java worker → `NativeBridge` JNI 取请求/回结果（Java→native 方向，ART 安全）。
- **宿主 Context 只做锚点**：数据库路径由 VM 的 `VmPathToHost` 映射后传入宿主 worker，数据库实例和文件都在宿主沙箱内；不把宿主 Context 暴露给 guest。

## 路径与文件语义

现有 `Context.getDatabasePath(name)` 已经按 AOSP 语义返回 guest 虚拟路径：

```text
/data/user/0/<pkg>/databases/<name>
```

实际文件由 `VmPathToHost()` 映射到宿主 VM 数据根：

```text
<CtxDataRoot>/databases/<name>
```

桥接层要求：

1. C++ 侧在发起 `OPEN` 前：
   - 对相对/绝对路径统一按 `getDatabasePath` 口径解析；
   - 调用 `VmPathToHost` 得到宿主绝对路径；
   - 递归创建父目录（确保 `databases` 存在）；
   - 将 `guest_path`（用于 `SQLiteDatabase.getPath()` 返回值）和 `host_path`（宿主打开用）一并放入请求。
2. 宿主 Java 侧拒绝非绝对路径，并验证父目录在宿主数据根下（可由 C++ 传入允许根或宿主自行校验）。数据库文件、`-journal`、`-wal`、`-shm` 都落在这里。
3. `deleteDatabase` 通过桥接执行宿主 `SQLiteDatabase.deleteDatabase(new File(hostPath))`，并把 `-journal/-wal/-shm/-mj` 一并处理；删除前若该路径有打开的连接，需要先关闭或按 Android 语义让宿主处理。
4. `Context.databaseList()` 过滤 companion 后缀（`-journal`、`-wal`、`-shm`、`-mj`），与 Android 行为一致。

## 组件划分

| 层 | 新增/修改 | 职责 |
| --- | --- | --- |
| 宿主 Java | `app/src/main/java/com/nestvm/host/platform/SqliteBridge.java` | 启动 worker 线程；维护 db handle → `SQLiteDatabase` 映射；执行真实 SQL/CRUD/事务；序列化结果集；异常映射；空闲/线程结束清理 |
| 宿主 JNI | `NativeBridge.java` + `contract/host_jni/runtime_contract.cpp` | 注册 `nativeSqliteNextRequest/...`、`nativeSqliteComplete(...)` 等入口；线程 id 路由 |
| C++ worker 层 | `app/src/main/cpp/core/sqlite_worker.{h,cc}` | 请求队列、inflight 表、按 guest thread 分 lane 的等待/超时、请求编解码、结果集缓存 |
| guest intrinsic | `framework/intrinsics/framework_content_storage.cc` 或新 `framework/intrinsics/framework_sqlite.cc` | 替换 runtime-lib `SQLiteDatabase` native 方法；`Context.openOrCreateDatabase`、`deleteDatabase` 接入桥 |
| guest Java | `runtime-lib/src/main/java/android/database/sqlite/*.java`、`android/database/*.java` | 真实 API 语义 façade：SQLiteDatabase/Statement/Cursor/CursorWindow/SQLiteOpenHelper，调用 native 方法 |
| 构建/启动 | `MainActivity.java`（或桥启动入口） | 幂等启动 `SqliteBridge.start()`，与 `FontBridge.start()`、`ToastBridge.start()` 同位置附近 |

## 线程与事务语义（关键）

Android 的 `SQLiteDatabase` 事务是线程相关的：`beginTransaction()`、`setTransactionSuccessful()`、`endTransaction()` 必须在同一个线程上调用，其他线程不能加入该事务。桥接如果简单把所有请求交给同一个宿主线程，会出现“guest 线程 B 的 SQL 误加入线程 A 的事务”的语义错误。

推荐方案：**按 guest 线程分配宿主 SQLite worker lane**。

1. 每条 guest 线程有稳定 `guest_thread_id`（VM 的任务/线程身份，不是会迁移的 carrier pthread id）。
2. 首次该 guest 线程访问 SQLite 时，懒创建专属宿主 Java 线程 `dexvm-sqlite-<guestThreadId>`，并在该线程内维护 `Map<dbId, SQLiteDatabase>`。
3. 同一 guest 线程的所有 DB 请求固定路由到其专属宿主线程执行：
   - `beginTransaction`/`setTransactionSuccessful`/`endTransaction` 在同一宿主线程完成，宿主 `SQLiteDatabase` 的 thread-local transaction 状态与 guest 线程一致；
   - 不同 guest 线程拥有独立宿主 `SQLiteDatabase` 连接（同一路径多连接），由 SQLite 自身的锁/WAL 处理并发：写事务互斥，读可并发（视 WAL 设置）；
   - 不会出现跨 guest 线程误入事务或把别人的事务提交/回滚的问题。
4. 事务监听器 `SQLiteTransactionListener` 的回调是 guest Java 代码，应留在 guest 侧执行：guest `SQLiteDatabase` 在调用桥 `BEGIN` 前/后、`END(commit)` 前/后触发 `onBegin/onCommit/onRollback`，桥只负责底层 SQL。
5. `busy_timeout` 与 AOSP 对齐（默认约 2.5s，可后续通过 `PRAGMA busy_timeout` 配置）；超时映射为 `SQLiteDatabaseLockedException`，而不是永久阻塞。若 guest 线程在事务中异常退出，宿主 lane 销毁时要 rollback/close，防止锁文件残留。
6. lane 生命周期：
   - guest 线程结束或 VM 进程关闭时，通过显式 `CLOSE_THREAD` 清理其所有 `SQLiteDatabase`；
   - 宿主线程支持空闲超时退出（例如 30s 无请求且无打开层事务），避免长期空转；
   - `db.close()` 后释放该 lane 中对应连接；若其他 lane 还有该文件连接，不影响其他线程（符合 SQLite 多连接语义）。

简化 MVP 备选：先做“单宿主 worker + 桥层记录事务 owner”，非 owner 线程请求在桥层排队等待事务结束。它能保证不误入事务，但读会被串行化且等待逻辑更易死锁；正式方案仍推荐按 guest 线程 lane。

## 请求协议与数据格式

建议使用小端二进制协议（与现有 bridge codec 一致，可复用 `host_bridge_codec` 风格）：

### 请求头

```text
u32 magic/version
u32 op
u64 request_id
u64 db_id        // OPEN 时由宿主分配或 guest 传入
i64 guest_thread // 路由/事务 owner 标识
u32 payload_len
bytes payload
```

### 操作清单

| op | 参数 | 宿主执行 | 返回 |
| --- | --- | --- | --- |
| `OPEN` | guest_path, host_path, flags, busy_timeout_ms | `SQLiteDatabase.openDatabase(hostPath, null, flags)` | db_id + 实际打开状态 |
| `CLOSE` | db_id | `db.close()` | ok/error |
| `EXEC_SQL` | sql, bind_args | `db.execSQL(sql, bindArgs)` 或 `compileStatement().execute()` | ok/error |
| `INSERT` | table, nullColumnHack, ContentValues, conflictAlgorithm | `db.insertWithOnConflict(...)`（或 `insertOrThrow`） | row_id 或 -1/异常 |
| `UPDATE` | table, ContentValues, whereClause, whereArgs | `db.update(...)` | 受影响行数 |
| `DELETE` | table, whereClause, whereArgs | `db.delete(...)` | 受影响行数 |
| `QUERY` | sql/table 查询参数、selectionArgs、projection、distinct、groupBy、having、orderBy、limit、window 参数 | `db.rawQueryWithFactory(...)` / `db.queryWithFactory(...)`，读取 Cursor | result_handle + 结果集窗口 |
| `QUERY_MORE` | result_handle, max_rows | 继续从宿主 Cursor 读取 | 追加窗口或 eof |
| `STATEMENT_EXEC` | stmt_id, sql, bind_args | `db.execSQL` / 编译执行 | ok |
| `STATEMENT_INSERT` | stmt_id | `SQLiteStatement.executeInsert()` | row_id |
| `STATEMENT_UPDATE_DELETE` | stmt_id | `SQLiteStatement.executeUpdateDelete()` | 影响行数 |
| `STATEMENT_QUERY_LONG` | stmt_id | `SQLiteStatement.simpleQueryForLong()` | i64 |
| `STATEMENT_QUERY_STRING` | stmt_id | `SQLiteStatement.simpleQueryForString()` | string |
| `BEGIN` | db_id, mode(normal/exclusive/non-exclusive) | `beginTransaction` / `beginTransactionNonExclusive` | ok |
| `SET_TRANSACTION_SUCCESSFUL` | 可留 guest 侧标记，END 时传 commit 布尔 | — | — |
| `END_TRANSACTION` | db_id, commit | `setTransactionSuccessful()` + `endTransaction()`；失败时 rollback | ok/error |
| `GET_VERSION` / `SET_VERSION` | db_id, version | `PRAGMA user_version` / `db.setVersion()` | int/ok |
| `SET_WAL` / `SET_FOREIGN_KEYS` | db_id, enabled | `enableWriteAheadLogging` / `PRAGMA foreign_keys` | ok/supported |
| `DELETE_DATABASE` | host_path | `SQLiteDatabase.deleteDatabase(file)` | ok |
| `CLOSE_THREAD` | guest_thread | close 该 lane 所有连接并退出 | — |

### 绑定参数编码

`bindArgs` 每个参数编码为：

```text
u8 type: 0=NULL, 1=INTEGER(i64), 2=FLOAT(f64), 3=TEXT(UTF-16LE), 4=BLOB(bytes)
u32 length（仅 TEXT/BLOB）
bytes payload
```

`ContentValues` 编码为键值表：`u32 count` + 重复 `name(TEXT) + value(上述类型编码)`。保持 `null` 值可写入语义。

### 查询结果集编码

为了避免 `Cursor.moveToNext()/getString()/getInt()` 每格都过桥，**查询结果由宿主 worker 一次性物化并返回二进制窗口**，guest 侧 `SQLiteCursor` 在本地缓存/窗口中读取：

```text
magic/version
u32 column_count
u32 row_count
u32 has_more
for each column:
  TEXT name
  TEXT declared_type（可选）
for each row:
  for each cell: value encoding（同上，NULL/INTEGER/FLOAT/TEXT/BLOB）
```

- 默认一次取 `window_rows = 2048` 或总量上限 `8 MiB`；超过时 `has_more=1`，guest `moveToPosition` 触发 `QUERY_MORE` 按需继续取。大查询分页，避免回调数据过大。
- 文本使用 UTF-16LE，与 guest `VString` 保持一致，避免来回转码；BLOB 原样 bytes。
- 必须在 guest 保留 SQLite 类型（`Cursor.getType()`：`FIELD_TYPE_NULL/INTEGER/FLOAT/BLOB/TEXT`），不能把数值提前都转成 String。
- guest `SQLiteCursor` 实现 `Cursor`/`AbstractWindowedCursor` 语义：`getCount/getPosition/move*/getColumnIndex/getColumnName/getColumnNames/getType/getInt/getLong/getFloat/getDouble/getString/getBlob/isNull/copyStringToBuffer/requery/close`；`CursorWindow` 保存当前窗口并支持 `fillWindow`/`onMove` 接口。
- 自定义 `CursorFactory`：guest `SQLiteDatabase.rawQueryWithFactory` 必须把真实 `SQLiteQuery`/driver 交给 factory（如果 app 传了自定义 factory），否则返回默认 `SQLiteCursor`；不能像当前桩一样返回 `SimpleCursor` 丢弃数据。

### 错误映射

宿主 Java 捕获 `android.database.SQLException` 及子类，编码：

```text
u32 error_code
TEXT exception_class（如 Ljava/lang/IllegalStateException; / Landroid/database/sqlite/SQLiteConstraintException;）
TEXT message
i32 sqlite_error_code（可从 SQLiteException 获取时）
```

guest C++ 根据类名抛对应异常：

- `SQLiteConstraintException` / `SQLiteDatabaseLockedException` / `SQLiteFullException` /
  `SQLiteDiskIOException` / `SQLiteReadOnlyDatabaseException` / `SQLiteAbortException`
- `IllegalStateException`、`IllegalArgumentException`、`SQLiteException`

桥不可用、超时或协议错误时抛 `SQLiteException` 并写明确错误日志，**不得再返回空结果伪成功**，避免业务误判“查无数据”。

## guest Java API 对齐范围

### `SQLiteDatabase`

优先实现常用真实语义：

- 打开/关闭：`openDatabase`、`openOrCreateDatabase`、`getPath`、`isOpen`、`isReadOnly`、`close`
- SQL：`execSQL(sql)`、`execSQL(sql, bindArgs)`、`rawQuery`、`rawQueryWithFactory`
- 查询：`query(...)` 各重载、`queryWithFactory`
- CRUD：`insert`、`insertOrThrow`、`insertWithOnConflict`、`update`、`updateWithOnConflict`、`delete`
- 事务：`beginTransaction*`、`setTransactionSuccessful`、`endTransaction`、`inTransaction`、`yieldIfContendedSafely`（网关锁语义）
- 版本/配置：`getVersion`、`setVersion`、`needUpgrade`、`setForeignKeyConstraintsEnabled`、`enableWriteAheadLogging`、`disableWriteAheadLogging`、`isWriteAheadLoggingEnabled`、`getMaximumSize`/`setMaximumSize`
- 语句：`compileStatement`
- 元数据：`getAttachedDbs`、`isDatabaseIntegrityOk`、`deleteDatabase`
- `DAO`/Room 用到的 `SQLiteDatabase.OpenParams`、`SQLiteDatabase.CursorFactory`、`SQLiteDatabase.OPEN_READONLY/OPEN_READWRITE/CREATE/NOMUTEX` 常量

### `SQLiteStatement` / `SQLiteProgram`

- 绑定：`bindNull/bindLong/bindDouble/bindString/bindBlob/clearBindings`
- 执行：`execute`、`executeInsert`、`executeUpdateDelete`、`simpleQueryForLong`、`simpleQueryForString`
- 语义：参数绑定在 guest 对象内累积，执行时一次发给宿主；底层可由宿主 worker 缓存 prepared statement，按 `stmt_id` 复用，绑定变化时重绑。

### `SQLiteOpenHelper`

保留当前 guest Java 生命周期框架并补齐 AOSP 语义：

- `getWritableDatabase()` / `getReadableDatabase()` 内部走桥接的真实 `SQLiteDatabase.openOrCreateDatabase`；
- 正确处理 `getDatabaseVersion`：version 为 0 调 `onCreate`，高于新版本调 `onDowngrade`，低于调 `onUpgrade`，完成后 `setVersion`；
- 支持 `onConfigure`、`onOpen`、`close`、`setWriteAheadLoggingEnabled`；
- 双检锁/并发打开时只创建一次；
- 与 Room 的 `FrameworkSQLiteOpenHelper` 兼容（Room 会直接使用 `android.database.sqlite.SQLiteDatabase` 与 `SupportSQLiteOpenHelper` 的 framework 实现）。

### `Cursor` / `CursorWindow`

当前 `SimpleCursor`/`CursorWindow` 是占位；桥接后由 `HostSqliteResultSet` + `SQLiteCursor` 提供真实行数据。保留 `MatrixCursor`/`MergeCursor`/`CursorWrapper` 供业务自建游标使用；`DataSetObservable`/`ContentObserver` 在 guest 侧正常通知。

## 与现有代码的衔接

- `Context.getDatabasePath` / `databaseList` / `deleteDatabase` 已在 `app/src/main/cpp/framework/intrinsics/framework_content_storage.cc` 有路径语义；保留路径解析，增加桥接 open/delete 入口。
- `runtime-lib/src/main/java/android/database/sqlite/SQLiteDatabase.java` 当前纯 Java 空实现：改为薄 façade + `private static native`（或在 `VmHostSqlite` 内建类上挂 intrinsic），把 SQL 请求转给桥。
- `SQLiteOpenHelper.java` 的 `openOrCreateDatabase(String, Context, CursorFactory, DatabaseErrorHandler)` 是包内静态入口，改为调用真实桥打开流程，并把 `Context` 的数据库路径解析结果传给桥。
- `NativeBridge.java` 增补 bridge take/op/complete 声明；`runtime_contract.cpp` 的 `JNINativeMethod` 表注册对应 JNI 函数；`MainActivity` 桥启动区域调用 `SqliteBridge.start()`。
- 桌面单测无宿主时：保留显式测试模式（内存/mock result），但运行时默认必须要求宿主桥；不要静默回退到空实现。

## 性能设计

1. **查询批量物化**：一次过桥返回一批行，避免每字段一次 worker 往返。
2. **prepared statement 缓存**：宿主 worker 按 `(db_id, sql)` 缓存 `SQLiteStatement`/编译结果，LRU 限制（如 64~128 条），减少重复编译。
3. **事务内批量**：`SQLiteStatement.execute*` 只发一次请求；ContentValues 批量插入可由调用方使用事务，桥不拆成每条一请求之外的多余往返。
4. **大结果集分页**：窗口按行数/字节上限截断，`QUERY_MORE` 按需拉取，控制内存与 JNI 拷贝。
5. **减少锁竞争**：按 guest 线程分 lane，避免全局单 worker 串行所有 DB；`NativeManager` 只做一次队列锁。
6. **关闭/超时清理**：线程退出清理连接，避免 WAL 文件锁拖累下次启动。

## 测试与验收

### 语义测试用例

1. 基础读写：建表、`insert`/`update`/`delete`/`query`、`rawQuery`、参数绑定、`ContentValues` null 值、`insertWithOnConflict` 五种 conflict algorithm。
2. 类型保真：NULL/INTEGER（超过 32 位）/FLOAT/DOUBLE/TEXT（含中文、emoji、代理对）/BLOB 往返一致，`Cursor.getType` 与 Android 一致。
3. 事务：提交可见、未成功/异常 rollback、嵌套调用、跨 guest 线程隔离（线程 B 不会误加入线程 A 的事务）、`SQLiteTransactionListener` 回调顺序。
4. 持久化：写库后 `close`/重建 `SQLiteOpenHelper`/重启 VM 仍能读到；`databaseList`、`deleteDatabase`、companion 文件清理正确。
5. `SQLiteOpenHelper` 生命周期：version 0→1 调 `onCreate`，1→2 调 `onUpgrade`，2→1 调 `onDowngrade`，`onConfigure`/`onOpen` 顺序。
6. 异常：唯一约束冲突抛 `SQLiteConstraintException`、非法 SQL 抛 `SQLiteException`、只读库写入异常，且 guest 可 catch。
7. Room/知乎真实链路：加载知乎到 `LauncherActivity` 之后，观察 ContentProvider 数据库读写是否从空结果变为真实数据，检查无 `cannot write/read host path`。
8. 对比测试：同一 SQL fixture 在直装 Android app 与 nestVM guest 中执行，逐行/逐类型比对结果。

### 验收标准

- 所有上述 SQL 语义用例通过；
- 查询不出现每格跨桥往返（单次 query 至多 1 次 + 分页次数）；
- 多线程并发读写无事务串扰、无死锁；
- 宿主/guest 两侧无 DB handle 泄漏（关闭后连接数回到基线）；
- 现有 testapp/BDMS 兼容测试不回归。

## 实施阶段

| 阶段 | 内容 | 交付判据 |
| --- | --- | --- |
| M0 | 本文档评审 + 确定协议/字段/线程模型 | 协议字段冻结，明确错误码 |
| M1 | `SqliteBridge` worker + JNI take/complete + `sqlite_worker` 队列；`OPEN/CLOSE/EXEC_SQL` + `Context.getDatabasePath` 接入 | guest 执行 `CREATE TABLE/INSERT` 后宿主 DB 文件可见 |
| M2 | `QUERY` + 结果集编码 + guest `SQLiteCursor/CursorWindow`；`QUERY_MORE` | `rawQuery` 返回真实行、多类型/中文/BLOB 保真 |
| M3 | 事务、`INSERT/UPDATE/DELETE/ContentValues`、`SQLiteStatement`、`SQLiteOpenHelper` 完整生命周期 | Room/ContentProvider 基本读写通过，事务并发测试通过 |
| M4 | WAL/foreign_keys/user_version、deleteDatabase/databaseList、异常映射、清理、性能优化 | 语义/回归全套通过，知乎数据库查询进入真实数据 |

## 风险与注意事项

- 宿主 worker 线程不要直接操作 guest 对象/VMState；所有参数在 native 队列中序列化，宿主只处理 Java 对象与字节。
- 宿主 `SQLiteDatabase` 对线程亲和性敏感，必须保证同一 guest 线程的事务调用落在同一宿主 worker lane。
- 长查询可能阻塞该 guest 线程（这是 SQLite 同步语义）；要加合理 busy timeout/可取消信号，避免 VM 会话停摆。
- `SQLiteOpenHelper`/Room 回调运行在 guest 线程，不要在宿主 worker 里调用 guest 回调。
- 宿主 SQLite 文件位于 host 私有目录，需保持 `VmPathToHost` 与 `databaseList/deleteDatabase` 同一口径；不要把宿主沙箱路径暴露为 guest `getPath()` 返回值。
- 不同 Android 版本的 `SQLiteDatabase` 细节（WAL、conflict、`CursorWindow` 类型转换）以宿主平台行为为准，测试以当前模拟器 Android 直装结果为基线。