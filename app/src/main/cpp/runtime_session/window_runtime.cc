#include "runtime_session/window_runtime.h"

#include <atomic>

#include "runtime_session/app_process_manager.h"

namespace nestvm::session {
namespace {

std::atomic<int32_t> g_guest_window_width{kDefaultAppWindowWidth};
std::atomic<int32_t> g_guest_window_height{kDefaultAppWindowHeight};

}  // namespace

AppWindowSize CurrentAppWindowSize() {
  if (auto process = CurrentAppProcess()) {
    return {process->window_width.load(std::memory_order_relaxed),
            process->window_height.load(std::memory_order_relaxed)};
  }
  return {g_guest_window_width.load(std::memory_order_relaxed),
          g_guest_window_height.load(std::memory_order_relaxed)};
}

void SetAppWindowSize(int32_t width, int32_t height) {
  if (auto process = CurrentAppProcess()) {
    process->window_width.store(width, std::memory_order_relaxed);
    process->window_height.store(height, std::memory_order_relaxed);
    return;
  }
  // 宿主 UI 线程未绑定 guest 进程上下文时，同步到当前活动进程，
  // 避免 guest 线程后续读到过期的窗口宽高并按键旧视口排版。
  if (auto active = AppProcessManager::Instance().Active()) {
    active->window_width.store(width, std::memory_order_relaxed);
    active->window_height.store(height, std::memory_order_relaxed);
  }
  g_guest_window_width.store(width, std::memory_order_relaxed);
  g_guest_window_height.store(height, std::memory_order_relaxed);
}

}  // namespace nestvm::session
