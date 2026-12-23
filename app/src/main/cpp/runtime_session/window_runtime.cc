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
  g_guest_window_width.store(width, std::memory_order_relaxed);
  g_guest_window_height.store(height, std::memory_order_relaxed);
}

}  // namespace nestvm::session
