#include <sys/mman.h>

#include <atomic>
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
  manager.CondSignal(cond);
  cond_waiter.join();
  pass &= Check(awakened.load(std::memory_order_acquire),
                "condition signal wakes waiting GuestThread");

  pass &= Check(manager.RwLockInit(rwlock) == 0 &&
                    manager.RwLockReadLock(rwlock, main) == 0 &&
                    manager.RwLockUnlock(rwlock, main) == 0 &&
                    manager.RwLockWriteLock(rwlock, main) == 0 &&
                    manager.RwLockUnlock(rwlock, main) == 0,
                "rwlock read/write/unlock");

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
  return pass ? 0 : 1;
}
