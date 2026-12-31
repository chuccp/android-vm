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

using nestvm::nativevm::A64CallResult;
using nestvm::nativevm::A64Cpu;
using nestvm::nativevm::A64FaultKind;
using nestvm::nativevm::A64ThreadContext;
using nestvm::nativevm::GuestAddressSpace;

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

  const double select_left = 2.0;
  const double select_right = -3.0;
  std::memcpy(cpu.context().vector[1], &select_left, sizeof(select_left));
  std::memcpy(cpu.context().vector[2], &select_right, sizeof(select_right));
  cpu.context().nzcv = 4;
  cpu.context().fpsr = 0;
  A64CallResult fcsel_eq = Run(cpu, memory, base,
                               {
                                   0x1E620C20u,  // fcsel d0, d1, d2, eq
                                   0x9E660000u,  // fmov x0, d0
                                   0xD65F03C0u,
                               });
  const bool fcsel_eq_ok =
      fcsel_eq.ok && DoubleBits(select_left) == fcsel_eq.value &&
      (cpu.context().fpsr & 0x1Fu) == 0;
  pass &= fcsel_eq_ok;

  cpu.context().nzcv = 0;
  A64CallResult fcsel_false = Run(cpu, memory, base,
                                  {
                                      0x1E620C20u,  // fcsel d0, d1, d2, eq
                                      0x9E660000u,  // fmov x0, d0
                                      0xD65F03C0u,
                                  });
  const bool fcsel_false_ok =
      fcsel_false.ok && DoubleBits(select_right) == fcsel_false.value;
  pass &= fcsel_false_ok;
  if (!fcsel_eq_ok || !fcsel_false_ok) {
    std::cerr << "fcsel: eq_ok=" << fcsel_eq_ok
              << " eq=0x" << std::hex << fcsel_eq.value
              << " false_ok=" << fcsel_false_ok << " false=0x"
              << fcsel_false.value
              << " fpsr=0x" << cpu.context().fpsr << std::dec << "\n";
  }

  const double reciprocal_input = 2.0;
  std::memcpy(cpu.context().vector[1], &reciprocal_input,
              sizeof(reciprocal_input));
  A64CallResult reciprocal =
      Run(cpu, memory, base,
          {
              0x5EE1D820u,  // frecpe d0, d1
              0x9E660000u,  // fmov x0, d0
              0xD65F03C0u,
          });
  double reciprocal_result = 0;
  const uint64_t reciprocal_bits = reciprocal.value;
  std::memcpy(&reciprocal_result, &reciprocal_bits,
              sizeof(reciprocal_result));
  const double square_root_input = 4.0;
  std::memcpy(cpu.context().vector[1], &square_root_input,
              sizeof(square_root_input));
  A64CallResult reciprocal_sqrt =
      Run(cpu, memory, base,
          {
              0x7EE1D820u,  // frsqrte d0, d1
              0x9E660000u,  // fmov x0, d0
              0xD65F03C0u,
          });
  double reciprocal_sqrt_result = 0;
  const uint64_t reciprocal_sqrt_bits = reciprocal_sqrt.value;
  std::memcpy(&reciprocal_sqrt_result, &reciprocal_sqrt_bits,
              sizeof(reciprocal_sqrt_result));
  const bool estimates_ok =
      reciprocal.ok && std::fabs(reciprocal_result - 0.5) < 1e-6 &&
      reciprocal_sqrt.ok &&
      std::fabs(reciprocal_sqrt_result - 0.5) < 1e-6;
  pass &= estimates_ok;
  if (!estimates_ok) {
    std::cerr << "fp estimates: reciprocal_ok=" << reciprocal.ok
              << " reciprocal=" << reciprocal_result
              << " rsqrt_ok=" << reciprocal_sqrt.ok
              << " rsqrt=" << reciprocal_sqrt_result << "\n";
  }

  const double reciprocal_step_left = 2.0;
  const double reciprocal_step_right = 0.25;
  std::memcpy(cpu.context().vector[1], &reciprocal_step_left,
              sizeof(reciprocal_step_left));
  std::memcpy(cpu.context().vector[2], &reciprocal_step_right,
              sizeof(reciprocal_step_right));
  A64CallResult reciprocal_step =
      Run(cpu, memory, base,
          {
              0x5E62FC20u,  // frecps d0, d1, d2
              0x9E660000u,  // fmov x0, d0
              0xD65F03C0u,
          });
  double reciprocal_step_result = 0;
  const uint64_t reciprocal_step_bits = reciprocal_step.value;
  std::memcpy(&reciprocal_step_result, &reciprocal_step_bits,
              sizeof(reciprocal_step_result));
  A64CallResult reciprocal_sqrt_step =
      Run(cpu, memory, base,
          {
              0x5EE2FC20u,  // frsqrts d0, d1, d2
              0x9E660000u,  // fmov x0, d0
              0xD65F03C0u,
          });
  double reciprocal_sqrt_step_result = 0;
  const uint64_t reciprocal_sqrt_step_bits = reciprocal_sqrt_step.value;
  std::memcpy(&reciprocal_sqrt_step_result, &reciprocal_sqrt_step_bits,
              sizeof(reciprocal_sqrt_step_result));
  const bool reciprocal_steps_ok =
      reciprocal_step.ok &&
      std::fabs(reciprocal_step_result - 1.5) < 1e-12 &&
      reciprocal_sqrt_step.ok &&
      std::fabs(reciprocal_sqrt_step_result - 1.25) < 1e-12;
  pass &= reciprocal_steps_ok;
  if (!reciprocal_steps_ok) {
    std::cerr << "fp reciprocal steps: ok=" << reciprocal_step.ok
              << " value=" << reciprocal_step_result
              << " rsqrt_ok=" << reciprocal_sqrt_step.ok
              << " rsqrt=" << reciprocal_sqrt_step_result << "\n";
  }

  const double infinity = std::numeric_limits<double>::infinity();
  const double negative_infinity = -infinity;
  const double zero = 0.0;
  std::memcpy(cpu.context().vector[1], &infinity, sizeof(infinity));
  std::memcpy(cpu.context().vector[2], &negative_infinity,
              sizeof(negative_infinity));
  cpu.context().fpsr = 0;
  A64CallResult invalid_add = Run(cpu, memory, base,
                                  {
                                      0x1E622820u,  // fadd d0, d1, d2
                                      0xD65F03C0u,
                                  });
  const bool invalid_add_ok =
      invalid_add.ok && (cpu.context().fpsr & 1u) != 0;
  std::memcpy(cpu.context().vector[2], &zero, sizeof(zero));
  cpu.context().fpsr = 0;
  A64CallResult invalid_multiply = Run(cpu, memory, base,
                                       {
                                           0x1E620820u,  // fmul d0, d1, d2
                                           0xD65F03C0u,
                                       });
  const bool invalid_multiply_ok =
      invalid_multiply.ok && (cpu.context().fpsr & 1u) != 0;
  const double one = 1.0;
  const double third = 1.0 / 3.0;
  std::memcpy(cpu.context().vector[1], &one, sizeof(one));
  std::memcpy(cpu.context().vector[2], &zero, sizeof(zero));
  cpu.context().fpsr = 0;
  A64CallResult divide_zero = Run(cpu, memory, base,
                                  {
                                      0x1E621820u,  // fdiv d0, d1, d2
                                      0xD65F03C0u,
                                  });
  const bool divide_zero_ok =
      divide_zero.ok && (cpu.context().fpsr & 2u) != 0;
  std::memcpy(cpu.context().vector[2], &third, sizeof(third));
  cpu.context().fpsr = 0;
  A64CallResult inexact_divide = Run(cpu, memory, base,
                                     {
                                         0x1E621820u,  // fdiv d0, d1, d2
                                         0xD65F03C0u,
                                     });
  const bool inexact_divide_ok =
      inexact_divide.ok && (cpu.context().fpsr & 0x10u) != 0;
  pass &= invalid_add_ok && invalid_multiply_ok && divide_zero_ok &&
          inexact_divide_ok;
  if (!invalid_add_ok || !invalid_multiply_ok || !divide_zero_ok ||
      !inexact_divide_ok) {
    std::cerr << "fp flags: invalid_add=" << invalid_add_ok
              << " invalid_mul=" << invalid_multiply_ok
              << " div0=" << divide_zero_ok
              << " inexact=" << inexact_divide_ok
              << " fpsr=0x" << std::hex << cpu.context().fpsr << std::dec
              << "\n";
  }

  const double fma_left = 2.0;
  const double fma_right = 3.0;
  const double fma_addend = 4.0;
  std::memcpy(cpu.context().vector[1], &fma_left, sizeof(fma_left));
  std::memcpy(cpu.context().vector[2], &fma_right, sizeof(fma_right));
  std::memcpy(cpu.context().vector[3], &fma_addend, sizeof(fma_addend));
  cpu.context().fpcr = 0;
  cpu.context().fpsr = 0;
  A64CallResult scalar_fma = Run(cpu, memory, base,
                                 {
                                     0x1F420C20u,  // fmadd d0, d1, d2, d3
                                     0x9E660000u,  // fmov x0, d0
                                     0xD65F03C0u,
                                 });
  const bool scalar_fma_ok =
      scalar_fma.ok && scalar_fma.value == DoubleBits(10.0) &&
      (cpu.context().fpsr & 0x1Fu) == 0;

  const float single_fma_left = 2.0f;
  const float single_fma_right = 3.0f;
  const float single_fma_addend = 4.0f;
  std::memcpy(cpu.context().vector[1], &single_fma_left,
              sizeof(single_fma_left));
  std::memcpy(cpu.context().vector[2], &single_fma_right,
              sizeof(single_fma_right));
  std::memcpy(cpu.context().vector[3], &single_fma_addend,
              sizeof(single_fma_addend));
  cpu.context().fpsr = 0;
  A64CallResult scalar_single_fma =
      Run(cpu, memory, base,
          {
              0x1F020C20u,  // fmadd s0, s1, s2, s3
              0xD65F03C0u,
          });
  float scalar_single_fma_result = 0;
  std::memcpy(&scalar_single_fma_result, cpu.context().vector[0],
              sizeof(scalar_single_fma_result));
  const bool scalar_single_fma_ok =
      scalar_single_fma.ok && scalar_single_fma_result == 10.0f &&
      (cpu.context().fpsr & 0x1Fu) == 0;

  const double fma_inexact_left = 1.0e20;
  const double fma_one = 1.0;
  std::memcpy(cpu.context().vector[1], &fma_inexact_left,
              sizeof(fma_inexact_left));
  std::memcpy(cpu.context().vector[2], &fma_one, sizeof(fma_one));
  std::memcpy(cpu.context().vector[3], &fma_one, sizeof(fma_one));
  cpu.context().fpsr = 0;
  A64CallResult scalar_fma_inexact =
      Run(cpu, memory, base,
          {
              0x1F420C20u,  // fmadd d0, d1, d2, d3
              0x9E660000u,  // fmov x0, d0
              0xD65F03C0u,
          });
  const bool scalar_fma_inexact_ok =
      scalar_fma_inexact.ok && scalar_fma_inexact.value ==
                                   DoubleBits(fma_inexact_left) &&
      (cpu.context().fpsr & 0x1Fu) == 0x10u;

  std::memcpy(cpu.context().vector[1], &infinity, sizeof(infinity));
  std::memcpy(cpu.context().vector[2], &zero, sizeof(zero));
  std::memcpy(cpu.context().vector[3], &fma_one, sizeof(fma_one));
  cpu.context().fpsr = 0;
  A64CallResult scalar_fma_invalid =
      Run(cpu, memory, base,
          {
              0x1F420C20u,  // fmadd d0, d1, d2, d3
              0xD65F03C0u,
          });
  const bool scalar_fma_invalid_ok =
      scalar_fma_invalid.ok && (cpu.context().fpsr & 0x1u) != 0;

  uint8_t scalar_fma_trap_untouched[16];
  std::memset(scalar_fma_trap_untouched, 0xC3,
              sizeof(scalar_fma_trap_untouched));
  std::memcpy(cpu.context().vector[0], scalar_fma_trap_untouched,
              sizeof(scalar_fma_trap_untouched));
  cpu.context().fpcr = 0x100u;
  cpu.context().fpsr = 0;
  A64CallResult scalar_fma_invalid_trap =
      Run(cpu, memory, base,
          {
              0x1F420C20u,  // fmadd d0, d1, d2, d3
              0xD65F03C0u,
          });
  cpu.context().fpcr = 0;
  const bool scalar_fma_invalid_trap_ok =
      !scalar_fma_invalid_trap.ok &&
      cpu.LastFault() == A64FaultKind::kFpe &&
      (cpu.context().fpsr & 0x1u) != 0 &&
      std::memcmp(cpu.context().vector[0], scalar_fma_trap_untouched,
                  sizeof(scalar_fma_trap_untouched)) == 0;

  const bool scalar_fma_flags_ok =
      scalar_fma_ok && scalar_single_fma_ok && scalar_fma_inexact_ok &&
      scalar_fma_invalid_ok && scalar_fma_invalid_trap_ok;
  pass &= scalar_fma_flags_ok;
  if (!scalar_fma_flags_ok) {
    std::cerr << "scalar FP FMA flags: exact=" << scalar_fma_ok
              << " single_exact=" << scalar_single_fma_ok
              << " inexact=" << scalar_fma_inexact_ok
              << " invalid=" << scalar_fma_invalid_ok
              << " trap=" << scalar_fma_invalid_trap_ok
              << " fpsr=0x" << std::hex << cpu.context().fpsr
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << scalar_fma_invalid_trap.error << std::dec
              << "\n";
  }

  const uint64_t quiet_nan_payload = 0x7FF8000000000011ULL;
  const uint64_t signaling_nan_payload = 0x7FF0000000000022ULL;
  std::memcpy(cpu.context().vector[1], &quiet_nan_payload,
              sizeof(quiet_nan_payload));
  std::memcpy(cpu.context().vector[2], &fma_one, sizeof(fma_one));
  cpu.context().fpsr = 0;
  A64CallResult scalar_max_quiet_nan =
      Run(cpu, memory, base,
          {
              0x1E624820u,  // fmax d0, d1, d2
              0x9E660000u,  // fmov x0, d0
              0xD65F03C0u,
          });
  const bool scalar_max_quiet_nan_ok =
      scalar_max_quiet_nan.ok &&
      scalar_max_quiet_nan.value == quiet_nan_payload &&
      (cpu.context().fpsr & 0x1Fu) == 0;

  std::memcpy(cpu.context().vector[1], &signaling_nan_payload,
              sizeof(signaling_nan_payload));
  cpu.context().fpsr = 0;
  A64CallResult scalar_maxnm_signaling_nan =
      Run(cpu, memory, base,
          {
              0x1E626820u,  // fmaxnm d0, d1, d2
              0x9E660000u,  // fmov x0, d0
              0xD65F03C0u,
          });
  const bool scalar_maxnm_signaling_nan_ok =
      scalar_maxnm_signaling_nan.ok &&
      scalar_maxnm_signaling_nan.value ==
          (signaling_nan_payload | 0x0008000000000000ULL) &&
      (cpu.context().fpsr & 0x1Fu) == 0x1u;

  uint8_t scalar_max_trap_untouched[16];
  std::memset(scalar_max_trap_untouched, 0x6D,
              sizeof(scalar_max_trap_untouched));
  std::memcpy(cpu.context().vector[0], scalar_max_trap_untouched,
              sizeof(scalar_max_trap_untouched));
  cpu.context().fpcr = 0x100u;
  cpu.context().fpsr = 0;
  A64CallResult scalar_max_signaling_trap =
      Run(cpu, memory, base,
          {
              0x1E624820u,  // fmax d0, d1, d2
              0xD65F03C0u,
          });
  cpu.context().fpcr = 0;
  const bool scalar_max_signaling_trap_ok =
      !scalar_max_signaling_trap.ok &&
      cpu.LastFault() == A64FaultKind::kFpe &&
      (cpu.context().fpsr & 0x1u) != 0 &&
      std::memcmp(cpu.context().vector[0], scalar_max_trap_untouched,
                  sizeof(scalar_max_trap_untouched)) == 0;

  const bool scalar_nan_minmax_ok =
      scalar_max_quiet_nan_ok && scalar_maxnm_signaling_nan_ok &&
      scalar_max_signaling_trap_ok;
  pass &= scalar_nan_minmax_ok;
  if (!scalar_nan_minmax_ok) {
    std::cerr << "scalar NaN min/max: quiet=" << scalar_max_quiet_nan_ok
              << " signaling_nm=" << scalar_maxnm_signaling_nan_ok
              << " trap=" << scalar_max_signaling_trap_ok
              << " fpsr=0x" << std::hex << cpu.context().fpsr
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << scalar_max_signaling_trap.error << std::dec
              << "\n";
  }

  std::memcpy(cpu.context().vector[1], &quiet_nan_payload,
              sizeof(quiet_nan_payload));
  std::memcpy(cpu.context().vector[2], &fma_one, sizeof(fma_one));
  cpu.context().fpcr = 0;
  cpu.context().fpsr = 0;
  cpu.context().nzcv = 0;
  A64CallResult scalar_fcmp_quiet_nan =
      Run(cpu, memory, base,
          {
              0x1E622020u,  // fcmp d1, d2
              0xD65F03C0u,
          });
  const bool scalar_fcmp_quiet_nan_ok =
      scalar_fcmp_quiet_nan.ok && (cpu.context().fpsr & 0x1Fu) == 0 &&
      (cpu.context().nzcv & 0xFu) == 0x3u;

  cpu.context().fpsr = 0;
  A64CallResult scalar_fcmpe_quiet_nan =
      Run(cpu, memory, base,
          {
              0x1E622030u,  // fcmpe d1, d2
              0xD65F03C0u,
          });
  const bool scalar_fcmpe_quiet_nan_ok =
      scalar_fcmpe_quiet_nan.ok && (cpu.context().fpsr & 0x1Fu) == 0x1u &&
      (cpu.context().nzcv & 0xFu) == 0x3u;

  std::memcpy(cpu.context().vector[1], &signaling_nan_payload,
              sizeof(signaling_nan_payload));
  cpu.context().fpsr = 0;
  A64CallResult scalar_fcmp_signaling_nan =
      Run(cpu, memory, base,
          {
              0x1E622020u,  // fcmp d1, d2
              0xD65F03C0u,
          });
  const bool scalar_fcmp_signaling_nan_ok =
      scalar_fcmp_signaling_nan.ok &&
      (cpu.context().fpsr & 0x1Fu) == 0x1u &&
      (cpu.context().nzcv & 0xFu) == 0x3u;

  std::memcpy(cpu.context().vector[1], &quiet_nan_payload,
              sizeof(quiet_nan_payload));
  cpu.context().nzcv = 0xAu;
  cpu.context().fpcr = 0x100u;
  cpu.context().fpsr = 0;
  A64CallResult scalar_fcmpe_trap =
      Run(cpu, memory, base,
          {
              0x1E622030u,  // fcmpe d1, d2
              0xD65F03C0u,
          });
  cpu.context().fpcr = 0;
  const bool scalar_fcmpe_trap_ok =
      !scalar_fcmpe_trap.ok &&
      cpu.LastFault() == A64FaultKind::kFpe &&
      (cpu.context().fpsr & 0x1u) != 0 &&
      (cpu.context().nzcv & 0xFu) == 0xAu;

  const bool scalar_compare_nan_ok =
      scalar_fcmp_quiet_nan_ok && scalar_fcmpe_quiet_nan_ok &&
      scalar_fcmp_signaling_nan_ok && scalar_fcmpe_trap_ok;
  pass &= scalar_compare_nan_ok;
  if (!scalar_compare_nan_ok) {
    std::cerr << "scalar FP compare: quiet=" << scalar_fcmp_quiet_nan_ok
              << " quiet_e=" << scalar_fcmpe_quiet_nan_ok
              << " signaling=" << scalar_fcmp_signaling_nan_ok
              << " trap=" << scalar_fcmpe_trap_ok
              << " fpsr=0x" << std::hex << cpu.context().fpsr
              << " nzcv=0x" << cpu.context().nzcv
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << scalar_fcmpe_trap.error << std::dec << "\n";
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

  const float positive_infinity =
      std::numeric_limits<float>::infinity();
  const float negative_infinity = -positive_infinity;
  const float vector_invalid_left[4] = {
      positive_infinity, 0.0f, -1.0f, 1.0f};
  const float vector_invalid_right[4] = {
      negative_infinity, positive_infinity, 0.0f, 3.0f};
  std::memcpy(cpu.context().vector[1], vector_invalid_left,
              sizeof(vector_invalid_left));
  std::memcpy(cpu.context().vector[2], vector_invalid_right,
              sizeof(vector_invalid_right));
  cpu.context().fpcr = 0;
  cpu.context().fpsr = 0;
  A64CallResult vector_invalid_add =
      Run(cpu, memory, base,
          {
              0x4E22D420u,  // fadd v0.4s, v1.4s, v2.4s
              0xD65F03C0u,
          });
  const bool vector_invalid_add_ok =
      vector_invalid_add.ok && (cpu.context().fpsr & 0x1u) != 0;

  cpu.context().fpsr = 0;
  A64CallResult vector_invalid_multiply =
      Run(cpu, memory, base,
          {
              0x6E22DC20u,  // fmul v0.4s, v1.4s, v2.4s
              0xD65F03C0u,
          });
  const bool vector_invalid_multiply_ok =
      vector_invalid_multiply.ok && (cpu.context().fpsr & 0x1u) != 0;

  cpu.context().fpsr = 0;
  const float vector_sqrt_values[4] = {1.0f, 2.0f, 4.0f, 9.0f};
  std::memcpy(cpu.context().vector[1], vector_sqrt_values,
              sizeof(vector_sqrt_values));
  A64CallResult vector_inexact_sqrt =
      Run(cpu, memory, base,
          {
              0x6EA1F820u,  // fsqrt v0.4s, v1.4s
              0xD65F03C0u,
          });
  const bool vector_inexact_sqrt_ok =
      vector_inexact_sqrt.ok &&
      (cpu.context().fpsr & (0x1u | 0x10u)) == 0x10u;

  const double vector_inexact_left[2] = {1.0e20, -1.0e20};
  const double vector_inexact_right[2] = {1.0, -1.0};
  std::memcpy(cpu.context().vector[1], vector_inexact_left,
              sizeof(vector_inexact_left));
  std::memcpy(cpu.context().vector[2], vector_inexact_right,
              sizeof(vector_inexact_right));
  cpu.context().fpsr = 0;
  A64CallResult vector_inexact_add =
      Run(cpu, memory, base,
          {
              0x4E62D420u,  // fadd v0.2d, v1.2d, v2.2d
              0xD65F03C0u,
          });
  const bool vector_inexact_add_ok =
      vector_inexact_add.ok &&
      (cpu.context().fpsr & (0x1u | 0x10u)) == 0x10u;

  uint8_t untouched_vector[16];
  std::memset(untouched_vector, 0xA5, sizeof(untouched_vector));
  std::memcpy(cpu.context().vector[0], untouched_vector,
              sizeof(untouched_vector));
  std::memcpy(cpu.context().vector[1], vector_invalid_left,
              sizeof(vector_invalid_left));
  std::memcpy(cpu.context().vector[2], vector_invalid_right,
              sizeof(vector_invalid_right));
  cpu.context().fpcr = 0x100u;
  cpu.context().fpsr = 0;
  A64CallResult vector_trap =
      Run(cpu, memory, base,
          {
              0x4E22D420u,  // fadd v0.4s, v1.4s, v2.4s
              0xD65F03C0u,
          });
  const bool vector_trap_ok =
      !vector_trap.ok && cpu.LastFault() == A64FaultKind::kFpe &&
      (cpu.context().fpsr & 0x1u) != 0 &&
      std::memcmp(cpu.context().vector[0], untouched_vector,
                  sizeof(untouched_vector)) == 0;
  cpu.context().fpcr = 0;

  const bool vector_fp_flags_ok =
      vector_invalid_add_ok && vector_invalid_multiply_ok &&
      vector_inexact_sqrt_ok && vector_inexact_add_ok && vector_trap_ok;
  pass &= vector_fp_flags_ok;
  if (!vector_fp_flags_ok) {
    std::cerr << "vector FP flags: invalid_add=" << vector_invalid_add_ok
              << " invalid_mul=" << vector_invalid_multiply_ok
              << " sqrt_inexact=" << vector_inexact_sqrt_ok
              << " add_inexact=" << vector_inexact_add_ok
              << " trap=" << vector_trap_ok << " fpsr=0x" << std::hex
              << cpu.context().fpsr << " fpcr=0x" << cpu.context().fpcr
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << vector_trap.error << std::dec << "\n";
  }

  const uint32_t vector_signaling_nan[4] = {
      0x7F800011u, 0x7F800011u, 0x7F800011u, 0x7F800011u};
  std::memcpy(cpu.context().vector[1], vector_signaling_nan,
              sizeof(vector_signaling_nan));
  std::memcpy(cpu.context().vector[2], right, sizeof(right));
  cpu.context().fpsr = 0;
  A64CallResult vector_maxnm_signaling_nan =
      Run(cpu, memory, base,
          {
              0x4E22C420u,  // fmaxnm v0.4s, v1.4s, v2.4s
              0xD65F03C0u,
          });
  uint32_t vector_quiet_payload = 0;
  std::memcpy(&vector_quiet_payload, cpu.context().vector[0],
              sizeof(vector_quiet_payload));
  const bool vector_maxnm_signaling_nan_ok =
      vector_maxnm_signaling_nan.ok &&
      vector_quiet_payload == 0x7FC00011u &&
      (cpu.context().fpsr & 0x1Fu) == 0x1u;

  const uint32_t vector_quiet_nan[4] = {
      0x7FC00022u, 0x7FC00022u, 0x7FC00022u, 0x7FC00022u};
  std::memcpy(cpu.context().vector[1], vector_quiet_nan,
              sizeof(vector_quiet_nan));
  cpu.context().fpsr = 0;
  A64CallResult vector_maxnm_quiet_nan =
      Run(cpu, memory, base,
          {
              0x4E22C420u,  // fmaxnm v0.4s, v1.4s, v2.4s
              0xD65F03C0u,
          });
  uint32_t vector_numeric_result = 0;
  std::memcpy(&vector_numeric_result, cpu.context().vector[0],
              sizeof(vector_numeric_result));
  const bool vector_maxnm_quiet_nan_ok =
      vector_maxnm_quiet_nan.ok &&
      BitsFloat(vector_numeric_result) == right[0] &&
      (cpu.context().fpsr & 0x1Fu) == 0;

  std::memcpy(cpu.context().vector[1], vector_signaling_nan,
              sizeof(vector_signaling_nan));
  std::memset(cpu.context().vector[0], 0x96, 16);
  const uint8_t vector_max_trap_untouched[16] = {
      0x96, 0x96, 0x96, 0x96, 0x96, 0x96, 0x96, 0x96,
      0x96, 0x96, 0x96, 0x96, 0x96, 0x96, 0x96, 0x96};
  cpu.context().fpcr = 0x100u;
  cpu.context().fpsr = 0;
  A64CallResult vector_max_signaling_trap =
      Run(cpu, memory, base,
          {
              0x4E22F420u,  // fmax v0.4s, v1.4s, v2.4s
              0xD65F03C0u,
          });
  cpu.context().fpcr = 0;
  const bool vector_max_signaling_trap_ok =
      !vector_max_signaling_trap.ok &&
      cpu.LastFault() == A64FaultKind::kFpe &&
      (cpu.context().fpsr & 0x1u) != 0 &&
      std::memcmp(cpu.context().vector[0], vector_max_trap_untouched,
                  sizeof(vector_max_trap_untouched)) == 0;

  const bool vector_nan_minmax_ok =
      vector_maxnm_signaling_nan_ok && vector_maxnm_quiet_nan_ok &&
      vector_max_signaling_trap_ok;
  pass &= vector_nan_minmax_ok;
  if (!vector_nan_minmax_ok) {
    std::cerr << "vector NaN min/max: signaling_nm="
              << vector_maxnm_signaling_nan_ok
              << " quiet_nm=" << vector_maxnm_quiet_nan_ok
              << " trap=" << vector_max_signaling_trap_ok
              << " fpsr=0x" << std::hex << cpu.context().fpsr
              << " payload=0x" << vector_quiet_payload
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << vector_max_signaling_trap.error << std::dec
              << "\n";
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
                                  0x6E22E420u,  // fcmge v0.4s
                                  0xD65F03C0u,
                              });
  uint32_t compare_lane = 0;
  std::memcpy(&compare_lane, cpu.context().vector[0], 4);
  pass &= compare.ok && compare_lane == 0 &&
          (cpu.context().fpsr & 0x1u) != 0;
  if (!maxnm.ok || BitsFloat(maxnm_lane) != right[0] ||
      !compare.ok || compare_lane != 0 ||
      (cpu.context().fpsr & 0x1u) == 0) {
    std::cerr << "vector fp cmp: maxnm_ok=" << maxnm.ok
              << " maxnm=0x" << std::hex << maxnm_lane
              << " expected=0x" << std::hex
              << [&] {
                   uint32_t bits = 0;
                   std::memcpy(&bits, &right[0], sizeof(bits));
                   return bits;
                 }()
              << " compare_ok=" << compare.ok << " compare=0x"
              << compare_lane << std::dec << " maxnm_error=" << maxnm.error
              << " compare_error=" << compare.error << "\n";
  }

  const float ordered_compare_left[4] = {2.0f, 2.0f, 2.0f, 2.0f};
  const float ordered_compare_right[4] = {2.0f, 1.0f, 3.0f, 2.0f};
  std::memcpy(cpu.context().vector[1], ordered_compare_left,
              sizeof(ordered_compare_left));
  std::memcpy(cpu.context().vector[2], ordered_compare_right,
              sizeof(ordered_compare_right));
  cpu.context().fpsr = 0;
  A64CallResult ordered_ge = Run(cpu, memory, base,
                                 {
                                     0x6E22E420u,  // fcmge v0.4s
                                     0xD65F03C0u,
                                 });
  uint32_t ordered_ge_lanes[4] = {};
  std::memcpy(ordered_ge_lanes, cpu.context().vector[0],
              sizeof(ordered_ge_lanes));
  const bool ordered_ge_ok =
      ordered_ge.ok && ordered_ge_lanes[0] == 0xFFFFFFFFu &&
      ordered_ge_lanes[1] == 0xFFFFFFFFu && ordered_ge_lanes[2] == 0 &&
      ordered_ge_lanes[3] == 0xFFFFFFFFu &&
      (cpu.context().fpsr & 0x1Fu) == 0;

  cpu.context().fpsr = 0;
  A64CallResult ordered_gt = Run(cpu, memory, base,
                                 {
                                     0x6EA2E420u,  // fcmgt v0.4s
                                     0xD65F03C0u,
                                 });
  uint32_t ordered_gt_lanes[4] = {};
  std::memcpy(ordered_gt_lanes, cpu.context().vector[0],
              sizeof(ordered_gt_lanes));
  const bool ordered_gt_ok =
      ordered_gt.ok && ordered_gt_lanes[0] == 0 &&
      ordered_gt_lanes[1] == 0xFFFFFFFFu && ordered_gt_lanes[2] == 0 &&
      ordered_gt_lanes[3] == 0 && (cpu.context().fpsr & 0x1Fu) == 0;

  const uint16_t half_compare_left[8] = {
      0x4000u, 0x4000u, 0x4000u, 0x4000u,
      0x4000u, 0x4000u, 0x4000u, 0x4000u};
  const uint16_t half_compare_right[8] = {
      0x4000u, 0x3C00u, 0x4200u, 0x4000u,
      0x4000u, 0x4000u, 0x4000u, 0x4000u};
  std::memcpy(cpu.context().vector[1], half_compare_left,
              sizeof(half_compare_left));
  std::memcpy(cpu.context().vector[2], half_compare_right,
              sizeof(half_compare_right));
  A64CallResult half_ge = Run(cpu, memory, base,
                              {
                                  0x6E422420u,  // fcmge v0.8h
                                  0xD65F03C0u,
                              });
  uint16_t half_ge_lanes[4] = {};
  std::memcpy(half_ge_lanes, cpu.context().vector[0],
              sizeof(half_ge_lanes));
  A64CallResult half_gt = Run(cpu, memory, base,
                              {
                                  0x6EC22420u,  // fcmgt v0.8h
                                  0xD65F03C0u,
                              });
  uint16_t half_gt_lanes[4] = {};
  std::memcpy(half_gt_lanes, cpu.context().vector[0],
              sizeof(half_gt_lanes));
  const bool half_ordered_compare_ok =
      half_ge.ok && half_ge_lanes[0] == 0xFFFFu &&
      half_ge_lanes[1] == 0xFFFFu && half_ge_lanes[2] == 0 &&
      half_ge_lanes[3] == 0xFFFFu && half_gt.ok &&
      half_gt_lanes[0] == 0 && half_gt_lanes[1] == 0xFFFFu &&
      half_gt_lanes[2] == 0 && half_gt_lanes[3] == 0;

  std::memcpy(cpu.context().vector[1], vector_quiet_nan,
              sizeof(vector_quiet_nan));
  std::memset(cpu.context().vector[0], 0xB4, 16);
  const uint8_t compare_trap_untouched[16] = {
      0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xB4,
      0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xB4};
  cpu.context().fpcr = 0x100u;
  cpu.context().fpsr = 0;
  A64CallResult vector_compare_trap =
      Run(cpu, memory, base,
          {
              0x6E22E420u,  // fcmge v0.4s
              0xD65F03C0u,
          });
  cpu.context().fpcr = 0;
  const bool vector_compare_trap_ok =
      !vector_compare_trap.ok &&
      cpu.LastFault() == A64FaultKind::kFpe &&
      (cpu.context().fpsr & 0x1u) != 0 &&
      std::memcmp(cpu.context().vector[0], compare_trap_untouched,
                  sizeof(compare_trap_untouched)) == 0;
  const bool vector_ordered_compare_ok =
      ordered_ge_ok && ordered_gt_ok && half_ordered_compare_ok &&
      vector_compare_trap_ok;
  pass &= vector_ordered_compare_ok;
  if (!vector_ordered_compare_ok) {
    std::cerr << "vector FP compare: ge=" << ordered_ge_ok
              << " gt=" << ordered_gt_ok
              << " half=" << half_ordered_compare_ok
              << " trap=" << vector_compare_trap_ok
              << " fpsr=0x" << std::hex << cpu.context().fpsr
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << vector_compare_trap.error << std::dec << "\n";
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
  std::memcpy(cpu.context().vector[1], half_left, sizeof(half_left));
  std::memcpy(cpu.context().vector[2], half_right, sizeof(half_right));
  A64CallResult half_minnm = Run(cpu, memory, base,
                                 {
                                     0x4EC20420u,  // fminnm v0.8h
                                     0xD65F03C0u,
                                 });
  uint16_t half_minimum = 0;
  std::memcpy(&half_minimum, cpu.context().vector[0],
              sizeof(half_minimum));
  const bool half_minnm_ok =
      half_minnm.ok && half_minimum == half_left[0];
  pass &= half_minnm_ok;
  if (!half_minnm_ok) {
    std::cerr << "half minnm: ok=" << half_minnm.ok << " lane=0x"
              << std::hex << half_minimum << std::dec
              << " error=" << half_minnm.error << "\n";
  }

  const uint16_t half_minimum_normal[8] = {
      0x0400u, 0x0400u, 0x0400u, 0x0400u,
      0x0400u, 0x0400u, 0x0400u, 0x0400u};
  const uint16_t half_half[8] = {
      0x3800u, 0x3800u, 0x3800u, 0x3800u,
      0x3800u, 0x3800u, 0x3800u, 0x3800u};
  std::memcpy(cpu.context().vector[1], half_minimum_normal,
              sizeof(half_minimum_normal));
  std::memcpy(cpu.context().vector[2], half_half, sizeof(half_half));
  cpu.context().fpcr = 0;
  cpu.context().fpsr = 0;
  A64CallResult half_underflow =
      Run(cpu, memory, base,
          {
              0x6E421C20u,  // fmul v0.8h, v1.8h, v2.8h
              0xD65F03C0u,
          });
  uint16_t half_subnormal = 0;
  std::memcpy(&half_subnormal, cpu.context().vector[0],
              sizeof(half_subnormal));
  const bool half_underflow_ok =
      half_underflow.ok && half_subnormal == 0x0200u &&
      (cpu.context().fpsr & 0x1Fu) == 0x18u;

  const uint16_t half_maximum_finite[8] = {
      0x7BFFu, 0x7BFFu, 0x7BFFu, 0x7BFFu,
      0x7BFFu, 0x7BFFu, 0x7BFFu, 0x7BFFu};
  const uint16_t half_two[8] = {
      0x4000u, 0x4000u, 0x4000u, 0x4000u,
      0x4000u, 0x4000u, 0x4000u, 0x4000u};
  std::memcpy(cpu.context().vector[1], half_maximum_finite,
              sizeof(half_maximum_finite));
  std::memcpy(cpu.context().vector[2], half_two, sizeof(half_two));
  cpu.context().fpsr = 0;
  A64CallResult half_overflow =
      Run(cpu, memory, base,
          {
              0x6E421C20u,  // fmul v0.8h, v1.8h, v2.8h
              0xD65F03C0u,
          });
  uint16_t half_infinity = 0;
  std::memcpy(&half_infinity, cpu.context().vector[0],
              sizeof(half_infinity));
  const bool half_overflow_ok =
      half_overflow.ok && half_infinity == 0x7C00u &&
      (cpu.context().fpsr & 0x1Fu) == 0x14u;

  const uint16_t half_one[8] = {
      0x3C00u, 0x3C00u, 0x3C00u, 0x3C00u,
      0x3C00u, 0x3C00u, 0x3C00u, 0x3C00u};
  const uint16_t half_minimum_subnormal[8] = {
      0x0001u, 0x0001u, 0x0001u, 0x0001u,
      0x0001u, 0x0001u, 0x0001u, 0x0001u};
  std::memcpy(cpu.context().vector[1], half_one, sizeof(half_one));
  std::memcpy(cpu.context().vector[2], half_minimum_subnormal,
              sizeof(half_minimum_subnormal));
  cpu.context().fpsr = 0;
  A64CallResult half_inexact =
      Run(cpu, memory, base,
          {
              0x4E421420u,  // fadd v0.8h, v1.8h, v2.8h
              0xD65F03C0u,
          });
  uint16_t half_rounded_one = 0;
  std::memcpy(&half_rounded_one, cpu.context().vector[0],
              sizeof(half_rounded_one));
  const bool half_inexact_ok =
      half_inexact.ok && half_rounded_one == 0x3C00u &&
      (cpu.context().fpsr & (0x1u | 0x10u)) == 0x10u;

  const uint16_t half_infinity_values[8] = {
      0x7C00u, 0x7C00u, 0x7C00u, 0x7C00u,
      0x7C00u, 0x7C00u, 0x7C00u, 0x7C00u};
  const uint16_t half_negative_infinity_values[8] = {
      0xFC00u, 0xFC00u, 0xFC00u, 0xFC00u,
      0xFC00u, 0xFC00u, 0xFC00u, 0xFC00u};
  std::memcpy(cpu.context().vector[1], half_infinity_values,
              sizeof(half_infinity_values));
  std::memcpy(cpu.context().vector[2], half_negative_infinity_values,
              sizeof(half_negative_infinity_values));
  uint8_t half_trap_untouched[16];
  std::memset(half_trap_untouched, 0x5A, sizeof(half_trap_untouched));
  std::memcpy(cpu.context().vector[0], half_trap_untouched,
              sizeof(half_trap_untouched));
  cpu.context().fpsr = 0;
  cpu.context().fpcr = 0x100u;
  A64CallResult half_invalid_trap =
      Run(cpu, memory, base,
          {
              0x4E421420u,  // fadd v0.8h, v1.8h, v2.8h
              0xD65F03C0u,
          });
  cpu.context().fpcr = 0;
  const bool half_invalid_trap_ok =
      !half_invalid_trap.ok &&
      cpu.LastFault() == A64FaultKind::kFpe &&
      (cpu.context().fpsr & 0x1u) != 0 &&
      std::memcmp(cpu.context().vector[0], half_trap_untouched,
                  sizeof(half_trap_untouched)) == 0;

  const bool half_fp_flags_ok =
      half_underflow_ok && half_overflow_ok && half_inexact_ok &&
      half_invalid_trap_ok;
  pass &= half_fp_flags_ok;
  if (!half_fp_flags_ok) {
    std::cerr << "half FP flags: underflow=" << half_underflow_ok
              << " overflow=" << half_overflow_ok
              << " inexact=" << half_inexact_ok
              << " invalid_trap=" << half_invalid_trap_ok
              << " fpsr=0x" << std::hex << cpu.context().fpsr
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << half_invalid_trap.error << std::dec << "\n";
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

  const float fma_accumulator[4] = {1.0f, 2.0f, 3.0f, 4.0f};
  const float fma_left[4] = {2.0f, 3.0f, 4.0f, 5.0f};
  const float fma_right[4] = {0.5f, -0.5f, 1.5f, -1.5f};
  std::memcpy(cpu.context().vector[0], fma_accumulator,
              sizeof(fma_accumulator));
  std::memcpy(cpu.context().vector[1], fma_left, sizeof(fma_left));
  std::memcpy(cpu.context().vector[2], fma_right, sizeof(fma_right));
  A64CallResult fmla = Run(cpu, memory, base,
                           {
                               0x4E22CC20u,  // fmla v0.4s, v1.4s, v2.4s
                               0xD65F03C0u,
                           });
  bool fmla_ok = fmla.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    fmla_ok &= BitsFloat(bits) ==
               std::fma(fma_left[lane], fma_right[lane],
                        fma_accumulator[lane]);
  }
  std::memcpy(cpu.context().vector[0], fma_accumulator,
              sizeof(fma_accumulator));
  A64CallResult fmls = Run(cpu, memory, base,
                           {
                               0x4EA2CC20u,  // fmls v0.4s, v1.4s, v2.4s
                               0xD65F03C0u,
                           });
  bool fmls_ok = fmls.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    fmls_ok &= BitsFloat(bits) ==
               std::fma(-fma_left[lane], fma_right[lane],
                        fma_accumulator[lane]);
  }
  pass &= fmla_ok && fmls_ok;
  if (!fmla_ok || !fmls_ok) {
    std::cerr << "vector FMA: fmla=" << fmla_ok
              << " fmls=" << fmls_ok << " errors=" << fmla.error << " / "
              << fmls.error << "\n";
  }

  const float pairwise_left[4] = {1.0f, 2.0f, 3.0f, 4.0f};
  const float pairwise_right[4] = {5.0f, 6.0f, 7.0f, 8.0f};
  std::memcpy(cpu.context().vector[1], pairwise_left,
              sizeof(pairwise_left));
  std::memcpy(cpu.context().vector[2], pairwise_right,
              sizeof(pairwise_right));
  A64CallResult faddp = Run(cpu, memory, base,
                            {
                                0x6E22D420u,  // faddp v0.4s, v1.4s, v2.4s
                                0xD65F03C0u,
                            });
  const float faddp_expected[4] = {3.0f, 7.0f, 11.0f, 15.0f};
  bool faddp_ok = faddp.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    faddp_ok &= BitsFloat(bits) == faddp_expected[lane];
  }
  A64CallResult fmaxp = Run(cpu, memory, base,
                            {
                                0x6E22F420u,  // fmaxp v0.4s, v1.4s, v2.4s
                                0xD65F03C0u,
                            });
  const float fmaxp_expected[4] = {2.0f, 4.0f, 6.0f, 8.0f};
  bool fmaxp_ok = fmaxp.ok;
  for (size_t lane = 0; lane < 4; ++lane) {
    uint32_t bits = 0;
    std::memcpy(&bits, cpu.context().vector[0] + lane * 4, 4);
    fmaxp_ok &= BitsFloat(bits) == fmaxp_expected[lane];
  }
  pass &= faddp_ok && fmaxp_ok;
  if (!faddp_ok || !fmaxp_ok) {
    std::cerr << "vector pairwise FP: faddp=" << faddp_ok
              << " fmaxp=" << fmaxp_ok << " errors=" << faddp.error << " / "
              << fmaxp.error << "\n";
  }
  const uint32_t pairwise_nan_left[4] = {
      0x7F800033u, 0x40000000u, 0x40400000u, 0x40800000u};
  std::memcpy(cpu.context().vector[1], pairwise_nan_left,
              sizeof(pairwise_nan_left));
  cpu.context().fpsr = 0;
  A64CallResult fmaxp_nan = Run(cpu, memory, base,
                                {
                                    0x6E22F420u,  // fmaxp v0.4s
                                    0xD65F03C0u,
                                });
  uint32_t fmaxp_nan_lanes[4] = {};
  std::memcpy(fmaxp_nan_lanes, cpu.context().vector[0],
              sizeof(fmaxp_nan_lanes));
  const bool fmaxp_nan_ok =
      fmaxp_nan.ok && fmaxp_nan_lanes[0] == 0x7FC00033u &&
      fmaxp_nan_lanes[1] == 0x40800000u &&
      (cpu.context().fpsr & 0x1Fu) == 0x1u;
  pass &= fmaxp_nan_ok;
  if (!fmaxp_nan_ok) {
    std::cerr << "pairwise FP NaN: lane0=0x" << std::hex
              << fmaxp_nan_lanes[0] << " lane1=0x" << fmaxp_nan_lanes[1]
              << " fpsr=0x" << cpu.context().fpsr << std::dec
              << " error=" << fmaxp_nan.error << "\n";
  }

  std::memcpy(cpu.context().vector[1], pairwise_left,
              sizeof(pairwise_left));
  A64CallResult fmaxv = Run(cpu, memory, base,
                            {
                                0x6E30F820u,  // fmaxv s0, v1.4s
                                0xD65F03C0u,
                            });
  A64CallResult fminv = Run(cpu, memory, base,
                            {
                                0x6EB0F820u,  // fminv s0, v1.4s
                                0xD65F03C0u,
                            });
  uint32_t fmaxv_bits = 0;
  uint32_t fminv_bits = 0;
  std::memcpy(&fmaxv_bits, cpu.context().vector[0], 4);
  std::memcpy(&fminv_bits, cpu.context().vector[0], 4);
  // fminv overwrites v0, so re-run fmaxv to observe its result.
  std::memset(cpu.context().vector[0], 0xA7, 16);
  fmaxv = Run(cpu, memory, base,
              {
                  0x6E30F820u,  // fmaxv s0, v1.4s
                  0xD65F03C0u,
              });
  std::memcpy(&fmaxv_bits, cpu.context().vector[0], 4);
  uint32_t reduce_upper_lanes[3] = {};
  std::memcpy(reduce_upper_lanes, cpu.context().vector[0] + 4,
              sizeof(reduce_upper_lanes));
  const bool reduce_upper_zero =
      reduce_upper_lanes[0] == 0 && reduce_upper_lanes[1] == 0 &&
      reduce_upper_lanes[2] == 0;
  const bool fp_reduce_ok = fmaxv.ok && fminv.ok &&
                            BitsFloat(fmaxv_bits) == 4.0f &&
                            BitsFloat(fminv_bits) == 1.0f &&
                            reduce_upper_zero;
  pass &= fp_reduce_ok;
  if (!fp_reduce_ok) {
    std::cerr << "vector FP reduce: fmaxv=" << BitsFloat(fmaxv_bits)
              << " fminv=" << BitsFloat(fminv_bits)
              << " upper_zero=" << reduce_upper_zero
              << " errors=" << fmaxv.error << " / " << fminv.error << "\n";
  }
  const uint32_t reduce_nan_left[4] = {
      0x3F800000u, 0x40000000u, 0x7F800044u, 0x40800000u};
  std::memcpy(cpu.context().vector[1], reduce_nan_left,
              sizeof(reduce_nan_left));
  cpu.context().fpsr = 0;
  A64CallResult fmaxv_nan = Run(cpu, memory, base,
                                {
                                    0x6E30F820u,  // fmaxv s0, v1.4s
                                    0xD65F03C0u,
                                });
  uint32_t fmaxv_nan_bits = 0;
  std::memcpy(&fmaxv_nan_bits, cpu.context().vector[0],
              sizeof(fmaxv_nan_bits));
  const bool fp_reduce_nan_ok =
      fmaxv_nan.ok && fmaxv_nan_bits == 0x7FC00044u &&
      (cpu.context().fpsr & 0x1Fu) == 0x1u;
  pass &= fp_reduce_nan_ok;
  if (!fp_reduce_nan_ok) {
    std::cerr << "FP reduce NaN: lane=0x" << std::hex << fmaxv_nan_bits
              << " fpsr=0x" << cpu.context().fpsr << std::dec
              << " error=" << fmaxv_nan.error << "\n";
  }
  if (!pass) {
    std::cerr << "vector FP summary: fadd=" << fadd_result
              << " fsub=" << fsub_result << " fabd=" << fabd_result
              << " maxnm=" << maxnm.ok << " compare=" << compare.ok
              << " sqrt=" << sqrt_ok << " half=" << half_add.ok
              << " int_to_fp=" << int_to_float_ok
              << " fp_to_int=" << float_to_int_ok
              << " narrow=" << narrow_ok << " widen=" << widen_ok
              << " fmla=" << fmla_ok << " fmls=" << fmls_ok
              << " faddp=" << faddp_ok << " fmaxp=" << fmaxp_ok
              << " reduce=" << fp_reduce_ok << "\n";
  }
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

  // 回归：32 位 LSE 原子的操作数必须按 32 位取掩码。曾被算成 24 位，把
  // fetch_add(-1) 的 0xFFFFFFFF 截成 +0x00FFFFFF，引用计数每次漂移 2^24。
  memory.WriteU32(acquire_data, 0x00F44E9Fu);
  A64CallResult ldaddal_neg = Run(cpu, memory, base,
                                  {
                                      0xB8E00041u,  // ldaddal w0,w1,[x2]
                                      0xD65F03C0u,
                                  },
                                  {0xFFFFFFFFu, 0, acquire_data});
  memory.ReadU32(acquire_data, &acquire_value);
  pass &= ldaddal_neg.ok && cpu.context().x[1] == 0x00F44E9Fu &&
          acquire_value == 0x00F44E9Eu;

  memory.WriteU32(acquire_data, 8);
  A64CallResult swpal = Run(cpu, memory, base,
                            {
                                0xB8E08041u,  // swpal w0,w1,[x2]
                                0xD65F03C0u,
                            },
                            {0x55, 0, acquire_data});
  memory.ReadU32(acquire_data, &acquire_value);
  pass &= swpal.ok && cpu.context().x[1] == 8 && acquire_value == 0x55;

  // 回归：CAS 必须把内存旧值写回「期望寄存器 Xs」，而不是新值寄存器 Xt。旧实现
  // 写错寄存器后，调用方拿 Xs 判断 CAS 成败就永远成立——无锁队列的失败 CAS 被
  // 当成成功，同一个元素会被两个消费者同时取走并二次析构（实测高德地图引擎因此
  // 在 libamapr.so 踩到虚表 deleting-dtor 槽位的 llvm.trap）。
  memory.WriteU32(acquire_data, 7);
  A64CallResult casal_hit = Run(cpu, memory, base,
                                {
                                    0x88E0FC41u,  // casal w0,w1,[x2]
                                    0xD65F03C0u,
                                },
                                {7, 9, acquire_data});
  memory.ReadU32(acquire_data, &acquire_value);
  pass &= casal_hit.ok && acquire_value == 9 && cpu.context().x[0] == 7 &&
          cpu.context().x[1] == 9;
  if (!casal_hit.ok || acquire_value != 9 || cpu.context().x[0] != 7 ||
      cpu.context().x[1] != 9) {
    std::cerr << "casal hit: ok=" << casal_hit.ok << " mem=0x" << std::hex
              << acquire_value << " x0=0x" << cpu.context().x[0] << " x1=0x"
              << cpu.context().x[1] << std::dec
              << " error=" << casal_hit.error << "\n";
  }

  memory.WriteU32(acquire_data, 7);
  A64CallResult casal_miss = Run(cpu, memory, base,
                                 {
                                     0x88E0FC41u,  // casal w0,w1,[x2]
                                     0xD65F03C0u,
                                 },
                                 {3, 9, acquire_data});
  memory.ReadU32(acquire_data, &acquire_value);
  pass &= casal_miss.ok && acquire_value == 7 && cpu.context().x[0] == 7 &&
          cpu.context().x[1] == 9;
  if (!casal_miss.ok || acquire_value != 7 || cpu.context().x[0] != 7 ||
      cpu.context().x[1] != 9) {
    std::cerr << "casal miss: ok=" << casal_miss.ok << " mem=0x" << std::hex
              << acquire_value << " x0=0x" << cpu.context().x[0] << " x1=0x"
              << cpu.context().x[1] << std::dec
              << " error=" << casal_miss.error << "\n";
  }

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

