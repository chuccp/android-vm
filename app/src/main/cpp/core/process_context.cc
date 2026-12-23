// Per-VM process identity, permissions and guest/host path mapping.
#include "core/process_context.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <sys/stat.h>

#include "core/vm_types.h"
#include "classpath/loader_registry.h"

namespace nestvm::runtime {
void SetContextDataDir(const std::string& dir) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_data_dir = dir;
}
std::string GetContextDataDir() { return CtxDataRoot(); }
void SetContextGrantedPermissions(
    const std::vector<std::string>& permissions) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_granted_permissions.clear();
  ProcessCurrentSession().ctx_pending_permission_revocations.clear();
  ProcessCurrentSession().ctx_permission_max_sdk.clear();
  ProcessCurrentSession().ctx_granted_permissions.insert(permissions.begin(), permissions.end());
}
void SetContextPermissionMaxSdk(const std::string& permission,
                                uint32_t max_sdk) {
  if (max_sdk != 0) {
    std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
    ProcessCurrentSession().ctx_permission_max_sdk[permission] = max_sdk;
  }
}
namespace {
bool IsPlatformSignaturePermission(const std::string& permission) {
  if (permission.rfind("android.permission.BIND_", 0) == 0) return true;
  static constexpr const char* kSignaturePermissions[] = {
      "android.permission.ACCESS_SURFACE_FLINGER",
      "android.permission.CHANGE_COMPONENT_ENABLED_STATE",
      "android.permission.DELETE_PACKAGES",
      "android.permission.GRANT_RUNTIME_PERMISSIONS",
      "android.permission.INSTALL_PACKAGES",
      "android.permission.INTERACT_ACROSS_USERS",
      "android.permission.INTERACT_ACROSS_USERS_FULL",
      "android.permission.MANAGE_APP_OPS_MODES",
      "android.permission.MANAGE_USERS",
      "android.permission.MOUNT_UNMOUNT_FILESYSTEMS",
      "android.permission.READ_LOGS",
      "android.permission.REVOKE_RUNTIME_PERMISSIONS",
      "android.permission.SET_ACTIVITY_WATCHER",
      "android.permission.WRITE_SECURE_SETTINGS",
  };
  return std::find(std::begin(kSignaturePermissions),
                   std::end(kSignaturePermissions),
                   permission) != std::end(kSignaturePermissions);
}
}  // namespace

