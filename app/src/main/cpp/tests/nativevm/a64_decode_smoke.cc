#include <sys/mman.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "nativevm/a64_cpu.h"

namespace {

int* g_cancel_polls = nullptr;
bool CancelPollThunk(void*) { return ++(*g_cancel_polls) >= 3; }

bool Check(bool condition, const std::string &message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

bool WriteProgram(nestvm::nativevm::GuestAddressSpace *memory, uintptr_t base,
                  const std::vector<uint32_t> &instructions) {
  for (size_t index = 0; index < instructions.size(); ++index) {
    if (!memory->WriteU32(base + index * sizeof(uint32_t),
                          instructions[index])) {
      return false;
    }
  }
  return true;
}

} // namespace

int main() {
  using namespace nestvm::nativevm;
  GuestAddressSpace memory;
  std::string error;
  void *code =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "test-code", &error);
  void *stack =
      memory.Reserve(0x10000, PROT_READ | PROT_WRITE, "test-stack", &error);
  if (code == nullptr || stack == nullptr) {
    std::cerr << "FAIL: reserve test memory: " << error << "\n";
    return 1;
  }
  A64ThreadContext context;
  A64Cpu cpu(memory, context,
             [](uint64_t, A64Cpu &, std::string *) { return true; });
  if (!cpu.SetStack(reinterpret_cast<uintptr_t>(stack), 0x10000, &error)) {
    std::cerr << "FAIL: set stack: " << error << "\n";
    return 1;
  }

  bool pass = true;
  const uintptr_t base = reinterpret_cast<uintptr_t>(code);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x528000E0u, // mov w0, #7
                                 0x14000002u, // b +8
                                 0x52800020u, // mov w0, #1 (skipped)
                                 0x11000800u, // add w0, w0, #2
                                 0xD65F03C0u, // ret
                             }),
                "branch fixture written");
  A64CallResult branch = cpu.Call(base, {});
  if (!branch.ok || branch.value != 9) {
    std::cerr << "branch: ok=" << branch.ok << " value=" << branch.value
              << " error=" << branch.error << "\n";
  }
  pass &= Check(branch.ok && branch.value == 9,
                "B skips instruction and returns 9");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xAA1E03F3u, // mov x19, x30
                                 0x94000003u, // bl +12
                                 0xAA1303FEu, // mov x30, x19
                                 0xD65F03C0u, // ret
                                 0x52800540u, // mov w0, #42
                                 0xD65F03C0u, // ret
                             }),
                "call fixture written");
  A64CallResult call = cpu.Call(base, {});
  if (!call.ok || call.value != 42) {
    std::cerr << "call: ok=" << call.ok << " value=" << call.value
              << " error=" << call.error << "\n";
  }
  pass &= Check(call.ok && call.value == 42, "BL/ RET returns 42");

