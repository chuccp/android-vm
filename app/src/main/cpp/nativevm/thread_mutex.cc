#include "nativevm/guest_thread.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>
#include <atomic>
#if defined(__ANDROID__)
#include <android/log.h>
#include <unistd.h>
#endif

#include "nativevm/thread_internal.h"


extern "C" void DexVmGuestNativeBlockBegin();
extern "C" void DexVmGuestNativeBlockEnd();
namespace {
struct GuestBlockSafeScope {
  GuestBlockSafeScope() { DexVmGuestNativeBlockBegin(); }
  ~GuestBlockSafeScope() { DexVmGuestNativeBlockEnd(); }
};
}

namespace dexvm::nativevm {
namespace { thread_local int g_diag_tls_held = 0; }
int DiagTlsHeldMutexCount() { return g_diag_tls_held; }
void DiagTlsResetHeld() { g_diag_tls_held = 0; }
int GuestThreadManager::MutexAttrInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutex_attributes_[address] = GuestMutexAttributes{};
  return 0;
}

int GuestThreadManager::MutexAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutex_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::MutexAttrSetType(uint64_t address, int type) {
  if (type < 0 || type > 2)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  found->second.type = type;
  return 0;
}

int GuestThreadManager::MutexAttrGetType(uint64_t address, int *type) const {
  if (type == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  *type = found->second.type;
  return 0;
}

int GuestThreadManager::MutexAttrSetProtocol(uint64_t address, int protocol) {
  if (protocol != 0 && protocol != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  found->second.protocol = protocol;
  return 0;
}

int GuestThreadManager::MutexAttrGetProtocol(uint64_t address,
                                             int *protocol) const {
  if (protocol == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  *protocol = found->second.protocol;
  return 0;
}

int GuestThreadManager::MutexAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::MutexAttrGetPshared(uint64_t address,
                                            int *pshared) const {
  if (pshared == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

int GuestThreadManager::MutexInit(uint64_t address, int type, bool robust,
                                  int protocol) {
  if (address == 0)
    return EINVAL;
  auto state = std::make_shared<GuestMutexState>();
  state->type = type;
  state->protocol = protocol;
  state->robust = robust;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutexes_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::MutexDestroy(uint64_t address) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end())
      return 0;
    state = found->second;
  }
  if (!state->native.try_lock())
    return EBUSY;
  if (state->owner_tid != 0) {
    state->native.unlock();
    return EBUSY;
  }
  state->native.unlock();
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutexes_.erase(address);
  return 0;
}

static std::atomic<int> g_diag_mtx_logs{0};
static std::atomic<uint64_t> g_diag_dump_addr{0};
static inline void DiagMtx(const char* fmt, ...);
static inline uint64_t MtxGuestCaller(GuestThread* thread) {
  uint64_t fp = thread->cpu().ReadX(29);
  uint64_t prev = 0, ret = 0;
  if (fp == 0 || !thread->cpu().ReadGuestMemory(fp, &prev, 8) || prev == 0 ||
      !thread->cpu().ReadGuestMemory(prev + 8, &ret, 8)) return 0;
  return ret;
}
static inline void MtxDiagPush(GuestMutexState* state, char op, uint32_t tid,
                               uint32_t owner, unsigned depth, uint64_t lr,
                               uint64_t fp, uint64_t caller) {
  if (state == nullptr) return;
  unsigned slot = state->diag_next++ & 31u;
  state->diag[slot].op = op;
  state->diag[slot].tid = tid;
  state->diag[slot].host = static_cast<int>(::gettid());
  state->diag[slot].owner = owner;
  state->diag[slot].depth = depth;
  state->diag[slot].lr = lr;
  state->diag[slot].fp = fp;
  state->diag[slot].caller = caller;
}
#if defined(__ANDROID__)
static void MtxDiagDump(GuestMutexState* state, uint64_t address, unsigned count) {
  unsigned start = state->diag_next >= count ? state->diag_next - count : 0;
  __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                      "hist addr=0x%llx next=%u",
                      static_cast<unsigned long long>(address), state->diag_next);
  for (unsigned i = 0; i < count; ++i) {
    const GuestMutexState::DiagEvent& e = state->diag[(start + i) & 31u];
    if (e.op == 0) continue;
    __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                        "hist addr=0x%llx #%u op=%c tid=%u host=%d owner=%u depth=%u lr=0x%llx fp=0x%llx caller=0x%llx",
                        static_cast<unsigned long long>(address), start + i, e.op,
                        e.tid, e.host, e.owner, e.depth,
                        static_cast<unsigned long long>(e.lr),
                        static_cast<unsigned long long>(e.fp),
                        static_cast<unsigned long long>(e.caller));
  }
}
#endif
int GuestThreadManager::AcquireMutex(
    uint64_t address, GuestThread *thread,
    std::chrono::system_clock::time_point deadline, bool timed,
    bool nonblocking) {
  if (address == 0 || thread == nullptr)
    return EINVAL;
  std::unique_ptr<GuestBlockSafeScope> block_scope;
  if (!nonblocking) block_scope.reset(new GuestBlockSafeScope());
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = mutexes_[address];
    if (!entry) {
      entry = std::make_shared<GuestMutexState>();
      // bionic 静态初始化互斥量语义：未经过 pthread_mutex_init 的静态
      // pthread_mutex_t 在首 32 位里编码类型（PTHREAD_MUTEX_KIND_OFFSET_NP=14，
      // PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP = (1<<14)）。锁字低 14 位为 0
      // 表示尚未被使用，据此还原递归/错误检查类型，避免递归静态锁被当成普通锁
      // 返回 EDEADLK（实证：libsgmainso 的递归静态锁 pthread_mutex_lock 自锁）。
      uint32_t raw = 0;
      if (thread->cpu().ReadGuestMemory(address, &raw, 4) &&
          (raw & 0x3FFFu) == 0) {
        uint32_t kind = (raw >> 14) & 0x3u;
        if (kind == 1 || kind == 2) entry->type = static_cast<int>(kind);
      }
    }
    state = entry;
  }
  int spins = 0;
  for (;;) {
    if (thread->should_cancel_at_point())
      return ECANCELED;
    if (state->not_recoverable)
      return ENOTRECOVERABLE;
    bool acquired = false;
    if (nonblocking) {
      acquired = state->native.try_lock();
    } else if (timed) {
      acquired = state->native.try_lock_until(
          std::min(deadline, std::chrono::system_clock::now() +
                                 kCancellationPollInterval));
    } else {
      acquired = state->native.try_lock_for(kCancellationPollInterval);
    }
    if (!acquired) {
      if (nonblocking)
        return EBUSY;
      if (timed && std::chrono::system_clock::now() >= deadline) {
        return ETIMEDOUT;
      }
      ++spins;
#if defined(__ANDROID__)
      if (spins == 25) {
        uint64_t caller = 0;
        thread->cpu().ReadGuestMemory(thread->cpu().ReadX(31) + 8, &caller, 8);
        __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                            "wait tid=%u host=%d addr=0x%llx owner=%u depth=%u lr=0x%llx caller=0x%llx",
                            thread->tid(), static_cast<int>(::gettid()),
                            static_cast<unsigned long long>(address),
                            state->owner_tid, state->depth,
                            static_cast<unsigned long long>(thread->cpu().ReadX(30)),
                            static_cast<unsigned long long>(caller));
        uint64_t expected = 0;
        if (g_diag_dump_addr.compare_exchange_strong(expected, address)) {
          MtxDiagDump(state.get(), address, 32);
        }
      }
#endif
      continue;
    }
#if defined(__ANDROID__)
    if (spins >= 25) {
      __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                          "got tid=%u host=%d addr=0x%llx spins=%d newowner=%u",
                          thread->tid(), static_cast<int>(::gettid()),
                          static_cast<unsigned long long>(address), spins,
                          state->owner_tid);
    }
