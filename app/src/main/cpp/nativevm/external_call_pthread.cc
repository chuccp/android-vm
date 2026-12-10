// External ABI dispatch: DispatchPthread.
#include "nativevm/external_call.h"

namespace dexvm::nativevm {

bool NativeRuntime::ExternalCallContext::DispatchPthread(bool *handled) {
  *handled = false;
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
  if (name == "pthread_key_create") {
    const uint64_t key_out = cpu.ReadX(0);
    const uint64_t destructor = cpu.ReadX(1);
    uint32_t key = 0;
    {
      std::lock_guard<std::mutex> lock(pthread_key_mutex_);
      key = next_pthread_key_++;
      if (destructor != 0)
        pthread_key_destructors_[key] = destructor;
    }
    if (!address_space_.WriteU32(key_out, key)) {
      if (error != nullptr)
        *error = "nativevm: pthread key output fault";
      return finish(false);
    }
    return finish(set_result(0));
  }
  if (name == "pthread_key_delete") {
    std::lock_guard<std::mutex> lock(pthread_key_mutex_);
    pthread_key_destructors_.erase(static_cast<uint32_t>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "pthread_setspecific") {
    threads_->SetSpecific(current_thread, static_cast<uint32_t>(cpu.ReadX(0)),
                          cpu.ReadX(1));
    return finish(set_result(0));
  }
  if (name == "pthread_getspecific") {
    return finish(set_result(threads_->GetSpecific(
        current_thread, static_cast<uint32_t>(cpu.ReadX(0)))));
  }
  if (name == "pthread_once") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->Once(cpu.ReadX(0), cpu.ReadX(1), current_thread, error))));
  }
  if (name == "pthread_attr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->ThreadAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_attr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->ThreadAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_attr_getdetachstate") {
    int state = 0;
    const int status = threads_->ThreadAttrGetDetachState(cpu.ReadX(0), &state);
    return finish(status == 0
                      ? set_result(address_space_.WriteU32(cpu.ReadX(1), state)
                                       ? 0
                                       : EFAULT)
                      : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setdetachstate") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->ThreadAttrSetDetachState(
            cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_attr_getstacksize") {
    uint64_t size = 0;
    const int status = threads_->ThreadAttrGetStackSize(cpu.ReadX(0), &size);
    return finish(status == 0
                      ? set_result(address_space_.WriteU64(cpu.ReadX(1), size)
                                       ? 0
                                       : EFAULT)
                      : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setstacksize") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->ThreadAttrSetStackSize(cpu.ReadX(0), cpu.ReadX(1)))));
  }
  if (name == "pthread_attr_getstack") {
    uint64_t base = 0;
    uint64_t size = 0;
    const int status = threads_->ThreadAttrGetStack(cpu.ReadX(0), &base, &size);
    if (status != 0)
      return finish(set_result(static_cast<uint64_t>(status)));
    if (!address_space_.WriteU64(cpu.ReadX(1), base) ||
        !address_space_.WriteU64(cpu.ReadX(2), size)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(0));
  }
  if (name == "pthread_attr_setstack") {
    return finish(set_result(static_cast<uint64_t>(threads_->ThreadAttrSetStack(
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2)))));
  }
  if (name == "pthread_attr_getguardsize") {
    uint64_t size = 0;
    const int status = threads_->ThreadAttrGetGuardSize(cpu.ReadX(0), &size);
    return finish(status == 0
                      ? set_result(address_space_.WriteU64(cpu.ReadX(1), size)
                                       ? 0
                                       : EFAULT)
                      : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setguardsize") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->ThreadAttrSetGuardSize(cpu.ReadX(0), cpu.ReadX(1)))));
  }
  if (name == "pthread_attr_getschedpolicy") {
    int policy = 0;
    const int status =
        threads_->ThreadAttrGetSchedPolicy(cpu.ReadX(0), &policy);
    return finish(status == 0
                      ? set_result(address_space_.WriteU32(cpu.ReadX(1), policy)
                                       ? 0
                                       : EFAULT)
                      : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setschedpolicy") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->ThreadAttrSetSchedPolicy(
            cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_attr_getschedparam") {
    int priority = 0;
    const int status =
        threads_->ThreadAttrGetSchedPriority(cpu.ReadX(0), &priority);
    return finish(
        status == 0
            ? set_result(
                  address_space_.WriteU32(cpu.ReadX(1), priority) ? 0 : EFAULT)
            : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setschedparam") {
    uint32_t priority = 0;
    if (!address_space_.ReadU32(cpu.ReadX(1), &priority)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(
        set_result(static_cast<uint64_t>(threads_->ThreadAttrSetSchedPriority(
            cpu.ReadX(0), static_cast<int>(priority)))));
  }
  if (name == "pthread_attr_getinheritsched") {
    int inherit = 0;
    const int status =
        threads_->ThreadAttrGetInheritSched(cpu.ReadX(0), &inherit);
    return finish(
        status == 0
            ? set_result(
                  address_space_.WriteU32(cpu.ReadX(1), inherit) ? 0 : EFAULT)
            : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setinheritsched") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->ThreadAttrSetInheritSched(
            cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_attr_getscope") {
    int scope = 0;
    const int status = threads_->ThreadAttrGetScope(cpu.ReadX(0), &scope);
    return finish(status == 0
                      ? set_result(address_space_.WriteU32(cpu.ReadX(1), scope)
                                       ? 0
                                       : EFAULT)
                      : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setscope") {
    return finish(set_result(static_cast<uint64_t>(threads_->ThreadAttrSetScope(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutexattr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->MutexAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_mutexattr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->MutexAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_mutexattr_gettype") {
    int type = 0;
    const int status = threads_->MutexAttrGetType(cpu.ReadX(0), &type);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), type)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_mutexattr_settype") {
    return finish(set_result(static_cast<uint64_t>(threads_->MutexAttrSetType(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutexattr_getpshared") {
    int pshared = 0;
    const int status = threads_->MutexAttrGetPshared(cpu.ReadX(0), &pshared);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), pshared)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_mutexattr_setpshared") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->MutexAttrSetPshared(
            cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutexattr_getprotocol") {
    int protocol = 0;
    const int status = threads_->MutexAttrGetProtocol(cpu.ReadX(0), &protocol);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), protocol)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_mutexattr_setprotocol") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->MutexAttrSetProtocol(
            cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutex_init") {
    int type = 0;
    int protocol = 0;
    if (cpu.ReadX(1) != 0) {
      if (threads_->MutexAttrGetType(cpu.ReadX(1), &type) != 0) {
        uint32_t guest_type = 0;
        if (address_space_.ReadU32(cpu.ReadX(1), &guest_type)) {
          type = static_cast<int>(guest_type);
        }
      }
      threads_->MutexAttrGetProtocol(cpu.ReadX(1), &protocol);
    }
    return finish(set_result(static_cast<uint64_t>(
        threads_->MutexInit(cpu.ReadX(0), type, false, protocol))));
  }
  if (name == "pthread_mutex_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->MutexDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_mutex_lock") {
    return finish(set_cancelable_result(
        threads_->MutexLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_mutex_trylock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->MutexTryLock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_mutex_timedlock") {
    return finish(set_cancelable_result(threads_->MutexTimedLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1)))));
  }
  if (name == "pthread_mutex_timedlock_monotonic_np") {
    return finish(set_cancelable_result(
        threads_->MutexTimedLock(cpu.ReadX(0), current_thread,
                                 read_deadline_for_clock(cpu.ReadX(1), 1))));
  }
  if (name == "pthread_mutex_clocklock") {
    return finish(set_cancelable_result(threads_->MutexTimedLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(2),
                                static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutex_unlock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->MutexUnlock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_cond_init") {
    int clock_id = 0;
    if (cpu.ReadX(1) != 0) {
      threads_->CondAttrGetClock(cpu.ReadX(1), &clock_id);
    }
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondInit(cpu.ReadX(0), clock_id))));
  }
  if (name == "pthread_cond_destroy") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->CondDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_condattr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_condattr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_condattr_getclock") {
    int clock_id = 0;
    const int status = threads_->CondAttrGetClock(cpu.ReadX(0), &clock_id);
    return finish(
        status == 0
            ? set_result(
                  address_space_.WriteU32(cpu.ReadX(1), clock_id) ? 0 : EFAULT)
            : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_condattr_setclock") {
    return finish(set_result(static_cast<uint64_t>(threads_->CondAttrSetClock(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_condattr_getpshared") {
    int pshared = 0;
    const int status = threads_->CondAttrGetPshared(cpu.ReadX(0), &pshared);
    return finish(
        status == 0
            ? set_result(
                  address_space_.WriteU32(cpu.ReadX(1), pshared) ? 0 : EFAULT)
            : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_condattr_setpshared") {
    return finish(set_result(static_cast<uint64_t>(threads_->CondAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_cond_wait") {
    return finish(set_cancelable_result(
        threads_->CondWait(cpu.ReadX(0), cpu.ReadX(1), current_thread)));
  }
  if (name == "pthread_cond_timedwait") {
    int clock_id = 0;
    threads_->CondGetClock(cpu.ReadX(0), &clock_id);
    return finish(set_cancelable_result(threads_->CondTimedWait(
        cpu.ReadX(0), cpu.ReadX(1), current_thread,
        read_deadline_for_clock(cpu.ReadX(2), clock_id))));
  }
  if (name == "pthread_cond_timedwait_monotonic_np") {
    return finish(set_cancelable_result(
        threads_->CondTimedWait(cpu.ReadX(0), cpu.ReadX(1), current_thread,
                                read_deadline_for_clock(cpu.ReadX(2), 1))));
  }
  if (name == "pthread_cond_clockwait") {
    return finish(set_cancelable_result(threads_->CondTimedWait(
        cpu.ReadX(0), cpu.ReadX(1), current_thread,
        read_deadline_for_clock(cpu.ReadX(3),
                                static_cast<int>(cpu.ReadX(2))))));
  }
  if (name == "pthread_cond_signal") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->CondSignal(cpu.ReadX(0)))));
  }
  if (name == "pthread_cond_broadcast") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondBroadcast(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlock_init") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->RwLockInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlock_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->RwLockDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlock_rdlock") {
    return finish(set_cancelable_result(
        threads_->RwLockReadLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_rwlock_timedrdlock") {
    return finish(set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1)))));
  }
  if (name == "pthread_rwlock_timedrdlock_monotonic_np") {
    return finish(set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(1), 1))));
  }
  if (name == "pthread_rwlock_clockrdlock") {
    return finish(set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(2),
                                static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_rwlock_tryrdlock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->RwLockTryReadLock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_rwlock_wrlock") {
    return finish(set_cancelable_result(
        threads_->RwLockWriteLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_rwlock_timedwrlock") {
    return finish(set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1)))));
  }
  if (name == "pthread_rwlock_timedwrlock_monotonic_np") {
    return finish(set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(1), 1))));
  }
  if (name == "pthread_rwlock_clockwrlock") {
    return finish(set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(2),
                                static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_rwlock_trywrlock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->RwLockTryWriteLock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_rwlock_unlock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->RwLockUnlock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_rwlockattr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->RwLockAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlockattr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->RwLockAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlockattr_getpshared") {
    int pshared = 0;
    const int status = threads_->RwLockAttrGetPshared(cpu.ReadX(0), &pshared);
    return finish(
        status == 0
            ? set_result(
                  address_space_.WriteU32(cpu.ReadX(1), pshared) ? 0 : EFAULT)
            : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_rwlockattr_setpshared") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->RwLockAttrSetPshared(
            cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_rwlockattr_getkind_np") {
    int kind = 0;
    const int status = threads_->RwLockAttrGetKind(cpu.ReadX(0), &kind);
    return finish(status == 0
                      ? set_result(address_space_.WriteU32(cpu.ReadX(1), kind)
                                       ? 0
                                       : EFAULT)
                      : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_rwlockattr_setkind_np") {
    return finish(set_result(static_cast<uint64_t>(threads_->RwLockAttrSetKind(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_barrier_init") {
    return finish(set_result(static_cast<uint64_t>(threads_->BarrierInit(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(2))))));
  }
  if (name == "pthread_barrier_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->BarrierDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_barrier_wait") {
    return finish(set_cancelable_result(
        threads_->BarrierWait(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_barrierattr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->BarrierAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_barrierattr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->BarrierAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_barrierattr_getpshared") {
    int pshared = 0;
    const int status = threads_->BarrierAttrGetPshared(cpu.ReadX(0), &pshared);
    return finish(
        status == 0
            ? set_result(
                  address_space_.WriteU32(cpu.ReadX(1), pshared) ? 0 : EFAULT)
            : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_barrierattr_setpshared") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->BarrierAttrSetPshared(
            cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_spin_init") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->SpinInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_spin_destroy") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->SpinDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_spin_lock") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->SpinLock(cpu.ReadX(0)))));
  }
  if (name == "pthread_spin_trylock") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->SpinTryLock(cpu.ReadX(0)))));
  }
  if (name == "pthread_spin_unlock") {
    return finish(
        set_result(static_cast<uint64_t>(threads_->SpinUnlock(cpu.ReadX(0)))));
  }
  if (name == "__futex_wait") {
    const uint64_t timeout = cpu.ReadX(2);
    return finish(set_negative_result(threads_->FutexWait(
        cpu.ReadX(0), static_cast<uint32_t>(cpu.ReadX(1)), current_thread,
        timeout == 0 ? std::chrono::system_clock::time_point::max()
                     : read_deadline(timeout),
        timeout != 0)));
  }
  if (name == "__futex_wait_ex") {
    const uint64_t timeout = cpu.ReadX(4);
    return finish(set_negative_result(threads_->FutexWait(
        cpu.ReadX(0), static_cast<uint32_t>(cpu.ReadX(2)), current_thread,
        timeout == 0 ? std::chrono::system_clock::time_point::max()
                     : read_deadline(timeout),
        timeout != 0)));
  }
  if (name == "__futex_wake") {
    if (cpu.ReadX(0) == 0)
      return finish(set_negative_result(EINVAL));
    return finish(set_result(static_cast<uint64_t>(threads_->FutexWake(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(1))))));
  }
  if (name == "__futex_wake_ex") {
    if (cpu.ReadX(0) == 0)
      return finish(set_negative_result(EINVAL));
    return finish(set_result(static_cast<uint64_t>(threads_->FutexWake(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(2))))));
  }
  if (name == "__futex_requeue") {
    if (cpu.ReadX(0) == 0 || cpu.ReadX(1) == 0) {
      return finish(set_negative_result(EINVAL));
    }
    return finish(set_result(static_cast<uint64_t>(threads_->FutexRequeue(
        cpu.ReadX(0), cpu.ReadX(1), static_cast<unsigned>(cpu.ReadX(2)),
        static_cast<unsigned>(cpu.ReadX(3))))));
  }

  return true;
}

} // namespace dexvm::nativevm
