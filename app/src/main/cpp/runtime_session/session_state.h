#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace dexvm::session {

// Input and presentation state owned by one VM application process. The fields
// retain the original single-slot overwrite semantics within that process.
struct SessionState {
  std::mutex mu;
  bool running = false;
  bool active = false;
  bool stop_requested = false;
  bool reset_ui_requested = false;
  uint32_t pending_object_click = 0;
  uint32_t pending_focus_object = 0;
  int32_t pending_focus_value = 0;
  uint32_t pending_adapter_object = 0;
  int32_t pending_adapter_position = -1;
  int64_t pending_adapter_id = -1;
  uint32_t pending_selection_object = 0;
  int32_t pending_selection_position = -1;
  uint32_t pending_long_object = 0;
  uint32_t pending_text_object = 0;
  std::string pending_text;
  uint32_t pending_seek_object = 0;
  int32_t pending_seek_progress = 0;
  int32_t pending_seek_phase = 0;
  uint32_t pending_rating_object = 0;
  int32_t pending_rating_milli = 0;
  uint32_t pending_drawer_object = 0;
  int32_t pending_drawer_open = 0;
  uint32_t pending_menu_object = 0;
  int32_t pending_menu_index = 0;
  uint32_t pending_fields_object = 0;
  int32_t pending_fields_a = 0;
  int32_t pending_fields_b = 0;
  int32_t pending_fields_c = 0;
  uint32_t pending_popup_token = 0;
  int32_t pending_popup_kind = 0;
  int32_t pending_popup_index = 0;
  int32_t pending_window_width = 0;
  int32_t pending_window_height = 0;
  std::deque<std::vector<uint8_t>> frames;
};

SessionState& CurrentSessionState();
bool SessionWakePredicate(void* state);

}  // namespace dexvm::session
