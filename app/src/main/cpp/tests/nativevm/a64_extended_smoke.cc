#include <sys/mman.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "nativevm/a64_cpu.h"

namespace {

using dexvm::nativevm::A64CallResult;
using dexvm::nativevm::A64Cpu;
using dexvm::nativevm::A64FaultKind;
using dexvm::nativevm::A64ThreadContext;
using dexvm::nativevm::GuestAddressSpace;

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

uint64_t DoubleBits(double value) {
  uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

float BitsFloat(uint32_t bits) {
  float value = 0;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

bool WriteProgram(GuestAddressSpace& memory, uintptr_t base,
                  const std::vector<uint32_t>& instructions) {
  for (size_t index = 0; index < instructions.size(); ++index) {
    if (!memory.WriteU32(base + index * sizeof(uint32_t),
                         instructions[index])) {
      return false;
    }
  }
  return true;
}

A64CallResult Run(A64Cpu& cpu, GuestAddressSpace& memory, uintptr_t base,
                  const std::vector<uint32_t>& instructions,
                  const std::vector<uint64_t>& arguments = {}) {
  if (!WriteProgram(memory, base, instructions)) return {};
  return cpu.Call(base, arguments, 10000);
}

bool TestCarryChain(A64Cpu& cpu, GuestAddressSpace& memory, uintptr_t base) {
  bool pass = true;
  const uint64_t random_values[] = {
      0, 1, 2, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x7FFFFFFFFFFFFFFFULL,
      0x8000000000000000ULL, 0xFFFFFFFFFFFFFFFEULL, 0xFFFFFFFFFFFFFFFFULL,
  };
  for (uint64_t left : random_values) {
    for (uint64_t right : random_values) {
      for (uint64_t carry : {0ULL, 1ULL}) {
        const uint64_t nzcv = carry << 29;
        const unsigned __int128 sum =
            static_cast<unsigned __int128>(left) + right + carry;
        A64CallResult adc = Run(cpu, memory, base,
                                {
                                    0xD51B4203u,  // msr nzcv, x3
                                    0x9A020020u,  // adc x0, x1, x2
                                    0xD65F03C0u,  // ret
                                },
                                {0, left, right, nzcv});
        pass &= adc.ok && adc.value == static_cast<uint64_t>(sum);

        A64CallResult adcs = Run(cpu, memory, base,
                                 {
                                     0xD51B4203u,  // msr nzcv, x3
                                     0xBA020020u,  // adcs x0, x1, x2
                                     0xD65F03C0u,  // ret
                                 },
                                 {0, left, right, nzcv});
        const bool expected_carry = sum > UINT64_MAX;
        const bool expected_overflow =
            ((~(left ^ right)) & (left ^ static_cast<uint64_t>(sum)) &
             (uint64_t{1} << 63)) != 0;
        pass &= adcs.ok && adcs.value == static_cast<uint64_t>(sum) &&
                ((cpu.context().nzcv >> 1) & 1u) == expected_carry &&
                (cpu.context().nzcv & 1u) == expected_overflow;

        const unsigned __int128 effective =
            static_cast<unsigned __int128>(right) + (1u - carry);
        const uint64_t difference =
            static_cast<uint64_t>(static_cast<unsigned __int128>(left) -
                                  effective);
        A64CallResult sbc = Run(cpu, memory, base,
                                {
                                    0xD51B4203u,  // msr nzcv, x3
                                    0xDA020020u,  // sbc x0, x1, x2
                                    0xD65F03C0u,  // ret
                                },
                                {0, left, right, nzcv});
        pass &= sbc.ok && sbc.value == difference;

        A64CallResult sbcs = Run(cpu, memory, base,
                                 {
                                     0xD51B4203u,  // msr nzcv, x3
                                     0xFA020020u,  // sbcs x0, x1, x2
                                     0xD65F03C0u,  // ret
                                 },
                                 {0, left, right, nzcv});
        const bool borrow = static_cast<unsigned __int128>(left) < effective;
        const bool expected_overflow_sub =
            ((left ^ right) & (left ^ difference) &
             (uint64_t{1} << 63)) != 0;
        pass &= sbcs.ok && sbcs.value == difference &&
                ((cpu.context().nzcv >> 1) & 1u) == !borrow &&
                (cpu.context().nzcv & 1u) == expected_overflow_sub;
      }
    }
  }
  return Check(pass, "ADC/ADCS/SBC/SBCS match carry-chain boundaries");
}

bool TestSystemRegisters(A64Cpu& cpu, GuestAddressSpace& memory,
                         uintptr_t base) {
  bool pass = true;
  cpu.context().nzcv = 0xAu;
  A64CallResult nzcv = Run(cpu, memory, base,
                           {
                               0xD53B4200u,  // mrs x0, nzcv
                               0xD65F03C0u,  // ret
                           });
  pass &= nzcv.ok && nzcv.value == 0xA0000000ULL;

  A64CallResult fpcr_write =
      Run(cpu, memory, base,
          {
              0xD51B4400u,  // msr fpcr, x0
              0xD53B4400u,  // mrs x0, fpcr
              0xD65F03C0u,  // ret
          },
          {0x00C00900u});
  pass &= fpcr_write.ok && fpcr_write.value == 0x00C00900ULL &&
          cpu.context().fpcr == 0x00C00900u;

  A64CallResult tpidrro = Run(cpu, memory, base,
                              {
                                  0xD53BD060u,  // mrs x0, tpidrro_el0
                                  0xD65F03C0u,  // ret
                              });
  cpu.context().tpidrro_el0 = 0x1122334455667788ULL;
  tpidrro = Run(cpu, memory, base,
                {
                    0xD53BD060u,  // mrs x0, tpidrro_el0
                    0xD65F03C0u,  // ret
                });
  pass &= tpidrro.ok && tpidrro.value == 0x1122334455667788ULL;

  A64CallResult clock = Run(cpu, memory, base,
                            {
                                0xD53BE040u,  // mrs x0, cntvct_el0
                                0xD53BE020u,  // mrs x1, cntpct_el0
                                0xCB010000u,  // sub x0, x0, x1
                                0xD65F03C0u,  // ret
                            });
  A64CallResult virtual_counter = Run(cpu, memory, base,
                                      {
                                          0xD53BE040u,  // mrs x0, cntvct_el0
                                          0xD65F03C0u,
                                      });
  A64CallResult physical_counter = Run(cpu, memory, base,
                                       {
                                           0xD53BE020u,  // mrs x0, cntpct_el0
                                           0xD65F03C0u,
                                       });
  if (!clock.ok || !virtual_counter.ok || !physical_counter.ok ||
      virtual_counter.value < 1000000 || physical_counter.value < 1000000) {
    std::cerr << "clock: ok=" << clock.ok << " value=0x" << std::hex
              << clock.value << " virtual=0x" << virtual_counter.value
              << " physical=0x" << physical_counter.value << std::dec
              << " error=" << clock.error << "\n";
  }
  pass &= clock.ok && virtual_counter.ok && physical_counter.ok &&
          virtual_counter.value >= 1000000 && physical_counter.value >= 1000000;

  A64CallResult midr = Run(cpu, memory, base,
                           {
                               0xD5380000u,  // mrs x0, midr_el1
                               0xD65F03C0u,  // ret
                           });
  if (!midr.ok || midr.value != 0x410FD034ULL) {
    std::cerr << "midr: ok=" << midr.ok << " value=0x" << std::hex
              << midr.value << std::dec << " error=" << midr.error << "\n";
  }
  pass &= midr.ok && midr.value == 0x410FD034ULL;
  return Check(pass, "FPCR/NZCV/TLS/clock/identification registers round-trip");
}

bool TestCrc32(A64Cpu& cpu, GuestAddressSpace& memory, uintptr_t base) {
  bool pass = true;
  const uint32_t instructions[] = {
      0x1AC24020u,  // crc32b w0, w1, w2
      0x1AC24420u,  // crc32h w0, w1, w2
      0x1AC24820u,  // crc32w w0, w1, w2
      0x9AC24C20u,  // crc32x w0, w1, x2
      0x1AC25020u,  // crc32cb w0, w1, w2
  };
  for (uint32_t instruction : instructions) {
    A64CallResult result = Run(cpu, memory, base,
                               {
                                   instruction,
                                   0xD65F03C0u,
                               },
                               {0, 1, 0, 0});
    pass &= result.ok && result.value != 0;
  }
  A64CallResult known = Run(cpu, memory, base,
                            {
                                0x1AC24020u,  // crc32b w0, w1, w2
                                0xD65F03C0u,
                            },
                            {0, 1, 0, 0});
  pass &= known.ok && known.value == 0x77073096u;
  A64CallResult castagnoli = Run(cpu, memory, base,
                                 {
                                     0x1AC25020u,  // crc32cb w0, w1, w2
                                     0xD65F03C0u,
                                 },
                                 {0, 1, 0, 0});
  pass &= castagnoli.ok && castagnoli.value != known.value;
  if (!known.ok || known.value != 0x77073096u ||
      !castagnoli.ok || castagnoli.value == known.value) {
    std::cerr << "crc: known=0x" << std::hex << known.value
              << " castagnoli=0x" << castagnoli.value << std::dec
              << " known_error=" << known.error
              << " castagnoli_error=" << castagnoli.error << "\n";
  }
  return Check(pass, "CRC32/CRC32C execute all supported source widths");
}

bool TestScalarFloatingPoint(A64Cpu& cpu, GuestAddressSpace& memory,
                             uintptr_t base) {
  bool pass = true;
  cpu.context().fpcr = 0;
  cpu.context().fpsr = 0;
  cpu.context().vector[1][0] = 0;
  cpu.context().vector[1][1] = 0;
  cpu.context().vector[1][2] = 0;
  cpu.context().vector[1][3] = 0;
  const double exact = -9223372036854775808.0;
  const uint64_t exact_bits = DoubleBits(exact);
  std::memcpy(cpu.context().vector[1], &exact_bits, sizeof(exact_bits));
  A64CallResult min_conversion = Run(cpu, memory, base,
                                     {
                                         0x9E780020u,  // fcvtzs x0, d1
                                         0xD65F03C0u,
                                     });
  const bool min_ok =
      min_conversion.ok && min_conversion.value == 0x8000000000000000ULL &&
      (cpu.context().fpsr & 0x1Fu) == 0;
  pass &= min_ok;
  if (!min_conversion.ok || min_conversion.value != 0x8000000000000000ULL ||
      (cpu.context().fpsr & 0x1Fu) != 0) {
    std::cerr << "min conversion: ok=" << min_conversion.ok << " value=0x"
              << std::hex << min_conversion.value << " fpsr=0x"
              << cpu.context().fpsr << std::dec
              << " error=" << min_conversion.error << "\n";
  }

  const double overflow = 9223372036854775808.0;
  const uint64_t overflow_bits = DoubleBits(overflow);
  std::memcpy(cpu.context().vector[1], &overflow_bits, sizeof(overflow_bits));
  cpu.context().fpsr = 0;
  A64CallResult signed_overflow = Run(cpu, memory, base,
                                      {
                                          0x9E780020u,  // fcvtzs x0, d1
                                          0xD65F03C0u,
                                      });
  const bool overflow_ok =
      signed_overflow.ok &&
      signed_overflow.value == 0x7FFFFFFFFFFFFFFFULL &&
      (cpu.context().fpsr & 0x14u) == 0x14u;
  pass &= overflow_ok;
  if (!signed_overflow.ok ||
      signed_overflow.value != 0x7FFFFFFFFFFFFFFFULL ||
      (cpu.context().fpsr & 0x14u) != 0x14u) {
    std::cerr << "signed overflow: ok=" << signed_overflow.ok << " value=0x"
              << std::hex << signed_overflow.value << " fpsr=0x"
              << cpu.context().fpsr << std::dec
              << " error=" << signed_overflow.error << "\n";
  }

  const uint64_t nan_bits = 0x7FF8000000000000ULL;
  std::memcpy(cpu.context().vector[1], &nan_bits, sizeof(nan_bits));
  cpu.context().fpsr = 0;
  A64CallResult nan_conversion = Run(cpu, memory, base,
                                     {
                                         0x9E780020u,  // fcvtzs x0, d1
                                         0xD65F03C0u,
                                     },
                                     {0x1234});
  const bool nan_ok = nan_conversion.ok && nan_conversion.value == 0 &&
                      (cpu.context().fpsr & 1u) != 0;
  pass &= nan_ok;
  if (!nan_conversion.ok || nan_conversion.value != 0 ||
      (cpu.context().fpsr & 1u) == 0) {
    std::cerr << "nan conversion: ok=" << nan_conversion.ok << " value=0x"
              << std::hex << nan_conversion.value << " fpsr=0x"
              << cpu.context().fpsr << std::dec
              << " error=" << nan_conversion.error << "\n";
  }

  cpu.context().fpcr = 0x100u;
  A64CallResult trapped = Run(cpu, memory, base,
                              {
                                  0xD51B4402u,  // msr fpcr, x2
                                  0x9E780020u,  // fcvtzs x0, d1
                                  0xD65F03C0u,
                              },
                              {0x1234, 0, 0x100});
  const bool trap_ok = !trapped.ok &&
                       cpu.LastFault() == A64FaultKind::kFpe &&
                       cpu.context().x[0] == 0x1234;
  pass &= trap_ok;
  if (trapped.ok || cpu.LastFault() != A64FaultKind::kFpe ||
      cpu.context().x[0] != 0x1234) {
    std::cerr << "fpe: ok=" << trapped.ok << " fault="
              << static_cast<int>(cpu.LastFault()) << " x0=0x" << std::hex
              << cpu.context().x[0] << std::dec << " error=" << trapped.error
              << "\n";
  }

  cpu.context().fpcr = 0;
  std::memcpy(cpu.context().vector[1], &overflow_bits, sizeof(overflow_bits));
  A64CallResult round = Run(cpu, memory, base,
                            {
                                0x1E664020u,  // frinta d0, d1
                                0x9E660000u,  // fmov x0, d0
                                0xD65F03C0u,
                            });
  const bool round_ok = round.ok && round.value == overflow_bits;
  pass &= round_ok;
  if (!round.ok || round.value != overflow_bits) {
    std::cerr << "round: ok=" << round.ok << " value=0x" << std::hex
              << round.value << " expected=0x" << overflow_bits << std::dec
              << " error=" << round.error << "\n";
  }
  if (!pass) {
    std::cerr << "scalar FP summary: min=" << min_ok << " overflow="
              << overflow_ok << " nan=" << nan_ok << " trap=" << trap_ok
              << " round=" << round_ok << " fault="
              << static_cast<int>(cpu.LastFault()) << " x0=0x" << std::hex
              << cpu.context().x[0] << " fpsr=0x" << cpu.context().fpsr
              << std::dec << "\n";
  }
  return Check(pass,
               "scalar FP conversion boundaries, traps and FRINTA are exact");
}

bool TestVectorFloatingPoint(A64Cpu& cpu, GuestAddressSpace& memory,
                             uintptr_t base) {
  bool pass = true;
  const float left[4] = {1.5f, -2.0f, 4.0f, -8.0f};
  const float right[4] = {0.5f, 0.75f, -1.0f, 2.0f};
  std::memcpy(cpu.context().vector[1], left, sizeof(left));
  std::memcpy(cpu.context().vector[2], right, sizeof(right));
  A64CallResult fadd = Run(cpu, memory, base,
                           {
                               0x4E22D420u,  // fadd v0.4s
                               0xD65F03C0u,
                           });
  bool fadd_result = fadd.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    fadd_result &= BitsFloat(bits) == left[lane] + right[lane];
  }
  A64CallResult fsub = Run(cpu, memory, base,
                           {
                               0x4EA2D420u,  // fsub v0.4s
                               0xD65F03C0u,
                           });
  bool fsub_result = fsub.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    fsub_result &= BitsFloat(bits) == left[lane] - right[lane];
  }
  A64CallResult fabd = Run(cpu, memory, base,
                           {
                               0x6EA2D420u,  // fabd v0.4s
                               0xD65F03C0u,
                           });
  bool fabd_result = fabd.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    fabd_result &= BitsFloat(bits) == std::fabs(left[lane] - right[lane]);
  }
  pass &= fadd_result && fsub_result && fabd_result;
  if (!fadd_result || !fsub_result || !fabd_result) {
    std::cerr << "vector fp: fadd=" << fadd_result
              << " fsub=" << fsub_result << " fabd=" << fabd_result
              << " fadd_error=" << fadd.error
              << " fsub_error=" << fsub.error
              << " fabd_error=" << fabd.error << "\n";
  }

