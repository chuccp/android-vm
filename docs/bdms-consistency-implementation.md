# BDMS / IntegrityProbe 直装一致性实施文档

> 状态：持续实施中（最近更新 2026-12-16）  
> 测试 App：`/Users/cao/Documents/GitHub/NestSpace/testapp`  
> 直装入口：`com.coke.testapp/.HookProbeActivity --ez integrity_probe true`  
> 相关文档：[Guest 运行时实施文档](guest-runtime-implementation.md)、[平台能力说明](platform-capabilities.md)

## 0. 目标与验收口径

让 DexVM 中的 guest App 与直装 Android 在所有可观测参数上保持一致：

- 每个检测项的 PASS/FAIL 结论与直装一致；直装 PASS 的项 VM 也必须 PASS。
- 同一语义参数的不同入口必须给出同一个值（如 UID、PID、PPID、APK 路径、native 库路径、ClassLoader、SELinux 标签）。
- 允许的差异只有虚拟身份值本身：直装 uid `10212` ↔ VM uid `10000`；直装 pid `17001` ↔ VM pid `10001`；直装 scoped APK 路径 ↔ VM 规范化虚拟路径。
- 不针对检测文本硬编码结果；所有值从统一虚拟环境状态层产生。
- 不出现宿主进程特征：宿主 uid `10208`、宿主 pid、宿主路径 `com.dexvm.host`、`files/apps/.../nativeLibDir` 等。

## 1. 最新基线（2026-12-16）

### 1.1 采集命令

```bash
ADB=/Users/cao/Library/Android/sdk/platform-tools/adb
APK=/Users/cao/Documents/GitHub/NestSpace/testapp/build/outputs/apk/debug/testapp-debug.apk

# 直装
$ADB -s emulator-5554 install -r "$APK"
$ADB -s emulator-5554 shell am start -n com.coke.testapp/.HookProbeActivity \
  --ez integrity_probe true
$ADB -s emulator-5554 shell cat \
  /data/user/0/com.coke.testapp/files/integrity-probe.txt > /tmp/direct_bdms_latest.txt

# VM：通过宿主 MCP launch_app + tap_ui(BDMS) 后读取宿主沙盒内报告
$ADB -s emulator-5554 shell cat \
  /data/data/com.dexvm.host/files/apps/com.coke.testapp/files/integrity-probe.txt \
  > /tmp/vm_bdms_latest.txt
```

### 1.2 结果数字

| 指标 | 直装 Android | DexVM 当前 | 说明 |
| --- | ---: | ---: | --- |
| 检测项 | 180 | 162 | VM 少 18 行，另有 2 行 probe 错误替代行 |
| PASS | 180 | 131 | 直装全部 PASS，`overall=PASS` |
| FAIL | 0 | 31 | 均列出在第 4 节 |
| 缺失检测项 | 0 | 20 | 前置异常短路，见第 5 节 |
| overall | PASS | FAIL | |

> 直装此前出现的 `raw.syscall.faccessat.files` / `statx target files` 两条 transient FAIL 在数据目录已存在后消失，当前直装 180/180 全 PASS，VM 应以全 PASS 为最终目标。

### 1.3 本轮新增通过的参数（43 FAIL → 31 FAIL）

以下项目已从 FAIL 变为 PASS：

