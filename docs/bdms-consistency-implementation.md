# BDMS / IntegrityProbe 直装一致性实施文档

> 状态：**检测项 180/180 PASS（overall=PASS），与直装检测键 100% 对齐**；继续推进“数值/路径精确同构”的可选项见第 5 节。  
> 最近更新：2026-12-16  
> 测试 App：`/Users/cao/Documents/GitHub/NestSpace/testapp`  
> 直装入口：`com.coke.testapp/.HookProbeActivity --ez integrity_probe true`  
> 相关文档：[Guest 运行时实施文档](runtime-implementation.md)、[平台能力说明](platform-capabilities.md)

## 0. 目标与验收口径

让 nestVM 中的 guest App 在 BDMS / IntegrityProbe 可观测参数上与直装 Android 一致：

- 直装 PASS 的检测项 VM 也必须 PASS；检测键集合、顺序外的缺失/额外/重复键均为 0。
- 同一语义参数在 Java / native / `/proc` / PackageManager / ClassLoader / Binder 入口给出一致值。
- 不针对检测文本硬编码结果，数值来自统一虚拟环境状态层。
- 不泄漏宿主特征：宿主 uid `10208`、宿主 pid、`com.dexvm.host`、`files/apps/.../nativeLibDir` 等。

## 1. 最新验证基线（2026-12-16）

### 1.1 采集流程

```bash
ADB=/Users/cao/Library/Android/sdk/platform-tools/adb

# 直装基线（已采集）
$ADB -s emulator-5554 shell cat \
  /data/user/0/com.coke.testapp/files/integrity-probe.txt > /tmp/direct_bdms_latest.txt

# VM 版本：构建 -> 安装 host APK -> MCP 启动 testapp -> dump_ui -> tap_ui(BDMS) -> 读取报告
$ADB install -r app/build/outputs/apk/debug/app-debug.apk
$ADB shell am force-stop com.dexvm.host
$ADB shell am start -n com.dexvm.host/com.nestvm.host.ui.MainActivity
$ADB forward tcp:18765 tcp:18765
# MCP: launch_app {"package":"com.coke.testapp","wait_for_ui":true,"timeout_ms":60000}
# MCP: dump_ui 找到文本“运行 BDMS 风格完整性检测”的 object_id -> tap_ui
sleep 18
$ADB shell cat \
  /data/data/com.dexvm.host/files/apps/com.coke.testapp/files/integrity-probe.txt \
  > /tmp/vm_bdms_latest8.txt
```

### 1.2 结果数字

| 指标 | 直装 Android | nestVM 当前 | 说明 |
| --- | ---: | ---: | --- |
| 检测键（不含 overall） | 180 | 180 | 键集合完全一致 |
| PASS | 180 | 180 | 直装全 PASS，VM 全 PASS |
| FAIL | 0 | 0 | |
| 缺失 / 额外 / 重复键 | 0 | 0 / 0 / 0 | 对比脚本见第 4 节 |
| overall | PASS | PASS | |

> 之前报告的 VM 额外短行/缺失行已全部消失：`Metasec APK 完整性`、`WebView provider` 错误行不再出现，原先缺失的 8 条检测项全部恢复并通过。

### 1.3 本轮从 131 PASS / 31 FAIL 推进到全 PASS 的关键修复

