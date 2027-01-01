#include "runtime_session/app_process_manager.h"

#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "core/interpreter.h"
#include "core/thread_runtime.h"
#include "core/scope_state.h"
#include "memory/heap.h"

// 多会话：当前进程解析优先级：
//  1) 线程绑定的 AppProcess（RunAppProcess 启动线程/旧单测）；
//  2) 当前线程 VMState 对应的 AppProcess（guest 线程经 scope TLS 解析自己会话）；
//  3) 活跃 AppProcess（宿主 UI 线程，无 TLS）。
namespace nestvm::session {
namespace {

thread_local std::shared_ptr<AppProcess> t_bound_process;
thread_local int32_t t_cpu_app_process_id = 0;

int32_t NativeTid() {
  return static_cast<int32_t>(::syscall(SYS_gettid));
}

int64_t MonotonicMs() {
  struct timespec ts {};
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

int64_t ClockTicksPerSecond() {
  static const int64_t ticks = [] {
    long value = sysconf(_SC_CLK_TCK);
    return value > 0 ? static_cast<int64_t>(value) : 100;
  }();
  return ticks;
}

// /proc/self/task/<tid>/stat 的 utime+stime（毫秒）；线程已退出返回 0。
int64_t ReadTaskCpuMs(int32_t tid) {
  if (tid <= 0) return 0;
  char path[64];
  std::snprintf(path, sizeof(path), "/proc/self/task/%d/stat", tid);
  FILE* file = std::fopen(path, "r");
  if (file == nullptr) return 0;
  char buffer[512];
  const char* line = std::fgets(buffer, sizeof(buffer), file);
  std::fclose(file);
  if (line == nullptr) return 0;
  const char* rparen = std::strrchr(buffer, ')');
  if (rparen == nullptr) return 0;
  unsigned long long utime = 0;
  unsigned long long stime = 0;
  // comm 之后从 field 3(state) 开始：跳过 state 与 10 个字段（ppid..cmajflt）。
  if (std::sscanf(rparen + 2,
                  "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu",
                  &utime, &stime) != 2) {
    return 0;
  }
  const int64_t total_ticks = static_cast<int64_t>(utime + stime);
  return total_ticks * 1000 / ClockTicksPerSecond();
}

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
  std::shared_ptr<AppProcess> previous;
  {
    std::lock_guard<std::mutex> lock(mu_);
    auto found = processes_.find(id);
    if (found == processes_.end()) return false;
    if (active_id_ != 0 && active_id_ != id) {
      auto prev_it = processes_.find(active_id_);
      if (prev_it != processes_.end()) previous = prev_it->second;
    }
    active_id_ = id;
    state = found->second->vm_state;
  }
  // AOSP 语义：starting window 只属于正在冷启动的 Activity；切换到新前台
  // 进程后，旧进程的预览窗已消费完，不能留给下一次启动复用。
  if (previous != nullptr) {
    std::lock_guard<std::mutex> lock(previous->starting_window_mu);
    previous->starting_window_valid = false;
    previous->starting_window_bitmap.clear();
    previous->starting_window_icon_bitmap.clear();
    previous->starting_window_icon_background.clear();
    previous->starting_window_icon_foreground.clear();
  }
  nestvm::runtime::scope::SetActiveVMState(static_cast<nestvm::runtime::VMState*>(state));
  nestvm::runtime::SetForegroundGuestState(
      static_cast<nestvm::runtime::VMState*>(state));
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
  if (was_active) {
    nestvm::runtime::scope::SetActiveVMState(nullptr);
    nestvm::runtime::SetForegroundGuestState(nullptr);
  }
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
    nestvm::runtime::scope::SetActiveVMState(static_cast<nestvm::runtime::VMState*>(state));
    nestvm::runtime::SetForegroundGuestState(
        static_cast<nestvm::runtime::VMState*>(state));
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

bool AppProcessManager::QueryMetrics(int32_t id, uint64_t* heap_used,
                                     uint64_t* heap_capacity,
                                     int32_t* cpu_deci_percent) const {
  if (heap_used != nullptr) *heap_used = 0;
  if (heap_capacity != nullptr) *heap_capacity = 0;
  if (cpu_deci_percent != nullptr) *cpu_deci_percent = 0;
  if (id <= 0) return false;
  std::shared_ptr<AppProcess> process;
  void* vm_state = nullptr;
  {
    std::lock_guard<std::mutex> lock(mu_);
    auto found = processes_.find(id);
    if (found == processes_.end()) return false;
    process = found->second;
    vm_state = process->vm_state;
  }
  int32_t deci = 0;
  {
    std::lock_guard<std::mutex> lock(process->cpu_mu);
    const int64_t now = MonotonicMs();
    int64_t live_ms = 0;
    for (int32_t tid : process->cpu_tids) live_ms += ReadTaskCpuMs(tid);
    const int64_t total_ms = live_ms + process->cpu_exited_ms;
    if (process->cpu_wall_start_ms == 0) process->cpu_wall_start_ms = now;
    if (process->cpu_last_wall_ms == 0) {
      process->cpu_last_wall_ms = process->cpu_wall_start_ms;
      process->cpu_last_total_ms = 0;
    }
    const int64_t wall_delta = now - process->cpu_last_wall_ms;
    int64_t cpu_delta = total_ms - process->cpu_last_total_ms;
    if (wall_delta >= 200) {
      if (cpu_delta < 0) cpu_delta = 0;
      double percent = static_cast<double>(cpu_delta) * 100.0 / wall_delta;
      if (percent < 0) percent = 0;
      if (percent > 999.9) percent = 999.9;
      process->cpu_cached_deci_percent =
          static_cast<int32_t>(percent * 10.0 + 0.5);
      process->cpu_last_wall_ms = now;
      process->cpu_last_total_ms = total_ms;
    }
    deci = process->cpu_cached_deci_percent;
  }
  uint64_t used = 0;
  uint64_t capacity = 0;
  if (vm_state != nullptr) {
    auto* state = static_cast<nestvm::runtime::VMState*>(vm_state);
    nestvm::mem::Heap* heap = state->heap;
    if (heap != nullptr) {
      used = static_cast<uint64_t>(heap->bytes_allocated());
      capacity = static_cast<uint64_t>(heap->capacity());
    }
  }
  if (heap_used != nullptr) *heap_used = used;
  if (heap_capacity != nullptr) *heap_capacity = capacity;
  if (cpu_deci_percent != nullptr) *cpu_deci_percent = deci;
  return true;
}

void NoteGuestThreadStarted(void* vm_state) {
  if (vm_state == nullptr) return;
  auto process = AppProcessManager::Instance().FindByVmState(vm_state);
  if (process == nullptr) return;
  const int32_t tid = NativeTid();
  std::lock_guard<std::mutex> lock(process->cpu_mu);
  if (process->cpu_wall_start_ms == 0) process->cpu_wall_start_ms = MonotonicMs();
  process->cpu_tids.insert(tid);
  t_cpu_app_process_id = process->id;
}

void NoteGuestThreadExited(void* vm_state) {
  const int32_t process_id = t_cpu_app_process_id;
  t_cpu_app_process_id = 0;
  auto process = process_id > 0
                     ? AppProcessManager::Instance().Find(process_id)
                     : nullptr;
  if (process == nullptr && vm_state != nullptr) {
    process = AppProcessManager::Instance().FindByVmState(vm_state);
  }
  if (process == nullptr) return;
  const int32_t tid = NativeTid();
  const int64_t cpu_ms = ReadTaskCpuMs(tid);
  std::lock_guard<std::mutex> lock(process->cpu_mu);
  if (process->cpu_tids.erase(tid) > 0) {
    process->cpu_exited_ms += cpu_ms;
  }
}

void BindCurrentAppProcess(std::shared_ptr<AppProcess> process) {
  t_bound_process = std::move(process);
}

std::shared_ptr<AppProcess> CurrentAppProcess() {
  if (t_bound_process != nullptr) return t_bound_process;
  if (auto* state = nestvm::runtime::scope::CurrentVMState()) {
    if (auto process = AppProcessManager::Instance().FindByVmState(state)) {
      return process;
    }
  }
  return AppProcessManager::Instance().Active();
}

}  // namespace nestvm::session
