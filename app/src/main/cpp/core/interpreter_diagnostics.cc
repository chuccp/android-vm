#include "core/interpreter_diagnostics.h"

#include <atomic>
#include <string>
#include <utility>
#include <vector>

#include "core/builtins_api/thread.h"
#include "core/interpreter.h"

namespace dexvm::runtime {
namespace {

std::vector<std::string> g_guest_trace_patterns;
std::atomic<bool> g_guest_trace_on{false};
thread_local std::atomic<bool> g_guest_execution_cancelled{false};
thread_local VMState *g_current_vm_state = nullptr;

} // namespace

bool GuestTraceEnabled() {
  return g_guest_trace_on.load(std::memory_order_relaxed);
}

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
  if (g_current_vm_state != nullptr) {
    g_current_vm_state->execution_cancel_requested.store(
        true, std::memory_order_release);
    return;
  }
  g_guest_execution_cancelled.store(true, std::memory_order_release);
  const GuestSchedOps *ops = GuestSched();
  if (ops != nullptr && ops->request_stop != nullptr)
    ops->request_stop();
}

void RequestGuestExecutionCancelForState(void *state) {
  if (state != nullptr) {
    static_cast<VMState *>(state)->execution_cancel_requested.store(
        true, std::memory_order_release);
  }
}

void SetCurrentVMStateForExecution(VMState *state) {
  g_current_vm_state = state;
}

void ResetGuestExecutionCancel() {
  if (g_current_vm_state != nullptr) {
    g_current_vm_state->execution_cancel_requested.store(
        false, std::memory_order_release);
    return;
  }
  g_guest_execution_cancelled.store(false, std::memory_order_release);
}

bool GuestExecutionCancelled() {
  if (g_current_vm_state != nullptr) {
    return g_current_vm_state->execution_cancel_requested.load(
        std::memory_order_relaxed);
  }
  return g_guest_execution_cancelled.load(std::memory_order_relaxed);
}

} // namespace dexvm::runtime
