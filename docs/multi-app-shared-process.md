# 共享父进程的多 App 任务与 VM PID/UID 身份方案

> 状态：已采用
>
> 范围：一个 Android 宿主进程内运行多个 Guest App task；不同 App 可以显示不同的
> Guest PID/UID，Guest 侧只能看到 VM 身份；它们在 Android OS 层仍然属于同一个
> 真实父进程和宿主 UID。

## 1. 设计结论

最终方案不把每个 Guest APK 拆成独立 OS 进程，也不再规划 native worker 进程、
Service 进程或 per-App 进程池。

```text
com.dexvm.host / MainActivity 进程
Android 实际父进程 PID：P（所有 Guest App 共用）
  ├── MainActivity / Host UI
  ├── McpServerService / Host 管理控制面
  └── Guest VM Runtime
        ├── VM init / Guest parent PID：10000
        ├── Guest App A task
        │     Guest 显示 PID：10001
        │     Guest PPID：10000
        │     Guest UID：10000
        │     ClassLinker + Heap + VMState + GuestTask
        └── Guest App B task
              Guest 显示 PID：10003
              Guest PPID：10000
              Guest UID：10001
              ClassLinker + Heap + VMState + GuestTask
```

采用的是：

- 单个真实 Android 父进程，A/B 共用同一个 OS PID；
- 单个 `MainActivity`；
- 宿主只有一个 Guest View 物化显示槽，同一时刻只显示 active task；
- 不为 Guest 创建 Activity；
- 不为 Guest 创建 Service；
- `McpServerService` 继续作为 Host 管理控制面；
- 每个 Guest App 使用独立 VM 状态和执行线程；
- A/B 可显示不同的 Guest PID，但该 PID 只是 VM 分配的虚拟身份；
- A/B 拥有不同的 VM UID；该 UID 不改变宿主文件权限；
- Guest 的父进程是 VM init `10000`，不是 Android 宿主进程 PID；
- 不提供 OS 级进程拆分，也不把“显示不同 PID”描述成真实进程隔离。

Guest 的 `Process.myPid()/myUid()`、`Os.getpid()/getppid()/getuid()`、native
`getpid()/getppid()/getuid()`、`fork()/waitpid()` 和 `/proc/self/status` 使用
同一套 VM PID/UID 身份。`/proc/self/stat`、task `stat/status` 以及
`NSpid/NSpgid/NSsid` 也使用对应的 VM PID/TID、PGID 和 session ID。Android
宿主 PID/UID/PGID 不会从这些 Guest Android/native 身份面暴露。

从 Android `ps`、宿主侧 `/proc` 或宿主 `::getpid()` 观察，A/B 仍运行在同一个
Android 父进程中；这是 Host 观测面，不是 Guest 观测面。

“同时打开多个 App”表示多个 VM task 可以同时保留运行状态，不表示分屏，也不
表示多个 Guest View 树同时物化。未显示的 task 继续执行和维护自己的状态；切回
时先清空当前物化器，再从目标 task 请求 full snapshot。

## 2. PID / UID 语义

需要区分真实 Android 身份和 VM 身份：

| 名称 | 来源 | 用途 |
| --- | --- | --- |
| Android 父进程 PID | 实际 `::getpid()`，A/B 相同 | Android OS 和宿主使用的真实进程身份 |
| VM init PID | 固定 `10000` | Guest App 的虚拟父进程 |
| Guest App PID | `AppProcessManager::native_pid`，A/B 不同 | `Process.myPid()`、`Os.getpid()`、SO `getpid()`、`/proc/self/status` |
| Guest fork 子 PID | `AppProcessManager::AllocateChildPid()` | Guest `fork()`/`waitpid()` 看到的逻辑子进程 ID |
| Guest UID | `AppProcess::native_uid`，A/B 不同 | `Process.myUid()`、`Os.getuid()`、SO `getuid()`、`/proc/self/status` |

`AppProcess::id` 是 Host/JNI 路由 task 使用的内部 ID，与 Guest 显示 PID
`AppProcess::native_pid` 不是同一个字段；不要用测试页中的 PID 调用
`nativeSetActiveAppProcess()` 或 `nativeStopAppProcess()`。