#endif
    if (state->not_recoverable) {
      state->native.unlock();
      return ENOTRECOVERABLE;
    }
    if (state->owner_tid == thread->tid() && state->type != 1) {
#if defined(__ANDROID__)
      static std::atomic<int> self_logs{0};
      int self_idx = self_logs.fetch_add(1);
      if (self_idx < 30) {
        uint64_t guest_caller = 0;
        thread->cpu().ReadGuestMemory(thread->cpu().ReadX(31) + 8,
                                      &guest_caller, 8);
        __android_log_print(
            ANDROID_LOG_INFO, "DexVmMtx",
            "SELF tid=%u host=%d addr=0x%llx type=%d depth=%u lr=0x%llx caller=0x%llx",
            thread->tid(), static_cast<int>(::gettid()),
            static_cast<unsigned long long>(address), state->type,
            state->depth,
            static_cast<unsigned long long>(thread->cpu().ReadX(30)),
            static_cast<unsigned long long>(guest_caller));
        if (self_idx < 10) {
          uint64_t fp = thread->cpu().ReadX(29);
          for (int fi = 0; fi < 14 && fp != 0; ++fi) {
            uint64_t prev = 0, ret = 0;
            if (!thread->cpu().ReadGuestMemory(fp, &prev, 8) ||
                !thread->cpu().ReadGuestMemory(fp + 8, &ret, 8) ||
                prev == fp) {
              break;
            }
            __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                                "SELFFRAME tid=%u #%d fp=0x%llx ret=0x%llx",
                                thread->tid(), fi,
                                static_cast<unsigned long long>(fp),
                                static_cast<unsigned long long>(ret));
            fp = prev;
          }
        }
      }