  cpu.context().vector[1][0] = 0xFF;
  cpu.context().vector[1][1] = 0xFF;
  cpu.context().vector[1][2] = 0xFF;
  cpu.context().vector[1][3] = 0x7F;
  std::memcpy(cpu.context().vector[2], right, sizeof(right));
  A64CallResult maxnm = Run(cpu, memory, base,
                            {
                                0x4E22C420u,  // fmaxnm v0.4s
                                0xD65F03C0u,
                            });
  uint32_t maxnm_lane = 0;
  std::memcpy(&maxnm_lane, cpu.context().vector[0], 4);
  pass &= maxnm.ok && BitsFloat(maxnm_lane) == right[0];
  A64CallResult compare = Run(cpu, memory, base,
                              {
                                  0x6E22E420u,  // fcmgt v0.4s
                                  0xD65F03C0u,
                              });
  uint32_t compare_lane = 0;
  std::memcpy(&compare_lane, cpu.context().vector[0], 4);
  pass &= compare.ok && compare_lane == 0;
  if (!maxnm.ok || BitsFloat(maxnm_lane) != right[0] ||
      !compare.ok || compare_lane != 0) {
    std::cerr << "vector fp cmp: maxnm_ok=" << maxnm.ok
              << " maxnm=0x" << std::hex << maxnm_lane
              << " compare_ok=" << compare.ok << " compare=0x"
              << compare_lane << std::dec << " maxnm_error=" << maxnm.error
              << " compare_error=" << compare.error << "\n";
  }

