#include <sys/mman.h>

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "nativevm/a64_cpu.h"

namespace {

bool Check(bool condition, const std::string &message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

bool WriteProgram(dexvm::nativevm::GuestAddressSpace *memory, uintptr_t base,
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
  using namespace dexvm::nativevm;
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
  SetA64JitEnabled(true);
  A64CallResult native_control = cpu.Call(native_control_base, {});
  SetA64JitEnabled(false);
  const uint64_t native_instruction_delta =
      A64JitInstructionCount() - native_instructions_before;
  pass &= Check(native_control.ok && native_control.value == 711 &&
                    native_instruction_delta == 18,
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
                    A64JitInstructionCount() - fpcr_instructions_before == 3,
                "JIT synchronizes FPCR with both host state and context");

  const uintptr_t native_tpidr_base = base + 0x500;
  pass &= Check(WriteProgram(&memory, native_tpidr_base,
                             {
                                 0xD51BD040u,  // msr tpidr_el0, x0
                                 0xD53BD040u,  // mrs x0, tpidr_el0
                                 0xD65F03C0u,  // ret
                             }),
                "native TPIDR_EL0 round-trip fixture written");
  const uint64_t tpidr_instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  A64CallResult native_tpidr =
      cpu.Call(native_tpidr_base, {0x1122334455667788ULL});
  SetA64JitEnabled(false);
  pass &= Check(native_tpidr.ok &&
                    native_tpidr.value == 0x1122334455667788ULL &&
                    A64JitInstructionCount() - tpidr_instructions_before == 3,
                "JIT round-trips the Guest TPIDR_EL0 context field");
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
  pass &= Check(cas.ok && cas.value == 9 && cpu.context().x[2] == 7 &&
                    atomic_value == 9,
                "CAS exchanges memory and returns the previous value");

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

  pass &= Check(WriteProgram(&memory, base, {0xFFFFFFFFu}),
                "invalid instruction buffer written");
  A64CallResult invalid = cpu.Call(base, {}, 16);
  pass &=
      Check(!invalid.ok, "unknown instruction fails instead of host fallback");
  return pass ? 0 : 1;
}