#if defined(__aarch64__)
  const uintptr_t native_control_base = base + 0x100;
  pass &= Check(WriteProgram(&memory, native_control_base,
                             {
                                 0x52800000u,  // mov w0, #0
                                 0x52800081u,  // mov w1, #4
                                 0x11000C00u,  // add w0, w0, #3
                                 0x71000421u,  // subs w1, w1, #1
                                 0x54FFFFC1u,  // b.ne -8
                                 0x7100301Fu,  // cmp w0, #12
                                 0x54000061u,  // b.ne +12
                                 0x528058E0u,  // mov w0, #711
                                 0xD65F03C0u,  // ret
                                 0x12800000u,  // mov w0, #-1
                                 0xD65F03C0u,  // ret
                             }),
                "native control-flow fixture written");
  const uint64_t native_instructions_before = A64JitInstructionCount();
  const uint64_t native_blocks_before = A64JitCompiledBlockCount();
  SetA64JitEnabled(true);
  A64CallResult native_control = cpu.Call(native_control_base, {});
  SetA64JitEnabled(false);
  const uint64_t native_instruction_delta =
      A64JitInstructionCount() - native_instructions_before;
  pass &= Check(native_control.ok && native_control.value == 711 &&
                    native_instruction_delta == 18 &&
                    A64JitCompiledBlockCount() > native_blocks_before,
                "JIT executes flag comparison and conditional branch blocks");

  const uintptr_t native_bit_base = base + 0x200;
  pass &= Check(WriteProgram(&memory, native_bit_base,
                             {
                                 0x52800002u,  // mov w2, #0
                                 0x350000C2u,  // cbnz w2, +24
                                 0x34000042u,  // cbz w2, +8
                                 0x14000004u,  // b +16
                                 0x52805900u,  // mov w0, #712
                                 0x37000040u,  // tbnz w0, #0, +8
                                 0x36000060u,  // tbz w0, #0, +12
                                 0x12800000u,  // mov w0, #-1
                                 0xD65F03C0u,  // ret
                                 0xD65F03C0u,  // ret
                             }),
                "native bit-branch fixture written");
  const uint64_t bit_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_bit = cpu.Call(native_bit_base, {});
  SetA64JitEnabled(false);
  pass &= Check(native_bit.ok && native_bit.value == 712 &&
                    A64JitInstructionCount() - bit_instructions_before == 7,
                "JIT executes CBZ/CBNZ/TBZ/TBNZ two-way exits");

  const uintptr_t native_call_base = base + 0x300;
  pass &= Check(WriteProgram(&memory, native_call_base,
                             {
                                 0xAA1E03E9u,  // mov x9, x30
                                 0x94000005u,  // bl +20
                                 0x710B241Fu,  // cmp w0, #713
                                 0x540000A1u,  // b.ne +20
                                 0x52805920u,  // mov w0, #713
                                 0xD65F0120u,  // ret x9
                                 0x52805920u,  // mov w0, #713
                                 0xD65F03C0u,  // ret
                                 0x12800000u,  // mov w0, #-1
                                 0xD65F0120u,  // ret x9
                             }),
                "native BL/RET fixture written");
  const uint64_t call_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_call = cpu.Call(native_call_base, {});
  SetA64JitEnabled(false);
  pass &= Check(native_call.ok && native_call.value == 713 &&
                    A64JitInstructionCount() - call_instructions_before == 8,
                "JIT executes BL, return address and RET-register exits");

  const uintptr_t native_adr_base = base + 0x400;
  pass &= Check(WriteProgram(&memory, native_adr_base,
                             {
                                 0x10000061u,  // adr x1, +12
                                 0xB9400020u,  // ldr w0, [x1]
                                 0xD65F03C0u,  // ret
                                 0x12345678u,  // data
                             }),
                "native ADR fixture written");
  const uint64_t adr_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_adr = cpu.Call(native_adr_base, {});
  SetA64JitEnabled(false);
  pass &= Check(native_adr.ok && native_adr.value == 0x12345678u &&
                    A64JitInstructionCount() - adr_instructions_before == 3,
                "JIT materializes ADR with guest PC semantics");

  const uintptr_t native_literal_base = base + 0x440;
  pass &= Check(WriteProgram(&memory, native_literal_base,
                             {
                                 0x18000040u,  // ldr w0, +8
                                 0xD65F03C0u,  // ret
                                 0x12345678u,  // data
                             }),
                "native literal-load fixture written");
  const uint64_t literal_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_literal = cpu.Call(native_literal_base, {});
  SetA64JitEnabled(false);
  pass &= Check(native_literal.ok && native_literal.value == 0x12345678u &&
                    A64JitInstructionCount() - literal_instructions_before == 2,
                "JIT resolves literal loads against the guest PC");

  const uintptr_t native_vector_literal_base = base + 0x600;
  pass &= Check(WriteProgram(&memory, native_vector_literal_base,
                             {
                                 0x9C000040u,  // ldr q0, +8
                                 0xD65F03C0u,  // ret
                                 0x55667788u,
                                 0x11223344u,
                                 0xDDEEFF00u,
                                 0x99AABBCCu,
                             }),
                "native vector literal fixture written");
  const uint64_t vector_literal_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_vector_literal =
      cpu.Call(native_vector_literal_base, {});
  SetA64JitEnabled(false);
  uint64_t vector_lanes[2] = {};
  std::memcpy(vector_lanes, cpu.context().vector[0], sizeof(vector_lanes));
  pass &= Check(native_vector_literal.ok &&
                    vector_lanes[0] == 0x1122334455667788ULL &&
                    vector_lanes[1] == 0x99AABBCCDDEEFF00ULL &&
                    A64JitInstructionCount() -
                            vector_literal_instructions_before ==
                        2,
                "JIT loads vector literals without clobbering Guest GPRs");

  const uintptr_t native_neon_base = base + 0xE40;
  for (size_t lane = 0; lane < 4; ++lane) {
    const uint32_t left = 11 + static_cast<uint32_t>(lane * 2);
    const uint32_t right = 100 + static_cast<uint32_t>(lane * 3);
    std::memcpy(cpu.context().vector[1] + lane * 4, &left, sizeof(left));
    std::memcpy(cpu.context().vector[2] + lane * 4, &right, sizeof(right));
  }
  pass &= Check(WriteProgram(&memory, native_neon_base,
                             {
                                 0x4EA28420u,  // add v0.4s, v1.4s, v2.4s
                                 0xD65F03C0u,  // ret
                             }),
                "native integer-SIMD fixture written");
  const uint64_t neon_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_neon = cpu.Call(native_neon_base, {});
  SetA64JitEnabled(false);
  bool native_neon_ok = native_neon.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, sizeof(value));
    native_neon_ok &=
        value == 111 + static_cast<uint32_t>(lane * 5);
  }
  pass &= Check(native_neon_ok &&
                    A64JitInstructionCount() - neon_instructions_before == 2,
                "JIT executes whitelisted integer NEON natively");

  const uintptr_t native_neon_count_base = base + 0xE60;
  cpu.context().vector[0][0] = 0x0F;
  cpu.context().vector[0][1] = 0x01;
  pass &= Check(WriteProgram(&memory, native_neon_count_base,
                             {
                                 0x0E205800u,  // cnt v0.8b, v0.8b
                                 0x4E010C01u,  // dup v1.16b, w0
                                 0xD65F03C0u,  // ret
                             }),
                "native integer-SIMD misc fixture written");
  const uint64_t neon_count_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_neon_count =
      cpu.Call(native_neon_count_base, {0xA5});
  SetA64JitEnabled(false);
  bool native_neon_count_ok = native_neon_count.ok &&
                              cpu.context().vector[0][0] == 4 &&
                              cpu.context().vector[0][1] == 1;
  for (uint8_t value : cpu.context().vector[1]) {
    native_neon_count_ok &= value == 0xA5;
  }
  pass &= Check(native_neon_count_ok &&
                    A64JitInstructionCount() -
                            neon_count_instructions_before ==
                        3,
                "JIT executes whitelisted CNT/DUP NEON natively");

  const uintptr_t native_safe_scalar_fp_base = base + 0xF00;
  pass &= Check(WriteProgram(&memory, native_safe_scalar_fp_base,
                             {
                                 0x1E6F1000u,  // fmov d0, #1.5
                                 0x9E660000u,  // fmov x0, d0
                                 0xD65F03C0u,  // ret
                             }),
                "native safe scalar-FP fixture written");
  const uint64_t safe_scalar_fp_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_safe_scalar_fp =
      cpu.Call(native_safe_scalar_fp_base, {});
  SetA64JitEnabled(false);
  if (!native_safe_scalar_fp.ok ||
      native_safe_scalar_fp.value != 0x3FF8000000000000ULL ||
      A64JitInstructionCount() - safe_scalar_fp_instructions_before != 3) {
    std::cerr << "safe scalar FP: ok=" << native_safe_scalar_fp.ok
              << " value=0x" << std::hex << native_safe_scalar_fp.value
              << " delta="
              << A64JitInstructionCount() - safe_scalar_fp_instructions_before
              << std::dec << " error=" << native_safe_scalar_fp.error << "\n";
  }
  pass &= Check(native_safe_scalar_fp.ok &&
                    native_safe_scalar_fp.value ==
                        0x3FF8000000000000ULL &&
                    A64JitInstructionCount() -
                            safe_scalar_fp_instructions_before ==
                        3,
                "JIT executes non-flag scalar FP moves natively");

  const uintptr_t native_safe_vector_fp_base = base + 0xF20;
  const float vector_fp_source[4] = {-1.5f, -2.25f, 0.0f, -4.0f};
  const float vector_fp_neg_source[4] = {1.5f, -2.25f, 3.0f, -4.0f};
  std::memcpy(cpu.context().vector[1], vector_fp_source,
              sizeof(vector_fp_source));
  std::memcpy(cpu.context().vector[3], vector_fp_neg_source,
              sizeof(vector_fp_neg_source));
  pass &= Check(WriteProgram(&memory, native_safe_vector_fp_base,
                             {
                                 0x4EA0F820u,  // fabs v0.4s, v1.4s
                                 0x6EA0F862u,  // fneg v2.4s, v3.4s
                                 0xD65F03C0u,  // ret
                             }),
                "native safe vector-FP fixture written");
  const uint64_t safe_vector_fp_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_safe_vector_fp =
      cpu.Call(native_safe_vector_fp_base, {});
  SetA64JitEnabled(false);
  bool native_safe_vector_fp_ok = native_safe_vector_fp.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    float absolute = 0;
    float negated = 0;
    std::memcpy(&absolute, cpu.context().vector[0] + lane * 4,
                sizeof(absolute));
    std::memcpy(&negated, cpu.context().vector[2] + lane * 4,
                sizeof(negated));
    native_safe_vector_fp_ok &=
        absolute == std::fabs(vector_fp_source[lane]) &&
        negated == -vector_fp_neg_source[lane];
  }
  pass &= Check(native_safe_vector_fp_ok &&
                    A64JitInstructionCount() -
                            safe_vector_fp_instructions_before ==
                        3,
                "JIT executes non-flag vector FP ABS/NEG natively");

  const uintptr_t native_vector_arithmetic_base = base + 0xF30;
  const float native_vector_accumulator[4] = {1.0f, 2.0f, 3.0f, 4.0f};
  const float native_vector_left[4] = {2.0f, 2.0f, 2.0f, 2.0f};
  const float native_vector_right[4] = {0.5f, 0.5f, 0.5f, 0.5f};
  std::memcpy(cpu.context().vector[0], native_vector_accumulator,
              sizeof(native_vector_accumulator));
  std::memcpy(cpu.context().vector[1], native_vector_left,
              sizeof(native_vector_left));
  std::memcpy(cpu.context().vector[2], native_vector_right,
              sizeof(native_vector_right));
  pass &= Check(WriteProgram(&memory, native_vector_arithmetic_base,
                             {
                                 0x4E22D420u,  // fadd v0.4s, v1.4s, v2.4s
                                 0x4E22CC20u,  // fmla v0.4s, v1.4s, v2.4s
                                 0xD65F03C0u,  // ret
                             }),
                "native vector FP arithmetic fixture written");
  const uint64_t vector_arithmetic_boundaries_before =
      A64JitBoundaryCount();
  const uint64_t vector_arithmetic_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_vector_arithmetic =
      cpu.Call(native_vector_arithmetic_base, {});
  SetA64JitEnabled(false);
  bool native_vector_arithmetic_ok = native_vector_arithmetic.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    float value = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    std::memcpy(&value, &bits, sizeof(value));
    native_vector_arithmetic_ok &= value == 3.5f;
  }
  pass &= Check(native_vector_arithmetic_ok &&
                    A64JitBoundaryCount() ==
                        vector_arithmetic_boundaries_before &&
                    A64JitInstructionCount() -
                            vector_arithmetic_instructions_before ==
                        3,
                "JIT executes vector FP FADD/FMLA natively");

  const uintptr_t native_vector_arithmetic_more_base = base + 0xF60;
  std::memcpy(cpu.context().vector[1], native_vector_left,
              sizeof(native_vector_left));
  std::memcpy(cpu.context().vector[2], native_vector_right,
              sizeof(native_vector_right));
  std::memcpy(cpu.context().vector[9], native_vector_accumulator,
              sizeof(native_vector_accumulator));
  std::memcpy(cpu.context().vector[12], native_vector_accumulator,
              sizeof(native_vector_accumulator));
  pass &= Check(WriteProgram(&memory, native_vector_arithmetic_more_base,
                             {
                                 0x4E22D420u,  // fadd v0.4s, v1.4s, v2.4s
                                 0x4EA2D423u,  // fsub v3.4s, v1.4s, v2.4s
                                 0x6E22DC26u,  // fmul v6.4s, v1.4s, v2.4s
                                 0x6EA2D427u,  // fabd v7.4s, v1.4s, v2.4s
                                 0x4E22CC29u,  // fmla v9.4s, v1.4s, v2.4s
                                 0x4EA2CC2Cu,  // fmls v12.4s, v1.4s, v2.4s
                                 0x4E22F432u,  // fmax v18.4s, v1.4s, v2.4s
                                 0x4EA2C433u,  // fminnm v19.4s, v1.4s, v2.4s
                                 0x6E22E434u,  // fcmge v20.4s, v1.4s, v2.4s
                                 0x6EA2E435u,  // fcmgt v21.4s, v1.4s, v2.4s
                                 0xD65F03C0u,
                             }),
                "native vector FP arithmetic matrix fixture written");
  const uint64_t vector_arithmetic_more_boundaries_before =
      A64JitBoundaryCount();
  const uint64_t vector_arithmetic_more_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_vector_arithmetic_more =
      cpu.Call(native_vector_arithmetic_more_base, {});
  SetA64JitEnabled(false);
  bool native_vector_arithmetic_more_ok =
      native_vector_arithmetic_more.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    float add = 0;
    float subtract = 0;
    float multiply = 0;
    float absolute_difference = 0;
    float fma = 0;
    float fms = 0;
    float maximum = 0;
    float minimum_nm = 0;
    uint32_t greater_equal = 0;
    uint32_t greater = 0;
    std::memcpy(&add, cpu.context().vector[0] + lane * 4, 4);
    std::memcpy(&subtract, cpu.context().vector[3] + lane * 4, 4);
    std::memcpy(&multiply, cpu.context().vector[6] + lane * 4, 4);
    std::memcpy(&absolute_difference, cpu.context().vector[7] + lane * 4, 4);
    std::memcpy(&fma, cpu.context().vector[9] + lane * 4, 4);
    std::memcpy(&fms, cpu.context().vector[12] + lane * 4, 4);
    std::memcpy(&maximum, cpu.context().vector[18] + lane * 4, 4);
    std::memcpy(&minimum_nm, cpu.context().vector[19] + lane * 4, 4);
    std::memcpy(&greater_equal, cpu.context().vector[20] + lane * 4, 4);
    std::memcpy(&greater, cpu.context().vector[21] + lane * 4, 4);
    native_vector_arithmetic_more_ok &=
        add == 2.5f && subtract == 1.5f && multiply == 1.0f &&
        absolute_difference == 1.5f &&
        fma == native_vector_accumulator[lane] + 1.0f &&
        fms == native_vector_accumulator[lane] - 1.0f &&
        maximum == 2.0f && minimum_nm == 0.5f &&
        greater_equal == 0xFFFFFFFFu && greater == 0xFFFFFFFFu;
  }
  if (!native_vector_arithmetic_more_ok ||
      A64JitBoundaryCount() != vector_arithmetic_more_boundaries_before ||
      A64JitInstructionCount() -
              vector_arithmetic_more_instructions_before !=
          11) {
    std::cerr << "native vector arithmetic matrix: ok="
              << native_vector_arithmetic_more.ok
              << " boundaries="
              << A64JitBoundaryCount() -
                     vector_arithmetic_more_boundaries_before
              << " instructions="
              << A64JitInstructionCount() -
                     vector_arithmetic_more_instructions_before
              << " error=" << native_vector_arithmetic_more.error << "\n";
  }
  pass &= Check(native_vector_arithmetic_more_ok &&
                    A64JitBoundaryCount() ==
                        vector_arithmetic_more_boundaries_before &&
                    A64JitInstructionCount() -
                            vector_arithmetic_more_instructions_before ==
                        11,
                "JIT executes vector FP arithmetic/compare natively");

  const uintptr_t native_vector_double_base = base + 0xF90;
  const double native_double_left[2] = {2.0, 2.0};
  const double native_double_right[2] = {0.5, 0.5};
  const double native_double_accumulator[2] = {1.0, 2.0};
  std::memcpy(cpu.context().vector[1], native_double_left,
              sizeof(native_double_left));
  std::memcpy(cpu.context().vector[2], native_double_right,
              sizeof(native_double_right));
  std::memcpy(cpu.context().vector[4], native_double_accumulator,
              sizeof(native_double_accumulator));
  pass &= Check(WriteProgram(&memory, native_vector_double_base,
                             {
                                 0x4E62D426u,  // fadd v6.2d, v1.2d, v2.2d
                                 0x6E62DC23u,  // fmul v3.2d, v1.2d, v2.2d
                                 0x4E62CC24u,  // fmla v4.2d, v1.2d, v2.2d
                                 0xD65F03C0u,
                             }),
                "native vector double FP fixture written");
  const uint64_t vector_double_boundaries_before = A64JitBoundaryCount();
  const uint64_t vector_double_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_vector_double = cpu.Call(native_vector_double_base, {});
  SetA64JitEnabled(false);
  bool native_vector_double_ok = native_vector_double.ok;
  for (size_t lane = 0; lane < 2; ++lane) {
    double add = 0;
    double multiply = 0;
    double fma = 0;
    std::memcpy(&add, cpu.context().vector[6] + lane * 8, 8);
    std::memcpy(&multiply, cpu.context().vector[3] + lane * 8, 8);
    std::memcpy(&fma, cpu.context().vector[4] + lane * 8, 8);
    native_vector_double_ok &=
        add == 2.5 && multiply == 1.0 &&
        fma == native_double_accumulator[lane] + 1.0;
  }
  if (!native_vector_double_ok ||
      A64JitBoundaryCount() != vector_double_boundaries_before ||
      A64JitInstructionCount() - vector_double_instructions_before != 4) {
    std::cerr << "native vector double: ok=" << native_vector_double.ok
              << " boundaries="
              << A64JitBoundaryCount() - vector_double_boundaries_before
              << " instructions="
              << A64JitInstructionCount() - vector_double_instructions_before
              << " error=" << native_vector_double.error << "\n";
    for (size_t lane = 0; lane < 2; ++lane) {
      double add = 0;
      double multiply = 0;
      double fma = 0;
      std::memcpy(&add, cpu.context().vector[6] + lane * 8, 8);
      std::memcpy(&multiply, cpu.context().vector[3] + lane * 8, 8);
      std::memcpy(&fma, cpu.context().vector[4] + lane * 8, 8);
      std::cerr << "native vector double lane " << lane << ": add=" << add
                << " multiply=" << multiply << " fma=" << fma << "\n";
    }
  }
  pass &= Check(native_vector_double_ok &&
                    A64JitBoundaryCount() ==
                        vector_double_boundaries_before &&
                    A64JitInstructionCount() -
                            vector_double_instructions_before ==
                        4,
                "JIT executes vector double FP arithmetic natively");

  const uintptr_t native_vector_pairwise_base = base + 0xFD0;
  const float native_pairwise_left[4] = {1.0f, 2.0f, 3.0f, 4.0f};
  const float native_pairwise_right[4] = {5.0f, 6.0f, 7.0f, 8.0f};
  std::memcpy(cpu.context().vector[1], native_pairwise_left,
              sizeof(native_pairwise_left));
  std::memcpy(cpu.context().vector[2], native_pairwise_right,
              sizeof(native_pairwise_right));
  std::memset(cpu.context().vector[3], 0xA8, 16);
  std::memset(cpu.context().vector[4], 0xA8, 16);
  pass &= Check(WriteProgram(&memory, native_vector_pairwise_base,
                             {
                                 0x6E22D420u,  // faddp v0.4s, v1.4s, v2.4s
                                 0x6E30F823u,  // fmaxv s3, v1.4s
                                 0x6EB0F844u,  // fminv s4, v2.4s
                                 0xD65F03C0u,
                             }),
                "native vector FP pairwise/reduction fixture written");
  const uint64_t vector_pairwise_boundaries_before = A64JitBoundaryCount();
  const uint64_t vector_pairwise_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_vector_pairwise =
      cpu.Call(native_vector_pairwise_base, {});
  SetA64JitEnabled(false);
  bool native_vector_pairwise_ok = native_vector_pairwise.ok;
  const float expected_pairwise[4] = {3.0f, 7.0f, 11.0f, 15.0f};
  for (size_t lane = 0; lane < 4; ++lane) {
    float value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    native_vector_pairwise_ok &= value == expected_pairwise[lane];
  }
  float maximum = 0;
  float minimum = 0;
  std::memcpy(&maximum, cpu.context().vector[3], 4);
  std::memcpy(&minimum, cpu.context().vector[4], 4);
  const uint8_t expected_zero_upper[12] = {};
  native_vector_pairwise_ok &=
      maximum == 4.0f && minimum == 5.0f &&
      std::memcmp(cpu.context().vector[3] + 4, expected_zero_upper,
                  sizeof(expected_zero_upper)) == 0 &&
      std::memcmp(cpu.context().vector[4] + 4, expected_zero_upper,
                  sizeof(expected_zero_upper)) == 0;
  if (!native_vector_pairwise_ok ||
      A64JitBoundaryCount() != vector_pairwise_boundaries_before ||
      A64JitInstructionCount() - vector_pairwise_instructions_before != 4) {
    std::cerr << "native vector pairwise: ok=" << native_vector_pairwise.ok
              << " values=" << native_vector_pairwise_ok
              << " boundaries="
              << A64JitBoundaryCount() - vector_pairwise_boundaries_before
              << " instructions="
              << A64JitInstructionCount() - vector_pairwise_instructions_before
              << " max=" << maximum << " min=" << minimum
              << " error=" << native_vector_pairwise.error << "\n";
  }
  pass &= Check(native_vector_pairwise_ok &&
                    A64JitBoundaryCount() ==
                        vector_pairwise_boundaries_before &&
                    A64JitInstructionCount() -
                            vector_pairwise_instructions_before ==
                        4,
                "JIT executes vector FP pairwise/reduction natively");

  const uintptr_t native_vector_trap_base = base + 0xFC0;
  const float vector_trap_left[4] = {
      2.0f, 2.0f, 2.0f, 2.0f};
  const float vector_trap_right[4] = {
      0.5f, 0.5f, 0.5f, 0.5f};
  std::memcpy(cpu.context().vector[1], vector_trap_left,
              sizeof(vector_trap_left));
  std::memcpy(cpu.context().vector[2], vector_trap_right,
              sizeof(vector_trap_right));
  pass &= Check(WriteProgram(&memory, native_vector_trap_base,
                             {
                                 0x4E22D420u,  // fadd v0.4s, v1.4s, v2.4s
                                 0xD65F03C0u,  // ret
                             }),
                "native vector FP trap fixture written");
  cpu.context().fpcr = 0;
  cpu.context().fpsr = 0;
  SetA64JitEnabled(true);
  A64CallResult native_vector_no_trap =
      cpu.Call(native_vector_trap_base, {});
  SetA64JitEnabled(false);
  pass &= Check(native_vector_no_trap.ok,
                "native vector FP trap fixture primes the code cache");

  const float trap_left[4] = {
      std::numeric_limits<float>::infinity(), 2.0f, 2.0f, 2.0f};
  const float trap_right[4] = {
      -std::numeric_limits<float>::infinity(), 0.5f, 0.5f, 0.5f};
  uint8_t trap_untouched_vector[16];
  std::memset(trap_untouched_vector, 0x5A, sizeof(trap_untouched_vector));
  std::memcpy(cpu.context().vector[0], trap_untouched_vector,
              sizeof(trap_untouched_vector));
  std::memcpy(cpu.context().vector[1], trap_left, sizeof(trap_left));
  std::memcpy(cpu.context().vector[2], trap_right, sizeof(trap_right));
  cpu.context().fpcr = 0x100u;
  cpu.context().fpsr = 0;
  const uint64_t vector_trap_boundaries_before = A64JitBoundaryCount();
  const uint64_t vector_trap_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_vector_trap =
      cpu.Call(native_vector_trap_base, {});
  SetA64JitEnabled(false);
  const bool native_vector_trap_ok =
      !native_vector_trap.ok &&
      cpu.LastFault() == A64FaultKind::kFpe &&
      (cpu.context().fpsr & 0x1u) != 0 &&
      (A64JitBoundaryCount() - vector_trap_boundaries_before) >= 1 &&
      A64JitInstructionCount() == vector_trap_instructions_before &&
      std::memcmp(cpu.context().vector[0], trap_untouched_vector,
                  sizeof(trap_untouched_vector)) == 0;
  cpu.context().fpcr = 0;
  if (!native_vector_trap_ok) {
    std::cerr << "native vector trap: ok=" << native_vector_trap.ok
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " fpsr=0x" << std::hex << cpu.context().fpsr
              << " boundaries="
              << A64JitBoundaryCount() - vector_trap_boundaries_before
              << " instructions="
              << A64JitInstructionCount() - vector_trap_instructions_before
              << " error=" << native_vector_trap.error << std::dec << "\n";
  }
  pass &= Check(native_vector_trap_ok,
                "JIT leaves trapping vector FP to the shared interpreter");

  const uintptr_t advanced_neon_base = base + 0xF40;
  const uint8_t neon_left[16] = {
      5, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8};
  const uint8_t neon_right[16] = {
      3, 0, 0, 0, 0, 0, 0, 0, 8, 7, 6, 5, 4, 3, 2, 1};
  std::memcpy(cpu.context().vector[1], neon_left, sizeof(neon_left));
  std::memcpy(cpu.context().vector[2], neon_right, sizeof(neon_right));
  pass &= Check(WriteProgram(&memory, advanced_neon_base,
                             {
                                 0x4E228C20u,  // cmtst v0.16b,v1.16b,v2.16b
                                 0xD65F03C0u,
                             }),
                "native NEON comparison fixture written");
  const uint64_t neon_boundaries_before = A64JitBoundaryCount();
  const uint64_t neon_fallbacks_before = A64JitFallbackCount();
  const uint64_t neon_comparison_instructions_before =
      A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult advanced_neon = cpu.Call(advanced_neon_base, {});
  SetA64JitEnabled(false);
  bool advanced_neon_ok = advanced_neon.ok;
  for (size_t lane = 0; lane < 16; ++lane) {
    const uint8_t expected =
        (neon_left[lane] & neon_right[lane]) != 0 ? 0xFF : 0;
    advanced_neon_ok &= cpu.context().vector[0][lane] == expected;
  }
  const bool advanced_neon_boundary_ok =
      advanced_neon_ok &&
      A64JitBoundaryCount() == neon_boundaries_before &&
      A64JitFallbackCount() == neon_fallbacks_before &&
      A64JitInstructionCount() - neon_comparison_instructions_before == 2;
  if (!advanced_neon_boundary_ok) {
    std::cerr << "advanced NEON boundary: ok=" << advanced_neon.ok
              << " value=" << advanced_neon.value
              << " boundary_delta="
              << A64JitBoundaryCount() - neon_boundaries_before
              << " fallback_delta="
              << A64JitFallbackCount() - neon_fallbacks_before
              << " error=" << advanced_neon.error << "\n";
    std::cerr << "  v0=";
    for (uint8_t value : cpu.context().vector[0]) {
      std::cerr << std::hex << static_cast<unsigned>(value) << " ";
    }
    std::cerr << std::dec << "\n";
  }
  pass &= Check(advanced_neon_boundary_ok,
                "JIT executes integer NEON comparisons natively");

  const uintptr_t crypto_base = base + 0xF60;
  const uint8_t aes_state[16] = {
      0x03, 0x14, 0x25, 0x36, 0x47, 0x58, 0x69, 0x7A,
      0x8B, 0x9C, 0xAD, 0xBE, 0xCF, 0xE0, 0xF1, 0x02,
  };
  const uint8_t aes_key[16] = {
      0x07, 0x24, 0x41, 0x5E, 0x7B, 0x98, 0xB5, 0xD2,
      0xEF, 0x0C, 0x29, 0x46, 0x63, 0x80, 0x9D, 0xBA,
  };
  const uint8_t aes_expected[16] = {
      0xF2, 0xBA, 0x5F, 0x6C, 0xEB, 0x60, 0x50, 0x45,
      0x43, 0xD0, 0x43, 0xC2, 0x91, 0x04, 0x86, 0x41,
  };
  std::memcpy(cpu.context().vector[0], aes_state, sizeof(aes_state));
  std::memcpy(cpu.context().vector[1], aes_key, sizeof(aes_key));
  pass &= Check(WriteProgram(&memory, crypto_base,
                             {
                                 0x4E284820u,  // aese v0.16b,v1.16b
                                 0xD65F03C0u,
                             }),
                "ARMv8 crypto JIT fixture written");
  const uint64_t crypto_boundaries_before = A64JitBoundaryCount();
  const uint64_t crypto_fallbacks_before = A64JitFallbackCount();
  const uint64_t crypto_instructions_before = A64JitInstructionCount();
  const bool aes_jit_supported =
      (A64JitHostCryptoFeatures() & kA64JitCryptoAes) != 0;
  SetA64JitEnabled(true);
  A64CallResult crypto = cpu.Call(crypto_base, {});
  SetA64JitEnabled(false);
  bool crypto_ok =
      crypto.ok &&
      std::memcmp(cpu.context().vector[0], aes_expected,
                  sizeof(aes_expected)) == 0 &&
      A64JitFallbackCount() == crypto_fallbacks_before;
  if (aes_jit_supported) {
    crypto_ok = crypto_ok &&
                A64JitBoundaryCount() == crypto_boundaries_before &&
                A64JitInstructionCount() - crypto_instructions_before == 2;
  } else {
    crypto_ok = crypto_ok &&
                A64JitBoundaryCount() > crypto_boundaries_before &&
                A64JitInstructionCount() == crypto_instructions_before;
  }
  if (!crypto_ok) {
    std::cerr << "crypto JIT: supported=" << aes_jit_supported
              << " boundary_delta="
              << A64JitBoundaryCount() - crypto_boundaries_before
              << " instruction_delta="
              << A64JitInstructionCount() - crypto_instructions_before
              << " error=" << crypto.error << "\n";
  }
  pass &= Check(crypto_ok,
                aes_jit_supported
                    ? "JIT executes ARMv8 AES natively when host supports it"
                    : "JIT falls back for ARMv8 AES when host lacks it");

  void *crypto_code = memory.Reserve(0x1000, PROT_READ | PROT_WRITE,
                                     "test-crypto-code", &error);
  if (crypto_code == nullptr) {
    std::cerr << "FAIL: reserve crypto code: " << error << "\n";
    return 1;
  }
  struct CryptoJitCase {
    const char *label;
    uint32_t encoding;
    uint32_t feature;
  };
  const CryptoJitCase crypto_jit_cases[] = {
      {"PMULL", 0x0E22E020u, kA64JitCryptoPmull},
      {"SHA1", 0x5E020020u, kA64JitCryptoSha1},
      {"SHA256", 0x5E004023u, kA64JitCryptoSha2},
      {"SHA512", 0xCE628020u, kA64JitCryptoSha512},
      {"SHA3", 0xCE020C27u, kA64JitCryptoSha3},
  };
  const uint32_t host_crypto_features = A64JitHostCryptoFeatures();
  for (size_t index = 0;
       index < sizeof(crypto_jit_cases) / sizeof(crypto_jit_cases[0]);
       ++index) {
    const CryptoJitCase &test_case = crypto_jit_cases[index];
    const uintptr_t address = reinterpret_cast<uintptr_t>(crypto_code) +
                              index * 0x20;
    pass &= Check(WriteProgram(&memory, address,
                               {
                                   test_case.encoding,
                                   0xD65F03C0u,
                               }),
                  std::string("crypto JIT fixture written: ") +
                      test_case.label);
    const bool supported =
        (host_crypto_features & test_case.feature) != 0;
    const uint64_t boundaries_before = A64JitBoundaryCount();
    const uint64_t fallbacks_before = A64JitFallbackCount();
    const uint64_t instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult crypto_case = cpu.Call(address, {});
    SetA64JitEnabled(false);
    const uint64_t boundary_delta =
        A64JitBoundaryCount() - boundaries_before;
    const uint64_t fallback_delta =
        A64JitFallbackCount() - fallbacks_before;
    const uint64_t instruction_delta =
        A64JitInstructionCount() - instructions_before;
    const bool native_ok = boundary_delta == 0 && fallback_delta == 0 &&
                           instruction_delta == 2;
    const bool fallback_ok = boundary_delta > 0 && fallback_delta == 0;
    const bool case_ok =
        crypto_case.ok && (supported ? native_ok : fallback_ok);
    if (!case_ok) {
      std::cerr << "crypto JIT case: " << test_case.label
                << " supported=" << supported
                << " boundary_delta=" << boundary_delta
                << " fallback_delta=" << fallback_delta
                << " instruction_delta=" << instruction_delta
                << " error=" << crypto_case.error << "\n";
    }
    pass &= Check(case_ok,
                  std::string("JIT crypto ") + test_case.label +
                      (supported ? " executes natively"
                                 : " falls back when host lacks support"));
  }

  const uintptr_t native_nzcv_base = base + 0x480;
  pass &= Check(WriteProgram(&memory, native_nzcv_base,
                             {
                                 0xD51B4200u,  // msr nzcv, x0
                                 0xD53B4200u,  // mrs x0, nzcv
                                 0xD65F03C0u,  // ret
                             }),
                "native NZCV round-trip fixture written");
  const uint64_t nzcv_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_nzcv = cpu.Call(native_nzcv_base, {0xA0000000u});
  SetA64JitEnabled(false);
  pass &= Check(native_nzcv.ok && native_nzcv.value == 0xA0000000ULL &&
                    cpu.context().nzcv == 0xAu &&
                    A64JitInstructionCount() - nzcv_instructions_before == 3,
                "JIT preserves PSTATE NZCV bit placement across context state");

  const uintptr_t native_fpcr_base = base + 0x4C0;
  pass &= Check(WriteProgram(&memory, native_fpcr_base,
                             {
                                 0xD51B4400u,  // msr fpcr, x0
                                 0xD53B4400u,  // mrs x0, fpcr
                                 0xD65F03C0u,  // ret
                             }),
                "native FPCR round-trip fixture written");
  const uint64_t fpcr_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_fpcr = cpu.Call(native_fpcr_base, {0x00C00900u});
  SetA64JitEnabled(false);
  pass &= Check(native_fpcr.ok && native_fpcr.value == 0x00C00900ULL &&
                    cpu.context().fpcr == 0x00C00900u &&
                    A64JitInstructionCount() - fpcr_instructions_before == 2,
                "JIT routes FPCR writes through the shared system boundary");

  const uintptr_t native_tpidr_base = base + 0x500;
  pass &= Check(WriteProgram(&memory, native_tpidr_base,
                             {
                                 0xD51BD040u,  // msr tpidr_el0, x0
                                 0xD53BD040u,  // mrs x0, tpidr_el0
                                 0xD65F03C0u,  // ret
                             }),
                "native TPIDR_EL0 round-trip fixture written");
  SetA64JitEnabled(true);
  const A64CallResult tpidr_prime =
      cpu.Call(native_tpidr_base, {0x1122334455667788ULL});
  const uint64_t tpidr_steady_instructions_before = A64JitInstructionCount();
  A64CallResult native_tpidr =
      cpu.Call(native_tpidr_base, {0x1122334455667788ULL});
  uint64_t host_tpidr_after = 0;
  asm volatile("mrs %0, tpidr_el0" : "=r"(host_tpidr_after));
  SetA64JitEnabled(false);
  const bool tpidr_ok =
      tpidr_prime.ok && tpidr_prime.value == 0x1122334455667788ULL &&
      native_tpidr.ok && native_tpidr.value == 0x1122334455667788ULL &&
      host_tpidr_after != 0x1122334455667788ULL &&
      A64JitInstructionCount() - tpidr_steady_instructions_before == 3;
  if (!tpidr_ok) {
    std::cerr << "TPIDR prime_ok=" << tpidr_prime.ok
              << " prime_value=0x" << std::hex << tpidr_prime.value
              << " ok=" << native_tpidr.ok
              << " value=0x" << std::hex << native_tpidr.value
              << " host_after=0x" << host_tpidr_after
              << " instructions=" << std::dec
              << (A64JitInstructionCount() - tpidr_steady_instructions_before)
              << " error=" << native_tpidr.error << "\n";
  }
  pass &= Check(tpidr_ok,
                "JIT round-trips Guest TPIDR_EL0 without touching host TLS");

  const uintptr_t native_fault_base = base + 0x540;
  pass &= Check(WriteProgram(&memory, native_fault_base,
                             {
                                 0xD2A24689u,  // movz x9, #0x1234, lsl #16
                                 0xF28A0009u,  // movk x9, #0x5000
                                 0xB9400120u,  // ldr w0, [x9]
                                 0x52800120u,  // mov w0, #9
                                 0xD65F03C0u,  // ret
                             }),
                "native fault-recovery fixture written");
  A64FaultKind jit_fault_kind = A64FaultKind::kNone;
  uint64_t jit_fault_address = 0;
  uint64_t jit_fault_pc = 0;
  cpu.SetFaultHandler(
      [&](A64FaultKind kind, A64Cpu& fault_cpu, std::string*) {
        jit_fault_kind = kind;
        jit_fault_address = fault_cpu.FaultAddress();
        jit_fault_pc = fault_cpu.context().pc;
        fault_cpu.context().pc += 4;
        return true;
      });
  SetA64JitEnabled(true);
  A64CallResult native_fault = cpu.Call(native_fault_base, {});
  SetA64JitEnabled(false);
  cpu.SetFaultHandler({});
  pass &= Check(native_fault.ok && native_fault.value == 9 &&
                    jit_fault_kind == A64FaultKind::kSegv &&
                    jit_fault_address == 0x12345000 &&
                    jit_fault_pc == native_fault_base + 8,
                "JIT faults preserve Guest PC/address and recover through the handler");

  const uintptr_t native_cancel_base = base + 0xD00;
  pass &= Check(WriteProgram(&memory, native_cancel_base,
                             {
                                 0x52800000u,  // mov w0, #0
                                 0x11000400u,  // add w0, w0, #1
                                 0x17FFFFFEu,  // b -8
                             }),
                "native cancellation-loop fixture written");
  int cancellation_polls = 0;
  g_cancel_polls = &cancellation_polls;
  cpu.SetCancellationCheck(&CancelPollThunk);
  SetA64JitEnabled(true);
  A64CallResult native_cancel =
      cpu.Call(native_cancel_base, {}, 100000);
  SetA64JitEnabled(false);
  cpu.SetCancellationCheck(nullptr);
  pass &= Check(native_cancel.termination == A64CallTermination::kCancelled &&
                    native_cancel.steps < 20 && cancellation_polls >= 3,
                "JIT polls cancellation at native block safepoints");

  const uintptr_t parallel_fault_base = base + 0xE00;
  pass &= Check(WriteProgram(&memory, parallel_fault_base,
                             {
                                 0xD2A24689u,  // movz x9, #0x1234, lsl #16
                                 0xF28A0009u,  // movk x9, #0x5000
                                 0xB9400120u,  // ldr w0, [x9]
                                 0x52800120u,  // mov w0, #9
                                 0xD65F03C0u,  // ret
                             }),
                "parallel JIT fault fixture written");
  constexpr int kJitFaultThreads = 4;
  std::array<void*, kJitFaultThreads> parallel_stacks{};
  for (void*& parallel_stack : parallel_stacks) {
    parallel_stack =
        memory.Reserve(0x10000, PROT_READ | PROT_WRITE,
                       "jit-parallel-stack", &error);
    if (parallel_stack == nullptr) break;
  }
  const bool parallel_stacks_ready =
      std::all_of(parallel_stacks.begin(), parallel_stacks.end(),
                  [](void* value) { return value != nullptr; });
  pass &= Check(parallel_stacks_ready, "parallel JIT stacks reserved");
  std::atomic<int> parallel_faults{0};
  std::atomic<int> parallel_successes{0};
  SetA64JitEnabled(true);
  std::vector<std::thread> workers;
  workers.reserve(kJitFaultThreads);
  for (int index = 0; index < kJitFaultThreads; ++index) {
    workers.emplace_back([&, index] {
      A64ThreadContext worker_context;
      A64Cpu worker_cpu(
          memory, worker_context,
          [](uint64_t, A64Cpu&, std::string*) { return true; });
      std::string worker_error;
      if (!worker_cpu.SetStack(
              reinterpret_cast<uintptr_t>(parallel_stacks[index]), 0x10000,
              &worker_error)) {
        return;
      }
      bool handled = false;
      worker_cpu.SetFaultHandler(
          [&](A64FaultKind kind, A64Cpu& fault_cpu, std::string*) {
            handled = kind == A64FaultKind::kSegv &&
                      fault_cpu.FaultAddress() == 0x12345000 &&
                      fault_cpu.context().pc == parallel_fault_base + 8;
            fault_cpu.context().pc += 4;
            return true;
          });
      A64CallResult result = worker_cpu.Call(parallel_fault_base, {});
      if (handled && result.ok && result.value == 9) {
        parallel_successes.fetch_add(1, std::memory_order_relaxed);
      }
      parallel_faults.fetch_add(1, std::memory_order_relaxed);
    });
  }
  for (std::thread& worker : workers) worker.join();
  SetA64JitEnabled(false);
  pass &= Check(parallel_stacks_ready &&
                    parallel_faults.load(std::memory_order_relaxed) ==
                        kJitFaultThreads &&
                    parallel_successes.load(std::memory_order_relaxed) ==
                        kJitFaultThreads,
                "parallel JIT faults preserve thread-local Guest contexts");

  void* readonly_memory = memory.Reserve(
      0x1000, PROT_READ, "jit-readonly-fault", &error);
  pass &= Check(readonly_memory != nullptr, "JIT read-only mapping created");
  const uintptr_t native_write_fault_base = base + 0x580;
  pass &= Check(WriteProgram(&memory, native_write_fault_base,
                             {
                                 0xB9000001u,  // str w1, [x0]
                                 0x52800160u,  // mov w0, #11
                                 0xD65F03C0u,  // ret
                             }),
                "native write-fault fixture written");
  jit_fault_kind = A64FaultKind::kNone;
  jit_fault_address = 0;
  jit_fault_pc = 0;
  cpu.SetFaultHandler(
      [&](A64FaultKind kind, A64Cpu& fault_cpu, std::string*) {
        jit_fault_kind = kind;
        jit_fault_address = fault_cpu.FaultAddress();
        jit_fault_pc = fault_cpu.context().pc;
        fault_cpu.context().pc += 4;
        return true;
      });
  SetA64JitEnabled(true);
  A64CallResult native_write_fault = cpu.Call(
      native_write_fault_base,
      {reinterpret_cast<uintptr_t>(readonly_memory), 7});
  SetA64JitEnabled(false);
  cpu.SetFaultHandler({});
  if (!native_write_fault.ok || native_write_fault.value != 11 ||
      jit_fault_kind != A64FaultKind::kSegv ||
      jit_fault_address != reinterpret_cast<uintptr_t>(readonly_memory) ||
      jit_fault_pc != native_write_fault_base) {
    std::cerr << "JIT write fault: ok=" << native_write_fault.ok
              << " value=" << native_write_fault.value
              << " kind=" << static_cast<int>(jit_fault_kind)
              << " address=0x" << std::hex << jit_fault_address
              << " pc=0x" << jit_fault_pc << std::dec
              << " expected_pc=0x" << native_write_fault_base
              << " error=" << native_write_fault.error << "\n";
  }
  pass &= Check(native_write_fault.ok && native_write_fault.value == 11 &&
                    jit_fault_kind == A64FaultKind::kSegv &&
                    jit_fault_address ==
                        reinterpret_cast<uintptr_t>(readonly_memory) &&
                    jit_fault_pc == native_write_fault_base,
                "JIT write faults use Guest SEGV_ACCERR address and PC");

  const uint32_t x28_gpr_instructions[] = {
      0x9100049Cu, 0x91000783u, 0x8B05009Cu, 0x8B050383u, 0x8B1C0083u,
      0x9A05009Cu, 0xFA440380u, 0xFA5C0060u, 0x9A85009Cu, 0x9A850383u,
      0x9A9C0083u, 0x9B05189Cu, 0x9B051B83u, 0x9B1C1883u, 0x9B057083u,
      0x9B25189Cu, 0x9B257083u, 0x9B457C9Cu, 0x9B457F83u, 0x9B5C7C83u,
      0x9AC50C9Cu, 0x9AC50F83u, 0x9ADC0C83u, 0x9AC5209Cu, 0x9AC52383u,
      0x9ADC2083u, 0x93C50C9Cu, 0x93C50F83u, 0x93DC0C83u, 0xAA05009Cu,
      0xAA050383u, 0xAA1C0083u, 0x92401C9Cu, 0x92401F83u, 0xD280003Cu,
      0xB37F1C9Cu, 0xB37F1F83u, 0xDAC0109Cu, 0xDAC01383u, 0x93407C9Cu,
      0x93407F83u, 0x9AC54C9Cu, 0x9AC54F83u, 0x9ADC4C83u, 0xA94010BCu,
      0xA94070A3u, 0xA9401383u, 0xF940009Cu, 0xF9400383u, 0xF840109Cu,
      0xF8401383u, 0xF865689Cu, 0xF8656B83u, 0xF87C6883u, 0x4C407B80u};
  bool x28_gpr_classification_ok = true;
  for (uint32_t instruction : x28_gpr_instructions) {
    if (cpu.IsNativeCompilableInstruction(instruction)) {
      std::cerr << "unexpectedly compilable x28 GPR instruction: 0x"
                << std::hex << instruction << std::dec << "\n";
      x28_gpr_classification_ok = false;
    }
  }
  pass &= Check(x28_gpr_classification_ok,
                "JIT rejects Guest x28 GPR operands");

  const uint32_t x28_non_gpr_instructions[] = {
      0xAD4010BCu, 0x3DC0009Cu, 0x3CC1009Cu, 0x3CE5689Cu,
      0x4C40789Cu, 0x91007083u, 0x331C1C20u, 0xD503201Fu};
  bool x28_non_gpr_classification_ok = true;
  for (uint32_t instruction : x28_non_gpr_instructions) {
    if (!cpu.IsNativeCompilableInstruction(instruction)) {
      std::cerr << "unexpectedly rejected non-GPR x28 field: 0x"
                << std::hex << instruction << std::dec << "\n";
      x28_non_gpr_classification_ok = false;
    }
  }
  pass &= Check(x28_non_gpr_classification_ok,
                "JIT ignores non-GPR fields whose raw bits equal 28");

  void *jit_extra_code = memory.Reserve(
      0x2000, PROT_READ | PROT_WRITE, "jit-extra-code", &error);
  void *jit_extra_data = memory.Reserve(
      0x4000, PROT_READ | PROT_WRITE, "jit-extra-data", &error);
  pass &= Check(jit_extra_code != nullptr && jit_extra_data != nullptr,
                "JIT extra code/data pages reserved");
  if (jit_extra_code != nullptr && jit_extra_data != nullptr) {
    const uintptr_t extra_code =
        reinterpret_cast<uintptr_t>(jit_extra_code);
    const uintptr_t extra_data =
        reinterpret_cast<uintptr_t>(jit_extra_data);
    uint8_t simd_data[64] = {};
    for (size_t index = 0; index < sizeof(simd_data); ++index) {
      simd_data[index] = static_cast<uint8_t>(index * 3 + 1);
    }
    memory.Write(extra_data, simd_data, sizeof(simd_data));

    pass &= Check(WriteProgram(&memory, extra_code,
                               {
                                   0x3DC00000u,  // ldr q0, [x0]
                                   0x3D800400u,  // str q0, [x0, #16]
                                   0xD65F03C0u,
                               }),
                  "native SIMD load/store fixture written");
    const uint64_t simd_load_boundaries_before = A64JitBoundaryCount();
    const uint64_t simd_load_instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_simd_load =
        cpu.Call(extra_code, {extra_data});
    SetA64JitEnabled(false);
    bool native_simd_load_ok = native_simd_load.ok;
    for (size_t index = 0; index < 16; ++index) {
      uint8_t stored = 0;
      memory.ReadU8(extra_data + 16 + index, &stored);
      native_simd_load_ok &=
          cpu.context().vector[0][index] == simd_data[index] &&
          stored == simd_data[index];
    }
    pass &= Check(native_simd_load_ok &&
                      A64JitBoundaryCount() ==
                          simd_load_boundaries_before &&
                      A64JitInstructionCount() -
                              simd_load_instructions_before ==
                          3,
                  "JIT executes SIMD LDR/STR natively");

    uint8_t pair_left[16];
    uint8_t pair_right[16];
    for (size_t index = 0; index < 16; ++index) {
      pair_left[index] = static_cast<uint8_t>(0x20 + index);
      pair_right[index] = static_cast<uint8_t>(0x80 + index);
    }
    std::memcpy(cpu.context().vector[0], pair_left, 16);
    std::memcpy(cpu.context().vector[1], pair_right, 16);
    std::memset(cpu.context().vector[2], 0, 16);
    std::memset(cpu.context().vector[3], 0, 16);
    pass &= Check(WriteProgram(&memory, extra_code + 0x40,
                               {
                                   0xAD000400u,  // stp q0, q1, [x0]
                                   0xAD400C02u,  // ldp q2, q3, [x0]
                                   0xD65F03C0u,
                               }),
                  "native SIMD pair load/store fixture written");
    const uint64_t simd_pair_boundaries_before = A64JitBoundaryCount();
    const uint64_t simd_pair_instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_simd_pair =
        cpu.Call(extra_code + 0x40, {extra_data + 0x100});
    SetA64JitEnabled(false);
    bool native_simd_pair_ok = native_simd_pair.ok;
    for (size_t index = 0; index < 16; ++index) {
      uint8_t stored_left = 0;
      uint8_t stored_right = 0;
      memory.ReadU8(extra_data + 0x100 + index, &stored_left);
      memory.ReadU8(extra_data + 0x110 + index, &stored_right);
      native_simd_pair_ok &=
          stored_left == pair_left[index] &&
          stored_right == pair_right[index] &&
          cpu.context().vector[2][index] == pair_left[index] &&
          cpu.context().vector[3][index] == pair_right[index];
    }
    pass &= Check(native_simd_pair_ok &&
                      A64JitBoundaryCount() ==
                          simd_pair_boundaries_before &&
                      A64JitInstructionCount() -
                              simd_pair_instructions_before ==
                          3,
                  "JIT executes SIMD LDP/STP natively");

    uint8_t table[32];
    for (size_t index = 0; index < sizeof(table); ++index) {
      table[index] = static_cast<uint8_t>(0x40 + index);
    }
    uint8_t table_indices[16];
    for (size_t index = 0; index < sizeof(table_indices); ++index) {
      table_indices[index] = static_cast<uint8_t>(index * 2);
    }
    std::memcpy(cpu.context().vector[12], table, 16);
    std::memcpy(cpu.context().vector[13], table + 16, 16);
    std::memcpy(cpu.context().vector[14], table_indices, 16);
    uint8_t tbx_table[16];
    for (size_t index = 0; index < sizeof(tbx_table); ++index) {
      tbx_table[index] = static_cast<uint8_t>(0x71 + index);
    }
    std::memcpy(cpu.context().vector[16], tbx_table, 16);
    std::memset(cpu.context().vector[17], 0, 16);
    uint32_t uzp_left[4] = {10, 11, 12, 13};
    uint32_t uzp_right[4] = {20, 21, 22, 23};
    std::memcpy(cpu.context().vector[1], uzp_left, sizeof(uzp_left));
    std::memcpy(cpu.context().vector[2], uzp_right, sizeof(uzp_right));
    uint16_t narrow_source[8] = {0x1122, 0x3344, 0x5566, 0x7788,
                                 0x99AA, 0xBBCC, 0xDDEE, 0xFF00};
    std::memcpy(cpu.context().vector[4], narrow_source,
                sizeof(narrow_source));
    int32_t compare_left[4] = {1, 0, -1, 2};
    std::memcpy(cpu.context().vector[6], compare_left,
                sizeof(compare_left));
    int32_t compare_right[4] = {0, 1, 0, 2};
    std::memcpy(cpu.context().vector[8], compare_right,
                sizeof(compare_right));
    uint8_t reduction_source[16] = {1, 2, 3, 4, 5, 6, 7, 8,
                                    9, 10, 11, 12, 13, 14, 15, 16};
    std::memcpy(cpu.context().vector[10], reduction_source,
                sizeof(reduction_source));
    pass &= Check(WriteProgram(&memory, extra_code + 0x80,
                               {
                                   0x4E0E218Bu,  // tbl v11.16b, {v12,v13}, v14
                                   0x4E11120Fu,  // tbx v15.16b, {v16}, v17
                                   0x4E821820u,  // uzp1 v0.4s, v1.4s, v2.4s
                                   0x0E212883u,  // xtn v3.8b, v4.8h
                                   0x4EA0A8C5u,  // cmlt v5.4s, v6.4s, #0
                                   0x4EA09907u,  // cmeq v7.4s, v8.4s, #0
                                   0x2E303949u,  // uaddlv h9, v10.8b
                                   0xD65F03C0u,
                               }),
                  "native extended integer NEON fixture written");
    const uint64_t extended_neon_boundaries_before = A64JitBoundaryCount();
    const uint64_t extended_neon_instructions_before =
        A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_extended_neon =
        cpu.Call(extra_code + 0x80, {});
    SetA64JitEnabled(false);
    bool native_extended_neon_ok = native_extended_neon.ok;
    for (size_t index = 0; index < 16; ++index) {
      native_extended_neon_ok &=
          cpu.context().vector[11][index] ==
              table[table_indices[index]] &&
          cpu.context().vector[15][index] == tbx_table[0];
    }
    uint32_t uzp_result[4] = {};
    std::memcpy(uzp_result, cpu.context().vector[0], sizeof(uzp_result));
    const uint32_t expected_uzp[4] = {10, 12, 20, 22};
    native_extended_neon_ok &=
        std::equal(std::begin(uzp_result), std::end(uzp_result),
                   std::begin(expected_uzp));
    for (size_t index = 0; index < 8; ++index) {
      native_extended_neon_ok &=
          cpu.context().vector[3][index] ==
          static_cast<uint8_t>(narrow_source[index]);
    }
    uint32_t less_than_zero[4] = {};
    uint32_t equal_zero[4] = {};
    std::memcpy(less_than_zero, cpu.context().vector[5],
                sizeof(less_than_zero));
    std::memcpy(equal_zero, cpu.context().vector[7], sizeof(equal_zero));
    const uint32_t expected_less[4] = {0, 0, 0xFFFFFFFFu, 0};
    const uint32_t expected_equal[4] = {0xFFFFFFFFu, 0, 0xFFFFFFFFu, 0};
    native_extended_neon_ok &=
        std::equal(std::begin(less_than_zero), std::end(less_than_zero),
                   std::begin(expected_less)) &&
        std::equal(std::begin(equal_zero), std::end(equal_zero),
                   std::begin(expected_equal));
    uint16_t sum = 0;
    std::memcpy(&sum, cpu.context().vector[9], sizeof(sum));
    native_extended_neon_ok &= sum == 36;
    pass &= Check(native_extended_neon_ok &&
                      A64JitBoundaryCount() ==
                          extended_neon_boundaries_before &&
                      A64JitInstructionCount() -
                              extended_neon_instructions_before ==
                          8,
                  "JIT executes extended integer NEON natively");

    pass &= Check(WriteProgram(&memory, extra_code + 0xC0,
                               {
                                   0x331F1C20u,  // bfi w0, w1, #1, #8
                                   0x13841462u,  // extr w2, w3, w4, #5
                                   0x9AC42065u,  // lsl x5, x3, x4
                                   0x1AC32C86u,  // ror w6, w4, w3
                                   0xD65F03C0u,
                               }),
                  "native bitfield/shift/extract fixture written");
    const uint64_t shift_boundaries_before = A64JitBoundaryCount();
    const uint64_t shift_instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_shift =
        cpu.Call(extra_code + 0xC0, {0, 0xA5, 0, 8, 2});
    SetA64JitEnabled(false);
    const bool native_shift_ok =
        native_shift.ok && cpu.context().x[0] == 0x14A &&
        cpu.context().x[2] == 0x40000000u && cpu.context().x[5] == 32 &&
        cpu.context().x[6] == 0x02000000u &&
        A64JitBoundaryCount() == shift_boundaries_before &&
        A64JitInstructionCount() - shift_instructions_before == 5;
    if (!native_shift_ok) {
      std::cerr << "native shift: ok=" << native_shift.ok
                << " x0=0x" << std::hex << cpu.context().x[0]
                << " x2=0x" << cpu.context().x[2]
                << " x5=0x" << cpu.context().x[5]
                << " x6=0x" << cpu.context().x[6]
                << " boundaries=" << std::dec
                << A64JitBoundaryCount() - shift_boundaries_before
                << " instructions="
                << A64JitInstructionCount() - shift_instructions_before
                << " error=" << native_shift.error << "\n";
    }
    pass &= Check(native_shift_ok,
                  "JIT executes BFM/EXTR/register shifts natively");

    const uint32_t structure_words[8] = {
        0x11223344u, 0x55667788u, 0x99AABBCCu, 0xDDEEFF00u,
        0x0F1E2D3Cu, 0x4B5A6978u, 0x8796A5B4u, 0xC3D2E1F0u};
    memory.Write(extra_data + 0x200, structure_words,
                 sizeof(structure_words));
    pass &= Check(WriteProgram(&memory, extra_code + 0x100,
                               {
                                   0x4C407800u,  // ld1 {v0.4s}, [x0]
                                   0x4C40A801u,  // ld1 {v1.4s, v2.4s}, [x0]
                                   0x4C408803u,  // ld2 {v3.4s, v4.4s}, [x0]
                                   0x4C007800u,  // st1 {v0.4s}, [x0]
                                   0xD65F03C0u,
                               }),
                  "native SIMD structure load/store fixture written");
    const uint64_t structure_boundaries_before = A64JitBoundaryCount();
    const uint64_t structure_instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_structure =
        cpu.Call(extra_code + 0x100, {extra_data + 0x200});
    SetA64JitEnabled(false);
    bool native_structure_ok = native_structure.ok;
    const uint32_t expected_first[4] = {
        structure_words[0], structure_words[1], structure_words[2],
        structure_words[3]};
    const uint32_t expected_second[4] = {
        structure_words[4], structure_words[5], structure_words[6],
        structure_words[7]};
    const uint32_t expected_even[4] = {
        structure_words[0], structure_words[2], structure_words[4],
        structure_words[6]};
    const uint32_t expected_odd[4] = {
        structure_words[1], structure_words[3], structure_words[5],
        structure_words[7]};
    uint32_t loaded_v0[4] = {};
    uint32_t loaded_v1[4] = {};
    uint32_t loaded_v2[4] = {};
    uint32_t loaded_v3[4] = {};
    uint32_t loaded_v4[4] = {};
    std::memcpy(loaded_v0, cpu.context().vector[0], sizeof(loaded_v0));
    std::memcpy(loaded_v1, cpu.context().vector[1], sizeof(loaded_v1));
    std::memcpy(loaded_v2, cpu.context().vector[2], sizeof(loaded_v2));
    std::memcpy(loaded_v3, cpu.context().vector[3], sizeof(loaded_v3));
    std::memcpy(loaded_v4, cpu.context().vector[4], sizeof(loaded_v4));
    native_structure_ok &=
        std::equal(std::begin(loaded_v0), std::end(loaded_v0),
                   std::begin(expected_first)) &&
        std::equal(std::begin(loaded_v1), std::end(loaded_v1),
                   std::begin(expected_first)) &&
        std::equal(std::begin(loaded_v2), std::end(loaded_v2),
                   std::begin(expected_second)) &&
        std::equal(std::begin(loaded_v3), std::end(loaded_v3),
                   std::begin(expected_even)) &&
        std::equal(std::begin(loaded_v4), std::end(loaded_v4),
                   std::begin(expected_odd));
    pass &= Check(native_structure_ok &&
                      A64JitBoundaryCount() ==
                          structure_boundaries_before &&
                      A64JitInstructionCount() -
                              structure_instructions_before ==
                          5,
                  "JIT executes SIMD LD1/LD2 structure loads natively");

    const uint32_t store_words[4] = {0x01020304u, 0x05060708u,
                                     0x090A0B0Cu, 0x0D0E0F10u};
    std::memcpy(cpu.context().vector[0], store_words, sizeof(store_words));
    pass &= Check(WriteProgram(&memory, extra_code + 0x140,
                               {
                                   0x4C007800u,  // st1 {v0.4s}, [x0]
                                   0xD65F03C0u,
                               }),
                  "native SIMD structure store fixture written");
    const uint64_t structure_store_boundaries_before =
        A64JitBoundaryCount();
    const uint64_t structure_store_instructions_before =
        A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_structure_store =
        cpu.Call(extra_code + 0x140, {extra_data + 0x300});
    SetA64JitEnabled(false);
    bool native_structure_store_ok = native_structure_store.ok;
    for (size_t index = 0; index < 4; ++index) {
      uint32_t stored = 0;
      memory.ReadU32(extra_data + 0x300 + index * 4, &stored);
      native_structure_store_ok &= stored == store_words[index];
    }
    pass &= Check(native_structure_store_ok &&
                      A64JitBoundaryCount() ==
                          structure_store_boundaries_before &&
                      A64JitInstructionCount() -
                              structure_store_instructions_before ==
                          2,
                  "JIT executes SIMD ST1 structure stores natively");

    pass &= Check(WriteProgram(&memory, extra_code + 0x160,
                               {
                                   0x4CDF7800u,  // ld1 {v0.4s}, [x0], #16
                                   0x4C9F7800u,  // st1 {v0.4s}, [x0], #16
                                   0xD65F03C0u,
                               }),
                  "native SIMD structure post-index fixture written");
    const uint64_t structure_post_boundaries_before =
        A64JitBoundaryCount();
    const uint64_t structure_post_instructions_before =
        A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_structure_post =
        cpu.Call(extra_code + 0x160, {extra_data + 0x200});
    SetA64JitEnabled(false);
    bool native_structure_post_ok = native_structure_post.ok;
    for (size_t index = 0; index < 4; ++index) {
      uint32_t stored = 0;
      memory.ReadU32(extra_data + 0x210 + index * 4, &stored);
      native_structure_post_ok &= stored == structure_words[index];
    }
    native_structure_post_ok &=
        cpu.context().x[0] == extra_data + 0x220;
    pass &= Check(native_structure_post_ok &&
                      A64JitBoundaryCount() ==
                          structure_post_boundaries_before &&
                      A64JitInstructionCount() -
                              structure_post_instructions_before ==
                          3,
                  "JIT executes SIMD structure post-index accesses natively");

    pass &= Check(WriteProgram(&memory, extra_code + 0x180,
                               {
                                   0x91007083u,  // add x3, x4, #28
                                   0xD65F03C0u,
                               }),
                  "native immediate-field-28 fixture written");
    const uint64_t field28_boundaries_before = A64JitBoundaryCount();
    const uint64_t field28_instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_field28 =
        cpu.Call(extra_code + 0x180, {0, 0, 0, 0, 100});
    SetA64JitEnabled(false);
    pass &= Check(native_field28.ok && cpu.context().x[3] == 128 &&
                      A64JitBoundaryCount() == field28_boundaries_before &&
                      A64JitInstructionCount() -
                              field28_instructions_before ==
                          2,
                  "JIT executes an immediate field of 28 natively");

    pass &= Check(WriteProgram(&memory, extra_code + 0x1C0,
                               {
                                   0x8B01001Cu,  // add x28, x0, x1
                                   0x8B020380u,  // add x0, x28, x2
                                   0xD65F03C0u,
                               }),
                  "native x28 fallback fixture written");
    const uint64_t x28_fallbacks_before = A64JitFallbackCount();
    SetA64JitEnabled(true);
    A64CallResult native_x28 =
        cpu.Call(extra_code + 0x1C0, {7, 5, 3});
    SetA64JitEnabled(false);
    const bool native_x28_ok =
        native_x28.ok && cpu.context().x[0] == 15 &&
        A64JitFallbackCount() > x28_fallbacks_before;
    if (!native_x28_ok) {
      std::cerr << "x28 fallback: ok=" << native_x28.ok
                << " x0=0x" << std::hex << cpu.context().x[0]
                << " x28=0x" << cpu.context().x[28]
                << " fallbacks=" << std::dec
                << (A64JitFallbackCount() - x28_fallbacks_before)
                << " last=0x" << std::hex
                << A64JitLastUnsupportedInstruction()
                << " error=" << native_x28.error << "\n";
    }
    pass &= Check(native_x28_ok,
                  "JIT falls back for real Guest x28 operands");

    cpu.context().fpcr = 0;
    cpu.context().fpsr = 0;
    const uint64_t scalar_fp_move_bits = 0x4008000000000000ULL;
    const float scalar_fp_single = 2.5f;
    const uint64_t scalar_fp_compare_bits = 0xBFF0000000000000ULL;
    std::memcpy(cpu.context().vector[1], &scalar_fp_move_bits,
                sizeof(scalar_fp_move_bits));
    std::memset(cpu.context().vector[3], 0, 16);
    std::memcpy(cpu.context().vector[3], &scalar_fp_single,
                sizeof(scalar_fp_single));
    std::memcpy(cpu.context().vector[4], &scalar_fp_compare_bits,
                sizeof(scalar_fp_compare_bits));
    pass &= Check(WriteProgram(&memory, extra_code + 0x240,
                               {
                                   0x1E604020u,  // fmov d0, d1
                                   0x1E22C062u,  // fcvt d2, s3
                                   0x1E602088u,  // fcmp d4, #0.0
                                   0x1E620025u,  // scvtf d5, w1
                                   0xD65F03C0u,
                               }),
                  "native scalar FP coverage fixture written");
    const uint64_t scalar_fp_boundaries_before = A64JitBoundaryCount();
    const uint64_t scalar_fp_instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_scalar_fp =
        cpu.Call(extra_code + 0x240, {0, 42});
    SetA64JitEnabled(false);
    uint64_t scalar_fp_d0 = 0;
    uint64_t scalar_fp_d2 = 0;
    uint64_t scalar_fp_d5 = 0;
    std::memcpy(&scalar_fp_d0, cpu.context().vector[0], sizeof(scalar_fp_d0));
    std::memcpy(&scalar_fp_d2, cpu.context().vector[2], sizeof(scalar_fp_d2));
    std::memcpy(&scalar_fp_d5, cpu.context().vector[5], sizeof(scalar_fp_d5));
    const uint64_t expected_converted = 0x4004000000000000ULL;
    const uint64_t expected_integer = 0x4045000000000000ULL;
    pass &= Check(native_scalar_fp.ok &&
                      scalar_fp_d0 == scalar_fp_move_bits &&
                      scalar_fp_d2 == expected_converted &&
                      scalar_fp_d5 == expected_integer &&
                      (cpu.context().nzcv & 0xFu) == 0x8u &&
                      A64JitBoundaryCount() == scalar_fp_boundaries_before &&
                      A64JitInstructionCount() -
                              scalar_fp_instructions_before ==
                          5,
                  "JIT executes scalar FP moves/conversions/compares natively");

    cpu.context().fpcr = 0;
    const uint64_t fadd_left_bits = 0x3FF8000000000000ULL;
    const uint64_t fadd_right_bits = 0x4002000000000000ULL;
    std::memcpy(cpu.context().vector[1], &fadd_left_bits,
                sizeof(fadd_left_bits));
    std::memcpy(cpu.context().vector[2], &fadd_right_bits,
                sizeof(fadd_right_bits));
    std::memset(cpu.context().vector[0], 0, 16);
    pass &= Check(WriteProgram(&memory, extra_code + 0x200,
                               {
                                   0x1E622820u,  // fadd d0, d1, d2
                                   0xD65F03C0u,
                               }),
                  "native scalar FADD fixture written");
    const uint64_t fadd_boundaries_before = A64JitBoundaryCount();
    const uint64_t fadd_instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_fadd =
        cpu.Call(extra_code + 0x200, {});
    SetA64JitEnabled(false);
    uint64_t fadd_result_bits = 0;
    std::memcpy(&fadd_result_bits, cpu.context().vector[0],
                sizeof(fadd_result_bits));
    pass &= Check(native_fadd.ok &&
                      fadd_result_bits == 0x400E000000000000ULL &&
                      A64JitBoundaryCount() == fadd_boundaries_before &&
                      A64JitInstructionCount() -
                              fadd_instructions_before ==
                          2,
                  "JIT executes scalar FADD natively");

    uint8_t fadd_trap_untouched[16];
    std::memset(fadd_trap_untouched, 0x5A, sizeof(fadd_trap_untouched));
    const uint64_t positive_infinity_bits = 0x7FF0000000000000ULL;
    const uint64_t negative_infinity_bits = 0xFFF0000000000000ULL;
    std::memcpy(cpu.context().vector[0], fadd_trap_untouched,
                sizeof(fadd_trap_untouched));
    std::memcpy(cpu.context().vector[1], &positive_infinity_bits,
                sizeof(positive_infinity_bits));
    std::memcpy(cpu.context().vector[2], &negative_infinity_bits,
                sizeof(negative_infinity_bits));
    cpu.context().fpcr = 0x100;
    cpu.context().fpsr = 0;
    const uint64_t fadd_trap_boundaries_before = A64JitBoundaryCount();
    const uint64_t fadd_trap_instructions_before = A64JitInstructionCount();
    SetA64JitEnabled(true);
    A64CallResult native_fadd_trap =
        cpu.Call(extra_code + 0x200, {});
    SetA64JitEnabled(false);
    cpu.context().fpcr = 0;
    const bool native_fadd_trap_ok =
        !native_fadd_trap.ok &&
        cpu.LastFault() == A64FaultKind::kFpe &&
        (cpu.context().fpsr & 0x1u) != 0 &&
        std::memcmp(cpu.context().vector[0], fadd_trap_untouched,
                    sizeof(fadd_trap_untouched)) == 0 &&
        (A64JitBoundaryCount() - fadd_trap_boundaries_before) >= 1 &&
        A64JitInstructionCount() == fadd_trap_instructions_before;
    pass &= Check(native_fadd_trap_ok,
                  "JIT falls back for scalar FP when traps are enabled");
    cpu.context().fpsr = 0;

    pass &= Check(WriteProgram(&memory, extra_code + 0x280,
                               {
                                   0xB9400020u,  // ldr w0, [x1]
                                   0xD65F03C0u,
                               }),
                  "native host-FPCR fault fixture written");
    uint64_t original_host_fpcr = 0;
    asm volatile("mrs %0, fpcr" : "=r"(original_host_fpcr));
    asm volatile("msr fpcr, %0" : : "r"(uint64_t{0}));
    cpu.context().fpcr = 0x100;
    cpu.context().fpsr = 0;
    SetA64JitEnabled(true);
    A64CallResult host_fpcr_fault =
        cpu.Call(extra_code + 0x280, {0, 0});
    SetA64JitEnabled(false);
    uint64_t host_fpcr_after_fault = 0;
    asm volatile("mrs %0, fpcr" : "=r"(host_fpcr_after_fault));
    asm volatile("msr fpcr, %0" : : "r"(original_host_fpcr));
    cpu.context().fpcr = 0;
    cpu.context().fpsr = 0;
    pass &= Check(!host_fpcr_fault.ok && host_fpcr_after_fault == 0 &&
                      cpu.LastFault() == A64FaultKind::kSegv,
                  "JIT faults restore the host FPCR");
  }
