#include "runtime_session/presentation_state.h"

#include <utility>

namespace dexvm::session {
namespace {

std::mutex g_starting_window_mu;
StartingWindowState g_starting_window;

}  // namespace

StartingWindowState SnapshotStartingWindow() {
  std::lock_guard<std::mutex> lock(g_starting_window_mu);
  return g_starting_window;
}

void StoreStartingWindow(StartingWindowState state) {
  std::lock_guard<std::mutex> lock(g_starting_window_mu);
  g_starting_window = std::move(state);
}

}  // namespace dexvm::session
