# nestVM 会话交接总结（2026-12-27）

## 0. 一句话结论

- **内存目标未达成，且在当前架构下结构上不可达**：VM 内 TOTAL PSS 1,517,059–1,693,407 KB（1.45–1.61 GiB），直装基线 609,186 KB（约 2.5–2.8×）。guest 自身内容约 430 MB（build39 归因口径）+ VM 自身 C++ 堆与 JIT：build41 长跑约 895 MB（Native Heap 649 + Memfd 246）、build42 t≈3.5min 约 771 MB（571 + 200），两者都不是"优化"能消掉的量级。
- **本轮实际拿到两项可量化收益**：JIT mandatory 块预算修复（build41，jit_code 339.5→256.8 MB，Memfd PSS 省约 80 MB，帧率无退化）；代码预算可调 + 192 MB 实测（build42，TOTAL PSS 再省约 150 MB，但 over25ms 上升、churn 翻倍）。
- **「高德语言不一致」根因已定位、修复已落地但未收敛**：资源语言选择是全局单值，任意 `Resources` 构造/`updateConfiguration` 会覆写设备 locale。build44 改为按 `Resources` 自己的 `Configuration` 解析 + 设备 locale 不被 guest 覆写，**实测仍混排**（默认 + en + zh-rHK 三种），说明还有未绑定的解析路径；build45 已加诊断但那一轮被中断，**没有拿到诊断数据**。
- 进程/线程调度：连续 8.7 分钟 0 崩溃、0 自行退出；启动期 `JNICLibrary.doCommandNative` 单次卡 5.4–6.5 s 仍未解决。

## 1. 本轮改动（源码未提交：工作树 67 个文件 modified + 3 个未跟踪，含本总结）

### 1.1 JIT（build41/42，已验证）
- `app/src/main/cpp/nativevm/a64_cpu.h`、`a64_cpu_jit.cc`
  - 超预算时 mandatory 块先回收本线程最老块（`EvictOldestNativeBlockForSpace` 新增 `max_evictions`，mandatory 路径上限 32），回收不出来才继续增长 chunk，**绝不拒绝 mandatory 块**（否则等于制造 guest SIGILL）。开关 `debug.nestvm.jitmandatory`（默认开，0 退回旧口径）。
  - 代码预算可调：`A64JitCodeBudget()` 读 `debug.nestvm.jitbudget`（MB，64..1024，默认 256）。

### 1.2 资源语言（build43 仅编译通过；build44 已装并实测，修复未收敛）
- `app/src/main/cpp/apk_resources/session.h`
  - 新增 `struct ResLocale{language,script,country}` 与线程局部槽 `SetThreadResLocale/GetThreadResLocale`（header-only inline，避免匿名命名空间链接问题）。
- `app/src/main/cpp/apk_resources/session.cc`
  - `ResChunkScore` 优先读线程局部 locale，未压入时回落 hostbridge 全局设备 locale（口径不变）。
  - `FindResEntryFor` 跟踪命中 chunk；新增**临时诊断** `ResDiag`（`debug.nestvm.resdiag=1` 开启，默认关，验证后需删除）。
- `app/src/main/cpp/framework/intrinsics/framework_resources_theme.cc`
  - 新增 `ExtractResLocale` + `ResLocaleScope`（从 `Resources.mConfiguration.locale` 取语言），在 **15 个 Resources 内建**入口压入作用域：`ResGetString/ResGetStringArray/ResGetIntArray/ResGetValue/ResGetDrawable/ResGetStringArgs/ResGetQuantityString/ResGetInteger/ResGetBoolean/ResGetDimension(Px)/ResGetColorStateList/ResOpenRawResource(Fd)/ResOpenXmlParser`。
  - `SetGuestResourceLocale` 改为**仅在设备值缺失时补写**（宿主 `AppTaskManager` → `HostServiceSnapshot.push` 在拉起前已写入设备 locale；AOSP 语义下 `Resources` 的 Configuration 不改进程默认 locale，改默认走 `Locale.setDefault`，guest `Locale` 已按 override 口径处理）。