bool TestAdvancedSimdInteger(A64Cpu& cpu, GuestAddressSpace& memory,
                             uintptr_t base) {
  bool pass = true;
  const uint8_t unary_source[16] = {
      0x80, 0xFF, 0x01, 0x7F, 0x02, 0xFE, 0x03, 0xFD,
      0x04, 0xFC, 0x05, 0xFB, 0x06, 0xFA, 0x07, 0xF9,
  };
  std::memcpy(cpu.context().vector[1], unary_source, sizeof(unary_source));
  A64CallResult unary = Run(cpu, memory, base,
                            {
                                0x4E20B820u,  // abs v0.16b, v1.16b
                                0x6E20B822u,  // neg v2.16b, v1.16b
                                0x6E205823u,  // mvn v3.16b, v1.16b
                                0x4E200824u,  // rev64 v4.16b, v1.16b
                                0x6E200825u,  // rev32 v5.16b, v1.16b
                                0x4E201826u,  // rev16 v6.16b, v1.16b
                                0x6E605827u,  // rbit v7.16b, v1.16b
                                0x6E204828u,  // clz v8.16b, v1.16b
                                0x6E604829u,  // clz v9.8h, v1.8h
                                0x6EA0482Au,  // clz v10.4s, v1.4s
                                0xD65F03C0u,
                            });
  bool unary_ok = unary.ok;
  auto check_bytes = [&](int reg, const uint8_t (&expected)[16]) {
    return std::memcmp(cpu.context().vector[reg], expected,
                       sizeof(expected)) == 0;
  };
  uint8_t expected_abs[16] = {};
  uint8_t expected_neg[16] = {};
  uint8_t expected_not[16] = {};
  uint8_t expected_rev64[16] = {};
  uint8_t expected_rev32[16] = {};
  uint8_t expected_rev16[16] = {};
  uint8_t expected_rbit[16] = {};
  uint8_t expected_clz[16] = {};
  uint16_t expected_clz_half[8] = {};
  uint32_t expected_clz_word[4] = {};
  for (size_t index = 0; index < 16; ++index) {
    const uint8_t value = unary_source[index];
    expected_abs[index] =
        value < 0x80 ? value
                     : value == 0x80 ? 0x80
                                     : static_cast<uint8_t>(0u - value);
    expected_neg[index] = static_cast<uint8_t>(0u - value);
    expected_not[index] = static_cast<uint8_t>(~value);
    expected_rev64[index] =
        unary_source[(index / 8) * 8 + 7 - index % 8];
    expected_rev32[index] =
        unary_source[(index / 4) * 4 + 3 - index % 4];
    expected_rev16[index] =
        unary_source[(index / 2) * 2 + 1 - index % 2];
    for (unsigned bit = 0; bit < 8; ++bit) {
      expected_rbit[index] |=
          ((value >> bit) & 1u) << (7 - bit);
    }
    uint8_t remaining = value;
    while (remaining != 0 && (remaining & 0x80u) == 0) {
      ++expected_clz[index];
      remaining <<= 1;
    }
    const size_t half_index = index / 2;
    std::memcpy(&expected_clz_half[half_index],
                unary_source + half_index * 2, sizeof(uint16_t));
    const size_t word_index = index / 4;
    std::memcpy(&expected_clz_word[word_index],
                unary_source + word_index * 4, sizeof(uint32_t));
  }
  for (uint16_t& value : expected_clz_half) {
    uint16_t remaining = value;
    value = 0;
    while (remaining != 0 && (remaining & 0x8000u) == 0) {
      ++value;
      remaining <<= 1;
    }
    if (remaining == 0) value = 16;
  }
  for (uint32_t& value : expected_clz_word) {
    uint32_t remaining = value;
    value = 0;
    while (remaining != 0 && (remaining & 0x80000000u) == 0) {
      ++value;
      remaining <<= 1;
    }
    if (remaining == 0) value = 32;
  }
  unary_ok &= check_bytes(0, expected_abs);
  unary_ok &= check_bytes(2, expected_neg);
  unary_ok &= check_bytes(3, expected_not);
  unary_ok &= check_bytes(4, expected_rev64);
  unary_ok &= check_bytes(5, expected_rev32);
  unary_ok &= check_bytes(6, expected_rev16);
  unary_ok &= check_bytes(7, expected_rbit);
  unary_ok &= check_bytes(8, expected_clz);
  unary_ok &= std::memcmp(cpu.context().vector[9], expected_clz_half,
                          sizeof(expected_clz_half)) == 0;
  unary_ok &= std::memcmp(cpu.context().vector[10], expected_clz_word,
                          sizeof(expected_clz_word)) == 0;
  pass &= unary_ok;
  if (!unary_ok) {
    std::cerr << "advanced unary SIMD: error=" << unary.error << "\n";
  }

  const int32_t compare_left[4] = {-2, 5, 0,
                                   std::numeric_limits<int32_t>::min()};
  const int32_t compare_right[4] = {
      1, -5, 0, std::numeric_limits<int32_t>::max()};
  std::memcpy(cpu.context().vector[1], compare_left, sizeof(compare_left));
  std::memcpy(cpu.context().vector[2], compare_right, sizeof(compare_right));
  A64CallResult compare = Run(cpu, memory, base,
                              {
                                  0x6EA28C20u,  // cmeq v0.4s, v1.4s, v2.4s
                                  0x4EA23C23u,  // cmge v3.4s, v1.4s, v2.4s
                                  0x4EA23424u,  // cmgt v4.4s, v1.4s, v2.4s
                                  0x6EA23425u,  // cmhi v5.4s, v1.4s, v2.4s
                                  0x6EA23C26u,  // cmhs v6.4s, v1.4s, v2.4s
                                  0x4EA28C27u,  // cmtst v7.4s, v1.4s, v2.4s
                                  0xD65F03C0u,
                              });
  const bool compare_expected[6][4] = {
      {false, false, true, false},
      {false, true, true, false},
      {false, true, false, false},
      {true, false, false, true},
      {true, false, true, true},
      {false, true, false, false},
  };
  bool compare_ok = compare.ok;
  for (size_t operation = 0; operation < 6; ++operation) {
    const int reg = operation == 0 ? 0 : static_cast<int>(operation + 2);
    for (size_t lane = 0; lane < 4; ++lane) {
      uint32_t value = 0;
      std::memcpy(&value, cpu.context().vector[reg] + lane * 4,
                  sizeof(value));
      const uint32_t expected =
          compare_expected[operation][lane] ? UINT32_MAX : 0;
      if (value != expected) {
        std::cerr << "compare mismatch op=" << operation
                  << " reg=" << reg << " lane=" << lane << " got=0x"
                  << std::hex << value << " expected=0x" << expected
                  << std::dec << "\n";
      }
      compare_ok &= value == expected;
    }
  }
  pass &= compare_ok;
  if (!compare_ok) {
    std::cerr << "advanced compare SIMD: ok=" << compare.ok
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << compare.error << "\n";
    for (int reg = 0; reg <= 7; ++reg) {
      std::cerr << "  v" << reg << "=";
      for (size_t lane = 0; lane < 4; ++lane) {
        uint32_t value = 0;
        std::memcpy(&value, cpu.context().vector[reg] + lane * 4,
                    sizeof(value));
        std::cerr << "0x" << std::hex << value << " ";
      }
      std::cerr << std::dec << "\n";
    }
  }

  const uint8_t pairwise_left[16] = {
      0x80, 0x7F, 0xFF, 0x01, 0x02, 0xFD, 0x03, 0xFC,
      0x04, 0xFB, 0x05, 0xFA, 0x06, 0xF9, 0x07, 0xF8,
  };
  const uint8_t pairwise_right[16] = {
      0x02, 0xFF, 0x10, 0xEF, 0x20, 0xDF, 0x30, 0xCF,
      0x40, 0xBF, 0x50, 0xAF, 0x60, 0x9F, 0x70, 0x8F,
  };
  std::memcpy(cpu.context().vector[1], pairwise_left, sizeof(pairwise_left));
  std::memcpy(cpu.context().vector[2], pairwise_right,
              sizeof(pairwise_right));
  A64CallResult pairwise = Run(cpu, memory, base,
                               {
                                   0x4E22A420u,  // smaxp v0.16b,v1.16b,v2.16b
                                   0x4E22AC23u,  // sminp v3.16b,v1.16b,v2.16b
                                   0x6E22A424u,  // umaxp v4.16b,v1.16b,v2.16b
                                   0x6E22AC25u,  // uminp v5.16b,v1.16b,v2.16b
                                   0xD65F03C0u,
                               });
  const uint8_t pairwise_expected[4][16] = {
      {0x7F, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
       0x02, 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70},
      {0x80, 0xFF, 0xFD, 0xFC, 0xFB, 0xFA, 0xF9, 0xF8,
       0xFF, 0xEF, 0xDF, 0xCF, 0xBF, 0xAF, 0x9F, 0x8F},
      {0x80, 0xFF, 0xFD, 0xFC, 0xFB, 0xFA, 0xF9, 0xF8,
       0xFF, 0xEF, 0xDF, 0xCF, 0xBF, 0xAF, 0x9F, 0x8F},
      {0x7F, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
       0x02, 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70},
  };
  bool pairwise_ok = pairwise.ok;
  for (size_t operation = 0; operation < 4; ++operation) {
    const int reg = operation == 0 ? 0 : static_cast<int>(operation + 2);
    pairwise_ok &=
        std::memcmp(cpu.context().vector[reg], pairwise_expected[operation],
                    sizeof(pairwise_expected[operation])) == 0;
  }
  pass &= pairwise_ok;
  if (!pairwise_ok) {
    std::cerr << "advanced pairwise SIMD: error=" << pairwise.error << "\n";
    for (int reg = 0; reg <= 5; ++reg) {
      std::cerr << "  v" << reg << "=";
      for (size_t lane = 0; lane < 16; ++lane) {
        std::cerr << std::hex
                  << static_cast<unsigned>(cpu.context().vector[reg][lane])
                  << " ";
      }
      std::cerr << std::dec << "\n";
    }
  }

  const int16_t narrow_source[8] = {
      127, 128, -129, -32768, 32767, -1, 256, -256,
  };
  std::memcpy(cpu.context().vector[1], narrow_source,
              sizeof(narrow_source));
  std::memset(cpu.context().vector[4], 0xAA, 16);
  std::memset(cpu.context().vector[5], 0x55, 16);
  cpu.context().fpsr = 0;
  A64CallResult narrow = Run(cpu, memory, base,
                             {
                                 0x0E214822u,  // sqxtn v2.8b, v1.8h
                                 0x2E214823u,  // uqxtn v3.8b, v1.8h
                                 0x4E214824u,  // sqxtn2 v4.16b, v1.8h
                                 0x6E214825u,  // uqxtn2 v5.16b, v1.8h
                                 0xD65F03C0u,
                             });
  const uint8_t signed_narrow_expected[8] = {
      127, 127, 128, 128, 127, 255, 127, 128,
  };
  const uint8_t unsigned_narrow_expected[8] = {
      127, 128, 255, 255, 255, 255, 255, 255,
  };
  bool narrow_ok = narrow.ok && (cpu.context().fpsr & (1u << 27)) != 0;
  narrow_ok &= std::memcmp(cpu.context().vector[2], signed_narrow_expected,
                           sizeof(signed_narrow_expected)) == 0;
  narrow_ok &= std::memcmp(cpu.context().vector[3], unsigned_narrow_expected,
                           sizeof(unsigned_narrow_expected)) == 0;
  narrow_ok &=
      std::all_of(cpu.context().vector[4], cpu.context().vector[4] + 8,
                  [](uint8_t value) { return value == 0xAA; });
  narrow_ok &=
      std::all_of(cpu.context().vector[5], cpu.context().vector[5] + 8,
                  [](uint8_t value) { return value == 0x55; });
  narrow_ok &= std::memcmp(cpu.context().vector[4] + 8,
                           signed_narrow_expected,
                           sizeof(signed_narrow_expected)) == 0;
  narrow_ok &= std::memcmp(cpu.context().vector[5] + 8,
                           unsigned_narrow_expected,
                           sizeof(unsigned_narrow_expected)) == 0;
  pass &= narrow_ok;
  if (!narrow_ok) {
    std::cerr << "advanced narrow SIMD: error=" << narrow.error
              << " fpsr=0x" << std::hex << cpu.context().fpsr << std::dec
              << "\n";
  }

  const int16_t multiply_left[8] = {
      32767, -32768, 1, -2, 16384, -16384, 12345, -12345};
  const int16_t multiply_right[8] = {
      32767, -32768, 1, 3, 2, 2, -2, 2};
  std::memcpy(cpu.context().vector[1], multiply_left,
              sizeof(multiply_left));
  std::memcpy(cpu.context().vector[3], multiply_right,
              sizeof(multiply_right));
  cpu.context().fpsr = 0;
  A64CallResult multiply = Run(cpu, memory, base,
                               {
                                   0x4E63B422u,  // sqdmulh v2.8h,v1.8h,v3.8h
                                   0x6E63B424u,  // sqrdmulh v4.8h,v1.8h,v3.8h
                                   0xD65F03C0u,
                               });
  const int16_t multiply_expected[8] = {
      32766, 32767, 0, -1, 1, -1, -1, -1};
  const int16_t rounding_expected[8] = {
      32766, 32767, 0, 0, 1, -1, -1, -1};
  bool multiply_ok = multiply.ok && (cpu.context().fpsr & (1u << 27)) != 0;
  multiply_ok &= std::memcmp(cpu.context().vector[2], multiply_expected,
                             sizeof(multiply_expected)) == 0;
  multiply_ok &= std::memcmp(cpu.context().vector[4], rounding_expected,
                             sizeof(rounding_expected)) == 0;
  pass &= multiply_ok;
  if (!multiply_ok) {
    std::cerr << "advanced multiply-high SIMD: error=" << multiply.error
              << " fpsr=0x" << std::hex << cpu.context().fpsr << std::dec
              << "\n";
  }

  A64CallResult invalid_pairwise =
      Run(cpu, memory, base,
          {
              0x4EE2A420u,  // smaxp with an invalid 2D shape
              0xD65F03C0u,
          });
  const bool invalid_pairwise_ok =
      !invalid_pairwise.ok && cpu.LastFault() == A64FaultKind::kIll;
  pass &= invalid_pairwise_ok;
  if (!invalid_pairwise_ok) {
    std::cerr << "invalid pairwise: ok=" << invalid_pairwise.ok
              << " fault=" << static_cast<int>(cpu.LastFault())
              << " error=" << invalid_pairwise.error << "\n";
  }
  return Check(pass,
               "extended NEON compare/pairwise/narrow/multiply-high semantics");
}

