#include <sys/mman.h>

#include <cstdint>
#include <iostream>
#include <string>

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
  GuestThread* main = manager.CreateMain(&error);
  bool pass = true;
  pass &= Check(main != nullptr, main == nullptr ? error : "main thread created");
  if (main == nullptr) return 1;
  GuestThreadResult main_result = manager.Run(main, pc, {});
  pass &= Check(main_result.ok && main_result.value == main->tls().block,
                "main thread MRS TPIDR_EL0 returns its Guest TLS");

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

  return pass ? 0 : 1;
}
