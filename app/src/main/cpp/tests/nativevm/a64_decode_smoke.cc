#include <sys/mman.h>

#include <iostream>
#include <string>
#include <vector>

#include "nativevm/a64_cpu.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

bool WriteProgram(dexvm::nativevm::GuestAddressSpace* memory, uintptr_t base,
                  const std::vector<uint32_t>& instructions) {
  for (size_t index = 0; index < instructions.size(); ++index) {
    if (!memory->WriteU32(base + index * sizeof(uint32_t), instructions[index])) {
      return false;
    }
  }
  return true;
}

}  // namespace

int main() {
  using namespace dexvm::nativevm;
  GuestAddressSpace memory;
  std::string error;
  void* code = memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "test-code", &error);
  void* stack = memory.Reserve(0x10000, PROT_READ | PROT_WRITE, "test-stack", &error);
  if (code == nullptr || stack == nullptr) {
    std::cerr << "FAIL: reserve test memory: " << error << "\n";
    return 1;
  }
  A64ThreadContext context;
  A64Cpu cpu(memory, context,
             [](uint64_t, A64Cpu&, std::string*) { return true; });
  if (!cpu.SetStack(reinterpret_cast<uintptr_t>(stack), 0x10000, &error)) {
    std::cerr << "FAIL: set stack: " << error << "\n";
    return 1;
  }

  bool pass = true;
  const uintptr_t base = reinterpret_cast<uintptr_t>(code);
  pass &= Check(
      WriteProgram(&memory, base, {
          0x528000E0u,  // mov w0, #7
          0x14000002u,  // b +8
          0x52800020u,  // mov w0, #1 (skipped)
          0x11000800u,  // add w0, w0, #2
          0xD65F03C0u,  // ret
      }),
      "branch fixture written");
  A64CallResult branch = cpu.Call(base, {});
  if (!branch.ok || branch.value != 9) {
    std::cerr << "branch: ok=" << branch.ok << " value=" << branch.value
              << " error=" << branch.error << "\n";
  }
  pass &= Check(branch.ok && branch.value == 9, "B skips instruction and returns 9");

  pass &= Check(
      WriteProgram(&memory, base, {
          0xAA1E03F3u,  // mov x19, x30
          0x94000003u,  // bl +12
          0xAA1303FEu,  // mov x30, x19
          0xD65F03C0u,  // ret
          0x52800540u,  // mov w0, #42
          0xD65F03C0u,  // ret
      }),
      "call fixture written");
  A64CallResult call = cpu.Call(base, {});
  if (!call.ok || call.value != 42) {
    std::cerr << "call: ok=" << call.ok << " value=" << call.value
              << " error=" << call.error << "\n";
  }
  pass &= Check(call.ok && call.value == 42, "BL/ RET returns 42");

  pass &= Check(
      WriteProgram(&memory, base, {
          0xD2800000u,  // mov x0, #0
          0xFA400800u,  // ccmp x0, #0, #0, eq
          0x54000040u,  // b.eq +8
          0xD2800000u,  // mov x0, #0 (skipped)
          0xD2800020u,  // mov x0, #1
          0xD65F03C0u,  // ret
      }),
      "conditional compare fixture written");
  A64CallResult ccmp = cpu.Call(base, {});
  if (!ccmp.ok || ccmp.value != 1) {
    std::cerr << "ccmp: ok=" << ccmp.ok << " value=" << ccmp.value
              << " error=" << ccmp.error << "\n";
  }
  pass &= Check(ccmp.ok && ccmp.value == 1,
                "CCMP updates flags without writing a destination");

  pass &= Check(
      WriteProgram(&memory, base, {0xFFFFFFFFu}),
      "invalid instruction buffer written");
  A64CallResult invalid = cpu.Call(base, {}, 16);
  pass &= Check(!invalid.ok, "unknown instruction fails instead of host fallback");
  return pass ? 0 : 1;
}