  const float sqrt_values[4] = {4.0f, 9.0f, 16.0f, 25.0f};
  std::memcpy(cpu.context().vector[1], sqrt_values, sizeof(sqrt_values));
  A64CallResult sqrt = Run(cpu, memory, base,
                           {
                               0x6EA1F820u,  // fsqrt v0.4s, v1.4s
                               0xD65F03C0u,
                           });
  bool sqrt_ok = sqrt.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    sqrt_ok &= BitsFloat(bits) == std::sqrt(sqrt_values[lane]);
  }
  pass &= sqrt_ok;
  if (!sqrt_ok) {
    std::cerr << "vector sqrt: ok=" << sqrt.ok << " error=" << sqrt.error
              << "\n";
  }
  const uint16_t half_left[8] = {0x3C00u, 0x4000u, 0x3800u, 0x3C00u,
                                 0x3C00u, 0x3C00u, 0x3C00u, 0x3C00u};
  const uint16_t half_right[8] = {0x4000u, 0x4000u, 0x3800u, 0x3C00u,
                                  0x3C00u, 0x3C00u, 0x3C00u, 0x3C00u};
  std::memcpy(cpu.context().vector[1], half_left, sizeof(half_left));
  std::memcpy(cpu.context().vector[2], half_right, sizeof(half_right));
  A64CallResult half_add = Run(cpu, memory, base,
                               {
                                   0x4E421420u,  // fadd v0.8h
                                   0xD65F03C0u,
                               });
  uint16_t half_sum = 0;
  std::memcpy(&half_sum, cpu.context().vector[0], sizeof(half_sum));
  pass &= half_add.ok && half_sum == 0x4200u;
  if (!half_add.ok || half_sum != 0x4200u) {
    std::cerr << "half add: ok=" << half_add.ok << " lane=0x" << std::hex
              << half_sum << std::dec << " error=" << half_add.error << "\n";
  }

  const int32_t converted_source[4] = {1, -2, 100, -1000};
  std::memcpy(cpu.context().vector[1], converted_source,
              sizeof(converted_source));
  A64CallResult int_to_float = Run(cpu, memory, base,
                                   {
                                       0x4E21D820u,  // scvtf v0.4s, v1.4s
                                       0xD65F03C0u,
                                   });
  bool int_to_float_ok = int_to_float.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    int_to_float_ok &=
        BitsFloat(bits) == static_cast<float>(converted_source[lane]);
  }
  std::memcpy(cpu.context().vector[1], cpu.context().vector[0], 16);
  A64CallResult float_to_int = Run(cpu, memory, base,
                                   {
                                       0x4EA1B820u,  // fcvtzs v0.4s, v1.4s
                                       0xD65F03C0u,
                                   });
  bool float_to_int_ok = float_to_int.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    int32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    float_to_int_ok &= value == converted_source[lane];
  }
  pass &= int_to_float_ok && float_to_int_ok;
  if (!int_to_float_ok || !float_to_int_ok) {
    std::cerr << "vector conversion: int_to_float=" << int_to_float_ok
              << " float_to_int=" << float_to_int_ok
              << " int_error=" << int_to_float.error
              << " float_error=" << float_to_int.error << "\n";
  }

  const float narrow_source[4] = {1.0f, 2.0f, 3.0f, 4.0f};
  std::memcpy(cpu.context().vector[1], narrow_source, sizeof(narrow_source));
  A64CallResult narrow = Run(cpu, memory, base,
                             {
                                 0x0E216820u,  // fcvtn v0.4h, v1.4s
                                 0xD65F03C0u,
                             });
  const uint16_t expected_half[4] = {0x3C00u, 0x4000u, 0x4200u, 0x4400u};
  bool narrow_ok = narrow.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint16_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 2, 2);
    narrow_ok &= value == expected_half[lane];
  }
  std::memcpy(cpu.context().vector[1], cpu.context().vector[0], 16);
  A64CallResult widen = Run(cpu, memory, base,
                            {
                                0x0E217820u,  // fcvtl v0.4s, v1.4h
                                0xD65F03C0u,
                            });
  bool widen_ok = widen.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    widen_ok &= BitsFloat(bits) == narrow_source[lane];
  }
  pass &= narrow_ok && widen_ok;
  return Check(pass,
               "vector S/D/H FP arithmetic and integer conversions are exact");
}

