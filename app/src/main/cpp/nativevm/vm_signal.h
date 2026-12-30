#pragma once

#include <atomic>
#include <cstdint>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>

#include "nativevm/a64_cpu.h"
#include "nativevm/fork_mutex_reset.h"
#include "nativevm/vm_thread.h"

namespace nestvm::nativevm {

class GuestAddressSpace;

class GuestSignalDispatcher {
 public:
  GuestSignalDispatcher(GuestAddressSpace& address_space,
                        GuestThreadManager& threads);
  ~GuestSignalDispatcher();

  static bool IsSignalSymbol(const std::string& name);
  void SetForkedChild(bool forked_child) { forked_child_process_ = forked_child; }

  void SetProcessIdentity(uint32_t process_id) {
    process_id_ = process_id != 0 ? process_id
                                  : static_cast<uint32_t>(::getpid());
  }
  bool HandleExternal(const std::string& name, A64Cpu& cpu,
                      std::string* error);
  // rt_sigaction/rt_sigprocmask 原始系统调用（arm64 kernel struct sigaction 布局）。
  bool SyscallRtSigaction(uint64_t signal_number, uint64_t act_address,
                          uint64_t old_address, uint64_t sigset_size,
                          int* out_errno);
  bool SyscallRtSigprocmask(uint64_t how, uint64_t set_address,
                            uint64_t old_address, uint64_t sigset_size,
                            GuestThread* caller, int* out_errno);
  bool SendProcessSignal(int signal_number);
  bool HasPendingSignal(uint64_t mask);
  bool WaitForPendingSignal(uint64_t mask, bool nonblocking,
                            uint32_t *signal_number);
  bool Deliver(int signal_number, GuestThread* thread, A64Cpu& cpu,
               std::string* error, bool apply_context = false);
  bool HandleFault(A64FaultKind kind, A64Cpu& cpu, std::string* error);
  bool CheckPending(A64Cpu& cpu, std::string* error);

 private:
  struct SignalAction {
    uint64_t handler = 0;
    uint64_t mask = 0;
    uint32_t flags = 0;
    uint64_t restorer = 0;
  };

  struct ThreadState {
    uint64_t blocked = 0;
    uint64_t pending = 0;
    uint64_t frame = 0;
    uint64_t alternate_stack = 0;
    uint64_t alternate_size = 0;
    uint32_t alternate_flags = 0;
    // 当前线程正在执行 guest 信号处理程序的嵌套层数。同步故障在 handler 内
    // 再次触发时不能无限递归 Deliver（否则会打爆宿主栈），超过上限按未处理处理。
    int signal_depth = 0;
  };

  ThreadState& StateFor(GuestThread* thread);
  void SetPending(ThreadState& state, int signal_number);
  void ClearPending(ThreadState& state, int signal_number);
  bool QueueSignal(int signal_number, GuestThread* thread, A64Cpu& cpu,
                   std::string* error);
  bool QueueProcessSignal(int signal_number, GuestThread* current,
                          A64Cpu& cpu, std::string* error);
  void TerminateThreadGroup(int signal_number);
  void StopThreadGroup();
  void ContinueThreadGroup();
  int SetErrno(GuestThread* thread, int errno_value);
  bool WriteSet(uint64_t address, uint64_t mask);
  bool ReadSet(uint64_t address, uint64_t* mask) const;
  void PostSignal(int signal_number, GuestThread* thread);
  public:
  void ResetMutexesAfterForkChild() {
    ResetMutexAfterForkChild(mutex_);
    ResetMutexAfterForkChild(timer_mutex_);
    ResetMutexAfterForkChild(stop_mutex_);
  }
 private:
  void StartTimer(GuestThread* target,
                  std::chrono::microseconds value,
                  std::chrono::microseconds interval);

  GuestAddressSpace& address_space_;
  GuestThreadManager& threads_;
  std::mutex mutex_;
  std::condition_variable pending_cv_;
  std::mutex timer_mutex_;
  std::condition_variable timer_cv_;
  std::thread timer_thread_;
  bool timer_stop_ = false;
  uint64_t timer_generation_ = 0;
  std::chrono::steady_clock::time_point timer_deadline_;
  std::chrono::microseconds timer_interval_{0};
  GuestThread* timer_target_ = nullptr;
  std::map<GuestThread*, ThreadState> thread_states_;
  std::map<int, SignalAction> actions_;
  std::atomic<uint64_t> pending_signal_count_{0};
  std::atomic<bool> process_stopped_{false};
  std::mutex stop_mutex_;
  std::condition_variable stop_cv_;
  uint32_t process_id_ = 0;
  bool forked_child_process_ = false;
};

}  // namespace nestvm::nativevm
