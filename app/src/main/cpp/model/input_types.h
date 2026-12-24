#pragma once

#include <cstdint>
#include <deque>
#include <string>

namespace nestvm::session {

struct TouchHistorySample {
  int64_t event_time = 0;
  float xs[16] = {};
  float ys[16] = {};
};

struct TouchEvent {
  static constexpr int32_t kMaxHistory = 8;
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
  // AOSP InputDispatcher motion batching：当宿主投递的连续 ACTION_MOVE
  // 在队列里积压（目标消费落后）时，合并为一个 MotionEvent，早期采样进
  // historical（时间升序，最后一个是当前样本）。
  int32_t history_size = 0;
  TouchHistorySample history[kMaxHistory] = {};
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

// AOSP InputDispatcher motion batching：目标消费落后时，队列里积压的连续
// ACTION_MOVE（同一指针组）合并为一个 MotionEvent，早期采样写入 history。
inline void CoalesceBatchedTouchMoves(std::deque<TouchEvent>& events) {
  if (events.size() < 2) return;
  size_t i = 0;
  while (i + 1 < events.size()) {
    const TouchEvent& first = events[i];
    if ((first.action & 0xff) != 2) {
      ++i;
      continue;
    }
    size_t j = i;
    while (j + 1 < events.size()) {
      const TouchEvent& next = events[j + 1];
      if ((next.action & 0xff) != 2) break;
      if (next.pointer_count != first.pointer_count) break;
      bool same_pointers = true;
      for (int p = 0; p < first.pointer_count; ++p) {
        if (next.pointer_ids[p] != first.pointer_ids[p]) {
          same_pointers = false;
          break;
        }
      }
      if (!same_pointers) break;
      ++j;
    }
    if (j > i) {
      TouchEvent merged = events[j];  // 最新样本作为当前坐标/时间
      const size_t run = j - i;
      const size_t take = run < static_cast<size_t>(TouchEvent::kMaxHistory)
                              ? run
                              : static_cast<size_t>(TouchEvent::kMaxHistory);
      const size_t start = j - take;
      merged.history_size = static_cast<int32_t>(take);
      for (size_t k = 0; k < take; ++k) {
        const TouchEvent& src = events[start + k];
        TouchHistorySample& dst = merged.history[k];
        dst.event_time = src.event_time;
        for (int p = 0; p < 16; ++p) {
          dst.xs[p] = src.xs[p];
          dst.ys[p] = src.ys[p];
        }
      }
      events[i] = merged;
      events.erase(events.begin() + i + 1, events.begin() + j + 1);
      ++i;
    } else {
      ++i;
    }
  }
}

// 宿主 WebView 内核生命周期回调 -> guest WebView（WebViewClient/WebChromeClient）。
struct WebViewEvent {
  uint32_t object_id = 0;
  int32_t type = 0;  // 1 pageStarted / 2 pageFinished / 3 title / 4 progress / 5 error
  std::string url;
  std::string extra;
  std::string extra2;
  int32_t progress = 0;  // 进度/错误码/JS 对话框 token
};

}  // namespace nestvm::session
