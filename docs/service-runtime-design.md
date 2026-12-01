# Guest Service Runtime 设计与实施计划

> 状态：设计基线，本轮只写文档，不修改运行时代码。  
> 日期：2026-12-01  
> 当前实施状态：[统一状态入口](current-status.md)。Guest Native VM 首版
> 已跑通 target R1-R8，但本 Service 状态机仍是设计基线，尚未完整实现。
> 范围：Guest APK 内 `android.app.Service`、`Context.startService`、
> `Context.bindService`、started service、bound service、前台服务及本地 Binder。
> 行为基线：Android/AOSP Service 生命周期和 `ActivityManagerService`/`ActiveServices`
> 的可观察语义。

## 1. 目标

为 Guest APK 提供可长期运行的 Service 组件，并满足以下约束：

1. 同一个 Service 在一次 Guest 进程生命周期内只有一个实例。
2. started service 和 bound service 共用同一个实例与生命周期状态。
3. `onCreate`、`onStartCommand`、`onBind`、`onUnbind`、`onRebind`、
   `onDestroy` 的顺序、次数和线程语义与 Android 一致。
4. `startId`、`stopSelf(startId)`、`stopSelfResult(startId)` 有正确归属。
5. 多个客户端绑定同一个 Service 时复用同一个 Binder。
6. Service 生命周期不再依赖 Activity 是否在前台；Activity 重建不应销毁 Service。
7. Service 记录、Binder 和 GC root 必须由当前 VM session 持有，不能跨 session 泄漏。
8. 不支持的跨进程/隐式绑定必须明确失败，不能静默降级成伪造的成功。

## 2. 当前实现与缺口

### 2.1 已有能力

| 能力 | 当前实现位置 | 已完成部分 |
| --- | --- | --- |
| Manifest Service 解析 | `session/session.cc`、`session/session.h` | 解析 name、process、permission、exported、enabled、meta-data |
| Service 基类 | `core/framework_builtins.cc` | 注册生命周期方法和 `stopSelf`、`startForeground` 等 API 表面 |
| `startService` | `core/framework_builtins.cc::StartLocalService` | 按类名创建实例、设置 `mBase`、调用 `onCreate`/`onStartCommand` |
| `bindService` | `core/framework_builtins.cc::CtxBindService` | 创建实例、调用 `onCreate`/`onBind`、同步回调 `onServiceConnected` |
| 本地 Binder | `runtime-libs/android/os/Binder.java` | `transact` 在 Guest 线程调用 `onTransact` |
| Binder 调用方 API | `Binder.getCallingPid/Uid`、`Context.checkCallingPermission` | 仅返回固定值/已授权 |

当前实现适合最低限度的 SDK 启动链兼容，不具备完整 Service 语义。

### 2.2 必须修复的核心问题

| 问题 | 当前行为 | 风险 |
| --- | --- | --- |
| Service 注册表是进程级静态 map | `LocalServiceRegistry()` 位于 C++ static storage | 新 VM session 可能保留旧 heap 的 `VObject*`，形成跨 session 悬挂引用 |
| start 和 bind 分别创建实例 | bind 路径不查询 started-service 注册表 | 同一组件出现两个实例，`onCreate` 重复 |
| startId 是进程级 atomic | 所有 session 共用递增计数 | startId 不可预测且跨 session 污染 |
| `stopService` 未实现 | 落到 API 默认零值 | Service 无法停止 |
| `unbindService` 是 NoOp | 不保存连接，不调用 `onUnbind` | bound service 永久存活 |
| `onDestroy` 不派发 | 只在基类注册空实现 | 资源和静态状态无法释放 |
| bind flags 未参与状态机 | 即使 flags=0 也创建 Service | 违反 `BIND_AUTO_CREATE` 语义 |
| 多绑定未建模 | 每次 bind 都重新创建并回调 | 无法支持多客户端、重绑定和死亡通知 |
| `Binder.getCallingPid/Uid` 固定 | 返回当前 Guest 进程/0 | Binder 内权限、身份判断错误 |
| `linkToDeath` 是 NoOp | 永远不派发 `binderDied` | 客户端无法感知 Service/Binder 死亡 |
| 前台服务只保留 API 名称 | `startForeground`、`stopForeground` 为空操作 | 通知、状态和超时均不成立 |
| `android:process` 未参与执行 | 所有 Service 都在同一个 VM 进程内 | `:bound` 等服务实际上没有进程隔离 |
| Service 无专属测试入口 | 现有 target exam 未执行 `RuntimeBindingFixture` | 生命周期回归无法自动发现 |