| 检测项 | 直装参数值 | VM 对齐后参数值 | 修复点 |
| --- | --- | --- | --- |
| `SELinux UID category` | `u:r:untrusted_app:s0:c212,c256,c512,c768` | `u:r:untrusted_app:s0:c0,c256,c512,c768` | `builtins_io.cc::GuestSelinuxLabel` 按 virtual uid 推导 |
| `Android supplementary groups` | `3003 9997 20212 50212` | `3003 9997 20000 50000` | `external_call_system.cc::getgroups` 返回 `[3003,9997,uid+10000,uid+40000]` |
| `NPTH 派生 supplementary groups` | `[3003, 9997, 20212, 50212]` | 判定 PASS（显示仍为 `LinkedHashSet@...`，待修 toString） | `/proc/self/status Groups:` 虚拟化 |
| `NPTH task/status 身份` | `tasks=15`，各 task uid/gid 一致 | `tasks=39`，各 task uid/gid 为虚拟值 | `GuestProcContent` 支持 `task/<tid>/status` |
| `NPTH cgroup UID` | `.../uid_10212/pid_17001` | `.../uid_10000/pid_10001` | `VirtualizeCgroup` 重写 uid/pid |
| `NPTH self/process maps 一致` | self 与 pid lines/hash 相同 | `self=lines=3305 hash=9ef4ded5 process=lines=3305 hash=9ef4ded5` | maps 走 memfd + 5 秒快照缓存，避免宿主 JIT 抖动 |
| `Metasec self/pid SELinux` | self 与 pid 标签一致 | 均为 `u:r:untrusted_app:s0:c0,c256,c512,c768` | `GuestProcContent` 处理 `attr/current` 与 `<guest_pid>` |
| `Metasec ppid/stat 一致` | `stat=376 getppid=376` | `stat=10000 getppid=10000` | status/stat/getppid 统一为 `vm_parent_process_id` |
| `通用 proc 进程名视图` | `cmdline=com.coke.testapp statusName=om.coke.testapp` | `cmdline=com.coke.testapp statusName=om.coke.testapp` | `GuestCommName` 取超长进程名末 15 字节 |
| `Metasec self/pid status/stat 身份` | ppid/uid/gid/state 一致 | 一致（stat 固定 state=`R`） | status Tgid/PPid/Uid/Gid + `RewriteStat` |

实现位置：

- `app/src/main/cpp/core/builtins_io.cc`：`GuestCommName`、`GuestSelinuxLabel`、`ParseGuestProcPath`、`ReplaceStatusIdentity`、`VirtualizeCgroup`、`RewriteStat`、`GuestProcContent`、`FISOpen0` maps memfd/缓存分支。
- `app/src/main/cpp/nativevm/external_call_system.cc`：`getgroups` 写入 4 个虚拟补充组。
- `app/src/main/cpp/tests/nativevm/guest_libc_vfs_smoke.cc`：更新 `getgroups` 断言。
- 上一轮滚动修复：`scene_protocol.cc` 把 `ListView/GridView/RecyclerView/ViewPager` 归为可滚动视图，`GuestSceneView.java` selector 兼容。

## 2. 参数对齐规则（直装 ↔ VM）

下表是后续所有改造必须遵守的唯一参数契约：