分配规则：

```text
Android 实际父进程 PID = P

App A Guest parent = 10001
App B Guest parent = 10003
App A Guest uid    = 10000
App B Guest uid    = 10001
App A Guest ppid   = 10000
App B Guest ppid   = 10000
App A Guest child  = 10002
App B Guest child  = 10004
App A child ppid   = 10001
App B child ppid   = 10003
```

`AppProcess::id` 和 Guest PID 使用不同计数器；Guest 父 PID 与 fork 子 PID
共用 `native_pid` 计数器，保证当前 VM 生命周期内不重复。Guest native `fork()`
会创建真实宿主子进程用于测试，Guest runtime 的 `waitpid()` 会把逻辑子 PID
映射回宿主子进程并完成回收。

PID 与 UID 属于不同命名空间，数值可以相同。例如 App A 的 UID 为 `10000`，
同时 VM init 的 PID 也是 `10000`，两者没有关联。

同一 APK 在 VM 生命周期内停止后重新打开时保留原 Guest UID；PID 是进程身份，
重新启动时分配新值。这接近 Android “UID 属于包、PID 属于进程实例”的行为。

该映射不是完整 OS PID namespace，也不会改变 Android 的真实进程表。不能把
Guest PID 直接交给宿主 Android API、宿主 `kill/waitpid` 或宿主
`/proc/<pid>`。Guest runtime 在 `kill()`/`waitpid()` 内部把当前 App 的逻辑子
PID 映射到真实宿主子进程；映射只对创建该子进程的 AppProcess 可见。

Guest `kill()` 的正 PID 只有在属于当前 App 的 child map 中才会转发给宿主
`kill()`。未知正 PID 返回 `-1/ESRCH`，不会回落到宿主进程或另一个 Guest App
的 child map。信号目标为当前 Guest PID 或 `0` 时走 Guest signal dispatcher；
负 PID 表示 Guest process group，只匹配当前 App 的虚拟组；没有成员时返回
`-1/ESRCH`，不会向共享 Android process group 发送信号。

`waitpid(child_pid)` 只接受当前 App map 中的正 PID。`waitpid(-1)` 和 `wait()`
逐个检查当前 App 的 child map，支持 `WNOHANG`、停止和继续等待，不会使用宿主
全局 `wait(-1)` 去回收另一个 Guest App 的子进程。`waitpid(0)` 匹配当前 Guest
PGID，`waitpid(-pgid)` 匹配指定虚拟组，同样只遍历当前 App 的 child map。
`WUNTRACED`/`WCONTINUED` 返回的 STOPPED/CONTINUED 事件不会释放 child map；
只有 `WIFEXITED` 或 `WIFSIGNALED` 的最终终止事件才回收 PID/PGID/session 映射，
因此 Stop 后仍可继续发送 `SIGCONT` 或再次等待。

每个 AppProcess 以 Guest PID 作为初始 PGID；fork 子进程继承该组。
`getpgrp()`、`getpgid()` 和 `setpgid()` 只操作当前 App 的虚拟组成员。将子进程
的 PGID 设置为自身 PID 可以建立子进程组，之后 `kill(-child_pgid)` 和
`waitpid(-child_pgid)` 只影响该组。该 PGID 不改变宿主进程组，也不能用于宿主
`kill`。`getsid()` 同样使用从 App 初始 Guest PID 继承的 VM session ID。

### 2.1 必须明确的限制

Guest PID 不是 Linux OS PID：

- A/B 的真实 Android 父进程 PID 相同；
- 不进入系统全局 PID namespace；
- 不能用 `kill -9 10001` 杀死该 App；
- 不影响 Android ActivityManager 进程管理；
- Java `android.os.Process.myPid()` 返回当前 App 的 Guest PID；
- Java `android.os.Process.myUid()` 和 `Os.getuid()` 返回当前 App 的 Guest UID；
- Java `android.system.Os.getppid()` 和 Guest native `getppid()` 返回 `10000`；
- native `fork()` 子进程的 `getppid()` 返回对应 App 的 Guest PID；
- native `getuid()/geteuid()` 和 fork 子进程继承当前 App 的 Guest UID；
- native `kill()` 能把当前 App 的逻辑子 PID 转发到对应宿主子进程；
- native `kill(self/0/-pgid)` 在 Guest 线程组内选择一个未被屏蔽的接收线程；
- native `tgkill(tgid, tid)` 只接受当前 VM TGID 和有效 Guest TID，失败返回
  `-1/ESRCH` 或 `-1/EINVAL`；
