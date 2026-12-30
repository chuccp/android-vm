#include "nativevm/vm_thread.h"

#include <cerrno>
#include <sys/prctl.h>
#include <unistd.h>
#include <chrono>
#include <cstring>
#include <thread>

#include "nativevm/thread_internal.h"

namespace nestvm::nativevm {
namespace {

constexpr uint64_t kThreadStackMinimum = 16 * 1024;
constexpr size_t kThreadNameMax = 16;

template <typename Mutate>
int UpdateThreadAttributes(
    std::map<uint64_t, GuestThreadAttributes> &attributes, uint64_t address,
    Mutate &&mutate) {
  if (address == 0)
    return EINVAL;
  auto found = attributes.find(address);
  if (found == attributes.end())
    return EINVAL;
  return mutate(found->second);
}

template <typename Read>
int ReadThreadAttributes(
    const std::map<uint64_t, GuestThreadAttributes> &attributes,
    uint64_t address, Read &&read) {
  if (address == 0)
    return EINVAL;
  auto found = attributes.find(address);
  if (found == attributes.end())
    return EINVAL;
  return read(found->second);
}

} // namespace

bool GuestThreadManager::WriteThreadAttributes(
    uint64_t address, const GuestThreadAttributes &attributes) {
  const uint32_t flags = (attributes.detach_state != 0 ? 1u : 0u) |
                         (attributes.inherit_sched != 0 ? 2u : 0u);
  return address_space_.WriteU32(address, flags) &&
         address_space_.WriteU64(address + 8, attributes.stack_base) &&
         address_space_.WriteU64(address + 16, attributes.stack_size) &&
         address_space_.WriteU64(address + 24, attributes.guard_size) &&
         address_space_.WriteU32(
             address + 32, static_cast<uint32_t>(attributes.sched_policy)) &&
         address_space_.WriteU32(
             address + 36, static_cast<uint32_t>(attributes.sched_priority)) &&
         address_space_.WriteU32(
             address + 40, static_cast<uint32_t>(attributes.inherit_sched)) &&
         address_space_.WriteU32(address + 44,
                                 static_cast<uint32_t>(attributes.scope));
}

int GuestThreadManager::ThreadAttrInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  GuestThreadAttributes attributes;
  attributes.affinity[0] = 0xff;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  thread_attributes_[address] = attributes;
  return WriteThreadAttributes(address, attributes) ? 0 : EFAULT;
}

int GuestThreadManager::ThreadAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  thread_attributes_.erase(address);
  std::array<uint8_t, 56> poisoned;
  poisoned.fill(0x42);
  return address_space_.Write(address, poisoned.data(), poisoned.size())
             ? 0
             : EFAULT;
}

