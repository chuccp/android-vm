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

bool A64Cpu::ExecuteFpSimdByElement(uint32_t instruction, uint64_t current_pc,
                                     bool* handled,
                                     std::string* error) {
  const uint32_t vector_logical = instruction & 0xBFE0FC00u;
  if (vector_logical == 0x0E201C00u || vector_logical == 0x0EA01C00u ||
      vector_logical == 0x0E601C00u || vector_logical == 0x2E201C00u ||
      vector_logical == 0x2EA01C00u || vector_logical == 0x2E601C00u) {
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    for (size_t index = 0; index < vector_size; ++index) {
      const uint8_t a = context_.vector[left][index];
      const uint8_t b = context_.vector[right][index];
      uint8_t value = 0;
      if (vector_logical == 0x0E201C00u) {
        value = a & b;
      } else if (vector_logical == 0x0EA01C00u) {
        value = a | b;
      } else if (vector_logical == 0x0E601C00u) {
        value = a & ~b;
      } else if (vector_logical == 0x2E201C00u) {
        value = a ^ b;
      } else if (vector_logical == 0x2EA01C00u) {
        value = a | ~b;
      } else {
        value = (a & b) | (context_.vector[destination][index] & ~b);
      }
      context_.vector[destination][index] = value;
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  const uint32_t vector_immediate_shift = instruction & 0xBF80FC00u;
  const bool vector_shift_left = vector_immediate_shift == 0x0F005400u;
  // 右移指令在 bits[15:10] 的实际 opcode 是 0x0400（此前误写成 0x3C00，
  // 导致 `ushr.4s v1,v2,#0x18`(0x6F280441) 等全部落到 unsupported）。
  const bool vector_shift_signed_right =
      vector_immediate_shift == 0x0F000400u;
  const bool vector_shift_unsigned_right =
      vector_immediate_shift == 0x2F000400u;
  const bool vector_shift_signed_accumulate =
      vector_immediate_shift == 0x0F001400u;
  const bool vector_shift_unsigned_accumulate =
      vector_immediate_shift == 0x2F001400u;
  const bool vector_shift_insert = vector_immediate_shift == 0x2F004400u;
  const bool vector_shift_left_insert = vector_immediate_shift == 0x2F005400u;
  // 立即数移位要求 immh != 0；immh == 0 的同一编码空间是向量立即数
  // MOVI/MVNI/FMOV（cmode 落在 bits[15:12]），必须先排除再落到后面的
  // Modified-immediate 处理，否则 `mvni.4s v0,#0x80,lsl #16`(0x6F044400)
  // 被误报为非法 vector shift。
  if (((instruction >> 19) & 0xFu) != 0 &&
      (vector_shift_left || vector_shift_signed_right ||
       vector_shift_unsigned_right || vector_shift_signed_accumulate ||
       vector_shift_unsigned_accumulate || vector_shift_insert ||
       vector_shift_left_insert)) {
    const uint32_t immh = (instruction >> 19) & 0xFu;
    unsigned element_bits = 8;
    for (unsigned bit = 1; bit < 4; ++bit) {
      if ((immh & (uint32_t{1} << bit)) != 0) element_bits = 8u << bit;
    }
    const size_t element_size = element_bits / 8;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (element_size > vector_size) {
      if (error != nullptr) *error = "nativevm: invalid vector shift shape";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector shift", error);
    }
    const unsigned immb = (instruction >> 16) & 0x7u;
    // 移位量编码是 7 位的 immh:immb（不是单独的 immb）：右移 amount =
    // 2*esize - immh:immb（1..esize），左移 amount = immh:immb - esize。
    const unsigned shift_imm = (immh << 3) | immb;
    const unsigned amount = (vector_shift_left || vector_shift_left_insert)
                                ? shift_imm - element_bits
                                : 2u * element_bits - shift_imm;
    if (shift_imm < element_bits || amount == 0 || amount > element_bits) {
      if (error != nullptr) *error = "nativevm: invalid vector shift amount";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector shift", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t source_value = 0;
      uint64_t destination_value = 0;
      std::memcpy(&source_value, context_.vector[source] + offset,
                  element_size);
      std::memcpy(&destination_value, context_.vector[destination] + offset,
                  element_size);
      const uint64_t mask = WidthMask(element_bits);
      const bool full_shift = amount >= element_bits;
      // 真实硬件语义（已用 vsliq/vsriq 在 arm64 主机核对）：
      //   SLI #n: 保留 dst 低 n 位，其余 fill 自 src << n；
      //   SRI #n: 保留 dst 高 n 位，其余 fill 自 src >> n。
      const uint64_t low_keep_mask =
          full_shift ? 0 : WidthMask(amount);
      const uint64_t upper_fill_mask =
          full_shift ? 0 : (mask & ~WidthMask(amount));
      const uint64_t upper_keep_mask =
          full_shift ? mask : (mask & ~WidthMask(element_bits - amount));
      const uint64_t low_fill_mask =
          full_shift ? 0 : WidthMask(element_bits - amount);
      const bool signed_lane =
          (SignedLane(source_value, element_bits) < 0);
      const uint64_t sign_fill = signed_lane ? mask : 0;
      auto shift_right_unsigned = [&](uint64_t v) -> uint64_t {
        return full_shift ? 0 : (v & mask) >> amount;
      };
      auto shift_right_signed = [&](uint64_t v) -> uint64_t {
        if (full_shift) return sign_fill;
        return static_cast<uint64_t>(
            SignedLane(v, element_bits) >> amount) & mask;
      };
      const uint64_t shift_left_safe =
          full_shift ? 0 : ((source_value << amount) & mask);
      uint64_t result = 0;
      if (vector_shift_left) {
        result = shift_left_safe;
      } else if (vector_shift_signed_right) {
        result = shift_right_signed(source_value);
      } else if (vector_shift_unsigned_right) {
        result = shift_right_unsigned(source_value);
      } else if (vector_shift_signed_accumulate) {
        result = (destination_value + shift_right_signed(source_value)) & mask;
      } else if (vector_shift_unsigned_accumulate) {
        result =
            (destination_value + shift_right_unsigned(source_value)) & mask;
      } else if (vector_shift_insert) {
        // SRI：保留目标高 amount 位，其余用源逻辑右移填充（放入低位）。
        result = (destination_value & upper_keep_mask) |
                 (shift_right_unsigned(source_value) & low_fill_mask);
      } else {
        // SLI：保留目标低 amount 位，其余用源左移填充（放入高位）。
        result = (destination_value & low_keep_mask) |
                 (shift_left_safe & upper_fill_mask);
      }
      std::memcpy(output + offset, &result, element_size);
    }
    // output 已 16 字节零初始化；整 16 字节写回以清零 Q=0 的高 64 位。
    std::memcpy(context_.vector[destination], output, 16);
    context_.pc += 4;
    *handled = true; return true;
  }
  // Advanced SIMD 浮点 by-element（FMUL/FMULX/FMLA/FMLS）：
  // 向量形式 bits[31:24]=0 Q U 01111，标量形式 bits[31:24]=0 1 U 11111；
  // size=10(S)/11(D)，索引位 L=bit21、H=bit11，Rm=bits[20:16]。
  {
    const uint32_t indexed_family = instruction & 0x9F000000u;
    const bool vector_indexed = indexed_family == 0x0F000000u;
    const bool scalar_indexed = indexed_family == 0x1F000000u;
    const unsigned size = (instruction >> 22) & 0x3u;
    const unsigned opcode = (instruction >> 12) & 0xFu;
    const bool is_mul = opcode == 9u;
    const bool is_mla = opcode == 1u;
    const bool is_mls = opcode == 5u;
    if ((vector_indexed || scalar_indexed) &&
        (size == 2u || size == 3u) && (is_mul || is_mla || is_mls)) {
      const unsigned scalar_type = size == 3u ? 1u : 0u;
      const size_t lane_size = size == 3u ? 8u : 4u;
      const bool unsigned_op = (instruction & 0x20000000u) != 0;
      const bool q = (instruction & 0x40000000u) != 0;
      const unsigned l_bit = (instruction >> 21) & 0x1u;
      const unsigned h_bit = (instruction >> 11) & 0x1u;
      const int destination = static_cast<int>(instruction & 0x1Fu);
      const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
      const size_t lane_count =
          scalar_indexed ? 1u : (q ? (16u / lane_size) : (8u / lane_size));
      const unsigned lane_index =
          size == 3u ? h_bit : ((h_bit << 1) | l_bit);
      const size_t source_offset = lane_index * lane_size;
      if (source_offset + lane_size <= 16u) {
        const long double lane_value =
            ReadVectorFp(context_, right, source_offset, scalar_type);
        std::array<long double, 4> results{};
        uint32_t raised = 0;
        for (size_t lane = 0; lane < lane_count; ++lane) {
          const size_t offset = lane * lane_size;
          const long double a =
              ReadVectorFp(context_, left, offset, scalar_type);
          long double result = 0;
          if (is_mul) {
            result = a * lane_value;
            raised |= ClassifyFpArithmetic(
                a, lane_value, result, 0,
                static_cast<FpClassificationPrecision>(scalar_type));
            if (unsigned_op && ((std::isinf(a) && lane_value == 0) ||
                                (std::isinf(lane_value) && a == 0))) {
              result = std::copysign(2.0L, a * lane_value);
            }
          } else {
            const long double c =
                ReadVectorFp(context_, destination, offset, scalar_type);
            const long double product = a * lane_value;
            raised |= ClassifyFpArithmetic(
                a, lane_value, product, 0,
                static_cast<FpClassificationPrecision>(scalar_type));
            result = is_mla ? (c + product) : (c - product);
            raised |= ClassifyFpArithmetic(
                is_mla ? c : c, is_mla ? product : -product, result, 2,
                static_cast<FpClassificationPrecision>(scalar_type));
          }
          results[lane] = result;
        }
        SetFpFlags(context_, raised);
        if (FpExceptionTrapped(context_, raised)) {
          *handled = true;
          return Fault(A64FaultKind::kFpe, current_pc,
                       "vector FP indexed arithmetic", error);
        }
        for (size_t lane = 0; lane < lane_count; ++lane) {
          WriteVectorFp(context_, destination, lane * lane_size, scalar_type,
                        results[lane]);
        }
        if (!scalar_indexed && !q) {
          std::memset(context_.vector[destination] + 8, 0, 8);
        }
        context_.pc += 4;
        *handled = true;
        return true;
      }
    }
  }
    // Advanced SIMD 整数 by-element（同宽，16/32 位 lane）：MLA/MLS/MUL/
  // SQDMULH/SQRDMULH/SQRDMLAH/SQRDMLSH，以及 SDOT/UDOT/USDOT（4×8 位点积）。
  // 编码 0 Q U 01111 size L M Rm opcode H 0 Rn Rd。libajx 的 NEON 像素/
  // 矩阵热路径大量使用 `mla v2.2s, v0.2s, v1.s[0]`（0x2f810002）等指令；
  // 此前落到 unsupported 依赖 JIT 兜底，JIT 全局块预算满时会变成 guest
  // SIGILL（应用被自己的 crash handler 终止）。
  {
    const uint32_t indexed_family = instruction & 0x9F000000u;
    if (indexed_family == 0x0F000000u) {
      const bool q = (instruction & 0x40000000u) != 0;
      const bool u = (instruction & 0x20000000u) != 0;
      const unsigned size = (instruction >> 22) & 0x3u;
      const unsigned opcode = (instruction >> 12) & 0xFu;
      const bool same_width =
          (size == 1u || size == 2u) &&
          ((u && (opcode == 0u || opcode == 4u || opcode == 13u ||
                  opcode == 15u)) ||
           (!u && (opcode == 8u || opcode == 12u || opcode == 13u)));
      if (same_width) {
        const unsigned lane_bytes = size == 1u ? 2u : 4u;
        const unsigned lane_count = (q ? 16u : 8u) / lane_bytes;
        const unsigned lane_mask = lane_bytes == 2u ? 0xFFFFu : 0xFFFFFFFFu;
        const unsigned l = (instruction >> 21) & 1u;
        const unsigned h = (instruction >> 11) & 1u;
        const int destination = static_cast<int>(instruction & 0x1Fu);
        const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
        int right = 0;
        unsigned index = 0;
        if (size == 1u) {
          const unsigned m = (instruction >> 20) & 1u;
          right = static_cast<int>((instruction >> 16) & 0xFu);
          index = (h << 2) | (l << 1) | m;
        } else {
          right = static_cast<int>((instruction >> 16) & 0x1Fu);
          index = (h << 1) | l;
        }
        uint64_t element_raw = 0;
        std::memcpy(&element_raw,
                    context_.vector[right] + index * lane_bytes, lane_bytes);
        const int64_t element_signed =
            lane_bytes == 2u
                ? static_cast<int64_t>(
                      static_cast<int16_t>(element_raw & 0xFFFFu))
                : static_cast<int64_t>(
                      static_cast<int32_t>(element_raw & 0xFFFFFFFFu));
        auto read_lane = [&](int reg, unsigned lane) -> uint64_t {
          uint64_t raw = 0;
          std::memcpy(&raw, context_.vector[reg] + lane * lane_bytes,
                      lane_bytes);
          return raw;
        };
        auto write_lane = [&](int reg, unsigned lane, uint64_t value) -> void {
          value &= lane_mask;
          std::memcpy(context_.vector[reg] + lane * lane_bytes, &value,
                      lane_bytes);
        };
        const bool is_mla = u && opcode == 0u;
        const bool is_mls = u && opcode == 4u;
        const bool is_mul = !u && opcode == 8u;
        const bool is_sqdmulh = !u && opcode == 12u;
        const bool is_sqrdmulh = !u && opcode == 13u;
        const bool is_sqrdmlah = u && opcode == 13u;
        const bool is_sqrdmlsh = u && opcode == 15u;
        const int64_t signed_max =
            lane_bytes == 2u ? 32767 : 2147483647ll;
        const int64_t signed_min =
            lane_bytes == 2u ? -32768 : -2147483648ll;
        auto saturate_signed = [&](__int128 v) -> int64_t {
          if (v > signed_max) return signed_max;
          if (v < signed_min) return signed_min;
          return static_cast<int64_t>(v);
        };
        const unsigned lane_bits = lane_bytes * 8u;
        for (unsigned lane = 0; lane < lane_count; ++lane) {
          const uint64_t a_raw = read_lane(left, lane);
          const uint64_t d_raw = read_lane(destination, lane);
          uint64_t out = 0;
          if (is_mla || is_mls || is_mul) {
            const uint64_t product = (a_raw * element_raw) & lane_mask;
            if (is_mul) {
              out = product;
            } else if (is_mla) {
              out = (d_raw + product) & lane_mask;
            } else {
              out = (d_raw - product) & lane_mask;
            }
          } else {
            const int64_t sa =
                lane_bytes == 2u
                    ? static_cast<int16_t>(a_raw & 0xFFFFu)
                    : static_cast<int32_t>(a_raw & 0xFFFFFFFFu);
            __int128 product =
                static_cast<__int128>(sa) * element_signed;
            __int128 scaled = product * 2;
            if (is_sqrdmulh || is_sqrdmlah || is_sqrdmlsh) {
              scaled += static_cast<__int128>(1) << (lane_bits - 1u);
            }
            const int64_t hi =
                saturate_signed(scaled >> lane_bits);
            if (is_sqdmulh || is_sqrdmulh) {
              out = static_cast<uint64_t>(hi) & lane_mask;
            } else {
              const int64_t d_signed =
                  lane_bytes == 2u
                      ? static_cast<int16_t>(d_raw & 0xFFFFu)
                      : static_cast<int32_t>(d_raw & 0xFFFFFFFFu);
              const int64_t sum = saturate_signed(
                  static_cast<__int128>(d_signed) +
                  (is_sqrdmlah ? hi : -hi));
              out = static_cast<uint64_t>(sum) & lane_mask;
            }
          }
          write_lane(destination, lane, out);
        }
        if (!q) {
          std::memset(context_.vector[destination] + 8, 0, 8);
        }
        context_.pc += 4;
        *handled = true;
        return true;
      }
      const bool dot = size == 2u &&
                       (opcode == 14u || (opcode == 15u && !u));
      if (dot) {
        // SDOT：signed×signed；UDOT：unsigned×unsigned；USDOT：unsigned×signed。
        const bool signed_first = !u && opcode == 14u;
        const bool signed_second = !u;
        const unsigned l = (instruction >> 21) & 1u;
        const unsigned h = (instruction >> 11) & 1u;
        const int destination = static_cast<int>(instruction & 0x1Fu);
        const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
        const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
        const unsigned element_index = (h << 1) | l;
        const unsigned lane_count = q ? 4u : 2u;
        for (unsigned lane = 0; lane < lane_count; ++lane) {
          int64_t sum = 0;
          for (unsigned k = 0; k < 4; ++k) {
            const uint8_t a_byte =
                context_.vector[left][lane * 4 + k];
            const uint8_t b_byte =
                context_.vector[right][element_index * 4 + k];
            const int64_t a =
                signed_first
                    ? static_cast<int64_t>(static_cast<int8_t>(a_byte))
                    : static_cast<int64_t>(a_byte);
            const int64_t b =
                signed_second
                    ? static_cast<int64_t>(static_cast<int8_t>(b_byte))
                    : static_cast<int64_t>(b_byte);
            sum += a * b;
          }
          uint32_t acc = 0;
          std::memcpy(&acc, context_.vector[destination] + lane * 4, 4);
          acc = static_cast<uint32_t>(
              static_cast<int64_t>(acc) + sum);
          std::memcpy(context_.vector[destination] + lane * 4, &acc, 4);
        }
        if (!q) {
          std::memset(context_.vector[destination] + 8, 0, 8);
        }
        context_.pc += 4;
        *handled = true;
        return true;
      }
    }
  }
  return true;
}

} // namespace nestvm::nativevm
