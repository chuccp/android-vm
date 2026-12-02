#include <sys/mman.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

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
  void* code = memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "thread-code",
                              &error);
  if (code == nullptr) {
    std::cerr << "FAIL: reserve code: " << error << "\n";
    return 1;
  }
  const uint64_t pc = reinterpret_cast<uint64_t>(code);
  const uint32_t program[] = {
      0xD53BD040u,  // mrs x0, tpidr_el0
      0xD65F03C0u,  // ret
  };
  if (!memory.Write(pc, program, sizeof(program))) {
    std::cerr << "FAIL: write thread program\n";
    return 1;
  }

  GuestThreadManager manager(
      memory, [](uint64_t, A64Cpu&, std::string*) { return true; });
  std::atomic<bool> exit_callback_called{false};
  manager.SetExitCallback(
      [&](GuestThread&, A64Cpu&, std::string*) {
        exit_callback_called.store(true, std::memory_order_release);
        return true;
      });
  GuestThread* main = manager.CreateMain(&error);
  bool pass = true;
  pass &= Check(main != nullptr, main == nullptr ? error : "main thread created");
  if (main == nullptr) return 1;
  GuestThreadResult main_result = manager.Run(main, pc, {});
  pass &= Check(main_result.ok && main_result.value == main->tls().block,
                "main thread MRS TPIDR_EL0 returns its Guest TLS");
  uint64_t tls_dtv = 0;
  uint64_t tls_thread_id = 0;
  memory.ReadU64(main->tls().block, &tls_dtv);
  memory.ReadU64(main->tls().block + 8, &tls_thread_id);
  pass &= Check(tls_dtv != 0 &&
                    tls_thread_id == main->pthread_identity() &&
                    manager.FindByPthread(main->pthread_identity()) == main,
                "Bionic TLS DTV and pthread identity slots are initialized");
  pass &= Check(manager.ErrnoAddress(main) == main->tls().block + 16,
                "Bionic TLS_SLOT_ERRNO matches __errno address");

  void* tls_template_a =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "tls-a", &error);
  void* tls_template_b =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "tls-b", &error);
  if (tls_template_a == nullptr || tls_template_b == nullptr) return 1;
  const uint64_t template_a = reinterpret_cast<uint64_t>(tls_template_a);
  const uint64_t template_b = reinterpret_cast<uint64_t>(tls_template_b);
  memory.WriteU32(template_a, 0x1111);
  memory.WriteU32(template_b, 0x2222);
  const uint64_t offset_a = manager.ReserveTlsOffset(8, 8);
  const uint64_t offset_b = manager.ReserveTlsOffset(8, 8);
  pass &= Check(offset_a != 0 && offset_b > offset_a &&
                    manager.RegisterTlsModule(101, offset_a, template_a, 4, 8,
                                              &error),
                error.empty() ? "first ELF TLS module registered" : error);
  uint64_t tls_a = manager.TlsGetAddr(main, 101, 0);
  memory.WriteU32(tls_a, 0xAAAA);
  pass &= Check(manager.RegisterTlsModule(102, offset_b, template_b, 4, 8,
                                          &error),
                error.empty() ? "second ELF TLS module registered" : error);
  uint32_t tls_a_value = 0;
  uint32_t tls_b_value = 0;
  memory.ReadU32(tls_a, &tls_a_value);
  memory.ReadU32(manager.TlsGetAddr(main, 102, 0), &tls_b_value);
  pass &= Check(tls_a_value == 0xAAAA && tls_b_value == 0x2222,
                "registering new TLS does not reset existing thread data");

  GuestThread* worker = manager.Create(&error);
  pass &= Check(worker != nullptr, worker == nullptr ? error : "worker thread created");
  if (worker == nullptr) return 1;
  GuestThreadResult worker_result = manager.Run(worker, pc, {});
  pass &= Check(worker_result.ok && worker_result.value == worker->tls().block,
                "worker thread MRS TPIDR_EL0 returns its Guest TLS");
  pass &= Check(main->tls().block != worker->tls().block,
                "main and worker have distinct Guest TLS blocks");
  pass &= Check(manager.ErrnoAddress(main) != manager.ErrnoAddress(worker),
                "thread errno addresses are isolated");
  manager.UnregisterTlsModule(101);
  pass &= Check(manager.TlsGetAddr(main, 101, 0) == 0,
                "unloaded TLS module is removed from runtime TLS lookup");

  manager.SetSpecific(main, 7, 0x1111u);
  manager.SetSpecific(worker, 7, 0x2222u);
  pass &= Check(manager.GetSpecific(main, 7) == 0x1111u &&
                    manager.GetSpecific(worker, 7) == 0x2222u,
                "pthread specific values are thread-local");

  GuestThread* carrier = manager.Create(&error);
  pass &= Check(carrier != nullptr, carrier == nullptr ? error : "carrier thread created");
  if (carrier == nullptr) return 1;
  pass &= Check(manager.Start(carrier, pc, {}, &error),
                error.empty() ? "guest thread carrier started" : error);
  uint64_t carrier_value = 0;
  pass &= Check(manager.Join(carrier->tid(), &carrier_value, &error) == 0,
                error.empty() ? "guest thread carrier joined" : error);
  pass &= Check(carrier_value == carrier->tls().block,
                "carrier execution used the worker's Guest TLS");
  pass &= Check(exit_callback_called.load(std::memory_order_acquire),
                "guest thread exit callback ran on carrier completion");

  void* futex_memory =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "guest-futex", &error);
  if (futex_memory == nullptr) return 1;
  const uint64_t futex_address = reinterpret_cast<uint64_t>(futex_memory);
  memory.WriteU32(futex_address, 0);
  GuestThread* futex_waiter = manager.Create(&error);
  if (futex_waiter == nullptr) return 1;
  std::atomic<bool> waiter_started{false};
  std::atomic<bool> waiter_woken{false};
  std::thread futex_thread([&] {
    waiter_started.store(true, std::memory_order_release);
    const int result = manager.FutexWait(
        futex_address, 0, futex_waiter,
        std::chrono::system_clock::now() + std::chrono::seconds(1), true);
    if (result == 0) {
      waiter_woken.store(true, std::memory_order_release);
    }
  });
  while (!waiter_started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  for (int i = 0; i < 1000 && manager.FutexWake(futex_address, 1) == 0; ++i) {
    std::this_thread::yield();
  }
  futex_thread.join();
  pass &= Check(waiter_woken.load(std::memory_order_acquire),
                "guest futex wait/wake wakes waiter");

  const uint64_t cancellation_pc = pc + 0x400;
  const uint32_t cancellation_program[] = {
      0x14000000u,  // b .
  };
  memory.Write(cancellation_pc, cancellation_program,
               sizeof(cancellation_program));
  GuestThread* cancellable = manager.Create(&error);
  if (cancellable == nullptr) return 1;
  pass &= Check(manager.SetCancelType(cancellable, 1, nullptr) == 0 &&
                    manager.Start(cancellable, cancellation_pc, {}, &error),
                error.empty() ? "asynchronous Guest cancellation armed"
                              : error);
  uint64_t cancellation_value = 0;
  manager.Cancel(cancellable);
  pass &= Check(manager.Join(cancellable->tid(), &cancellation_value,
                             &error) == 0 &&
                    cancellation_value == UINT64_MAX,
                "asynchronous cancellation stops the Guest interpreter");

  return pass ? 0 : 1;
}