### 1.3 早前会话遗留（未提交）
- `device_exam.cc`（smaps name-size 维度）、`vm_address_space.cc` / `heap.cc` / `syscall_io.cc`（VMA 命名 ≥1 MB 阈值，默认关，仅编译通过未在设备验证）。

## 2. 实测数据

### 2.1 JIT 预算 A/B（同一健康窗口口径：模拟器重启后立刻拉起）

| 指标 | build40（256，无 mandatory 修复） | build41（256 + mandatory 回收） | build42（192） |
|---|---|---|---|
| TOTAL PSS @t≈3.5min | 1,693,407 KB | 1,667,108 KB | **1,517,059 KB** |
| Memfd PSS @t≈3.5min | 325,696 KB | 250,235 KB | **200,434 KB** |
| Native Heap PSS | 608,031 KB | — | 571,119 KB |
| SwapPss | 182,868 KB | — | 149,848 KB |
| jit_code | 339.5 MB | 256.8 MB（钉在预算） | 204.8–209.8 MB（**超预算 12–18 MB**） |
| mean_gap @5.8min | 19.3 ms | 19.2 ms | 19.2 ms |
| max_gap | 4023 ms | 2767 ms | **5452 ms**（启动期 doCommandNative） |
| over25ms @5.8min | 1056 | 926 | 993 |
| over25ms @8.7min | — | 1267 | **1566** |
| presented @8.7min | — | 445 | 449 |
| compiles @5.8min | 19.33 M | 25.39 M | 35.78 M |
| evictions @5.8min | 约 1 K | 25.01 M | 35.49 M |
| scudo_inuse | 783 MB | 740 MB | 717–787 MB |
| 崩溃 / 自行退出 | 0 / 0 | 0 / 0 | 0 / 0 |

结论：192 MB 省约 150 MB PSS，mean_gap 持平，但 over25ms +7%~+24%、churn（compiles/evictions）翻倍。max_gap 5452 ms 对应启动期 `doCommandNative` 卡顿（5.4–6.5 s），**与预算的因果未建立**（单轮样本；build41 同位置为 2767 ms）。**单轮样本，不足以定默认值**；192 预算仍超 12–18 MB（chunk 按线程增长、无预留记账）。

### 2.2 语言不一致的证据（gaode.apk 资源表 + 实机画面）

屏幕文字与命中 config（**build42 那轮截图** + aapt2 dump 对照）：

| 屏幕文字 | 资源条目 | 各 config 值 | 命中 |
|---|---|---|---|
| `首页` | `O3320_13` | ()=首页 / en=Home / zh-rHK=首頁 / zh-rTW=首頁 | 默认 |
| `Explore` | `amaphome_tab_discovery` | ()=探索 / **en=Explore** / zh-rHK=探索 / zh-rTW=探索 | en |
| `Chat` | `amaphome_tab_chat` | ()=对话 / **en=Chat** / zh-rHK=對話 / zh-rTW=對話 | en |
| `Call車` | `O105240_dx_taxi` 等 | ()=打车 / en=Ride / **zh-rHK=Call車** / zh-rTW=叫車 | zh-rHK |
| `未登錄` | `amaphome_tab_mine_not_login` | ()=未登录 / en=Guest / **zh-rHK=未登錄** / zh-rTW=未登錄 | zh-rHK/TW |

**没有任何单一语言能同时解释这五个字符串** → 每次查找生效的语言不同。

> 注：「命中」列是**用屏幕文字反查 config 推出来的**（zh-rHK 与 zh-rTW 值相同的条目无法区分），不是日志实测；build45 的 `NestVmResDiag` 才是直接证据，尚未抓到。
build44 修复后复测（09:07 拉起，UI 尚在加载，node_count=135）：`设置家/设置单位/常去地点`（默认）+ `查找地點、巴士、地鐵`（zh-rHK）+ `首頁`（zh-rHK/TW）+ `Explore/Chat`（en）+ `Call車`（zh-rHK）+ `未登錄`（zh-rHK/TW）——**仍混排**，且混排组合变了：`首页`→`首頁`、搜索框提示从默认切到 zh-rHK，说明解析路径仍在漂移。

