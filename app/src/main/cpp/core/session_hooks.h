#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace nestvm::runtime {
struct VMState;

using SessionResetHook = void (*)(VMState* state);
void SetFrameworkSessionResetHook(SessionResetHook hook);
void ResetFrameworkSessionState(VMState* state);

using ProgressLineHook = void (*)(const std::string& line);
using ProgressClearHook = void (*)();
void SetSessionProgressHooks(ProgressLineHook append, ProgressClearHook clear);
void AppendSessionProgress(const std::string& line);
void ClearSessionProgress();

using DeviceContextResetHook = void (*)();
void SetDeviceContextResetHook(DeviceContextResetHook hook);
void ResetDeviceContextForSession();

// guest 进程自退出（Process.killProcess/System.exit 同语义）宿主会话标记钩子：
// core/framework 只发出通知，runtime_session 负责写会话退出/重启标志。
using GuestProcessExitHook = void (*)(VMState* state, bool pending_launch);
void SetGuestProcessExitHook(GuestProcessExitHook hook);
void NotifyGuestProcessExit(VMState* state, bool pending_launch);

// 诊断：guest 进程自退出（Process.killProcess/System.exit）时打印调用点 guest
// 栈与最近一次抛点回溯，用于区分「崩溃兜底自杀」与「应用主动重启」。
void LogGuestExitStack(VMState* state, const char* path, int32_t arg0, bool pending_launch);

}  // namespace nestvm::runtime
