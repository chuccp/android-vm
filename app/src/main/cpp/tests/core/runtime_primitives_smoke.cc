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
using dexvm::runtime_lib::CarrierThreadHandle;
using dexvm::runtime_lib::VmAtomic;
using dexvm::runtime_lib::VmCondVar;
using dexvm::runtime_lib::VmFence;
using dexvm::runtime_lib::VmLockGuard;
using dexvm::runtime_lib::VmMemoryOrder;
using dexvm::runtime_lib::VmMutex;
using dexvm::runtime_lib::VmSharedLock;
using dexvm::runtime_lib::VmSharedMutex;
using dexvm::runtime_lib::VmSharedMutexUniqueLock;
using dexvm::runtime_lib::VmTimerQueue;
using dexvm::runtime_lib::VmTimerTimePoint;
using dexvm::runtime_lib::VmUniqueLock;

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

  std::vector<CarrierThreadHandle> workers;
  for (int i = 0; i < 4; ++i) {
    CarrierThreadHandle worker;
    CHECK(worker.Start([&] {
      for (int n = 0; n < 25000; ++n) {
        counter.FetchAdd(1, VmMemoryOrder::kRelaxed);
      }
    }), "carrier thread starts for atomic stress");
    workers.push_back(std::move(worker));
  }
  for (auto& worker : workers) {
    CHECK(worker.Join(), "carrier thread joins after atomic stress");
  }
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

  std::vector<CarrierThreadHandle> workers;
  for (int i = 0; i < 3; ++i) {
    CarrierThreadHandle worker;
    CHECK(worker.Start([&] {
      for (int n = 0; n < 10000; ++n) {
        VmLockGuard lock(mutex);
        ++counter;
      }
    }), "carrier thread starts for mutex stress");
    workers.push_back(std::move(worker));
  }
  for (auto& worker : workers) {
    CHECK(worker.Join(), "carrier thread joins after mutex stress");
  }
  CHECK(counter == 30000, "VmMutex protects shared state");

  CarrierThreadHandle waiter;
  bool woke = false;
  CHECK(waiter.Start([&] {
    VmUniqueLock lock(mutex);
    condition.Wait(lock, [&] { return ready; });
    woke = true;
  }), "condition waiter starts");
  {
    VmUniqueLock lock(mutex);
    ready = true;
  }
  condition.NotifyAll();
  CHECK(waiter.Join(), "condition waiter joins");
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

  dexvm::runtime_lib::VmExpiredTimer expired;
  CHECK(timers.PopExpired(base + 20ms, &expired),
        "timer queue pops earliest valid deadline");
  CHECK(expired.token.key == 7 && expired.payload == &second_payload,
        "timer queue returns newest generation payload");
  CHECK(timers.Cancel(third), "future timer can be cancelled");

  dexvm::runtime_lib::VmTimerTimePoint next;
  CHECK(!timers.PeekNextDeadline(&next), "cancelled timers do not become next");
  CHECK(timers.Size() == 0, "timer queue tracks active timer count");
}

void TestCarrierThreadHandle() {
  CarrierThreadHandle external = CarrierThreadHandle::AdoptCurrent();
  CHECK(external.IsExternal(), "adopted caller carrier is external");
  CHECK(!external.Join(), "external carrier is not joined by thread handle");
  CHECK(CarrierThreadHandle::HardwareConcurrency() >= 1,
        "hardware concurrency fallback is nonzero");

  VmAtomic<int> value{0};
  CarrierThreadHandle worker;
  CHECK(worker.Start([&] { value.Store(11); }), "carrier thread starts");
  CHECK(worker.Joinable(), "started carrier reports joinable");
  CHECK(worker.Join(), "started carrier joins");
  CHECK(value.Load() == 11, "carrier thread body executes");
}

}  // namespace

int main() {
  TestAtomicAndFence();
  TestMutexAndConditionVariable();
  TestSharedMutex();
  TestTimerQueue();
  TestCarrierThreadHandle();
  if (g_failures != 0) {
    std::printf("runtime primitives smoke failed: %d\n", g_failures);
    return 1;
  }
  std::printf("runtime primitives smoke passed\n");
  return 0;
}