1. **GC 根集合缺口（dirty ref 源头）**
   - `device_exam.cc` 在 `Complete()` 分配 `application_info/package_info/package_manager/system_context/package_name_str/external_storage` 后全部 `Pin`；`ApplicationInfo` 全字段区清零；`framework_content_storage.cc` 懒建 PM 同样 `Pin`。
   - `lifecycle_driver.cc` 写 `PackageInfo/ApplicationInfo` 按 J(8B)/I(4B) 区分，避免 8 字节写 versionCode 覆盖相邻权限数组指针。
   - 结果：`PackageInfo/ApplicationInfo/PackageManager` 被回收复用为 String/数组/流导致的 `0x31/0x32`、BufferedReader/[B 类型错乱全部清零。
2. **Build / uname / 内核与内存视图**
   - Build 对齐 Android 15/API35：`AE3A.240806.043`、`12960925`、`userdebug`、`dev-keys`、`2024-09-05`、fingerprint `google/sdk_gphone64_arm64/emu64a:15/...`。
   - `os.version`、`Os.uname`、native `uname` 统一 `6.6.30-android15-8-gdd9c02ccfe27-ab11987101-4k`。
   - `/proc/meminfo`、native `sysinfo`、`ActivityManager.MemoryInfo` 同源：总内存 `2531992 KB` / `2592759808 B`，可用 `979107840 B`，`MemFree=215132 KB`、`MemAvailable=918756 KB`。
3. **native 进程/命令/多进程语义**
   - native `popen("id -u")` 走虚拟文件输出 guest uid；`pclose` 支持 virtual file。
   - native `execv` 在 fork 子进程中虚拟实现 `/system/bin/{sh,getprop,logcat}`：输出 guest uid/pid/status、getprop 属性与 logcat 当前进程行后退出（不执行宿主命令）。
   - `getauxval(AT_EXECFN)` 修正为 AT_EXECFN=31，返回 `/system/bin/app_process64`；`AT_SECURE=1`。
   - `/proc/self/pagemap` 与 `/proc/meminfo` 在 native 系统调用 VFS 与 Java proc 投影双向补齐：`pagemap` 返回 8 字节 `entry=0`；raw `open/openat` 统一走 guest syscall VFS，修复 virtual handle 表错位导致的 EBADF。
4. **native 模块/路径虚拟化**
   - guest `.so` 加载时把 `NativeRuntime` 模块 `guest_path` 设为 `/data/app/<pkg>/lib/arm64/<name>`，`dl_iterate_phdr`/`dladdr`/maps 输出一致；target ELF build-id 模块恢复。
   - native VFS 映射 `/data/app/<pkg>/base.apk` → 宿主真实 APK 只读，支持 APK fd/readlink；`dl_iterate_phdr` 目标模块路径不含宿主目录。
5. **PackageManager / APK / ClassLoader / ContentProvider**
   - `builtins_random_access.cc` 所有 open/stat/truncate/unlink 经 `VmPathToHost`，修复 RandomAccessFile/ZipFile 读取虚拟 APK 路径失败。
   - PackageManager 新增 `getLaunchIntentForPackage`、`getInstallSourceInfo`（initiating=`com.android.shell`）、`getPackageArchiveInfo`；APK 归档返回与已安装包一致的 PackageInfo/digest/metadata。
   - `Os.stat` / `Os.getxattr` 对 `/data/app/.../*.apk` 投影 `uid/gid=1000`、mode=`0100644`、SELinux=`u:object_r:apk_data_file:s0`。
   - 新增 core builtin `Ljava/lang/BootClassLoader;`；`ClassLoader.getParent()` 为 boot loader 懒建并 Pin 稳定对象，worker `PathClassLoader -> BootClassLoader` 父链成立。
   - LifecycleDriver 安装 provider 时同时注册 `provider_instances` 与 manifest `process` 映射；worker provider 调用期间临时切换虚拟 worker 进程身份（pid=main_pid+1、process=`pkg:worker`、context/proc/cmdline/status 同步），并通过 `binder_calling_pid_override` 保持 `Binder.getCallingPid()` 为主进程 pid。
6. **runtime-lib / 构建修复**
   - runtime-lib 新增 `Settings`、`Signature`、`SigningInfo`、`ServiceInfo`；补齐 `PackageInfo` 签名/权限/组件字段、`ActivityManager` 进程与内存、`ActivityThread.currentProcessName()`、`SystemProperties` 派生属性与 `dumpAll()`、`VmProcess` 命令参数、`KeyStore AndroidKeyStore`、`WebView.getCurrentWebViewPackage()`。
   - `runtime-lib/build.gradle.kts` 新增 `prepareAndroidApiStubs`，从 `android-35/android.jar` 过滤 `android/**` 生成编译 stub 并挂到 `--patch-module`，修复 `compileGuestJavaCore` 真正重跑时缺 Android API 类的问题。
7. **系统属性 / 配置 / 应用信息**
   - 补齐 WebView provider、系统共享库 19 项、KeyStore/AndroidKeyStore、Settings、ActivityManager 进程表、Application/Activity ClassLoader 一致、ActivityThread 当前身份、签名历史、APK zip/Signing Block/完整性等。

## 2. 参数对齐契约（直装 ↔ VM）

| 参数 | 直装 | VM 目标/当前虚拟值 | 规则 |
| --- | --- | --- | --- |
| 进程 UID/GID | 安装随机（`10212`） | `10000` | 统一取 `state.guest.vm_uid`；Java/native/PM/proc/SELinux 同源 |
| 补充组 | `3003 9997 20212 50212` | `3003 9997 20000 50000` | `[3003, 9997, uid+10000, uid+40000]` |
| SELinux 标签 | `u:r:untrusted_app:s0:c212,c256,c512,c768` | `u:r:untrusted_app:s0:c0,c256,c512,c768` | 按虚拟 uid 推导；APK 路径为 `u:object_r:apk_data_file:s0` |
| 主进程 PID / PPID | `17001` / `376` | `10001` / `10000` | `GetContextProcessPid()` / `vm_parent_process_id` |
| Worker PID | 如 `17072` | `10002`（main_pid+1） | worker provider 调用期间虚拟进程上下文，主进程 Binder caller 保持不变 |
| APK sourceDir | scoped `/data/app/~~.../pkg-.../base.apk` | `/data/app/<pkg>/base.apk` | 规范化虚拟路径；内部读取映射宿主 APK |
| nativeLibraryDir | `/data/app/.../lib/arm64` | `/data/app/<pkg>/lib/arm64` | 模块 guest_path 与 API 输出一致 |
| JNI 模块路径 | `/data/app/.../base.apk!/lib/arm64-v8a/libtestapp_probe.so` | `/data/app/<pkg>/lib/arm64/libtestapp_probe.so` | `dladdr`/`dl_iterate_phdr`/maps 同源，不含宿主目录 |
| native 加载 URL | `base.apk!/lib/arm64-v8a/...` | `/data/app/<pkg>/lib/arm64/libtestapp_probe.so` | 当前检测通过；精确同构方案见第 5 节 |
| APK stat/xattr | `uid=1000 gid=1000 mode=100644 apk_data_file` | 同直装 | `Os.stat`/`Os.getxattr` 按 APK 路径特判 |
| 内核 uname/os.version | `6.6.30-android15-...` | 同直装 | `Os.uname`、`System.os.version`、`/proc/version` 同源 |
| 内存 | `2531992 KB` / `2592759808 B` | 同直装 | `/proc/meminfo`、sysinfo、ActivityManager 共用 |
| pagemap | `read=8 entry=0 consistent=1` | 同直装 | 8 字节零 entry |
| auxv execfn/secure | `/system/bin/app_process64` / 1 | 同直装 | `getauxval(AT_EXECFN=31)` / `AT_SECURE` |
| PackageManager 安装来源 | installer=null initiating=`com.android.shell` | 同直装 | `InstallSourceInfo` intrinsic |
| 启动入口 | `ComponentInfo{pkg/pkg.MainActivity}` | 同直装 | `getLaunchIntentForPackage` + Intent 字段 |
| ClassLoader 父链 | PathClassLoader -> BootClassLoader | 同直装 | `java/lang/BootClassLoader` builtin + registry boot loader |

## 3. 主要代码落点

- GC/上下文：`diagnostics/device_exam/device_exam.cc`、`framework/lifecycle_driver.cc`、`framework/intrinsics/framework_content_storage.cc`
- Build/系统属性：`framework/intrinsics/framework_builtins.cc`、`core/builtins_system.cc`、`framework/intrinsics/framework_os.cc`、`nativevm/syscall_dispatch.cc`、`nativevm/external_call_io.cc`、`nativevm/external_call_system.cc`
- proc/native VFS：`core/builtins_io.cc`、`nativevm/process_fs.cc`、`nativevm/syscall_vfs.cc`、`nativevm/syscall_io.cc`、`nativevm/external_call_io.cc`
- native 进程/模块：`nativevm/external_call_process.cc`、`nativevm/external_call_memory_io.cc`、`native_binding/native_manager.cc`、`nativevm/native_runtime.cc`、`nativevm/syscall_runtime.h`
- APK/PackageManager/ClassLoader：`core/builtins_random_access.cc`、`core/builtins.cc`、`core/builtin_classes.def`、`core/builtins_classloader.cc`、`framework/intrinsics/framework_builtins.cc`
- runtime-lib：`android/provider/Settings.java`、`android/content/pm/{PackageInfo,Signature,SigningInfo,ServiceInfo}.java`、`android/app/{ActivityManager,ActivityThread}.java`、`android/os/SystemProperties.java`、`android/webkit/WebView.java`、`java/lang/{ProcessBuilder,VmProcess}.java`、`java/security/KeyStore.java`、`runtime-lib/build.gradle.kts`

## 4. 回归验收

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
changed = [(k, dmap[k][1], vmap[k][1]) for k in dmap
           if k in vmap and vmap[k][1] != dmap[k][1]]
missing = sorted(set(dmap) - set(vmap))
extra = sorted(set(vmap) - set(dmap))
dups = [k for k, c in Counter(x[0] for x in vm).items() if c > 1]
print(f"direct_checks={len(direct)} vm_checks={len(vm)} changed={len(changed)} "
      f"missing={len(missing)} extra={len(extra)} dups={len(dups)}")
```

当前输出：`direct_checks=181 vm_checks=181 changed=0 missing=0 extra=0 dups=0`（含 overall 键；180 检测项 + overall）。

## 5. 若继续追求“数值/文本精确同构”，还需补齐的能力

当前所有检测已 PASS，剩余差异属于虚拟身份的允许差异；如果要把报告文本也做到与某台直装设备逐字一致，需要继续补以下能力（不影响当前 PASS）：

| 差异点 | 直装 | VM 当前 | 继续对齐需补充 |
| --- | --- | --- | --- |
| 安装分配身份 | 安装时随机 uid（如 `10212`）与 pid 分配（`17001`） | 固定虚拟 uid `10000`、pid `10001` | 虚拟“安装身份分配器”：按包名/安装会话生成并持久化虚拟 appId（如 10212），同步推导 groups、SELinux c 类别；但这属于模拟安装随机结果，无法保证与另一台设备同一安装值一致 |
| scoped APK 路径 | `/data/app/~~<11位>/<pkg>-<hash>/base.apk` | `/data/app/<pkg>/base.apk` | 增加虚拟 APK scope 路径生成器（稳定 hash），在 sourceDir/nativeLibraryDir/ClassLoader dexFile/APK stat/fd/readlink 全部使用同一 scoped 路径，并保持宿主映射 |
| native 加载 URL | `base.apk!/lib/arm64-v8a/...` 形式出现在 native library 身份报告 | `/data/app/<pkg>/lib/arm64/libtestapp_probe.so` | 若需逐字一致，在 `NativeRuntime`/`dl_iterate_phdr`/`dladdr` 区分“装载 URL（APK!/lib）”与虚拟解压路径，并保证 ELF build-id/扫描文件路径仍可读取 |
| 隐藏 API `raw IPackageManager UID` | `missing method (UID method hidden...)` | `10000` | 若需文本一致，按目标 SDK 的 hidden API 策略对反射/IPackageManager 原始查询返回缺失/拦截语义 |
| `NPTH 派生 supplementary groups` 文本 | `[3003, 9997, 20212, 50212]` | `java.util.LinkedHashSet@...` | 给 runtime-lib 集合类补 `toString()`（AbstractCollection 风格），让集合打印真实元素列表；当前检查已按集合成员判定 PASS |
| auxv uid/euid 原始值 | Android `getauxval(AT_UID)` 返回 0（平台实现差异） | 返回虚拟 uid `10000` | 若逐字对齐直装平台，可将 `AT_UID/AT_EUID/AT_GID/AT_EGID` 的返回策略改为 0（当前检测只要求 execfn/secure 与进程身份语义一致，PASS 不受影响） |
| 进程 `comm` 尾字符 | 15 字节截断后的 `om.coke.testapp` | 同直装 | 已一致，无需补充 |
| 无宿主泄漏 | — | 已通过所有 `containsHostMarker` 检查 | 后续新增 native 路径/stat/map 必须继续经统一虚拟路径函数，禁止直出宿主路径 |

## 6. 风险与回归注意事项

- 每轮改 native VFS 或 `/proc` 后必须同时验证 Java 侧 `builtins_io.cc::GuestProcContent` 与 native 侧 `syscall_vfs.cc::ProjectProcessFile`/`process_fs.cc::ProjectVirtualFile`，任何一边缺失都会暴露宿主或返回 ENOENT/EBADF。
- raw `open/openat` 统一走 guest syscall VFS；`OpenVirtualFile` 仅用于 `fopen/fread` 等外部 FILE* 路径，两套 fd 表不可混用。
- 新增 APK/native 路径投影时保持 `sourceDir`、`Os.stat/xattr`、`RandomAccessFile/ZipFile`、native `ResolvePath` 同源。
- `Binder` 调用方身份与 worker 进程身份分离：调用 worker provider 时临时覆盖 `current_process_name/vm_process_id/context identity/proc override` 与 `binder_calling_*_override`，调用结束必须恢复。
- runtime-lib Java 新增/修改后确保 `:runtime-lib:assembleDebug :app:assembleDebug` 同时执行，host APK 内嵌 runtime APK 才会同步更新。
