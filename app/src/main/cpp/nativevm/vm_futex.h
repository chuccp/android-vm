#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

#include "nativevm/fork_mutex_reset.h"

namespace nestvm::nativevm {

class GuestThread;

class GuestFutexTable {
 public:
  using TimePoint = std::chrono::system_clock::time_point;
  using Recheck = std::function<int()>;

  GuestFutexTable() = default;
  GuestFutexTable(const GuestFutexTable&) = delete;
  GuestFutexTable& operator=(const GuestFutexTable&) = delete;

  int Wait(uint64_t address, GuestThread* thread, TimePoint deadline,
           bool timed, uint32_t bitset, const Recheck& recheck);
  int Wake(uint64_t address, unsigned count,
           uint32_t bitset = 0xffffffffu);
  int Requeue(uint64_t wait_address, uint64_t wake_address, unsigned wake_count,
              unsigned requeue_count);
  void Cancel(GuestThread* thread);
  size_t WaiterCount(uint64_t address) const;
  void ResetMutexesAfterForkChild() { ResetMutexAfterForkChild(mutex_); }

 private:
  struct Waiter {
    uint64_t address = 0;
    GuestThread* thread = nullptr;
    bool queued = true;
    bool woken = false;
    uint32_t bitset = 0xffffffffu;
    std::condition_variable changed;
  };

  struct Bucket {
    std::deque<std::shared_ptr<Waiter>> waiters;
  };

  Bucket* FindBucketLocked(uint64_t address, bool create);
  std::shared_ptr<Waiter> PopWaiterLocked(Bucket& bucket);
  std::shared_ptr<Waiter> PopMatchingWaiterLocked(Bucket& bucket,
                                                  uint32_t bitset);
  void RemoveWaiterLocked(const std::shared_ptr<Waiter>& waiter);

  mutable std::mutex mutex_;
  std::map<uint64_t, Bucket> buckets_;
};

}  // namespace nestvm::nativevm