#endif

  const uintptr_t post_index_data = base + 0x800;
  pass &= Check(memory.WriteU8(post_index_data, 0) &&
                    memory.WriteU8(post_index_data + 1, 0x42),
                "post-index load/store fixture prepared");
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800821u, // mov w1, #0x41
                                 0x38001401u, // strb w1, [x0], #1
                                 0x38401402u, // ldrb w2, [x0], #1
                                 0xD65F03C0u, // ret (x0 is the updated pointer)
                             }),
                "post-index load/store fixture written");
  A64CallResult post_index = cpu.Call(base, {post_index_data});
  uint8_t stored = 0;
  memory.ReadU8(post_index_data, &stored);
  pass &= Check(post_index.ok && stored == 0x41,
                "STRB post-index stores at original base");
  pass &= Check(post_index.ok && cpu.context().x[2] == 0x42,
                "LDRB post-index loads from original base");
  pass &= Check(post_index.ok && post_index.value == post_index_data + 2,
                "post-index advances the base register after each access");

  const uintptr_t extended_offset_data = base + 0x880;
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x12800001u, // mov w1, #-1
                                 0x3821C81Fu, // strb wzr, [x0, w1, sxtw]
                                 0xD65F03C0u, // ret
                             }),
                "extended register-offset fixture written");
  A64CallResult extended_offset = cpu.Call(base, {extended_offset_data + 1});
  uint8_t extended_stored = 0xFF;
  memory.ReadU8(extended_offset_data, &extended_stored);
  if (!extended_offset.ok || extended_stored != 0) {
    std::cerr << "extended offset: ok=" << extended_offset.ok
              << " stored=" << static_cast<int>(extended_stored)
              << " error=" << extended_offset.error << "\n";
  }
  pass &= Check(extended_offset.ok && extended_stored == 0,
                "register-offset SXTW sign-extends the index");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xD2800501u, // mov x1, #40
                                 0x52800040u, // mov w0, #2
                                 0x8B20A820u, // add x0, x1, w0, sxth #2
                                 0xD65F03C0u, // ret
                             }),
                "extended-register arithmetic fixture written");
  A64CallResult extended_add = cpu.Call(base, {});
  if (!extended_add.ok || extended_add.value != 48) {
    std::cerr << "extended add: ok=" << extended_add.ok
              << " value=" << extended_add.value
              << " error=" << extended_add.error << "\n";
  }
  pass &= Check(extended_add.ok && extended_add.value == 48,
                "ADD extends and shifts the second source register");

  const uintptr_t signed_load_data = base + 0x8C0;
  pass &= Check(memory.WriteU8(signed_load_data + 1, 0x80) &&
                    memory.WriteU16(signed_load_data + 2, 0x8000) &&
                    memory.WriteU32(signed_load_data + 4, 0x80000000u),
                "signed load fixture prepared");
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x39C00400u, // ldrsb w0, [x0, #1]
                                 0xD65F03C0u, // ret
                             }),
                "signed byte load fixture written");
  A64CallResult load_signed_byte = cpu.Call(base, {signed_load_data});
  pass &= Check(load_signed_byte.ok && load_signed_byte.value == 0xFFFFFF80u,
                "LDRSB sign-extends a byte into a W register");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x79800400u, // ldrsh x0, [x0, #2]
                                 0xD65F03C0u, // ret
                             }),
                "signed halfword load fixture written");
  A64CallResult load_signed_halfword = cpu.Call(base, {signed_load_data});
  pass &= Check(load_signed_halfword.ok &&
                    load_signed_halfword.value == 0xFFFFFFFFFFFF8000ULL,
                "LDRSH sign-extends a halfword into an X register");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xB9800400u, // ldrsw x0, [x0, #4]
                                 0xD65F03C0u, // ret
                             }),
                "signed word load fixture written");
  A64CallResult load_signed_word = cpu.Call(base, {signed_load_data});
  pass &= Check(load_signed_word.ok &&
                    load_signed_word.value == 0xFFFFFFFF80000000ULL,
                "LDRSW sign-extends a word into an X register");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x2A0003F8u, // mov w24, w0
                                 0x13986718u, // ror w24, w24, #25 (EXTR alias)
                                 0x2A1803E0u, // mov w0, w24
                                 0xD65F03C0u, // ret
                             }),
                "ROR instruction fixture written");
  A64CallResult rotate = cpu.Call(base, {0x80000001u});
  pass &= Check(rotate.ok && rotate.value == 0xC0,
                "ROR rotates within the 32-bit register width");

  const uintptr_t quad_data = base + 0x900;
  for (size_t index = 0; index < 16; ++index) {
    memory.WriteU8(quad_data + 0x10 + index,
                   static_cast<uint8_t>(0x60 + index));
    cpu.context().vector[0][index] = static_cast<uint8_t>(0x20 + index);
  }
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x3CC10001u, // ldur q1, [x0, #0x10]
                                 0x3C820000u, // stur q0, [x0, #0x20]
                                 0xD65F03C0u, // ret
                             }),
                "quad SIMD unscaled load/store fixture written");
  A64CallResult quad = cpu.Call(base, {quad_data});
  bool quad_loaded = quad.ok;
  bool quad_stored = quad.ok;
  for (size_t index = 0; index < 16; ++index) {
    quad_loaded &=
        cpu.context().vector[1][index] == static_cast<uint8_t>(0x60 + index);
    uint8_t value = 0;
    memory.ReadU8(quad_data + 0x20 + index, &value);
    quad_stored &= value == static_cast<uint8_t>(0x20 + index);
  }
  pass &= Check(quad_loaded, "LDUR Q loads 16 bytes from unscaled offset");
  pass &= Check(quad_stored, "STUR Q stores 16 bytes at unscaled offset");

  for (size_t index = 0; index < 16; ++index) {
    cpu.context().vector[0][index] = static_cast<uint8_t>(0x40 + index);
  }
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x3C810400u, // str q0, [x0], #16
                                 0xD1004000u, // sub x0, x0, #16
                                 0x3DC00001u, // ldr q1, [x0]
                                 0xD65F03C0u, // ret
                             }),
                "SIMD post-index fixture written");
  A64CallResult vector_post_index = cpu.Call(base, {quad_data + 0x40});
  bool vector_post_stored = vector_post_index.ok;
  bool vector_post_loaded = vector_post_index.ok;
  for (size_t index = 0; index < 16; ++index) {
    uint8_t stored_value = 0;
    memory.ReadU8(quad_data + 0x40 + index, &stored_value);
    vector_post_stored &= stored_value == static_cast<uint8_t>(0x40 + index);
    vector_post_loaded &=
        cpu.context().vector[1][index] == static_cast<uint8_t>(0x40 + index);
  }
  pass &=
      Check(vector_post_stored, "STR Q post-index writes at the original base");
  pass &= Check(vector_post_loaded,
                "LDR Q reads the vector written by post-index store");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xAA0003E9u, // mov x9, x0
                                 0xDAC01129u, // clz x9, x9
                                 0xAA0903E0u, // mov x0, x9
                                 0xD65F03C0u, // ret
                             }),
                "count-leading-zeros fixture written");
  A64CallResult clz = cpu.Call(base, {1});
  pass &= Check(clz.ok && clz.value == 63, "CLZ counts leading zero bits");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x9341FC00u, // asr x0, x0, #1
                                 0xD65F03C0u, // ret
                             }),
                "arithmetic-shift fixture written");
  A64CallResult asr = cpu.Call(base, {UINT64_MAX - 1});
  pass &= Check(asr.ok && asr.value == UINT64_MAX,
                "ASR sign-extends the shifted result");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xDAC00C00u, // rev x0, x0
                                 0xD65F03C0u, // ret
                             }),
                "byte-reverse fixture written");
  A64CallResult rev = cpu.Call(base, {0x1122334455667788ULL});
  pass &= Check(rev.ok && rev.value == 0x8877665544332211ULL,
                "REV reverses all eight bytes");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x9BC17C00u, // umulh x0, x0, x1
                                 0xD65F03C0u, // ret
                             }),
                "unsigned high-multiply fixture written");
  A64CallResult umulh = cpu.Call(base, {0x8000000000000000ULL, 2});
  pass &= Check(umulh.ok && umulh.value == 1, "UMULH returns the high 64 bits");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x9B417C00u, // smulh x0, x0, x1
                                 0xD65F03C0u, // ret
                             }),
                "signed high-multiply fixture written");
  A64CallResult smulh = cpu.Call(base, {0xFFFFFFFFFFFFFFFFULL, 2});
  pass &= Check(smulh.ok && smulh.value == UINT64_MAX,
                "SMULH returns the signed high 64 bits");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xD2800000u, // mov x0, #0
                                 0xFA400800u, // ccmp x0, #0, #0, eq
                                 0x54000040u, // b.eq +8
                                 0xD2800000u, // mov x0, #0 (skipped)
                                 0xD2800020u, // mov x0, #1
                                 0xD65F03C0u, // ret
                             }),
                "conditional compare fixture written");
  A64CallResult ccmp = cpu.Call(base, {});
  if (!ccmp.ok || ccmp.value != 1) {
    std::cerr << "ccmp: ok=" << ccmp.ok << " value=" << ccmp.value
              << " error=" << ccmp.error << "\n";
  }
  pass &= Check(ccmp.ok && ccmp.value == 1,
                "CCMP updates flags without writing a destination");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800068u, // mov w8, #3
                                 0x528000E9u, // mov w9, #7
                                 0x1B097D00u, // madd w0, w8, w9, wzr
                                 0xD65F03C0u, // ret
                             }),
                "integer multiply-add fixture written");
  A64CallResult madd = cpu.Call(base, {});
  pass &=
      Check(madd.ok && madd.value == 21, "MADD executes 32-bit multiply-add");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800061u, // mov w1, #3
                                 0x528000E8u, // mov w8, #7
                                 0x9BA87C28u, // umaddl x8, w1, w8, xzr
                                 0xAA0803E0u, // mov x0, x8
                                 0xD65F03C0u, // ret
                             }),
                "unsigned widening multiply-add fixture written");
  A64CallResult umaddl = cpu.Call(base, {});
  if (!umaddl.ok || umaddl.value != 21) {
    std::cerr << "umaddl: ok=" << umaddl.ok << " value=" << umaddl.value
              << " error=" << umaddl.error << "\n";
  }
  pass &= Check(umaddl.ok && umaddl.value == 21,
                "UMADDL executes unsigned widening multiply-add");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xD28000E9u, // mov x9, #7
                                 0x9AC90809u, // udiv x9, x0, x9
                                 0xAA0903E0u, // mov x0, x9
                                 0xD65F03C0u, // ret
                             }),
                "unsigned divide fixture written");
  A64CallResult udiv = cpu.Call(base, {42});
  pass &= Check(udiv.ok && udiv.value == 6,
                "UDIV executes 64-bit unsigned division");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xD2800028u, // mov x8, #1
                                 0xD280006Au, // mov x10, #3
                                 0xB37FF948u, // bfi x8, x10, #1, #63
                                 0xAA0803E0u, // mov x0, x8
                                 0xD65F03C0u, // ret
                             }),
                "bitfield insert fixture written");
  A64CallResult bfi = cpu.Call(base, {});
  pass &= Check(bfi.ok && bfi.value == 7, "BFI inserts a masked bitfield");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xD28000E9u, // mov x9, #7
                                 0x937D7EA9u, // sbfiz x9, x21, #3, #32
                                 0xAA0903E0u, // mov x0, x9
                                 0xD65F03C0u, // ret
                             }),
                "SBFIZ fixture written");
  A64CallResult sbfiz = cpu.Call(base, {0});
  pass &= Check(sbfiz.ok && sbfiz.value == 0,
                "SBFIZ clears destination bits below the inserted field");

  pass &=
      Check(WriteProgram(&memory, base,
                         {
                             0xB204C7E8u, // orr x8, xzr, #0x3030303030303030
                             0xAA0803E0u, // mov x0, x8
                             0xD65F03C0u, // ret
                         }),
            "logical immediate fixture written");
  A64CallResult logical_immediate = cpu.Call(base, {});
  if (!logical_immediate.ok ||
      logical_immediate.value != 0x3030303030303030ULL) {
    std::cerr << "logical immediate: ok=" << logical_immediate.ok << " value=0x"
              << std::hex << logical_immediate.value << std::dec
              << " error=" << logical_immediate.error << "\n";
  }
  pass &= Check(logical_immediate.ok &&
                    logical_immediate.value == 0x3030303030303030ULL,
                "ORR decodes a repeated logical-immediate pattern");

  cpu.SetSyscallHandler([](A64Cpu &syscall_cpu, std::string *) {
    syscall_cpu.SetReturnValue(77);
    return true;
  });
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xD4000001u, // svc #0
                                 0xD65F03C0u, // ret
                             }),
                "SVC fixture written");
  A64CallResult svc = cpu.Call(base, {});
  pass &= Check(svc.ok && svc.value == 77,
                "SVC dispatches through the Guest syscall handler");

