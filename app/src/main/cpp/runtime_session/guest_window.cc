#include "runtime_session/guest_window.h"

#include <atomic>

#include "runtime_session/app_process_manager.h"

namespace dexvm::session {
namespace {

constexpr int32_t kDefaultGuestWindowWidth = 720;
constexpr int32_t kDefaultGuestWindowHeight = 1280;

std::atomic<int32_t> g_guest_window_width{kDefaultGuestWindowWidth};
std::atomic<int32_t> g_guest_window_height{kDefaultGuestWindowHeight};

}  // namespace

GuestWindowSize CurrentGuestWindowSize() {
  if (auto process = CurrentAppProcess()) {
    return {process->window_width.load(std::memory_order_relaxed),
            process->window_height.load(std::memory_order_relaxed)};
  }
  return {g_guest_window_width.load(std::memory_order_relaxed),
          g_guest_window_height.load(std::memory_order_relaxed)};
}

void SetGuestWindowSize(int32_t width, int32_t height) {
  if (auto process = CurrentAppProcess()) {
    process->window_width.store(width, std::memory_order_relaxed);
    process->window_height.store(height, std::memory_order_relaxed);
    return;
  }
  g_guest_window_width.store(width, std::memory_order_relaxed);
  g_guest_window_height.store(height, std::memory_order_relaxed);
}

}  // namespace dexvm::session