bool ContextHasPermission(const std::string& permission) {
  if (permission.empty() || IsPlatformSignaturePermission(permission)) {
    return false;
  }
  // 会话态快照（放锁后再查定义表：两把锁不嵌套，避免跨 TU 锁序死锁）。
  std::string package_name;
  std::string signing_certificate;
  {
    std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
    if (ProcessCurrentSession().ctx_granted_permissions.find(permission) ==
        ProcessCurrentSession().ctx_granted_permissions.end()) {
      return false;
    }
    auto max_sdk = ProcessCurrentSession().ctx_permission_max_sdk.find(permission);
    if (max_sdk != ProcessCurrentSession().ctx_permission_max_sdk.end() &&
        max_sdk->second < 37) {
      return false;
    }
    package_name = ProcessCurrentSession().ctx_package_name;
    signing_certificate = ProcessCurrentSession().ctx_signing_certificate;
  }
  {
    std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_permission_definitions_mutex);
    auto definition = ProcessCurrentSession().ctx_permission_definitions.find(permission);
    if (definition != ProcessCurrentSession().ctx_permission_definitions.end()) {
      const std::string& level = definition->second.protection_level;
      if ((level == "signature" || level == "signatureOrSystem") &&
          definition->second.owner_package != package_name &&
          (definition->second.owner_certificate.empty() ||
           signing_certificate.empty() ||
           definition->second.owner_certificate !=
               signing_certificate)) {
        return false;
      }
    }
  }
  return true;
}
void SetContextPackageName(const std::string& package_name) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_package_name = package_name;
  ProcessCurrentSession().ctx_package_name_ready.store(!ProcessCurrentSession().ctx_package_name.empty(),
                                 std::memory_order_release);
}
void SetContextSigningCertificate(std::string certificate) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_signing_certificate = std::move(certificate);
}
void RegisterContextPermissionDefinition(const std::string& owner_package,
                                         const std::string& permission,
                                         const std::string& protection_level,
                                         std::string owner_certificate) {
  if (permission.empty()) return;
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_permission_definitions_mutex);
  ProcessCurrentSession().ctx_permission_definitions[permission] =
      ContextPermissionDefinition{owner_package, protection_level,
                                  std::move(owner_certificate)};
}
std::string GetContextPackageName() {
  if (ProcessCurrentSession().ctx_package_name_ready.load(std::memory_order_acquire)) {
    return ProcessCurrentSession().ctx_package_name;
  }
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  return ProcessCurrentSession().ctx_package_name;
}
const std::string& CtxPackageNameRef() {
  return ProcessCurrentSession().ctx_package_name;
}
uint32_t GetContextProcessPid() {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  return ProcessCurrentSession().ctx_process_pid;
}
uint32_t GetContextProcessUid() {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  return ProcessCurrentSession().ctx_process_uid;
}
void SetContextProcessIdentity(uint32_t pid, uint32_t uid) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_process_pid = pid;
  ProcessCurrentSession().ctx_process_uid = uid;
}
std::string GetContextProcessNameOverride() {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  return ProcessCurrentSession().ctx_process_name_override;
}
void SetContextProcessNameOverride(const std::string& name) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_process_name_override = name;
}
namespace {
}  // namespace
void SetContextApkPath(const std::string& path) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_apk_path = path;
}
std::string GetContextApkPath() {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  return ProcessCurrentSession().ctx_apk_path;
}
void SetContextNativeLibDir(const std::string& dir) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_native_lib_dir = dir;
}
std::string GetContextNativeLibDir() {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  return ProcessCurrentSession().ctx_native_lib_dir;
}
bool ContextPermissionAllows(const std::string& permission, uint32_t pid,
                             uint32_t uid) {
  uint32_t cur_pid = 0;
  uint32_t cur_uid = 0;
  {
    std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
    cur_pid = ProcessCurrentSession().ctx_process_pid;
    cur_uid = ProcessCurrentSession().ctx_process_uid;
  }
  if (cur_pid != 0 && pid != 0 && pid != cur_pid) {
    return false;
  }
  if (cur_uid != 0 && uid != 0 && uid != cur_uid) {
    return false;
  }
  return ContextHasPermission(permission);
}
void ScheduleContextPermissionRevocation(const std::string& permission) {
  if (ContextHasPermission(permission)) {
    std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
    ProcessCurrentSession().ctx_pending_permission_revocations.insert(permission);
  }
}
void ApplyPendingContextPermissionRevocations() {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  for (const std::string& permission : ProcessCurrentSession().ctx_pending_permission_revocations) {
    ProcessCurrentSession().ctx_granted_permissions.erase(permission);
  }
  ProcessCurrentSession().ctx_pending_permission_revocations.clear();
}
void SetContextExternalRoot(const std::string& root) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().ctx_external_root = root;
}
std::string GetContextExternalRoot() { return CtxExternalRoot(); }
void SetContextPackageManager(VObject* pm) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().context_pm = pm;
}
void SetContextApplicationInfo(VObject* app_info) {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  ProcessCurrentSession().context_app_info = app_info;
}
VObject* GetContextApplicationInfo() {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  return ProcessCurrentSession().context_app_info;
}



const std::string& CtxDataRoot() {
  if (ProcessCurrentSession().ctx_data_dir_ready.load(std::memory_order_acquire)) {
    return ProcessCurrentSession().ctx_data_dir;
  }
  {
    std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
    if (!ProcessCurrentSession().ctx_data_dir.empty()) {
      ProcessCurrentSession().ctx_data_dir_ready.store(true, std::memory_order_release);
      return ProcessCurrentSession().ctx_data_dir;
    }
  }
  const char* env = std::getenv("NESTVM_DATA_DIR");
  std::string base = (env != nullptr && env[0] != '\0') ? env : "";
  if (base.empty()) {
    const char* tmp = std::getenv("TMPDIR");
    base = (tmp != nullptr && tmp[0] != '\0') ? tmp : "/tmp";
    if (!base.empty() && base.back() == '/') base.pop_back();
    base += "/nestvm-ctx-data";
  }
  if (!base.empty() && base.back() == '/' && base.size() > 1) base.pop_back();
  // 多 Carrier：先到者写入，其余读到同一值（单线程行为不变）。
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  if (ProcessCurrentSession().ctx_data_dir.empty()) ProcessCurrentSession().ctx_data_dir = base;
  if (!ProcessCurrentSession().ctx_data_dir.empty()) {
    ProcessCurrentSession().ctx_data_dir_ready.store(true, std::memory_order_release);
  }
  return ProcessCurrentSession().ctx_data_dir;
}