#endif
      if (state->diag[(state->diag_next - 1) & 31u].op != 'D') {
        MtxDiagPush(state.get(), 'D', thread->tid(), state->owner_tid,
                    state->depth, thread->cpu().ReadX(30), thread->cpu().ReadX(29), MtxGuestCaller(thread));
      }
      state->native.unlock();
      return nonblocking ? EBUSY : EDEADLK;
    }
    if (state->owner_tid == thread->tid()) {
      ++state->depth;
    } else {
      state->owner_tid = thread->tid();
      state->depth = 1;
    }
    ++g_diag_tls_held;
    MtxDiagPush(state.get(), 'A', thread->tid(), state->owner_tid,
                state->depth, thread->cpu().ReadX(30), thread->cpu().ReadX(29), MtxGuestCaller(thread));
#if defined(__ANDROID__)
    if (thread->is_main() && g_diag_mtx_logs.fetch_add(1) < 4000) {
      uint64_t caller = 0;
      thread->cpu().ReadGuestMemory(thread->cpu().ReadX(31) + 8, &caller, 8);
      __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                          "ACQ tid=%u host=%d addr=0x%llx depth=%u caller=0x%llx",
                          thread->tid(), static_cast<int>(::gettid()),
                          static_cast<unsigned long long>(address), state->depth,
                          static_cast<unsigned long long>(caller));
    }
#endif
    return state->inconsistent ? EOWNERDEAD : 0;
  }
}

int GuestThreadManager::MutexLock(uint64_t address, GuestThread *thread) {
  return AcquireMutex(address, thread,
                      std::chrono::system_clock::time_point::max(), false,
                      false);
}

int GuestThreadManager::MutexTryLock(uint64_t address, GuestThread *thread) {
  return AcquireMutex(address, thread,
                      std::chrono::system_clock::time_point::max(), false,
                      true);
}

int GuestThreadManager::MutexTimedLock(
    uint64_t address, GuestThread *thread,
    std::chrono::system_clock::time_point deadline) {
  return AcquireMutex(address, thread, deadline, true, false);
}

int GuestThreadManager::MutexUnlock(uint64_t address, GuestThread *thread) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end() || thread == nullptr) {
#if defined(__ANDROID__)
      static std::atomic<int> early_logs{0};
      if (early_logs.fetch_add(1) < 40) {
        __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                            "UNLOCK_MISS addr=0x%llx thread=%p cur=%p",
                            static_cast<unsigned long long>(address),
                            static_cast<void*>(thread),
                            static_cast<void*>(Current()));
      }
