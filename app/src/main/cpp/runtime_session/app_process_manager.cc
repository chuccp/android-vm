#include "runtime_session/app_process_manager.h"

#include <utility>

namespace dexvm::session {
namespace {

thread_local std::shared_ptr<AppProcess> g_current_process;

}  // namespace

AppProcessManager& AppProcessManager::Instance() {
  static AppProcessManager manager;
  return manager;
}

int32_t AppProcessManager::Create(const std::string& runtime_dex_path,
                                  const std::string& apk_path) {
  auto process = std::make_shared<AppProcess>();
  std::lock_guard<std::mutex> lock(mu_);
  process->id = next_id_++;
  process->native_pid = ++next_native_pid_;
  auto uid = uid_by_apk_path_.find(apk_path);
  if (uid == uid_by_apk_path_.end()) {
    process->native_uid = next_native_uid_++;
    uid_by_apk_path_[apk_path] = process->native_uid;
  } else {
    process->native_uid = uid->second;
  }
  process->runtime_dex_path = runtime_dex_path;
  process->apk_path = apk_path;
  const int32_t id = process->id;
  processes_[id] = std::move(process);
  return id;
}

int32_t AppProcessManager::AllocateChildPid() {
  std::lock_guard<std::mutex> lock(mu_);
  return ++next_native_pid_;
}

std::shared_ptr<AppProcess> AppProcessManager::Find(int32_t id) const {
  std::lock_guard<std::mutex> lock(mu_);
  auto found = processes_.find(id);
  return found == processes_.end() ? nullptr : found->second;
}

std::shared_ptr<AppProcess> AppProcessManager::Active() const {
  std::lock_guard<std::mutex> lock(mu_);
  auto found = processes_.find(active_id_);
  return found == processes_.end() ? nullptr : found->second;
}

bool AppProcessManager::SetActive(int32_t id) {
  std::lock_guard<std::mutex> lock(mu_);
  auto found = processes_.find(id);
  if (found == processes_.end()) return false;
  active_id_ = id;
  return true;
}

void AppProcessManager::Release(int32_t id) {
  std::lock_guard<std::mutex> lock(mu_);
  processes_.erase(id);
  if (active_id_ == id) active_id_ = 0;
}

void AppProcessManager::SetWindowSize(int32_t id, int32_t width, int32_t height) {
  auto process = Find(id);
  if (process == nullptr) return;
  process->window_width.store(width, std::memory_order_relaxed);
  process->window_height.store(height, std::memory_order_relaxed);
}

void BindCurrentAppProcess(std::shared_ptr<AppProcess> process) {
  g_current_process = std::move(process);
}

std::shared_ptr<AppProcess> CurrentAppProcess() {
  return g_current_process;
}

}  // namespace dexvm::session
