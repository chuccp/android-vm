#pragma once
// 多会话共享的线程局部/进程级“当前 VM 会话”指针。
// 该头只含 inline 变量与内联函数，不引入额外链接依赖：
//   - dexvm_runtime（解释器/framework）与 dexvm_runtime_session（AppProcess）
//     都包含本头，链接进同一个二进制后共享同一份 TLS / atomic。
#include <atomic>

namespace dexvm::runtime {
struct VMState;
namespace scope {

// 当前 OS 线程正在执行 guest Java 代码时所属的 VMState（由 builtins_thread
// 在切换 g_current_ctx 时同步维护）。优先级最高：懒挂接线程/guest 主线程
// 即使宿主 UI 线程当前 active 指向另一个 AppProcess，也能解析到自身会话。
inline thread_local VMState* g_guest_thread_vm_state = nullptr;

// 宿主线程（RunApkLifecycleImpl 启动线程等）在生命周期函数执行期间的会话。
inline thread_local VMState* g_host_thread_vm_state = nullptr;

// 当前前台 AppProcess 的 VMState（宿主 UI 线程没有 TLS 时回落）。
inline std::atomic<VMState*> g_active_vm_state{nullptr};

inline VMState* CurrentVMState() {
  if (g_guest_thread_vm_state != nullptr) return g_guest_thread_vm_state;
  if (g_host_thread_vm_state != nullptr) return g_host_thread_vm_state;
  return g_active_vm_state.load(std::memory_order_acquire);
}

inline void SetGuestThreadVMState(VMState* state) {
  g_guest_thread_vm_state = state;
}

inline void SetHostThreadVMState(VMState* state) {
  g_host_thread_vm_state = state;
}

inline void SetActiveVMState(VMState* state) {
  g_active_vm_state.store(state, std::memory_order_release);
}

// 在宿主线程上临时绑定某个 VMState（清理/引导阶段）。
struct ScopedHostVMState {
  VMState* prev = nullptr;
  explicit ScopedHostVMState(VMState* state) : prev(g_host_thread_vm_state) {
    g_host_thread_vm_state = state;
  }
  ~ScopedHostVMState() { g_host_thread_vm_state = prev; }
  ScopedHostVMState(const ScopedHostVMState&) = delete;
  ScopedHostVMState& operator=(const ScopedHostVMState&) = delete;
};

}  // namespace scope
}  // namespace dexvm::runtime