bool TestVectorNarrowAndLongMultiply(A64Cpu& cpu, GuestAddressSpace& memory,
                                     uintptr_t base) {
  bool pass = true;
  const int16_t shift_source[8] = {
      126, -130, 130, -127, 511, 512, -513, -512,
  };
  std::memcpy(cpu.context().vector[1], shift_source, sizeof(shift_source));
  std::memset(cpu.context().vector[8], 0xA5, 16);
  std::memset(cpu.context().vector[9], 0x5A, 16);
  cpu.context().fpsr = 0;
  A64CallResult narrow_shift = Run(cpu, memory, base,
                                   {
                                       0x0F0E9422u,  // sqshrn v2.8b,v1.8h,#2
                                       0x0F0E9C23u,  // sqrshrn v3.8b,v1.8h,#2
                                       0x2F0E9424u,  // uqshrn v4.8b,v1.8h,#2
                                       0x2F0E9C25u,  // uqrshrn v5.8b,v1.8h,#2
                                       0x2F0E8426u,  // sqshrun v6.8b,v1.8h,#2
                                       0x2F0E8C27u,  // sqrshrun v7.8b,v1.8h,#2
                                       0x4F0E9428u,  // sqshrn2 v8.16b,v1.8h,#2
                                       0x6F0E9429u,  // uqshrn2 v9.16b,v1.8h,#2
                                       0xD65F03C0u,
                                   });
  const uint8_t sqshrn_expected[8] = {
      31, 0xDF, 32, 0xE0, 127, 127, 0x80, 0x80};
  const uint8_t sqrshrn_expected[8] = {
      32, 0xE0, 33, 0xE0, 127, 127, 0x80, 0x80};
  const uint8_t uqshrn_expected[8] = {31, 255, 32, 255, 127, 128, 255, 255};
  const uint8_t uqrshrn_expected[8] = {
      32, 255, 33, 255, 128, 128, 255, 255};
  const uint8_t sqshrun_expected[8] = {31, 0, 32, 0, 127, 128, 0, 0};
  const uint8_t sqrshrun_expected[8] = {32, 0, 33, 0, 128, 128, 0, 0};
  bool narrow_shift_ok =
      narrow_shift.ok && (cpu.context().fpsr & (1u << 27)) != 0;
  narrow_shift_ok &=
      std::memcmp(cpu.context().vector[2], sqshrn_expected,
                  sizeof(sqshrn_expected)) == 0;
  narrow_shift_ok &=
      std::memcmp(cpu.context().vector[3], sqrshrn_expected,
                  sizeof(sqrshrn_expected)) == 0;
  narrow_shift_ok &=
      std::memcmp(cpu.context().vector[4], uqshrn_expected,
                  sizeof(uqshrn_expected)) == 0;
  narrow_shift_ok &=
      std::memcmp(cpu.context().vector[5], uqrshrn_expected,
                  sizeof(uqrshrn_expected)) == 0;
  narrow_shift_ok &=
      std::memcmp(cpu.context().vector[6], sqshrun_expected,
                  sizeof(sqshrun_expected)) == 0;
  narrow_shift_ok &=
      std::memcmp(cpu.context().vector[7], sqrshrun_expected,
                  sizeof(sqrshrun_expected)) == 0;
  narrow_shift_ok &=
      std::all_of(cpu.context().vector[8], cpu.context().vector[8] + 8,
                  [](uint8_t value) { return value == 0xA5; }) &&
      std::memcmp(cpu.context().vector[8] + 8, sqshrn_expected,
                  sizeof(sqshrn_expected)) == 0;
  narrow_shift_ok &=
      std::all_of(cpu.context().vector[9], cpu.context().vector[9] + 8,
                  [](uint8_t value) { return value == 0x5A; }) &&
      std::memcmp(cpu.context().vector[9] + 8, uqshrn_expected,
                  sizeof(uqshrn_expected)) == 0;
  pass &= narrow_shift_ok;
  if (!narrow_shift_ok) {
    std::cerr << "saturating shift narrow: error=" << narrow_shift.error
              << " fpsr=0x" << std::hex << cpu.context().fpsr << std::dec
              << "\n";
    for (int reg = 2; reg <= 9; ++reg) {
      std::cerr << "  v" << reg << "=";
      for (size_t lane = 0; lane < 16; ++lane) {
        std::cerr << std::hex
                  << static_cast<unsigned>(cpu.context().vector[reg][lane])
                  << " ";
      }
      std::cerr << std::dec << "\n";
    }
  }

  const int32_t word_shift_source[4] = {
      1000, -1000, 8388608, -8388608};
  std::memcpy(cpu.context().vector[1], word_shift_source,
              sizeof(word_shift_source));
  A64CallResult word_narrow_shift =
      Run(cpu, memory, base,
          {
              0x0F1D9420u,  // sqshrn v0.4h,v1.4s,#3
              0xD65F03C0u,
          });
  const int16_t word_narrow_expected[4] = {
      125, -125, std::numeric_limits<int16_t>::max(),
      std::numeric_limits<int16_t>::min()};
  const bool word_narrow_ok =
      word_narrow_shift.ok &&
      std::memcmp(cpu.context().vector[0], word_narrow_expected,
                  sizeof(word_narrow_expected)) == 0;
  pass &= word_narrow_ok;
  if (!word_narrow_ok) {
    std::cerr << "word narrow shift failed: " << word_narrow_shift.error
              << "\n";
  }

  const int64_t double_shift_source[2] = {
      std::numeric_limits<int64_t>::max(),
      std::numeric_limits<int64_t>::min()};
  std::memcpy(cpu.context().vector[1], double_shift_source,
              sizeof(double_shift_source));
  A64CallResult double_narrow_shift =
      Run(cpu, memory, base,
          {
              0x0F3C9422u,  // sqshrn v2.2s,v1.2d,#4
              0xD65F03C0u,
          });
  const int32_t double_narrow_expected[2] = {
      std::numeric_limits<int32_t>::max(),
      std::numeric_limits<int32_t>::min()};
  const bool double_narrow_ok =
      double_narrow_shift.ok &&
      std::memcmp(cpu.context().vector[2], double_narrow_expected,
                  sizeof(double_narrow_expected)) == 0;
  pass &= double_narrow_ok;
  if (!double_narrow_ok) {
    std::cerr << "double narrow shift failed: "
              << double_narrow_shift.error << "\n";
  }

  const int8_t multiply_left[16] = {
      -1, 2, -128, 127, 3, -4, 5, -6,
      7, -8, 9, -10, 11, -12, 13, -14};
  const int8_t multiply_right[16] = {
      2, -3, -128, 127, -5, 6, -7, 8,
      -9, 10, -11, 12, -13, 14, -15, 16};
  std::memcpy(cpu.context().vector[1], multiply_left,
              sizeof(multiply_left));
  std::memcpy(cpu.context().vector[2], multiply_right,
              sizeof(multiply_right));
  const int16_t accumulate_signed_seed[8] = {
      100, -100, 200, -200, 300, -300, 400, -400};
  const uint16_t accumulate_unsigned_seed[8] = {
      100, 200, 300, 400, 500, 600, 700, 800};
  std::memcpy(cpu.context().vector[4], accumulate_signed_seed,
              sizeof(accumulate_signed_seed));
  std::memcpy(cpu.context().vector[5], accumulate_unsigned_seed,
              sizeof(accumulate_unsigned_seed));
  A64CallResult long_multiply =
      Run(cpu, memory, base,
          {
              0x0E22C020u,  // smull v0.8h,v1.8b,v2.8b
              0x2E22C023u,  // umull v3.8h,v1.8b,v2.8b
              0x0E228024u,  // smlal v4.8h,v1.8b,v2.8b
              0x2E228025u,  // umlal v5.8h,v1.8b,v2.8b
              0x4E22C026u,  // smull2 v6.8h,v1.16b,v2.16b
              0xD65F03C0u,
          });
  int16_t smull_expected[8] = {};
  uint16_t umull_expected[8] = {};
  int16_t smlal_expected[8] = {};
  uint16_t umlal_expected[8] = {};
  int16_t smull2_expected[8] = {};
  for (size_t lane = 0; lane < 8; ++lane) {
    smull_expected[lane] =
        static_cast<int16_t>(multiply_left[lane] * multiply_right[lane]);
    umull_expected[lane] = static_cast<uint16_t>(
        static_cast<uint8_t>(multiply_left[lane]) *
        static_cast<uint8_t>(multiply_right[lane]));
    smlal_expected[lane] = static_cast<int16_t>(
        accumulate_signed_seed[lane] + smull_expected[lane]);
    umlal_expected[lane] = static_cast<uint16_t>(
        accumulate_unsigned_seed[lane] + umull_expected[lane]);
    smull2_expected[lane] = static_cast<int16_t>(
        multiply_left[lane + 8] * multiply_right[lane + 8]);
  }
  bool long_multiply_ok = long_multiply.ok;
  long_multiply_ok &=
      std::memcmp(cpu.context().vector[0], smull_expected,
                  sizeof(smull_expected)) == 0;
  long_multiply_ok &=
      std::memcmp(cpu.context().vector[3], umull_expected,
                  sizeof(umull_expected)) == 0;
  long_multiply_ok &=
      std::memcmp(cpu.context().vector[4], smlal_expected,
                  sizeof(smlal_expected)) == 0;
  long_multiply_ok &=
      std::memcmp(cpu.context().vector[5], umlal_expected,
                  sizeof(umlal_expected)) == 0;
  long_multiply_ok &=
      std::memcmp(cpu.context().vector[6], smull2_expected,
                  sizeof(smull2_expected)) == 0;
  pass &= long_multiply_ok;
  if (!long_multiply_ok) {
    std::cerr << "widening multiply-long: error=" << long_multiply.error
              << "\n";
    for (int reg : {0, 3, 4, 5, 6}) {
      std::cerr << "  v" << reg << "=";
      for (size_t lane = 0; lane < 8; ++lane) {
        uint16_t value = 0;
        std::memcpy(&value, cpu.context().vector[reg] + lane * 2,
                    sizeof(value));
        std::cerr << "0x" << std::hex << value << " ";
      }
      std::cerr << std::dec << "\n";
    }
  }

  const int16_t half_multiply_left[4] = {30000, -30000, 32767, -32768};
  const int16_t half_multiply_right[4] = {2, -3, 32767, -32768};
  std::memcpy(cpu.context().vector[1], half_multiply_left,
              sizeof(half_multiply_left));
  std::memcpy(cpu.context().vector[2], half_multiply_right,
              sizeof(half_multiply_right));
  A64CallResult half_multiply =
      Run(cpu, memory, base,
          {
              0x0E62C020u,  // smull v0.4s,v1.4h,v2.4h
              0x2E62C022u,  // umull v2.4s,v1.4h,v2.4h
              0xD65F03C0u,
          });
  const int32_t signed_half_expected[4] = {
      60000, 90000, 1073676289, 1073741824};
  const uint32_t unsigned_half_expected[4] = {
      60000, 35536u * 65533u, 32767u * 32767u,
      32768u * 32768u};
  const bool half_multiply_ok =
      half_multiply.ok &&
      std::memcmp(cpu.context().vector[0], signed_half_expected,
                  sizeof(signed_half_expected)) == 0 &&
      std::memcmp(cpu.context().vector[2], unsigned_half_expected,
                  sizeof(unsigned_half_expected)) == 0;
  pass &= half_multiply_ok;
  if (!half_multiply_ok) {
    std::cerr << "half multiply-long failed: " << half_multiply.error << "\n";
  }

  const int16_t signed_multiply_left[8] = {
      32767, -32768, 1000, -1000, 1, -2, 3, -4};
  const int16_t signed_multiply_right[8] = {
      32767, -32768, -1000, 1000, 5, -6, 7, -8};
  std::memcpy(cpu.context().vector[1], signed_multiply_left,
              sizeof(signed_multiply_left));
  std::memcpy(cpu.context().vector[2], signed_multiply_right,
              sizeof(signed_multiply_right));
  cpu.context().fpsr = 0;
  A64CallResult saturating_multiply =
      Run(cpu, memory, base,
          {
              0x0E62D020u,  // sqdmull v0.4s,v1.4h,v2.4h
              0x4E62D026u,  // sqdmull2 v6.4s,v1.8h,v2.8h
              0xD65F03C0u,
          });
  const int32_t saturating_expected[4] = {
      2147352578, std::numeric_limits<int32_t>::max(), -2000000, -2000000};
  const int32_t saturating_upper_expected[4] = {10, 24, 42, 64};
  bool saturating_multiply_ok =
      saturating_multiply.ok && (cpu.context().fpsr & (1u << 27)) != 0;
  saturating_multiply_ok &=
      std::memcmp(cpu.context().vector[0], saturating_expected,
                  sizeof(saturating_expected)) == 0;
  saturating_multiply_ok &=
      std::memcmp(cpu.context().vector[6], saturating_upper_expected,
                  sizeof(saturating_upper_expected)) == 0;
  pass &= saturating_multiply_ok;
  if (!saturating_multiply_ok) {
    std::cerr << "saturating multiply-long: error="
              << saturating_multiply.error << " fpsr=0x" << std::hex
              << cpu.context().fpsr << std::dec << "\n";
    for (int reg : {0, 6}) {
      std::cerr << "  v" << reg << "=";
      for (size_t lane = 0; lane < 4; ++lane) {
        int32_t value = 0;
        std::memcpy(&value, cpu.context().vector[reg] + lane * 4,
                    sizeof(value));
        std::cerr << value << " ";
      }
      std::cerr << "\n";
    }
  }

  const int32_t signed_word_multiply_left[2] = {
      std::numeric_limits<int32_t>::max(),
      std::numeric_limits<int32_t>::min()};
  const int32_t signed_word_multiply_right[2] = {
      std::numeric_limits<int32_t>::max(),
      std::numeric_limits<int32_t>::min()};
  std::memcpy(cpu.context().vector[1], signed_word_multiply_left,
              sizeof(signed_word_multiply_left));
  std::memcpy(cpu.context().vector[2], signed_word_multiply_right,
              sizeof(signed_word_multiply_right));
  cpu.context().fpsr = 0;
  A64CallResult word_saturating_multiply =
      Run(cpu, memory, base,
          {
              0x0EA2D020u,  // sqdmull v0.2d,v1.2s,v2.2s
              0xD65F03C0u,
          });
  const int64_t word_saturating_expected[2] = {
      9223372028264841218LL, std::numeric_limits<int64_t>::max()};
  const bool word_saturating_ok =
      word_saturating_multiply.ok &&
      (cpu.context().fpsr & (1u << 27)) != 0 &&
      std::memcmp(cpu.context().vector[0], word_saturating_expected,
                  sizeof(word_saturating_expected)) == 0;
  pass &= word_saturating_ok;
  if (!word_saturating_ok) {
    std::cerr << "word saturating multiply-long failed: "
              << word_saturating_multiply.error << "\n";
  }

  return Check(pass,
               "NEON saturating shift-narrow and widening multiply-long");
}