int GuestThreadManager::ThreadAttrSetDetachState(uint64_t address, int state) {
  if (state != 0 && state != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address, [&](GuestThreadAttributes &attributes) {
        attributes.detach_state = state;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetDetachState(uint64_t address,
                                                 int *state) const {
  if (state == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(thread_attributes_, address,
                              [&](const GuestThreadAttributes &attributes) {
                                *state = attributes.detach_state;
                                return 0;
                              });
}

int GuestThreadManager::ThreadAttrSetStackSize(uint64_t address,
                                               uint64_t size) {
  if (size < kThreadStackMinimum)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address, [&](GuestThreadAttributes &attributes) {
        attributes.stack_base = 0;
        attributes.stack_size = size;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetStackSize(uint64_t address,
                                               uint64_t *size) const {
  if (size == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(thread_attributes_, address,
                              [&](const GuestThreadAttributes &attributes) {
                                *size = attributes.stack_size;
                                return 0;
                              });
}

int GuestThreadManager::ThreadAttrSetStack(uint64_t address,
                                           uint64_t stack_base,
                                           uint64_t stack_size) {
  if (stack_base == 0 || stack_size < kThreadStackMinimum)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address, [&](GuestThreadAttributes &attributes) {
        attributes.stack_base = stack_base;
        attributes.stack_size = stack_size;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetStack(uint64_t address,
                                           uint64_t *stack_base,
                                           uint64_t *stack_size) const {
  if (stack_base == nullptr || stack_size == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(thread_attributes_, address,
                              [&](const GuestThreadAttributes &attributes) {
                                *stack_base = attributes.stack_base;
                                *stack_size = attributes.stack_size;
                                return 0;
                              });
}

int GuestThreadManager::ThreadAttrSetGuardSize(uint64_t address,
                                               uint64_t size) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address, [&](GuestThreadAttributes &attributes) {
        attributes.guard_size = size;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetGuardSize(uint64_t address,
                                               uint64_t *size) const {
  if (size == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(thread_attributes_, address,
                              [&](const GuestThreadAttributes &attributes) {
                                *size = attributes.guard_size;
                                return 0;
                              });
}

int GuestThreadManager::ThreadAttrSetSchedPolicy(uint64_t address, int policy) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address, [&](GuestThreadAttributes &attributes) {
        attributes.sched_policy = policy;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetSchedPolicy(uint64_t address,
                                                 int *policy) const {
  if (policy == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(thread_attributes_, address,
                              [&](const GuestThreadAttributes &attributes) {
                                *policy = attributes.sched_policy;
                                return 0;
                              });
}

int GuestThreadManager::ThreadAttrSetSchedPriority(uint64_t address,
                                                   int priority) {
  if (priority < 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address, [&](GuestThreadAttributes &attributes) {
        attributes.sched_priority = priority;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetSchedPriority(uint64_t address,
                                                   int *priority) const {
  if (priority == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(thread_attributes_, address,
                              [&](const GuestThreadAttributes &attributes) {
                                *priority = attributes.sched_priority;
                                return 0;
                              });
}

int GuestThreadManager::ThreadAttrSetInheritSched(uint64_t address,
                                                  int inherit) {
  if (inherit != 0 && inherit != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address, [&](GuestThreadAttributes &attributes) {
        attributes.inherit_sched = inherit;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetInheritSched(uint64_t address,
                                                  int *inherit) const {
  if (inherit == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(thread_attributes_, address,
                              [&](const GuestThreadAttributes &attributes) {
                                *inherit = attributes.inherit_sched;
                                return 0;
                              });
}

int GuestThreadManager::ThreadAttrSetScope(uint64_t address, int scope) {
  if (scope == 1)
    return ENOTSUP;
  if (scope != 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address, [&](GuestThreadAttributes &attributes) {
        attributes.scope = scope;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetScope(uint64_t address, int *scope) const {
  if (scope == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(thread_attributes_, address,
                              [&](const GuestThreadAttributes &attributes) {
                                *scope = attributes.scope;
                                return 0;
                              });
}

int GuestThreadManager::GetThreadAttributes(
    GuestThread *thread, GuestThreadAttributes *attributes) const {
  if (thread == nullptr)
    return ESRCH;
  if (attributes == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  *attributes = thread->attributes_;
  return 0;
}

int GuestThreadManager::SetThreadName(GuestThread *thread,
                                      const std::string &name) {
  if (thread == nullptr)
    return ESRCH;
  if (name.size() >= kThreadNameMax)
    return ERANGE;
  thread->SetName(name);
  // 同步到宿主内核 comm：与真实 Android 一致，便于日志/trace/性能采样看到
  // guest 线程真正的名字（Map-1-0、AMDC 等），而不是创建时的 Java 默认名。
  if (thread->host_tid() == static_cast<int>(::gettid())) {
    char host_name[16] = {0};
    std::strncpy(host_name, name.c_str(), sizeof(host_name) - 1);
    ::prctl(PR_SET_NAME, host_name, 0, 0, 0);
  }
  return 0;
}

int GuestThreadManager::GetThreadName(GuestThread *thread,
                                      std::string *name) const {
  if (thread == nullptr)
    return ESRCH;
  if (name == nullptr)
    return EINVAL;
  *name = thread->name();
  return 0;
}

int GuestThreadManager::SetThreadSchedParam(GuestThread *thread, int policy,
                                            int priority) {
  if (thread == nullptr)
    return ESRCH;
  if (priority < 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  thread->attributes_.sched_policy = policy;
  thread->attributes_.sched_priority = priority;
  return 0;
}

int GuestThreadManager::GetThreadSchedParam(GuestThread *thread, int *policy,
                                            int *priority) const {
  if (thread == nullptr)
    return ESRCH;
  if (policy == nullptr || priority == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  *policy = thread->attributes_.sched_policy;
  *priority = thread->attributes_.sched_priority;
  return 0;
}

int GuestThreadManager::SetThreadAffinity(GuestThread *thread, const void *mask,
                                          size_t size) {
  if (thread == nullptr)
    return ESRCH;
  if (mask == nullptr || size < kGuestCpuSetSize)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  std::memcpy(thread->attributes_.affinity.data(), mask, kGuestCpuSetSize);
  return 0;
}

int GuestThreadManager::GetThreadAffinity(GuestThread *thread, void *mask,
                                          size_t size) const {
  if (thread == nullptr)
    return ESRCH;
  if (mask == nullptr || size < kGuestCpuSetSize)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  std::memcpy(mask, thread->attributes_.affinity.data(), kGuestCpuSetSize);
  return 0;
}

} // namespace nestvm::nativevm
