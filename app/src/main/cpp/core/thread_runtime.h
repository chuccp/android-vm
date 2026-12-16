#pragma once
// OS 线程模型下的 VM 线程运行时公共入口（core 内部 + native/contract 边界）。
//
// 线程模型：一个 guest Java 线程 = 一个宿主 OS 线程（std::thread/pthread，
// 4MB 栈）。每个线程拥有自己的 ExecutionContext 与 JNIEnv 槽位；主线程也由
// 独立 OS 线程承载。本头只暴露跨模块接缝，不暴露实现结构体。
#include <cstddef>
#include <cstdint>

namespace dexvm::runtime {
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
// GC STW 轮询点（解释器每 N 条指令调用；仅在 STW 请求时阻塞）。
void GuestSafepointPoll();
// 全局取消/退出唤醒：把全部阻塞中的 guest 线程从等待里叫醒复查谓词。
void GuestRuntimeNotifyAll();

// 当前 guest 线程 OS 栈边界（StackOverflowError 预检）。
bool CurrentGuestThreadStackBounds(uintptr_t* low, uintptr_t* high);
// GC 栈根枚举接缝：向 add 回报所有其他存活 guest OS 线程栈范围。
void GuestStacksVisitForGc(void (*add)(void*, size_t, void*), void* arg);
// 当前 guest 线程身份句柄（VmThreadContext*，供诊断/owner 标记）。
void* CurrentGuestThreadHandle();

// 外部等待接缝（UI 事件循环 / TLS 桥等）：在指定 guest 线程的阻塞等待上
// 等待谓词成立或超时；不依赖协程调度器。
void* VmThreadCurrentHandle();
void VmThreadWakeHandle(void* handle);
bool VmThreadWaitExternal(void* handle, long long deadline_ms,
                          bool (*pred)(void*), void* arg);
long long VmThreadNowMs();

// 收卷：主入口函数返回后不再等待残留非 daemon 线程（设备考生命周期链用）。
void RequestGuestSessionStop();

// 非 Java 宿主线程（原生 pthread / 测试线程）临时接入 GC 根枚举与安全点：
// 在当前 OS 线程建立轻量 guest 线程记录（不建立 Java Thread peer / JNIEnv）。
void* VmThreadAttachCurrentForGc(VMState* state);
void VmThreadDetachCurrentForGc(void* handle);

// JNI AttachCurrentThread 等原生宿主线程首次进入 Java 世界时调用：
// 建立 VmThreadCtx + ExecutionContext，并触发 lifecycle hooks（per-thread
// JNIEnv + GuestThread 原生上下文）；返回不透明 handle（可为 nullptr）。
void* GuestThreadAttachCurrentLazy(VMState* state);
void GuestThreadDetachCurrentLazy(void* handle);

}  // namespace dexvm::runtime