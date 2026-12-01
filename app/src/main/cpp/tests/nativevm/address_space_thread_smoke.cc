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
  if (space.mappings().size() != 8 || space.ranges().size() != 8 ||
      space.HasExecutableRange()) {
    std::cerr << "FAIL: GuestAddressSpace range metadata mismatch\n";
    return 1;
  }
  std::cout << "PASS: concurrent GuestAddressSpace reserve/read/write\n";
  return 0;
}