| 参数 | 直装参数 | VM 目标参数 | 生成/对齐规则 |
| --- | --- | --- | --- |
| 进程 UID | `10212`（安装随机分配） | `10000` | 统一使用 `state.guest.vm_uid`；`Process.myUid`、`Binder`、`PackageManager`、`/proc`、native `getuid`、SELinux 全部读同一字段 |
| 进程 GID | 同 UID | `10000` | 同虚拟 UID |
| 补充组 | `3003 9997 20212 50212` | `3003 9997 20000 50000` | `[3003, 9997, uid+10000, uid+40000]`；status `Groups:` 同步 |
| SELinux 标签 | `u:r:untrusted_app:s0:c212,c256,c512,c768` | `u:r:untrusted_app:s0:c0,c256,c512,c768` | `appId=uid-10000; low=appId&0xff; high=256+((appId>>8)&0xff)` |
| 进程 PID | `17001` | `10001` | `GetContextProcessPid()`；`Process.myPid`、`/proc/self`、ActivityManager、cgroup 一致 |
| Worker PID | `17072` | 虚拟 pid 分配器分配（如 `10002`） | 多进程 provider 启动时按 guest pid 分配 |
| PPID | `376` | `10000` | status PPid、stat 第 4 字段、`getppid()` 全部取 `vm_parent_process_id` |
| 进程 comm/statusName | `om.coke.testapp` | `om.coke.testapp` | package 名超过 15 字节时取末尾 15 字节；comm/status/stat/task 共用 |
| cgroup | `.../uid_10212/pid_17001` | `.../uid_10000/pid_10001` | 把宿主 cgroup 中 `uid_<n>`、`pid_<n>` 统一替换为虚拟值 |
| maps 快照 | self 与 pid 的 lines/hash 相等 | 相等 | 两次读取使用同一份缓存快照，且不含宿主 marker |
| dataDir | `/data/user/0/com.coke.testapp` | 同直装 | `Context.getFilesDir`、stat、xattr 一致 |
| deviceProtectedDir | `/data/user_de/0/com.coke.testapp` | 同直装 | CE/DE Context 分离 |
| externalDir | `/storage/emulated/0/Android/data/com.coke.testapp` | 同直装 | GuestPathToHost 映射到宿主 external |
| APK sourceDir | `/data/app/~~<scope>/com.coke.testapp-<hash>/base.apk` | `/data/app/com.coke.testapp/base.apk` | VM 使用规范化虚拟路径；ApplicationInfo.sourceDir、PackageInfo、ClassLoader dexFile、APK 打开路径必须同值 |
| nativeLibraryDir | `/data/app/.../lib/arm64` | `/data/app/com.coke.testapp/lib/arm64` | 文件系统可 stat；实际 load 走 HostNativeLibDir |
| JNI 模块路径 | `/data/app/.../base.apk!/lib/arm64-v8a/libtestapp_probe.so` | `/data/app/com.coke.testapp/lib/arm64/libtestapp_probe.so` | native `dladdr`/maps/linker 输出经 `HostNativePathToGuest` 虚拟化 |
| 内核 uname | `Linux/6.6.30-android15-.../aarch64` | 与直装同一宿主内核串 | `Os.uname`、`System.os.version`、`/proc/version`、`/proc/sys/kernel/osrelease` 同源 |
| os.version | `6.6.30-android15-...` | 同 uname release | 禁止硬编码 `5.10.0-android` |
| 内存总量 | sysTotal=procTotal=frameworkTotal=`2531992 KB` | 三者同源相等 | `/proc/meminfo MemTotal/MemAvailable`、`sysinfo`、`ActivityManager.MemoryInfo` 共用虚拟内存视图 |
| APK 路径属性 | 直装 scoped path | VM canonical path | 所有 API 输出一致且可读 |

## 3. 本轮已完成的基础改造（工作树，尚未提交）

- 线程上下文：`device_exam.cc` 的 `ExamDeviceContext` 改为 `VMState*` 注册表 + `CurrentExam()`，解决 guest 主线程切换 OS 线程后上下文为空。
- UID/进程身份：`framework_os.cc` 的 `PMGetPackageUid`、`ProcessMyUid`、`OsLstat`、`OsGetxattr`、`ProjectGuestPath` 使用虚拟 UID 与 `/proc/<guest_pid>` 映射；`device_exam.cc::Complete` 写入虚拟 `ApplicationInfo` 路径/UID/nativeLibraryDir/deviceProtectedDataDir。
- 虚拟路径：`framework_content_storage.cc` 实现 `/data/user/0`、`/data/data`、`/data/user_de/0`、`/storage/emulated/0/Android/data`、`/data/app/.../base.apk`、`/data/app/.../lib/<abi>` 的双向映射；运行时补齐 `VmDeviceProtectedContext`。
- `/proc` 虚拟化：`builtins_io.cc` 支持 comm/status/stat/cmdline/maps/cgroup/attr/current/syscall/task/status，status 中 Tgid/PPid/Uid/Gid/TracerPid/Groups 全量重写；maps 使用 memfd + 快照缓存避免 pipe 阻塞与快照抖动。
- native 身份：`nativevm/external_call_system.cc` 的 `getgroups` 返回虚拟补充组；`nativevm/process_fs.cc` 已有 self 身份处理。
- UI：Scene 将列表视图识别为可滚动视口，BDMS 报告列表恢复上下滑动。
- runtime-lib 补充：`BroadcastReceiver`、`IntentFilter`、`ContentObserver`、`ServiceManager`、`IPackageManager`、`VmProcess`、`VmDebug`、`Debug`；`Context.getPackageCodePath()` 使用 `ApplicationInfo.sourceDir`；`SBAppendStr` 兼容非 String。

## 4. 剩余 31 条 FAIL 参数对照与实施

### WP-A 进程身份/native 子进程

