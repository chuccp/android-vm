#include "runtime_session/app_process_manager.h"

#include <utility>

#include "core/scope_state.h"

// 多会话：当前进程解析优先级：
//  1) 线程绑定的 AppProcess（RunAppProcess 启动线程/旧单测）；
//  2) 当前线程 VMState 对应的 AppProcess（guest 线程经 scope TLS 解析自己会话）；
//  3) 活跃 AppProcess（宿主 UI 线程，无 TLS）。
namespace dexvm::session {
namespace {

thread_local std::shared_ptr<AppProcess> t_bound_process;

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
  void* state = nullptr;
  {
    std::lock_guard<std::mutex> lock(mu_);
    auto found = processes_.find(id);
    if (found == processes_.end()) return false;
    active_id_ = id;
    state = found->second->vm_state;
  }
  dexvm::runtime::scope::SetActiveVMState(static_cast<dexvm::runtime::VMState*>(state));
  return true;
}

void AppProcessManager::Release(int32_t id) {
  bool was_active = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    processes_.erase(id);
    if (active_id_ == id) {
      active_id_ = 0;
      was_active = true;
    }
  }
  if (was_active) dexvm::runtime::scope::SetActiveVMState(nullptr);
}

void AppProcessManager::SetWindowSize(int32_t id, int32_t width, int32_t height) {
  auto process = Find(id);
  if (process == nullptr) return;
  process->window_width.store(width, std::memory_order_relaxed);
  process->window_height.store(height, std::memory_order_relaxed);
}

void AppProcessManager::SetVmState(int32_t id, void* state) {
  bool was_active = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    auto found = processes_.find(id);
    if (found == processes_.end()) return;
    found->second->vm_state = state;
    was_active = active_id_ == id;
  }
  if (was_active) {
    dexvm::runtime::scope::SetActiveVMState(static_cast<dexvm::runtime::VMState*>(state));
  }
}

std::shared_ptr<AppProcess> AppProcessManager::FindByVmState(void* state) const {
  if (state == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(mu_);
  for (const auto& entry : processes_) {
    if (entry.second->vm_state == state) return entry.second;
  }
  return nullptr;
}

void BindCurrentAppProcess(std::shared_ptr<AppProcess> process) {
  t_bound_process = std::move(process);
}

std::shared_ptr<AppProcess> CurrentAppProcess() {
  if (t_bound_process != nullptr) return t_bound_process;
  if (auto* state = dexvm::runtime::scope::CurrentVMState()) {
    if (auto process = AppProcessManager::Instance().FindByVmState(state)) {
      return process;
    }
  }
  return AppProcessManager::Instance().Active();
}

}  // namespace dexvm::session
