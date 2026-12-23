#pragma once

#include <cstdint>

#include "model/app_window.h"

namespace nestvm::session {

AppWindowSize CurrentAppWindowSize();
void SetAppWindowSize(int32_t width, int32_t height);

inline int32_t ClampWindowWidth(int32_t width) {
  return width < 320 ? 320 : (width > 2048 ? 2048 : width);
}

inline int32_t ClampWindowHeight(int32_t height) {
  return height < 480 ? 480 : (height > 4096 ? 4096 : height);
}

}  // namespace nestvm::session
