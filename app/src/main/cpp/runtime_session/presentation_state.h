#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

namespace dexvm::session {

struct StartingWindowState {
  bool valid = false;
  uint32_t color = 0xFFFFFFFFu;
  int32_t gravity = 0x11;
  std::vector<uint8_t> bitmap;
};

StartingWindowState SnapshotStartingWindow();
void StoreStartingWindow(StartingWindowState state);

}  // namespace dexvm::session
