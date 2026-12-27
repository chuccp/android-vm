#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_crypto.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <mutex>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include "nativevm/native_types.h"



namespace nestvm::nativevm {
using namespace a64_internal;

bool A64Cpu::ExecuteScalarCtrl(uint32_t instruction, uint64_t current_pc,
                                     bool* handled,
                                     std::string* error) {
  static const bool trace = std::getenv("NESTVM_A64_TRACE") != nullptr;
  if ((instruction & 0xBFFFFC00u) == 0x2E303800u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const size_t lanes = (instruction & 0x40000000u) != 0 ? 16 : 8;
    uint16_t sum = 0;
    for (size_t lane = 0; lane < lanes; ++lane) {
      sum = static_cast<uint16_t>(sum + context_.vector[source][lane]);
    }
    std::memset(context_.vector[destination], 0, 16);
    std::memcpy(context_.vector[destination], &sum, sizeof(sum));
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xBFE0FC00u) == 0x0E000C00u) {
    const unsigned immediate = (instruction >> 16) & 0x1Fu;
    const size_t element_size =
        static_cast<size_t>(immediate & (~immediate + 1));
    if (element_size != 1 && element_size != 2 && element_size != 4 &&
        element_size != 8) {
      if (error != nullptr) *error = "nativevm: invalid SIMD DUP immediate";
      *handled = true; return false;
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint64_t value = element_size == 8
                               ? ReadZ(source)
                               : static_cast<uint32_t>(ReadZ(source));
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  // immh(bits[22:19]) 必须为 0：bit22..19 != 0 时是向量定点转换
  // （如 fcvtzu.2s v0,v0,#1 = 0x2F3FFC00），此前被过宽的掩码误吞进 MOVI。
  if (((instruction >> 19) & 0xFu) == 0 &&
      (instruction & 0x9F800400u) == 0x0F000400u) {
    const bool op = (instruction & 0x20000000u) != 0;
    const unsigned cmode = (instruction >> 12) & 0xFu;
    const uint64_t imm8 =
        (static_cast<uint64_t>((instruction >> 16) & 0x7u) << 5) |
        ((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (cmode == 0xFu) {
      // FMOV (vector, immediate)：op=0 单精度，op=1 双精度。
      // VFPExpandImm(imm8, N)：sign : NOT(b) : Replicate(b, E-3) :
      // imm8<5:4> : imm8<3:0> : Zeros(F-4)。
      const bool double_prec = op;
      if (double_prec && vector_size < 16u) {
        if (error != nullptr) *error = "nativevm: unsupported SIMD MOVI mode";
        *handled = true;
        return Fault(A64FaultKind::kIll, current_pc, "SIMD MOVI", error);
      }
      const unsigned exponent_bits = double_prec ? 11u : 8u;
      const unsigned fraction_bits = double_prec ? 52u : 23u;
      const uint64_t sign = (imm8 >> 7) & 1u;
      const uint64_t b = (imm8 >> 6) & 1u;
      uint64_t exp = (b ^ 1u) << (exponent_bits - 1);
      for (unsigned i = 0; i < exponent_bits - 3; ++i) {
        exp |= b << (exponent_bits - 2 - i);
      }
      exp |= ((imm8 >> 4) & 0x3u) << 1;
      const uint64_t frac = (imm8 & 0xFu) << (fraction_bits - 4);
      const uint64_t bits = (sign << (exponent_bits + fraction_bits)) |
                            (exp << fraction_bits) | frac;
      const size_t element_size = double_prec ? 8u : 4u;
      uint8_t output[16] = {};
      for (size_t offset = 0; offset < vector_size; offset += element_size) {
        std::memcpy(output + offset, &bits, element_size);
      }
      std::memcpy(context_.vector[destination], output, 16);
      context_.pc += 4;
      *handled = true;
      return true;
    }
    uint64_t expanded = 0;
    if (cmode <= 0x7u) {
      // cmode 0..7：32 位 LSL #(cmode/2*8)；奇数 cmode 是 ORR/BIC 的
      // 读改写形式（见下），偶数 cmode 是 MOVI/MVNI 覆写形式。
      const uint64_t word = imm8 << (((cmode >> 1) & 3u) * 8u);
      expanded = word | (word << 32);
    } else if (cmode <= 0xBu) {
      // cmode 8..B：16 位 LSL #0/#8 重复 4 次。
      const uint16_t half =
          static_cast<uint16_t>(imm8 << (((cmode >> 1) & 1u) * 8u));
      for (unsigned shift = 0; shift < 64; shift += 16) {
        expanded |= static_cast<uint64_t>(half) << shift;
      }
    } else if (cmode == 0xCu) {
      // MOVI/MVNI 2S/4S LSL #8, MSL #8：imm32 = (imm8 << 8) | 0xFF。
      const uint64_t word = (imm8 << 8) | 0xFFu;
      expanded = word | (word << 32);
    } else if (cmode == 0xDu) {
      // MOVI/MVNI 2S/4S LSL #16, MSL #16：imm32 = (imm8 << 16) | 0xFFFF。
      const uint64_t word = (imm8 << 16) | 0xFFFFu;
      expanded = word | (word << 32);
    } else {
      // cmode == 0xE：op=0 8 位字节重复；op=1 64 位位图（每个 bit 扩成
      // 一个 0xFF/0x00 字节，movi d0, #0xffffffff00000000 → imm8=0xF0）。
      if (!op) {
        for (unsigned shift = 0; shift < 64; shift += 8) {
          expanded |= imm8 << shift;
        }
      } else {
        for (unsigned byte = 0; byte < 8; ++byte) {
          if ((imm8 >> byte) & 1u) {
            expanded |= uint64_t{0xFF} << (byte * 8);
          }
        }
      }
    }
    // cmode 0..B 的奇数编码（1/3/5/7/9/B）不是覆写而是读改写：
    //   op=0 → ORR Vd, #imm（按位或）；op=1 → BIC Vd, #imm（按位清零）。
    // 这是 LLVM 会真实生成的热路径（如 bic v0.4h, #0xff, lsl #8），
    // 此前当作 MOVI 覆写/位移错算，会破坏邻接 lane 或直接报非法模式。
    const bool rmw = (cmode & 1u) != 0 && cmode <= 0xBu;
    uint64_t repeated[2] = {expanded, vector_size == 16 ? expanded : 0};
    if (rmw) {
      uint64_t current[2] = {0, 0};
      std::memcpy(current, context_.vector[destination], vector_size);
      if (!op) {
        current[0] |= repeated[0];
        if (vector_size == 16) current[1] |= repeated[1];
      } else {
        current[0] &= ~repeated[0];
        if (vector_size == 16) current[1] &= ~repeated[1];
      }
      std::memcpy(context_.vector[destination], current, 16);
    } else {
      if (op && cmode != 0xEu) {
        repeated[0] = ~expanded;
        repeated[1] = vector_size == 16 ? ~expanded : 0;
      }
      std::memcpy(context_.vector[destination], repeated, 16);
    }
    if (trace) {
      std::fprintf(stderr, "A64 MOVI cmode=%u imm8=0x%llx value=0x%llx\n",
                   cmode, static_cast<unsigned long long>(imm8),
                   static_cast<unsigned long long>(expanded));
    }
    context_.pc += 4;
    *handled = true;
    return true;
  }
  if ((instruction & 0xBFE0FC00u) == 0x0E000400u) {
    const unsigned imm5 = (instruction >> 16) & 0x1Fu;
    unsigned size = 0;
    if (imm5 != 0) {
      while ((imm5 & (1u << size)) == 0) ++size;
    }
    const unsigned index = imm5 >> (size + 1);
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (imm5 == 0 || index * element_size + element_size > 16) {
      if (error != nullptr) *error = "nativevm: invalid SIMD DUP lane";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "SIMD DUP lane", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint64_t value = 0;
    std::memcpy(&value,
                context_.vector[source] + index * element_size,
                element_size);
    std::memset(context_.vector[destination], 0, 16);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x3FE0FC00u) == 0x0E003C00u ||
      (instruction & 0x3FE0FC00u) == 0x0E002C00u) {
    const bool sign_extend =
        (instruction & 0x3FE0FC00u) == 0x0E002C00u;
    const bool width64 = (instruction & 0x40000000u) != 0;
    const unsigned imm5 = (instruction >> 16) & 0x1Fu;
    unsigned size = 0;
    if (imm5 != 0) {
      while ((imm5 & (1u << size)) == 0) ++size;
    }
    if (size > 3) {
      if (error != nullptr) *error = "nativevm: invalid SIMD move lane";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "SIMD move lane", error);
    }
    const unsigned index = imm5 >> (size + 1);
    const size_t element_size = size_t{1} << size;
    if (index * element_size >= 16u) {
      if (error != nullptr) *error = "nativevm: invalid SIMD move lane";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "SIMD move lane", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint64_t value = 0;
    std::memcpy(&value,
                context_.vector[source] + index * element_size,
                element_size);
    if (sign_extend) {
      value = static_cast<uint64_t>(SignExtend(value, element_size * 8));
    }
    WriteZ(destination, value, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xBF00C000u) == 0x0D00C000u) {
    *handled = true; return ExecuteStructureReplicate(instruction, current_pc, error);
  }
  if ((instruction & 0xBF000000u) == 0x0D000000u) {
    *handled = true; return ExecuteStructureSingle(instruction, current_pc, error);
  }
  if ((instruction & 0xBF000000u) == 0x0C000000u) {
    *handled = true; return ExecuteStructureLoadStore(instruction, current_pc, error);
  }
  if ((instruction & 0xFFC00000u) == 0x3DC00000u ||
      (instruction & 0xFFC00000u) == 0x3D800000u) {
    const bool load = (instruction & 0x00400000u) != 0;
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int vector_register = static_cast<int>(instruction & 0x1Fu);
    const uint64_t offset = ((instruction >> 10) & 0xFFFu) * 16u;
    const uint64_t base =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    const uint64_t address = base + offset;
    if (load) {
      if (!address_space_.Read(address, context_.vector[vector_register], 16)) {
        *handled = true; return MemoryFault(address, "SIMD load", error);
      }
    } else if (!address_space_.Write(address, context_.vector[vector_register],
                                     16)) {
      *handled = true; return MemoryFault(address, "SIMD store", error);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if (instruction == 0xD5033B9Fu || instruction == 0xD5033FDFu) {
    // Guest cache barriers are host no-ops; fetches always go through
    // GuestAddressSpace and JIT caches use code epochs.
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7B20u) {
    // DC CVAU: the interpreter has no data cache to clean.
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7520u) {
    // IC IVAU, Xt：Rt 在指令低 5 位（bits[4:0]），不是 bits[9:5]。
    const uint64_t address = ReadX(static_cast<int>(instruction & 0x1Fu));
    std::string ignored;
    if (address + 64 > address) {
      address_space_.InvalidateCode(address, address + 64, &ignored);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD65F0000u) {
    context_.pc = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    *handled = true; return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD61F0000u) {
    context_.pc = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    *handled = true; return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD63F0000u) {
    const uint64_t target = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    WriteX(30, context_.pc + 4);
    context_.pc = target;
    *handled = true; return true;
  }
  if ((instruction & 0x7C000000u) == 0x14000000u) {
    const bool link = (instruction & 0x80000000u) != 0;
    const int64_t offset = SignExtend(instruction & 0x03FFFFFFu, 26) << 2;
    if (link) WriteX(30, context_.pc + 4);
    context_.pc =
        static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset);
    *handled = true; return true;
  }
  if ((instruction & 0xFF000010u) == 0x54000000u) {
    const uint32_t condition = instruction & 0xFu;
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    context_.pc =
        ConditionHolds(condition)
            ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
            : context_.pc + 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7E000000u) == 0x34000000u) {
    const bool width64 = Is64(instruction);
    const bool not_zero = (instruction & 0x01000000u) != 0;
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const uint64_t value =
        width64 ? ReadZ(rt) : static_cast<uint32_t>(ReadZ(rt));
    const bool zero = value == 0;
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    const bool take = not_zero ? !zero : zero;
    context_.pc =
        take ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
             : context_.pc + 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7E000000u) == 0x36000000u) {
    const bool not_zero = (instruction & 0x01000000u) != 0;
    const unsigned bit = static_cast<unsigned>(((instruction >> 26) & 0x20u) |
                                               ((instruction >> 19) & 0x1Fu));
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const bool set = ((ReadZ(rt) >> bit) & 1u) != 0;
    const int64_t offset = SignExtend((instruction >> 5) & 0x3FFFu, 14) << 2;
    const bool take = not_zero ? set : !set;
    context_.pc =
        take ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
             : context_.pc + 4;
    *handled = true; return true;
  }
  if ((instruction & 0x1F000000u) == 0x10000000u) {
    const bool page = (instruction & 0x80000000u) != 0;
    const uint64_t immlo = (instruction >> 29) & 0x3u;
    const uint64_t immhi = (instruction >> 5) & 0x7FFFFu;
    const int64_t immediate = static_cast<int64_t>((immhi << 2) | immlo);
    const uint64_t base = page ? (context_.pc & ~uint64_t{0xFFF}) : context_.pc;
    const uint64_t delta =
        page ? static_cast<uint64_t>(SignExtend(immediate, 21) << 12)
             : static_cast<uint64_t>(SignExtend(immediate, 21));
    WriteX(static_cast<int>(instruction & 0x1Fu), base + delta);
    context_.pc += 4;
    *handled = true; return true;
  }
  const bool conditional_immediate =
      (instruction & 0x7FE00C10u) == 0x3A400800u ||
      (instruction & 0x7FE00C10u) == 0x7A400800u;
  const bool conditional_register =
      (instruction & 0x7FE00C10u) == 0x3A400000u ||
      (instruction & 0x7FE00C10u) == 0x7A400000u;
  if (conditional_immediate || conditional_register) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const int condition = static_cast<int>((instruction >> 12) & 0xFu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    if (!ConditionHolds(condition)) {
      context_.nzcv = instruction & 0xFu;
      context_.pc += 4;
      *handled = true; return true;
    }
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t right =
        conditional_immediate
            ? ((instruction >> 16) & 0x1Fu)
            : (ReadZ(static_cast<int>((instruction >> 16) & 0x1Fu)) & mask);
    const uint64_t result =
        subtract ? (left - right) & mask : (left + right) & mask;
    const bool carry = subtract ? left >= right : result < left;
    const uint64_t sign_bit = 1ULL << (bits - 1);
    const bool overflow =
        subtract ? ((left ^ right) & (left ^ result) & sign_bit) != 0
                 : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
    SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x1F000000u) == 0x11000000u) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const int shift = static_cast<int>((instruction >> 22) & 0x3u);
    const uint64_t immediate =
        static_cast<uint64_t>((instruction >> 10) & 0xFFFu)
        << (shift == 1 ? 12 : 0);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    const uint64_t left = (rn == kRegSp ? ReadSp() : ReadX(rn)) & mask;
    const uint64_t right = immediate & mask;
    const uint64_t result =
        subtract ? (left - right) & mask : (left + right) & mask;
    if (set_flags) {
      const bool carry = subtract ? left >= right : result < left;
      const uint64_t sign_bit = 1ULL << (bits - 1);
      const bool overflow =
          subtract ? ((left ^ right) & (left ^ result) & sign_bit) != 0
                   : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
      SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    }
    if (!set_flags && rd == kRegSp) {
      WriteSp(result);
    } else {
      WriteZ(rd, result, width64);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  return true;
}

} // namespace nestvm::nativevm
