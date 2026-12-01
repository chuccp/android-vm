#include <sys/mman.h>

#include <atomic>
#include <chrono>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "nativevm/guest_thread.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

void AppendMovWide(std::vector<uint32_t>* code, int reg, uint64_t value) {
  code->push_back(0xD2800000u | (static_cast<uint32_t>(value & 0xFFFFu) << 5) |
                  static_cast<uint32_t>(reg));
  for (int shift = 16; shift <= 48; shift += 16) {
    code->push_back(0xF2800000u |
                    (static_cast<uint32_t>(shift / 16) << 21) |
                    (static_cast<uint32_t>((value >> shift) & 0xFFFFu) << 5) |
                    static_cast<uint32_t>(reg));
  }
}

}  // namespace

int main() {
  using namespace dexvm::nativevm;
  GuestAddressSpace memory;
  std::string error;
  void* code = memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "sync-code", &error);
  void* state = memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "sync-state", &error);
  if (code == nullptr || state == nullptr) {
    std::cerr << "FAIL: reserve sync memory: " << error << "\n";
    return 1;
  }
  GuestThreadManager manager(
      memory, [](uint64_t, A64Cpu&, std::string*) { return true; });
  GuestThread* main = manager.CreateMain(&error);
  bool pass = true;
  pass &= Check(main != nullptr, main == nullptr ? error : "main thread created");
  if (main == nullptr) return 1;

  const uint64_t mutex = reinterpret_cast<uint64_t>(state);
  const uint64_t cond = mutex + 0x100;
  const uint64_t rwlock = mutex + 0x200;
  const uint64_t barrier = mutex + 0x300;
  const uint64_t once_control = mutex + 0x400;
  const uint64_t once_value = mutex + 0x500;

  pass &= Check(manager.MutexInit(mutex, 0) == 0 &&
                    manager.MutexLock(mutex, main) == 0 &&
                    manager.MutexTryLock(mutex, main) == EBUSY &&
                    manager.MutexUnlock(mutex, main) == 0,
                "normal mutex lock/deadlock-check/unlock");

  GuestThread* mutex_thread_a = manager.Create(&error);
  GuestThread* mutex_thread_b = manager.Create(&error);
  if (mutex_thread_a == nullptr || mutex_thread_b == nullptr) {
    std::cerr << "FAIL: create mutex workers: " << error << "\n";
    return 1;
  }
  std::atomic<int> counter{0};
  auto mutex_worker = [&](GuestThread* thread) {
    for (int i = 0; i < 2000; ++i) {
      if (manager.MutexLock(mutex, thread) == 0) {
        counter.fetch_add(1, std::memory_order_relaxed);
        manager.MutexUnlock(mutex, thread);
      }
    }
  };
  std::thread host_a(mutex_worker, mutex_thread_a);
  std::thread host_b(mutex_worker, mutex_thread_b);
  host_a.join();
  host_b.join();
  pass &= Check(counter.load() == 4000, "mutex serializes concurrent workers");

  pass &= Check(manager.CondInit(cond) == 0, "condition variable initialized");
  GuestThread* cond_thread = manager.Create(&error);
  if (cond_thread == nullptr) return 1;
  std::atomic<bool> ready{false};
  std::atomic<bool> awakened{false};
  std::thread cond_waiter([&] {
    if (manager.MutexLock(mutex, cond_thread) == 0) {
      ready.store(true, std::memory_order_release);
      if (manager.CondWait(cond, mutex, cond_thread) == 0) {
        awakened.store(true, std::memory_order_release);
      }
      manager.MutexUnlock(mutex, cond_thread);
    }
  });
  while (!ready.load(std::memory_order_acquire)) std::this_thread::yield();
  for (int i = 0;
       i < 1000 && !awakened.load(std::memory_order_acquire); ++i) {
    manager.CondSignal(cond);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  cond_waiter.join();
  pass &= Check(awakened.load(std::memory_order_acquire),
                "condition signal wakes waiting GuestThread");

  pass &= Check(manager.RwLockInit(rwlock) == 0 &&
                    manager.RwLockReadLock(rwlock, main) == 0 &&
                    manager.RwLockUnlock(rwlock, main) == 0 &&
                    manager.RwLockWriteLock(rwlock, main) == 0 &&
                    manager.RwLockUnlock(rwlock, main) == 0,
                "rwlock read/write/unlock");
  GuestThread* timed_rw_reader = manager.Create(&error);
  if (timed_rw_reader == nullptr) return 1;
  manager.RwLockWriteLock(rwlock, main);
  const int timed_rw_status = manager.RwLockTimedReadLock(
      rwlock, timed_rw_reader,
      std::chrono::system_clock::now() - std::chrono::milliseconds(1));
  manager.RwLockUnlock(rwlock, main);
  pass &= Check(timed_rw_status == ETIMEDOUT,
                "timed rwlock read wait reports ETIMEDOUT");

  GuestThread* barrier_a = manager.Create(&error);
  GuestThread* barrier_b = manager.Create(&error);
  if (barrier_a == nullptr || barrier_b == nullptr) return 1;
  pass &= Check(manager.BarrierInit(barrier, 2) == 0, "barrier initialized");
  std::atomic<int> barrier_results{0};
  auto barrier_wait = [&](GuestThread* thread) {
    const int result = manager.BarrierWait(barrier, thread);
    if (result == 0 || result == -1) {
      barrier_results.fetch_add(1, std::memory_order_relaxed);
    }
  };
  std::thread barrier_thread_a(barrier_wait, barrier_a);
  std::thread barrier_thread_b(barrier_wait, barrier_b);
  barrier_thread_a.join();
  barrier_thread_b.join();
  pass &= Check(barrier_results.load() == 2,
                "barrier releases both GuestThreads");

  std::vector<uint32_t> once_code;
  AppendMovWide(&once_code, 1, once_value);
  once_code.push_back(0xB9400022u);  // ldr w2, [x1]
  once_code.push_back(0x11000442u);  // add w2, w2, #1
  once_code.push_back(0xB9000022u);  // str w2, [x1]
  once_code.push_back(0xD65F03C0u);  // ret
  const uint64_t once_pc = reinterpret_cast<uint64_t>(code);
  memory.Write(once_pc, once_code.data(),
               once_code.size() * sizeof(uint32_t));
  memory.WriteU32(once_value, 0);
  pass &= Check(manager.Once(once_control, once_pc, main, &error) == 0 &&
                    manager.Once(once_control, once_pc, main, &error) == 0,
                "pthread_once executes guest callback once");
  uint32_t once_count = 0;
  memory.ReadU32(once_value, &once_count);
  pass &= Check(once_count == 1, "pthread_once guest side effect count == 1");

  const uint64_t cleanup_result = mutex + 0x600;
  const uint64_t cleanup_node_a = mutex + 0x620;
  const uint64_t cleanup_node_b = mutex + 0x640;
  const uint64_t cleanup_routine_a = once_pc + 0x100;
  const uint64_t cleanup_routine_b = once_pc + 0x200;
  std::vector<uint32_t> cleanup_code_a;
  std::vector<uint32_t> cleanup_code_b;
  AppendMovWide(&cleanup_code_a, 1, cleanup_result);
  AppendMovWide(&cleanup_code_a, 2, 1);
  cleanup_code_a.push_back(0xB9000022u);  // str w2, [x1]
  cleanup_code_a.push_back(0xD65F03C0u);  // ret
  AppendMovWide(&cleanup_code_b, 1, cleanup_result);
  AppendMovWide(&cleanup_code_b, 2, 2);
  cleanup_code_b.push_back(0xB9000022u);  // str w2, [x1]
  cleanup_code_b.push_back(0xD65F03C0u);  // ret
  memory.Write(cleanup_routine_a, cleanup_code_a.data(),
               cleanup_code_a.size() * sizeof(uint32_t));
  memory.Write(cleanup_routine_b, cleanup_code_b.data(),
               cleanup_code_b.size() * sizeof(uint32_t));

  GuestThread* cleanup_thread = manager.Create(&error);
  if (cleanup_thread == nullptr) return 1;
  memory.WriteU32(cleanup_result, 0);
  pass &= Check(manager.PushCleanup(cleanup_thread, cleanup_node_a,
                                    cleanup_routine_a, 0) == 0 &&
                    manager.PushCleanup(cleanup_thread, cleanup_node_b,
                                        cleanup_routine_b, 0) == 0,
                "pthread cleanup handlers pushed in LIFO order");
  pass &= Check(manager.Cancel(cleanup_thread) == 0 &&
                    manager.RunCleanupHandlers(cleanup_thread,
                                               cleanup_thread->cpu(), &error),
                "cancellation runs Guest cleanup handlers");
  uint32_t cleanup_order = 0;
  memory.ReadU32(cleanup_result, &cleanup_order);
  pass &= Check(cleanup_order == 1,
                "cleanup handlers execute from newest to oldest");

  GuestThread* cleanup_pop_thread = manager.Create(&error);
  if (cleanup_pop_thread == nullptr) return 1;
  memory.WriteU32(cleanup_result, 0);
  pass &= Check(manager.PushCleanup(cleanup_pop_thread, cleanup_node_a,
                                    cleanup_routine_a, 0) == 0 &&
                    manager.PopCleanup(cleanup_pop_thread, cleanup_node_a,
                                       true, cleanup_pop_thread->cpu(),
                                       &error) == 0 &&
                    manager.PopCleanup(cleanup_pop_thread, cleanup_node_a,
                                       false, cleanup_pop_thread->cpu(),
                                       &error) == EINVAL,
                "pthread_cleanup_pop removes the handler exactly once");
  memory.ReadU32(cleanup_result, &cleanup_order);
  pass &= Check(cleanup_order == 1,
                "pthread_cleanup_pop execute flag runs the Guest routine");

  GuestThread* cancel_state_thread = manager.Create(&error);
  if (cancel_state_thread == nullptr) return 1;
  int old_cancel_state = -1;
  pass &= Check(manager.SetCancelState(cancel_state_thread, 1,
                                       &old_cancel_state) == 0 &&
                    old_cancel_state == 0 &&
                    manager.Cancel(cancel_state_thread) == 0 &&
                    manager.TestCancel(cancel_state_thread) == 0,
                "disabled cancellation remains pending");
  pass &= Check(manager.SetCancelState(cancel_state_thread, 0,
                                       &old_cancel_state) == 0 &&
                    old_cancel_state == 1 &&
                    manager.TestCancel(cancel_state_thread) == ECANCELED,
                "enabling cancellation exposes a pending request");

  const uint64_t canceled_cond = mutex + 0xA00;
  const uint64_t canceled_mutex = mutex + 0xA80;
  GuestThread* canceled_waiter = manager.Create(&error);
  if (canceled_waiter == nullptr) return 1;
  manager.CondInit(canceled_cond);
  manager.MutexInit(canceled_mutex, 0);
  std::atomic<bool> canceled_waiter_ready{false};
  std::atomic<int> canceled_wait_result{0};
  std::thread canceled_wait_thread([&] {
    if (manager.MutexLock(canceled_mutex, canceled_waiter) == 0) {
      canceled_waiter_ready.store(true, std::memory_order_release);
      canceled_wait_result.store(
          manager.CondWait(canceled_cond, canceled_mutex, canceled_waiter),
          std::memory_order_release);
    }
  });
  while (!canceled_waiter_ready.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  manager.Cancel(canceled_waiter);
  canceled_wait_thread.join();
  pass &= Check(canceled_wait_result.load(std::memory_order_acquire) ==
                    ECANCELED,
                "condition wait wakes with ECANCELED for a canceled GuestThread");

  const uint64_t attr_address = mutex + 0x800;
  int attr_value = -1;
  pass &= Check(manager.MutexAttrInit(attr_address) == 0 &&
                    manager.MutexAttrSetType(attr_address, 1) == 0 &&
                    manager.MutexAttrGetType(attr_address, &attr_value) == 0 &&
                    attr_value == 1 &&
                    manager.MutexAttrSetProtocol(attr_address, 1) == 0 &&
                    manager.MutexAttrGetProtocol(attr_address, &attr_value) ==
                        0 &&
                    attr_value == 1,
                "pthread mutex attributes round-trip");
  pass &= Check(manager.MutexAttrDestroy(attr_address) == 0 &&
                    manager.MutexAttrGetType(attr_address, &attr_value) ==
                        EINVAL,
                "destroyed mutex attributes leave no live record");

  const uint64_t robust_mutex = mutex + 0x900;
  GuestThread* robust_owner = manager.Create(&error);
  GuestThread* robust_consumer = manager.Create(&error);
  GuestThread* robust_next = manager.Create(&error);
  if (robust_owner == nullptr || robust_consumer == nullptr ||
      robust_next == nullptr) {
    return 1;
  }
  pass &= Check(manager.MutexInit(robust_mutex, 0, true) == 0 &&
                    manager.MutexLock(robust_mutex, robust_owner) == 0,
                "robust mutex acquired by Guest owner");
  manager.ReleaseThreadResources(robust_owner);
  pass &= Check(manager.MutexLock(robust_mutex, robust_consumer) ==
                    EOWNERDEAD &&
                    manager.MutexConsistent(robust_mutex, robust_consumer) ==
                        0 &&
                    manager.MutexUnlock(robust_mutex, robust_consumer) == 0,
                "robust mutex reports and recovers owner death");
  pass &= Check(manager.MutexLock(robust_mutex, robust_consumer) == 0,
                "recovered robust mutex can be locked again");
  manager.ReleaseThreadResources(robust_consumer);
  pass &= Check(manager.MutexLock(robust_mutex, robust_next) == EOWNERDEAD &&
                    manager.MutexUnlock(robust_mutex, robust_next) ==
                        ENOTRECOVERABLE &&
                    manager.MutexLock(robust_mutex, robust_next) ==
                        ENOTRECOVERABLE,
                "unconsistent robust mutex becomes unrecoverable");
  return pass ? 0 : 1;
}
