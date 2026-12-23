#include "runtime_lib/timer_queue.h"

#include <utility>

namespace nestvm::runtime_lib {

VmTimerToken VmTimerQueue::Schedule(uint64_t key, VmTimerTimePoint deadline,
                                    void* payload) {
  VmLockGuard lock(mu_);
  const uint64_t generation = ++next_generation_;
  const VmTimerToken token{key, generation};
  active_generations_[key] = generation;
  timers_.emplace(TimerKey{deadline, ++next_sequence_},
                  TimerEntry{token, payload});
  return token;
}

bool VmTimerQueue::Cancel(VmTimerToken token) {
  VmLockGuard lock(mu_);
  auto active = active_generations_.find(token.key);
  if (active == active_generations_.end() ||
      active->second != token.generation) {
    return false;
  }
  active_generations_.erase(active);
  return true;
}

bool VmTimerQueue::CancelKey(uint64_t key) {
  VmLockGuard lock(mu_);
  return active_generations_.erase(key) != 0;
}

bool VmTimerQueue::PopExpired(VmTimerTimePoint now,
                              VmExpiredTimer* expired) {
  VmLockGuard lock(mu_);
  PruneStaleFrontLocked();
  if (timers_.empty() || timers_.begin()->first.deadline > now) {
    return false;
  }
  auto it = timers_.begin();
  const TimerEntry entry = it->second;
  const VmTimerTimePoint deadline = it->first.deadline;
  timers_.erase(it);
  if (!IsActiveLocked(entry.token)) return false;
  active_generations_.erase(entry.token.key);
  if (expired != nullptr) {
    expired->token = entry.token;
    expired->deadline = deadline;
    expired->payload = entry.payload;
  }
  return true;
}

bool VmTimerQueue::PeekNextDeadline(VmTimerTimePoint* deadline) const {
  VmLockGuard lock(mu_);
  PruneStaleFrontLocked();
  if (timers_.empty()) return false;
  if (deadline != nullptr) *deadline = timers_.begin()->first.deadline;
  return true;
}

size_t VmTimerQueue::Size() const {
  VmLockGuard lock(mu_);
  return active_generations_.size();
}

void VmTimerQueue::Clear() {
  VmLockGuard lock(mu_);
  timers_.clear();
  active_generations_.clear();
}

bool VmTimerQueue::IsActiveLocked(VmTimerToken token) const {
  auto active = active_generations_.find(token.key);
  return active != active_generations_.end() &&
         active->second == token.generation;
}

void VmTimerQueue::PruneStaleFrontLocked() const {
  while (!timers_.empty()) {
    auto it = timers_.begin();
    if (IsActiveLocked(it->second.token)) return;
    timers_.erase(it);
  }
}

}  // namespace nestvm::runtime_lib
