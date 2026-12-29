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

bool A64Cpu::ExecuteVectorPairwise(uint32_t instruction, uint64_t current_pc,
                                   bool* handled, std::string* error) {
  *handled = false;
  const uint32_t fp_operation = instruction & 0xBF80FC00u;
  const bool fp_add = fp_operation == 0x2E00D400u;
  const bool fp_max = fp_operation == 0x2E00F400u;
  const bool fp_min = fp_operation == 0x2E80F400u;
  const bool fp_maxnm = fp_operation == 0x2E00C400u;
  const bool fp_minnm = fp_operation == 0x2E80C400u;
  if (fp_add || fp_max || fp_min || fp_maxnm || fp_minnm) {
    *handled = true;
    const unsigned type = (instruction >> 22) & 0x1u;
    const size_t lane_size = type == 1 ? 8u : 4u;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const size_t lane_count = vector_size / lane_size;
    std::array<long double, 4> results{};
    std::array<uint64_t, 4> raw_results{};
    uint32_t raised = 0;
    for (size_t lane = 0; lane < lane_count; ++lane) {
      const int source = lane < lane_count / 2 ? left : right;
      const size_t source_lane = (lane % (lane_count / 2)) * 2;
      if (fp_add) {
        const long double a =
            ReadVectorFp(context_, source, source_lane * lane_size, type);
        const long double b = ReadVectorFp(
            context_, source, (source_lane + 1) * lane_size, type);
        const long double result = a + b;
        raised |= ClassifyFpArithmetic(
            a, b, result, 2,
            type == 0 ? FpClassificationPrecision::kSingle
                      : FpClassificationPrecision::kDouble);
        results[lane] = result;
      } else {
        uint64_t left_bits = 0;
        uint64_t right_bits = 0;
        std::memcpy(&left_bits,
                    context_.vector[source] + source_lane * lane_size,
                    lane_size);
        std::memcpy(
            &right_bits,
            context_.vector[source] + (source_lane + 1) * lane_size,
            lane_size);
        bool invalid = false;
        raw_results[lane] = FpMaxMinBits(
            left_bits, right_bits, static_cast<unsigned>(lane_size * 8),
            fp_min || fp_minnm, fp_maxnm || fp_minnm, &invalid);
        raised |= invalid ? kFpInvalid : 0;
      }
    }
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      return Fault(A64FaultKind::kFpe, current_pc, "vector FP pairwise",
                   error);
    }
    for (size_t lane = 0; lane < lane_count; ++lane) {
      if (fp_add) {
        WriteVectorFp(context_, destination, lane * lane_size, type,
                      results[lane]);
      } else {
        std::memcpy(context_.vector[destination] + lane * lane_size,
                    &raw_results[lane], lane_size);
      }
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t operation = instruction & 0xBF20FC00u;
  const bool signed_maximum = operation == 0x0E20A400u;
  const bool signed_minimum = operation == 0x0E20AC00u;
  const bool unsigned_maximum = operation == 0x2E20A400u;
  const bool unsigned_minimum = operation == 0x2E20AC00u;
  if (!signed_maximum && !signed_minimum && !unsigned_maximum &&
      !unsigned_minimum) {
    return true;
  }
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  const size_t element_size = size_t{1} << size;
  const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
  if (size > 2 || element_size * 2 > vector_size) {
    return Fault(A64FaultKind::kIll, current_pc, "vector pairwise", error);
  }
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  const size_t lane_count = vector_size / element_size;
  uint8_t output[16] = {};
  for (size_t lane = 0; lane < lane_count; ++lane) {
    const int source = lane < lane_count / 2 ? left : right;
    const size_t source_lane = (lane % (lane_count / 2)) * 2;
    uint64_t a = 0;
    uint64_t b = 0;
    std::memcpy(&a,
                context_.vector[source] + source_lane * element_size,
                element_size);
    std::memcpy(&b,
                context_.vector[source] +
                    (source_lane + 1) * element_size,
                element_size);
    uint64_t result = 0;
    if (signed_maximum || signed_minimum) {
      const int64_t signed_a = static_cast<int64_t>(
          SignExtend(a, static_cast<unsigned>(element_size * 8)));
      const int64_t signed_b = static_cast<int64_t>(
          SignExtend(b, static_cast<unsigned>(element_size * 8)));
      result = static_cast<uint64_t>(
          signed_maximum ? std::max(signed_a, signed_b)
                         : std::min(signed_a, signed_b));
    } else {
      result = unsigned_maximum ? std::max(a, b) : std::min(a, b);
    }
    std::memcpy(output + lane * element_size, &result, element_size);
  }
  std::memcpy(context_.vector[destination], output, 16);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorComparison(uint32_t instruction,
                                     uint64_t current_pc, bool* handled,
                                     std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF20FC00u;
  const bool equal = operation == 0x2E208C00u;
  const bool test_bits = operation == 0x0E208C00u;
  const bool signed_greater_or_equal = operation == 0x0E203C00u;
  const bool signed_greater = operation == 0x0E203400u;
  const bool unsigned_greater = operation == 0x2E203400u;
  const bool unsigned_greater_or_equal = operation == 0x2E203C00u;
  // 与 #0 比较的立即数形式：CMEQ/CMGT/CMGE/CMLE/CMLT（signed vs 0）。
  // 例：cmeq v0.4s,v0.4s,#0 = 0x4EA09800（run147 报 unsupported）。
  const bool zero_equal = operation == 0x0E209800u;
  const bool zero_greater = operation == 0x0E208800u;
  const bool zero_greater_or_equal = operation == 0x2E208800u;
  const bool zero_less_or_equal = operation == 0x2E209800u;
  const bool zero_less = operation == 0x0E20A800u;
  const bool zero_compare = zero_equal || zero_greater ||
                            zero_greater_or_equal || zero_less_or_equal ||
                            zero_less;
  if (!equal && !test_bits && !signed_greater_or_equal && !signed_greater &&
      !unsigned_greater && !unsigned_greater_or_equal && !zero_compare) {
    return true;
  }
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  const size_t element_size = size_t{1} << size;
  const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
  if ((size == 3 && vector_size != 16) || element_size > vector_size) {
    return Fault(A64FaultKind::kIll, current_pc, "vector comparison", error);
  }
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = zero_compare
                        ? 0
                        : static_cast<int>((instruction >> 16) & 0x1Fu);
  const unsigned bits = static_cast<unsigned>(element_size * 8);
  const uint64_t lane_mask = WidthMask(bits);
  uint8_t output[16] = {};
  for (size_t offset = 0; offset < vector_size; offset += element_size) {
    uint64_t a = 0;
    uint64_t b = 0;
    std::memcpy(&a, context_.vector[left] + offset, element_size);
    if (zero_compare) {
      const int64_t signed_a =
          static_cast<int64_t>(SignExtend(a, bits));
      bool match = zero_equal ? signed_a == 0
                  : zero_greater ? signed_a > 0
                  : zero_greater_or_equal ? signed_a >= 0
                  : zero_less_or_equal ? signed_a <= 0
                  : signed_a < 0;
      const uint64_t result = match ? lane_mask : 0;
      std::memcpy(output + offset, &result, element_size);
      continue;
    }
    std::memcpy(&b, context_.vector[right] + offset, element_size);
    bool match = false;
    if (test_bits) {
      match = (a & b) != 0;
    } else if (signed_greater_or_equal || signed_greater) {
      const int64_t signed_a =
          static_cast<int64_t>(SignExtend(a, bits));
      const int64_t signed_b =
          static_cast<int64_t>(SignExtend(b, bits));
      match = signed_greater_or_equal ? signed_a >= signed_b
                                      : signed_a > signed_b;
    } else if (unsigned_greater_or_equal || unsigned_greater) {
      match = unsigned_greater_or_equal ? a >= b : a > b;
    } else {
      match = a == b;
    }
    const uint64_t result = match ? lane_mask : 0;
    std::memcpy(output + offset, &result, element_size);
  }
  std::memcpy(context_.vector[destination], output, 16);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorIntegerUnary(uint32_t instruction,
                                       uint64_t current_pc, bool* handled,
                                       std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF3FFC00u;
  const bool absolute = operation == 0x0E20B800u;
  const bool negate = operation == 0x2E20B800u;
  const bool reverse64 = operation == 0x0E200800u;
  const bool reverse32 = operation == 0x2E200800u;
  const bool reverse16 = operation == 0x0E201800u;
  const bool reverse_bits =
      (instruction & 0xBFFFFC00u) == 0x2E605800u;
  const bool bitwise_not = !reverse_bits && operation == 0x2E205800u;
  const bool count_leading_zeros = operation == 0x2E204800u;
  if (!absolute && !negate && !reverse64 && !reverse32 && !reverse16 &&
      !bitwise_not && !count_leading_zeros && !reverse_bits) {
    return true;
  }
  *handled = true;
  const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
  uint8_t output[16] = {};
  if (bitwise_not || reverse_bits) {
    for (size_t index = 0; index < vector_size; ++index) {
      uint8_t value = context_.vector[source][index];
      if (bitwise_not) {
        output[index] = static_cast<uint8_t>(~value);
      } else {
        uint8_t reversed = 0;
        for (unsigned bit = 0; bit < 8; ++bit) {
          reversed |= ((value >> bit) & 1u) << (7 - bit);
        }
        output[index] = reversed;
      }
    }
  } else if (count_leading_zeros) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 3 || (size == 3 && vector_size != 16)) {
      return Fault(A64FaultKind::kIll, current_pc,
                   "vector count-leading-zeros", error);
    }
    const size_t element_size = size_t{1} << size;
    const unsigned bits = static_cast<unsigned>(element_size * 8);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[source] + offset, element_size);
      uint64_t count = 0;
      while (count < bits && (value & (uint64_t{1} << (bits - 1 - count))) ==
                                 0) {
        ++count;
      }
      std::memcpy(output + offset, &count, element_size);
    }
  } else {
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    if (absolute || negate) {
      // ABS/NEG 支持 64-bit 元素（v0.2d，size==3，仅 Q=1 合法)。
      if (size > 3 || (size == 3 && vector_size != 16)) {
        return Fault(A64FaultKind::kIll, current_pc,
                     "vector integer unary", error);
      }
      const unsigned bits = static_cast<unsigned>(element_size * 8);
      for (size_t offset = 0; offset < vector_size;
           offset += element_size) {
        uint64_t value = 0;
        std::memcpy(&value, context_.vector[source] + offset, element_size);
        const uint64_t signed_value =
            static_cast<uint64_t>(SignExtend(value, bits));
        const uint64_t result =
            absolute && (signed_value >> (bits - 1)) == 0
                ? signed_value
                : 0u - signed_value;
        std::memcpy(output + offset, &result, element_size);
      }
    } else {
      const size_t group_size = reverse16 ? 2u : reverse32 ? 4u : 8u;
      if (element_size > group_size || vector_size % group_size != 0) {
        return Fault(A64FaultKind::kIll, current_pc,
                     "vector integer reverse", error);
      }
      const size_t lanes_per_group = group_size / element_size;
      for (size_t group = 0; group < vector_size; group += group_size) {
        for (size_t lane = 0; lane < lanes_per_group; ++lane) {
          std::memcpy(output + group + lane * element_size,
                      context_.vector[source] + group +
                          (lanes_per_group - 1 - lane) * element_size,
                      element_size);
        }
      }
    }
  }
  std::memcpy(context_.vector[destination], output, 16);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorSaturatingNarrow(uint32_t instruction,
                                           uint64_t current_pc, bool* handled,
                                           std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF3FFC00u;
  const bool signed_values = operation == 0x0E214800u;
  const bool unsigned_values = operation == 0x2E214800u;
  if (!signed_values && !unsigned_values) return true;
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  if (size > 2) {
    return Fault(A64FaultKind::kIll, current_pc, "vector saturating narrow",
                 error);
  }
  const size_t destination_size = size_t{1} << size;
  const size_t source_size = destination_size * 2;
  const size_t lane_count = 8u / destination_size;
  const bool upper_half = (instruction & 0x40000000u) != 0;
  const size_t destination_offset = upper_half ? 8u : 0;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
  const unsigned source_bits = static_cast<unsigned>(source_size * 8);
  const unsigned destination_bits =
      static_cast<unsigned>(destination_size * 8);
  const __int128 minimum =
      signed_values ? -(static_cast<__int128>(1) << (destination_bits - 1))
                    : 0;
  const __int128 maximum =
      signed_values
          ? (static_cast<__int128>(1) << (destination_bits - 1)) - 1
          : (static_cast<__int128>(1) << destination_bits) - 1;
  uint8_t output[16] = {};
  if (upper_half) std::memcpy(output, context_.vector[destination], 8);
  bool saturated = false;
  for (size_t lane = 0; lane < lane_count; ++lane) {
    uint64_t raw = 0;
    std::memcpy(&raw, context_.vector[source] + lane * source_size,
                source_size);
    const __int128 value =
        signed_values
            ? static_cast<__int128>(
                  static_cast<int64_t>(SignExtend(raw, source_bits)))
            : static_cast<__int128>(raw);
    const __int128 clamped = std::clamp(value, minimum, maximum);
    saturated |= clamped != value;
    const uint64_t result = static_cast<uint64_t>(clamped);
    std::memcpy(output + destination_offset + lane * destination_size, &result,
                destination_size);
  }
  if (saturated) context_.fpsr |= 1u << 27;
  std::memcpy(context_.vector[destination], output, 16);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorSaturatingMultiplyHigh(
    uint32_t instruction, uint64_t current_pc, bool* handled,
    std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF20FC00u;
  const bool multiply_high = operation == 0x0E20B400u;
  const bool rounding_multiply_high = operation == 0x2E20B400u;
  if (!multiply_high && !rounding_multiply_high) return true;
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  if (size < 1 || size > 2) {
    return Fault(A64FaultKind::kIll, current_pc,
                 "vector saturating multiply high", error);
  }
  const size_t element_size = size_t{1} << size;
  const unsigned bits = static_cast<unsigned>(element_size * 8);
  const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  const __int128 minimum =
      -(static_cast<__int128>(1) << (bits - 1));
  const __int128 maximum =
      (static_cast<__int128>(1) << (bits - 1)) - 1;
  const __int128 rounding =
      rounding_multiply_high ? static_cast<__int128>(1) << (bits - 1) : 0;
  bool saturated = false;
  if (vector_size < 16) {
    std::memset(context_.vector[destination] + vector_size, 0,
                16 - vector_size);
  }
  for (size_t offset = 0; offset < vector_size; offset += element_size) {
    uint64_t raw_left = 0;
    uint64_t raw_right = 0;
    std::memcpy(&raw_left, context_.vector[left] + offset, element_size);
    std::memcpy(&raw_right, context_.vector[right] + offset, element_size);
    const int64_t a =
        static_cast<int64_t>(SignExtend(raw_left, bits));
    const int64_t b =
        static_cast<int64_t>(SignExtend(raw_right, bits));
    const __int128 doubled_product =
        static_cast<__int128>(a) * static_cast<__int128>(b) * 2;
    const __int128 result = (doubled_product + rounding) >> bits;
    const __int128 clamped = std::clamp(result, minimum, maximum);
    saturated |= clamped != result;
    const uint64_t lane = static_cast<uint64_t>(clamped);
    std::memcpy(context_.vector[destination] + offset, &lane, element_size);
  }
  if (saturated) context_.fpsr |= 1u << 27;
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorShiftNarrow(uint32_t instruction,
                                      uint64_t current_pc, bool* handled,
                                      std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xAF00FC00u;
  const bool signed_result = operation == 0x0F009400u ||
                             operation == 0x0F009C00u;
  // UQSH(R)N：无符号输入 → 无符号饱和结果。
  const bool unsigned_source = operation == 0x2F009400u ||
                               operation == 0x2F009C00u;
  const bool signed_source_to_unsigned = operation == 0x2F008400u ||
                                         operation == 0x2F008C00u;
  // SHRN/RSHRN：无符号输入 → 直接截断，不饱和。此前这两个编码漏判，
  // 且掩码把向量修改立即数（如 BIC Vd.4H,#imm）误当成移位窄化，导致
  // libamapr GL 回调线程每条 BIC 都报 kIll，地图渲染线程反复失败。
  const bool plain_unsigned = operation == 0x0F008400u ||
                              operation == 0x0F008C00u;
  if (!signed_result && !unsigned_source && !signed_source_to_unsigned &&
      !plain_unsigned) {
    return true;
  }
  const uint32_t immh = (instruction >> 19) & 0xFu;
  // 向量修改立即数（AND/ORR/EOR/BIC/MOVI 等）的 bits[22:19] 为 0，和
  // 移位窄化共用 bits[15:10] 编码模式：immh==0 必须交回后续解码器。
  if (immh == 0) return true;
  *handled = true;
  const unsigned source_bits =
      immh >= 4 ? 64u : immh >= 2 ? 32u : 16u;
  const uint32_t encoded_shift = (instruction >> 16) & 0x7Fu;
  if (encoded_shift >= source_bits) {
    return Fault(A64FaultKind::kIll, current_pc, "vector shift narrow", error);
  }
  const unsigned shift = source_bits - encoded_shift;
  const size_t source_size = source_bits / 8;
  const size_t destination_size = source_size / 2;
  const unsigned destination_bits = source_bits / 2;
  const size_t lane_count = 8u / destination_size;
  const bool rounding = (operation & 0xC00u) != 0x400u;
  const bool upper_half = (instruction & 0x40000000u) != 0;
  const size_t destination_offset = upper_half ? 8u : 0;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
  const bool source_is_signed = signed_result || signed_source_to_unsigned;
  const __int128 minimum =
      signed_result ? -(static_cast<__int128>(1) << (destination_bits - 1))
                    : 0;
  const __int128 maximum =
      signed_result
          ? (static_cast<__int128>(1) << (destination_bits - 1)) - 1
          : (static_cast<__int128>(1) << destination_bits) - 1;
  const __int128 rounding_value =
      rounding ? static_cast<__int128>(1) << (shift - 1) : 0;
  uint8_t output[16] = {};
  if (upper_half) std::memcpy(output, context_.vector[destination], 8);
  bool saturated = false;
  for (size_t lane = 0; lane < lane_count; ++lane) {
    uint64_t raw = 0;
    std::memcpy(&raw, context_.vector[source] + lane * source_size,
                source_size);
    const __int128 original =
        source_is_signed
            ? static_cast<__int128>(
                  static_cast<int64_t>(SignExtend(raw, source_bits)))
            : static_cast<__int128>(raw);
    const __int128 rounded = original + rounding_value;
    __int128 shifted = 0;
    if (source_is_signed && rounded < 0) {
      const __int128 divisor = static_cast<__int128>(1) << shift;
      shifted = -((-rounded + divisor - 1) >> shift);
    } else {
      shifted = rounded >> shift;
    }
    __int128 clamped = shifted;
    if (!plain_unsigned) {
      clamped = std::clamp(shifted, minimum, maximum);
      saturated |= clamped != shifted;
    } else {
      const __int128 mask = (static_cast<__int128>(1) << destination_bits) - 1;
      clamped = shifted & mask;
    }
    const uint64_t result = static_cast<uint64_t>(clamped);
    std::memcpy(output + destination_offset + lane * destination_size, &result,
                destination_size);
  }
  if (saturated) context_.fpsr |= 1u << 27;
  std::memcpy(context_.vector[destination], output, 16);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorLongMultiply(uint32_t instruction,
                                       uint64_t current_pc, bool* handled,
                                       std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xFF20FC00u;
  const bool saturating =
      operation == 0x0E20D000u || operation == 0x4E20D000u;
  const bool multiply = operation == 0x0E20C000u ||
                        operation == 0x4E20C000u ||
                        operation == 0x2E20C000u ||
                        operation == 0x6E20C000u;
  const bool multiply_accumulate = operation == 0x0E208000u ||
                                   operation == 0x4E208000u ||
                                   operation == 0x2E208000u ||
                                   operation == 0x6E208000u;
  if (!saturating && !multiply && !multiply_accumulate) return true;
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  if ((saturating && (size < 1 || size > 2)) || (!saturating && size > 2)) {
    return Fault(A64FaultKind::kIll, current_pc,
                 "vector long multiply", error);
  }
  const unsigned source_bits = 8u << size;
  const size_t source_size = size_t{1} << size;
  const size_t destination_size = source_size * 2;
  const size_t lane_count = 8u / source_size;
  const bool upper_half = (instruction & 0x40000000u) != 0;
  const size_t source_offset = upper_half ? 8u : 0;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  const bool unsigned_values = (operation & 0x20000000u) != 0 && !saturating;
  const unsigned destination_bits = source_bits * 2;
  const __int128 minimum =
      -(static_cast<__int128>(1) << (destination_bits - 1));
  const __int128 maximum =
      (static_cast<__int128>(1) << (destination_bits - 1)) - 1;
  bool saturated = false;
  uint64_t left_lanes[16] = {};
  uint64_t right_lanes[16] = {};
  for (size_t lane = 0; lane < lane_count; ++lane) {
    std::memcpy(&left_lanes[lane],
                context_.vector[left] + source_offset + lane * source_size,
                source_size);
    std::memcpy(&right_lanes[lane],
                context_.vector[right] + source_offset + lane * source_size,
                source_size);
  }
  uint8_t output[16] = {};
  std::memcpy(output, context_.vector[destination], 16);
  for (size_t lane = 0; lane < lane_count; ++lane) {
    const uint64_t raw_left = left_lanes[lane];
    const uint64_t raw_right = right_lanes[lane];
    unsigned __int128 result = 0;
    if (saturating) {
      const int64_t a =
          static_cast<int64_t>(SignExtend(raw_left, source_bits));
      const int64_t b =
          static_cast<int64_t>(SignExtend(raw_right, source_bits));
      const __int128 product =
          static_cast<__int128>(a) * static_cast<__int128>(b) * 2;
      const __int128 clamped = std::clamp(product, minimum, maximum);
      saturated |= clamped != product;
      result = static_cast<unsigned __int128>(clamped);
    } else {
      const unsigned __int128 a =
          unsigned_values
              ? static_cast<unsigned __int128>(raw_left)
              : static_cast<unsigned __int128>(
                    static_cast<uint64_t>(
                        SignExtend(raw_left, source_bits)));
      const unsigned __int128 b =
          unsigned_values
              ? static_cast<unsigned __int128>(raw_right)
              : static_cast<unsigned __int128>(
                    static_cast<uint64_t>(
                        SignExtend(raw_right, source_bits)));
      result = a * b;
      if (multiply_accumulate) {
        unsigned __int128 accumulator = 0;
        std::memcpy(&accumulator, output + lane * destination_size,
                    destination_size);
        result += accumulator;
      }
    }
    std::memcpy(output + lane * destination_size, &result, destination_size);
  }
  if (saturated) context_.fpsr |= 1u << 27;
  std::memcpy(context_.vector[destination], output, 16);
  context_.pc += 4;
  return true;
}

// Advanced SIMD across-lane reductions:
//   UMAXV/SMAXV, UMINV/SMINV, ADDV, UADDLV/SADDLV,
//   FMAXV/FMINV, FMAXNMV/FMINNMV.
// libamapr.so 的热点路径用 UMAXV 把比较结果归约成标量判断是否全部匹配；
// 解释器必须能独立执行这些指令，否则 JIT 淘汰该块后重入会退化成 guest
// SIGILL（此前 run137 在 libamapr.so+0x1a7b88c 的 umaxv b0,v0.8b 上触发）。
bool A64Cpu::ExecuteVectorAcrossLanes(uint32_t instruction,
                                      uint64_t current_pc, bool* handled,
                                      std::string* error) {
  *handled = false;
  // Integer across-lane encoding:
  //   0 Q U 01110 size(2) 11000 opcode(5) 10 Rn Rd
  constexpr uint32_t kIntMask = 0x1F3E0C00u;
  constexpr uint32_t kReduceValue = 0x0E300800u;
  // Floating-point across-lane encoding:
  //   0 Q sz 01110 11000 opcode(5) 10 Rn Rd  (bit23 selects min,
  //   bit22 must be zero, bit29 selects single vs half).
  constexpr uint32_t kFpMask = 0x1F7E0C00u;
  const unsigned q = (instruction >> 30) & 0x1u;
  const unsigned u = (instruction >> 29) & 0x1u;
  const unsigned opcode = (instruction >> 12) & 0x1Fu;
  const bool fp_match = (instruction & kFpMask) == kReduceValue &&
                        (opcode == 0x0Fu || opcode == 0x0Cu);
  const bool int_match =
      !fp_match && (instruction & kIntMask) == kReduceValue;
  if (!fp_match && !int_match) return true;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int source = static_cast<int>((instruction >> 5) & 0x1Fu);

  if (fp_match) {
    *handled = true;
    const bool single = u != 0;
    const bool minimum = (instruction & 0x00800000u) != 0;
    const bool number_only = opcode == 0x0Cu;
    if (single && q == 0) {
      return Fault(A64FaultKind::kIll, current_pc, "FP across-lane reduce",
                   error);
    }
    const unsigned width = single ? 32u : 16u;
    const size_t element_size = width / 8;
    const size_t vector_size = q != 0 ? 16u : 8u;
    const size_t lane_count = vector_size / element_size;
    uint64_t accumulator = 0;
    std::memcpy(&accumulator, context_.vector[source], element_size);
    uint32_t raised = 0;
    for (size_t lane = 1; lane < lane_count; ++lane) {
      uint64_t next = 0;
      std::memcpy(&next,
                  context_.vector[source] + lane * element_size,
                  element_size);
      bool invalid = false;
      accumulator = FpMaxMinBits(accumulator, next, width, minimum,
                                 number_only, &invalid);
      if (invalid) raised |= kFpInvalid;
    }
    if (raised != 0) {
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        return Fault(A64FaultKind::kFpe, current_pc,
                     "vector FP across-lane reduce", error);
      }
    }
    uint8_t output[16] = {};
    std::memcpy(output, &accumulator, element_size);
    std::memcpy(context_.vector[destination], output, 16);
    context_.pc += 4;
    return true;
  }

  const bool is_max = opcode == 0x0Au;
  const bool is_min = opcode == 0x1Au;
  const bool is_add = opcode == 0x1Bu && u == 0;
  const bool is_addl = opcode == 0x03u;
  if (!is_max && !is_min && !is_add && !is_addl) return true;
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  const size_t element_size = size_t{1} << size;
  const size_t vector_size = q != 0 ? 16u : 8u;
  if (size > 2 || (size == 2 && q == 0) ||
      element_size > vector_size) {
    return Fault(A64FaultKind::kIll, current_pc,
                 "integer across-lane reduce", error);
  }
  const unsigned bits = static_cast<unsigned>(element_size * 8);
  const size_t lane_count = vector_size / element_size;
  uint64_t accumulator = 0;
  if (is_add || is_addl) {
    // ADDV/UADDLV/SADDLV：每 lane 无符号零扩展后累加，再按结果位宽回绕。
    for (size_t lane = 0; lane < lane_count; ++lane) {
      uint64_t raw = 0;
      std::memcpy(&raw, context_.vector[source] + lane * element_size,
                  element_size);
      if (is_addl && u == 0) {
        raw = static_cast<uint64_t>(SignExtend(raw, bits));
      }
      accumulator += raw;
    }
    if (is_addl) {
      const uint64_t mask = bits >= 32 ? ~uint64_t{0} : WidthMask(bits * 2);
      accumulator &= mask;
    } else {
      accumulator &= WidthMask(bits);
    }
  } else if (is_max || is_min) {
    uint64_t raw = 0;
    std::memcpy(&raw, context_.vector[source], element_size);
    accumulator = raw;
    for (size_t lane = 1; lane < lane_count; ++lane) {
      uint64_t next = 0;
      std::memcpy(&next, context_.vector[source] + lane * element_size,
                  element_size);
      if (u == 0) {
        const int64_t a =
            static_cast<int64_t>(SignExtend(accumulator, bits));
        const int64_t b = static_cast<int64_t>(SignExtend(next, bits));
        accumulator = static_cast<uint64_t>(
            is_max ? std::max(a, b) : std::min(a, b));
      } else {
        accumulator = is_max ? std::max(accumulator, next)
                             : std::min(accumulator, next);
      }
    }
    accumulator &= WidthMask(bits);
  }
  uint8_t output[16] = {};
  const size_t result_size = is_addl ? element_size * 2 : element_size;
  std::memcpy(output, &accumulator, result_size);
  std::memcpy(context_.vector[destination], output, 16);
  context_.pc += 4;
  return true;
}

} // namespace nestvm::nativevm