bool TestStructuredMemory(A64Cpu& cpu, GuestAddressSpace& memory,
                          uintptr_t base) {
  bool pass = true;
  const uintptr_t data = base + 0x800;
  for (size_t lane = 0; lane < 4; ++lane) {
    memory.WriteU32(data + lane * 4, static_cast<uint32_t>(10 + lane));
    memory.WriteU32(data + 16 + lane * 4, static_cast<uint32_t>(20 + lane));
  }
  A64CallResult load_two = Run(cpu, memory, base,
                               {
                                   0x4C40A800u,  // ld1 {v0.4s, v1.4s}, [x0]
                                   0xD65F03C0u,
                               },
                               {data});
  bool load_two_ok = load_two.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t first = 0;
    uint32_t second = 0;
    std::memcpy(&first, cpu.context().vector[0] + lane * 4, 4);
    std::memcpy(&second, cpu.context().vector[1] + lane * 4, 4);
    load_two_ok &= first == 10 + lane && second == 20 + lane;
  }
  pass &= load_two_ok;

  const uintptr_t interleaved = base + 0xA00;
  for (size_t lane = 0; lane < 4; ++lane) {
    memory.WriteU32(interleaved + lane * 8,
                    static_cast<uint32_t>(lane * 2));
    memory.WriteU32(interleaved + lane * 8 + 4,
                    static_cast<uint32_t>(lane * 2 + 1));
  }
  A64CallResult ld2 = Run(cpu, memory, base,
                          {
                              0x4C408800u,  // ld2 {v0.4s, v1.4s}, [x0]
                              0xD65F03C0u,
                          },
                          {interleaved});
  bool ld2_ok = ld2.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t first = 0;
    uint32_t second = 0;
    std::memcpy(&first, cpu.context().vector[0] + lane * 4, 4);
    std::memcpy(&second, cpu.context().vector[1] + lane * 4, 4);
    ld2_ok &= first == lane * 2 && second == lane * 2 + 1;
  }
  pass &= ld2_ok;

  const uintptr_t store = base + 0xC00;
  A64CallResult st2 = Run(cpu, memory, base,
                          {
                              0x4C008800u,  // st2 {v0.4s, v1.4s}, [x0]
                              0xD65F03C0u,
                          },
                          {store});
  bool st2_ok = st2.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t first = 0;
    uint32_t second = 0;
    memory.ReadU32(store + lane * 8, &first);
    memory.ReadU32(store + lane * 8 + 4, &second);
    st2_ok &= first == lane * 2 && second == lane * 2 + 1;
  }
  pass &= st2_ok;

  const uintptr_t post = base + 0xE00;
  A64CallResult post_index = Run(cpu, memory, base,
                                 {
                                     0x4C9FA800u,  // st1 {v0.4s,v1.4s}, [x0], #32
                                     0xD65F03C0u,
                                 },
                                 {post});
  pass &= post_index.ok && post_index.value == post + 32;

  const uintptr_t replicated = base + 0xD00;
  memory.WriteU32(replicated, 0x11223344u);
  A64CallResult ld1r = Run(cpu, memory, base,
                           {
                               0x4DC8C800u,  // ld1r {v0.4s}, [x0]
                               0xD65F03C0u,
                           },
                           {replicated});
  bool ld1r_ok = ld1r.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    ld1r_ok &= value == 0x11223344u;
  }
  pass &= ld1r_ok;

  memory.WriteU32(replicated, 0x55667788u);
  memory.WriteU32(replicated + 4, 0x99AABBCCu);
  A64CallResult ld2r = Run(cpu, memory, base,
                           {
                               0x4D60C800u,  // ld2r {v0.4s,v1.4s}, [x0]
                               0xD65F03C0u,
                           },
                           {replicated});
  bool ld2r_ok = ld2r.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t first = 0;
    uint32_t second = 0;
    std::memcpy(&first, cpu.context().vector[0] + lane * 4, 4);
    std::memcpy(&second, cpu.context().vector[1] + lane * 4, 4);
    ld2r_ok &= first == 0x55667788u && second == 0x99AABBCCu;
  }
  pass &= ld2r_ok;

  const uintptr_t lane_data = base + 0xF00;
  memory.WriteU32(lane_data, 0x11111111u);
  memory.WriteU32(lane_data + 4, 0x22222222u);
  for (size_t lane = 0; lane < 4; ++lane) {
    const uint32_t sentinel = static_cast<uint32_t>(0xA0000000u + lane);
    std::memcpy(cpu.context().vector[0] + lane * 4, &sentinel, 4);
    std::memcpy(cpu.context().vector[1] + lane * 4, &sentinel, 4);
  }
  A64CallResult lane_load = Run(cpu, memory, base,
                                {
                                    0x0D609000u,  // ld2 {v0.s,v1.s}[1], [x0]
                                    0xD65F03C0u,
                                },
                                {lane_data});
  uint32_t lane0 = 0;
  uint32_t lane1 = 0;
  uint32_t preserved = 0;
  std::memcpy(&lane0, cpu.context().vector[0] + 4, 4);
  std::memcpy(&lane1, cpu.context().vector[1] + 4, 4);
  std::memcpy(&preserved, cpu.context().vector[0], 4);
  pass &= lane_load.ok && lane0 == 0x11111111u &&
          lane1 == 0x22222222u && preserved == 0xA0000000u;
  if (!lane_load.ok || lane0 != 0x11111111u || lane1 != 0x22222222u ||
      preserved != 0xA0000000u) {
    std::cerr << "lane load: ok=" << lane_load.ok << " lane0=0x" << std::hex
              << lane0 << " lane1=0x" << lane1 << " preserved=0x" << preserved
              << std::dec << " error=" << lane_load.error << "\n";
  }
  cpu.context().vector[0][8] = 0x78;
  cpu.context().vector[0][9] = 0x56;
  cpu.context().vector[0][10] = 0x34;
  cpu.context().vector[0][11] = 0x12;
  A64CallResult lane_store = Run(cpu, memory, base,
                                 {
                                     0x4D008000u,  // st1 {v0.s}[2], [x0]
                                     0xD65F03C0u,
                                 },
                                 {lane_data + 8});
  uint32_t lane_stored = 0;
  memory.ReadU32(lane_data + 8, &lane_stored);
  pass &= lane_store.ok && lane_stored == 0x12345678u;
  if (!lane_store.ok || lane_stored != 0x12345678u) {
    std::cerr << "lane store: ok=" << lane_store.ok << " value=0x" << std::hex
              << lane_stored << std::dec
              << " error=" << lane_store.error << "\n";
  }

  const uintptr_t lane_post = base + 0xF40;
  memory.WriteU32(lane_post, 1);
  memory.WriteU32(lane_post + 4, 2);
  memory.WriteU32(lane_post + 8, 3);
  A64CallResult lane_post_index =
      Run(cpu, memory, base,
          {
              0x4DDFB000u,  // ld3 {v0.s,v1.s,v2.s}[3], [x0], #12
              0xD65F03C0u,
          },
          {lane_post});
  pass &= lane_post_index.ok && lane_post_index.value == lane_post + 12;
  if (!lane_post_index.ok || lane_post_index.value != lane_post + 12) {
    std::cerr << "lane post: ok=" << lane_post_index.ok << " value=0x"
              << std::hex << lane_post_index.value << std::dec
              << " error=" << lane_post_index.error << "\n";
  }

  const uintptr_t acquire_data = base + 0xF80;
  memory.WriteU32(acquire_data, 0x31415926u);
  A64CallResult ldar = Run(cpu, memory, base,
                           {
                               0x88DFFC20u,  // ldar w0, [x1]
                               0xD65F03C0u,
                           },
                           {0, acquire_data});
  pass &= ldar.ok && ldar.value == 0x31415926u;

  memory.WriteU32(acquire_data, 5);
  A64CallResult ldaddal = Run(cpu, memory, base,
                              {
                                  0xB8E00041u,  // ldaddal w0,w1,[x2]
                                  0xD65F03C0u,
                              },
                              {3, 0, acquire_data});
  uint32_t acquire_value = 0;
  memory.ReadU32(acquire_data, &acquire_value);
  pass &= ldaddal.ok && cpu.context().x[1] == 5 && acquire_value == 8;

  memory.WriteU32(acquire_data, 8);
  A64CallResult swpal = Run(cpu, memory, base,
                            {
                                0xB8E08041u,  // swpal w0,w1,[x2]
                                0xD65F03C0u,
                            },
                            {0x55, 0, acquire_data});
  memory.ReadU32(acquire_data, &acquire_value);
  pass &= swpal.ok && cpu.context().x[1] == 8 && acquire_value == 0x55;

  A64CallResult aligned_fault = Run(cpu, memory, base,
                                    {
                                        0x885F7C01u,  // ldxr w1, [x0]
                                        0xD65F03C0u,
                                    },
                                    {interleaved + 2});
  pass &= !aligned_fault.ok &&
          cpu.LastFault() == A64FaultKind::kAlignment;
  return Check(pass,
               "LD1/LD1R/LD2/ST1/ST2 structural access and faults work");
}

