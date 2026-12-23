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

} // namespace nestvm::nativevm
