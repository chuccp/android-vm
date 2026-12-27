#include "core/event_loop.h"
#include "core/interpreter_diagnostics.h"

#include <atomic>
#include <string>
#include <utility>
#include <vector>

#include "core/builtins_api/thread.h"
#include "core/interpreter.h"
#include "core/thread_runtime.h"
#include "core/scope_state.h"

namespace nestvm::runtime {
namespace {

std::vector<std::string> g_guest_trace_patterns;
// 多 Carrier 下 guest 代码跑在任意 Carrier 线程：取消标志与当前会话 VMState
// 必须进程级可见（同一进程同一时刻只有一个活跃 VM 会话），否则宿主的停止
// 请求只能被发起线程上的 guest 观察到。
std::atomic<bool> g_guest_execution_cancelled{false};

} // namespace

std::atomic<bool> g_guest_trace_on{false};

bool GuestTraceMatches(const std::string &descriptor) {
  for (const auto &pattern : g_guest_trace_patterns) {
    if (descriptor.find(pattern) != std::string::npos)
      return true;
  }
  return false;
}

void SetGuestMethodTrace(std::string patterns) {
  g_guest_trace_patterns.clear();
  size_t start = 0;
  while (start <= patterns.size()) {
    const size_t comma = patterns.find(',', start);
    std::string part = patterns.substr(
        start, comma == std::string::npos ? std::string::npos : comma - start);
    if (!part.empty())
      g_guest_trace_patterns.push_back(std::move(part));
    if (comma == std::string::npos)
      break;
    start = comma + 1;
  }
  g_guest_trace_on.store(!g_guest_trace_patterns.empty(),
                         std::memory_order_relaxed);
}

// nativevm 提供：递增取消代次并唤醒阻塞在原生 futex/cond/rwlock/barrier 上的线程。
// 之前取消路径只 bump 代次 + 唤醒会话事件循环，未通知 nativevm 条件变量，
// 导致停在 pthread_cond_wait/futex 的残留线程永远醒不来、RunGuestMain 收尾
// 无法返回，整个 RuntimeContext（guest heap/位图像素/JIT 代码）常驻不释放。
extern "C" __attribute__((weak)) void NestVmGuestExecutionCancelNotify();
extern "C" __attribute__((weak)) void NestVmNativeSessionCancelForState(void* state);

static inline void WakeNativeBlockedGuestThreads(VMState* state) {
  if (NestVmGuestExecutionCancelNotify != nullptr) {
    NestVmGuestExecutionCancelNotify();
  }
  // 按会话给本 NativeRuntime 的 guest 线程置持久取消标志：纯 native carrier
  // 线程没有 TLS VMState，只能依赖该标志观察取消（多会话互不影响）。
  if (state != nullptr && NestVmNativeSessionCancelForState != nullptr) {
    NestVmNativeSessionCancelForState(state);
  }
}

void RequestGuestExecutionCancel() {
  VMState* s = scope::CurrentVMState();
  if (s != nullptr) {
    s->execution_cancel_requested.store(true, std::memory_order_release);
    MarkGuestExecutionCancelPending();
    NotifySessionWaiting(s);
  } else {
    g_guest_execution_cancelled.store(true, std::memory_order_release);
    MarkGuestExecutionCancelPending();
    GuestRuntimeNotifyAll();
    GuestEventLoopWake();
  }
  WakeNativeBlockedGuestThreads(s);
}

void RequestGuestExecutionCancelForState(void* state) {
  VMState* s = static_cast<VMState*>(state);
  if (s != nullptr) {
    s->execution_cancel_requested.store(true, std::memory_order_release);
    MarkGuestExecutionCancelPending();
    NotifySessionWaiting(s);
  } else {
    g_guest_execution_cancelled.store(true, std::memory_order_release);
    MarkGuestExecutionCancelPending();
    GuestRuntimeNotifyAll();
    GuestEventLoopWake();
  }
  WakeNativeBlockedGuestThreads(s);
}

void SetCurrentVMStateForExecution(VMState* state) {
  scope::SetHostThreadVMState(state);
}

void ResetGuestExecutionCancel() {
  if (VMState* s = scope::CurrentVMState(); s != nullptr) {
    s->execution_cancel_requested.store(false, std::memory_order_release);
    return;
  }
  g_guest_execution_cancelled.store(false, std::memory_order_release);
}

bool GuestExecutionCancelled() {
  if (VMState* s = scope::CurrentVMState(); s != nullptr) {
    return s->execution_cancel_requested.load(std::memory_order_relaxed);
  }
  return g_guest_execution_cancelled.load(std::memory_order_relaxed);
}

} // namespace nestvm::runtime
