#pragma once

#include <atomic>
#include <cstdint>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "nativevm/a64_cpu.h"
#include "nativevm/guest_thread.h"

namespace dexvm::nativevm {

class GuestAddressSpace;

class GuestSignalDispatcher {
 public:
  GuestSignalDispatcher(GuestAddressSpace& address_space,
                        GuestThreadManager& threads);
  ~GuestSignalDispatcher();

  static bool IsSignalSymbol(const std::string& name);
  bool HandleExternal(const std::string& name, A64Cpu& cpu,
                      std::string* error);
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
  };

  ThreadState& StateFor(GuestThread* thread);
  void SetPending(ThreadState& state, int signal_number);
  void ClearPending(ThreadState& state, int signal_number);
  bool QueueSignal(int signal_number, GuestThread* thread, A64Cpu& cpu,
                   std::string* error);
  int SetErrno(GuestThread* thread, int errno_value);
  bool WriteSet(uint64_t address, uint64_t mask);
  bool ReadSet(uint64_t address, uint64_t* mask) const;
  void PostSignal(int signal_number, GuestThread* thread);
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
};

}  // namespace dexvm::nativevm
