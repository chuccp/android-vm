#pragma once
// 按 VMState 隔离的会话级 side-table 数据。
// 多 AppProcess 常驻同一进程时，各 framework/运行时会话态不能再用进程级
// 全局变量；调用方把原全局量收进一个 POD/struct，再通过 SessionData<T>()
// 取当前会话（按 scope::CurrentVMState() 解析）的实例。
//
// 生命周期：会话线程全部收尾后由 RunGuestMainImpl / AppProcess 清理路径调用
// EraseSessionDataFor(state) 统一析构。state == nullptr 时退回单一静态实例
// （桌面单测 / 无 VMState 的旧路径保持原行为）。
#include <cstddef>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "core/scope_state.h"

namespace nestvm::runtime {
char* SessionDataEraseStamp();

namespace detail {
struct SessionDataEntry {
  VMState* state = nullptr;
  const char* type = nullptr;
  void* ptr = nullptr;
  void (*deleter)(void*) = nullptr;
};

struct SessionDataRegistry {
  std::mutex mu;
  std::vector<SessionDataEntry> entries;
};

// 单一定义在 session_data.cc：避免 inline 函数内 static 在 hidden visibility
// 下按调用点/TU 复制，导致同一 VMState 下同一类型拿到多份互不可见的实例。
SessionDataRegistry& SessionDataGlobal();
}  // namespace detail

template <typename T>
const char* SessionDataTypeName() {
#if defined(__clang__) || defined(__GNUC__)
  return __PRETTY_FUNCTION__;
#else
  return "SessionData";
#endif
}

template <typename T>
T& SessionDataFor(VMState* state) {
  const char* type_name = SessionDataTypeName<T>();
  auto& global = detail::SessionDataGlobal();
  std::lock_guard<std::mutex> lock(global.mu);
  for (auto& entry : global.entries) {
    if (entry.state == state && std::strcmp(entry.type, type_name) == 0) {
      return *static_cast<T*>(entry.ptr);
    }
  }
  T* created = new T();
  global.entries.push_back(detail::SessionDataEntry{
      state, type_name, created,
      [](void* p) { delete static_cast<T*>(p); }});
  return *created;
}

template <typename T>
T& SessionData() {
  return SessionDataFor<T>(scope::CurrentVMState());
}

// 会话收尾：析构该 VMState 拥有的全部 side-table 实例。
// 必须在该会话所有 guest 线程已停止访问 framework 之后调用。
void EraseSessionDataFor(VMState* state);

}  // namespace nestvm::runtime
