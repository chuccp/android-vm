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

#include "core/session_data.h"

namespace dexvm::runtime {

struct VObject;
struct ObjHeader;

struct ContextPermissionDefinition {
  std::string owner_package;
  std::string protection_level;
  std::string owner_certificate;
};

struct FrameworkSession {
  std::mutex ctx_state_mutex;
  std::set<std::string> ctx_granted_permissions;
  std::set<std::string> ctx_pending_permission_revocations;
  std::map<std::string, uint32_t> ctx_permission_max_sdk;
  std::string ctx_package_name;
  std::atomic<bool> ctx_package_name_ready{false};
  std::string ctx_signing_certificate;
  std::mutex ctx_permission_definitions_mutex;
  std::map<std::string, ContextPermissionDefinition> ctx_permission_definitions;
  uint32_t ctx_process_pid = 0;
  uint32_t ctx_process_uid = 0;
  std::string ctx_process_name_override;
  std::string ctx_apk_path;
  std::string ctx_native_lib_dir;

  VObject* context_pm = nullptr;
  VObject* context_app_info = nullptr;
  VObject* context_resources = nullptr;
  VObject* context_assets = nullptr;
  std::string ctx_data_dir;
  std::atomic<bool> ctx_data_dir_ready{false};
  std::string ctx_external_root;
  std::map<std::string, VObject*> provider_registry;
  std::map<std::string, VObject*> resources_by_apk;
  int32_t app_theme_res_id = 0;
  std::mutex drawable_res_mu;
  std::unordered_map<ObjHeader*, uint32_t> drawable_res;
  uint64_t uptime_anchor_us = 0;
};

inline FrameworkSession& FrameworkCurrentSession() {
  return SessionData<FrameworkSession>();
}

}  // namespace dexvm::runtime
