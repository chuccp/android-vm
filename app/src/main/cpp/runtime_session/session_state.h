#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "model/input_types.h"

namespace nestvm::session {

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
  // 宿主 vsync 帧信号：宿主 Choreographer 每个 vsync 调 nativeBeginFrame 递增
  // frame_seq 并记录帧时间；UI 帧循环把它当作帧边界（每边界至多出一帧）。
  // 先写 frame_time_nanos 再发布 frame_seq（release/acquire 配对）。
  std::atomic<uint64_t> frame_seq{0};
  std::atomic<int64_t> frame_time_nanos{0};
  // 「非输入唤醒」标志：宿主 vsync 等只写 eventfd、不落任何 pending_* 输入字段的
  // 唤醒源必须在这里留痕。SessionWakePredicate 原本只看输入字段，于是这类唤醒
  // 会让 epoll_wait 返回后谓词仍为假，VmThreadWaitEventLoop 带着剩余超时重新睡
  // 回去 —— 宿主驱动下的帧边界因此每次都退到 last_boundary+21ms 兜底，而不是
  // 跟着 vsync 走。UI 帧循环在等待返回后清零，保证一次唤醒只消费一次、不空转。
  std::atomic<bool> wake_pending{false};
  // 帧循环本次等待是否在等「下一帧边界」。为假时（等 Looper 消息 / 纯空闲）
  // 不认 vsync 唤醒，否则 guest UI 线程会在界面毫无变化时也按 60Hz 空转。
  std::atomic<bool> frame_work_pending{false};
  // Guest task currently parked in the 50ms session wait. Native input wakes it
  // immediately instead of waiting for the next timer tick.
  void* waiting_task = nullptr;
};

SessionState& CurrentSessionState();
bool SessionWakePredicate(void* state);

}  // namespace nestvm::session