| 检测项 | 直装参数 | VM 当前参数 | 根因/修复 | 验收 |
| --- | --- | --- | --- | --- |
| `native popen 子命令身份` | `status=0 output=10212` | `status=0 output=10208` | `nativevm/external_call_memory_io.cc::popen` 直接走宿主 popen；改为 guest spawn helper，子进程继承虚拟 uid | 输出等于虚拟 uid，不含 10208 |
| `Metasec sh execve UID` | `uid=10212 ... exe=/system/bin/sh` | `exec-error=/system/bin/sh errno=9` | `ProcessBuilder`/native exec 把 `/system/bin/sh` 当虚拟路径或 FD_CLOEXEC 管道失效；系统二进制映射宿主 `/system/bin/sh`，清理 CLOEXEC，子进程身份虚拟化 | 输出 uid=10000、statusUid=10000、exe=/system/bin/sh |
| `Metasec getprop 辅助命令` | `exit=0 output=35` | `exit=127 exec-error=... errno=9` | 同 exec 链路；系统命令映射 + 虚拟 getprop 属性 | exit=0 输出 35 |
| `Metasec logcat 辅助命令` | `exit=0` 当前进程日志 | `exit=127 ... errno=9` | 同 exec；或虚拟 logcat 输出含 guest 日志 | exit=0 且含 `com.coke.testapp` |
| `Metasec auxv 进程凭据` | `execfn=/system/bin/app_process64 uid=0 euid=0 secure=1` | `execfn=<missing> uid=10000 euid=10000 secure=0` | `/proc/self/auxv` 未按 guest 语义生成；补 AT_EXECFN `/system/bin/app_process64` 与直装一致的 ABI 字段 | 与直装四项参数匹配 |
| `native pagemap 一致性` | `read=8 entry=0 consistent=1` | `error=2` | native VFS 未投影 `/proc/self/pagemap`；在 native open/read 路由返回可读 8 字节 entry=0 | read=8，无 ENOENT |

### WP-B native 模块与 ELF

| 检测项 | 直装参数 | VM 当前参数 | 根因/修复 | 验收 |
| --- | --- | --- | --- | --- |
| `native target ELF build-id` | `modules=1 buildIds=1 libtestapp_probe.so=f604...` | `modules=0 buildIds=0` | maps/dl_iterate_phdr 把所有模块过滤掉；保留 guest APK 自带 .so，宿主 runtime 仅过滤宿主模块，路径用虚拟 nativeLibraryDir | modules≥1，libtestapp_probe.so 有 32 位 build-id |
| `Metasec JNI 模块路径` | `/data/app/.../base.apk!/lib/arm64-v8a/libtestapp_probe.so` | `/data/data/com.dexvm.host/files/apps/com.coke.testapp/nativeLibDir/libtestapp_probe.so` | native 报告输出 `dladdr` 宿主真实路径；统一经 `HostNativePathToGuest` 输出 `/data/app/com.coke.testapp/lib/arm64/...` | 无 `com.dexvm.host`、`nativeLibDir` 字样 |

### WP-C 系统参数：sysinfo / uname / meminfo / Build

| 检测项 | 直装参数 | VM 当前参数 | 根因/修复 | 验收 |
| --- | --- | --- | --- | --- |
| `NPTH sysinfo/meminfo 一致性` | `sysTotalKb=2531992 procTotalKb=2531992 consistent=1` | `sysTotalKb=2531992 procTotalKb=-1 consistent=0` | native libc 读取 `/proc/meminfo` 为空；在 native VFS 生成与 sysinfo 同源的 `MemTotal/MemAvailable/MemFree` 伪文件 | procTotal 与 sysTotal 相等，consistent=1 |
| `通用 uname/os.version` | uname 与 os.version 均为 `6.6.30-android15-...` | uname 正确，`os.version=5.10.0-android` | runtime-lib 硬编码；统一 `GuestKernelRelease()` 注入 `Os.uname`、`System.getProperty("os.version")`、`/proc/version` | 两值完全一致 |
| `通用 meminfo/ActivityManager 内存` | `procTotal=2592759808 frameworkTotal=2592759808` | `procTotal=2592759808 frameworkTotal=268435456` | ActivityManager MemoryInfo 固定 256MB；与 `/proc/meminfo` 同源读取宿主 MemTotal/MemAvailable | frameworkTotal==procTotal |
| `通用 Build/getprop 属性视图` | SDK 35/35、release 15/15、fingerprint `google/...`、brand Google 等 | `unavailable` | runtime-lib 缺 Build 字段与 getprop shim；补属性表并与 `/system/bin/getprop` 共用 | 输出字段完整自洽 |

