#include "runtime_session/session_state.h"

#include "runtime_session/app_process_manager.h"

#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

namespace nestvm::session {
namespace {

SessionState g_session_state;

}  // namespace

SessionState& CurrentSessionState() {
  if (auto process = CurrentAppProcess()) return process->session;
  return g_session_state;
}

// 非输入唤醒（宿主 vsync 等）是否参与谓词判定。debug.nestvm.nowake=1 关掉，
// 用于 A/B「帧节奏跟随 vsync」与「退到 21ms 兜底」两种口径。
bool WakePendingEnabled() {
  static const bool enabled = []() {
#if defined(__ANDROID__)
    char prop[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.nowake", prop) > 0 && prop[0] == '1') {
      return false;
    }
#endif
    return true;
  }();
  return enabled;
}

bool SessionWakePredicate(void* state) {
  auto* session = static_cast<SessionState*>(state);
  std::lock_guard<std::mutex> lock(session->mu);
  if (WakePendingEnabled() &&
      session->wake_pending.load(std::memory_order_acquire) &&
      session->frame_work_pending.load(std::memory_order_acquire)) {
    return true;
  }
  return session->stop_requested || session->pending_object_click != 0 ||
         session->pending_focus_object != 0 || session->pending_adapter_object != 0 ||
         session->pending_selection_object != 0 || session->pending_long_object != 0 ||
         session->pending_text_object != 0 || session->pending_seek_object != 0 ||
         session->pending_ime_action_object != 0 || !session->touch_events.empty() ||
         !session->key_events.empty() ||
         !session->generic_motion_events.empty() ||
         !session->webview_events.empty() ||
         session->pending_rating_object != 0 || session->pending_scroll_object != 0 ||
         session->pending_drawer_object != 0 ||
         session->pending_menu_object != 0 || session->pending_fields_object != 0 ||
         session->pending_popup_token != 0 || session->pending_window_width > 0 ||
         session->reset_ui_requested;
}

}  // namespace nestvm::session