- `SIGKILL` 不进入 Guest handler/mask，直接终止当前 VM 线程组中的全部
  GuestThread；
- `SIGSTOP` 在当前执行边界暂停整个 Guest 线程组，`SIGCONT` 唤醒全部线程；
  宿主控制面可通过 runtime 的 process-signal 入口发送 Continue；
- `sigwaitinfo/sigtimedwait` 将 siginfo 写入调用方的结果指针；超时返回
  `-1/EAGAIN`；`sigsuspend` 临时替换 mask，投递后恢复原 mask 并返回
  `-1/EINTR`；
- native `getpgrp()/getpgid()/setpgid()` 使用 App 内虚拟 PGID；
- native `kill(-pgid)` 和 `waitpid(0/-pgid)` 只匹配当前 App 的虚拟组成员；
- 真实 fork 子进程拥有 VM 状态的进程内副本；子进程内部修改 PGID/session 不会
  反向同步到父 App 的管理表，父进程应通过 `setpgid(child_pid, ...)` 设置子组；
- `/proc/self/status` 的 `Tgid/Pid/PPid/Uid` 和 `NSpid/NSpgid/NSsid` 使用上述
  VM 身份；
- `/proc/self/stat` 的前六个字段使用 VM PID、command、state、PPID、PGID 和
  session；task `stat` 的首字段使用 Guest TID；
- `/proc/self/fd` 由 Guest 虚拟 FD 表生成，`getdents64`/`readlink`/`fstat`
  不打开或枚举宿主 fd；普通文件链接返回 Guest 路径，匿名 fd 返回
  `anon_inode:[guest_fd]`；
- `/proc/self/fdinfo/<n>`、`statx(/proc/self/fd/<n>)` 和通过
  `/proc/self/fd/<n>` reopen 同样使用 Guest fd/path/offset/flags，不读取宿主
  `fdinfo` 或宿主文件描述；
- `fcntl(F_GETFD/F_SETFD/F_GETFL/F_SETFL/F_DUPFD/F_DUPFD_CLOEXEC)` 按
  Android 命令号解释；Guest FD_CLOEXEC、O_NONBLOCK、O_APPEND 与 fdinfo
  同步，`F_DUPFD*` 返回不低于请求值的 Guest fd；
- `dup3` 只接受 Guest `O_CLOEXEC`，新 fd 的 cloexec 状态保存在 Guest FD 表；
- `SOCK_NONBLOCK/SOCK_CLOEXEC` 和 `pipe2` flags 会同步到 Guest FD 表；
  readlink 分别返回 `socket:[guest_fd]` 与 `pipe:[guest_fd]`；
- `accept4` 支持 `SOCK_NONBLOCK/SOCK_CLOEXEC`，accepted socket 的 flags、
  readlink 和 fdinfo 与连接 fd 保持一致；
- `poll` syscall 与 libc `poll` 将 Guest `pollfd` 转换为宿主 fd 后等待，
  再把 revents 写回 Guest；virtual fd 不进入宿主 poll 表；
- libc `send/recv/sendto/recvfrom` 走 Guest syscall FD 表，不在 ExternalCall
  中直接使用宿主 socket fd；
- `sendmsg/recvmsg` 解析 Guest `msghdr/iovec/cmsghdr` ABI，支持 scatter-gather
  和 `SCM_RIGHTS`；发送时 Guest fd 转宿主 fd，接收时宿主 fd 重新分配为 Guest fd；
- `sendmmsg/recvmmsg` 按 Guest `mmsghdr` 数组批量复用 msghdr/SCM_RIGHTS 转换，
  回写每条 `msg_len`，recvmmsg timeout 到期返回 EAGAIN；
