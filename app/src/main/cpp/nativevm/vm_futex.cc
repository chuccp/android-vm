#include "nativevm/vm_futex.h"

// core 侧 GC 安全点登记（builtins_thread.cc）：guest Java 线程阻塞在 futex/sem/cond/
// barrier 期间不算「没到安全点」。声明必须在文件作用域。
extern "C" void NestVmGuestNativeBlockBegin();
extern "C" void NestVmGuestNativeBlockEnd();

#include <cerrno>
#include <utility>

#include "nativevm/vm_thread.h"

namespace nestvm::nativevm {

GuestFutexTable::Bucket* GuestFutexTable::FindBucketLocked(uint64_t address,
                                                           bool create) {
  auto found = buckets_.find(address);
  if (found != buckets_.end()) return &found->second;
  if (!create) return nullptr;
  return &buckets_[address];
}

std::shared_ptr<GuestFutexTable::Waiter> GuestFutexTable::PopWaiterLocked(
    Bucket& bucket) {
  while (!bucket.waiters.empty()) {
    auto waiter = std::move(bucket.waiters.front());
    bucket.waiters.pop_front();
    if (!waiter->queued) continue;
    waiter->queued = false;
    return waiter;
  }
  return nullptr;
}

std::shared_ptr<GuestFutexTable::Waiter>
GuestFutexTable::PopMatchingWaiterLocked(Bucket& bucket, uint32_t bitset) {
  for (auto it = bucket.waiters.begin(); it != bucket.waiters.end();) {
    auto waiter = *it;
    if (!waiter->queued) {
      it = bucket.waiters.erase(it);
      continue;
    }
    if ((waiter->bitset & bitset) == 0) {
      ++it;
      continue;
    }
    bucket.waiters.erase(it);
    waiter->queued = false;
    return waiter;
  }
  return nullptr;
}

void GuestFutexTable::RemoveWaiterLocked(
    const std::shared_ptr<Waiter>& waiter) {
  Bucket* bucket = FindBucketLocked(waiter->address, false);
  if (bucket == nullptr) return;
  for (auto it = bucket->waiters.begin(); it != bucket->waiters.end(); ++it) {
    if (it->get() == waiter.get()) {
      bucket->waiters.erase(it);
      break;
    }
  }
  waiter->queued = false;
}

int GuestFutexTable::Wait(uint64_t address, GuestThread* thread,
                          TimePoint deadline, bool timed,
                          uint32_t bitset, const Recheck& recheck) {
  if (address == 0 || thread == nullptr || !recheck || bitset == 0)
    return EINVAL;
  auto waiter = std::make_shared<Waiter>();
  waiter->address = address;
  waiter->thread = thread;
  waiter->bitset = bitset;
  std::unique_lock<std::mutex> lock(mutex_);
  const int initial = recheck();
  if (initial != 0) return initial;
  FindBucketLocked(address, true)->waiters.push_back(waiter);
  auto ready = [&] {
    return waiter->woken || thread->should_cancel_at_point();
  };
  bool completed = true;
  // 阻塞期间本线程不跑字节码，必须登记成 GC 安全点，否则 BeginGcStw 会一直等它。
  NestVmGuestNativeBlockBegin();
  if (timed) {
    completed = waiter->changed.wait_until(lock, deadline, ready);
  } else {
    waiter->changed.wait(lock, ready);
  }
  NestVmGuestNativeBlockEnd();
  if (waiter->queued) RemoveWaiterLocked(waiter);
  if (waiter->woken) return 0;
  if (thread->should_cancel_at_point()) return ECANCELED;
  return completed ? EAGAIN : ETIMEDOUT;
}

int GuestFutexTable::Wake(uint64_t address, unsigned count, uint32_t bitset) {
  if (bitset == 0) return EINVAL;
  std::lock_guard<std::mutex> lock(mutex_);
  Bucket* bucket = FindBucketLocked(address, false);
  if (bucket == nullptr) return 0;
  unsigned woken = 0;
  while (woken < count) {
    auto waiter = PopMatchingWaiterLocked(*bucket, bitset);
    if (!waiter) break;
    waiter->woken = true;
    waiter->changed.notify_one();
    ++woken;
  }
  return static_cast<int>(woken);
}

int GuestFutexTable::Requeue(uint64_t wait_address, uint64_t wake_address,
                             unsigned wake_count, unsigned requeue_count) {
  if (wait_address == 0 || wake_address == 0) return EINVAL;
  std::lock_guard<std::mutex> lock(mutex_);
  Bucket* wait_bucket = FindBucketLocked(wait_address, false);
  if (wait_bucket == nullptr) return 0;
  unsigned woken = 0;
  while (woken < wake_count) {
    auto waiter = PopWaiterLocked(*wait_bucket);
    if (!waiter) break;
    waiter->woken = true;
    waiter->changed.notify_one();
    ++woken;
  }
  if (wait_address == wake_address) return static_cast<int>(woken);
  Bucket* wake_bucket = FindBucketLocked(wake_address, true);
  unsigned moved = 0;
  while (moved < requeue_count) {
    auto waiter = PopWaiterLocked(*wait_bucket);
    if (!waiter) break;
    waiter->address = wake_address;
    waiter->queued = true;
    wake_bucket->waiters.push_back(std::move(waiter));
    ++moved;
  }
  return static_cast<int>(woken);
}

void GuestFutexTable::Cancel(GuestThread* thread) {
  if (thread == nullptr) return;
  std::lock_guard<std::mutex> lock(mutex_);
  for (auto& entry : buckets_) {
    for (const auto& waiter : entry.second.waiters) {
      if (waiter->thread == thread && waiter->queued) {
        waiter->changed.notify_one();
      }
    }
  }
}

size_t GuestFutexTable::WaiterCount(uint64_t address) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = buckets_.find(address);
  return found == buckets_.end() ? 0 : found->second.waiters.size();
}

}  // namespace nestvm::nativevm
