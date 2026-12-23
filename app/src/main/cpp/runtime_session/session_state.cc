#include "runtime_session/session_state.h"

#include "runtime_session/app_process_manager.h"

namespace nestvm::session {
namespace {

SessionState g_session_state;

}  // namespace

SessionState& CurrentSessionState() {
  if (auto process = CurrentAppProcess()) return process->session;
  return g_session_state;
}

bool SessionWakePredicate(void* state) {
  auto* session = static_cast<SessionState*>(state);
  std::lock_guard<std::mutex> lock(session->mu);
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