- `epoll_create1/epoll_ctl/epoll_wait` 维护 Guest epoll 注册表，`epoll_event`
  使用 Android packed ABI；等待时才将 Guest fd 转成宿主 poll 表；EPOLLET
  按 fd readiness 边沿只返回一次，直到变为未就绪后再次触发；
- `select/pselect` 按 Guest fd_set 位图转换宿主 fd，返回时重建 Guest 位图并
  更新 select timeout；非空 pselect sigmask 明确返回 `ENOTSUP`；
- `eventfd/eventfd2` 使用共享 Guest 虚拟计数器，支持阻塞/非阻塞 Read、8 字节
  Write、EFD_SEMAPHORE、EFD_CLOEXEC，并接入 poll/select/epoll readiness；
- `timerfd_create/settime/gettime/read` 使用 Guest 虚拟 deadline；poll/select/
  epoll 会把最近的 virtual timer deadline 纳入宿主等待上限；
- `signalfd/signalfd4` 使用 Guest signal mask 与线程 pending 状态，Read 返回
  128 字节 `signalfd_siginfo`，非阻塞空读返回 EAGAIN，并接入 poll/select/epoll；
- VM UID 只用于 Guest 可观察身份，不提供独立文件权限或 SELinux 隔离；
- STDOUT/STDERR、signal 和宿主诊断桥仍不是独立的 OS 隔离边界；
- 不提供崩溃、OOM、FD、signal 或 SELinux 隔离；
- 同一父进程中任一致命错误仍可能影响所有 App。

对外描述不能写成“真进程隔离”，应写成：

```text
VM 内多 App task
Guest PID 区分显示
独立 VM heap/VMState
共享 Android 父进程
```

## 3. App task 所有权

宿主 Java 侧：

- `GuestAppTask` 引用 `ApkEntry`（APK、package、label 元数据），并保存
  `AppProcess::id`、窗口尺寸、状态和报告；
- `guestTasks` 以 APK 路径管理当前打开的 App；
- `activeTask` 指向当前选中的 VM task 和显示路由；返回桌面后它仍保留上一次
  选择，但 Guest View 不显示；
- 返回桌面只隐藏运行页，不停止 Guest VM；
- 点击桌面其他 App 会激活或创建对应 task；
- 长按运行中的 App 可选择停止。

Native 侧：

- `AppProcessManager` 管理一个进程内的多个 `AppProcess`；
- 每个 `AppProcess` 独立持有 `SessionState`；
- native 输入、frame、progress、starting window 和 snapshot 均按 App ID 隔离；
- `nativeSetActiveAppProcess()` 只切换 Host 当前前台路由；
- `nativeStopAppProcess()` 只对指定 task 请求取消，不终止共享 Android 进程。

## 4. 多 App VM 状态隔离

每个 Guest App 有独立的：

- DEX `Heap`；
- `InternTable`；
- `ClassLinker`；
- `VMState`；
- `GuestVmState`；
- Guest Application/Activity 生命周期；
- Looper / MessageQueue；
- 输入队列；
- frame / ViewPatch 队列；
- progress；
- starting window；
- last ViewSnapshot；
- native AArch64 address space、Guest TLS 和 fault scope。

framework 中原本是进程级单例的状态，按 VM App 工作线程使用
`thread_local` 或 AppProcess 字段隔离，包括：

- Resources / Context 当前快照；
- Dialog / Popup 登记表；
- scheduler backend；
- GC external roots；
- Guest thread/monitor 状态；
- UI bridge mirror；
- Host values。

## 5. Activity 生命周期

### 5.1 打开 App

```text
tap desktop tile
  -> 查找 GuestAppTask
  -> 不存在则创建
  -> 设置 activeTask
  -> viewport/orientation
  -> nativeRunAppProcess()
  -> Application/providers/Activity
  -> first frame
  -> Host View materialization
```

### 5.2 返回桌面

```text
Back
  -> showDesktop()
  -> activeTask 和 VM 保持运行
  -> frame/input queue 留在对应 AppProcess
```

### 5.3 切换 App

```text
open GuestAppTask B
  -> nativeSetActiveAppProcess(B.id)
  -> surfaceHost.clear()
  -> request full snapshot from B
  -> materialize B View tree
```

