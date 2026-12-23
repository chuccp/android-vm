// VM-owned deadline queue with generation-based cancellation.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <unordered_map>

#include "runtime_lib/mutex.h"

namespace nestvm::runtime_lib {

using VmTimerTimePoint = std::chrono::steady_clock::time_point;

struct VmTimerToken {
  uint64_t key = 0;
  uint64_t generation = 0;

  explicit operator bool() const noexcept {
    return key != 0 && generation != 0;
  }
};

struct VmExpiredTimer {
  VmTimerToken token{};
  VmTimerTimePoint deadline{};
  void* payload = nullptr;
};

class VmTimerQueue {
 public:
  VmTimerQueue() = default;
  VmTimerQueue(const VmTimerQueue&) = delete;
  VmTimerQueue& operator=(const VmTimerQueue&) = delete;

  // Schedules one active timer per key. A later schedule for the same key
  // invalidates the old generation without needing to remove it immediately.
  VmTimerToken Schedule(uint64_t key, VmTimerTimePoint deadline,
                        void* payload = nullptr);

  template <typename Rep, typename Period>
  VmTimerToken ScheduleAfter(
      uint64_t key, const std::chrono::duration<Rep, Period>& delay,
      void* payload = nullptr) {
    return Schedule(key, std::chrono::steady_clock::now() + delay, payload);
  }

  bool Cancel(VmTimerToken token);
  bool CancelKey(uint64_t key);

  // Returns true and removes one valid expired entry. Cancelled/stale
  // generations are discarded while searching from the queue head.
  bool PopExpired(VmTimerTimePoint now, VmExpiredTimer* expired);

  bool PeekNextDeadline(VmTimerTimePoint* deadline) const;
  size_t Size() const;
  void Clear();

 private:
  struct TimerKey {
    VmTimerTimePoint deadline{};
    uint64_t sequence = 0;
  };

  struct TimerKeyLess {
    bool operator()(const TimerKey& left, const TimerKey& right) const noexcept {
      if (left.deadline != right.deadline) {
        return left.deadline < right.deadline;
      }
      return left.sequence < right.sequence;
    }
  };

  struct TimerEntry {
    VmTimerToken token{};
    void* payload = nullptr;
  };

  bool IsActiveLocked(VmTimerToken token) const;
  void PruneStaleFrontLocked() const;

  mutable VmMutex mu_;
  mutable std::map<TimerKey, TimerEntry, TimerKeyLess> timers_;
  std::unordered_map<uint64_t, uint64_t> active_generations_;
  uint64_t next_generation_ = 0;
  uint64_t next_sequence_ = 0;
};

}  // namespace nestvm::runtime_lib