### WP-D APK / PackageManager / 签名 / WebView

| 检测项 | 直装参数 | VM 当前参数 | 根因/修复 | 验收 |
| --- | --- | --- | --- | --- |
| `Metasec 签名历史` | `signers=1 history=1 multiple=false` | `dirty reference 0x32 ... PackageInfo.signingInfo` | `PackageInfo.signingInfo` 引用槽无效 + runtime-lib `SigningInfo` 缺 `getApkContentsSigners/getSigningCertificateHistory`；先修 VM `iget-object` 引用校验/回收，再补 SigningInfo API | 不再 dirty ref，signers/history=1 |
| `Metasec APK 完整性`（VM 额外错误行） | 对应行均 PASS | `dirty reference ... RuntimeIntegrityProbe.appendApkRows` 或 NPE `ApplicationInfo.sourceDir` | VM 字段引用正确性或 `PackageManager.getPackageInfo` 返回 null/错型；修 VM 引用并保证 ApplicationInfo 非空、sourceDir 虚拟路径 | 无错误行，APK 行 PASS |
| `Metasec WebView provider`（VM 额外行） | 对应行：`WebView provider flags=...`、`current WebView PackageInfo` | `NoSuchMethodError WebView.getCurrentWebViewPackage` | 补 `android.webkit.WebView.getCurrentWebViewPackage()`、WebViewUpdateService 查询与 4 种 flags 一致返回 | 5 条缺失 WebView 行恢复 PASS |
| `Metasec system shared libraries` | `count=19` | `count=0` | `IPackageManager` 返回空列表；补系统共享库清单 ≥19 项且无宿主 marker | count=19，leaks=0 |
| `通用 PackageManager 元数据` | `version=1.0/1 uid=10212 source=/data/app/.../base.apk metadata=0` | `dirty reference 0x31 ... PackageInfo.applicationInfo` | 同 VM 引用 bug；同时补 `PackageInfo.getLongVersionCode()` 保证类型解析稳定 | 元数据与 ApplicationInfo/APK 同源 |
| `通用 PackageManager 包视图一致` | `direct=1 installed=1 appUid=10212 listedUid=10212` | `ClassCastException: [B cannot be cast to PackageInfo` / `BufferedReader` | `getInstalledPackages/getPackageInfo` 返回 byte[][] 或错误对象；统一返回 `PackageInfo` 对象 | 无 CCE，UID 一致 |
| `通用 APK 归档/文件身份` | `path=.../base.apk installed=1 archive=1 digest=cb6d...` | `dirty reference ... PackageInfo.applicationInfo` | 同引用 bug；APK 读取走 HostApkPath、对外路径走虚拟 sourceDir，digest 与安装包一致 | path/archive/digest 一致 |
| `VirtualBox package service loader` | `java.lang.BootClassLoader@...` | `null` | ServiceManager package binder 的 class loader 为空；返回应用 loader 并在后续 cast 校验中满足类型 | loader 非 null 且 cast 行恢复 PASS |

### WP-E 框架/ClassLoader/进程服务