切回 A 时再次请求 full snapshot，避免把 A 的旧 patch 叠加到 B 的 View 树。

### 5.4 停止 App

```text
long press running app
  -> stop selected task
  -> nativeStopAppProcess(app_id)
  -> request Guest cancellation
  -> Guest lifecycle closes
  -> release frames / materializer / task
```

## 6. MCP 控制面

`McpServerService` 属于 Host 管理：

- 接收 MCP HTTP；
- 查询当前 active VM App；
- 启动或切换选中的 App，并停止当前 active VM App；
- 转发 input；
- 读取当前 materializer 的 UI/screenshot；
- 不持有 Guest VM pointer。

Guest task 本身不使用 Android Service。

## 7. 关键代码

| 文件 | 职责 |
| --- | --- |
| `MainActivity.java` | 桌面、task 选择、切换、停止、Host View |
| `GuestAppTask.java` | 单个 App task 元数据和运行状态 |
| `GuestSessionPump.java` | active app frame 拉取 |
| `GuestSurfaceHost.java` | Host View materializer、window size |
| `app_process_manager.*` | VM App ID、SessionState、flow、Guest parent/child PID 计数 |
| `device_exam.cc` | Guest PID/UID、VM parent PID 和 child PID 投影 |
| `framework_os.cc` | Java `Process` / `Os` 的 VM PID/UID 身份 |
| `native_runtime.*` | SO 生命周期、PID/UID/PGID、`fork/waitpid/kill` |
| `module_loader.cc` | Guest SO 的 `dlopen/dlsym/dlclose/dl_iterate_phdr` 与卸载 |
| `process_fs.cc` | `/proc` 身份和地址空间文档投影 |
| `external_call_*.cc` | libc、pthread、平台、时间、IO 和进程 ABI 分派 |

## 8. 测试 APK

用于 MuMu 验证的 A/B 测试 APK 属于本地验证夹具，不纳入仓库提交。测试 APK：

- 测试包 A：`com.dexvm.multi.a`
- 测试包 B：`com.dexvm.multi.b`

两者都包含 `libmultiprobe.so`，界面显示：

```text
Java Process.myPid
Java Os.getppid
Java Process.myUid
Java Os.getuid
SO parent PID
SO parent PPID
SO child PID
SO child PPID
SO parent / child UID
VM app process ID
VM parent process ID
VM UID
counter
```

MuMu 已验证结果：

| App | Process.myPid / SO PID | Os / SO parent PPID | SO child PID | SO child PPID | UID |
| --- | ---: | ---: | ---: | ---: | ---: |
| App A | 10001 | 10000 | 10002 | 10001 | 10000 |
| App B | 10003 | 10000 | 10004 | 10003 | 10001 |

在上表中 A/B 的编号不同、共享 VM init 父 PID，但 Android 看到的真实父进程仍
是同一个。测试页中的编号用于确认 Guest 身份没有串线，也不暴露宿主 PID。

验证项：