### 2.3 明确不保留的伪语义

以下行为不能被当作“已支持”：

- `bindService(..., flags=0)` 在 Service 未运行时返回成功并创建实例；
- `unbindService` 永不触发 `onUnbind`；
- `stopService` 返回成功但不停止；
- `android:process` 被解析后仍共用静态状态且不告警；
- Binder 调用身份固定为 `uid=0`；
- `startForeground` 不产生宿主通知却返回前台状态。

## 3. 总体架构

```text
Context.startService/stopService/bindService/unbindService
                           |
                           v
                 Guest ServiceRuntime
       +-------------------+-------------------+
       |                   |                   |
       v                   v                   v
 ComponentResolver   ServiceRecordStore   BindingRegistry
       |                   |                   |
       +---------+---------+---------+---------+
                 v                   v
          ServiceLifecycle      BinderIdentity
                 |                   |
                 v                   v
          Service instance     Guest BinderDomain
                 |
                 +------ ForegroundCoordinator
                                   |
                                   v
                         Host NotificationBridge
```

### 3.1 模块边界

推荐新增或重构为以下职责单元：

| 模块 | 职责 | 不负责 |
| --- | --- | --- |
| `framework/service_runtime` | Service 状态机、start/bind/stop/unbind、startId | Context 字段布局、JNI 注册 |
| `framework/service_registry` | 当前 session 的组件记录、连接记录、GC root | 进程创建、宿主通知 |
| `framework/service_lifecycle` | 反射解析、实例化、Application/Context 注入、生命周期回调 | API 默认桩 |
| `core/framework_service_api` | Context/Service intrinsic 薄适配 | 生命周期状态判断 |
| `binder/guest_binder_domain` | Binder node、transaction identity、death recipient | 判断何时销毁 Service |
| `bridge/.../ForegroundBridge` | 前台通知投影到宿主 | Guest 侧绑定状态 |

`ServiceRuntime` 必须由当前 VM session 持有，例如挂在 SessionRuntime/VMState 的
owned state 中。禁止继续使用 C++ 文件级 static map。

### 3.2 依赖方向

```text
core/framework_*  -> framework/service_* -> session manifest types
                                      \-> binder/*

bridge/foreground -> framework/service_runtime 的只读事件
                  -> host Java NotificationBridge
```

`framework/service_*` 不依赖 Java UI 或 JNI contract；Context intrinsic 只负责把
guest 参数转换成 `ServiceRequest`。

## 4. 核心数据模型

### 4.1 ServiceRecord

```text
ServiceRecord
  component: ComponentName
  service_info: ServiceInfo
  process_name: string
  state: Planned | Creating | Created | Destroying | Destroyed
  instance: guest Service object
  application: guest Application object
  created: bool
  started: bool
  destroying: bool
  foreground: bool
  next_start_id: int32
  last_start_id: int32
  last_start_mode: int32
  bindings: map<ServiceConnection, BindingRecord>
  binder: optional guest IBinder
  allow_rebind: bool
  pending_start_requests: queue<StartRequest>
```

`next_start_id` 属于单个 ServiceRecord，不再是全局 static；记录和 guest 对象在
active session 内使用 GC root 保活，销毁时显式释放 root。

### 4.2 BindingRecord

```text
BindingRecord
  connection: guest ServiceConnection
  flags: int32
  callback_executor: optional guest Executor
  connected: bool
  binder: optional guest IBinder
  pending_rebind: bool
```

同一个 `ServiceConnection` 对同一组件重复绑定时，行为必须以 AOSP 为准：
要么复用已有连接，要么按错误路径拒绝，不能静默创建第二个 Service。

### 4.3 StartRequest

```text
StartRequest
  intent
  flags
  start_id
  foreground_required
  received_at
```

`onStartCommand` 在 Guest main looper 串行派发，返回
`START_STICKY`、`START_NOT_STICKY`、`START_REDELIVER_INTENT` 或
`START_STICKY_COMPATIBILITY`。第一阶段记录该返回值，但不伪称进程被系统杀死后
一定重启；进程级重启属于 Guest 进程域阶段。

## 5. Service 状态机

### 5.1 实例状态

```text
Planned
  -> Creating
  -> Created
  -> Destroying
  -> Destroyed
```

规则：

1. `onCreate` 每个实例最多一次。
2. 同一组件在 active session 中只有一个 Created 实例。
3. `Destroyed` 后再次 start/bind 会产生新实例和新 `onCreate`。
4. 创建失败、构造器不存在、组件禁用或 class 初始化失败时不写入 Created 状态。
5. `onDestroy` 只在真实销毁路径调用一次。

