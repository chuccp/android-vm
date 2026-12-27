#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "model/app_window.h"
#include "runtime_session/session_state.h"

namespace nestvm::session {

// One VM-owned application process. Independent processes never share a guest
// heap, frame queue, input queue, linker, or lifecycle driver.
struct AppProcess {
  static constexpr int32_t kGuestVmInitPid = 10000;

  int32_t id = 0;
  int32_t native_pid = 0;
  int32_t native_uid = 0;
  int32_t virtual_parent_pid = kGuestVmInitPid;
  std::string apk_path;
  std::string runtime_dex_path;
  void* vm_state = nullptr;
  SessionState session;
  std::mutex progress_mu;
  std::string progress;
  std::mutex starting_window_mu;
  bool starting_window_valid = false;
  uint32_t starting_window_color = 0xFFFFFFFFu;
  int32_t starting_window_gravity = 0x11;
  std::vector<uint8_t> starting_window_bitmap;
  uint32_t starting_window_icon_kind = 0;
  int32_t starting_window_icon_size_px = 0;
  std::vector<uint8_t> starting_window_icon_bitmap;
  std::vector<uint8_t> starting_window_icon_background;
  std::vector<uint8_t> starting_window_icon_foreground;
  std::mutex snapshot_mu;
  // 与桥轨成员共享同一不可变 envelope 缓冲（不再各自常驻一份 20MB+ 拷贝）。
  std::shared_ptr<const std::vector<uint8_t>> last_view_tree;
  std::atomic<int32_t> window_width{kDefaultAppWindowWidth};
  std::atomic<int32_t> window_height{kDefaultAppWindowHeight};
  // 宿主侧运行统计（切换面板展示）：本进程的 guest OS 线程 CPU 时间累计，
  // 以 /proc/self/task/<tid>/stat 的 utime+stime 计；堆占用直接读 VMState::heap。
  std::mutex cpu_mu;
  std::set<int32_t> cpu_tids;
  int64_t cpu_exited_ms = 0;
  int64_t cpu_wall_start_ms = 0;
  int64_t cpu_last_wall_ms = 0;
  int64_t cpu_last_total_ms = 0;
  int32_t cpu_cached_deci_percent = 0;
};

class AppProcessManager {
 public:
  static AppProcessManager& Instance();

  int32_t Create(const std::string& runtime_dex_path, const std::string& apk_path);
  int32_t AllocateChildPid();
  std::shared_ptr<AppProcess> Find(int32_t id) const;
  std::shared_ptr<AppProcess> Active() const;
  bool SetActive(int32_t id);
  void Release(int32_t id);
  void SetWindowSize(int32_t id, int32_t width, int32_t height);
  // 多会话：绑定/解绑该进程当前的 VMState；活跃进程会同步更新全局 active
  // VMState（宿主 UI 线程无 TLS 时的兜底解析）。
  void SetVmState(int32_t id, void* state);
  std::shared_ptr<AppProcess> FindByVmState(void* state) const;
  // 查询指定进程当前堆占用/上限（字节）和 CPU 占用（千分比%，10 = 1.0%）。
  // 进程不存在或尚未建立 VMState 时返回 false。
  bool QueryMetrics(int32_t id, uint64_t* heap_used, uint64_t* heap_capacity,
                    int32_t* cpu_deci_percent) const;

 private:
  AppProcessManager() = default;

  mutable std::mutex mu_;
  std::map<int32_t, std::shared_ptr<AppProcess>> processes_;
  std::map<std::string, int32_t> uid_by_apk_path_;
  int32_t active_id_ = 0;
  int32_t next_id_ = 1;
  int32_t next_native_pid_ = AppProcess::kGuestVmInitPid;
  int32_t next_native_uid_ = 10000;
};

void BindCurrentAppProcess(std::shared_ptr<AppProcess> process);
std::shared_ptr<AppProcess> CurrentAppProcess();
void NoteGuestThreadStarted(void* vm_state);
void NoteGuestThreadExited(void* vm_state);

}  // namespace nestvm::session
