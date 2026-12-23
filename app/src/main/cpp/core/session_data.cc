#include "core/session_data.h"

#include <algorithm>

namespace nestvm::runtime {

namespace detail {
SessionDataRegistry& SessionDataGlobal() {
  static SessionDataRegistry registry;
  return registry;
}
}  // namespace detail

void EraseSessionDataFor(VMState* state) {
  if (state == nullptr) return;
  auto& global = detail::SessionDataGlobal();
  std::vector<detail::SessionDataEntry> dropped;
  {
    std::lock_guard<std::mutex> lock(global.mu);
    auto& entries = global.entries;
    for (auto it = entries.begin(); it != entries.end();) {
      if (it->state == state) {
        dropped.push_back(*it);
        it = entries.erase(it);
      } else {
        ++it;
      }
    }
  }
  // 析构可能在锁外进行（某些会话态的析构会关闭 fd / 通知 condvar）。
  for (auto& entry : dropped) {
    if (entry.deleter != nullptr) entry.deleter(entry.ptr);
  }
}

}  // namespace nestvm::runtime