#if defined(__aarch64__)
  const uintptr_t native_svc_base = base + 0x640;
  int native_syscall_count = 0;
  cpu.SetSyscallHandler([&](A64Cpu& syscall_cpu, std::string*) {
    ++native_syscall_count;
    syscall_cpu.SetReturnValue(77);
    return true;
  });
  pass &= Check(WriteProgram(&memory, native_svc_base,
                             {
                                 0x52800020u,  // mov w0, #1
                                 0xD4000001u,  // svc #0
                                 0x11000400u,  // add w0, w0, #1
                                 0xD65F03C0u,  // ret
                             }),
                "native SVC boundary fixture written");
  const uint64_t svc_instructions_before = A64JitInstructionCount();
  const uint64_t svc_boundaries_before = A64JitBoundaryCount();
  SetA64JitEnabled(true);
  A64CallResult native_svc = cpu.Call(native_svc_base, {});
  SetA64JitEnabled(false);
  pass &= Check(native_svc.ok && native_svc.value == 78 &&
                    native_syscall_count == 1 &&
                    A64JitBoundaryCount() > svc_boundaries_before &&
                    A64JitInstructionCount() - svc_instructions_before == 3,
                "JIT executes SVC prefix and resumes after the shared syscall handler");

  const uintptr_t native_brk_base = base + 0x680;
  A64FaultKind native_brk_kind = A64FaultKind::kNone;
  uint64_t native_brk_pc = 0;
  cpu.SetFaultHandler(
      [&](A64FaultKind kind, A64Cpu& fault_cpu, std::string*) {
        native_brk_kind = kind;
        native_brk_pc = fault_cpu.context().pc;
        fault_cpu.context().pc += 4;
        return true;
      });
  pass &= Check(WriteProgram(&memory, native_brk_base,
                             {
                                 0xD4200000u,  // brk #0
                                 0x52800180u,  // mov w0, #12
                                 0xD65F03C0u,  // ret
                             }),
                "native BRK boundary fixture written");
  const uint64_t brk_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_brk = cpu.Call(native_brk_base, {});
  SetA64JitEnabled(false);
  cpu.SetFaultHandler({});
  cpu.SetSyscallHandler({});
  pass &= Check(native_brk.ok && native_brk.value == 12 &&
                    native_brk_kind == A64FaultKind::kTrap &&
                    native_brk_pc == native_brk_base &&
                    A64JitInstructionCount() - brk_instructions_before == 2,
                "JIT BRK exits through the shared exception boundary");

  const uintptr_t native_counter_base = base + 0x6C0;
  pass &= Check(WriteProgram(&memory, native_counter_base,
                             {
                                 0xD53BE040u,  // mrs x0, cntvct_el0
                                 0xD65F03C0u,  // ret
                             }),
                "native counter boundary fixture written");
  const uint64_t counter_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_counter = cpu.Call(native_counter_base, {});
  SetA64JitEnabled(false);
  pass &= Check(native_counter.ok && native_counter.value > 0 &&
                    A64JitInstructionCount() - counter_instructions_before == 1,
                "JIT routes monotonic counters through the runtime boundary");

  const uintptr_t native_hint_base = base + 0x700;
  pass &= Check(WriteProgram(&memory, native_hint_base,
                             {
                                 0xD503201Fu,  // nop
                                 0xD503245Fu,  // bti c
                                 0xD5033F9Fu,  // dsb sy
                                 0x528001A0u,  // mov w0, #13
                                 0xD65F03C0u,  // ret
                             }),
                "native hint fixture written");
  const uint64_t hint_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_hint = cpu.Call(native_hint_base, {});
  SetA64JitEnabled(false);
  pass &= Check(native_hint.ok && native_hint.value == 13 &&
                    A64JitInstructionCount() - hint_instructions_before == 5,
                "JIT treats NOP/BTI/PAC/barrier hints as native no-ops");

  const uintptr_t native_cache_data = base + 0xBC0;
  const uintptr_t native_cache_base = base + 0x780;
  for (size_t index = 0; index < 8; ++index) {
    memory.WriteU64(native_cache_data + index * 8,
                    0xFFFFFFFFFFFFFFFFULL);
  }
  pass &= Check(WriteProgram(&memory, native_cache_base,
                             {
                                 0xD50B7420u,  // dc zva, x0
                                 0xB9400000u,  // ldr w0, [x0]
                                 0xD65F03C0u,  // ret
                             }),
                "native cache-maintenance fixture written");
  const uint64_t cache_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_cache = cpu.Call(native_cache_base, {native_cache_data});
  SetA64JitEnabled(false);
  pass &= Check(native_cache.ok && native_cache.value == 0 &&
                    A64JitInstructionCount() - cache_instructions_before == 2,
                "JIT routes DC ZVA through the shared memory/cache runtime");

  const uintptr_t native_fpsr_base = base + 0xC00;
  pass &= Check(WriteProgram(&memory, native_fpsr_base,
                             {
                                 0xD51B4420u,  // msr fpsr, x0
                                 0xD53B4420u,  // mrs x0, fpsr
                                 0xD65F03C0u,  // ret
                             }),
                "native FPSR write-boundary fixture written");
  const uint64_t fpsr_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_fpsr = cpu.Call(native_fpsr_base, {0x0800001Fu});
  SetA64JitEnabled(false);
  pass &= Check(native_fpsr.ok && native_fpsr.value == 0x0800001FULL &&
                    A64JitInstructionCount() - fpsr_instructions_before == 2,
                "JIT routes FPSR writes through the shared system runtime");

  const uintptr_t native_daif_base = base + 0xC40;
  pass &= Check(WriteProgram(&memory, native_daif_base,
                             {
                                 0xD51B4220u,  // msr daif, x0
                                 0xD53B4220u,  // mrs x0, daif
                                 0xD65F03C0u,  // ret
                             }),
                "native DAIF write-boundary fixture written");
  const uint64_t daif_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_daif =
      cpu.Call(native_daif_base, {0xFFFFFFFFFFFFFFFFULL});
  SetA64JitEnabled(false);
  pass &= Check(native_daif.ok && native_daif.value == 0x3C0ULL &&
                    A64JitInstructionCount() - daif_instructions_before == 2,
                "JIT preserves the shared DAIF write mask");
