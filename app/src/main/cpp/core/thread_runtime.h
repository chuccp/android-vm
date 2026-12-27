#pragma once
// OS 线程模型下的 VM 线程运行时公共入口（core 内部 + native/contract 边界）。
//
// 线程模型：一个 guest Java 线程 = 一个宿主 OS 线程（std::thread/pthread，
// 4MB 栈）。每个线程拥有自己的 ExecutionContext 与 JNIEnv 槽位；主线程也由
// 独立 OS 线程承载。本头只暴露跨模块接缝，不暴露实现结构体。
#include <cstddef>
#include <cstdint>

namespace nestvm::runtime {
struct ExecutionContext;

struct VMState;

// 线程生命周期回调（native_manager 在 JNIEnv 初始化时安装）：
//   enter：Java 线程入口在当前 OS 线程上建立/绑定 GuestThread 原生上下文、
//          挂接 per-thread JNIEnv；返回布尔 ok 与不透明 token。
//   leave：线程退出前解绑并释放该线程的原生上下文/JNIEnv。
struct VmThreadLifecycleHooks {
  void* (*enter)(uint32_t java_tid, uint64_t java_peer, const char* name,
                 bool is_main, void* state, bool* ok);
  void (*bind_peer)(void* token, uint64_t java_peer);
  void (*leave)(void* token);
};
void SetVmThreadLifecycleHooks(const VmThreadLifecycleHooks* hooks);

// 解释器执行状态（GC STW 安全点判定）。
void GuestThreadEnterInterpreter();
void GuestThreadLeaveInterpreter();
void GuestThreadEnterInterpreter(ExecutionContext* ctx);
void GuestThreadLeaveInterpreter(ExecutionContext* ctx);
// 解释器帧退出后 depth 已归零时的慢路径：发布 0 并在 GC 请求 STW 时唤醒。
void NotifyGuestSafepointAfterInterpreterExit(ExecutionContext* ctx);
// GC STW 轮询点（解释器每 N 条指令调用；仅在 STW 请求时阻塞）。
void GuestSafepointPoll();
// 全局取消/退出唤醒：把全部阻塞中的 guest 线程从等待里叫醒复查谓词。
void GuestRuntimeNotifyAll();
// 当前活跃 guest 会话的 VMState（未运行时 nullptr）。类链接回落调用 Java
// loadClass 时必须有真实会话状态，不能构造栈上临时 VMState 在解释器里执行。
VMState* CurrentSessionState();
// 当前 guest 会话代次（每次 RunGuestMain/GuestRuntimeReset 单调递增）。
uint64_t CurrentGuestSessionGeneration();
// 当前 OS 线程绑定的 guest 线程/执行上下文是否属于给定 VM 会话且有效。
bool GuestThreadContextMatches(VMState* state, ExecutionContext* ec);
// 同上，但由调用方传入已解析的当前线程句柄（GuestHotTls::current_ctx），
// 避免热路径（每次方法调用）再次经过动态 TLS resolver 重复读取。
bool GuestThreadContextMatchesCtx(VMState* state, ExecutionContext* ec,
                                  void* current_ctx_handle);

// 当前 guest 线程 OS 栈边界（StackOverflowError 预检）。
bool CurrentGuestThreadStackBounds(uintptr_t* low, uintptr_t* high);
// GC 栈根枚举接缝：向 add 回报所有其他存活 guest OS 线程栈范围。
void GuestStacksVisitForGc(void (*add)(void*, size_t, void*), void* arg);
// 当前 guest 线程身份句柄（VmThreadContext*，供诊断/owner 标记）。
void* CurrentGuestThreadHandle();
// 当前 OS 线程对应的 Java guest 线程身份（JNI native 调用前补齐 GuestThread
// 原生上下文用）。只返回真正挂接了 JNIEnv 的 Java 线程；轻量 GC 挂接线程返回 false。
bool CurrentGuestJavaThreadNativeIdentity(uint64_t* peer, bool* is_main,
                                          const char** name);

// 外部等待接缝（UI 事件循环 / TLS 桥等）：在指定 guest 线程的阻塞等待上
// 等待谓词成立或超时；不依赖协程调度器。
void* VmThreadCurrentHandle();
void VmThreadWakeHandle(void* handle);
bool VmThreadWaitExternal(void* handle, long long deadline_ms,
                          bool (*pred)(void*), void* arg);
// 事件循环等待：阻塞在会话 eventfd/epoll 上，输入/消息入队/停止立即唤醒；
// pred 成立返回 true，到 deadline（<=0 立即）或取消返回 false。
bool VmThreadWaitEventLoop(void* handle, long long deadline_ms,
                           bool (*pred)(void*), void* arg);
long long VmThreadNowMs();

// 维护型 STW（native 管理器空闲回收用）：与 CollectGarbage 共用进程级串行锁
// 与 safepoint 屏障，等全部 guest 线程停下后调用 fn(arg)。timeout_ms 内没等到
// 全部安全点则回滚屏障并返回 false（绝不带病——有线程仍在跑——去碰 guest
// 内存）。仅允许在宿主侧维护线程（如 watchdog）调用。
bool RunWithMaintenanceStw(int timeout_ms, void (*fn)(void*), void* arg);

// 收卷：主入口函数返回后不再等待残留非 daemon 线程（设备考生命周期链用）。
void RequestGuestSessionStop();
void RequestGuestSessionStopForState(VMState* state);

// VM 内部多会话：非前台会话挂起/恢复（后台保留全部 guest 状态，线程在安全点/
// 方法入口/事件循环等待处 park；切回前台后从原处继续，不冷启动）。
void GuestSessionSuspend(VMState* state);
void GuestSessionResume(VMState* state);
bool GuestSessionIsSuspended(VMState* state);
// 当前线程进入会话挂起路径时，nativevm 可在此释放本线程持有的 JIT 块租约，
// 让后台 App 不再钉住进程级 JIT 块预算（切回前台后按热度重新编译）。
using GuestSessionSuspendHook = void (*)(VMState* state);
void SetGuestSessionSuspendHook(GuestSessionSuspendHook hook);
// 当前线程所属会话若已挂起则 park 直到恢复/停止（安全点/事件循环调用）。
void GuestSessionMaybeSuspend(VMState& state);
// 只唤醒某个会话阻塞中的线程（stop/suspend 唤醒；不影响其他 AppProcess）。
void NotifySessionWaiting(VMState* state);

// 非 Java 宿主线程（原生 pthread / 测试线程）临时接入 GC 根枚举与安全点：
// 在当前 OS 线程建立轻量 guest 线程记录（不建立 Java Thread peer / JNIEnv）。
void* VmThreadAttachCurrentForGc(VMState* state);
void VmThreadDetachCurrentForGc(void* handle);

// JNI AttachCurrentThread 等原生宿主线程首次进入 Java 世界时调用：
// 建立 VmThreadCtx + ExecutionContext，并触发 lifecycle hooks（per-thread
// JNIEnv + GuestThread 原生上下文）；返回不透明 handle（可为 nullptr）。
void* GuestThreadAttachCurrentLazy(VMState* state);
void GuestThreadDetachCurrentLazy(void* handle);

// 进入 Java 代码（解释器调用 / JNI 回调）前保证当前 OS 线程有 guest 线程
// 上下文：原生 pthread / 宿主线程首次回调 Java 时按需挂接，避免出现
// g_current_ctx == nullptr 却执行 monitor/解释器（会破坏 GC 安全点与锁 owner）。
// 该挂接是线程生命周期的；原生 guest pthread 退出时由 carrier 调用下面的
// DetachLazyCurrentThread 清理。返回当前上下文句柄（可为 nullptr）。
void* EnsureGuestThreadForJava(VMState* state);
// 标记当前 OS 线程是否正处在 guest Java 调用栈内（懒挂接宿主线程会话收尾时
// 需等它退出 Java，但不等待宿主线程本身退出）。
void GuestThreadSetInGuest(bool in_guest);
// 仅当当前 OS 线程是由 lazy 挂接建立的上下文时解除并释放（幂等）。
void GuestThreadDetachLazyCurrentThread();

// 多会话前台调度语义：SetActive 切换前台 AppProcess 时同步更新前台会话主线程
// 的内核 nice（前台对齐 Android top-app 主线程 -10，后台恢复请求值）。
void SetForegroundGuestState(VMState* state);
bool CurrentThreadIsGuestMain(VMState& state);
void SetGuestMainThreadNice(VMState& state, int logical_nice);
bool GetGuestMainThreadRequestedNice(VMState& state, int* logical_nice);

}  // namespace nestvm::runtime