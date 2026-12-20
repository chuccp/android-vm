#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "runtime_session/session_state.h"

namespace dexvm::session {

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
  std::mutex snapshot_mu;
  std::vector<uint8_t> last_view_tree;
  std::atomic<int32_t> window_width{720};
  std::atomic<int32_t> window_height{1280};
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

}  // namespace dexvm::session
