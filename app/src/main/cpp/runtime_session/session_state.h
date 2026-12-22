#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace dexvm::session {

struct TouchEvent {
  int32_t action = 0;
  int32_t pointer_count = 0;
  int64_t down_time = 0;
  int64_t event_time = 0;
  int32_t pointer_ids[16] = {};
  float xs[16] = {};
  float ys[16] = {};
  int32_t meta_state = 0;
  int32_t source = 0;
  int32_t flags = 0;
};

struct GuestKeyEvent {
  int32_t action = 0;
  int32_t key_code = 0;
  int32_t repeat_count = 0;
  int64_t down_time = 0;
  int64_t event_time = 0;
  int32_t meta_state = 0;
  int32_t device_id = -1;
  int32_t scan_code = 0;
  int32_t source = 0;
  int32_t flags = 0;
};

struct GenericMotionEvent {
  int32_t action = 0;
  int64_t down_time = 0;
  int64_t event_time = 0;
  float axes[64] = {};
  int32_t meta_state = 0;
  int32_t source = 0;
  int32_t flags = 0;
};

// 宿主 WebView 内核生命周期回调 -> guest WebView（WebViewClient/WebChromeClient）。
struct WebViewEvent {
  uint32_t object_id = 0;
  int32_t type = 0;  // 1 pageStarted / 2 pageFinished / 3 title / 4 progress / 5 error
  std::string url;
  std::string extra;
  std::string extra2;
  int32_t progress = 0;  // 进度/错误码/JS 对话框 token
};

// Input and presentation state owned by one VM application process. The fields
// retain the original single-slot overwrite semantics within that process.
struct SessionState {
  std::mutex mu;
  bool running = false;
  bool active = false;
  bool stop_requested = false;
  bool self_exited = false;  // guest Process.killProcess(self) 语义
  // 进程自毁时若已有挂起的 Activity 启动（startActivity + killProcess 重启，
  // 例如崩溃恢复/热重启）：进程结束后由宿主重新冷启该应用（AOSP 由 AMS 在新
  // 进程中拉起挂起 Activity 的等价语义）。
  bool relaunch_requested = false;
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
  int32_t pending_text_selection_start = 0;
  int32_t pending_text_selection_end = 0;
  int32_t pending_text_kind = 0;
  uint32_t pending_ime_action_object = 0;
  int32_t pending_ime_action = 0;
  uint32_t pending_seek_object = 0;
  int32_t pending_seek_progress = 0;
  int32_t pending_seek_phase = 0;
  uint32_t pending_rating_object = 0;
  int32_t pending_rating_milli = 0;
  uint32_t pending_scroll_object = 0;
  int32_t pending_scroll_x = 0;
  int32_t pending_scroll_y = 0;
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
  std::deque<TouchEvent> touch_events;
  std::deque<GuestKeyEvent> key_events;
  std::deque<GenericMotionEvent> generic_motion_events;
  std::deque<WebViewEvent> webview_events;
  std::deque<std::vector<uint8_t>> frames;
  // Guest task currently parked in the 50ms session wait. Native input wakes it
  // immediately instead of waiting for the next timer tick.
  void* waiting_task = nullptr;
};

SessionState& CurrentSessionState();
bool SessionWakePredicate(void* state);

}  // namespace dexvm::session
