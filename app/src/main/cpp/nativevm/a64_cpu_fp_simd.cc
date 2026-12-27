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

bool A64Cpu::ExecuteFpSimdCopy(uint32_t instruction, uint64_t current_pc,
                                     bool* handled,
                                     std::string* error) {
  bool vector_handled = false;
  if (!ExecuteVectorPairwise(instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
     *handled = vector_handled; return vector_handled;
  }
  if (!ExecuteVectorAcrossLanes(instruction, current_pc, &vector_handled,
                                error) ||
      vector_handled) {
     *handled = vector_handled; return vector_handled;
  }
  if (!ExecuteVectorComparison(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
     *handled = vector_handled; return vector_handled;
  }
  if (!ExecuteVectorIntegerUnary(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
     *handled = vector_handled; return vector_handled;
  }
  if (!ExecuteVectorSaturatingNarrow(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
     *handled = vector_handled; return vector_handled;
  }
  if (!ExecuteVectorSaturatingMultiplyHigh(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
     *handled = vector_handled; return vector_handled;
  }
  if (!ExecuteVectorShiftNarrow(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
     *handled = vector_handled; return vector_handled;
  }
  if (!ExecuteVectorLongMultiply(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
     *handled = vector_handled; return vector_handled;
  }
  const A64CryptoResult crypto_result =
      ExecuteA64CryptoInstruction(context_, instruction);
  if (crypto_result == A64CryptoResult::kInvalid) {
    *handled = true; return Fault(A64FaultKind::kIll, current_pc, "crypto instruction", error);
  }
  if (crypto_result == A64CryptoResult::kExecuted) {
    context_.pc += 4;
    *handled = true; return true;
  }
  // Advanced SIMD copy: INS/MOV (general -> vector element), UMOV/MOV
  // (vector element -> general), DUP (general -> vector), and bitwise
  // three-same (AND/BIC/EOR/ORR/ORN/BSL/BIT/BIF). These are emitted by
  // libtool/libaom-style NEON initialization code in native libraries.
  {
    const uint32_t ins_general = instruction & 0xFFE0FC00u;
    if (ins_general == 0x4E001C00u) {
      const unsigned imm5 = (instruction >> 16) & 0x1Fu;
      if (imm5 != 0) {
        unsigned size = 0;
        while (size < 4 && ((imm5 >> size) & 1u) == 0) ++size;
        if (size < 4) {
          const unsigned elem = 1u << size;
          const unsigned index = imm5 >> (size + 1);
          const int rd = static_cast<int>(instruction & 0x1Fu);
          const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
          const size_t off = static_cast<size_t>(index) * elem;
          if (off + elem <= 16) {
            const uint64_t value = ReadZ(rn);
            std::memcpy(context_.vector[rd] + off, &value, elem);
            context_.pc += 4;
            *handled = true;
            return true;
          }
        }
      }
    }
    const uint32_t umov = instruction & 0xBFE0FC00u;
    if (umov == 0x0E003C00u) {
      const unsigned imm5 = (instruction >> 16) & 0x1Fu;
      if (imm5 != 0) {
        unsigned size = 0;
        while (size < 4 && ((imm5 >> size) & 1u) == 0) ++size;
        if (size < 4) {
          const unsigned elem = 1u << size;
          const unsigned index = imm5 >> (size + 1);
          const int rd = static_cast<int>(instruction & 0x1Fu);
          const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
          const size_t off = static_cast<size_t>(index) * elem;
          if (off + elem <= 16) {
            uint64_t value = 0;
            std::memcpy(&value, context_.vector[rn] + off, elem);
            WriteZ(rd, value, true);
            context_.pc += 4;
            *handled = true;
            return true;
          }
        }
      }
    }
    const uint32_t dup_general = instruction & 0xBFE0FC00u;
    if (dup_general == 0x0E000C00u) {
      const unsigned imm5 = (instruction >> 16) & 0x1Fu;
      if (imm5 != 0) {
        unsigned size = 0;
        while (size < 4 && ((imm5 >> size) & 1u) == 0) ++size;
        if (size < 4 && (imm5 == (1u << size))) {
          const unsigned elem = 1u << size;
          const size_t vector_size =
              (instruction & 0x40000000u) != 0 ? 16u : 8u;
          if (elem <= vector_size) {
            const int rd = static_cast<int>(instruction & 0x1Fu);
            const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
            const uint64_t value = ReadZ(rn);
            uint8_t out[16] = {};
            for (size_t off = 0; off < vector_size; off += elem) {
              std::memcpy(out + off, &value, elem);
            }
            std::memcpy(context_.vector[rd], out, 16);
            context_.pc += 4;
            *handled = true;
            return true;
          }
        }
      }
    }
    // INS (element): MOV Vd.T[dst], Vn.T[src]. imm5 encodes the
    // destination element (lowest set bit = element size, remaining bits =
    // index); bits 14:11 encode source index shifted left by size.
    if ((instruction & 0xFFE08400u) == 0x6E000400u) {
      const unsigned imm5 = (instruction >> 16) & 0x1Fu;
      if (imm5 != 0) {
        unsigned size = 0;
        while (size < 4 && ((imm5 >> size) & 1u) == 0) ++size;
        if (size < 4) {
          const unsigned elem = 1u << size;
          const unsigned dst_index = imm5 >> (size + 1);
          const unsigned src_index =
              ((instruction >> 11) & 0xFu) >> size;
          const int rd = static_cast<int>(instruction & 0x1Fu);
          const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
          const size_t dst_off = static_cast<size_t>(dst_index) * elem;
          const size_t src_off = static_cast<size_t>(src_index) * elem;
          if (dst_off + elem <= 16 && src_off + elem <= 16) {
            uint64_t value = 0;
            std::memcpy(&value, context_.vector[rn] + src_off, elem);
            std::memcpy(context_.vector[rd] + dst_off, &value, elem);
            context_.pc += 4;
            *handled = true;
            return true;
          }
        }
      }
    }
    // DUP (element): broadcast Vn.T[index] to every lane of Vd. The source
    // lane index addresses all 128 bits of Vn even when Q=0 selects a 64-bit
    // destination.
    if ((instruction & 0xBFE0FC00u) == 0x0E000400u) {
      const unsigned imm5 = (instruction >> 16) & 0x1Fu;
      if (imm5 != 0) {
        unsigned size = 0;
        while (size < 4 && ((imm5 >> size) & 1u) == 0) ++size;
        if (size < 4) {
          const unsigned elem = 1u << size;
          const unsigned index = imm5 >> (size + 1);
          const size_t src_off = static_cast<size_t>(index) * elem;
          const size_t vector_size =
              (instruction & 0x40000000u) != 0 ? 16u : 8u;
          if (src_off + elem <= 16 && elem <= vector_size) {
            const int rd = static_cast<int>(instruction & 0x1Fu);
            const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
            uint64_t value = 0;
            std::memcpy(&value, context_.vector[rn] + src_off, elem);
            uint8_t out[16] = {};
            for (size_t off = 0; off < vector_size; off += elem) {
              std::memcpy(out + off, &value, elem);
            }
            std::memcpy(context_.vector[rd], out, 16);
            context_.pc += 4;
            *handled = true;
            return true;
          }
        }
      }
    }
    // DUP (element) to scalar: MOV Bd/Hd/Sd/Dd, Vn.T[index] (0x5E.. form).
    // 目的标量寄存器的低 elem 字节写入源向量元素，高位置零。
    if ((instruction & 0xFFE0FC00u) == 0x5E000400u) {
      const unsigned imm5 = (instruction >> 16) & 0x1Fu;
      if (imm5 != 0) {
        unsigned size = 0;
        while (size < 4 && ((imm5 >> size) & 1u) == 0) ++size;
        if (size < 4) {
          const unsigned elem = 1u << size;
          const unsigned index = imm5 >> (size + 1);
          const size_t src_off = static_cast<size_t>(index) * elem;
          if (src_off + elem <= 16) {
            const int rd = static_cast<int>(instruction & 0x1Fu);
            const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
            uint8_t out[16] = {};
            std::memcpy(out, context_.vector[rn] + src_off, elem);
            std::memcpy(context_.vector[rd], out, 16);
            context_.pc += 4;
            *handled = true;
            return true;
          }
        }
      }
    }
    // Advanced SIMD permute: TRN1/TRN2, ZIP1/ZIP2, UZP1/UZP2.
    const uint32_t permute = instruction & 0xBF20FC00u;
    if (permute == 0x0E002800u || permute == 0x0E006800u ||
        permute == 0x0E003800u || permute == 0x0E007800u ||
        permute == 0x0E001800u || permute == 0x0E005800u) {
      const unsigned size = (instruction >> 22) & 0x3u;
      if (size < 4) {
        const size_t elem = size_t{1} << size;
        const size_t vector_size =
            (instruction & 0x40000000u) != 0 ? 16u : 8u;
        const size_t lanes = vector_size / elem;
        const int rd = static_cast<int>(instruction & 0x1Fu);
        const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
        const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
        const uint8_t* left = context_.vector[rn];
        const uint8_t* right = context_.vector[rm];
        uint8_t out[16] = {};
        const size_t half = lanes / 2;
        if (permute == 0x0E002800u || permute == 0x0E006800u) {
          const bool trn_odd = permute == 0x0E006800u;
          for (size_t i = 0; i < half; ++i) {
            const size_t src = 2 * i + (trn_odd ? 1 : 0);
            std::memcpy(out + (2 * i) * elem, left + src * elem, elem);
            std::memcpy(out + (2 * i + 1) * elem, right + src * elem, elem);
          }
        } else {
          const bool zip = permute == 0x0E003800u ||
                           permute == 0x0E007800u;
          const bool upper = permute == 0x0E007800u ||
                             permute == 0x0E005800u;
          if (zip) {
            const size_t base = upper ? half : 0;
            for (size_t i = 0; i < half; ++i) {
              std::memcpy(out + (2 * i) * elem, left + (base + i) * elem,
                          elem);
              std::memcpy(out + (2 * i + 1) * elem,
                          right + (base + i) * elem, elem);
            }
          } else {
            const size_t odd = upper ? 1 : 0;
            for (size_t i = 0; i < half; ++i) {
              std::memcpy(out + i * elem, left + (2 * i + odd) * elem, elem);
              std::memcpy(out + (half + i) * elem,
                          right + (2 * i + odd) * elem, elem);
            }
          }
        }
        std::memcpy(context_.vector[rd], out, 16);
        context_.pc += 4;
        *handled = true;
        return true;
      }
    }
    // Advanced SIMD table lookup: TBL/TBX (single or multiple 16-byte tables).
    const uint32_t tbl = instruction & 0xBFE09C00u;
    if (tbl == 0x0E000000u || tbl == 0x0E001000u) {
      const bool extend = tbl == 0x0E001000u;
      const bool wide = (instruction & 0x40000000u) != 0;
      const size_t vector_size = wide ? 16u : 8u;
      const unsigned table_count = ((instruction >> 13) & 0x3u) + 1u;
      const int rd = static_cast<int>(instruction & 0x1Fu);
      const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
      uint8_t index[16] = {};
      uint8_t tables[4][16] = {};
      uint8_t out[16] = {};
      std::memcpy(index, context_.vector[rm], 16);
      std::memcpy(out, context_.vector[rd], 16);
      for (unsigned ti = 0; ti < table_count; ++ti) {
        std::memcpy(tables[ti], context_.vector[(rn + ti) & 31], 16);
      }
      for (size_t i = 0; i < vector_size; ++i) {
        const unsigned idx = index[i];
        if (idx < table_count * 16u) {
          out[i] = tables[idx / 16u][idx % 16u];
        } else if (!extend) {
          out[i] = 0;
        }
      }
      if (wide) {
        std::memcpy(context_.vector[rd], out, 16);
      } else {
        std::memcpy(context_.vector[rd], out, 8);
      }
      context_.pc += 4;
      *handled = true;
      return true;
    }
    const uint32_t bitwise = instruction & 0xBFE0FC00u;
    const bool bw_and = bitwise == 0x0E201C00u;
    const bool bw_bic = bitwise == 0x0E601C00u;
    const bool bw_eor = bitwise == 0x2E201C00u;
    const bool bw_bsl = bitwise == 0x2E601C00u;
    const bool bw_bit = bitwise == 0x2EA01C00u;
    const bool bw_bif = bitwise == 0x2EE01C00u;
    const bool bw_orr = bitwise == 0x0EA01C00u;
    const bool bw_orn = bitwise == 0x0EE01C00u;
    if (bw_and || bw_bic || bw_eor || bw_bsl || bw_bit || bw_bif ||
        bw_orr || bw_orn) {
      const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
      const int rd = static_cast<int>(instruction & 0x1Fu);
      const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
      uint8_t out[16] = {};
      for (size_t i = 0; i < vector_size; ++i) {
        const uint8_t a = context_.vector[rn][i];
        const uint8_t b = context_.vector[rm][i];
        const uint8_t d = context_.vector[rd][i];
        uint8_t r = 0;
        if (bw_and) r = static_cast<uint8_t>(a & b);
        else if (bw_bic) r = static_cast<uint8_t>(a & ~b);
        else if (bw_eor) r = static_cast<uint8_t>(a ^ b);
        else if (bw_orr) r = static_cast<uint8_t>(a | b);
        else if (bw_orn) r = static_cast<uint8_t>(a | ~b);
        else if (bw_bsl) r = static_cast<uint8_t>((a & d) | (b & ~d));
        else if (bw_bit) r = static_cast<uint8_t>((a & b) | (d & ~b));
        else if (bw_bif) r = static_cast<uint8_t>((a & ~b) | (d & b));
        out[i] = r;
      }
      std::memcpy(context_.vector[rd], out, 16);
      context_.pc += 4;
      *handled = true;
      return true;
    }
  }
  // Advanced SIMD three different (widening/long): saddl/uaddl/ssubl/usubl,
  // saddw/uaddw/ssubw/usubw, smull/umull, smlal/umlal, smlsl/umlsl.
  const uint32_t vector_three_diff = instruction & 0x9F20FC00u;
  const bool three_diff_valid =
      vector_three_diff == 0x0E200000u ||
      vector_three_diff == 0x0E202000u ||
      vector_three_diff == 0x0E201000u ||
      vector_three_diff == 0x0E203000u ||
      vector_three_diff == 0x0E208000u ||
      vector_three_diff == 0x0E20A000u ||
      vector_three_diff == 0x0E20C000u;
  if (three_diff_valid) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size >= 3) {
      if (error != nullptr) *error = "nativevm: unsupported vector three different size";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector integer", error);
    }
    const unsigned src_bytes = 1u << size;
    const unsigned dst_bytes = src_bytes * 2;
    const unsigned src_bits = src_bytes * 8;
    const unsigned dst_bits = dst_bytes * 8;
    const unsigned count = 8u >> size;
    const bool q = (instruction & 0x40000000u) != 0;
    const bool is_unsigned = (instruction & 0x20000000u) != 0;
    const size_t narrow_offset = q ? 8u : 0u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const uint32_t op = vector_three_diff & 0x0000F000u;
    const bool is_widen_addsub = op == 0x1000u || op == 0x3000u;
    const bool is_sub = op == 0x2000u || op == 0x3000u ||
                        op == 0xA000u;
    const bool is_mul = op == 0xC000u || op == 0x8000u || op == 0xA000u;
    const bool has_accumulator = op == 0x8000u || op == 0xA000u;
    auto read_elem = [&](int reg, size_t offset, unsigned bytes) -> uint64_t {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[reg] + offset, bytes);
      return value;
    };
    auto extend_elem = [&](uint64_t value, unsigned bits) -> int64_t {
      if (is_unsigned) return static_cast<int64_t>(value);
      const uint64_t sign_bit = uint64_t{1} << (bits - 1);
      if (value & sign_bit) {
        return static_cast<int64_t>(value | (~uint64_t{0} << bits));
      }
      return static_cast<int64_t>(value);
    };
    uint8_t output[16] = {};
    uint8_t left_src[16] = {};
    uint8_t right_src[16] = {};
    uint8_t dest_src[16] = {};
    std::memcpy(left_src, context_.vector[rn], 16);
    std::memcpy(right_src, context_.vector[rm], 16);
    std::memcpy(dest_src, context_.vector[rd], 16);
    auto read_snapshot = [](const uint8_t* src, size_t offset,
                            unsigned bytes) -> uint64_t {
      uint64_t value = 0;
      std::memcpy(&value, src + offset, bytes);
      return value;
    };
    for (unsigned index = 0; index < count; ++index) {
      const size_t narrow_off = narrow_offset + index * src_bytes;
      const size_t wide_off = index * dst_bytes;
      const uint64_t a_narrow = read_snapshot(left_src, narrow_off, src_bytes);
      const uint64_t b_narrow = read_snapshot(right_src, narrow_off, src_bytes);
      uint64_t result = 0;
      if (is_mul) {
        uint64_t product = 0;
        if (is_unsigned) {
          product = a_narrow * b_narrow;
        } else {
          const int64_t sa = extend_elem(a_narrow, src_bits);
          const int64_t sb = extend_elem(b_narrow, src_bits);
          product = static_cast<uint64_t>(sa * sb);
        }
        if (has_accumulator) {
          const uint64_t acc = read_snapshot(dest_src, wide_off, dst_bytes);
          result = is_sub ? acc - product : acc + product;
        } else {
          result = product;
        }
      } else if (is_widen_addsub) {
        const uint64_t wide = read_snapshot(left_src, wide_off, dst_bytes);
        const uint64_t narrow = extend_elem(b_narrow, src_bits);
        result = is_sub ? wide - narrow : wide + narrow;
      } else {
        const uint64_t a = static_cast<uint64_t>(extend_elem(a_narrow, src_bits));
        const uint64_t b = static_cast<uint64_t>(extend_elem(b_narrow, src_bits));
        result = is_sub ? a - b : a + b;
      }
      if (dst_bits < 64) {
        result &= (uint64_t{1} << dst_bits) - 1;
      }
      std::memcpy(context_.vector[rd] + wide_off, &result, dst_bytes);
    }
    (void)output;
    context_.pc += 4;
    *handled = true;
    return true;
  }
  // Advanced SIMD shift by signed vector: SSHL/USHL/SRSHL/URSHL.
  const uint32_t vector_shift_op = instruction & 0xBF20FC00u;
  if (vector_shift_op == 0x0E204400u || vector_shift_op == 0x2E204400u ||
      vector_shift_op == 0x0E205400u || vector_shift_op == 0x2E205400u) {
    const bool is_unsigned = vector_shift_op == 0x2E204400u ||
                             vector_shift_op == 0x2E205400u;
    const bool rounding = vector_shift_op == 0x0E205400u ||
                          vector_shift_op == 0x2E205400u;
    const unsigned size = (instruction >> 22) & 0x3u;
    const unsigned elem_bytes = 1u << size;
    const unsigned elem_bits = elem_bytes * 8;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const uint64_t mask = elem_bits == 64 ? ~uint64_t{0}
                                          : ((uint64_t{1} << elem_bits) - 1);
    if (vector_size < 16) {
      std::memset(context_.vector[rd] + vector_size, 0, 16 - vector_size);
    }
    for (size_t offset = 0; offset < vector_size; offset += elem_bytes) {
      uint64_t ua = 0, ub = 0;
      std::memcpy(&ua, context_.vector[rn] + offset, elem_bytes);
      std::memcpy(&ub, context_.vector[rm] + offset, elem_bytes);
      const int64_t shift =
          static_cast<int64_t>(static_cast<int8_t>(ub & 0xffu));
      uint64_t result = 0;
      if (is_unsigned) {
        if (shift >= 0) {
          if (static_cast<uint64_t>(shift) < elem_bits) {
            result = (ua << shift) & mask;
          }
        } else {
          const int64_t amount = -shift;
          if (amount < static_cast<int64_t>(elem_bits)) {
            if (rounding) {
              const unsigned __int128 rounded =
                  (static_cast<unsigned __int128>(ua) +
                   (static_cast<unsigned __int128>(1) << (amount - 1))) >>
                  amount;
              result = static_cast<uint64_t>(rounded) & mask;
            } else {
              result = ua >> amount;
            }
          } else if (rounding && amount == static_cast<int64_t>(elem_bits)) {
            const unsigned __int128 rounded =
                (static_cast<unsigned __int128>(ua) +
                 (static_cast<unsigned __int128>(1) << (amount - 1))) >>
                amount;
            result = static_cast<uint64_t>(rounded) & mask;
          }
        }
      } else {
        int64_t sa = 0;
        if ((ua & (uint64_t{1} << (elem_bits - 1))) != 0) {
          sa = static_cast<int64_t>(ua | (~uint64_t{0} << elem_bits));
        } else {
          sa = static_cast<int64_t>(ua);
        }
        if (shift >= 0) {
          if (static_cast<uint64_t>(shift) < elem_bits) {
            result = (static_cast<uint64_t>(sa) << shift) & mask;
          }
        } else {
          const bool wide_shift =
              shift <= -static_cast<int64_t>(elem_bits);
          if (rounding) {
            if (wide_shift) {
              result = 0;
            } else {
              const int64_t amount = -shift;
              __int128 value = sa;
              value += (static_cast<__int128>(1) << (amount - 1));
              value >>= amount;
              result = static_cast<uint64_t>(value) & mask;
            }
          } else {
            if (wide_shift) {
              result = sa < 0 ? mask : 0;
            } else {
              const int64_t amount = -shift;
              result = static_cast<uint64_t>(sa >> amount) & mask;
            }
          }
        }
      }
      std::memcpy(context_.vector[rd] + offset, &result, elem_bytes);
    }
    context_.pc += 4;
    *handled = true;
    return true;
  }
  // Advanced SIMD narrowing: XTN/SQXTN/UQXTN/SQXTUN (含 2 高半部形式).
  const uint32_t vector_narrow_op = instruction & 0xBF20FC00u;
  if (vector_narrow_op == 0x0E202800u || vector_narrow_op == 0x2E202800u ||
      vector_narrow_op == 0x0E204800u || vector_narrow_op == 0x2E204800u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size >= 3) {
      if (error != nullptr) *error = "nativevm: unsupported vector narrow size";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector narrow", error);
    }
    const unsigned dst_bytes = 1u << size;
    const unsigned dst_bits = dst_bytes * 8;
    const unsigned src_bytes = dst_bytes * 2;
    const unsigned src_bits = dst_bits * 2;
    const unsigned count = 8u >> size;
    const bool high_half = (instruction & 0x40000000u) != 0;
    const bool is_unsigned = (instruction & 0x20000000u) != 0;
    const bool saturating = vector_narrow_op == 0x0E204800u ||
                            vector_narrow_op == 0x2E204800u ||
                            vector_narrow_op == 0x2E202800u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint64_t dst_mask =
        dst_bits == 64 ? ~uint64_t{0} : ((uint64_t{1} << dst_bits) - 1);
    uint8_t output[16] = {};
    if (high_half) std::memcpy(output, context_.vector[rd], 8);
    for (unsigned index = 0; index < count; ++index) {
      uint64_t raw = 0;
      std::memcpy(&raw, context_.vector[rn] + index * src_bytes, src_bytes);
      int64_t signed_value = 0;
      if ((raw & (uint64_t{1} << (src_bits - 1))) != 0) {
        signed_value = static_cast<int64_t>(raw | (~uint64_t{0} << src_bits));
      } else {
        signed_value = static_cast<int64_t>(raw);
      }
      uint64_t result = 0;
      if (!saturating) {
        result = raw & dst_mask;
      } else if (vector_narrow_op == 0x0E202800u) {
        // 保留分支：ISSUE 未使用（由 saturating 处理），确保编译器无误.
        result = raw & dst_mask;
      } else if (vector_narrow_op == 0x0E204800u) {
        const int64_t min = -(int64_t{1} << (dst_bits - 1));
        const int64_t max = (int64_t{1} << (dst_bits - 1)) - 1;
        const int64_t clamped = signed_value < min ? min
                               : (signed_value > max ? max : signed_value);
        result = static_cast<uint64_t>(clamped) & dst_mask;
      } else if (vector_narrow_op == 0x2E204800u) {
        const int64_t max = static_cast<int64_t>(dst_mask);
        const int64_t clamped = raw > static_cast<uint64_t>(max)
                                    ? max
                                    : static_cast<int64_t>(raw);
        result = static_cast<uint64_t>(clamped) & dst_mask;
      } else {  // SQXTUN: signed -> unsigned saturated
        const int64_t max = static_cast<int64_t>(dst_mask);
        const int64_t clamped = signed_value < 0 ? 0
                               : (signed_value > max ? max : signed_value);
        result = static_cast<uint64_t>(clamped) & dst_mask;
      }
      std::memcpy(output + (high_half ? 8u : 0u) + index * dst_bytes,
                  &result, dst_bytes);
    }
    std::memcpy(context_.vector[rd], output, 16);
    context_.pc += 4;
    *handled = true;
    return true;
  }
  // Advanced SIMD EXT (vector byte extract from Vn:Vm).
  if ((instruction & 0xBFE08400u) == 0x2E000000u) {
    const bool q = (instruction & 0x40000000u) != 0;
    const size_t bytes = q ? 16u : 8u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const size_t imm = static_cast<size_t>((instruction >> 11) & 0xFu);
    const size_t start = imm % bytes;
    uint8_t concat[32] = {};
    std::memcpy(concat, context_.vector[rn], bytes);
    std::memcpy(concat + bytes, context_.vector[rm], bytes);
    uint8_t output[16] = {};
    std::memcpy(output, concat + start, bytes);
    std::memcpy(context_.vector[rd], output, 16);
    context_.pc += 4;
    *handled = true;
    return true;
  }
  return true;
}

} // namespace nestvm::nativevm