bool TestSimdInteger(A64Cpu& cpu, GuestAddressSpace& memory,
                     uintptr_t base) {
  bool pass = true;
  const uint32_t saturating_add[4] = {0xFFFFFFFFu, 7, 0x80000000u, 0};
  const uint32_t addends[4] = {1, 9, 0x80000000u, 0};
  std::memcpy(cpu.context().vector[1], saturating_add, sizeof(saturating_add));
  std::memcpy(cpu.context().vector[2], addends, sizeof(addends));
  A64CallResult uqadd = Run(cpu, memory, base,
                            {
                                0x6EA20C20u,  // uqadd v0.4s, v1.4s, v2.4s
                                0xD65F03C0u,
                            });
  bool uqadd_ok = uqadd.ok;
  const uint32_t expected_saturated[4] = {0xFFFFFFFFu, 16, 0xFFFFFFFFu, 0};
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    uqadd_ok &= value == expected_saturated[lane];
  }
  pass &= uqadd_ok && (cpu.context().fpsr & (1u << 27)) != 0;
  if (!uqadd_ok || (cpu.context().fpsr & (1u << 27)) == 0) {
    std::cerr << "uqadd: ok=" << uqadd.ok << " fpsr=0x" << std::hex
              << cpu.context().fpsr << std::dec << " lanes=";
    for (size_t lane = 0; lane < 4; ++lane) {
      uint32_t value = 0;
      std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
      std::cerr << "0x" << std::hex << value << " ";
    }
    std::cerr << std::dec << " error=" << uqadd.error << "\n";
  }

  const int32_t left[4] = {-7, 1, 100, -100};
  const int32_t right[4] = {3, 9, -50, 30};
  std::memcpy(cpu.context().vector[1], left, sizeof(left));
  std::memcpy(cpu.context().vector[2], right, sizeof(right));
  A64CallResult smax = Run(cpu, memory, base,
                           {
                               0x4EA26420u,  // smax v0.4s, v1.4s, v2.4s
                               0xD65F03C0u,
                           });
  bool smax_ok = smax.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    int32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    smax_ok &= value == std::max(left[lane], right[lane]);
  }
  pass &= smax_ok;
  if (!smax_ok) {
    std::cerr << "smax: ok=" << smax.ok << " error=" << smax.error << "\n";
  }

  const uint32_t shift_values[4] = {1, 2, 3, 4};
  std::memcpy(cpu.context().vector[1], shift_values, sizeof(shift_values));
  A64CallResult shift = Run(cpu, memory, base,
                            {
                                0x4F235420u,  // shl v0.4s, v1.4s, #3
                                0xD65F03C0u,
                            });
  bool shift_ok = shift.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    shift_ok &= value == shift_values[lane] << 3;
  }
  pass &= shift_ok;

  const uint32_t copy_source[4] = {10, 20, 30, 40};
  std::memcpy(cpu.context().vector[1], copy_source, sizeof(copy_source));
  A64CallResult dup_lane = Run(cpu, memory, base,
                               {
                                   0x4E140420u,  // dup v0.4s, v1.s[2]
                                   0xD65F03C0u,
                               });
  bool dup_lane_ok = dup_lane.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    dup_lane_ok &= value == 30;
  }
  A64CallResult umov_lane = Run(cpu, memory, base,
                                {
                                    0x0E143C20u,  // umov w0, v1.s[2]
                                    0xD65F03C0u,
                                });
  pass &= dup_lane_ok && umov_lane.ok && umov_lane.value == 30;
  if (!dup_lane_ok || !umov_lane.ok || umov_lane.value != 30) {
    std::cerr << "lane copy: dup_ok=" << dup_lane_ok
              << " umov_ok=" << umov_lane.ok << " umov=0x" << std::hex
              << umov_lane.value << std::dec << " dup_error=" << dup_lane.error
              << " umov_error=" << umov_lane.error << "\n";
  }
  cpu.context().vector[1][7] = 0xFF;
  A64CallResult smov_byte = Run(cpu, memory, base,
                                {
                                    0x0E0F2C20u,  // smov w0, v1.b[7]
                                    0xD65F03C0u,
                                });
  cpu.context().vector[1][8] = 0;
  cpu.context().vector[1][9] = 0;
  cpu.context().vector[1][10] = 0;
  cpu.context().vector[1][11] = 0x80;
  A64CallResult smov_word = Run(cpu, memory, base,
                                {
                                    0x4E142C20u,  // smov x0, v1.s[2]
                                    0xD65F03C0u,
                                });
  pass &= smov_byte.ok && smov_byte.value == 0xFFFFFFFFu &&
          smov_word.ok && smov_word.value == 0xFFFFFFFF80000000ULL;

  A64CallResult movi = Run(cpu, memory, base,
                           {
                               0x4F002620u,  // movi v0.4s,#0x11,lsl #8
                               0xD65F03C0u,
                           });
  bool movi_ok = movi.ok;
  uint32_t movi_lane = 0;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    movi_ok &= value == 0x1100u;
    movi_lane = value;
  }
  A64CallResult mvni = Run(cpu, memory, base,
                           {
                               0x6F002620u,  // mvni v0.4s,#0x11,lsl #8
                               0xD65F03C0u,
                           });
  bool mvni_ok = mvni.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    mvni_ok &= value == 0xFFFFEEFFu;
  }
  pass &= movi_ok && mvni_ok;
  if (!movi_ok || !mvni_ok) {
    std::cerr << "movi: ok=" << movi.ok << " mvni_ok=" << mvni.ok
              << " movi_error=" << movi.error
              << " mvni_error=" << mvni.error << "\n";
    std::cerr << "  movi lane=0x" << std::hex << movi_lane << std::dec
              << "\n";
    for (size_t lane = 0; lane < 4; ++lane) {
      uint32_t value = 0;
      std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
      std::cerr << "  mvni lane " << lane << "=0x" << std::hex << value
                << std::dec << "\n";
    }
  }

  const uint16_t long_shift_source[8] = {
      1, 2, 3, 4, 5, 6, 7, 8,
  };
  std::memcpy(cpu.context().vector[1], long_shift_source,
              sizeof(long_shift_source));
  A64CallResult ushll = Run(cpu, memory, base,
                            {
                                0x2F13A420u,  // ushll v0.4s,v1.4h,#3
                                0xD65F03C0u,
                            });
  bool ushll_ok = ushll.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    ushll_ok &= value == static_cast<uint32_t>(lane + 1) * 8;
  }
  A64CallResult ushll2 = Run(cpu, memory, base,
                             {
                                 0x6F13A420u,  // ushll2 v0.4s,v1.8h,#3
                                 0xD65F03C0u,
                             });
  bool ushll2_ok = ushll2.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 4, 4);
    ushll2_ok &= value == static_cast<uint32_t>(lane + 5) * 8;
  }
  const uint32_t narrow_values[4] = {0x12345678u, 0x9ABCDEF0u,
                                     0x0001FFFFu, 0x00020001u};
  std::memcpy(cpu.context().vector[1], narrow_values, sizeof(narrow_values));
  A64CallResult xtn = Run(cpu, memory, base,
                          {
                              0x0E612820u,  // xtn v0.4h,v1.4s
                              0xD65F03C0u,
                          });
  bool xtn_ok = xtn.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint16_t value = 0;
    std::memcpy(&value, cpu.context().vector[0] + lane * 2, 2);
    xtn_ok &= value == static_cast<uint16_t>(narrow_values[lane]);
  }
  pass &= ushll_ok && ushll2_ok && xtn_ok;
  if (!ushll_ok || !ushll2_ok || !xtn_ok) {
    std::cerr << "widen/narrow: ushll=" << ushll_ok
              << " ushll2=" << ushll2_ok << " xtn=" << xtn_ok
              << " ushll_error=" << ushll.error
              << " ushll2_error=" << ushll2.error
              << " xtn_error=" << xtn.error << "\n";
  }

  std::memcpy(cpu.context().vector[1], copy_source, sizeof(copy_source));
  A64CallResult addv = Run(cpu, memory, base,
                           {
                               0x4EB1B820u,  // addv s0, v1.4s
                               0xD65F03C0u,
                           });
  int32_t sum = 0;
  std::memcpy(&sum, cpu.context().vector[0], 4);
  pass &= addv.ok && sum == 100;
  if (!addv.ok || sum != 100) {
    std::cerr << "addv: ok=" << addv.ok << " sum=" << sum
              << " error=" << addv.error << "\n";
  }
  return Check(pass,
               "SIMD max/shift/widen/narrow/saturation execute lane semantics");
}

