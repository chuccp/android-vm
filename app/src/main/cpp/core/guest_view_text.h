#pragma once

// 停建宿主 View 后，反射 widget 的文本状态保存在 guest 侧影子表里
// （实现见 contract/host_jni/runtime_contract.cpp）。属性导出
// （bridge/ui_bridge_protocol.cc）经此读取，供宿主画布自绘文本。

#include <cstdint>
#include <string>

namespace dexvm::runtime {

struct VObject;

struct GuestViewTextSnapshot {
  bool has_text = false;
  std::string text;          // UTF-8
  bool has_text_size = false;
  float text_size = 0.0f;    // px
  bool has_text_color = false;
  int32_t text_color = 0;    // ARGB
  bool has_title = false;
  std::string title;         // Toolbar 标题（UTF-8）
  bool has_subtitle = false;
  std::string subtitle;      // Toolbar 副标题（UTF-8）
};

// 该 view 是否登记过影子文本状态。
bool GetGuestViewTextState(VObject* view, GuestViewTextSnapshot* out);

// 反射 TextView 的默认字号（14sp → px，按 guest scaledDensity）。
float GuestViewDefaultTextSizePx();

}  // namespace dexvm::runtime
