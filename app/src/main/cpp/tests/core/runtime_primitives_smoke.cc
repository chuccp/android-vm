// Native VM runtime primitive smoke tests.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <utility>
#include <vector>

#include "runtime_lib/primitives.h"

namespace {

using namespace std::chrono_literals;
using nestvm::runtime_lib::VmAtomic;
using nestvm::runtime_lib::VmCondVar;
using nestvm::runtime_lib::VmFence;
using nestvm::runtime_lib::VmLockGuard;
using nestvm::runtime_lib::VmMemoryOrder;
using nestvm::runtime_lib::VmMutex;
using nestvm::runtime_lib::VmSharedLock;
using nestvm::runtime_lib::VmSharedMutex;
using nestvm::runtime_lib::VmSharedMutexUniqueLock;
using nestvm::runtime_lib::VmTimerQueue;
using nestvm::runtime_lib::VmTimerTimePoint;
using nestvm::runtime_lib::VmUniqueLock;

int g_failures = 0;

#define CHECK(condition, message)                                      \
  do {                                                                 \
    if (condition) {                                                   \
      std::printf("[PASS] %s\n", message);                             \
    } else {                                                           \
      std::printf("[FAIL] %s (%s:%d)\n", message, __FILE__, __LINE__); \
      g_failures++;                                                    \
    }                                                                  \
  } while (0)

void TestAtomicAndFence() {
  VmAtomic<int> counter{0};
  VmAtomic<bool> published{false};
  int observed = 0;

  std::vector<std::thread> workers;
  for (int i = 0; i < 4; ++i) {
    workers.emplace_back([&] {
      for (int n = 0; n < 25000; ++n) {
        counter.FetchAdd(1, VmMemoryOrder::kRelaxed);
      }
    });
  }
  for (auto& worker : workers) {
    worker.join();
  }
  CHECK(workers.size() == 4, "worker threads joined after atomic stress");
  CHECK(counter.Load() == 100000, "VmAtomic fetch-add preserves updates");

  VmAtomic<int*> slot{nullptr};
  int value = 7;
  int* expected = nullptr;
  CHECK(slot.CompareExchangeStrong(
            expected, &value, VmMemoryOrder::kRelease,
            VmMemoryOrder::kAcquire),
        "VmAtomic pointer CAS succeeds");
  CHECK(slot.Load(VmMemoryOrder::kAcquire) == &value,
        "VmAtomic acquire observes released pointer");

  VmFence::Release();
  published.Store(true, VmMemoryOrder::kRelaxed);
  VmFence::SeqCst();
  if (published.Load(VmMemoryOrder::kRelaxed)) observed = value;
  CHECK(observed == 7, "VmFence calls execute");
}

void TestMutexAndConditionVariable() {
  VmMutex mutex;
  VmCondVar condition;
  int counter = 0;
  bool ready = false;

  std::vector<std::thread> workers;
  for (int i = 0; i < 3; ++i) {
    workers.emplace_back([&] {
      for (int n = 0; n < 10000; ++n) {
        VmLockGuard lock(mutex);
        ++counter;
      }
    });
  }
  for (auto& worker : workers) {
    worker.join();
  }
  CHECK(counter == 30000, "VmMutex protects shared state");

  bool woke = false;
  std::thread waiter([&] {
    VmUniqueLock lock(mutex);
    condition.Wait(lock, [&] { return ready; });
    woke = true;
  });
  {
    VmUniqueLock lock(mutex);
    ready = true;
  }
  condition.NotifyAll();
  waiter.join();
  CHECK(woke, "VmCondVar wakes waiter");
}

void TestSharedMutex() {
  VmSharedMutex mutex;
  int value = 0;
  {
    VmSharedMutexUniqueLock lock(mutex);
    value = 42;
  }
  int observed = 0;
  {
    VmSharedLock lock(mutex);
    observed = value;
  }
  CHECK(observed == 42, "VmSharedMutex shared lock observes writer value");
}

void TestTimerQueue() {
  VmTimerQueue timers;
  const VmTimerTimePoint base = std::chrono::steady_clock::now();
  int first_payload = 1;
  int second_payload = 2;
  int third_payload = 3;

  const auto first = timers.Schedule(7, base + 100ms, &first_payload);
  const auto second = timers.Schedule(7, base + 10ms, &second_payload);
  CHECK(second.generation > first.generation,
        "rescheduled timer advances generation");
  CHECK(!timers.Cancel(first), "new generation invalidates old timer");
  CHECK(timers.Size() == 1, "timer queue keeps one active generation per key");

  const auto third = timers.Schedule(9, base + 30ms, &third_payload);
  CHECK(static_cast<bool>(third), "timer token is valid");

  nestvm::runtime_lib::VmExpiredTimer expired;
  CHECK(timers.PopExpired(base + 20ms, &expired),
        "timer queue pops earliest valid deadline");
  CHECK(expired.token.key == 7 && expired.payload == &second_payload,
        "timer queue returns newest generation payload");
  CHECK(timers.Cancel(third), "future timer can be cancelled");

  nestvm::runtime_lib::VmTimerTimePoint next;
  CHECK(!timers.PeekNextDeadline(&next), "cancelled timers do not become next");
  CHECK(timers.Size() == 0, "timer queue tracks active timer count");
}


}  // namespace

int main() {
  TestAtomicAndFence();
  TestMutexAndConditionVariable();
  TestSharedMutex();
  TestTimerQueue();
  if (g_failures != 0) {
    std::printf("runtime primitives smoke failed: %d\n", g_failures);
    return 1;
  }
  std::printf("runtime primitives smoke passed\n");
  return 0;
}