| 检测项 | 直装参数 | VM 当前参数 | 根因/修复 | 验收 |
| --- | --- | --- | --- | --- |
| `通用 Settings Provider` | `androidId=... brightnessMode=0 development=null` | `NoClassDefFoundError Settings$Secure` | 新增 runtime-lib `Settings`/`Settings$Secure`/`Global`/`System` + 稳定虚拟设置存储 | 可读 androidId |
| `通用 AndroidKeyStore` | `loaded=true aliases=0` | `KeyStoreException: AndroidKeyStore not found` | runtime-lib `KeyStore.getInstance("AndroidKeyStore")` 返回空虚拟 KeyStore 并注册 provider | loaded=true aliases=0 |
| `通用 ActivityManager 进程视图` | `own=true count=2`，main+worker | `own=false count=0` | ActivityManager stub 返回空；补虚拟进程表（主进程+worker）和 `getMyMemoryState` | own=true count=2 |
| `通用 ActivityManager 当前进程` | `pid=17001 uid=10212 listed=true` | `pid=0 uid=0 listed=false` | 同 WP-E；当前进程填虚拟 pid/uid/processName，`importance=100` | 与 `Process.myPid/myUid` 一致 |
| `通用 Application/Activity ClassLoader 一致` | activity/context=`PathClassLoader`，application=`BootClassLoader` | `activity=null application=null context=ClassLoader@...` | 补 `dalvik.system.PathClassLoader`/`DexClassLoader`/`BaseDexClassLoader`/`DexPathList`/`DexFile`；Activity/Application 返回统一应用 loader | 三者非空且 Activity 与 Context 同实例 |
| `通用 ClassLoader 类型` | `dalvik.system.PathClassLoader` | 空 | 同 ClassLoader 体系 | 返回正确类名 |
| `通用 ClassLoader 父链` | `PathClassLoader -> BootClassLoader` | 空 | 同上 | 父链一致 |
| `通用 ClassLoader dexElements` | `count=1 .../base.apk` | `null` | 同上 | dexElements 指向虚拟 base.apk |
| `通用 ActivityThread 当前身份` | `package=com.coke.testapp process=com.coke.testapp op=error=...` | `package=... process=NoSuchMethodError currentProcessName` | 补 `ActivityThread.currentProcessName()`/`getProcessName()` 返回虚拟进程名 | process 等于 package（worker 时为 `:worker`） |
| `Metasec Binder 对端调用者` | `callerUid=10212 callerPid=17001 ... workerUid=10212 workerPid=17072 ...` | `IllegalArgumentException Unknown URI content://com.coke.testapp.workerprovider` | 解析并注册 APK 的 `<provider>`，实现 ContentResolver 分发与 worker 虚拟进程/Binder 上下文 | provider 可查询，对端字段与进程表一致 |
| `通用多进程身份` | `pid=17072 process=com.coke.testapp:worker uid=10212 ... statusUid=...` | `Unknown URI ...workerprovider` | 同 WP-E provider 多进程支持；worker 共享虚拟 uid、独立虚拟 pid，status/cmdline/dataUid 一致 | 所有字段与主进程参数关系一致 |

## 5. 缺失检测行（20 条）与恢复条件

| 缺失检测项 | 触发原因 | 需要补齐的能力 |
| --- | --- | --- |
| `Metasec 签名历史` 相关及 `Metasec 安装时间线`、`Metasec APK zip/内容`、`Metasec APK Signing Block` | `SigningInfo.getApkContentsSigners` / dirty reference | SigningInfo API + VM 引用修复 |
| `Metasec ApplicationInfo 标志`、`Metasec native library 身份`、`Metasec APK fd/readlink` | `ApplicationInfo`/`PackageInfo` 抛错提前返回 | 保证 ApplicationInfo 非空，nativeLibraryDir/APK fd readlink 输出虚拟路径 |
| `Metasec WebView provider flags=0/1024/9408/134218752`、`Metasec current WebView PackageInfo` | `WebView.getCurrentWebViewPackage()` 缺失 | 补 WebView provider 与虚拟 WebView 包信息 |
| `通用 PackageManager 启动入口`、`通用 PackageManager GID 视图`、`通用 PackageManager 签名关系`、`通用 PackageManager 安装来源` | `PackageInfo.getLongVersionCode` / 包查询对象错型 | 统一 PackageManager 返回 PackageInfo 与版本/签名/InstallSourceInfo |
| `通用 Java/内核架构视图` | Build/uname 链路未完整 | 随 uname 与 Build 属性对齐恢复 |
| `VirtualBox class-loader cast` | package service loader 为 null | 补 ServiceLoader class 后恢复 |
| `通用多进程包与存储视图`、`通用多进程 ClassLoader`、`通用多进程 PackageManager 身份` | workerprovider 未注册 | ContentProvider 多进程支持 |

## 6. 建议实施顺序

