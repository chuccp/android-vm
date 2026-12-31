#include "nativevm/vm_thread.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

#include "nativevm/thread_internal.h"


extern "C" void NestVmGuestNativeBlockBegin();
extern "C" void NestVmGuestNativeBlockEnd();
namespace {
struct GuestBlockSafeScope {
  GuestBlockSafeScope() { NestVmGuestNativeBlockBegin(); }
  ~GuestBlockSafeScope() { NestVmGuestNativeBlockEnd(); }
};
}

namespace nestvm::nativevm {
int GuestThreadManager::BarrierInit(uint64_t address, unsigned count) {
  if (address == 0 || count == 0)
    return EINVAL;
  auto state = std::make_shared<GuestBarrierState>();
  state->threshold = count;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  barriers_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::BarrierDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = barriers_.find(address);
  if (found == barriers_.end())
    return 0;
  std::lock_guard<std::mutex> state_lock(found->second->gate);
  if (found->second->waiting != 0)
    return EBUSY;
  barriers_.erase(found);
  return 0;
}

int GuestThreadManager::BarrierWait(uint64_t address, GuestThread *thread) {
  if (thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestBarrierState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = barriers_.find(address);
    if (found == barriers_.end())
      return EINVAL;
    state = found->second;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  GuestBlockSafeScope block_scope;
  const uint64_t generation = state->generation;
  ++state->waiting;
  if (thread->should_cancel_at_point()) {
    --state->waiting;
    state->changed.notify_all();
    return ECANCELED;
  }
  if (state->waiting == state->threshold) {
    state->waiting = 0;
    ++state->generation;
    state->changed.notify_all();
    return -1;
  }
  state->changed.wait(lock, [&] {
    return state->generation != generation || thread->should_cancel_at_point();
  });
  if (thread->should_cancel_at_point() && state->generation == generation) {
    --state->waiting;
    state->changed.notify_all();
    return ECANCELED;
  }
  return 0;
}

int GuestThreadManager::BarrierAttrInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  barrier_attributes_[address] = GuestBarrierAttributes{};
  return 0;
}

int GuestThreadManager::BarrierAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  barrier_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::BarrierAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = barrier_attributes_.find(address);
  if (found == barrier_attributes_.end())
    return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::BarrierAttrGetPshared(uint64_t address,
                                              int *pshared) const {
  if (pshared == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = barrier_attributes_.find(address);
  if (found == barrier_attributes_.end())
    return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

int GuestThreadManager::Once(uint64_t control, uint64_t init_routine,
                             GuestThread *thread, std::string *error) {
  if (control == 0 || init_routine == 0 || thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestOnceState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = once_controls_[control];
    if (!entry)
      entry = std::make_shared<GuestOnceState>();
    state = entry;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  if (state->done)
    return 0;
  A64CallResult result = thread->cpu().CallNested(init_routine, {});
  if (!result.ok) {
    if (error != nullptr)
      *error = result.error;
    return EINVAL;
  }
  state->done = true;
  return 0;
}

int GuestThreadManager::FutexWait(
    uint64_t address, uint32_t expected, GuestThread *thread,
    std::chrono::system_clock::time_point deadline, bool timed,
    uint32_t bitset) {
  if (address == 0 || thread == nullptr || bitset == 0)
    return EINVAL;
  GuestBlockRecordScope block_record(this, thread->tid(), "futex", address,
                                     expected);
  return futex_table_.Wait(address, thread, deadline, timed, bitset, [&] {
    uint32_t current = 0;
    if (!address_space_.ReadU32(address, &current))
      return EFAULT;
    return current == expected ? 0 : EAGAIN;
  });
}

int GuestThreadManager::FutexWake(uint64_t address, unsigned count,
                                 uint32_t bitset) {
  return futex_table_.Wake(address, count, bitset);
}

int GuestThreadManager::FutexRequeue(uint64_t wait_address,
                                     uint64_t wake_address, unsigned wake_count,
                                     unsigned requeue_count) {
  return futex_table_.Requeue(wait_address, wake_address, wake_count,
                              requeue_count);
}

int GuestThreadManager::FutexWakeOp(uint64_t wake_address, unsigned wake_count,
                                    uint64_t operation_address,
                                    unsigned operation_wake_count,
                                    uint32_t operation) {
  int woken = FutexWake(wake_address, wake_count);
  uint32_t value = 0;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    if (!address_space_.ReadU32(operation_address, &value))
      return EFAULT;
    const uint32_t operation_code = (operation >> 28) & 0xf;
    const uint32_t comparison = (operation >> 24) & 0xf;
    uint32_t argument = (operation >> 12) & 0xfff;
    const uint32_t compare_argument = operation & 0xfff;
    if ((argument & 0x800) != 0)
      argument |= 0xfffff000u;
    if ((operation & 0x8) != 0)
      argument <<= 12;

    uint32_t result = 0;
    switch (operation_code) {
    case 0:
      result = argument;
      break;
    case 1:
      result = value + argument;
      break;
    case 2:
      result = value | argument;
      break;
    case 3:
      result = value & ~argument;
      break;
    case 4:
      result = value ^ argument;
      break;
    default:
      return EINVAL;
    }
    const int32_t signed_value = static_cast<int32_t>(value);
    const int32_t signed_compare = static_cast<int32_t>(compare_argument);
    bool condition = false;
    switch (comparison) {
    case 0:
      condition = signed_value == signed_compare;
      break;
    case 1:
      condition = signed_value != signed_compare;
      break;
    case 2:
      condition = signed_value < signed_compare;
      break;
    case 3:
      condition = signed_value <= signed_compare;
      break;
    case 4:
      condition = signed_value > signed_compare;
      break;
    case 5:
      condition = signed_value >= signed_compare;
      break;
    default:
      return EINVAL;
    }
    if (!address_space_.WriteU32(operation_address, result))
      return EFAULT;
    if (condition)
      woken += FutexWake(operation_address, operation_wake_count);
  }
  return woken;
}

} // namespace nestvm::nativevm
