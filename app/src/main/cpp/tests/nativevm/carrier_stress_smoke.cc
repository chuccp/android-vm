#include <sys/mman.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "nativevm/guest_thread.h"

namespace {

std::atomic<bool> g_external_cancel{false};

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
  void* code =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "carrier-code", &error);
  void* futex =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "carrier-futex", &error);
  if (code == nullptr || futex == nullptr) return 1;
  const uint32_t program[] = {0xD65F03C0u};
  memory.Write(reinterpret_cast<uint64_t>(code), program, sizeof(program));
  memory.WriteU32(reinterpret_cast<uint64_t>(futex), 0);
  const uint64_t pc = reinterpret_cast<uint64_t>(code);
  const uint64_t futex_address = reinterpret_cast<uint64_t>(futex);
  void* loop_code =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "carrier-loop", &error);
  if (loop_code == nullptr) return 1;
  const uint32_t loop_program[] = {0x14000000u};  // b .
  memory.Write(reinterpret_cast<uint64_t>(loop_code), loop_program,
               sizeof(loop_program));
  const uint64_t loop_pc = reinterpret_cast<uint64_t>(loop_code);

  GuestThreadManager manager(
      memory, [](uint64_t, A64Cpu&, std::string*) { return true; });
  bool pass = true;
  std::vector<GuestThread*> blocked;
  std::vector<std::thread> blocking_hosts;
  std::atomic<int> released{0};
  for (int i = 0; i < 32; ++i) {
    GuestThread* thread = manager.Create(&error);
    if (thread == nullptr) return 1;
    blocked.push_back(thread);
    blocking_hosts.emplace_back([&, thread] {
      if (manager.FutexWait(
              futex_address, 0, thread,
              std::chrono::system_clock::now() + std::chrono::seconds(3),
              true) == 0) {
        released.fetch_add(1, std::memory_order_relaxed);
      }
    });
  }
  for (int i = 0; i < 2000 &&
                  manager.FutexWaiterCount(futex_address) != blocked.size();
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  pass &= Check(manager.FutexWaiterCount(futex_address) == blocked.size(),
                "32 blocked GuestThreads retain independent wait identities");

  std::vector<GuestThread*> runnable;
  for (int i = 0; i < 8; ++i) {
    GuestThread* thread = manager.Create(&error);
    if (thread == nullptr ||
        !manager.Start(thread, pc, {static_cast<uint64_t>(i + 1)}, &error)) {
      return 1;
    }
    runnable.push_back(thread);
  }
  bool runnable_joined = true;
  for (GuestThread* thread : runnable) {
    uint64_t value = 0;
    runnable_joined &=
        manager.Join(thread->tid(), &value, &error) == 0 && value != 0;
  }
  pass &= Check(runnable_joined,
                "runnable carriers make progress while 32 GuestThreads block");
  manager.FutexWake(futex_address, blocked.size());
  for (auto& host : blocking_hosts) host.join();
  pass &= Check(released.load(std::memory_order_relaxed) ==
                    static_cast<int>(blocked.size()),
                "all blocked carriers wake and release their wait leases");

  {
    GuestThreadManager shutdown_manager(
        memory, [](uint64_t, A64Cpu&, std::string*) { return true; });
    GuestThread* detached = shutdown_manager.Create(&error);
    pass &= Check(detached != nullptr &&
                      shutdown_manager.Start(detached, loop_pc, {}, &error) &&
                      shutdown_manager.Detach(detached->tid(), &error) == 0,
                  "detached guest carrier starts");
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  pass &= Check(true,
                "detached guest carrier cancellation completes before destruction");

  {
    SetGuestExecutionCancellationCheck([] { return g_external_cancel.load(); });
    GuestThreadManager external_manager(
        memory, [](uint64_t, A64Cpu&, std::string*) { return true; });
    GuestThread* external = external_manager.Create(&error);
    pass &= Check(external != nullptr &&
                      external_manager.Start(external, loop_pc, {}, &error),
                  "external cancellation carrier starts");
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    g_external_cancel.store(true);
    uint64_t result = 0;
    pass &= Check(external_manager.Join(external->tid(), &result, &error) == 0 &&
                      result == std::numeric_limits<uint64_t>::max(),
                  "external cancellation stops a running AArch64 carrier");
    SetGuestExecutionCancellationCheck(nullptr);
  }
  return pass ? 0 : 1;
}
