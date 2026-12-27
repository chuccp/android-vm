#include "core/session_hooks.h"

#include "core/execution_context.h"
#include "core/interpreter.h"
#include "core/vm_types.h"

#include <cstdio>
#include <string>
#include <unistd.h>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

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

void LogGuestExitStack(VMState* state, const char* path, int32_t arg0, bool pending_launch) {
#if defined(__ANDROID__)
  const int tid = static_cast<int>(::gettid());
  if (state == nullptr) {
    __android_log_print(ANDROID_LOG_WARN, "NestVmGuestExit",
                        "path=%s arg0=%d pending_launch=%d tid=%d state=null", path, arg0,
                        pending_launch ? 1 : 0, tid);
    return;
  }
  ExecutionContext* ctx = CurrentExecutionContext();
  std::string stack;
  int frames = 0;
  for (auto it = state->frame_stack.rbegin();
       it != state->frame_stack.rend() && frames < 28; ++it, ++frames) {
    const Frame* f = *it;
    if (f == nullptr || f->method == nullptr) continue;
    const VMethod* m = f->method;
    if (!stack.empty()) stack += " <- ";
    stack += m->declaring != nullptr ? m->declaring->descriptor : "?";
    stack += ".";
    stack += m->name;
    char pc[24];
    std::snprintf(pc, sizeof(pc), "@%u", f->dex_pc);
    stack += pc;
  }
  std::string throw_bt;
  if (ctx != nullptr) {
    MaterializeThrowBacktrace(*ctx);
    for (size_t i = 0; i < ctx->last_throw_backtrace.size() && i < 12; ++i) {
      if (!throw_bt.empty()) throw_bt += " <- ";
      throw_bt += ctx->last_throw_backtrace[i];
    }
  }
  const char* exc_cls = "none";
  if (state->HasPendingException() && state->pending_exception != nullptr &&
      state->pending_exception->klass != nullptr) {
    exc_cls = state->pending_exception->klass->descriptor.c_str();
  }
  __android_log_print(ANDROID_LOG_WARN, "NestVmGuestExit",
                      "path=%s arg0=%d pending_launch=%d tid=%d main=%d frames=%d exc=%s "
                      "stack=%s",
                      path, arg0, pending_launch ? 1 : 0, tid,
                      (ctx != nullptr && ctx->is_main_guest_context) ? 1 : 0, frames, exc_cls,
                      stack.c_str());
  __android_log_print(ANDROID_LOG_WARN, "NestVmGuestExit", "last_throw=%s",
                      throw_bt.empty() ? "(none)" : throw_bt.c_str());
#else
  (void)state;
  (void)path;
  (void)arg0;
  (void)pending_launch;
#endif
}
}  // namespace nestvm::runtime