### 2.3 guest 侧其它已定位缺口
- `sun/util/locale/provider/` **整包不存在**于 runtime-lib，但 12 个 OpenJDK 派生文件（java.text.NumberFormat/DecimalFormat/DateFormatSymbols/BreakIterator/Collator、java.time.format.*、java.time.temporal.*、java.util.Formatter、java.util.Scanner）共 **105 处引用**；实测每 ~2 分钟抛一次 `NoClassDefFoundError`（一轮 5 次，固定 dex、固定 method idx 33135）。`sun/text/spi/JavaTimeDateTimePatternProvider`（DateTimeFormatterBuilder 引用）同样缺失；`java/text/spi/*` 的 6 个 provider 接口存在。
- guest 系统属性缺 locale 面（`ro.product.locale` / `persist.sys.locale` 等），`get_properties` 只有 manufacturer/model/release/sdk/abi/serialno/boot_completed/vm.*。
- `ResolveTypeFail`：t≈5.8min 累计 26 条，t≈8.7min 累计 31 条；其中 10 条是 LocaleProviderAdapter（5 次尝试 × 每次 2 条日志：loadClass threw + class not found），其余 21 条为阿里插件 SDK 类（RemoteSo 4 / OConfigListener 2 / JTrack$Page 2 / ABGlobal 2 / AmnetTunnelManager 2 / AmnetEnvHelper 2 / 其它 7 条各 1）。
- `NestVmNativeStuck` 3 次全在 `Lcom/taobao/wireless/security/adapter/JNICLibrary;.doCommandNative`（5.4–6.5 s）。

## 3. 未完成 / 下一步（按优先级）

1. **跑完 build45 诊断**（build45 已装在设备上、属性 `debug.nestvm.resdiag=1` 已设；上一轮在拉起 guest 时被中断，**没有抓到任何 `NestVmResDiag` 日志**）：看每条查找的 `src=tls|global`、生效 locale、命中 config。预期要区分三条路径：① Resources 作用域（tls）② 未绑定的 inflate/`lookup_value`（global）③ `mConfiguration` 为 null 的 Resources。拿到数据后再决定：是否把 inflate 路径也绑到 context Resources、`mConfiguration` 缺失时是否回落 guest 默认 locale。**诊断代码验证后必须删除**。
2. **JIT 预算默认值决策**：192 MB（省 150 MB PSS，over25ms +7~24%，churn 翻倍）vs 256 MB（当前默认）。建议至少再跑 2–3 轮不同 app 交叉验证；另可考虑按线程预留记账消除 12–18 MB 超限。
3. **补 guest locale 系统属性**（`ro.product.locale` / `persist.sys.locale` / `persist.sys.language` / `persist.sys.country`）：`external_call_io.cc` 的属性面 + `McpHttpServer.getProps`。
4. **补 `sun.util.locale.provider`**（或把 12 个文件改走已存在的 `android.icu.*`）：后者更贴 Android 语义但改动面大。
5. 归因 `scudo_inuse` 717–787 MB（heapprofd 聚合塌成 `?map1+0x568648`、全局 operator new 插桩致 ART 崩溃，两条路都失败）。
6. `doCommandNative` 5–6.5 s 卡顿、宿主 ANR、`RunApkLifecycle` 收尾挂住 / AppProcess 泄漏。
7. 清理：宿主盘 `~/.android/avd/Medium_Phone.avd/userdata-qemu.img.qcow2.bak-grow`（约 15 GB）、`~/.android/avd/nestvm_verify.avd`、`/tmp/nestvm_guest_apks/`（1.7 GB）、仓库根 12 个 `vm-buffer*.bin`；工作树 67 个未提交改动 + 3 个未跟踪文件。

