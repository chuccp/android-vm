#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

namespace nestvm::session {

struct StartingWindowState {
  bool valid = false;
  uint32_t color = 0xFFFFFFFFu;
  int32_t gravity = 0x11;
  std::vector<uint8_t> bitmap;  // 旧 windowBackground 位图兜底
  // Android 12+ SplashScreen：0=none 1=bitmap 2=adaptive(bg+fg)
  uint32_t icon_kind = 0;
  int32_t icon_size_px = 0;
  std::vector<uint8_t> icon_bitmap;
  std::vector<uint8_t> icon_background;
  std::vector<uint8_t> icon_foreground;
};

StartingWindowState SnapshotStartingWindow();
void StoreStartingWindow(StartingWindowState state);

}  // namespace nestvm::session