### 5.2 started service

```text
startService(intent)
  resolve component
  ensure instance (create once)
  allocate startId
  onStartCommand(intent, flags, startId)
  started = true
```

`stopService(intent)`：

1. 解析同一组件；
2. `started = false`；
3. 若没有 binding，则进入 destroy；
4. 返回是否找到并停止组件。

`stopSelf(startId)` 只有在该请求对应最后 startId 时生效；
`stopSelfResult(startId)` 返回是否触发了停止。旧的 startId 不能停止新启动。

### 5.3 bound service

`bindService` 必须检查 `BIND_AUTO_CREATE`：

```text
record exists and Created:
  reuse instance
record absent and BIND_AUTO_CREATE set:
  create instance
record absent and BIND_AUTO_CREATE not set:
  return false
```

首次有效绑定：

```text
onCreate (only when created)
  -> onBind(intent)
  -> onServiceConnected(component, binder)
```

最后一个 binding 移除后：

```text
unbindService(connection)
  -> remove BindingRecord
  -> when last binding:
       onUnbind(intent)
       allow_rebind = onUnbind result
       if !started -> destroy
```

若 `allow_rebind=true`，再次 bind 时调用 `onRebind(intent)`，再完成
`onServiceConnected`；不得重复 `onCreate`。

### 5.4 同时 started 和 bound

只有以下两个条件都满足时才销毁：

```text
started == false
bindings.empty()
```

`stopService` 或最后一次 unbind 都只能满足其中一个条件，不能提前销毁实例。

### 5.5 destroy

```text
Destroy:
  state = Destroying
  started = false
  stop foreground notification
  notify binder death recipients
  onDestroy
  remove record
  clear guest GC roots
  state = Destroyed
```

Activity 销毁、Activity 重建和 UI 切后台都不能直接触发该路径。Session/VM
进程终止属于非正常进程死亡：可以释放资源，但不得伪造完整的 Service 销毁回调；
真实回调语义在 Guest 进程域实现后单独验收。

## 6. 组件解析与安全

### 6.1 显式 ComponentName

第一阶段支持：

- `intent.setClass/setClassName` 产生的显式组件；
- package 内相对类名 `.Service` 展开；
- Manifest 中的 `enabled`、`exported`、`permission`、`process`；
- 默认进程内的 Service。

解析失败返回 `null`/`false`，并记录明确诊断，不创建 Service。

### 6.2 隐式 Intent

后续阶段通过 Manifest `<intent-filter>` 解析 action/category/data。当前
`ServiceEntry` 尚未保留 service intent-filter 的动作集合，实施前必须补齐：

```text
ServiceEntry
  intent_filters[]
  foreground_service_type
  stop_with_task
  isolated_process
```

隐式解析未完成时返回未找到，不能只按类名猜测。

### 6.3 Permission

同 UID/同包的本地绑定可以判定为已授权。跨 UID 调用必须先解析 caller package、
uid 和 service 声明 permission，再调用 PackageManager 权限面。

当前 `checkCallingPermission` 恒返回 GRANTED 只适用于同包兼容路径；Service
Binder 进入下一阶段后必须替换为 transaction identity 感知的检查。

## 7. Binder 与调用身份

### 7.1 本地 Binder

`onBind` 返回 guest `IBinder` 对象后：

1. 保存 binder 与 ServiceRecord 的关联；
2. `onServiceConnected` 传递同一对象；
3. `transact` 的本地路径调用 `onTransact`；
4. `linkToDeath` 保存 recipient；
5. Service/Binder 销毁时派发 `binderDied`；
6. `onServiceDisconnected` 与 `binderDied` 按 AOSP 语义区分。

### 7.2 TransactionContext

每次 Binder transaction 建立：

```text
TransactionContext
  caller_pid
  caller_tid
  caller_uid
  caller_package
  caller_user
  caller_sdk
```

`Binder.getCallingPid()`、`Binder.getCallingUid()`、`checkCallingPermission`
必须读取当前 transaction context，而不是固定返回当前 Guest 进程或 0。

### 7.3 进程边界

当前 VM 只有一个 Guest 进程，Manifest 的 `android:process=":bound"` 尚未执行。
因此第一阶段不能宣称支持真实独立进程；推荐行为是：

- 默认进程 Service 完整支持；
- 非默认进程组件在能力查询和诊断中标记为 `process-domain-unsupported`；
- 不把两个 Service 的静态字段误认为跨进程隔离；
- `ServiceInfo.processName` 仍保留 Manifest 值，但实际执行记录必须注明
  `execution_domain=default`。