#endif
      return EPERM;
    }
    state = found->second;
  }
  if (state->owner_tid != thread->tid() || state->depth == 0) {
    MtxDiagPush(state.get(), 'X', thread->tid(), state->owner_tid,
                state->depth, thread->cpu().ReadX(30), thread->cpu().ReadX(29), MtxGuestCaller(thread));
#if defined(__ANDROID__)
    if (thread != nullptr && thread->is_main() && g_diag_mtx_logs.fetch_add(1) < 4000) {
      __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                          "RELFAIL tid=%u host=%d addr=0x%llx owner=%u depth=%u",
                          thread->tid(), static_cast<int>(::gettid()),
                          static_cast<unsigned long long>(address),
                          state->owner_tid, state->depth);
    }
#endif
    return EPERM;
  }
  --state->depth;
#if defined(__ANDROID__)
  if (thread->is_main() && g_diag_mtx_logs.fetch_add(1) < 4000) {
    __android_log_print(ANDROID_LOG_INFO, "DexVmMtx",
                        "REL tid=%u host=%d addr=0x%llx depth=%u",
                        thread->tid(), static_cast<int>(::gettid()),
                        static_cast<unsigned long long>(address), state->depth);
  }
#endif
  const bool needs_recovery_check =
      state->depth == 0 && state->inconsistent && state->robust;
  if (state->depth == 0) {
    state->owner_tid = 0;
    if (needs_recovery_check) {
      state->inconsistent = false;
      state->not_recoverable = true;
    }
  }
  if (state->depth == 0 && g_diag_tls_held > 0) --g_diag_tls_held;
  MtxDiagPush(state.get(), 'R', thread->tid(), state->owner_tid,
              state->depth, thread->cpu().ReadX(30), thread->cpu().ReadX(29), MtxGuestCaller(thread));
  state->native.unlock();
  return needs_recovery_check ? ENOTRECOVERABLE : 0;
}

int GuestThreadManager::MutexConsistent(uint64_t address, GuestThread *thread) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end() || thread == nullptr)
      return EINVAL;
    state = found->second;
  }
  if (state->owner_tid != thread->tid() || !state->inconsistent) {
    return EPERM;
  }
  state->inconsistent = false;
  return 0;
}

void GuestThreadManager::ReleaseThreadResources(GuestThread *thread) {
  if (thread == nullptr)
    return;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  for (auto &entry : mutexes_) {
    GuestMutexState &state = *entry.second;
    if (state.owner_tid != thread->tid())
      continue;
    const unsigned depth = state.depth;
    state.owner_tid = 0;
    state.depth = 0;
    if (state.robust) {
      state.inconsistent = true;
    }
    for (unsigned i = 0; i < depth; ++i)
      state.native.unlock();
  }
}

int GuestThreadManager::SpinInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  auto state = std::make_shared<GuestSpinState>();
  std::lock_guard<std::mutex> lock(sync_mutex_);
  spinlocks_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::SpinDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = spinlocks_.find(address);
  if (found == spinlocks_.end())
    return 0;
  if (found->second->locked.test(std::memory_order_acquire))
    return EBUSY;
  spinlocks_.erase(found);
  return 0;
}

int GuestThreadManager::SpinLock(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = spinlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestSpinState>();
    state = entry;
  }
  while (state->locked.test_and_set(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  return 0;
}

int GuestThreadManager::SpinTryLock(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = spinlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestSpinState>();
    state = entry;
  }
  return state->locked.test_and_set(std::memory_order_acquire) ? EBUSY : 0;
}

int GuestThreadManager::SpinUnlock(uint64_t address) {
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = spinlocks_.find(address);
    if (found == spinlocks_.end())
      return EINVAL;
    state = found->second;
  }
  if (!state->locked.test(std::memory_order_relaxed))
    return EPERM;
  state->locked.clear(std::memory_order_release);
  return 0;
}

} // namespace dexvm::nativevm
