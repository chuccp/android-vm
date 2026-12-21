#pragma once
// 多会话共享的线程局部/进程级“当前 VM 会话”指针。
// 该头只含 inline 变量与内联函数，不引入额外链接依赖：
//   - dexvm_runtime（解释器/framework）与 dexvm_runtime_session（AppProcess）
//     都包含本头，链接进同一个二进制后共享同一份 TLS / atomic。
#include <atomic>

#include "core/guest_thread_tls.h"

namespace dexvm::runtime {
struct VMState;
namespace scope {

// 线程所属 VMState 存放在 GuestHotTls（core/guest_thread_tls.h）里，与
// ExecutionContext / 挂接句柄共用一次 TLS 解析：
//  - guest_state：当前 OS 线程正在执行 guest Java 代码时所属的 VMState
//    （builtins_thread 切换当前上下文时同步维护）。优先级最高：懒挂接线程/
//    guest 主线程即使宿主 UI 线程 active 指向另一个 AppProcess 也能解析到
//    自身会话。
//  - host_state：宿主线程（RunApkLifecycleImpl 启动线程等）生命周期函数
//    执行期间的会话。

// 当前前台 AppProcess 的 VMState（宿主 UI 线程没有 TLS 时回落）。
inline std::atomic<VMState*> g_active_vm_state{nullptr};

inline VMState* CurrentVMState() {
  GuestHotTls& tls = g_guest_hot_tls;
  if (tls.guest_state != nullptr) return tls.guest_state;
  if (tls.host_state != nullptr) return tls.host_state;
  return g_active_vm_state.load(std::memory_order_acquire);
}

inline VMState* CurrentVMStateFrom(GuestHotTls& tls) {
  if (tls.guest_state != nullptr) return tls.guest_state;
  if (tls.host_state != nullptr) return tls.host_state;
  return g_active_vm_state.load(std::memory_order_acquire);
}

inline void SetGuestThreadVMState(VMState* state) {
  g_guest_hot_tls.guest_state = state;
}

inline void SetHostThreadVMState(VMState* state) {
  g_guest_hot_tls.host_state = state;
}

inline void SetActiveVMState(VMState* state) {
  g_active_vm_state.store(state, std::memory_order_release);
}

// 在宿主线程上临时绑定某个 VMState（清理/引导阶段）。
struct ScopedHostVMState {
  VMState* prev = nullptr;
  explicit ScopedHostVMState(VMState* state) : prev(g_guest_hot_tls.host_state) {
    g_guest_hot_tls.host_state = state;
  }
  ~ScopedHostVMState() { g_guest_hot_tls.host_state = prev; }
  ScopedHostVMState(const ScopedHostVMState&) = delete;
  ScopedHostVMState& operator=(const ScopedHostVMState&) = delete;
};

}  // namespace scope
}  // namespace dexvm::runtime
