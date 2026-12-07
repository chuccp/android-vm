#include <sys/mman.h>

#include <atomic>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "nativevm/guest_address_space.h"

int main() {
  using namespace dexvm::nativevm;
  GuestAddressSpace space;
  std::atomic<bool> failed{false};
  std::vector<std::thread> threads;
  for (uint32_t index = 0; index < 8; ++index) {
    threads.emplace_back([&, index] {
      std::string error;
      void* mapping =
          space.Reserve(0x1000, PROT_READ | PROT_WRITE, "thread-range", &error,
                        GuestMemoryKind::kHeap, index + 1, 0x1000);
      if (mapping == nullptr) {
        failed.store(true, std::memory_order_release);
        return;
      }
      const uint64_t value = 0xAA00000000000000ull | index;
      if (!space.WriteU64(reinterpret_cast<uint64_t>(mapping), value)) {
        failed.store(true, std::memory_order_release);
        return;
      }
      uint64_t observed = 0;
      if (!space.ReadU64(reinterpret_cast<uint64_t>(mapping), &observed) ||
          observed != value) {
        failed.store(true, std::memory_order_release);
      }
    });
  }
  for (auto& thread : threads) thread.join();
  if (failed.load(std::memory_order_acquire)) {
    std::cerr << "FAIL: concurrent GuestAddressSpace reserve/read/write\n";
    return 1;
  }
  std::string atomic_error;
  void* atomic_mapping =
      space.Reserve(0x1000, PROT_READ | PROT_WRITE, "atomic-range",
                    &atomic_error, GuestMemoryKind::kHeap, 100, 0x1000);
  if (atomic_mapping == nullptr || !space.WriteU64(
                                       reinterpret_cast<uint64_t>(atomic_mapping),
                                       0)) {
    std::cerr << "FAIL: prepare atomic range: " << atomic_error << "\n";
    return 1;
  }
  threads.clear();
  for (uint32_t index = 0; index < 8; ++index) {
    threads.emplace_back([&] {
      for (unsigned iteration = 0; iteration < 1000; ++iteration) {
        uint64_t previous = 0;
        if (!space.AtomicReadModifyWrite(
                reinterpret_cast<uint64_t>(atomic_mapping), sizeof(uint64_t),
                1, GuestAtomicOperation::kAdd, &previous)) {
          failed.store(true, std::memory_order_release);
          return;
        }
      }
    });
  }
  for (auto& thread : threads) thread.join();
  uint64_t atomic_value = 0;
  if (failed.load(std::memory_order_acquire) ||
      !space.ReadU64(reinterpret_cast<uint64_t>(atomic_mapping),
                     &atomic_value) ||
      atomic_value != 8000) {
    std::cerr << "FAIL: concurrent GuestAddressSpace atomic add value="
              << atomic_value << "\n";
    return 1;
  }
  if (space.mappings().size() != 9 || space.ranges().size() != 9 ||
      space.HasExecutableRange()) {
    std::cerr << "FAIL: GuestAddressSpace range metadata mismatch\n";
    return 1;
  }
  std::cout
      << "PASS: concurrent GuestAddressSpace reserve/read/write/atomic-add\n";
  return 0;
}
