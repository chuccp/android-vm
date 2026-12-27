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

bool A64Cpu::ExecuteFpSimdWide(uint32_t instruction, uint64_t current_pc,
                                     bool* handled,
                                     std::string* error) {
  // Advanced SIMD widening multiply by element:
  // SMULL/UMULL/SMLAL/UMLAL (含 2 高半部形式).
  if ((instruction & 0x9F00F400u) == 0x0F00A000u ||
      (instruction & 0x9F00F400u) == 0x0F002000u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size < 1 || size >= 3) {
      if (error != nullptr) *error = "nativevm: unsupported vector mul-by-element size";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector mul element", error);
    }
    const unsigned src_bytes = 1u << size;
    const unsigned dst_bytes = src_bytes * 2;
    const unsigned src_bits = src_bytes * 8;
    const unsigned count = 8u >> size;
    const bool q = (instruction & 0x40000000u) != 0;
    const bool is_unsigned = (instruction & 0x20000000u) != 0;
    const bool accumulate =
        (instruction & 0x0000F000u) == 0x00002000u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const unsigned h = (instruction >> 11) & 1u;
    const unsigned l = (instruction >> 21) & 1u;
    const unsigned m = (instruction >> 20) & 1u;
    const int rm = size == 1
                       ? static_cast<int>((instruction >> 16) & 0xFu)
                       : static_cast<int>((instruction >> 16) & 0x1Fu);
    const unsigned element_index =
        size == 1 ? ((h << 2) | (l << 1) | m) : ((h << 1) | l);
    uint64_t element_raw = 0;
    std::memcpy(&element_raw,
                context_.vector[rm] + element_index * src_bytes, src_bytes);
    int64_t element_signed = 0;
    if (!is_unsigned && (element_raw & (uint64_t{1} << (src_bits - 1))) != 0) {
      element_signed = static_cast<int64_t>(
          element_raw | (~uint64_t{0} << src_bits));
    } else {
      element_signed = static_cast<int64_t>(element_raw);
    }
    const size_t src_offset = q ? 8u : 0u;
    for (unsigned index = 0; index < count; ++index) {
      uint64_t narrow_raw = 0;
      std::memcpy(&narrow_raw,
                  context_.vector[rn] + src_offset + index * src_bytes,
                  src_bytes);
      uint64_t product = 0;
      if (is_unsigned) {
        product = narrow_raw * element_raw;
      } else {
        int64_t narrow_signed = 0;
        if ((narrow_raw & (uint64_t{1} << (src_bits - 1))) != 0) {
          narrow_signed = static_cast<int64_t>(
              narrow_raw | (~uint64_t{0} << src_bits));
        } else {
          narrow_signed = static_cast<int64_t>(narrow_raw);
        }
        product = static_cast<uint64_t>(narrow_signed * element_signed);
      }
      const size_t dst_offset = index * dst_bytes;
      if (accumulate) {
        uint64_t acc = 0;
        std::memcpy(&acc, context_.vector[rd] + dst_offset, dst_bytes);
        product += acc;
      }
      std::memcpy(context_.vector[rd] + dst_offset, &product, dst_bytes);
    }
    context_.pc += 4;
    *handled = true;
    return true;
  }
  // SHLL / SHLL2: widen each element and shift left by the source element
  // width. Q selects the lower/upper half of Vn; destination is 128-bit.
  if ((instruction & 0xBF3FFC00u) == 0x2E213800u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size < 3) {
      const unsigned source_bits = 8u << size;
      const unsigned destination_bits = source_bits * 2;
      const size_t source_size = source_bits / 8;
      const size_t destination_size = source_size * 2;
      const size_t lane_count = 8u / source_size;
      const size_t source_offset =
          (instruction & 0x40000000u) != 0 ? 8u : 0u;
      const int destination = static_cast<int>(instruction & 0x1Fu);
      const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
      uint8_t output[16] = {};
      for (size_t lane = 0; lane < lane_count; ++lane) {
        uint64_t value = 0;
        std::memcpy(&value, context_.vector[source] + source_offset +
                                lane * source_size, source_size);
        value = (value << source_bits) & WidthMask(destination_bits);
        std::memcpy(output + lane * destination_size, &value,
                    destination_size);
      }
      std::memcpy(context_.vector[destination], output, 16);
      context_.pc += 4;
      *handled = true; return true;
    }
  }
  const uint32_t vector_three_same = instruction & 0xBF20FC00u;
  if (vector_three_same == 0x0E208400u || vector_three_same == 0x2E208400u) {
    const bool subtract = vector_three_same == 0x2E208400u;
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      const uint64_t value =
          (subtract ? a - b : a + b) & WidthMask(element_size * 8);
      std::memcpy(output + offset, &value, element_size);
    }
    std::memcpy(context_.vector[destination], output, 16);
    context_.pc += 4;
    *handled = true; return true;
  }
  if (vector_three_same == 0x0E209C00u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      const uint64_t value = (a * b) & WidthMask(element_size * 8);
      std::memcpy(output + offset, &value, element_size);
    }
    std::memcpy(context_.vector[destination], output, 16);
    context_.pc += 4;
    *handled = true; return true;
  }
  // Advanced SIMD halving add/sub: SHADD/UHADD/SRHADD/URHADD/SHSUB/UHSUB.
  {
    const uint32_t halving = instruction & 0xBF20FC00u;
    const bool h_shadd = halving == 0x0E200400u;
    const bool h_uhadd = halving == 0x2E200400u;
    const bool h_srhadd = halving == 0x0E201400u;
    const bool h_urhadd = halving == 0x2E201400u;
    const bool h_shsub = halving == 0x0E202400u;
    const bool h_uhsub = halving == 0x2E202400u;
    if (h_shadd || h_uhadd || h_srhadd || h_urhadd || h_shsub || h_uhsub) {
      *handled = true;
      const unsigned size = (instruction >> 22) & 0x3u;
      if (size > 2) {
        if (error != nullptr) *error = "nativevm: invalid halving vector size";
        return Fault(A64FaultKind::kIll, current_pc, "vector integer", error);
      }
      const unsigned bits = 8u << size;
      const size_t element_size = size_t{1} << size;
      const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
      const int destination = static_cast<int>(instruction & 0x1Fu);
      const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
      const bool signed_values = h_shadd || h_srhadd || h_shsub;
      const bool add = h_shadd || h_uhadd || h_srhadd || h_urhadd;
      const bool rounding = h_srhadd || h_urhadd;
      const uint64_t mask = WidthMask(bits);
      uint8_t output[16] = {};
      for (size_t offset = 0; offset < vector_size; offset += element_size) {
        uint64_t a = 0;
        uint64_t b = 0;
        std::memcpy(&a, context_.vector[left] + offset, element_size);
        std::memcpy(&b, context_.vector[right] + offset, element_size);
        uint64_t result = 0;
        if (signed_values) {
          const __int128 sa = SignedLane(a, bits);
          const __int128 sb = SignedLane(b, bits);
          const __int128 r = add
              ? ((sa + sb + (rounding ? 1 : 0)) >> 1)
              : ((sa - sb) >> 1);
          result = static_cast<uint64_t>(r) & mask;
        } else if (add) {
          result = ((a + b + (rounding ? 1 : 0)) >> 1) & mask;
        } else {
          result = (((a - b) & mask) >> 1) & mask;
        }
        std::memcpy(output + offset, &result, element_size);
      }
      std::memcpy(context_.vector[destination], output, 16);
      context_.pc += 4;
      return true;
    }
  }
  const bool vector_three_qualified =
      vector_three_same == 0x0E206400u ||
      vector_three_same == 0x0E206C00u ||
      vector_three_same == 0x2E206400u ||
      vector_three_same == 0x2E206C00u ||
      vector_three_same == 0x0E20BC00u ||
      vector_three_same == 0x0E204400u ||
      vector_three_same == 0x2E204400u ||
      vector_three_same == 0x0E200C00u ||
      vector_three_same == 0x2E200C00u ||
      vector_three_same == 0x0E202C00u ||
      vector_three_same == 0x2E202C00u ||
      vector_three_same == 0x0E209400u ||
      vector_three_same == 0x2E209400u ||
      vector_three_same == 0x2E209C00u ||
      vector_three_same == 0x0E207C00u ||
      vector_three_same == 0x2E207C00u ||
      vector_three_same == 0x0E207400u ||
      vector_three_same == 0x2E207400u;
  if (vector_three_qualified) {
    const unsigned size = (instruction >> 22) & 0x3u;
    const unsigned bits = 8u << size;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (element_size > vector_size) {
      if (error != nullptr) *error = "nativevm: invalid vector integer shape";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector integer", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      uint64_t d = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      std::memcpy(&d, context_.vector[destination] + offset, element_size);
      uint64_t result = 0;
      bool saturated = false;
      if (vector_three_same == 0x0E206400u ||
          vector_three_same == 0x2E206400u ||
          vector_three_same == 0x0E206C00u ||
          vector_three_same == 0x2E206C00u) {
        const bool signed_values =
            vector_three_same == 0x0E206400u ||
            vector_three_same == 0x0E206C00u;
        const bool maximum =
            vector_three_same == 0x0E206400u ||
            vector_three_same == 0x2E206400u;
        if (signed_values) {
          const int64_t signed_a = SignedLane(a, bits);
          const int64_t signed_b = SignedLane(b, bits);
          result = static_cast<uint64_t>(
              maximum ? (signed_a > signed_b ? signed_a : signed_b)
                      : (signed_a < signed_b ? signed_a : signed_b));
        } else {
          result = maximum ? std::max(a, b) : std::min(a, b);
        }
      } else if (vector_three_same == 0x0E20BC00u) {
        const size_t lane = offset / element_size;
        const bool second_half = lane >= vector_size / element_size / 2;
        const size_t source_lane =
            (lane % (vector_size / element_size / 2)) ^ 1u;
        const int source = second_half ? right : left;
        uint64_t paired = 0;
        std::memcpy(&paired, context_.vector[source] +
                                 source_lane * element_size,
                    element_size);
        result = (a + paired) & WidthMask(bits);
      } else if (vector_three_same == 0x0E204400u ||
                 vector_three_same == 0x2E204400u) {
        const int64_t signed_shift = SignedLane(b, bits);
        const bool left_shift = signed_shift >= 0;
        const uint64_t amount =
            left_shift ? static_cast<uint64_t>(signed_shift)
                       : static_cast<uint64_t>(-static_cast<__int128>(
                             signed_shift));
        if (amount >= bits) {
          result = left_shift ? 0
                              : vector_three_same == 0x0E204400u &&
                                        SignedLane(a, bits) < 0
                                    ? WidthMask(bits)
                                    : 0;
        } else if (left_shift) {
          result = (a << amount) & WidthMask(bits);
        } else if (vector_three_same == 0x0E204400u) {
          result = static_cast<uint64_t>(SignedLane(a, bits) >> amount);
        } else {
          result = a >> amount;
        }
      } else if (vector_three_same == 0x0E200C00u ||
                 vector_three_same == 0x2E200C00u ||
                 vector_three_same == 0x0E202C00u ||
                 vector_three_same == 0x2E202C00u) {
        const bool signed_values =
            vector_three_same == 0x0E200C00u ||
            vector_three_same == 0x0E202C00u;
        const bool add =
            vector_three_same == 0x0E200C00u ||
            vector_three_same == 0x2E200C00u;
        result = add ? SaturatingAdd(a, b, bits, signed_values, &saturated)
                     : SaturatingSub(a, b, bits, signed_values, &saturated);
      } else if (vector_three_same == 0x0E209400u ||
                 vector_three_same == 0x2E209400u) {
        const uint64_t product = (a * b) & WidthMask(bits);
        result = vector_three_same == 0x0E209400u ? d + product : d - product;
      } else if (vector_three_same == 0x2E209C00u) {
        result = a * b;
      } else {
        const bool signed_values =
            vector_three_same == 0x0E207C00u ||
            vector_three_same == 0x0E207400u;
        const bool accumulate =
            vector_three_same == 0x0E207C00u ||
            vector_three_same == 0x2E207C00u;
        uint64_t difference = 0;
        if (signed_values) {
          const __int128 delta =
              static_cast<__int128>(SignedLane(a, bits)) -
              SignedLane(b, bits);
          difference = static_cast<uint64_t>(delta < 0 ? -delta : delta);
        } else {
          difference = a > b ? a - b : b - a;
        }
        result = accumulate ? d + difference : difference;
      }
      if (saturated) context_.fpsr |= 1u << 27;
      std::memcpy(output + offset, &result, element_size);
    }
    std::memcpy(context_.vector[destination], output, 16);
    context_.pc += 4;
    *handled = true; return true;
  }
  const uint32_t vector_reduction = instruction & 0xBF3FFC00u;
  const bool vector_reduce_smax = vector_reduction == 0x0E30A800u;
  const bool vector_reduce_smin = vector_reduction == 0x0E31A800u;
  const bool vector_reduce_umax = vector_reduction == 0x2E30A800u;
  const bool vector_reduce_umin = vector_reduction == 0x2E31A800u;
  const bool vector_reduce_add = vector_reduction == 0x0E31B800u;
  if ((instruction & 0x40000000u) != 0 &&
      (vector_reduce_smax || vector_reduce_smin || vector_reduce_umax ||
       vector_reduce_umin || vector_reduce_add)) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 2) {
      if (error != nullptr) *error = "nativevm: invalid vector reduction";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector reduction", error);
    }
    const unsigned bits = 8u << size;
    const size_t element_size = size_t{1} << size;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    uint64_t result = vector_reduce_add ? 0 : 0;
    bool first = true;
    for (size_t offset = 0; offset < 16; offset += element_size) {
      uint64_t lane = 0;
      std::memcpy(&lane, context_.vector[source] + offset, element_size);
      if (vector_reduce_add) {
        result = (result + lane) & WidthMask(bits);
      } else if (vector_reduce_smax || vector_reduce_smin) {
        const int64_t value = SignedLane(lane, bits);
        if (first) {
          result = static_cast<uint64_t>(value);
        } else if (vector_reduce_smax) {
          if (value > static_cast<int64_t>(SignExtend(result, bits))) {
            result = static_cast<uint64_t>(value);
          }
        } else if (value < static_cast<int64_t>(SignExtend(result, bits))) {
          result = static_cast<uint64_t>(value);
        }
      } else if (first || (vector_reduce_umax ? lane > result : lane < result)) {
        result = lane;
      }
      first = false;
    }
    std::memset(context_.vector[destination], 0, 16);
    std::memcpy(context_.vector[destination], &result, element_size);
    context_.pc += 4;
    *handled = true; return true;
  }
  const uint32_t vector_long = instruction & 0xBF20FC00u;
  if (vector_long == 0x0E200000u || vector_long == 0x2E200000u ||
      vector_long == 0x0E201000u || vector_long == 0x2E201000u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 2) {
      if (error != nullptr) *error = "nativevm: invalid widening vector op";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "widening vector", error);
    }
    const bool signed_values =
        vector_long == 0x0E200000u || vector_long == 0x0E201000u;
    const bool accumulate =
        vector_long == 0x0E201000u || vector_long == 0x2E201000u;
    const unsigned source_bits = 8u << size;
    const size_t source_size = size_t{1} << size;
    const size_t destination_size = source_size * 2;
    const size_t destination_vector_size =
        (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const size_t source_offset =
        destination_vector_size == 16 ? destination_vector_size / 2 : 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t offset = 0; offset < destination_vector_size;
         offset += destination_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] +
                           (accumulate ? offset : source_offset + offset),
                  accumulate ? destination_size : source_size);
      std::memcpy(&b, context_.vector[right] + source_offset + offset,
                  source_size);
      const uint64_t lhs = accumulate
                               ? a
                               : signed_values
                                     ? static_cast<uint64_t>(
                                           SignExtend(a, source_bits))
                                     : a;
      const uint64_t rhs =
          signed_values
              ? static_cast<uint64_t>(SignExtend(b, source_bits))
              : b;
      const uint64_t value = lhs + rhs;
      std::memcpy(output + offset, &value, destination_size);
    }
    std::memcpy(context_.vector[destination], output, destination_vector_size);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xBF3FFC00u) == 0x0E212800u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 2) {
      if (error != nullptr) *error = "nativevm: invalid XTN size";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "XTN", error);
    }
    const size_t source_size = size_t{2} << size;
    const size_t destination_size = source_size / 2;
    const size_t lane_count = 16u / source_size;
    const bool upper = (instruction & 0x40000000u) != 0;
    const size_t destination_offset = upper ? 8u : 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t output[16] = {};
    std::memcpy(output, context_.vector[destination], 16);
    for (size_t lane = 0; lane < lane_count; ++lane) {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[source] + lane * source_size,
                  source_size);
      std::memcpy(output + destination_offset + lane * destination_size,
                  &value, destination_size);
    }
    std::memcpy(context_.vector[destination], output,
                upper ? 16u : 8u);
    context_.pc += 4;
    *handled = true; return true;
  }
  // 注意：长移位（SSHLL/USHLL 等）必须 immh != 0；immh == 0 时 bits[20:16]=immb
  // 与 cmode/imm5 区域重合，编码实际属于向量立即数 MOVI/MVNI（如
  // `movi v0.4h, #0x1, lsl #8` = 0x0F00A420），此前被这里抢先匹配并报非法指令。
  if ((instruction & 0x9F80FC00u) == 0x0F00A400u &&
      ((instruction >> 19) & 0xFu) != 0) {
    const bool unsigned_values = (instruction & 0x20000000u) != 0;
    const bool upper = (instruction & 0x40000000u) != 0;
    const uint32_t immh = (instruction >> 19) & 0xFu;
    if (immh > 7) {
      if (error != nullptr) *error = "nativevm: invalid long shift";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "long shift", error);
    }
    unsigned source_bits = 8;
    for (unsigned bit = 1; bit < 4; ++bit) {
      if ((immh & (uint32_t{1} << bit)) != 0) source_bits = 8u << bit;
    }
    const unsigned destination_bits = source_bits * 2;
    const unsigned shift = (instruction >> 16) & 0x7u;
    const size_t source_size = source_bits / 8;
    const size_t destination_size = destination_bits / 8;
    const size_t lane_count = 8 / source_size;
    const size_t source_offset = upper ? 8u : 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t lane = 0; lane < lane_count; ++lane) {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[source] + source_offset +
                              lane * source_size,
                  source_size);
      if (!unsigned_values) {
        value = static_cast<uint64_t>(SignExtend(value, source_bits));
      }
      value = (value << shift) & WidthMask(destination_bits);
      std::memcpy(output + lane * destination_size, &value,
                  destination_size);
    }
    std::memcpy(context_.vector[destination], output, 16);
    context_.pc += 4;
    *handled = true; return true;
  }
  return true;
}

} // namespace nestvm::nativevm
