#pragma once
// Process-level guest identity and virtual file-system path mapping shared by
// core IO/class loading and framework intrinsics. All state is per VM session.
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "core/session_data.h"

namespace nestvm::runtime {

struct VObject;

struct ContextPermissionDefinition {
  std::string owner_package;
  std::string protection_level;
  std::string owner_certificate;
};

struct ProcessSession {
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
  std::string ctx_data_dir;
  std::atomic<bool> ctx_data_dir_ready{false};
  std::string ctx_external_root;
  VObject* context_pm = nullptr;
  VObject* context_app_info = nullptr;
};

inline ProcessSession& ProcessCurrentSession() {
  return SessionData<ProcessSession>();
}

const std::string& CtxDataRoot();
std::string CtxExternalRoot();
std::string ContextPackageName();
std::string ContextPackageNameFast();
std::string HostPrivateDataRoot();
bool PrefixWithSlash(const std::string& path, const std::string& prefix);
bool PrefixWithSlashChars(const std::string& path, const char* prefix, size_t prefix_len);
size_t MatchPackagePrefix(const std::string& path, const char* fixed,
                          size_t fixed_len, const std::string& package,
                          bool require_tail);
bool VmPathAllowed(const std::string& path);
std::string VmPathToHost(const std::string& path);
std::string HostPathToGuest(const std::string& path);

void SetContextDataDir(const std::string& dir);
std::string GetContextDataDir();
void SetContextGrantedPermissions(const std::vector<std::string>& permissions);
void SetContextPermissionMaxSdk(const std::string& permission, uint32_t max_sdk);
void SetContextPackageName(const std::string& package_name);
void SetContextSigningCertificate(std::string certificate);
void RegisterContextPermissionDefinition(const std::string& owner_package,
                                         const std::string& permission,
                                         const std::string& protection_level,
                                         std::string owner_certificate);
bool ContextHasPermission(const std::string& permission);
std::string GetContextPackageName();
const std::string& CtxPackageNameRef();
uint32_t GetContextProcessPid();
uint32_t GetContextProcessUid();
void SetContextProcessIdentity(uint32_t pid, uint32_t uid);
std::string GetContextProcessNameOverride();
void SetContextProcessNameOverride(const std::string& name);
void SetContextApkPath(const std::string& path);
std::string GetContextApkPath();
void SetContextNativeLibDir(const std::string& dir);
std::string GetContextNativeLibDir();
bool ContextPermissionAllows(const std::string& permission, uint32_t pid, uint32_t uid);
void ScheduleContextPermissionRevocation(const std::string& permission);
void ApplyPendingContextPermissionRevocations();
void SetContextExternalRoot(const std::string& root);
std::string GetContextExternalRoot();
void SetContextPackageManager(VObject* pm);
void SetContextApplicationInfo(VObject* app_info);
VObject* GetContextApplicationInfo();

}  // namespace nestvm::runtime
