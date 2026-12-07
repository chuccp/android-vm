#pragma once

#include <cstdint>

namespace dexvm::session {

struct GuestWindowSize {
  int32_t width;
  int32_t height;
};

GuestWindowSize CurrentGuestWindowSize();
void SetGuestWindowSize(int32_t width, int32_t height);

}  // namespace dexvm::session
