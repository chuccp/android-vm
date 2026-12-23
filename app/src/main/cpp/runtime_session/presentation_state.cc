#include "runtime_session/presentation_state.h"

#include <utility>

#include "runtime_session/app_process_manager.h"

namespace nestvm::session {
namespace {

std::mutex g_starting_window_mu;
StartingWindowState g_starting_window;

}  // namespace

StartingWindowState SnapshotStartingWindow() {
  if (auto process = AppProcessManager::Instance().Active()) {
    std::lock_guard<std::mutex> lock(process->starting_window_mu);
    StartingWindowState result;
    result.valid = process->starting_window_valid;
    result.color = process->starting_window_color;
    result.gravity = process->starting_window_gravity;
    result.bitmap = process->starting_window_bitmap;
    result.icon_kind = process->starting_window_icon_kind;
    result.icon_size_px = process->starting_window_icon_size_px;
    result.icon_bitmap = process->starting_window_icon_bitmap;
    result.icon_background = process->starting_window_icon_background;
    result.icon_foreground = process->starting_window_icon_foreground;
    return result;
  }
  std::lock_guard<std::mutex> lock(g_starting_window_mu);
  return g_starting_window;
}

void StoreStartingWindow(StartingWindowState state) {
  if (auto process = CurrentAppProcess()) {
    std::lock_guard<std::mutex> lock(process->starting_window_mu);
    process->starting_window_valid = state.valid;
    process->starting_window_color = state.color;
    process->starting_window_gravity = state.gravity;
    process->starting_window_bitmap = std::move(state.bitmap);
    process->starting_window_icon_kind = state.icon_kind;
    process->starting_window_icon_size_px = state.icon_size_px;
    process->starting_window_icon_bitmap = std::move(state.icon_bitmap);
    process->starting_window_icon_background = std::move(state.icon_background);
    process->starting_window_icon_foreground = std::move(state.icon_foreground);
    return;
  }
  std::lock_guard<std::mutex> lock(g_starting_window_mu);
  g_starting_window = std::move(state);
}

}  // namespace nestvm::session