真正的独立 Guest 进程需要独立 VMState、ClassLoader、Heap、静态字段、
ServiceRuntime、BinderDomain 和进程死亡通知，规划在 Guest Process Domain
阶段，不塞进当前单进程 ServiceRuntime 中。

## 8. 前台服务

第一阶段先完成 Guest 侧状态和宿主通知投影：

```text
startForegroundService
  -> create/start service
  -> foreground_required = true

Service.startForeground(id, notification)
  -> foreground = true
  -> store notification id/object
  -> notify ForegroundBridge

Service.stopForeground(flags)
  -> update removal/detach state
  -> notify ForegroundBridge
```

必须补充常量：

- `Service.START_STICKY`
- `Service.START_NOT_STICKY`
- `Service.START_REDELIVER_INTENT`
- `Service.START_STICKY_COMPATIBILITY`
- `Service.STOP_FOREGROUND_REMOVE`
- `Service.STOP_FOREGROUND_DETACH`

`startForeground` 超时和 Notification 合法性需要单独测试。宿主通知使用现有
`NotificationBridge`，但 Guest Service 状态机不依赖宿主是否成功展示通知。

## 9. 线程、回调与重入

1. Service 创建、启动、绑定、解除绑定和销毁在 Guest main looper 串行执行。
2. `onStartCommand`、`onBind`、`onUnbind`、`onRebind`、`onDestroy`
   不跨线程并发。
3. Binder `onTransact` 在 Guest binder task 中执行，不阻塞 main looper。
4. `ServiceConnection` 回调使用调用方指定 executor；未指定时回到调用方 looper。
5. 回调期间不持有 native ServiceRuntime 锁调用 Guest Java 代码，防止重入死锁。
6. `startService`/`bindService` 在 Service 生命周期回调内重入时，记录 pending
   request，待当前回调返回后继续派发。

## 10. 所有权与清理

ServiceRuntime 归当前 session 所有：

```text
VM session create -> ServiceRuntime create
VM session close  -> detach all bindings
                  -> notify local binder death if graceful
                  -> release Service/Application/binder roots
                  -> clear records
```

必须避免：

- 文件级 static `ServiceRecord`；
- 跨 heap 保存裸 `VObject*`；
- 只 `heap->Pin` 不 `Unpin`；
- 删除 ServiceRecord 后仍保留 Binder DeathRecipient；
- Activity 的 Context 被 Service 长期持有。

Service 的 `mBase` 应使用 application context；`getApplication()` 返回创建
Application 时的实例，而不是绑定方 Activity。

## 11. 推荐文件结构

```text
app/src/main/cpp/framework/
  service_runtime.h
  service_runtime.cc
  service_record.h
  service_registry.cc
  service_lifecycle.cc

app/src/main/cpp/core/
  framework_service_api.cc      # Context/Service intrinsic 适配

app/src/main/cpp/binder/
  guest_binder_domain.cc        # 替换当前空文件
  binder_identity.h
  binder_death.cc

app/src/main/cpp/bridge/
  service_foreground_bridge.*   # 前台通知投影

runtime-libs/src/main/java/android/
  app/Service.java              # 仅必要 Java 公共面/常量（如当前仍由 builtin 提供则不重复）
  content/ServiceConnection.java
  os/IBinder.java
```

实际搬文件前先冻结现有 intrinsic 签名和 target-app 行为；不能用一次大规模目录
搬迁混合语义修复。

## 12. 实施顺序

### 阶段 S0：隔离与测试骨架

1. 新建 per-session ServiceRuntime，删除 `LocalServiceRegistry()` static map；
2. 将 start/bind 都改为查询同一 ServiceRecord；
3. 建立 `service_smoke`/`service_tests.sh`；
4. 保留现有 target-app 启动路径，先证明无回归。

通过条件：同一 Service 的 start/bind 共享实例，session 清理无悬挂引用。

### 阶段 S1：started service

1. startId、start flags、last start mode；
2. `stopService`、`stopSelf`、`stopSelfResult`；
3. `onDestroy` 和重新启动；
4. `START_*` 常量与返回值。

通过条件：start/stop 状态机与 onCreate/onStartCommand/onDestroy 次数精确匹配。

### 阶段 S2：bound service

1. `BIND_AUTO_CREATE`；
2. 多 connection、unbind、onUnbind/onRebind；
3. started+bound 联合存活；
4. binder 缓存、连接失败和 callback executor。

通过条件：连接、解除绑定、重绑定和服务销毁顺序与 AOSP 一致。

