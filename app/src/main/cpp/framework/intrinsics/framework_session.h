#pragma once
// 每个 VM 会话（VMState）独立的 framework 上下文状态。
// 多 AppProcess 常驻同一进程时，Context 单例/权限/资源/主题/drawable 侧表
// 必须按会话隔离；通过 SessionData<FrameworkSession>() 取当前会话（guest 线程
// 按线程上下文的 VMState，宿主 UI 线程按前台 AppProcess，清理/引导按作用域）。
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>

#include "core/process_context.h"
#include "core/session_data.h"

namespace nestvm::runtime {

struct VObject;
struct ObjHeader;

struct FrameworkSession {

  VObject* context_resources = nullptr;
  VObject* context_assets = nullptr;
  std::map<std::string, VObject*> provider_registry;
  std::map<std::string, VObject*> resources_by_apk;
  int32_t app_theme_res_id = 0;
  std::mutex drawable_res_mu;
  // 弱引用侧表：不 Pin 对象，记录注册时的 Heap ObjectIdentity 校验地址复用。
  struct DrawableResEntry {
    uint32_t res_id = 0;
    uint32_t identity = 0;
  };
  std::unordered_map<ObjHeader*, DrawableResEntry> drawable_res;
  std::atomic<uint64_t> drawable_res_lookups{0};
  uint64_t uptime_anchor_us = 0;
};

inline FrameworkSession& FrameworkCurrentSession() {
  return SessionData<FrameworkSession>();
}

}  // namespace nestvm::runtime