#endif

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xD2800553u, // mov x19, #42
                                 0x9E670260u, // fmov d0, x19
                                 0x9E660000u, // fmov x0, d0
                                 0xD65F03C0u, // ret
                             }),
                "FMOV GPR/vector fixture written");
  A64CallResult fmov = cpu.Call(base, {});
  pass &= Check(fmov.ok && fmov.value == 42,
                "FMOV transfers scalar values between GPR and D registers");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x1E6F1000u, // fmov d0, #1.5
                                 0x9E660000u, // fmov x0, d0
                                 0xD65F03C0u, // ret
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
                    fmov_double_immediate.value == 0x3FF8000000000000ULL,
                "FMOV expands a double-precision immediate");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x1E2F1000u, // fmov s0, #1.5
                                 0x1E260000u, // fmov w0, s0
                                 0xD65F03C0u, // ret
                             }),
                "FMOV single-immediate fixture written");
  A64CallResult fmov_single_immediate = cpu.Call(base, {});
  pass &= Check(fmov_single_immediate.ok &&
                    fmov_single_immediate.value == 0x3FC00000u,
                "FMOV expands a single-precision immediate");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x1E601000u, // fmov d0, #2.0
                                 0x1E611001u, // fmov d1, #3.0
                                 0x1E612802u, // fadd d2, d0, d1
                                 0x9E660040u, // fmov x0, d2
                                 0xD65F03C0u, // ret
                             }),
                "scalar double arithmetic fixture written");
  A64CallResult fp_add = cpu.Call(base, {});
  pass &= Check(fp_add.ok && fp_add.value == 0x4014000000000000ULL,
                "FADD executes scalar double arithmetic");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x1E2E1000u, // fmov s0, #1.0
                                 0x1E211001u, // fmov s1, #3.0
                                 0x1E2C1002u, // fmov s2, #0.5
                                 0x1F010040u, // fmadd s0, s2, s1, s0
                                 0x1E260000u, // fmov w0, s0
                                 0xD65F03C0u, // ret
                             }),
                "scalar fused multiply-add fixture written");
  A64CallResult fp_fma = cpu.Call(base, {});
  if (!fp_fma.ok || fp_fma.value != 0x40200000u) {
    std::cerr << "fma: ok=" << fp_fma.ok << " value=0x" << std::hex
              << fp_fma.value << std::dec << " error=" << fp_fma.error << "\n";
  }
  pass &= Check(fp_fma.ok && fp_fma.value == 0x40200000u,
                "FMADD executes scalar single-precision arithmetic");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800120u, // mov w0, #9
                                 0x528000E1u, // mov w1, #7
                                 0x6B00001Fu, // cmp w0, w0
                                 0x1A800020u, // csel w0, w1, w0, eq
                                 0xD65F03C0u, // ret
                             }),
                "conditional select fixture written");
  A64CallResult csel = cpu.Call(base, {});
  pass &= Check(csel.ok && csel.value == 7, "CSEL selects the true source");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800120u, // mov w0, #9
                                 0x528000E1u, // mov w1, #7
                                 0x6B01001Fu, // cmp w0, w1
                                 0x5A810000u, // csinv w0, w0, w1, eq
                                 0xD65F03C0u, // ret
                             }),
                "conditional invert fixture written");
  A64CallResult csinv = cpu.Call(base, {});
  pass &= Check(csinv.ok && csinv.value == 0xFFFFFFF8u,
                "CSINV selects and inverts the false source");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800548u, // mov w8, #42
                                 0x1E270100u, // fmov s0, w8
                                 0x1E260009u, // fmov w9, s0
                                 0xAA0903E0u, // mov x0, x9
                                 0xD65F03C0u, // ret
                             }),
                "FMOV W/S register fixture written");
  A64CallResult fmov_w = cpu.Call(base, {});
  pass &= Check(fmov_w.ok && fmov_w.value == 42,
                "FMOV preserves W/S source and destination register fields");

  context.vector[0][0] = 0x0F;
  context.vector[0][1] = 0x01;
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x0E205800u, // cnt v0.8b, v0.8b
                                 0xD65F03C0u, // ret
                             }),
                "NEON count fixture written");
  A64CallResult count = cpu.Call(base, {});
  pass &=
      Check(count.ok && context.vector[0][0] == 4 && context.vector[0][1] == 1,
            "NEON CNT counts set bits in each vector byte");

  std::memset(context.vector[0], 0, sizeof(context.vector[0]));
  context.vector[0][0] = 1;
  context.vector[0][1] = 2;
  context.vector[0][2] = 3;
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x2E303800u, // uaddlv h0, v0.8b
                                 0xD65F03C0u, // ret
                             }),
                "NEON widening sum fixture written");
  A64CallResult sum = cpu.Call(base, {});
  uint16_t vector_sum = 0;
  std::memcpy(&vector_sum, context.vector[0], sizeof(vector_sum));
  pass &= Check(sum.ok && vector_sum == 6,
                "NEON UADDLV sums unsigned vector lanes");

  context.x[0] = 0x1122334455667788ULL;
  context.x[3] = 0xA7;
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x4E080C02u, // dup v2.2d, x0
                                 0x4E010C63u, // dup v3.16b, w3
                                 0xD65F03C0u, // ret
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

  for (size_t lane = 0; lane < 4; ++lane) {
    const uint32_t left = static_cast<uint32_t>(lane + 1);
    const uint32_t right = static_cast<uint32_t>(10 + lane);
    std::memcpy(context.vector[1] + lane * 4, &left, sizeof(left));
    std::memcpy(context.vector[2] + lane * 4, &right, sizeof(right));
  }
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x4EA28420u, // add v0.4s, v1.4s, v2.4s
                                 0xD65F03C0u, // ret
                             }),
                "NEON vector add fixture written");
  A64CallResult vector_add = cpu.Call(base, {});
  bool vector_add_ok = vector_add.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, context.vector[0] + lane * 4, sizeof(value));
    vector_add_ok &= value == 11 + lane * 2;
  }
  pass &=
      Check(vector_add_ok, "NEON ADD performs wrapping lane-wise arithmetic");

  std::memset(context.vector[1], 0, 16);
  std::memset(context.vector[2], 0, 16);
  context.vector[1][0] = 0x3C;
  context.vector[2][0] = 0x0F;
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x4E221C20u, // and v0.16b, v1.16b, v2.16b
                                 0x6E221C20u, // eor v0.16b, v0.16b, v2.16b
                                 0xD65F03C0u, // ret
                             }),
                "NEON logical fixture written");
  A64CallResult vector_logic = cpu.Call(base, {});
  pass &= Check(vector_logic.ok && context.vector[0][0] == 0x33,
                "NEON AND/EOR apply byte-wise logical operations");

  std::memset(context.vector[1], 0, 16);
  std::memset(context.vector[2], 0, 16);
  std::memset(context.vector[0], 0xEE, 16);
  for (size_t index = 0; index < 16; ++index) {
    context.vector[1][index] = static_cast<uint8_t>(index);
    context.vector[2][index] = static_cast<uint8_t>(15 - index);
  }
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x4E020020u, // tbl v0.16b, {v1.16b}, v2.16b
                                 0x4E021823u, // uzp1 v3.16b, v1.16b, v2.16b
                                 0x4E023824u, // zip1 v4.16b, v1.16b, v2.16b
                                 0x4E022825u, // trn1 v5.16b, v1.16b, v2.16b
                                 0xD65F03C0u, // ret
                             }),
                "NEON table/permute fixture written");
  A64CallResult vector_permute = cpu.Call(base, {});
  bool table_ok = vector_permute.ok;
  bool tbl_ok = vector_permute.ok;
  bool uzp_ok = vector_permute.ok;
  bool zip_ok = vector_permute.ok;
  bool trn_ok = vector_permute.ok;
  const uint8_t expected_uzp[16] = {0,  2,  4,  6, 8, 10, 12, 14,
                                    15, 13, 11, 9, 7, 5,  3,  1};
  const uint8_t expected_zip[16] = {0, 15, 1, 14, 2, 13, 3, 12,
                                    4, 11, 5, 10, 6, 9,  7, 8};
  const uint8_t expected_trn[16] = {0, 15, 2,  13, 4,  11, 6,  9,
                                    8, 7,  10, 5,  12, 3,  14, 1};
  for (size_t index = 0; index < 16; ++index) {
    tbl_ok &= context.vector[0][index] == 15 - index;
    uzp_ok &= context.vector[3][index] == expected_uzp[index];
    zip_ok &= context.vector[4][index] == expected_zip[index];
    trn_ok &= context.vector[5][index] == expected_trn[index];
  }
  table_ok = tbl_ok && uzp_ok && zip_ok && trn_ok;
  if (!table_ok) {
    std::cerr << "neon permute: tbl=" << tbl_ok << " uzp=" << uzp_ok
              << " zip=" << zip_ok << " trn=" << trn_ok
              << " error=" << vector_permute.error << "\n";
    for (int reg = 0; reg <= 5; ++reg) {
      if (reg == 1 || reg == 2)
        continue;
      std::cerr << "  v" << reg << "=";
      for (size_t index = 0; index < 16; ++index) {
        std::cerr << std::hex << static_cast<int>(context.vector[reg][index])
                  << " ";
      }
      std::cerr << std::dec << "\n";
    }
  }
  pass &= Check(table_ok, "NEON TBL/UZP1/ZIP1/TRN1 permute vector lanes");

  for (size_t index = 0; index < 16; ++index) {
    context.vector[1][index] = static_cast<uint8_t>(0x10 + index);
    context.vector[2][index] = static_cast<uint8_t>(0x30 + index);
  }
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x6E024020u, // ext v0.16b, v1.16b, v2.16b, #8
                                 0xD65F03C0u, // ret
                             }),
                "NEON EXT fixture written");
  A64CallResult vector_ext = cpu.Call(base, {});
  bool ext_ok = vector_ext.ok;
  for (size_t index = 0; index < 8; ++index) {
    ext_ok &= context.vector[0][index] == 0x18 + index;
    ext_ok &= context.vector[0][8 + index] == 0x30 + index;
  }
  pass &= Check(ext_ok, "NEON EXT concatenates and extracts a byte window");

  const uintptr_t atomic_data = base + 0xA00;
  memory.WriteU32(atomic_data, 5);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x885F7C01u, // ldxr w1, [x0]
                                 0x11000421u, // add w1, w1, #1
                                 0x88027C01u, // stxr w2, w1, [x0]
                                 0xB9400000u, // ldr w0, [x0]
                                 0xD65F03C0u, // ret
                             }),
                "exclusive load/store fixture written");
  A64CallResult exclusive = cpu.Call(base, {atomic_data});
  uint32_t atomic_value = 0;
  memory.ReadU32(atomic_data, &atomic_value);
  pass &= Check(exclusive.ok && exclusive.value == 6 &&
                    cpu.context().x[2] == 0 && atomic_value == 6,
                "LDXR/STXR updates memory when the reservation is valid");

  memory.WriteU32(atomic_data, 5);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x885F7C01u, // ldxr w1, [x0]
                                 0xB900001Fu, // str wzr, [x0]
                                 0x88027C01u, // stxr w2, w1, [x0]
                                 0xD65F03C0u, // ret
                             }),
                "exclusive invalidation fixture written");
  A64CallResult invalidated = cpu.Call(base, {atomic_data});
  pass &= Check(invalidated.ok && cpu.context().x[2] == 1,
                "STXR reports failure after a conflicting memory write");

  const uintptr_t release_data = base + 0xA80;
  const uint64_t stack_before_release = cpu.context().sp;
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0xC89FFC01u, // stlr x1, [x0]
                                 0xD65F03C0u, // ret
                             }),
                "store-release fixture written");
  A64CallResult release = cpu.Call(base, {release_data, 0x1122334455667788ULL});
  uint64_t release_value = 0;
  memory.ReadU64(release_data, &release_value);
  pass &= Check(release.ok && release_value == 0x1122334455667788ULL,
                "STLR stores the source value");
  pass &= Check(cpu.context().sp == stack_before_release,
                "STLR does not treat register 31 as a status destination");

  memory.WriteU32(atomic_data, 7);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x528000E1u, // mov w1, #7
                                 0x52800122u, // mov w2, #9
                                 0x88A17C02u, // cas w1, w2, [x0]
                                 0xB9400000u, // ldr w0, [x0]
                                 0xD65F03C0u, // ret
                             }),
                "compare-and-swap fixture written");
  A64CallResult cas = cpu.Call(base, {atomic_data});
  memory.ReadU32(atomic_data, &atomic_value);
  // CAS <Xs>, <Xt>, [Xn]：旧值写回期望寄存器 Xs，新值寄存器 Xt 保持不变。
  pass &= Check(cas.ok && cas.value == 9 && cpu.context().x[1] == 7 &&
                    cpu.context().x[2] == 9 && atomic_value == 9,
                "CAS exchanges memory and returns the previous value");

  memory.WriteU8(atomic_data, 7);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x528000E1u,  // mov w1, #7
                                 0x52800122u,  // mov w2, #9
                                 0x08A17C02u,  // casb w1, w2, [x0]
                                 0x39400000u,  // ldrb w0, [x0]
                                 0xD65F03C0u,  // ret
                             }),
                "byte CAS fixture written");
  A64CallResult casb = cpu.Call(base, {atomic_data});
  uint8_t casb_value = 0;
  memory.ReadU8(atomic_data, &casb_value);
  if (!casb.ok || casb.value != 9 || cpu.context().x[1] != 7 ||
      cpu.context().x[2] != 9 || casb_value != 9) {
    std::cerr << "casb: ok=" << casb.ok << " value=" << casb.value
              << " old=0x" << std::hex << cpu.context().x[1]
              << " new=0x" << cpu.context().x[2]
              << " memory=0x" << static_cast<unsigned>(casb_value)
              << std::dec << " error=" << casb.error << "\n";
  }
  pass &= Check(casb.ok && casb.value == 9 && cpu.context().x[1] == 7 &&
                    cpu.context().x[2] == 9 && casb_value == 9,
                "CASB exchanges a byte and returns the previous value");

  memory.WriteU16(atomic_data, 7);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x528000E1u,  // mov w1, #7
                                 0x52800122u,  // mov w2, #9
                                 0x48A17C02u,  // cash w1, w2, [x0]
                                 0x79400000u,  // ldrh w0, [x0]
                                 0xD65F03C0u,  // ret
                             }),
                "halfword CAS fixture written");
  A64CallResult cash = cpu.Call(base, {atomic_data});
  uint16_t cash_value = 0;
  memory.ReadU16(atomic_data, &cash_value);
  pass &= Check(cash.ok && cash.value == 9 && cpu.context().x[1] == 7 &&
                    cpu.context().x[2] == 9 && cash_value == 9,
                "CASH exchanges a halfword and returns the previous value");

  memory.WriteU32(atomic_data, 7);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x528000E1u,  // mov w1, #7
                                 0x52800122u,  // mov w2, #9
                                 0x88E1FC02u,  // casal w1, w2, [x0]
                                 0xB9400000u,  // ldr w0, [x0]
                                 0xD65F03C0u,  // ret
                             }),
                "acquire-release CAS fixture written");
  A64CallResult casal = cpu.Call(base, {atomic_data});
  memory.ReadU32(atomic_data, &atomic_value);
  pass &= Check(casal.ok && casal.value == 9 && cpu.context().x[1] == 7 &&
                    cpu.context().x[2] == 9 && atomic_value == 9,
                "CASAL preserves acquire/release CAS semantics");

  const uintptr_t cas_pair_data = base + 0xC80;
  memory.WriteU64(cas_pair_data, 7);
  memory.WriteU64(cas_pair_data + 8, 8);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x48207C82u,  // casp x0,x1,x2,x3,[x4]
                                 0xF9001080u,  // str x0,[x4,#32]
                                 0xF9001481u,  // str x1,[x4,#40]
                                 0xF9400085u,  // ldr x5,[x4]
                                 0xAA0503E0u,  // mov x0,x5
                                 0xD65F03C0u,  // ret
                             }),
                "CASP pair fixture written");
  A64CallResult casp =
      cpu.Call(base, {7, 8, 9, 10, cas_pair_data});
  uint64_t cas_pair_first = 0;
  uint64_t cas_pair_second = 0;
  uint64_t cas_pair_old_a = 0;
  uint64_t cas_pair_old_b = 0;
  memory.ReadU64(cas_pair_data, &cas_pair_first);
  memory.ReadU64(cas_pair_data + 8, &cas_pair_second);
  memory.ReadU64(cas_pair_data + 32, &cas_pair_old_a);
  memory.ReadU64(cas_pair_data + 40, &cas_pair_old_b);
  if (!casp.ok || casp.value != 9 || cas_pair_old_a != 7 ||
      cas_pair_old_b != 8 || cas_pair_first != 9 ||
      cas_pair_second != 10) {
    std::cerr << "casp: ok=" << casp.ok << " value=" << casp.value
              << " old0=0x" << std::hex << cas_pair_old_a
              << " old1=0x" << cas_pair_old_b
              << " memory0=0x" << cas_pair_first
              << " memory1=0x" << cas_pair_second << std::dec
              << " error=" << casp.error << "\n";
  }
  pass &= Check(casp.ok && casp.value == 9 && cas_pair_old_a == 7 &&
                    cas_pair_old_b == 8 && cas_pair_first == 9 &&
                    cas_pair_second == 10,
                "CASP compares and exchanges a register pair atomically");

  memory.WriteU32(atomic_data, 7);
  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800061u, // mov w1, #3
                                 0xB8210002u, // ldadd w1, w2, [x0]
                                 0xB9400000u, // ldr w0, [x0]
                                 0xD65F03C0u, // ret
                             }),
                "atomic add fixture written");
  A64CallResult ldadd = cpu.Call(base, {atomic_data});
  memory.ReadU32(atomic_data, &atomic_value);
  if (!ldadd.ok || ldadd.value != 10 || cpu.context().x[2] != 7 ||
      atomic_value != 10) {
    std::cerr << "ldadd: ok=" << ldadd.ok << " value=" << ldadd.value
              << " old=0x" << std::hex << cpu.context().x[2] << " memory=0x"
              << atomic_value << std::dec << " error=" << ldadd.error << "\n";
  }
  pass &= Check(ldadd.ok && ldadd.value == 10 && cpu.context().x[2] == 7 &&
                    atomic_value == 10,
                "LDADD atomically adds and returns the previous value");