- A/B 可以同时打开；
- 返回桌面后仍显示 2 个运行中；
- 从桌面网格切回 A/B，编号保持不变；
- 两个 App 的计数互不影响；
- SO child 能被对应 Guest task 的 `waitpid()` 回收；
- `waitpid(-1)`/`wait()` 只选择当前 App child map 中的子进程；
- `waitpid(0/-pgid)` 只选择当前 Guest process group；
- `WUNTRACED` 观察到 STOP 后保留 child map，`SIGCONT` 后可继续 kill/wait；
- SO parent 能用 Guest child PID 调用 `kill()` 并终止对应宿主子进程；
- SO parent 能用负 Guest PGID 调用 `kill()` 并终止对应组成员；
- `tgkill` 使用 VM TGID/TID 校验，失败返回 libc 的 `-1 + errno`；
- `SIGKILL` 终止整个 Guest 线程组，不执行 Guest signal handler；
- `SIGSTOP` 会实际暂停 Guest 线程组，`SIGCONT` 后继续执行；
- signal wait 系列不会覆盖等 signal set，并正确实现 timeout/EINTR 返回；
- `Process.myPid()`、`Os.getpid()` 和 SO `getpid()` 返回相同 Guest PID；
- `Process.myUid()`、`Os.getuid()`、SO 父/子进程 `getuid()` 返回相同 Guest UID；
- App 和 SO 的 `getppid()` 返回 `10000`，fork 子进程返回对应 App PID；
- `/proc/self/status` 不包含真实 Android PID/UID/PGID；
- `/proc/self/stat` 与 task `stat` 不包含真实 Android PGID/session；
- `/proc/self/fd` 的文件编号和链接目标只来自 Guest FD 表；
- `fdinfo`、fd link stat 和 fd reopen 不暴露宿主 offset/flags/path；
- `fcntl/dup3` 使用 Guest 命令号、最小 fd 和 cloexec/status flags；
- socket/pipe 的 flags、readlink 和 fdinfo 只暴露 Guest 状态；
- `accept4` 返回的连接 fd 保留请求的 nonblock/cloexec；
- `poll` 和 socket send/recv helper 使用 Guest FD 与 Guest pollfd 布局；
- `sendmsg/recvmsg` 的 SCM_RIGHTS 只在 Guest FD 表内传号，不暴露宿主 fd；
- 批量消息收发使用 Guest mmsghdr 布局与 Guest FD；
- epoll 注册、data 和事件结果只使用 Guest fd；virtual fd 不进入宿主 epoll；
- EPOLLET 状态保存在 Guest epoll interest 中，不依赖宿主 epoll 实例；
- select/pselect 的 fd_set 和 timeout 不暴露宿主 fd 位图；
- eventfd 计数器不映射为宿主 fd，poll/select/epoll 直接读取 Guest 状态；
- timerfd 不需要宿主 fd 或宿主 timerfd，deadline/counter 均在 VM 内维护；
- signalfd 不读取宿主 signal fd，signal number/pid/uid 均由 VM 投影；
- Android 侧两个 Guest App 共享同一个真实父进程 PID。

## 9. 验收标准

### 9.1 功能

- 同时打开至少 A/B 两个 App；
- A/B 的 Guest 显示 PID 不同，但 Android 实际父进程 PID 相同；
- Java、native 和 `/proc` 的 Guest PID/PPID 映射一致；
- Java、native 和 `/proc` 的 Guest UID 映射一致；
- 切换后 task 状态保持；
- 停止一个 VM task 不销毁共享的 Android 父进程；
- `McpServerService` 仍可管理当前 active VM App；
- 宿主 Manifest 不为每个 Guest APK 注册独立的 Activity/Service。

### 9.2 状态

- A/B active App 切换后 frame/input 不串线；
- full snapshot 能重建当前前台 View；
- progress、starting window 不跨 App；
- native SO 的 parent/child PID 与 VM ID 显示正确。

### 9.3 非目标

以下不是本方案目标：

- OS 进程级隔离；
- App 崩溃互不影响；
- 独立 UID；
- PID namespace；
- ActivityManager Recents/task record 映射；
- native worker 进程或 Service 进程池；
- 让 A/B 拥有不同的 Android 实际父进程 PID。

## 10. 已知风险

| 风险 | 影响 | 当前处理 |
| --- | --- | --- |
| 同一父进程崩溃 | 所有 Guest task 一起结束 | 明确不是进程隔离 |
| PID 仅显示不同 | 第三方检查 `ps`/`/proc` 时仍看到同一父进程 | 文档明确边界，不宣称 OS 隔离 |
| Guest native fatal fault | 可能影响 Host | fault guard / 诊断 |
| 宿主 UID 相同 | 无文件权限隔离 | 列为非目标 |
| VM UID 仅投影 | Guest 看到独立 UID，但宿主文件权限仍按宿主 UID | 文档明确不宣称 UID 隔离 |
| 多次切换 frame patch | 可能串线 | switch 时 clear + full snapshot |
| 后台任务持续占资源 | CPU/内存增长 | 长按停止 task |
| 全局单例遗漏 | App 间状态污染 | thread_local/AppProcess migration |

## 11. 命令

构建：

```bash
./gradlew :app:assembleDebug :target-app:assembleDebug
```

VM task/PID 隔离测试：

```bash
./tools/app_process_manager_tests.sh
```

架构边界：

```bash
./tools/architecture_boundaries.sh
```