bool TestLiteralAndDcZva(A64Cpu& cpu, GuestAddressSpace& memory,
                         uintptr_t base) {
  bool pass = true;
  A64CallResult literal = Run(cpu, memory, base,
                              {
                                  0x58000040u,  // ldr x0, .+8
                                  0x14000003u,  // b .+12
                                  0x00000000u,
                                  0x11223344u,
                                  0xD65F03C0u,
                              });
  pass &= literal.ok && literal.value == 0x1122334400000000ULL;

  const uintptr_t zeroed = base + 0x700;
  for (size_t index = 0; index < 64; ++index) {
    memory.WriteU8(zeroed + index, 0xFF);
  }
  A64CallResult dc = Run(cpu, memory, base,
                         {
                             0xD50B7420u,  // dc zva, x0
                             0xD65F03C0u,
                         },
                         {zeroed});
  bool dc_ok = dc.ok;
  for (size_t index = 0; index < 64; ++index) {
    uint8_t value = 0xFF;
    memory.ReadU8(zeroed + index, &value);
    dc_ok &= value == 0;
  }
  pass &= dc_ok;
  return Check(pass, "literal load and DC ZVA execute with Guest memory");
}

}  // namespace

int main() {
  using dexvm::nativevm::A64JitInstructionCount;
  using dexvm::nativevm::SetA64JitEnabled;
  GuestAddressSpace memory;
  std::string error;
  void* code =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "extended-code", &error);
  void* stack =
      memory.Reserve(0x10000, PROT_READ | PROT_WRITE, "extended-stack", &error);
  if (code == nullptr || stack == nullptr) {
    std::cerr << "FAIL: reserve test memory: " << error << "\n";
    return 1;
  }
  const uintptr_t base = reinterpret_cast<uintptr_t>(code);
  auto run_suite = [&](A64Cpu& cpu) {
    bool pass = true;
    pass &= TestCarryChain(cpu, memory, base);
    pass &= TestSystemRegisters(cpu, memory, base);
    pass &= TestCrc32(cpu, memory, base);
    pass &= TestScalarFloatingPoint(cpu, memory, base);
    pass &= TestVectorFloatingPoint(cpu, memory, base);
    pass &= TestStructuredMemory(cpu, memory, base);
    pass &= TestSimdInteger(cpu, memory, base);
    pass &= TestLiteralAndDcZva(cpu, memory, base);
    return pass;
  };

  A64ThreadContext interpreter_context;
  A64Cpu interpreter_cpu(
      memory, interpreter_context,
      [](uint64_t, A64Cpu&, std::string*) { return true; });
  if (!interpreter_cpu.SetStack(reinterpret_cast<uintptr_t>(stack), 0x10000,
                                &error)) {
    std::cerr << "FAIL: set interpreter stack: " << error << "\n";
    return 1;
  }
  bool pass = run_suite(interpreter_cpu);

#if defined(__aarch64__)
  std::cout << "==== extended JIT differential ====\n";
  A64ThreadContext jit_context;
  A64Cpu jit_cpu(memory, jit_context,
                 [](uint64_t, A64Cpu&, std::string*) { return true; });
  if (!jit_cpu.SetStack(reinterpret_cast<uintptr_t>(stack), 0x10000, &error)) {
    std::cerr << "FAIL: set JIT stack: " << error << "\n";
    return 1;
  }
  const uint64_t instructions_before = A64JitInstructionCount();
  SetA64JitEnabled(true);
  const bool jit_pass = run_suite(jit_cpu);
  SetA64JitEnabled(false);
  pass &= jit_pass;
  pass &= A64JitInstructionCount() > instructions_before;
  pass &= Check(jit_pass, "extended A64 suite matches under the native JIT");
#endif
  return pass ? 0 : 1;
}
