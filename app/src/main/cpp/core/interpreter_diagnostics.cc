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
