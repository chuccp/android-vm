#include <sys/mman.h>

#include <atomic>
#include <chrono>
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

}  // namespace

int main() {
  using namespace dexvm::nativevm;
  GuestAddressSpace memory;
  std::string error;
  void* state = memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "futex-state",
                               &error);
  if (state == nullptr) {
    std::cerr << "FAIL: reserve futex state: " << error << "\n";
    return 1;
  }
  GuestThreadManager manager(
      memory, [](uint64_t, A64Cpu&, std::string*) { return true; });
  const uint64_t first = reinterpret_cast<uint64_t>(state);
  const uint64_t second = first + 0x100;
  const uint64_t operation = first + 0x200;
  memory.WriteU32(first, 0);
  memory.WriteU32(second, 0);
  memory.WriteU32(operation, 0);
  bool pass = true;

  std::vector<GuestThread*> waiters;
  std::vector<std::thread> hosts;
  std::atomic<int> completed{0};
  auto wait = [&](GuestThread* thread, uint64_t address) {
    const int status = manager.FutexWait(
        address, 0, thread,
        std::chrono::system_clock::now() + std::chrono::seconds(2), true);
    if (status == 0) completed.fetch_add(1, std::memory_order_relaxed);
  };
  for (int i = 0; i < 3; ++i) {
    GuestThread* thread = manager.Create(&error);
    if (thread == nullptr) return 1;
    waiters.push_back(thread);
    hosts.emplace_back(wait, thread, first);
  }
  for (int i = 0; i < 1000 && manager.FutexWaiterCount(first) != 3; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  pass &= Check(manager.FutexWaiterCount(first) == 3,
                "futex table tracks three FIFO waiters");

  const int requeued = manager.FutexRequeue(first, second, 1, 1);
  pass &= Check(requeued == 1 && manager.FutexWaiterCount(first) == 1 &&
                    manager.FutexWaiterCount(second) == 1,
                "futex requeue wakes one waiter and migrates one waiter");
  manager.FutexWake(first, 1);
  manager.FutexWake(second, 1);
  for (auto& host : hosts) host.join();
  pass &= Check(completed.load(std::memory_order_relaxed) == 3,
                "requeued and woken futex waiters all complete");

  completed.store(0, std::memory_order_relaxed);
  GuestThread* first_waiter = manager.Create(&error);
  GuestThread* operation_waiter = manager.Create(&error);
  if (first_waiter == nullptr || operation_waiter == nullptr) return 1;
  hosts.clear();
  hosts.emplace_back(wait, first_waiter, first);
  hosts.emplace_back(wait, operation_waiter, operation);
  for (int i = 0; i < 1000 &&
                  (manager.FutexWaiterCount(first) != 1 ||
                   manager.FutexWaiterCount(operation) != 1);
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  constexpr uint32_t kFutexOpSet = 0;
  constexpr uint32_t kFutexOpEqual = 0;
  constexpr uint32_t kFutexWakeOperation =
      (kFutexOpSet << 28) | (kFutexOpEqual << 24) | (1u << 12);
  const int wake_op_result =
      manager.FutexWakeOp(first, 1, operation, 1, kFutexWakeOperation);
  uint32_t operation_value = 0;
  memory.ReadU32(operation, &operation_value);
  for (auto& host : hosts) host.join();
  pass &= Check(wake_op_result == 2 && operation_value == 1 &&
                    completed.load(std::memory_order_relaxed) == 2,
                "FUTEX_WAKE_OP applies the atomic operation and wakes both queues");

  const uint64_t masked = first + 0x300;
  memory.WriteU32(masked, 0);
  completed.store(0, std::memory_order_relaxed);
  hosts.clear();
  auto wait_mask = [&](GuestThread* thread, uint32_t bitset) {
    const int status = manager.FutexWait(
        masked, 0, thread,
        std::chrono::system_clock::now() + std::chrono::seconds(2), true,
        bitset);
    if (status == 0) completed.fetch_add(1, std::memory_order_relaxed);
  };
  GuestThread* mask_one = manager.Create(&error);
  GuestThread* mask_two = manager.Create(&error);
  if (mask_one == nullptr || mask_two == nullptr) return 1;
  hosts.emplace_back(wait_mask, mask_one, 0x1u);
  hosts.emplace_back(wait_mask, mask_two, 0x2u);
  for (int i = 0; i < 1000 && manager.FutexWaiterCount(masked) != 2; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  pass &= Check(manager.FutexWaiterCount(masked) == 2,
                "futex bitset waiters are queued with independent masks");
  pass &= Check(manager.FutexWake(masked, 1, 0x4u) == 0 &&
                    manager.FutexWaiterCount(masked) == 2,
                "FUTEX_WAKE_BITSET ignores non-matching waiters");
  const int first_masked_wake = manager.FutexWake(masked, 1, 0x1u);
  for (int i = 0; i < 1000 && completed.load(std::memory_order_relaxed) != 1;
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  pass &= Check(first_masked_wake == 1 && manager.FutexWaiterCount(masked) == 1 &&
                    completed.load(std::memory_order_relaxed) == 1,
                "FUTEX_WAKE_BITSET wakes only the matching waiter");
  pass &= Check(manager.FutexWake(masked, 1, 0x2u) == 1,
                "second bitset mask wakes the remaining waiter");
  for (auto& host : hosts) host.join();
  pass &= Check(manager.FutexWake(masked, 1, 0xffffffffu) == 0,
                "FUTEX_WAKE_BITSET with an empty queue returns zero");
  return pass ? 0 : 1;
}