1. **P0 VM 正确性**：修复 `iget-object` dirty reference（`PackageInfo.signingInfo/applicationInfo` 槽位读到 `0x31/0x32`），同时确保 `ApplicationInfo` 非空与 `sourceDir` 虚拟路径；这是当前多条 FAIL/缺失/随机 NPE 的共同上游。
2. **P0 参数统一**：`os.version`/Build、`/proc/meminfo` 与 ActivityManager 内存、`/proc/self/pagemap`、`/system/bin/{sh,getprop,logcat}` exec 链路、popen 子进程身份、auxv。
3. **P0 模块与路径**：native ELF build-id、JNI 模块路径虚拟化（与路径映射共用一个函数）。
4. **P1 框架 API**：SigningInfo/WebView/system shared libs/Settings/KeyStore/ClassLoader/ActivityThread/ActivityManager。
5. **P1 多进程**：ContentProvider 注册、worker 虚拟进程、Binder 对端身份与三组多进程视图。
6. 每轮重装 host APK 后重新执行直装+VM 报告采集，运行第 7 节对比脚本确认没有 PASS 回归（特别保护已通过的 proc/SELinux/groups/maps/stat 项）。

## 7. 验收与回归对比脚本

完成标准：

- 检测项数量恢复到 180，无 VM 额外错误行（`Metasec APK 完整性`、`Metasec WebView provider` 错误行消失）。
- 180/180 PASS，`overall=PASS`。
- 同一语义参数在 Java / native / `/proc` / PackageManager / ClassLoader / Binder 所有视图中一致；无宿主 marker。

```python
#!/usr/bin/env python3
import re, sys
from collections import Counter

def parse(path):
    rows = []
    for line in open(path, errors="replace"):
        line = line.rstrip("\n")
        m = re.match(r"^(.*?):\s*(.*)\s+(PASS|FAIL)$", line)
        if m:
            rows.append((m.group(1), m.group(2), m.group(3)))
    return rows

direct = parse(sys.argv[1])
vm = parse(sys.argv[2])
dmap = {k: (v, s) for k, v, s in direct}
vmap = {}
for k, v, s in vm:
    vmap.setdefault(k, (v, s))
print(f"direct_checks={len(direct)} vm_checks={len(vm)}")
changed = [(k, dmap[k][1], vmap[k][1]) for k in dmap
           if k in vmap and vmap[k][1] != dmap[k][1]]
missing = sorted(set(dmap) - set(vmap))
extra = sorted(set(vmap) - set(dmap))
dups = [k for k, c in Counter([x[0] for x in vm]).items() if c > 1]
print(f"changed={len(changed)} missing={len(missing)} extra={len(extra)} dups={len(dups)}")
for k, ds, vs in changed: print("CHANGED", k, ds, "->", vs)
for k in missing: print("MISSING", k)
for k in extra: print("EXTRA", k)
for k in dups: print("DUP", k)
```

目标输出：`changed=0 missing=0 extra=0 dups=0`。

## 8. 风险与注意事项

- `/proc` 虚拟化必须默认拒绝/显式映射，任何漏掉的路径都会暴露宿主 uid/pid/路径；新增后缀须同步 Java `GuestProcContent` 与 native VFS。
- maps 不能走一次性 pipe（大于 64KB 会阻塞）；当前用 memfd + 快照缓存，新增类似大文件（smaps/auxv）注意不要同步写满管道。
- `getgroups`/`setgroups`：只虚拟读取，继续拒绝提权调用。
- `ApplicationInfo.sourceDir` 同时服务资源加载、APK 校验和对外展示；对外必须统一虚拟路径，内部读取通过 `HostApkPath`，避免两类路径混用。
- `GuestProcContent` 的 state 固定 `R` 是为保证 self/pid 两次 stat 快照一致；若后续检测要求真实瞬时状态，应由同一快照模板同时服务 self/pid。
- dirty reference 会随 GC/调用时序表现为 NPE 或 `0x31/0x32`，不能靠 testapp 规避，应作为 VM 堆/字段引用正确性缺陷立项。
- 当前改动未提交；提交前确认 host APK 重装验证通过，且不提交 `/tmp` 基线文件。