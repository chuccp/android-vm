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

bool A64Cpu::ExecuteScalarAlu(uint32_t instruction, uint64_t current_pc,
                                     bool* handled,
                                     std::string* error) {
  if ((instruction & 0x1FE00000u) == 0x1A000000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64u : 32u;
    const uint64_t mask = WidthMask(width);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const unsigned shift_type = (instruction >> 22) & 0x3u;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const unsigned amount = (instruction >> 10) & 0x3Fu;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    if (amount >= width) {
      if (error != nullptr) *error = "nativevm: invalid add/sub shift";
      *handled = true; return false;
    }
    uint64_t right = ReadZ(rm) & mask;
    if (shift_type == 0) {
      right = (right << amount) & mask;
    } else if (shift_type == 1) {
      right >>= amount;
    } else if (shift_type == 2) {
      right = static_cast<uint64_t>(
          static_cast<int64_t>(SignExtend(right, width)) >> amount);
    } else {
      right = RotateRightWidth(right, amount, width);
    }
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t carry = (context_.nzcv & 2u) != 0 ? 1u : 0u;
    const unsigned __int128 effective_right =
        static_cast<unsigned __int128>(right) +
        (subtract ? 1u - carry : 0u);
    const unsigned __int128 wide_result =
        subtract ? static_cast<unsigned __int128>(left) - effective_right
                 : static_cast<unsigned __int128>(left) + right + carry;
    const uint64_t result = static_cast<uint64_t>(wide_result) & mask;
    if (set_flags) {
      const bool carry_out =
          subtract ? static_cast<unsigned __int128>(left) >= effective_right
                   : wide_result > static_cast<unsigned __int128>(mask);
      const uint64_t sign_bit = uint64_t{1} << (width - 1);
      const bool overflow =
          subtract
              ? (((left ^ right) & (left ^ result) & sign_bit) != 0)
              : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
      SetNzcv((result & sign_bit) != 0, result == 0, carry_out, overflow);
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x1FE00000u) == 0x1A800000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(width);
    const int condition = static_cast<int>((instruction >> 12) & 0xFu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int operation = static_cast<int>(((instruction >> 30) & 0x1u) << 1 |
                                           ((instruction >> 10) & 0x1u));
    const bool condition_holds = ConditionHolds(condition);
    uint64_t value = condition_holds ? ReadZ(left) : ReadZ(right);
    if (!condition_holds) {
      if (operation == 1) {
        value = (value + 1) & mask;
      } else if (operation == 2) {
        value = (~value) & mask;
      } else if (operation == 3) {
        value = (0 - value) & mask;
      }
    }
    WriteZ(destination, value & mask, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x1F200000u) == 0x0B200000u) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const unsigned option = (instruction >> 13) & 0x7u;
    const unsigned amount = (instruction >> 10) & 0x7u;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    if (amount > 4 || (!width64 && (option == 3 || option == 7))) {
      if (error != nullptr) {
        *error = "nativevm: invalid extended-register arithmetic";
      }
      *handled = true; return false;
    }
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    const uint64_t left = (rn == kRegSp ? ReadSp() : ReadZ(rn)) & mask;
    const uint64_t right =
        ExtendRegisterOffset(ReadZ(rm), option, amount) & mask;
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
  if ((instruction & 0x1F200000u) == 0x0B000000u) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const int shift_type = static_cast<int>((instruction >> 22) & 0x3u);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int amount = static_cast<int>((instruction >> 10) & 0x3Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    uint64_t right = ReadZ(rm) & mask;
    if (shift_type == 0) {
      right = (right << amount) & mask;
    } else if (shift_type == 1) {
      right = amount == 0 ? right : right >> amount;
    } else if (shift_type == 2) {
      right = static_cast<uint64_t>(
          static_cast<int64_t>(SignExtend(right, bits)) >> amount);
    } else {
      right =
          amount == 0
              ? right
              : ((right >> amount) | (right << ((bits - amount) & (bits - 1))));
      right &= mask;
    }
    const uint64_t left = ReadZ(rn) & mask;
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
    WriteZ(rd, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7FE00000u) == 0x1B000000u) {
    const bool width64 = (instruction & 0x80000000u) != 0;
    const bool subtract = (instruction & 0x00008000u) != 0;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int ra = static_cast<int>((instruction >> 10) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const uint64_t mask = WidthMask(width64 ? 64 : 32);
    const uint64_t product = (ReadZ(rn) * ReadZ(rm)) & mask;
    const uint64_t accumulator = ReadZ(ra) & mask;
    const uint64_t result =
        (subtract ? accumulator - product : accumulator + product) & mask;
    WriteZ(rd, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7FE0FC00u) == 0x1B407C00u ||
      (instruction & 0x7FE0FC00u) == 0x1BC07C00u) {
    const bool unsigned_multiply = (instruction & 0x7FE0FC00u) == 0x1BC07C00u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint64_t result = 0;
    if (unsigned_multiply) {
      const unsigned __int128 product =
          static_cast<unsigned __int128>(ReadX(rn)) * ReadX(rm);
      result = static_cast<uint64_t>(product >> 64);
    } else {
      const __int128 product =
          static_cast<__int128>(static_cast<int64_t>(ReadX(rn))) *
          static_cast<int64_t>(ReadX(rm));
      result =
          static_cast<uint64_t>(static_cast<unsigned __int128>(product) >> 64);
    }
    WriteX(rd, result);
    context_.pc += 4;
    *handled = true; return true;
  }
  // SMADDL/UMADDL/SMSUBL/UMSUBL：bit21=1 表示 32→64 widening，bit15=1 表示
  // subtract。旧掩码 0x7FE08000 把 bit15 当成类固定位，导致 SMSUBL/UMSUBL
  // 落到 unsupported A64 instruction。
  const uint32_t long_multiply_class = instruction & 0x7FE00000u;
  if (long_multiply_class == 0x1B200000u ||
      long_multiply_class == 0x1BA00000u) {
    const bool subtract = (instruction & 0x00008000u) != 0;
    const bool unsigned_multiply = long_multiply_class == 0x1BA00000u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int ra = static_cast<int>((instruction >> 10) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int64_t left =
        unsigned_multiply ? static_cast<int64_t>(ReadZ(rn) & 0xFFFFFFFFu)
                          : static_cast<int64_t>(
                                static_cast<int32_t>(ReadZ(rn) & 0xFFFFFFFFu));
    const int64_t right =
        unsigned_multiply ? static_cast<int64_t>(ReadZ(rm) & 0xFFFFFFFFu)
                          : static_cast<int64_t>(
                                static_cast<int32_t>(ReadZ(rm) & 0xFFFFFFFFu));
    const uint64_t accumulator = ReadZ(ra);
    const uint64_t product = static_cast<uint64_t>(left * right);
    WriteX(rd, subtract ? accumulator - product : accumulator + product);
    context_.pc += 4;
    *handled = true; return true;
  }
  const uint32_t divide_class = instruction & 0x7FE0FC00u;
  if (divide_class == 0x1AC00800u || divide_class == 0x1AC00C00u) {
    const bool width64 = (instruction & 0x80000000u) != 0;
    const bool signed_divide = divide_class == 0x1AC00C00u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint64_t result = 0;
    if (width64) {
      const uint64_t divisor = ReadZ(rm);
      if (divisor != 0) {
        const int64_t signed_numerator = static_cast<int64_t>(ReadZ(rn));
        const int64_t signed_divisor = static_cast<int64_t>(divisor);
        if (signed_divide &&
            signed_numerator == std::numeric_limits<int64_t>::min() &&
            signed_divisor == -1) {
          result = static_cast<uint64_t>(signed_numerator);
        } else {
          result =
              signed_divide
                  ? static_cast<uint64_t>(signed_numerator / signed_divisor)
                  : ReadZ(rn) / divisor;
        }
      }
    } else {
      const uint32_t divisor = static_cast<uint32_t>(ReadZ(rm));
      if (divisor != 0) {
        const int32_t signed_numerator = static_cast<int32_t>(ReadZ(rn));
        const int32_t signed_divisor = static_cast<int32_t>(divisor);
        if (signed_divide &&
            signed_numerator == std::numeric_limits<int32_t>::min() &&
            signed_divisor == -1) {
          result = static_cast<uint32_t>(signed_numerator);
        } else {
          result =
              signed_divide
                  ? static_cast<uint32_t>(signed_numerator / signed_divisor)
                  : static_cast<uint32_t>(ReadZ(rn)) / divisor;
        }
      }
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x1F000000u) == 0x0A000000u) {
    const bool width64 = Is64(instruction);
    const uint32_t opc = (instruction >> 29) & 0x3u;
    const bool invert = (instruction & 0x00200000u) != 0;
    const int shift_type = static_cast<int>((instruction >> 22) & 0x3u);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int amount = static_cast<int>((instruction >> 10) & 0x3Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    uint64_t right = ReadZ(rm) & mask;
    if (invert) right = (~right) & mask;
    if (shift_type == 0) {
      right = (right << amount) & mask;
    } else if (shift_type == 1) {
      right = amount == 0 ? right : right >> amount;
    } else if (shift_type == 2) {
      right = static_cast<uint64_t>(
          static_cast<int64_t>(SignExtend(right, bits)) >> amount);
    } else {
      right =
          amount == 0
              ? right
              : ((right >> amount) | (right << ((bits - amount) & (bits - 1))));
      right &= mask;
    }
    const uint64_t left = ReadZ(rn) & mask;
    uint64_t result = 0;
    if (opc == 0 || opc == 3) {
      result = left & right;
    } else if (opc == 1) {
      result = left | right;
    } else {
      result = left ^ right;
    }
    result &= mask;
    if (opc == 3) {
      const uint64_t sign_bit = 1ULL << (bits - 1);
      SetNzcv((result & sign_bit) != 0, result == 0, false, false);
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x1F800000u) == 0x12000000u) {
    const bool width64 = Is64(instruction);
    const uint32_t opc = (instruction >> 29) & 0x3u;
    const uint32_t n = (instruction >> 22) & 0x1u;
    const uint32_t immr = (instruction >> 16) & 0x3Fu;
    const uint32_t imms = (instruction >> 10) & 0x3Fu;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    uint64_t immediate = 0;
    if (!DecodeLogicalImmediate(n, immr, imms, bits, &immediate)) {
      if (error != nullptr) *error = "nativevm: invalid logical immediate";
      *handled = true; return false;
    }
    // 逻辑立即数：Rn=31 是 ZR（如 `mov w8,#imm` = orr w8,wzr,#imm）；
    // AND/ORR/EOR（非 ANDS）的 Rd=31 写 SP（如对齐栈的
    // `and sp, x9, #~0x3f`）；ANDS 的 Rd=31 才丢弃。
    const uint64_t left = ReadZ(rn) & WidthMask(bits);
    uint64_t result = 0;
    if (opc == 0 || opc == 3) {
      result = left & immediate;
    } else if (opc == 1) {
      result = left | immediate;
    } else {
      result = left ^ immediate;
    }
    if (opc == 3) {
      const uint64_t sign_bit = 1ULL << (bits - 1);
      SetNzcv((result & sign_bit) != 0, result == 0, false, false);
    }
    if (opc != 3 && rd == kRegSp) {
      WriteSp(result & WidthMask(bits));
    } else {
      WriteZ(rd, result, width64);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x1F800000u) == 0x12800000u) {
    const bool width64 = Is64(instruction);
    const uint32_t opc = (instruction >> 29) & 0x3u;
    const int shift = static_cast<int>((instruction >> 21) & 0x3u) * 16;
    const uint64_t immediate =
        static_cast<uint64_t>((instruction >> 5) & 0xFFFFu) << shift;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const uint64_t mask = WidthMask(width64 ? 64 : 32);
    uint64_t result = 0;
    if (opc == 0) {
      result = (~immediate) & mask;
    } else if (opc == 3) {
      result = (ReadZ(rd) & ~(uint64_t{0xFFFFu} << shift)) | immediate;
    } else {
      result = immediate & mask;
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xFFFFFC00u) == 0x93407C00u) {
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    WriteX(rd, static_cast<uint64_t>(
                   static_cast<int64_t>(static_cast<int32_t>(ReadZ(rn)))));
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7FE00800u) == 0x7A400000u) {
    const bool width64 = Is64(instruction);
    const bool add = (instruction & 0x40000000u) != 0;
    const uint32_t condition = (instruction >> 12) & 0xFu;
    const uint32_t immediate = (instruction >> 16) & 0x1Fu;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint32_t flags = instruction & 0xFu;
    if (!ConditionHolds(condition)) {
      context_.nzcv = flags;
      context_.pc += 4;
      *handled = true; return true;
    }
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t right = immediate & mask;
    const uint64_t result = add ? (left + right) & mask : (left - right) & mask;
    const bool carry = add ? result < left : left >= right;
    const uint64_t sign_bit = 1ULL << (bits - 1);
    const bool overflow =
        add ? (((~(left ^ right)) & (left ^ result) & sign_bit) != 0)
            : (((left ^ right) & (left ^ result) & sign_bit) != 0);
    SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7F800000u) == 0x53000000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const unsigned immr = (instruction >> 16) & 0x3Fu;
    const unsigned imms = (instruction >> 10) & 0x3Fu;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const uint64_t source_value = ReadZ(source);
    uint64_t result = 0;
    if (imms >= immr) {
      const unsigned field_width = imms - immr + 1;
      result =
          (source_value >> immr) &
          (field_width == 64 ? UINT64_MAX : ((uint64_t{1} << field_width) - 1));
    } else {
      const unsigned field_width = imms + 1;
      const uint64_t field =
          source_value &
          (field_width == 64 ? UINT64_MAX : ((uint64_t{1} << field_width) - 1));
      result = field << (width - immr);
    }
    WriteZ(destination, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7F800000u) == 0x13000000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const unsigned immr = (instruction >> 16) & 0x3Fu;
    const unsigned imms = (instruction >> 10) & 0x3Fu;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const uint64_t source_value = ReadZ(source);
    uint64_t result = 0;
    if (imms >= immr) {
      const unsigned field_width = imms - immr + 1;
      const uint64_t field = (source_value >> immr) & WidthMask(field_width);
      result = static_cast<uint64_t>(SignExtend(field, field_width));
    } else {
      const unsigned field_width = imms + 1;
      const uint64_t field = source_value & WidthMask(field_width);
      const uint64_t signed_field =
          static_cast<uint64_t>(SignExtend(field, field_width));
      result = signed_field << (width - immr);
    }
    WriteZ(destination, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7FE0C000u) == 0x1AC04000u) {
    const unsigned operation = (instruction >> 10) & 0x1Fu;
    if (operation >= 16 && operation <= 23) {
      const bool castagnoli = operation >= 20;
      const unsigned width_code = castagnoli ? operation - 20 : operation - 16;
      const unsigned bytes = 1u << width_code;
      const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int accumulator = static_cast<int>((instruction >> 16) & 0x1Fu);
      const int destination = static_cast<int>(instruction & 0x1Fu);
      WriteW(destination, Crc32Instruction(
                              static_cast<uint32_t>(ReadZ(accumulator)),
                              ReadZ(source), bytes, castagnoli));
      context_.pc += 4;
      *handled = true; return true;
    }
  }
  if ((instruction & 0xFFFF0000u) == 0x5AC00000u ||
      (instruction & 0xFFFF0000u) == 0xDAC00000u) {
    const bool width64 = Is64(instruction);
    const unsigned bits = width64 ? 64u : 32u;
    const uint64_t mask = WidthMask(bits);
    const unsigned operation = (instruction >> 10) & 0x3Fu;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const uint64_t input = ReadZ(source) & mask;
    uint64_t result = 0;
    switch (operation) {
    case 0: { // RBIT
      for (unsigned bit = 0; bit < bits; ++bit) {
        if ((input & (uint64_t{1} << bit)) != 0) {
          result |= uint64_t{1} << (bits - 1 - bit);
        }
      }
      break;
    }
    case 1: { // REV16
      const uint64_t bytes = bits / 8;
      for (unsigned index = 0; index < bytes; ++index) {
        const unsigned source_byte = index ^ 1u;
        result |= ((input >> (source_byte * 8)) & 0xFFu) << (index * 8);
      }
      break;
    }
    case 2: { // REV32 (REV for 32-bit)
      if (!width64) {
        for (unsigned index = 0; index < 4; ++index) {
          result |= ((input >> (index * 8)) & 0xFFu) << ((3 - index) * 8);
        }
      } else {
        const uint32_t low = static_cast<uint32_t>(input);
        const uint32_t high = static_cast<uint32_t>(input >> 32);
        const auto reverse = [](uint32_t value) {
          return ((value & 0x000000FFu) << 24) | ((value & 0x0000FF00u) << 8) |
                 ((value & 0x00FF0000u) >> 8) | ((value & 0xFF000000u) >> 24);
        };
        result = static_cast<uint64_t>(reverse(low)) << 32 | reverse(high);
      }
      break;
    }
    case 3: { // REV
      const unsigned bytes = bits / 8;
      for (unsigned index = 0; index < bytes; ++index) {
        result |= ((input >> (index * 8)) & 0xFFu) << ((bytes - 1 - index) * 8);
      }
      break;
    }
    case 4:
      result = LeadingZeroCount(input, bits);
      break;
    case 5: {
      uint64_t shifted = (input ^ (input << 1)) & mask;
      result = LeadingZeroCount(shifted, bits);
      if (result < bits) --result;
      break;
    }
    default:
      if (error != nullptr) *error = "nativevm: unsupported one-source SIMD";
      *handled = true; return false;
    }
    WriteZ(destination, result & mask, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7FA00000u) == 0x13800000u) {
    const bool width64 = Is64(instruction);
    const bool n = (instruction & 0x00400000u) != 0;
    const unsigned amount = (instruction >> 10) & 0x3Fu;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    if (n != width64) {
      if (error != nullptr) *error = "nativevm: invalid EXTR encoding";
      *handled = true; return false;
    }
    const unsigned width = width64 ? 64u : 32u;
    const uint64_t mask = WidthMask(width);
    const uint64_t low = ReadZ(rm) & mask;
    const uint64_t high = ReadZ(rn) & mask;
    const uint64_t result =
        amount == 0
            ? high
            : ((low >> amount) | (high << ((width - amount) & (width - 1)))) &
                  mask;
    WriteZ(rd, result, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7F800000u) == 0x33000000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const unsigned immr = (instruction >> 16) & 0x3Fu;
    const unsigned imms = (instruction >> 10) & 0x3Fu;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const uint64_t source_value = ReadZ(source);
    const uint64_t destination_value = ReadZ(destination) & WidthMask(width);
    uint64_t mask = 0;
    uint64_t inserted = 0;
    if (imms < immr) {
      // BFI: insert the low (imms + 1) bits of the source at lsb.
      const unsigned field_width = imms + 1;
      const unsigned lsb = (width - immr) & (width - 1);
      mask = (WidthMask(field_width) << lsb) & WidthMask(width);
      inserted = ((source_value & WidthMask(field_width)) << lsb) & mask;
    } else {
      // BFXIL: extract source<imms:immr> and insert it at the low end of
      // the destination.
      const unsigned field_width = imms - immr + 1;
      mask = WidthMask(field_width) & WidthMask(width);
      inserted = ((source_value >> immr) & mask);
    }
    WriteZ(destination, (destination_value & ~mask) | inserted, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7FE0F000u) == 0x1AC02000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(width);
    const unsigned operation = (instruction >> 10) & 0x3u;
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const unsigned amount = static_cast<unsigned>(ReadZ(right)) & (width - 1);
    const uint64_t value = ReadZ(left) & mask;
    uint64_t result = 0;
    if (operation == 0) {
      result = (value << amount) & mask;
    } else if (operation == 1) {
      result = value >> amount;
    } else if (operation == 2) {
      result = static_cast<uint64_t>(
          static_cast<int64_t>(SignExtend(value, width)) >> amount);
    } else if (amount == 0) {
      result = value;
    } else {
      result = (value >> amount) | ((value << (width - amount)) & mask);
    }
    WriteZ(destination, result & mask, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xFFFFFC00u) == 0x6F00E400u) {
    const int vd = static_cast<int>(instruction & 0x1Fu);
    std::memset(context_.vector[vd], 0, sizeof(context_.vector[vd]));
    context_.pc += 4;
    *handled = true; return true;
  }
  return true;
}

} // namespace nestvm::nativevm