#if defined(__aarch64__)
  const uintptr_t native_atomic_data = base + 0xB80;
  const uintptr_t native_atomic_base = base + 0x740;
  memory.WriteU32(native_atomic_data, 7);
  pass &= Check(WriteProgram(&memory, native_atomic_base,
                             {
                                 0x52800061u,  // mov w1, #3
                                 0xB8210002u,  // ldadd w1, w2, [x0]
                                 0xB9400000u,  // ldr w0, [x0]
                                 0xD65F03C0u,  // ret
                             }),
                "native atomic boundary fixture written");
  const uint64_t atomic_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_atomic = cpu.Call(native_atomic_base, {native_atomic_data});
  SetA64JitEnabled(false);
  uint32_t native_atomic_value = 0;
  memory.ReadU32(native_atomic_data, &native_atomic_value);
  pass &= Check(native_atomic.ok && native_atomic.value == 10 &&
                    cpu.context().x[2] == 7 &&
                    native_atomic_value == 10 &&
                    A64JitInstructionCount() - atomic_instructions_before == 3,
                "JIT routes LSE atomics through the shared atomic runtime");
#endif

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800081u, // mov w1, #4
                                 0xB8218002u, // swp w1, w2, [x0]
                                 0xB9400000u, // ldr w0, [x0]
                                 0xD65F03C0u, // ret
                             }),
                "atomic swap fixture written");
  A64CallResult swp = cpu.Call(base, {atomic_data});
  memory.ReadU32(atomic_data, &atomic_value);
  if (!swp.ok || swp.value != 4 || cpu.context().x[2] != 10 ||
      atomic_value != 4) {
    std::cerr << "swp: ok=" << swp.ok << " value=" << swp.value << " old=0x"
              << std::hex << cpu.context().x[2] << " memory=0x" << atomic_value
              << std::dec << " error=" << swp.error << "\n";
  }
  pass &= Check(swp.ok && swp.value == 4 && cpu.context().x[2] == 10 &&
                    atomic_value == 4,
                "SWP atomically exchanges memory and returns the old value");

  pass &= Check(WriteProgram(&memory, base,
                             {
                                 0x52800020u, // mov w0, #1
                                 0xD65F03C0u, // ret
                             }),
                "SMC fixture written");
  A64CallResult before_smc = cpu.Call(base, {});
  const uint64_t smc_epoch = memory.CodeEpoch();
  memory.WriteU32(base, 0x52800040u); // mov w0, #2
  A64CallResult after_smc = cpu.Call(base, {});
  pass &= Check(
      before_smc.ok && before_smc.value == 1 && after_smc.ok &&
          after_smc.value == 2 && memory.CodeEpoch() > smc_epoch &&
          memory.CodeEpochFor(base) == memory.CodeEpoch(),
      "Guest code writes advance the code epoch and refetch instructions");

  const uintptr_t code_cache_probe = base + 0xE80;
  pass &= Check(WriteProgram(&memory, code_cache_probe,
                             {
                                 0x52805940u,  // mov w0, #714
                                 0xD65F03C0u,  // ret
                             }),
                "JIT code-cache lifetime fixture written");
  const uint64_t blocks_before_lifetime = A64JitCompiledBlockCount();
  bool cache_lifetime_ok = false;
  {
    A64ThreadContext cache_context;
    A64Cpu cache_cpu(memory, cache_context,
                     [](uint64_t, A64Cpu&, std::string*) { return true; });
    std::string cache_error;
    cache_lifetime_ok = cache_cpu.SetStack(
        reinterpret_cast<uintptr_t>(stack), 0x10000, &cache_error);
    SetA64JitEnabled(true);
    A64CallResult cached = cache_cpu.Call(code_cache_probe, {});
    SetA64JitEnabled(false);
    cache_lifetime_ok &= cached.ok && cached.value == 714;
  }
  pass &= Check(cache_lifetime_ok &&
                    A64JitCompiledBlockCount() == blocks_before_lifetime,
                "JIT code-cache mappings are released with the CPU instance");

  constexpr size_t kJitBlockLimit = kA64JitNativeBlockLimit;
  constexpr size_t kCapacityProbeBlocks = kJitBlockLimit + 88;
  void* capacity_code = memory.Reserve(
      0x4000, PROT_READ | PROT_WRITE, "jit-capacity-code", &error);
  pass &= Check(capacity_code != nullptr, "JIT capacity code reserved");
  bool capacity_ok = capacity_code != nullptr;
  uint64_t capacity_peak = 0;
  const uint64_t blocks_before_capacity = A64JitCompiledBlockCount();
  if (capacity_code != nullptr) {
    const uintptr_t capacity_base =
        reinterpret_cast<uintptr_t>(capacity_code);
    capacity_ok =
        WriteProgram(&memory, capacity_base,
                     std::vector<uint32_t>(kCapacityProbeBlocks,
                                           0xD65F03C0u));
    A64ThreadContext capacity_context;
    A64Cpu capacity_cpu(
        memory, capacity_context,
        [](uint64_t, A64Cpu&, std::string*) { return true; });
    std::string capacity_error;
    capacity_ok &=
        capacity_cpu.SetStack(reinterpret_cast<uintptr_t>(stack), 0x10000,
                              &capacity_error);
    SetA64JitEnabled(true);
    for (size_t index = 0; capacity_ok && index < kCapacityProbeBlocks;
         ++index) {
      A64CallResult result = capacity_cpu.Call(capacity_base + index * 4, {});
      capacity_ok &= result.ok;
    }
    capacity_peak =
        A64JitCompiledBlockCount() - blocks_before_capacity;
    SetA64JitEnabled(false);
  }
  pass &= Check(capacity_ok && capacity_peak == kJitBlockLimit &&
                    A64JitCompiledBlockCount() == blocks_before_capacity,
                "JIT code cache enforces its configured block capacity");

  const uint64_t jit_fallbacks_before = A64JitFallbackCount();
  pass &= Check(WriteProgram(&memory, base, {0xFFFFFFFFu}),
                "native unknown instruction buffer written");
  SetA64JitEnabled(true);
  A64CallResult jit_invalid = cpu.Call(base, {}, 16);
  SetA64JitEnabled(false);
  pass &= Check(!jit_invalid.ok &&
                    A64JitFallbackCount() > jit_fallbacks_before &&
                    A64JitLastUnsupportedPc() == base &&
                    A64JitLastUnsupportedInstruction() == 0xFFFFFFFFu,
                "JIT records unknown opcode fallback diagnostics");

  pass &= Check(WriteProgram(&memory, base, {0xFFFFFFFFu}),
                "invalid instruction buffer written");
  A64CallResult invalid = cpu.Call(base, {}, 16);
  pass &=
      Check(!invalid.ok, "unknown instruction fails instead of host fallback");
  return pass ? 0 : 1;
}