### 阶段 S3：Binder identity 与 death

1. TransactionContext；
2. Binder calling pid/uid/permission；
3. linkToDeath/unlinkToDeath；
4. onServiceDisconnected/binderDied。

通过条件：本地 Binder 身份和死亡通知可测试、无固定假值。

### 阶段 S4：前台服务与宿主通知

1. startForegroundService/startForeground/stopForeground；
2. foreground timeout；
3. NotificationBridge 投影；
4. Session 结束清理。

通过条件：前台状态、通知 ID、移除/保留 flag 与宿主通知一致。

### 阶段 S5：Guest Process Domain

独立 VM/ClassLoader/Heap/ServiceRuntime/BinderDomain，对应 Manifest
`android:process`。该阶段完成前，不为 `:bound` 伪造跨进程隔离。

## 13. 测试矩阵

### 13.1 Host service smoke

| 测试 | 断言 |
| --- | --- |
| manifest service resolve | name/process/permission/exported/enabled 正确 |
| start singleton | 两次 start 只有一个实例、一次 onCreate |
| start IDs | 每个请求唯一、单调递增、按 Service 记录归属 |
| stopService | 停止 started，onDestroy 一次 |
| stopSelf older id | 旧 startId 不停止新启动 |
| stopSelfResult | 返回当前 last startId 是否触发停止 |
| bind without auto create | 未运行 Service 返回 false |
| bind with auto create | onCreate/onBind/onServiceConnected 一次 |
| multi bind | 多 connection 共享实例和 binder |
| unbind | onUnbind 一次，onDestroy 的时机正确 |
| rebind | onRebind 一次，不重复 onCreate/onBind |
| started+bound | 两个释放条件都满足后才销毁 |
| foreground | startForeground/stopForeground 状态正确 |
| session teardown | records/roots/connections 归零 |

### 13.2 Binder smoke

| 测试 | 断言 |
| --- | --- |
| transact | 返回 reply 和 transaction code |
| caller identity | caller pid/uid/package 来自 TransactionContext |
| same UID permission | service permission 判定 GRANTED |
| denied permission | 非授权 caller 得到 SECURITY 错误 |
| death | Service/Binder 销毁后 binderDied 一次 |
| disconnect | onServiceDisconnected 与 binderDied 不混淆 |

### 13.3 target-app 设备 fixture

现有 fixture 需要从“存在类但未执行”升级为可计分设备轮次：

- `RuntimeService`：started service、startId、stop/restart；
- `RuntimeBoundService`：多客户端、onUnbind/onRebind、Binder.onTransact；
- `RuntimeBindingFixture`：connect/disconnect、death、调用身份；
- `android:process` 测试单独标记为 Process Domain，不在单进程阶段伪造通过。

## 14. 验收标准

第一阶段完成必须同时满足：

1. `startService`、`stopService`、`bindService`、`unbindService` 不再为空实现。
2. 一个 Service 在 active session 内始终只有一个实例。
3. 生命周期回调次数和顺序通过 host/device 测试。
4. Activity 退出/重建不会销毁独立运行的 Service。
5. 最后一个 binding 移除且未 started 时正确销毁。
6. ServiceRecord/GC root/Binder death 在 session 清理后归零。
7. `BIND_AUTO_CREATE`、`stopSelfResult`、`onRebind` 有负向与正向测试。
8. 不支持的隐式绑定/独立进程返回失败或明确 unsupported，不静默成功。
9. 现有 VM、UI bridge、target exam 既有轮次不回归。
10. Lint、debug/release 构建、ASAN/hygiene 测试保持通过。

## 15. 风险与决策

| 决策 | 原因 |
| --- | --- |
| ServiceRuntime 必须 per-session | 避免跨 heap 裸指针和跨应用状态污染 |
| start 与 bind 共享 ServiceRecord | 与 AOSP 单实例语义一致 |
| 先默认进程，后 Process Domain | 真正的进程隔离需要独立 VM/Heap/BinderDomain |
| 不使用宿主 Android Service 代替 Guest Service | Guest 静态字段、Application 和 Binder 必须仍在 Guest 运行时内 |
| 不使用空 `onDestroy`/假 `startForeground` 过验收 | 会掩盖真实生命周期缺口 |

主要风险：

- Guest main looper 与 Binder worker 的重入顺序复杂；
- Service callback 可能在 native host 回调线程触发；
- 多进程阶段会触及 ClassLoader/static/GC 的全局假设；
- 前台通知桥和 Guest 生命周期失败必须分别可诊断。