## 4. 设备与环境当前状态

- 模拟器 `Medium_Phone_API_37.0` / `emulator-5554`，**09:08:45 重启（保留数据）**；build45 已 `install -r`；宿主已 `am start`，**guest 拉起未确认**（该轮脚本被中断）。
- 已设属性：`jitevict=1 jitmandatory=1 jitbudget=256 nohuge=1 vmaname=0 smaps=0 stacksample=0 resdiag=1`。
- 生产 build 限制：`adb root`、`am dumpheap -n`、`dumpsys activity anrinfo`、`/data/anr/traces.txt` 不可用；`/proc/<pid>/smaps`、`task/*/syscall|stack` 均 Permission denied，`wchan` 恒 0。只有进程自己读 `/proc/self/smaps` 可行。
- **本环境 Google 不可达**（宿主 `curl https://www.google.com` code=000、模拟器 `ping 172.217.116.4` 100% 丢包）→ guest 到 Google 的连接挂 SYN-SENT 会让 app 忙等卡死。**每次实验必须先重启模拟器并立刻拉起**（重启后 1 分钟内成功；11 分钟后启动会卡死）。重启命令**不要带 `-wipe-data`**。
- logcat 用 `-v threadtime`，按 `$6` 取 tag；内联 bash 嵌套单引号会 `unexpected EOF`，复杂脚本先落文件再 `bash <file>`。

## 5. 复现命令

```bash
ADB=/Users/cao/Library/Android/sdk/platform-tools/adb
cd /Users/cao/Documents/GitHub/android-vm
export JAVA_HOME='/Applications/Android Studio.app/Contents/jbr/Contents/Home'
./gradlew :app:assembleDebug --console=plain > /tmp/nestvm_buildN.log 2>&1
grep -nE 'error:|BUILD SUCCESSFUL|BUILD FAILED' /tmp/nestvm_buildN.log | head

# 重启模拟器（保留数据）
$ADB -s emulator-5554 emu kill; sleep 5
nohup ~/Library/Android/sdk/emulator/emulator -avd Medium_Phone_API_37.0 \
  -no-snapshot-load -no-snapshot-save -gpu swiftshader_indirect > /tmp/emu.log 2>&1 &
# 等 getprop sys.boot_completed == 1（约 21 s），然后立刻：
$ADB -s emulator-5554 shell 'am force-stop com.nestvm.host'
$ADB -s emulator-5554 shell setprop debug.nestvm.resdiag 1     # 诊断（验证后删代码）
$ADB -s emulator-5554 install -r app/build/outputs/apk/debug/app-debug.apk
$ADB -s emulator-5554 shell 'am start -n com.nestvm.host/.ui.MainActivity'
sleep 6; $ADB -s emulator-5554 forward tcp:18765 tcp:18765
curl -s --max-time 300 -X POST http://127.0.0.1:18765/mcp \
  -H 'Content-Type: application/json' -H 'Accept: application/json, text/event-stream' \
  -d '{"jsonrpc":"2.0","id":17,"method":"tools/call","params":{"name":"launch_app","arguments":{"package":"com.autonavi.minimap","wait_for_ui":true,"timeout_ms":240000}}}'
# 画面/UI 树/属性：MCP 工具 screenshot / dump_ui / get_properties
# 诊断日志：$ADB -s emulator-5554 logcat -d -v threadtime | grep -a NestVmResDiag
```

## 6. 关键日志标签

`NestVmResDiag`（本轮新增，临时）、`NestVmFramePace`、`NestVmMem`、`NestVmProgress`、`NestVmSurface`、`NestVmNativeStuck`、`NestVmPm`（ResolveTypeFail）、`NestVmMethodMissNullClass`、`NestVmJniField`、`NestVmNative`、`NestVmTls`、`NestVmGcTime`、`NestVmSmaps`、`NestVmGuestStack`。