std::string ContextPackageName() {
  VObject* app = GetContextApplicationInfo();
  if (app != nullptr) {
    for (VClass* klass = app->klass; klass != nullptr;
         klass = klass->super_class) {
      for (const VField& field : klass->instance_fields) {
        if (field.name != "packageName") continue;
        ObjHeader* value = nullptr;
        std::memcpy(&value, app->field_data() + field.offset, sizeof(value));
        if (value != nullptr) {
          return static_cast<VString*>(value)->ToModifiedUtf8();
        }
        break;
      }
    }
  }
  return GetContextPackageName();
}

std::string HostPrivateDataRoot() {
  const std::string root = CtxDataRoot();
  const size_t apps = root.find("/files/apps/");
  return apps == std::string::npos ? std::string() : root.substr(0, apps);
}
bool PrefixWithSlash(const std::string& path, const std::string& prefix) {
  if (prefix.empty()) return false;
  if (path.size() < prefix.size()) return false;
  if (path.compare(0, prefix.size(), prefix) != 0) return false;
  return path.size() == prefix.size() || path[prefix.size()] == '/';
}

bool PrefixWithSlashChars(const std::string& path, const char* prefix,
                                 size_t prefix_len) {
  if (prefix_len == 0 || path.size() < prefix_len) return false;
  if (path.compare(0, prefix_len, prefix, prefix_len) != 0) return false;
  return path.size() == prefix_len || path[prefix_len] == '/';
}

// Matches <fixed_prefix><package> optionally followed by '/' and returns the
// consumed length, or 0 when the path does not belong to that package root.
size_t MatchPackagePrefix(const std::string& path, const char* fixed,
                                 size_t fixed_len, const std::string& package,
                                 bool require_tail) {
  if (package.empty() || path.size() < fixed_len + package.size()) return 0;
  if (path.compare(0, fixed_len, fixed, fixed_len) != 0) return 0;
  if (path.compare(fixed_len, package.size(), package) != 0) return 0;
  const size_t consumed = fixed_len + package.size();
  if (path.size() == consumed) return require_tail ? 0 : consumed;
  return path[consumed] == '/' ? consumed : 0;
}

