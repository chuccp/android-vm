#pragma once

#include <cstdint>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>

#include "nativevm/a64_cpu.h"
#include "nativevm/guest_thread.h"

namespace dexvm::nativevm {

class GuestAddressSpace;

class GuestSignalDispatcher {
 public:
  GuestSignalDispatcher(GuestAddressSpace& address_space,
                        GuestThreadManager& threads);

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
  bool QueueSignal(int signal_number, GuestThread* thread, A64Cpu& cpu,
                   std::string* error);
  int SetErrno(GuestThread* thread, int errno_value);
  bool WriteSet(uint64_t address, uint64_t mask);
  bool ReadSet(uint64_t address, uint64_t* mask) const;

  GuestAddressSpace& address_space_;
  GuestThreadManager& threads_;
  std::mutex mutex_;
  std::condition_variable pending_cv_;
  std::map<GuestThread*, ThreadState> thread_states_;
  std::map<int, SignalAction> actions_;
};

}  // namespace dexvm::nativevm
