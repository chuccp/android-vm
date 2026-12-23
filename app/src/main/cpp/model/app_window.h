#pragma once

#include <cstdint>

namespace nestvm::session {

struct AppWindowSize {
  int32_t width;
  int32_t height;
};

enum class AppWindowType : uint8_t {
  kActivity = 1,
  kDialog = 2,
  kPopup = 3,
  kSystemOverlay = 4,
};

// App-side logical window. SceneLayer is the display projection of this
// object; the host never creates a second guest window model.
struct AppWindow {
  uint32_t process_id = 0;
  uint32_t window_id = 0;
  AppWindowType window_type = AppWindowType::kActivity;
  uint32_t root_view_id = 0;
  uint32_t token = 0;
  bool focus = false;
  bool visibility = false;
  int32_t bounds[4] = {0, 0, 0, 0};
  int32_t insets[4] = {0, 0, 0, 0};
  uint32_t surface_state = 0;
  uint32_t generation = 1;
};

// C++ fallback window; host UI applies its own surface size before launch.
constexpr int32_t kDefaultAppWindowWidth = 720;
constexpr int32_t kDefaultAppWindowHeight = 1600;

}  // namespace nestvm::session