bool TestArmCrypto(A64Cpu& cpu, GuestAddressSpace& memory, uintptr_t base) {
  bool pass = true;
  const uint8_t aes_state[16] = {
      0x03, 0x14, 0x25, 0x36, 0x47, 0x58, 0x69, 0x7A,
      0x8B, 0x9C, 0xAD, 0xBE, 0xCF, 0xE0, 0xF1, 0x02,
  };
  const uint8_t aes_key[16] = {
      0x07, 0x24, 0x41, 0x5E, 0x7B, 0x98, 0xB5, 0xD2,
      0xEF, 0x0C, 0x29, 0x46, 0x63, 0x80, 0x9D, 0xBA,
  };
  std::memcpy(cpu.context().vector[0], aes_state, sizeof(aes_state));
  std::memcpy(cpu.context().vector[1], aes_key, sizeof(aes_key));
  A64CallResult aese = Run(cpu, memory, base,
                           {
                               0x4E284820u,  // aese v0.16b,v1.16b
                               0xD65F03C0u,
                           });
  const uint8_t aese_expected[16] = {
      0xF2, 0xBA, 0x5F, 0x6C, 0xEB, 0x60, 0x50, 0x45,
      0x43, 0xD0, 0x43, 0xC2, 0x91, 0x04, 0x86, 0x41,
  };
  const uint8_t aesd_expected[16] = {
      0x30, 0x90, 0x4F, 0x6F, 0x6D, 0x08, 0xB8, 0xE1,
      0x8C, 0x1F, 0x8C, 0x9A, 0xAA, 0x96, 0x93, 0xF7,
  };
  const uint8_t aesmc_expected[16] = {
      0x29, 0x72, 0x07, 0x58, 0x75, 0x36, 0x43, 0x0C,
      0xA1, 0xFA, 0x8F, 0xD0, 0x4D, 0x1E, 0xD0, 0x5F,
  };
  const uint8_t aesimc_expected[16] = {
      0x91, 0xDA, 0xBF, 0xF0, 0xAD, 0xDE, 0x9B, 0xE4,
      0x19, 0x52, 0x37, 0x78, 0x0F, 0x01, 0x92, 0x40,
  };
  bool aes_ok = aese.ok;
  aes_ok &= std::memcmp(cpu.context().vector[0], aese_expected,
                        sizeof(aese_expected)) == 0;
  std::memcpy(cpu.context().vector[0], aes_state, sizeof(aes_state));
  A64CallResult aesd = Run(cpu, memory, base,
                           {
                               0x4E285820u,  // aesd v0.16b,v1.16b
                               0xD65F03C0u,
                           });
  aes_ok &= aesd.ok &&
          std::memcmp(cpu.context().vector[0], aesd_expected,
                        sizeof(aesd_expected)) == 0;
  std::memcpy(cpu.context().vector[1], aes_state, sizeof(aes_state));
  A64CallResult aesmc = Run(cpu, memory, base,
                            {
                                0x4E286820u,  // aesmc v0.16b,v1.16b
                                0xD65F03C0u,
                            });
  aes_ok &= aesmc.ok &&
          std::memcmp(cpu.context().vector[0], aesmc_expected,
                        sizeof(aesmc_expected)) == 0;
  A64CallResult aesimc = Run(cpu, memory, base,
                             {
                                 0x4E287820u,  // aesimc v0.16b,v1.16b
                                 0xD65F03C0u,
                             });
  aes_ok &= aesimc.ok &&
          std::memcmp(cpu.context().vector[0], aesimc_expected,
                        sizeof(aesimc_expected)) == 0;
  pass &= aes_ok;
  if (!aes_ok) {
    std::cerr << "AES round operations failed: " << aese.error << " "
              << aesd.error << " " << aesmc.error << " " << aesimc.error
              << "\n";
  }

  uint8_t polynomial_left[16] = {};
  uint8_t polynomial_right[16] = {};
  for (size_t index = 0; index < 16; ++index) {
    polynomial_left[index] = static_cast<uint8_t>(index * 7 + 3);
    polynomial_right[index] = static_cast<uint8_t>(index * 11 + 5);
  }
  std::memcpy(cpu.context().vector[1], polynomial_left,
              sizeof(polynomial_left));
  std::memcpy(cpu.context().vector[2], polynomial_right,
              sizeof(polynomial_right));
  A64CallResult pmull = Run(cpu, memory, base,
                            {
                                0x0E22E020u,  // pmull v0.8h,v1.8b,v2.8b
                                0x4E22E023u,  // pmull2 v3.8h,v1.16b,v2.16b
                                0x0EE2E024u,  // pmull v4.1q,v1.1d,v2.1d
                                0x4EE2E025u,  // pmull2 v5.1q,v1.2d,v2.2d
                                0xD65F03C0u,
                            });
  const uint8_t pmull_low_expected[16] = {
      0x0F, 0x00, 0xA0, 0x00, 0xAB, 0x01, 0x50, 0x03,
      0x0F, 0x02, 0x08, 0x07, 0x83, 0x0B, 0x28, 0x0E,
  };
  const uint8_t pmull_high_expected[16] = {
      0x7F, 0x0C, 0xD0, 0x1A, 0x2B, 0x1F, 0x60, 0x18,
      0x6F, 0x29, 0x98, 0x2B, 0xC3, 0x36, 0x38, 0x38,
  };
  const uint8_t pmull_d_expected[16] = {
      0x0F, 0x12, 0xD8, 0xEC, 0x66, 0xCF, 0xF3, 0x8A,
      0xB6, 0xD8, 0x40, 0x22, 0x93, 0x42, 0x2C, 0x0E,
  };
  const uint8_t pmull2_d_expected[16] = {
      0x7F, 0x8E, 0x67, 0xC9, 0xAB, 0x4D, 0x66, 0xA4,
      0x08, 0x6B, 0xD2, 0xB1, 0x35, 0x47, 0x37, 0x38,
  };
  bool pmull_ok = pmull.ok;
  pmull_ok &= std::memcmp(cpu.context().vector[0], pmull_low_expected,
                          sizeof(pmull_low_expected)) == 0;
  pmull_ok &= std::memcmp(cpu.context().vector[3], pmull_high_expected,
                          sizeof(pmull_high_expected)) == 0;
  pmull_ok &= std::memcmp(cpu.context().vector[4], pmull_d_expected,
                          sizeof(pmull_d_expected)) == 0;
  pmull_ok &= std::memcmp(cpu.context().vector[5], pmull2_d_expected,
                          sizeof(pmull2_d_expected)) == 0;
  pass &= pmull_ok;
  if (!pmull_ok) {
    std::cerr << "PMULL operations failed: " << pmull.error << "\n";
  }

  const uint32_t sha_destination[4] = {
      0x11223344, 0x55667788, 0x99AABBCC, 0xDDEEFF00};
  const uint32_t sha_left[4] = {
      0x89ABCDEF, 0x01234567, 0xFEDCBA98, 0x76543210};
  const uint32_t sha_right[4] = {
      0x0F1E2D3C, 0x4B5A6978, 0x8796A5B4, 0xC3D2E1F0};
  for (int destination : {0, 3, 4, 5, 6, 7, 8, 9, 10, 11}) {
    std::memcpy(cpu.context().vector[destination], sha_destination,
                sizeof(sha_destination));
  }
  std::memcpy(cpu.context().vector[1], sha_left, sizeof(sha_left));
  std::memcpy(cpu.context().vector[2], sha_right, sizeof(sha_right));
  A64CallResult sha = Run(cpu, memory, base,
                          {
                              0x5E020020u,  // sha1c q0,s1,v2.4s
                              0x5E021023u,  // sha1p q3,s1,v2.4s
                              0x5E022024u,  // sha1m q4,s1,v2.4s
                              0x5E280825u,  // sha1h s5,s1
                              0x5E023026u,  // sha1su0 v6.4s,v1.4s,v2.4s
                              0x5E281827u,  // sha1su1 v7.4s,v1.4s
                              0x5E024028u,  // sha256h q8,q1,v2.4s
                              0x5E025029u,  // sha256h2 q9,q1,v2.4s
                              0x5E28282Au,  // sha256su0 v10.4s,v1.4s
                              0x5E02602Bu,  // sha256su1 v11.4s,v1.4s,v2.4s
                              0xD65F03C0u,
                          });
  const uint8_t sha1c_expected[16] = {
      0x78, 0xB9, 0x7A, 0x96, 0xA6, 0x0B, 0x47, 0x6D,
      0x3A, 0x7A, 0x8D, 0xA6, 0xCD, 0xC7, 0xAE, 0x55,
  };
  const uint8_t sha1p_expected[16] = {
      0xBD, 0x8B, 0xE3, 0x95, 0xB3, 0x6C, 0x10, 0xAE,
      0x06, 0x57, 0x5B, 0xE3, 0xBC, 0xA5, 0x8C, 0x73,
  };
  const uint8_t sha1m_expected[16] = {
      0x2F, 0xB5, 0x1E, 0x15, 0x64, 0x4D, 0xAC, 0x81,
      0xBB, 0x22, 0x98, 0xE6, 0xCD, 0xD8, 0xBF, 0x66,
  };
  const uint8_t sha1h_expected[16] = {
      0x7B, 0xF3, 0x6A, 0xE2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  const uint8_t sha1su0_expected[16] = {
      0xB4, 0xA5, 0x96, 0x87, 0xF0, 0xE1, 0xD2, 0xC3,
      0x97, 0xD3, 0x97, 0x97, 0x97, 0x5B, 0x1F, 0x1F,
  };
  const uint8_t sha1su1_expected[16] = {
      0x46, 0xEC, 0x02, 0x20, 0x21, 0x9A, 0x75, 0x57,
      0xB9, 0x13, 0xFD, 0xDF, 0x8D, 0x26, 0xD8, 0xFB,
  };
  const uint8_t sha256h_expected[16] = {
      0x70, 0xD4, 0xAE, 0x15, 0x1F, 0x16, 0xD2, 0x9F,
      0x40, 0x53, 0x79, 0x8F, 0x9D, 0x8D, 0xE2, 0xFA,
  };
  const uint8_t sha256h2_expected[16] = {
      0x64, 0xDD, 0x03, 0xE3, 0x35, 0x43, 0x79, 0x9D,
      0xDF, 0xB1, 0xFB, 0x15, 0x57, 0x28, 0xEB, 0xE6,
  };
  const uint8_t sha256su0_expected[16] = {
      0x8B, 0x4A, 0x06, 0x99, 0xEC, 0x9B, 0x5B, 0x7A,
      0x31, 0xF1, 0x70, 0x3F, 0x4C, 0xCB, 0x4C, 0x1B,
  };
  const uint8_t sha256su1_expected[16] = {
      0x3B, 0xAF, 0x92, 0x98, 0x4B, 0xBF, 0x39, 0x81,
      0xCC, 0x89, 0x5B, 0x12, 0x10, 0x2B, 0x7A, 0xD5,
  };
  bool sha_ok = sha.ok;
  sha_ok &= std::memcmp(cpu.context().vector[0], sha1c_expected,
                        sizeof(sha1c_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[3], sha1p_expected,
                        sizeof(sha1p_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[4], sha1m_expected,
                        sizeof(sha1m_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[5], sha1h_expected,
                        sizeof(sha1h_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[6], sha1su0_expected,
                        sizeof(sha1su0_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[7], sha1su1_expected,
                        sizeof(sha1su1_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[8], sha256h_expected,
                        sizeof(sha256h_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[9], sha256h2_expected,
                        sizeof(sha256h2_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[10], sha256su0_expected,
                        sizeof(sha256su0_expected)) == 0;
  sha_ok &= std::memcmp(cpu.context().vector[11], sha256su1_expected,
                        sizeof(sha256su1_expected)) == 0;
  pass &= sha_ok;
  if (!sha_ok) {
    std::cerr << "SHA operations failed: " << sha.error << "\n";
  }

  std::memcpy(cpu.context().vector[0], sha_right,
              sizeof(sha_right));
  std::memcpy(cpu.context().vector[1], sha_left, sizeof(sha_left));
  std::memcpy(cpu.context().vector[3], sha_destination,
              sizeof(sha_destination));
  A64CallResult sha_zero_operand =
      Run(cpu, memory, base,
          {
              0x5E004023u,  // sha256h q3,q1,v0.4s
              0xD65F03C0u,
          });
  pass &= sha_zero_operand.ok &&
          std::memcmp(cpu.context().vector[3], sha256h_expected,
                      sizeof(sha256h_expected)) == 0;
  if (!sha_zero_operand.ok ||
      std::memcmp(cpu.context().vector[3], sha256h_expected,
                  sizeof(sha256h_expected)) != 0) {
    std::cerr << "SHA zero-numbered source failed: "
              << sha_zero_operand.error << "\n";
  }

  const uint64_t sha512_destination[2] = {
      0x1122334455667788ULL, 0x99AABBCCDDEEFF00ULL};
  const uint64_t sha512_left[2] = {
      0x0F1E2D3C4B5A6978ULL, 0x8796A5B4C3D2E1F0ULL};
  const uint64_t sha512_right[2] = {
      0x0123456789ABCDEFULL, 0xFEDCBA9876543210ULL};
  for (int destination : {0, 4, 5, 6}) {
    std::memcpy(cpu.context().vector[destination], sha512_destination,
                sizeof(sha512_destination));
  }
  std::memcpy(cpu.context().vector[1], sha512_left, sizeof(sha512_left));
  std::memcpy(cpu.context().vector[2], sha512_right, sizeof(sha512_right));
  A64CallResult sha512 =
      Run(cpu, memory, base,
          {
              0xCE628020u,  // sha512h q0,q1,v2.2d
              0xCE628424u,  // sha512h2 q4,q1,v2.2d
              0xCEC08025u,  // sha512su0 v5.2d,v1.2d
              0xCE628826u,  // sha512su1 v6.2d,v1.2d,v2.2d
              0xD65F03C0u,
          });
  const uint8_t sha512h_expected[16] = {
      0xBE, 0x91, 0xC0, 0x52, 0xAF, 0x7F, 0x7D, 0xA6,
      0x88, 0x8B, 0x7A, 0x6E, 0xE6, 0xD7, 0xC5, 0x31,
  };
  const uint8_t sha512h2_expected[16] = {
      0x3E, 0x57, 0x33, 0x21, 0x48, 0xCF, 0x4B, 0x95,
      0x23, 0x2A, 0xC8, 0x35, 0x19, 0x63, 0x8E, 0x60,
  };
  const uint8_t sha512su0_expected[16] = {
      0x09, 0xC4, 0xF7, 0x90, 0x6E, 0xD5, 0xA1, 0x5E,
      0x07, 0xD9, 0x5F, 0x3F, 0xB6, 0xF0, 0x48, 0x19,
  };
  const uint8_t sha512su1_expected[16] = {
      0x85, 0xF0, 0x6B, 0x4D, 0x61, 0x89, 0x27, 0x48,
      0x89, 0x0D, 0x72, 0x6D, 0x27, 0xDE, 0x1C, 0xFB,
  };
  bool sha512_ok = sha512.ok;
  sha512_ok &= std::memcmp(cpu.context().vector[0], sha512h_expected,
                           sizeof(sha512h_expected)) == 0;
  sha512_ok &= std::memcmp(cpu.context().vector[4], sha512h2_expected,
                           sizeof(sha512h2_expected)) == 0;
  sha512_ok &= std::memcmp(cpu.context().vector[5], sha512su0_expected,
                           sizeof(sha512su0_expected)) == 0;
  sha512_ok &= std::memcmp(cpu.context().vector[6], sha512su1_expected,
                           sizeof(sha512su1_expected)) == 0;
  pass &= sha512_ok;
  if (!sha512_ok) {
    std::cerr << "SHA-512 operations failed: " << sha512.error << "\n";
  }

  uint8_t sha3_left[16] = {};
  uint8_t sha3_right[16] = {};
  uint8_t sha3_addend[16] = {};
  for (size_t index = 0; index < 16; ++index) {
    sha3_left[index] = static_cast<uint8_t>(index * 7 + 3);
    sha3_right[index] = static_cast<uint8_t>(index * 11 + 5);
    sha3_addend[index] = static_cast<uint8_t>(index * 13 + 9);
  }
  std::memcpy(cpu.context().vector[1], sha3_left, sizeof(sha3_left));
  std::memcpy(cpu.context().vector[2], sha3_right, sizeof(sha3_right));
  std::memcpy(cpu.context().vector[3], sha3_addend, sizeof(sha3_addend));
  A64CallResult sha3 =
      Run(cpu, memory, base,
          {
              0xCE020C27u,  // eor3 v7.16b,v1.16b,v2.16b,v3.16b
              0xCE220C28u,  // bcax v8.16b,v1.16b,v2.16b,v3.16b
              0xCE638C49u,  // rax1 v9.2d,v2.2d,v3.2d
              0xCE83344Au,  // xar v10.2d,v2.2d,v3.2d,#13
              0xD65F03C0u,
          });
  const uint8_t eor3_expected[16] = {
      0x0F, 0x0C, 0x29, 0x0E, 0x13, 0x50, 0x3D, 0x02,
      0x17, 0x54, 0xB1, 0xB6, 0x7B, 0x78, 0x45, 0x0A,
  };
  const uint8_t bcax_expected[16] = {
      0x07, 0x0A, 0x09, 0x1E, 0x1F, 0x12, 0x2D, 0x26,
      0x37, 0x42, 0x39, 0x36, 0x5F, 0x5A, 0x65, 0x4E,
  };
  const uint8_t rax1_expected[16] = {
      0x17, 0x3C, 0x5D, 0x46, 0x4B, 0xA8, 0xE9, 0x9A,
      0xBE, 0x94, 0x65, 0x4F, 0xC2, 0xF1, 0xE0, 0x33,
  };
  const uint8_t xar_expected[16] = {
      0xC0, 0xB1, 0x60, 0xB0, 0x83, 0xB0, 0x61, 0x30,
      0xC0, 0x37, 0x67, 0x31, 0x01, 0x31, 0x63, 0xB1,
  };
  bool sha3_ok = sha3.ok;
  sha3_ok &= std::memcmp(cpu.context().vector[7], eor3_expected,
                         sizeof(eor3_expected)) == 0;
  sha3_ok &= std::memcmp(cpu.context().vector[8], bcax_expected,
                         sizeof(bcax_expected)) == 0;
  sha3_ok &= std::memcmp(cpu.context().vector[9], rax1_expected,
                         sizeof(rax1_expected)) == 0;
  sha3_ok &= std::memcmp(cpu.context().vector[10], xar_expected,
                         sizeof(xar_expected)) == 0;
  pass &= sha3_ok;
  if (!sha3_ok) {
    std::cerr << "SHA-3 operations failed: " << sha3.error << "\n";
  }

  std::memcpy(cpu.context().vector[0], sha3_addend, sizeof(sha3_addend));
  std::memcpy(cpu.context().vector[1], sha3_left, sizeof(sha3_left));
  std::memcpy(cpu.context().vector[2], sha3_right, sizeof(sha3_right));
  A64CallResult eor3_zero =
      Run(cpu, memory, base,
          {
              0xCE010040u,  // eor3 v0.16b,v2.16b,v1.16b,v0.16b
              0xD65F03C0u,
          });
  pass &= eor3_zero.ok &&
          std::memcmp(cpu.context().vector[0], eor3_expected,
                      sizeof(eor3_expected)) == 0;
  if (!eor3_zero.ok ||
      std::memcmp(cpu.context().vector[0], eor3_expected,
                  sizeof(eor3_expected)) != 0) {
    std::cerr << "EOR3 register-zero encoding failed: " << eor3_zero.error
              << "\n";
  }
  return Check(
      pass,
      "ARMv8 AES, PMULL, SHA-1/256/512 and SHA-3 logical instructions");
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
  using nestvm::nativevm::A64JitInstructionCount;
  using nestvm::nativevm::SetA64JitEnabled;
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
    pass &= TestAdvancedSimdInteger(cpu, memory, base);
    pass &= TestVectorNarrowAndLongMultiply(cpu, memory, base);
    pass &= TestArmCrypto(cpu, memory, base);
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