std::string ContextPackageNameFast() {
  const std::string& cached = CtxPackageNameRef();
  if (!cached.empty()) return cached;
  return ContextPackageName();
}
bool VmPathAllowed(const std::string& path) {
  const std::string& guest_root = CtxDataRoot();
  if (!guest_root.empty() && PrefixWithSlash(path, guest_root)) {
    return true;
  }
  if (guest_root.empty()) return true;
  // HostPrivateDataRoot() is the prefix of the app data root before
  // "/files/apps/". Compare without allocating substrings: this runs on
  // every guest file operation.
  const size_t apps = guest_root.find("/files/apps/");
  if (apps == std::string::npos) return true;
  if (path.size() >= apps && path.compare(0, apps, guest_root, 0, apps) == 0 &&
      (path.size() == apps || path[apps] == '/')) {
    return false;
  }
  static constexpr const char* kUser0 = "/data/user/0/";
  static constexpr const char* kDataData = "/data/data/";
  static constexpr size_t kUser0Len = 13;
  static constexpr size_t kDataDataLen = 11;
  if (apps > kUser0Len && guest_root.compare(0, kUser0Len, kUser0) == 0) {
    const size_t suffix_len = apps - kUser0Len;
    if (path.size() >= kDataDataLen + suffix_len &&
        path.compare(0, kDataDataLen, kDataData, kDataDataLen) == 0 &&
        path.compare(kDataDataLen, suffix_len, guest_root, kUser0Len,
                     suffix_len) == 0) {
      const size_t end = kDataDataLen + suffix_len;
      if (path.size() == end || path[end] == '/') return false;
    }
  }
  if (apps > kDataDataLen &&
      guest_root.compare(0, kDataDataLen, kDataData) == 0) {
    const size_t suffix_len = apps - kDataDataLen;
    if (path.size() >= kUser0Len + suffix_len &&
        path.compare(0, kUser0Len, kUser0, kUser0Len) == 0 &&
        path.compare(kUser0Len, suffix_len, guest_root, kDataDataLen,
                     suffix_len) == 0) {
      const size_t end = kUser0Len + suffix_len;
      if (path.size() == end || path[end] == '/') return false;
    }
  }
  return true;
}
std::string VmPathToHost(const std::string& path) {
  if (!VmPathAllowed(path)) return "/.nestvm-denied-host-path";
  const std::string& root = CtxDataRoot();
  // Already a host-projected path under the app data root (common for paths
  // returned by framework APIs and internal VM cache paths).
  if (PrefixWithSlash(path, root)) return path;
  const std::string package = ContextPackageNameFast();
  if (package.empty()) return path;
  if (path == "/tmp" || path.rfind("/tmp/", 0) == 0) {
    const std::string tmp = root + "/cache/tmp";
    ::mkdir((root + "/cache").c_str(), 0700);
    ::mkdir(tmp.c_str(), 0700);
    return path == "/tmp" ? tmp : tmp + path.substr(4);
  }
  size_t consumed = MatchPackagePrefix(path, "/data/data/", 11, package, false);
  if (consumed == 0) {
    consumed = MatchPackagePrefix(path, "/data/user/0/", 13, package, false);
  }
  if (consumed != 0) {
    return root + path.substr(consumed);
  }
  consumed = MatchPackagePrefix(path, "/data/user_de/0/", 16, package, false);
  if (consumed != 0) {
    return root + "/device_protected" + path.substr(consumed);
  }
  // /data/app/<package>/base.apk
  consumed = MatchPackagePrefix(path, "/data/app/", 10, package, true);
  if (consumed != 0) {
    if (path.size() == consumed + 9 &&
        path.compare(consumed, 9, "/base.apk") == 0) {
      const std::string host_apk = GetContextApkPath();
      if (!host_apk.empty()) return host_apk;
    }
    // /data/app/<package>/lib[/<abi>][...]
    if (path.size() >= consumed + 4 &&
        path.compare(consumed, 4, "/lib") == 0 &&
        (path.size() == consumed + 4 || path[consumed + 4] == '/')) {
      const std::string host_libs = GetContextNativeLibDir();
      if (!host_libs.empty()) {
        const size_t rest_begin = consumed + 5;
        if (path.size() <= rest_begin) return host_libs;
        const size_t slash = path.find('/', rest_begin);
        if (slash == std::string::npos) return host_libs;
        return host_libs + "/" + path.substr(slash + 1);
      }
    }
  }
  for (const char* prefix : {"/storage/emulated/0/Android/data/",
                             "/sdcard/Android/data/"}) {
    const size_t prefix_len = std::strlen(prefix);
    consumed = MatchPackagePrefix(path, prefix, prefix_len, package, false);
    if (consumed != 0) {
      return root + "/external" + path.substr(consumed);
    }
  }
  if (path.rfind("/sdcard/", 0) == 0) {
    return "/storage/emulated/0/" + path.substr(8);
  }
  return path;
}

std::string HostPathToGuest(const std::string& path) {
  const std::string package = ContextPackageName();
  if (package.empty()) return path;
  const std::string root = CtxDataRoot();
  if (path == root) return "/data/user/0/" + package;
  if (path.rfind(root + "/", 0) == 0) {
    const std::string suffix = path.substr(root.size());
    if (suffix.rfind("/external", 0) == 0) {
      return "/storage/emulated/0/Android/data/" + package +
             suffix.substr(std::string("/external").size());
    }
    if (suffix.rfind("/device_protected", 0) == 0) {
      return "/data/user_de/0/" + package +
             suffix.substr(std::string("/device_protected").size());
    }
    return "/data/user/0/" + package + suffix;
  }
  const std::string host_apk = GetContextApkPath();
  if (!host_apk.empty() && path == host_apk) {
    return "/data/app/" + package + "/base.apk";
  }
  const std::string host_libs = GetContextNativeLibDir();
  if (!host_libs.empty() && path.rfind(host_libs, 0) == 0) {
    return "/data/app/" + package + "/lib/arm64" +
           path.substr(host_libs.size());
  }
  return path;
}


std::string CtxExternalRoot() {
  std::lock_guard<std::mutex> lock(ProcessCurrentSession().ctx_state_mutex);
  if (ProcessCurrentSession().ctx_external_root.empty()) return "/storage/emulated/0";
  return ProcessCurrentSession().ctx_external_root;
}

namespace {
// classpath 通过注入解析器获取 guest->host 路径映射，避免反向包含 core 头文件。
struct ClasspathPathResolverRegistrar {
  ClasspathPathResolverRegistrar() {
    nestvm::classpath::SetHostPathResolver(&VmPathToHost);
  }
};
const ClasspathPathResolverRegistrar g_classpath_path_resolver_registrar;
}  // namespace

}  // namespace nestvm::runtime
