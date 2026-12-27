// UI Bridge 最小面实现（docs 09 章 18.3）：首帧完成条件 + 桥轨 View 树
// present（缝A/缝B 消费面）。
// host present 确认为同步路径（frame-present callback 直落），envelope 全局
// 留存供 JNI 侧取走物化；自绘位图轨（PresentFrame/FrameBuffer）已退役。
#include "bridge/bridge.h"

#include <mutex>
#include <utility>

namespace nestvm::bridge {

namespace {

// 桥轨 present 全局留存（JNI nativeGetViewSnapshot 取走；本 TU 之外只读）。
// 与 UIBridge::last_view_tree_ 共享同一缓冲（shared_ptr），不再各自持一份拷贝。
std::shared_ptr<const std::vector<uint8_t>> g_last_view_tree;
std::mutex g_last_view_tree_mu;

}  // namespace

std::vector<uint8_t> CopyLastPresentedViewTree() {
  std::lock_guard<std::mutex> lock(g_last_view_tree_mu);
  return g_last_view_tree != nullptr ? *g_last_view_tree : std::vector<uint8_t>();
}

std::shared_ptr<const std::vector<uint8_t>> LastPresentedViewTreeShared() {
  std::lock_guard<std::mutex> lock(g_last_view_tree_mu);
  return g_last_view_tree;
}

void UIBridge::MarkCondition(uint32_t conditions) {
  conditions_ |= conditions;
  // "mark first guest frame"：条件集齐瞬间打标（19.6 frame-present
  // callback -> mark first guest frame），之后保持。
  if (!first_frame_marked_ && first_frame_complete()) first_frame_marked_ = true;
}

bool UIBridge::PresentViewTree(std::vector<uint8_t> envelope) {
  // 空 envelope 拒绝（空产出无画可出）。
  if (envelope.empty()) return false;
  // 一次构造、多处共享：成员留存与全局留存面指向同一不可变缓冲。
  auto shared = std::make_shared<std::vector<uint8_t>>(std::move(envelope));
  last_view_tree_ = shared;
  view_tree_present_count_++;
  {
    std::lock_guard<std::mutex> lock(g_last_view_tree_mu);
    g_last_view_tree = std::move(shared);
  }
  // 桥轨 present 确认（frame-present 回调直落）-> 标记首帧条件。
  MarkCondition(kFramePresented);
  return true;
}

}  // namespace nestvm::bridge
