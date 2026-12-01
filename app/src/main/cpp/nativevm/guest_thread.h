#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_thread_context.h"
#include "nativevm/guest_address_space.h"

namespace dexvm::nativevm {

class GuestThreadManager;

enum class GuestThreadState {
  kRunnable,
  kRunning,
  kBlocked,
  kInNative,
  kTerminated,
};

struct GuestTlsState {
  uint64_t block = 0;
  uint64_t errno_address = 0;
  std::map<uint32_t, uint64_t> pthread_specific;
};

struct GuestThreadResult {
  bool ok = false;
  uint64_t value = 0;
  uint64_t steps = 0;
  uint64_t first_pc = 0;
  uint64_t last_pc = 0;
  std::string error;
};

class GuestThread {
 public:
  GuestThread(const GuestThread&) = delete;
  GuestThread& operator=(const GuestThread&) = delete;
  ~GuestThread() = default;

  uint32_t tid() const { return tid_; }
  bool is_main() const { return main_; }
  GuestThreadState state() const {
    return state_.load(std::memory_order_acquire);
  }
  void SetState(GuestThreadState state) {
    state_.store(state, std::memory_order_release);
  }
  A64ThreadContext& context() { return context_; }
  A64Cpu& cpu() { return *cpu_; }
  GuestTlsState& tls() { return tls_; }
  uint64_t stack_base() const { return stack_base_; }
  uint64_t stack_size() const { return stack_size_; }

 private:
  friend class GuestThreadManager;

  GuestThread(uint32_t tid, bool main, uint64_t stack_base, uint64_t stack_size,
              uint64_t tls_block, uint64_t errno_address,
              GuestAddressSpace& address_space, A64Cpu::ExternalCall external_call);

  uint32_t tid_ = 0;
  bool main_ = false;
  std::atomic<GuestThreadState> state_{GuestThreadState::kRunnable};
  A64ThreadContext context_;
  GuestTlsState tls_;
  uint64_t stack_base_ = 0;
  uint64_t stack_size_ = 0;
  std::unique_ptr<A64Cpu> cpu_;

  std::thread carrier_;
  bool started_ = false;
  bool detached_ = false;
  bool completed_ = false;
  std::mutex completion_mutex_;
  std::condition_variable completion_cv_;
  GuestThreadResult result_;
};

class GuestThreadManager {
 public:
  GuestThreadManager(GuestAddressSpace& address_space,
                     A64Cpu::ExternalCall external_call);
  GuestThreadManager(const GuestThreadManager&) = delete;
  GuestThreadManager& operator=(const GuestThreadManager&) = delete;
  ~GuestThreadManager();

  GuestThread* CreateMain(std::string* error);
  GuestThread* Create(std::string* error);
  GuestThread* Find(uint32_t tid);
  GuestThread* Current();
  const GuestThread* Current() const;

  bool Start(GuestThread* thread, uint64_t pc,
             const std::vector<uint64_t>& arguments, std::string* error);
  GuestThreadResult Run(GuestThread* thread, uint64_t pc,
                        const std::vector<uint64_t>& arguments,
                        uint64_t max_steps = 1000000);
  int Join(uint32_t tid, uint64_t* result, std::string* error);
  int Detach(uint32_t tid, std::string* error);
  uint64_t GetSpecific(GuestThread* thread, uint32_t key) const;
  void SetSpecific(GuestThread* thread, uint32_t key, uint64_t value);
  uint64_t ErrnoAddress(GuestThread* thread) const;

 private:
  GuestThread* CreateThread(bool main, std::string* error);

  GuestAddressSpace& address_space_;
  A64Cpu::ExternalCall external_call_;
  std::mutex mutex_;
  std::map<uint32_t, std::unique_ptr<GuestThread>> threads_;
  uint32_t next_tid_ = 1;
  uint32_t main_tid_ = 0;
};

}  // namespace dexvm::nativevm
