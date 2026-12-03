#include <sys/mman.h>

#include <cstring>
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
      WriteProgram(&memory, base, {
          0x52800068u,  // mov w8, #3
          0x528000E9u,  // mov w9, #7
          0x1B097D00u,  // madd w0, w8, w9, wzr
          0xD65F03C0u,  // ret
      }),
      "integer multiply-add fixture written");
  A64CallResult madd = cpu.Call(base, {});
  pass &= Check(madd.ok && madd.value == 21,
                "MADD executes 32-bit multiply-add");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x52800061u,  // mov w1, #3
          0x528000E8u,  // mov w8, #7
          0x9BA87C28u,  // umaddl x8, w1, w8, xzr
          0xAA0803E0u,  // mov x0, x8
          0xD65F03C0u,  // ret
      }),
      "unsigned widening multiply-add fixture written");
  A64CallResult umaddl = cpu.Call(base, {});
  if (!umaddl.ok || umaddl.value != 21) {
    std::cerr << "umaddl: ok=" << umaddl.ok << " value=" << umaddl.value
              << " error=" << umaddl.error << "\n";
  }
  pass &= Check(umaddl.ok && umaddl.value == 21,
                "UMADDL executes unsigned widening multiply-add");

  pass &= Check(
      WriteProgram(&memory, base, {
          0xD28000E9u,  // mov x9, #7
          0x9AC90809u,  // udiv x9, x0, x9
          0xAA0903E0u,  // mov x0, x9
          0xD65F03C0u,  // ret
      }),
      "unsigned divide fixture written");
  A64CallResult udiv = cpu.Call(base, {42});
  pass &= Check(udiv.ok && udiv.value == 6,
                "UDIV executes 64-bit unsigned division");

  pass &= Check(
      WriteProgram(&memory, base, {
          0xD2800028u,  // mov x8, #1
          0xD280006Au,  // mov x10, #3
          0xB37FF948u,  // bfi x8, x10, #1, #63
          0xAA0803E0u,  // mov x0, x8
          0xD65F03C0u,  // ret
      }),
      "bitfield insert fixture written");
  A64CallResult bfi = cpu.Call(base, {});
  pass &= Check(bfi.ok && bfi.value == 7,
                "BFI inserts a masked bitfield");

  pass &= Check(
      WriteProgram(&memory, base, {
          0xB204C7E8u,  // orr x8, xzr, #0x3030303030303030
          0xAA0803E0u,  // mov x0, x8
          0xD65F03C0u,  // ret
      }),
      "logical immediate fixture written");
  A64CallResult logical_immediate = cpu.Call(base, {});
  if (!logical_immediate.ok ||
      logical_immediate.value != 0x3030303030303030ULL) {
    std::cerr << "logical immediate: ok=" << logical_immediate.ok
              << " value=0x" << std::hex << logical_immediate.value
              << std::dec << " error=" << logical_immediate.error << "\n";
  }
  pass &= Check(logical_immediate.ok &&
                    logical_immediate.value ==
                        0x3030303030303030ULL,
                "ORR decodes a repeated logical-immediate pattern");

  cpu.SetSyscallHandler(
      [](A64Cpu& syscall_cpu, std::string*) {
        syscall_cpu.SetReturnValue(77);
        return true;
      });
  pass &= Check(
      WriteProgram(&memory, base, {
          0xD4000001u,  // svc #0
          0xD65F03C0u,  // ret
      }),
      "SVC fixture written");
  A64CallResult svc = cpu.Call(base, {});
  pass &= Check(svc.ok && svc.value == 77,
                "SVC dispatches through the Guest syscall handler");

  pass &= Check(
      WriteProgram(&memory, base, {
          0xD2800553u,  // mov x19, #42
          0x9E670260u,  // fmov d0, x19
          0x9E660000u,  // fmov x0, d0
          0xD65F03C0u,  // ret
      }),
      "FMOV GPR/vector fixture written");
  A64CallResult fmov = cpu.Call(base, {});
  pass &= Check(fmov.ok && fmov.value == 42,
                "FMOV transfers scalar values between GPR and D registers");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x1E6F1000u,  // fmov d0, #1.5
          0x9E660000u,  // fmov x0, d0
          0xD65F03C0u,  // ret
      }),
      "FMOV double-immediate fixture written");
  A64CallResult fmov_double_immediate = cpu.Call(base, {});
  if (!fmov_double_immediate.ok ||
      fmov_double_immediate.value != 0x3FF8000000000000ULL) {
    std::cerr << "fmov double immediate: ok=" << fmov_double_immediate.ok
              << " value=0x" << std::hex << fmov_double_immediate.value
              << std::dec << " error=" << fmov_double_immediate.error << "\n";
  }
  pass &= Check(fmov_double_immediate.ok &&
                    fmov_double_immediate.value ==
                        0x3FF8000000000000ULL,
                "FMOV expands a double-precision immediate");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x1E2F1000u,  // fmov s0, #1.5
          0x1E260000u,  // fmov w0, s0
          0xD65F03C0u,  // ret
      }),
      "FMOV single-immediate fixture written");
  A64CallResult fmov_single_immediate = cpu.Call(base, {});
  pass &= Check(fmov_single_immediate.ok &&
                    fmov_single_immediate.value == 0x3FC00000u,
                "FMOV expands a single-precision immediate");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x1E601000u,  // fmov d0, #2.0
          0x1E611001u,  // fmov d1, #3.0
          0x1E612802u,  // fadd d2, d0, d1
          0x9E660040u,  // fmov x0, d2
          0xD65F03C0u,  // ret
      }),
      "scalar double arithmetic fixture written");
  A64CallResult fp_add = cpu.Call(base, {});
  pass &= Check(fp_add.ok && fp_add.value == 0x4014000000000000ULL,
                "FADD executes scalar double arithmetic");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x1E2E1000u,  // fmov s0, #1.0
          0x1E211001u,  // fmov s1, #3.0
          0x1E2C1002u,  // fmov s2, #0.5
          0x1F010040u,  // fmadd s0, s2, s1, s0
          0x1E260000u,  // fmov w0, s0
          0xD65F03C0u,  // ret
      }),
      "scalar fused multiply-add fixture written");
  A64CallResult fp_fma = cpu.Call(base, {});
  if (!fp_fma.ok || fp_fma.value != 0x40200000u) {
    std::cerr << "fma: ok=" << fp_fma.ok << " value=0x" << std::hex
              << fp_fma.value << std::dec << " error=" << fp_fma.error << "\n";
  }
  pass &= Check(fp_fma.ok && fp_fma.value == 0x40200000u,
                "FMADD executes scalar single-precision arithmetic");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x52800120u,  // mov w0, #9
          0x528000E1u,  // mov w1, #7
          0x6B00001Fu,  // cmp w0, w0
          0x1A800020u,  // csel w0, w1, w0, eq
          0xD65F03C0u,  // ret
      }),
      "conditional select fixture written");
  A64CallResult csel = cpu.Call(base, {});
  pass &= Check(csel.ok && csel.value == 7,
                "CSEL selects the true source");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x52800120u,  // mov w0, #9
          0x528000E1u,  // mov w1, #7
          0x6B01001Fu,  // cmp w0, w1
          0x5A810000u,  // csinv w0, w0, w1, eq
          0xD65F03C0u,  // ret
      }),
      "conditional invert fixture written");
  A64CallResult csinv = cpu.Call(base, {});
  pass &= Check(csinv.ok && csinv.value == 0xFFFFFFF8u,
                "CSINV selects and inverts the false source");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x52800548u,  // mov w8, #42
          0x1E270100u,  // fmov s0, w8
          0x1E260009u,  // fmov w9, s0
          0xAA0903E0u,  // mov x0, x9
          0xD65F03C0u,  // ret
      }),
      "FMOV W/S register fixture written");
  A64CallResult fmov_w = cpu.Call(base, {});
  pass &= Check(fmov_w.ok && fmov_w.value == 42,
                "FMOV preserves W/S source and destination register fields");

  context.vector[0][0] = 0x0F;
  context.vector[0][1] = 0x01;
  pass &= Check(
      WriteProgram(&memory, base, {
          0x0E205800u,  // cnt v0.8b, v0.8b
          0xD65F03C0u,  // ret
      }),
      "NEON count fixture written");
  A64CallResult count = cpu.Call(base, {});
  pass &= Check(count.ok && context.vector[0][0] == 4 &&
                    context.vector[0][1] == 1,
                "NEON CNT counts set bits in each vector byte");

  std::memset(context.vector[0], 0, sizeof(context.vector[0]));
  context.vector[0][0] = 1;
  context.vector[0][1] = 2;
  context.vector[0][2] = 3;
  pass &= Check(
      WriteProgram(&memory, base, {
          0x2E303800u,  // uaddlv h0, v0.8b
          0xD65F03C0u,  // ret
      }),
      "NEON widening sum fixture written");
  A64CallResult sum = cpu.Call(base, {});
  uint16_t vector_sum = 0;
  std::memcpy(&vector_sum, context.vector[0], sizeof(vector_sum));
  pass &= Check(sum.ok && vector_sum == 6,
                "NEON UADDLV sums unsigned vector lanes");

  context.x[0] = 0x1122334455667788ULL;
  context.x[3] = 0xA7;
  pass &= Check(
      WriteProgram(&memory, base, {
          0x4E080C02u,  // dup v2.2d, x0
          0x4E010C63u,  // dup v3.16b, w3
          0xD65F03C0u,  // ret
      }),
      "NEON duplicate fixture written");
  A64CallResult duplicate = cpu.Call(base, {});
  bool duplicate_ok = true;
  for (size_t offset = 0; offset < 16; offset += 8) {
    uint64_t lane = 0;
    std::memcpy(&lane, context.vector[2] + offset, sizeof(lane));
    duplicate_ok &= lane == 0x1122334455667788ULL;
  }
  for (size_t offset = 0; offset < 16; ++offset) {
    duplicate_ok &= context.vector[3][offset] == 0xA7;
  }
  pass &= Check(duplicate.ok && duplicate_ok,
                "NEON DUP broadcasts integer lanes across the vector");

  pass &= Check(
      WriteProgram(&memory, base, {
          0x52800020u,  // mov w0, #1
          0xD65F03C0u,  // ret
      }),
      "SMC fixture written");
  A64CallResult before_smc = cpu.Call(base, {});
  const uint64_t smc_epoch = memory.CodeEpoch();
  memory.WriteU32(base, 0x52800040u);  // mov w0, #2
  A64CallResult after_smc = cpu.Call(base, {});
  pass &= Check(before_smc.ok && before_smc.value == 1 &&
                    after_smc.ok && after_smc.value == 2 &&
                    memory.CodeEpoch() > smc_epoch &&
                    memory.CodeEpochFor(base) == memory.CodeEpoch(),
                "Guest code writes advance the code epoch and refetch instructions");

  pass &= Check(
      WriteProgram(&memory, base, {0xFFFFFFFFu}),
      "invalid instruction buffer written");
  A64CallResult invalid = cpu.Call(base, {}, 16);
  pass &= Check(!invalid.ok, "unknown instruction fails instead of host fallback");
  return pass ? 0 : 1;
}
