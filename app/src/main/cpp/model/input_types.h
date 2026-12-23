#pragma once

#include <cstdint>
#include <string>

namespace nestvm::session {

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

}  // namespace nestvm::session
