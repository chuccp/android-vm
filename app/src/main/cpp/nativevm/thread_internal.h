#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace nestvm::nativevm {

inline constexpr auto kCancellationPollInterval = std::chrono::milliseconds(10);

struct GuestCleanupHandler {
  uint64_t node = 0;
  uint64_t routine = 0;
  uint64_t argument = 0;
};

struct GuestMutexState {
  struct DiagEvent {
    char op = 0;
    uint32_t tid = 0;
    int host = 0;
    uint32_t owner = 0;
    unsigned depth = 0;
    uint64_t lr = 0;
    uint64_t fp = 0;
    uint64_t caller = 0;
  };
  std::recursive_timed_mutex native;
  int type = 0;
  int protocol = 0;
  bool robust = false;
  std::atomic<bool> inconsistent{false};
  std::atomic<bool> not_recoverable{false};
  uint32_t owner_tid = 0;
  // 诊断：取锁时的宿主 tid（Java 挂接线程的 host_tid_ 恒为 -1）。
  int owner_host = -1;
  unsigned depth = 0;
  DiagEvent diag[32];
  unsigned diag_next = 0;
};

struct GuestSpinState {
  std::atomic_flag locked = ATOMIC_FLAG_INIT;
};

struct GuestCondState {
  std::condition_variable_any native;
  std::atomic<uint64_t> generation{0};
  int clock_id = 0;
};

struct GuestRwLockState {
  std::mutex gate;
  std::condition_variable changed;
  unsigned readers = 0;
  uint32_t writer_tid = 0;
};

struct GuestBarrierState {
  std::mutex gate;
  std::condition_variable changed;
  unsigned threshold = 0;
  unsigned waiting = 0;
  uint64_t generation = 0;
};

struct GuestOnceState {
  std::mutex gate;
  bool done = false;
};

class GuestThreadManager;
// 诊断：进入阻塞原语时登记「本线程在等什么」，离开时清除。
// 仅 debug.nestvm.waitgraph=1 时生效；关闭时只多一次静态布尔读，不改语义。
struct GuestBlockRecordScope {
  GuestBlockRecordScope(GuestThreadManager* manager, uint32_t tid,
                        const char* kind, uint64_t address, uint64_t aux);
  ~GuestBlockRecordScope();
  GuestBlockRecordScope(const GuestBlockRecordScope&) = delete;
  GuestBlockRecordScope& operator=(const GuestBlockRecordScope&) = delete;
  GuestThreadManager* manager;
  uint32_t tid;
};

} // namespace nestvm::nativevm
