#include "core/session_hooks.h"

namespace nestvm::runtime {
namespace {
std::atomic<SessionResetHook> g_framework_session_reset{nullptr};
std::atomic<ProgressLineHook> g_progress_append{nullptr};
std::atomic<ProgressClearHook> g_progress_clear{nullptr};
std::atomic<DeviceContextResetHook> g_device_context_reset{nullptr};
std::atomic<GuestProcessExitHook> g_guest_process_exit{nullptr};
}

void SetFrameworkSessionResetHook(SessionResetHook hook) {
  g_framework_session_reset.store(hook, std::memory_order_release);
}

void ResetFrameworkSessionState(VMState* state) {
  SessionResetHook hook = g_framework_session_reset.load(std::memory_order_acquire);
  if (hook != nullptr) hook(state);
}

void SetSessionProgressHooks(ProgressLineHook append, ProgressClearHook clear) {
  g_progress_append.store(append, std::memory_order_release);
  g_progress_clear.store(clear, std::memory_order_release);
}

void AppendSessionProgress(const std::string& line) {
  ProgressLineHook hook = g_progress_append.load(std::memory_order_acquire);
  if (hook != nullptr) hook(line);
}

void ClearSessionProgress() {
  ProgressClearHook hook = g_progress_clear.load(std::memory_order_acquire);
  if (hook != nullptr) hook();
}

void SetDeviceContextResetHook(DeviceContextResetHook hook) {
  g_device_context_reset.store(hook, std::memory_order_release);
}

void ResetDeviceContextForSession() {
  DeviceContextResetHook hook = g_device_context_reset.load(std::memory_order_acquire);
  if (hook != nullptr) hook();
}

void SetGuestProcessExitHook(GuestProcessExitHook hook) {
  g_guest_process_exit.store(hook, std::memory_order_release);
}

void NotifyGuestProcessExit(VMState* state, bool pending_launch) {
  GuestProcessExitHook hook = g_guest_process_exit.load(std::memory_order_acquire);
  if (hook != nullptr) hook(state, pending_launch);
}
}  // namespace nestvm::runtime
