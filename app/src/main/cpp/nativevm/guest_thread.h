#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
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
struct GuestMutexState;
struct GuestCondState;
struct GuestRwLockState;
struct GuestBarrierState;
struct GuestOnceState;
struct GuestFutexState;
struct GuestCleanupHandler;

struct GuestMutexAttributes {
  int type = 0;
  int protocol = 0;
  int pshared = 0;
};

enum class GuestThreadState {
  kRunnable,
  kRunning,
  kBlocked,
  kInNative,
  kTerminated,
};

struct GuestTlsState {
  uint64_t block = 0;
  uint64_t pthread_identity = 0;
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
  A64CallTermination termination = A64CallTermination::kReturned;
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
  uint64_t pthread_identity() const { return tls_.pthread_identity; }
  uint64_t stack_base() const { return stack_base_; }
  uint64_t stack_size() const { return stack_size_; }
  bool cancellation_enabled() const {
    return cancellation_enabled_.load(std::memory_order_acquire);
  }
  bool cancellation_requested() const {
    return cancellation_requested_.load(std::memory_order_acquire);
  }
  bool asynchronous_cancellation() const {
    return asynchronous_cancellation_.load(std::memory_order_acquire);
  }
  bool should_cancel_at_point() const {
    return cancellation_enabled() && cancellation_requested();
  }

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
  std::vector<GuestCleanupHandler> cleanup_handlers_;
  std::mutex cleanup_mutex_;
  std::atomic<bool> cancellation_requested_{false};
  std::atomic<bool> cancellation_enabled_{true};
  std::atomic<bool> asynchronous_cancellation_{false};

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
  using ExitCallback =
      std::function<bool(GuestThread&, A64Cpu&, std::string*)>;

  GuestThreadManager(GuestAddressSpace& address_space,
                     A64Cpu::ExternalCall external_call);
  GuestThreadManager(const GuestThreadManager&) = delete;
  GuestThreadManager& operator=(const GuestThreadManager&) = delete;
  ~GuestThreadManager();

  GuestThread* CreateMain(std::string* error);
  GuestThread* Create(std::string* error);
  GuestThread* Find(uint32_t tid);
  GuestThread* FindByPthread(uint64_t identity);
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

  int Cancel(GuestThread* thread);
  int TestCancel(GuestThread* thread) const;
  int SetCancelState(GuestThread* thread, int state, int* old_state);
  int SetCancelType(GuestThread* thread, int type, int* old_type);
  int PushCleanup(GuestThread* thread, uint64_t node, uint64_t routine,
                  uint64_t argument);
  int PopCleanup(GuestThread* thread, uint64_t node, bool execute, A64Cpu& cpu,
                 std::string* error);
  bool RunCleanupHandlers(GuestThread* thread, A64Cpu& cpu, std::string* error);

  int MutexAttrInit(uint64_t address);
  int MutexAttrDestroy(uint64_t address);
  int MutexAttrSetType(uint64_t address, int type);
  int MutexAttrGetType(uint64_t address, int* type) const;
  int MutexAttrSetProtocol(uint64_t address, int protocol);
  int MutexAttrGetProtocol(uint64_t address, int* protocol) const;
  int MutexAttrSetPshared(uint64_t address, int pshared);
  int MutexAttrGetPshared(uint64_t address, int* pshared) const;
  int MutexInit(uint64_t address, int type, bool robust = false,
                int protocol = 0);
  int MutexDestroy(uint64_t address);
  int MutexLock(uint64_t address, GuestThread* thread);
  int MutexTryLock(uint64_t address, GuestThread* thread);
  int MutexTimedLock(uint64_t address, GuestThread* thread,
                     std::chrono::system_clock::time_point deadline);
  int MutexUnlock(uint64_t address, GuestThread* thread);
  int MutexConsistent(uint64_t address, GuestThread* thread);
  void ReleaseThreadResources(GuestThread* thread);

  int CondInit(uint64_t address);
  int CondDestroy(uint64_t address);
  int CondWait(uint64_t cond, uint64_t mutex, GuestThread* thread);
  int CondTimedWait(uint64_t cond, uint64_t mutex, GuestThread* thread,
                    std::chrono::system_clock::time_point deadline);
  int CondSignal(uint64_t address);
  int CondBroadcast(uint64_t address);

  int RwLockInit(uint64_t address);
  int RwLockDestroy(uint64_t address);
  int RwLockReadLock(uint64_t address, GuestThread* thread);
  int RwLockTryReadLock(uint64_t address, GuestThread* thread);
  int RwLockWriteLock(uint64_t address, GuestThread* thread);
  int RwLockTryWriteLock(uint64_t address, GuestThread* thread);
  int RwLockUnlock(uint64_t address, GuestThread* thread);

  int BarrierInit(uint64_t address, unsigned count);
  int BarrierDestroy(uint64_t address);
  int BarrierWait(uint64_t address, GuestThread* thread);

  int Once(uint64_t control, uint64_t init_routine, GuestThread* thread,
           std::string* error);
  int FutexWait(uint64_t address, uint32_t expected, GuestThread* thread,
                std::chrono::system_clock::time_point deadline, bool timed);
  int FutexWake(uint64_t address, unsigned count);
  int FutexRequeue(uint64_t wait_address, uint64_t wake_address,
                   unsigned wake_count, unsigned requeue_count);
  void SetExitCallback(ExitCallback callback) {
    exit_callback_ = std::move(callback);
  }

 private:
  GuestThread* CreateThread(bool main, std::string* error);
  int AcquireMutex(uint64_t address, GuestThread* thread,
                   std::chrono::system_clock::time_point deadline,
                   bool timed, bool nonblocking);
  void NotifyCancellationWaiters();

  GuestAddressSpace& address_space_;
  A64Cpu::ExternalCall external_call_;
  std::mutex mutex_;
  std::map<uint32_t, std::unique_ptr<GuestThread>> threads_;
  mutable std::mutex sync_mutex_;
  std::map<uint64_t, GuestMutexAttributes> mutex_attributes_;
  std::map<uint64_t, std::shared_ptr<GuestMutexState>> mutexes_;
  std::map<uint64_t, std::shared_ptr<GuestCondState>> conditions_;
  std::map<uint64_t, std::shared_ptr<GuestRwLockState>> rwlocks_;
  std::map<uint64_t, std::shared_ptr<GuestBarrierState>> barriers_;
  std::map<uint64_t, std::shared_ptr<GuestOnceState>> once_controls_;
  std::map<uint64_t, std::shared_ptr<GuestFutexState>> futexes_;
  ExitCallback exit_callback_;
  uint32_t next_tid_ = 1;
  uint32_t main_tid_ = 0;
};

}  // namespace dexvm::nativevm
