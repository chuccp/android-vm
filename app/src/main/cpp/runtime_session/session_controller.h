#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace nestvm::session {

struct AppProcess;

std::shared_ptr<AppProcess> FindAppProcess(int32_t process_id);
std::string CurrentGuestPackageName();
void SetCurrentGuestPackageName(const std::string& package_name);

// Runs one complete lifecycle for a fresh or existing AppProcess. The process
// state lock, running/active transitions, BindCurrentAppProcess and final
// cleanup stay inside this controller; returns the existing status report.
// 桌面快捷方式冷启动参数：下一次 RunApkLifecycle 启动对应 APK 时消费一次。
void SetPendingAppLaunchIntent(const std::string& apk_path,
                               const std::string& action,
                               const std::string& data,
                               const std::string& target_package,
                               const std::string& target_class);
std::string RunApkLifecycle(const char* boot_path, const char* app_path);
std::string RunAppProcess(const std::shared_ptr<AppProcess>& process,
                          const char* runtime_dex_path, const char* apk_path);

}  // namespace nestvm::session
