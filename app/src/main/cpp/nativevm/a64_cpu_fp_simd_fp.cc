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

bool A64Cpu::ExecuteFpSimdFloat(uint32_t instruction, uint64_t current_pc,
                                     bool* handled,
                                     std::string* error) {
  const uint32_t vector_fp_fma = instruction & 0x3F20FC00u;
  if (vector_fp_fma == 0x0E20CC00u) {
    const bool subtract = (instruction & 0x00800000u) != 0;
    const unsigned type = (instruction >> 22) & 0x1u;
    const size_t lane_size = type == 1 ? 8u : 4u;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint32_t raised = 0;
    std::array<long double, 4> results{};
    size_t lane_count = 0;
    for (size_t offset = 0; offset < vector_size; offset += lane_size) {
      const long double accumulator =
          ReadVectorFp(context_, destination, offset, type);
      const long double a = ReadVectorFp(context_, left, offset, type);
      const long double b = ReadVectorFp(context_, right, offset, type);
      const long double product = a * b;
      raised |= ClassifyFpArithmetic(
          a, b, product, 0,
          type == 0 ? FpClassificationPrecision::kSingle
                    : FpClassificationPrecision::kDouble);
      const long double result =
          subtract ? std::fma(-a, b, accumulator)
                   : std::fma(a, b, accumulator);
      if (std::isfinite(a) && std::isfinite(b) &&
          std::isfinite(accumulator) && std::isinf(result)) {
        raised |= kFpOverflow | kFpInexact;
      }
      results[lane_count++] = result;
    }
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      return Fault(A64FaultKind::kFpe, current_pc, "vector FMA", error);
    }
    for (size_t lane = 0; lane < lane_count; ++lane) {
      WriteVectorFp(context_, destination, lane * lane_size, type,
                    results[lane]);
    }
    context_.pc += 4;
    *handled = true;
    return true;
  }
  // Advanced SIMD 浮点比较立即数 #0.0：FCMGT/FCMGE/FCMEQ/FCMLE/FCMLT。
  {
    const uint32_t compare_zero_key = instruction & 0xBFE0FC00u;
    const bool vector_fp_cmpgt_zero = compare_zero_key == 0x0EA0C800u;
    const bool vector_fp_cmpge_zero = compare_zero_key == 0x2EA0C800u;
    const bool vector_fp_cmpeq_zero = compare_zero_key == 0x0EA0D800u;
    const bool vector_fp_cmple_zero = compare_zero_key == 0x2EA0D800u;
    const bool vector_fp_cmplt_zero = compare_zero_key == 0x0EA0E800u;
    if (vector_fp_cmpgt_zero || vector_fp_cmpge_zero ||
        vector_fp_cmpeq_zero || vector_fp_cmple_zero ||
        vector_fp_cmplt_zero) {
      const unsigned size = (instruction >> 22) & 0x3u;
      if (size != 2u && size != 3u) {
        *handled = true;
        return Fault(A64FaultKind::kIll, current_pc,
                     "vector FP compare-zero", error);
      }
      const unsigned scalar_type = size == 3u ? 1u : 0u;
      const size_t lane_size = size == 3u ? 8u : 4u;
      const size_t vector_size =
          (instruction & 0x40000000u) != 0 ? 16u : 8u;
      const int destination = static_cast<int>(instruction & 0x1Fu);
      const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
      uint8_t output[16] = {};
      for (size_t offset = 0; offset < vector_size; offset += lane_size) {
        const long double value =
            ReadVectorFp(context_, source, offset, scalar_type);
        bool match = false;
        if (vector_fp_cmpgt_zero) {
          match = value > 0.0L;
        } else if (vector_fp_cmpge_zero) {
          match = value >= 0.0L;
        } else if (vector_fp_cmpeq_zero) {
          match = value == 0.0L;
        } else if (vector_fp_cmple_zero) {
          match = value <= 0.0L;
        } else {
          match = value < 0.0L;
        }
        if (match) {
          std::memset(output + offset, 0xFF, lane_size);
        }
      }
      std::memcpy(context_.vector[destination], output, vector_size);
      if (vector_size < 16) {
        std::memset(context_.vector[destination] + vector_size, 0,
                    16 - vector_size);
      }
      context_.pc += 4;
      *handled = true;
      return true;
    }
  }
  // 标量成对浮点加法：FADDP Sd/Dd, Vn.2S/.2D。
  if ((instruction & 0xFF3FFC00u) == 0x7E30D800u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 1u) {
      *handled = true;
      return Fault(A64FaultKind::kIll, current_pc,
                   "scalar FP pairwise add", error);
    }
    const unsigned scalar_type = size == 1u ? 1u : 0u;
    const size_t lane_size = size == 1u ? 8u : 4u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const long double left = ReadVectorFp(context_, source, 0, scalar_type);
    const long double right =
        ReadVectorFp(context_, source, lane_size, scalar_type);
    const long double result = left + right;
    std::memset(context_.vector[destination], 0, 16);
    WriteVectorFp(context_, destination, 0, scalar_type, result);
    context_.pc += 4;
    *handled = true;
    return true;
  }
  // 标量整数成对加法：ADDP Dd, Vn.2D（0x5EF1B800）。
  if ((instruction & 0xFFFFFC00u) == 0x5EF1B800u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint64_t left = 0;
    uint64_t right = 0;
    std::memcpy(&left, context_.vector[source], 8);
    std::memcpy(&right, context_.vector[source] + 8, 8);
    const uint64_t result = left + right;
    std::memset(context_.vector[destination], 0, 16);
    std::memcpy(context_.vector[destination], &result, 8);
    context_.pc += 4;
    *handled = true;
    return true;
  }
  const uint32_t vector_fp_reduce = instruction & 0xBFFFFC00u;
  const bool fp_reduce_max = vector_fp_reduce == 0x2E30F800u;
  const bool fp_reduce_min = vector_fp_reduce == 0x2EB0F800u;
  const bool fp_reduce_maxnm = vector_fp_reduce == 0x2E30C800u;
  const bool fp_reduce_minnm = vector_fp_reduce == 0x2EB0C800u;
  if (fp_reduce_max || fp_reduce_min || fp_reduce_maxnm ||
      fp_reduce_minnm) {
    const unsigned type = (instruction >> 22) & 0x1u;
    const size_t lane_size = type == 1 ? 8u : 4u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint64_t result_bits = 0;
    std::memcpy(&result_bits, context_.vector[source], lane_size);
    bool invalid = false;
    for (size_t offset = lane_size; offset < 16; offset += lane_size) {
      uint64_t value_bits = 0;
      std::memcpy(&value_bits, context_.vector[source] + offset, lane_size);
      bool lane_invalid = false;
      result_bits = FpMaxMinBits(
          result_bits, value_bits, static_cast<unsigned>(lane_size * 8),
          fp_reduce_min || fp_reduce_minnm,
          fp_reduce_maxnm || fp_reduce_minnm, &lane_invalid);
      invalid |= lane_invalid;
    }
    const uint32_t raised = invalid ? kFpInvalid : 0;
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      *handled = true;
      return Fault(A64FaultKind::kFpe, current_pc, "vector FP reduction",
                   error);
    }
    std::memset(context_.vector[destination], 0, 16);
    std::memcpy(context_.vector[destination], &result_bits, lane_size);
    context_.pc += 4;
    *handled = true;
    return true;
  }
  const uint32_t vector_fp_binary = instruction & 0x3FE0FC00u;
  const bool vector_fp_add = vector_fp_binary == 0x0E20D400u ||
                             vector_fp_binary == 0x0E60D400u;
  const bool vector_fp_sub = vector_fp_binary == 0x0EA0D400u ||
                             vector_fp_binary == 0x0EE0D400u;
  const bool vector_fp_abd = vector_fp_binary == 0x2EA0D400u ||
                             vector_fp_binary == 0x2EE0D400u;
  const bool vector_fp_mul = vector_fp_binary == 0x2E20DC00u ||
                             vector_fp_binary == 0x2E60DC00u;
  const bool vector_fp_div = vector_fp_binary == 0x2E20FC00u ||
                             vector_fp_binary == 0x2E60FC00u;
  const bool vector_fp_max = vector_fp_binary == 0x0E20F400u ||
                             vector_fp_binary == 0x0E60F400u;
  const bool vector_fp_min = vector_fp_binary == 0x0EA0F400u ||
                             vector_fp_binary == 0x0EE0F400u ||
                             vector_fp_binary == 0x2EA0F400u ||
                             vector_fp_binary == 0x2EE0F400u;
  const bool vector_fp_maxnm = vector_fp_binary == 0x0E20C400u ||
                               vector_fp_binary == 0x0E60C400u;
  const bool vector_fp_minnm = vector_fp_binary == 0x0EA0C400u ||
                               vector_fp_binary == 0x0EE0C400u;
  const bool vector_fp_cmpeq = vector_fp_binary == 0x0E20E400u ||
                               vector_fp_binary == 0x0E60E400u;
  const bool vector_fp_cmpge = vector_fp_binary == 0x2E20E400u ||
                               vector_fp_binary == 0x2E60E400u;
  const bool vector_fp_cmpgt = vector_fp_binary == 0x2EA0E400u ||
                               vector_fp_binary == 0x2EE0E400u;
  const bool vector_fp_add_half = vector_fp_binary == 0x0E401400u;
  const bool vector_fp_sub_half = vector_fp_binary == 0x0EC01400u;
  const bool vector_fp_abd_half = vector_fp_binary == 0x2EC01400u;
  const bool vector_fp_mul_half = vector_fp_binary == 0x2E401C00u;
  const bool vector_fp_max_half = vector_fp_binary == 0x0E403400u;
  const bool vector_fp_min_half = vector_fp_binary == 0x0EC03400u;
  const bool vector_fp_maxnm_half = vector_fp_binary == 0x0E400400u;
  const bool vector_fp_minnm_half = vector_fp_binary == 0x0EC00400u;
  const bool vector_fp_cmpeq_half = vector_fp_binary == 0x0E402400u;
  const bool vector_fp_cmpge_half = vector_fp_binary == 0x2E402400u;
  const bool vector_fp_cmpgt_half = vector_fp_binary == 0x2EC02400u;
  const bool vector_fp_maxmin =
      vector_fp_max || vector_fp_min || vector_fp_maxnm ||
      vector_fp_minnm || vector_fp_max_half || vector_fp_min_half ||
      vector_fp_maxnm_half || vector_fp_minnm_half;
  const bool vector_fp_half =
      vector_fp_add_half || vector_fp_sub_half || vector_fp_abd_half ||
      vector_fp_mul_half || vector_fp_max_half || vector_fp_min_half ||
      vector_fp_maxnm_half || vector_fp_minnm_half ||
      vector_fp_cmpeq_half || vector_fp_cmpge_half || vector_fp_cmpgt_half;
  if (vector_fp_add || vector_fp_sub || vector_fp_mul || vector_fp_div ||
      vector_fp_max ||
      vector_fp_min || vector_fp_maxnm || vector_fp_minnm || vector_fp_abd ||
      vector_fp_cmpeq || vector_fp_cmpge || vector_fp_cmpgt ||
      vector_fp_half) {
    const unsigned scalar_type =
        vector_fp_half ? 2u : static_cast<unsigned>((instruction >> 22) & 1u);
    const size_t lane_size =
        scalar_type == 1 ? 8u : scalar_type == 2 ? 2u : 4u;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    std::array<long double, 8> results{};
    std::array<uint64_t, 8> comparison_results{};
    uint32_t raised = 0;
    size_t result_count = 0;
    for (size_t offset = 0; offset < vector_size; offset += lane_size) {
      const long double a = ReadVectorFp(context_, left, offset, scalar_type);
      const long double b = ReadVectorFp(context_, right, offset, scalar_type);
      long double result = 0;
      bool comparison = true;
      bool match = false;
      if (vector_fp_add || vector_fp_add_half) {
        comparison = false;
        result = a + b;
        raised |= ClassifyFpArithmetic(
            a, b, result, 2,
            static_cast<FpClassificationPrecision>(scalar_type));
      } else if (vector_fp_sub || vector_fp_sub_half) {
        comparison = false;
        result = a - b;
        raised |= ClassifyFpArithmetic(
            a, b, result, 3,
            static_cast<FpClassificationPrecision>(scalar_type));
      } else if (vector_fp_mul || vector_fp_mul_half) {
        comparison = false;
        result = a * b;
        raised |= ClassifyFpArithmetic(
            a, b, result, 0,
            static_cast<FpClassificationPrecision>(scalar_type));
      } else if (vector_fp_div) {
        comparison = false;
        result = a / b;
        raised |= ClassifyFpArithmetic(
            a, b, result, 1,
            static_cast<FpClassificationPrecision>(scalar_type));
      } else if (vector_fp_max || vector_fp_max_half) {
        comparison = false;
        uint64_t left_bits = 0;
        uint64_t right_bits = 0;
        std::memcpy(&left_bits, context_.vector[left] + offset, lane_size);
        std::memcpy(&right_bits, context_.vector[right] + offset, lane_size);
        bool invalid = false;
        comparison_results[result_count] = FpMaxMinBits(
            left_bits, right_bits, static_cast<unsigned>(lane_size * 8),
            false, false, &invalid);
        raised |= invalid ? kFpInvalid : 0;
      } else if (vector_fp_min || vector_fp_min_half) {
        comparison = false;
        uint64_t left_bits = 0;
        uint64_t right_bits = 0;
        std::memcpy(&left_bits, context_.vector[left] + offset, lane_size);
        std::memcpy(&right_bits, context_.vector[right] + offset, lane_size);
        bool invalid = false;
        comparison_results[result_count] = FpMaxMinBits(
            left_bits, right_bits, static_cast<unsigned>(lane_size * 8),
            true, false, &invalid);
        raised |= invalid ? kFpInvalid : 0;
      } else if (vector_fp_maxnm || vector_fp_maxnm_half) {
        comparison = false;
        uint64_t left_bits = 0;
        uint64_t right_bits = 0;
        std::memcpy(&left_bits, context_.vector[left] + offset, lane_size);
        std::memcpy(&right_bits, context_.vector[right] + offset, lane_size);
        bool invalid = false;
        comparison_results[result_count] = FpMaxMinBits(
            left_bits, right_bits, static_cast<unsigned>(lane_size * 8),
            false, true, &invalid);
        raised |= invalid ? kFpInvalid : 0;
      } else if (vector_fp_minnm || vector_fp_minnm_half) {
        comparison = false;
        uint64_t left_bits = 0;
        uint64_t right_bits = 0;
        std::memcpy(&left_bits, context_.vector[left] + offset, lane_size);
        std::memcpy(&right_bits, context_.vector[right] + offset, lane_size);
        bool invalid = false;
        comparison_results[result_count] = FpMaxMinBits(
            left_bits, right_bits, static_cast<unsigned>(lane_size * 8),
            true, true, &invalid);
        raised |= invalid ? kFpInvalid : 0;
      } else if (vector_fp_abd || vector_fp_abd_half) {
        comparison = false;
        result = std::fabs(a - b);
        raised |= ClassifyFpArithmetic(
            a, b, a - b, 3,
            static_cast<FpClassificationPrecision>(scalar_type));
      } else if (vector_fp_cmpeq || vector_fp_cmpeq_half) {
        uint64_t left_bits = 0;
        uint64_t right_bits = 0;
        std::memcpy(&left_bits, context_.vector[left] + offset, lane_size);
        std::memcpy(&right_bits, context_.vector[right] + offset, lane_size);
        if (ClassifyFpNaNBits(left_bits,
                              static_cast<unsigned>(lane_size * 8)) != 0 ||
            ClassifyFpNaNBits(right_bits,
                              static_cast<unsigned>(lane_size * 8)) != 0) {
          raised |= kFpInvalid;
        }
        match = a == b;
      } else if (vector_fp_cmpge || vector_fp_cmpge_half) {
        uint64_t left_bits = 0;
        uint64_t right_bits = 0;
        std::memcpy(&left_bits, context_.vector[left] + offset, lane_size);
        std::memcpy(&right_bits, context_.vector[right] + offset, lane_size);
        if (ClassifyFpNaNBits(left_bits,
                              static_cast<unsigned>(lane_size * 8)) != 0 ||
            ClassifyFpNaNBits(right_bits,
                              static_cast<unsigned>(lane_size * 8)) != 0) {
          raised |= kFpInvalid;
        }
        match = a >= b;
      } else {
        uint64_t left_bits = 0;
        uint64_t right_bits = 0;
        std::memcpy(&left_bits, context_.vector[left] + offset, lane_size);
        std::memcpy(&right_bits, context_.vector[right] + offset, lane_size);
        if (ClassifyFpNaNBits(left_bits,
                              static_cast<unsigned>(lane_size * 8)) != 0 ||
            ClassifyFpNaNBits(right_bits,
                              static_cast<unsigned>(lane_size * 8)) != 0) {
          raised |= kFpInvalid;
        }
        match = a > b;
      }
      if (comparison) {
        comparison_results[result_count] =
            match ? WidthMask(lane_size * 8) : 0;
      } else {
        results[result_count] = result;
      }
      ++result_count;
    }
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      *handled = true;
      return Fault(A64FaultKind::kFpe, current_pc, "vector FP arithmetic",
                   error);
    }
    size_t result_index = 0;
    for (size_t offset = 0; offset < vector_size; offset += lane_size) {
      if (vector_fp_maxmin || vector_fp_cmpeq || vector_fp_cmpge ||
          vector_fp_cmpgt ||
          vector_fp_cmpeq_half || vector_fp_cmpge_half ||
          vector_fp_cmpgt_half) {
        const uint64_t bits = comparison_results[result_index];
        std::memcpy(context_.vector[destination] + offset, &bits, lane_size);
      } else {
        WriteVectorFp(context_, destination, offset, scalar_type,
                      results[result_index]);
      }
      ++result_index;
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  const uint32_t vector_fp_unary = instruction & 0x3FFFFC00u;
  const bool vector_fp_abs = vector_fp_unary == 0x0EA0F800u ||
                             vector_fp_unary == 0x0EE0F800u;
  const bool vector_fp_neg = vector_fp_unary == 0x2EA0F800u ||
                             vector_fp_unary == 0x2EE0F800u;
  const bool vector_fp_sqrt = vector_fp_unary == 0x2EA1F800u ||
                              vector_fp_unary == 0x2EE1F800u;
  const bool vector_fp_round_nearest =
      vector_fp_unary == 0x0E218800u || vector_fp_unary == 0x0E618800u;
  const bool vector_fp_round_plus =
      vector_fp_unary == 0x0EA18800u || vector_fp_unary == 0x0EE18800u;
  const bool vector_fp_round_minus =
      vector_fp_unary == 0x0E219800u || vector_fp_unary == 0x0E619800u;
  const bool vector_fp_round_zero =
      vector_fp_unary == 0x0EA19800u || vector_fp_unary == 0x0EE19800u;
  const bool vector_fp_round_away =
      vector_fp_unary == 0x2E218800u || vector_fp_unary == 0x2E618800u;
  const bool vector_fp_round_current =
      vector_fp_unary == 0x2E219800u || vector_fp_unary == 0x2E619800u ||
      vector_fp_unary == 0x2EA19800u || vector_fp_unary == 0x2EE19800u;
  const bool vector_fp_half_abs = vector_fp_unary == 0x0EF8F800u;
  const bool vector_fp_half_neg = vector_fp_unary == 0x2EF8F800u;
  const bool vector_fp_half_sqrt = vector_fp_unary == 0x2EF9F800u;
  const bool vector_fp_half_round_nearest =
      vector_fp_unary == 0x0E798800u;
  const bool vector_fp_half_round_plus = vector_fp_unary == 0x0EF98800u;
  const bool vector_fp_half_round_minus = vector_fp_unary == 0x0E799800u;
  const bool vector_fp_half_round_zero = vector_fp_unary == 0x0EF99800u;
  const bool vector_fp_half_round_away = vector_fp_unary == 0x2E798800u;
  const bool vector_fp_half_round_current =
      vector_fp_unary == 0x2E799800u || vector_fp_unary == 0x2EF99800u;
  if (vector_fp_abs || vector_fp_neg || vector_fp_sqrt ||
      vector_fp_round_nearest || vector_fp_round_plus ||
      vector_fp_round_minus || vector_fp_round_zero ||
      vector_fp_round_away || vector_fp_round_current ||
      vector_fp_half_abs || vector_fp_half_neg || vector_fp_half_sqrt ||
      vector_fp_half_round_nearest || vector_fp_half_round_plus ||
      vector_fp_half_round_minus || vector_fp_half_round_zero ||
      vector_fp_half_round_away || vector_fp_half_round_current) {
    const bool half_precision =
        vector_fp_half_abs || vector_fp_half_neg || vector_fp_half_sqrt ||
        vector_fp_half_round_nearest || vector_fp_half_round_plus ||
        vector_fp_half_round_minus || vector_fp_half_round_zero ||
        vector_fp_half_round_away || vector_fp_half_round_current;
    const unsigned scalar_type =
        half_precision ? 2u : static_cast<unsigned>((instruction >> 22) & 1u);
    const size_t lane_size =
        scalar_type == 1 ? 8u : scalar_type == 2 ? 2u : 4u;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (lane_size > vector_size) {
      if (error != nullptr) *error = "nativevm: invalid vector FP shape";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector FP unary", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint32_t raised = 0;
    std::array<long double, 16> results{};
    size_t lane = 0;
    for (size_t offset = 0; offset < vector_size; offset += lane_size) {
      const long double value =
          ReadVectorFp(context_, source, offset, scalar_type);
      long double result = value;
      if (vector_fp_neg || vector_fp_half_neg) {
        result = -value;
      } else if (vector_fp_abs || vector_fp_half_abs) {
        result = std::fabs(value);
      } else if (vector_fp_sqrt || vector_fp_half_sqrt) {
        if (value < 0) raised |= kFpInvalid;
        result = std::sqrt(value);
        if (std::isfinite(value) && std::isfinite(result) &&
            result * result != value) {
          raised |= kFpInexact;
        }
      } else if (vector_fp_round_plus || vector_fp_half_round_plus) {
        result = std::ceil(value);
      } else if (vector_fp_round_minus || vector_fp_half_round_minus) {
        result = std::floor(value);
      } else if (vector_fp_round_zero || vector_fp_half_round_zero) {
        result = std::trunc(value);
      } else if (vector_fp_round_away || vector_fp_half_round_away) {
        result = value >= 0 ? std::floor(value + 0.5L)
                            : std::ceil(value - 0.5L);
      } else {
        const uint32_t fpcr =
            (vector_fp_round_nearest || vector_fp_half_round_nearest)
                ? (context_.fpcr & ~uint32_t{0x00C00000u})
                : context_.fpcr;
        result = RoundFloating(static_cast<double>(value), fpcr);
      }
      if ((vector_fp_round_nearest || vector_fp_round_plus ||
           vector_fp_round_minus || vector_fp_round_zero ||
           vector_fp_round_away || vector_fp_round_current ||
           vector_fp_half_round_nearest || vector_fp_half_round_plus ||
           vector_fp_half_round_minus || vector_fp_half_round_zero ||
           vector_fp_half_round_away ||
           vector_fp_half_round_current) &&
          std::isfinite(value) && result != value) {
        raised |= kFpInexact;
      }
      results[lane++] = result;
    }
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      *handled = true; return Fault(A64FaultKind::kFpe, current_pc, "vector FP unary", error);
    }
    for (size_t index = 0; index < lane; ++index) {
      WriteVectorFp(context_, destination, index * lane_size, scalar_type,
                    results[index]);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  // Scalar SCVTF/UCVTF（标量形式，整数源在 SIMD&FP 寄存器低 32/64 位）：
  // bits[29]=U，bits[22]=size(0=Sd/32 位，1=Dd/64 位)，bits[28]=1 标量位。
  // 此前只覆盖 GPR 源（0x1E220000）与向量形式（0x0E21D800/0x0E61D800），
  // 标量形式 0x5E21D800/0x5E61D800 会落到未处理指令，导致 guest 线程异常。
  const uint32_t scalar_to_fp_class = instruction & 0xFFBFFC00u;
  if (scalar_to_fp_class == 0x5E21D800u ||
      scalar_to_fp_class == 0x7E21D800u) {
    const bool unsigned_value = scalar_to_fp_class == 0x7E21D800u;
    const unsigned scalar_type = (instruction >> 22) & 0x1u;
    const size_t lane_size = scalar_type == 1 ? 8u : 4u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint64_t integer = 0;
    std::memcpy(&integer, context_.vector[source], lane_size);
    const long double value =
        unsigned_value
            ? (scalar_type == 1 ? static_cast<long double>(integer)
                                : static_cast<long double>(
                                      static_cast<uint32_t>(integer)))
            : static_cast<long double>(
                  scalar_type == 1 ? static_cast<int64_t>(integer)
                                   : static_cast<int32_t>(
                                         static_cast<uint32_t>(integer)));
    std::memset(context_.vector[destination], 0, 16);
    WriteVectorFp(context_, destination, 0, scalar_type, value);
    context_.pc += 4;
    *handled = true;
    return true;
  }
  const bool vector_signed_to_fp =
      vector_fp_unary == 0x0E21D800u || vector_fp_unary == 0x0E61D800u;
  const bool vector_unsigned_to_fp =
      vector_fp_unary == 0x2E21D800u || vector_fp_unary == 0x2E61D800u;
  bool vector_fp_to_signed = false;
  bool vector_fp_to_unsigned = false;
  unsigned vector_fp_rounding = 0;
  if (vector_fp_unary == 0x0E21A800u || vector_fp_unary == 0x0E61A800u) {
    vector_fp_to_signed = true;
  } else if (vector_fp_unary == 0x2E21A800u ||
             vector_fp_unary == 0x2E61A800u) {
    vector_fp_to_unsigned = true;
  } else if (vector_fp_unary == 0x0E21B800u ||
             vector_fp_unary == 0x0E61B800u) {
    vector_fp_to_signed = true;
    vector_fp_rounding = 2;
  } else if (vector_fp_unary == 0x2E21B800u ||
             vector_fp_unary == 0x2E61B800u) {
    vector_fp_to_unsigned = true;
    vector_fp_rounding = 2;
  } else if (vector_fp_unary == 0x0EA1A800u ||
             vector_fp_unary == 0x0EE1A800u) {
    vector_fp_to_signed = true;
    vector_fp_rounding = 1;
  } else if (vector_fp_unary == 0x2EA1A800u ||
             vector_fp_unary == 0x2EE1A800u) {
    vector_fp_to_unsigned = true;
    vector_fp_rounding = 1;
  } else if (vector_fp_unary == 0x0EA1B800u ||
             vector_fp_unary == 0x0EE1B800u) {
    vector_fp_to_signed = true;
    vector_fp_rounding = 3;
  } else if (vector_fp_unary == 0x2EA1B800u ||
             vector_fp_unary == 0x2EE1B800u) {
    vector_fp_to_unsigned = true;
    vector_fp_rounding = 3;
  }
  if (vector_signed_to_fp || vector_unsigned_to_fp || vector_fp_to_signed ||
      vector_fp_to_unsigned) {
    const unsigned scalar_type = (instruction >> 22) & 0x1u;
    const size_t lane_size = scalar_type == 1 ? 8u : 4u;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (lane_size > vector_size) {
      if (error != nullptr) *error = "nativevm: invalid vector FP conversion";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector FP conversion",
                   error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t output[16] = {};
    uint32_t raised = 0;
    for (size_t offset = 0; offset < vector_size; offset += lane_size) {
      if (vector_signed_to_fp || vector_unsigned_to_fp) {
        uint64_t integer = 0;
        std::memcpy(&integer, context_.vector[source] + offset, lane_size);
        const long double value =
            vector_unsigned_to_fp
                ? static_cast<long double>(integer)
                : static_cast<long double>(
                      scalar_type == 1
                          ? static_cast<int64_t>(integer)
                          : static_cast<int32_t>(integer));
        WriteVectorFp(context_, destination, offset, scalar_type, value);
      } else {
        const long double value =
            ReadVectorFp(context_, source, offset, scalar_type);
        const uint64_t integer = ConvertFpToInteger(
            value, scalar_type == 1, vector_fp_to_unsigned,
            vector_fp_rounding, &raised);
        std::memcpy(output + offset, &integer, lane_size);
      }
    }
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      *handled = true; return Fault(A64FaultKind::kFpe, current_pc, "vector FP conversion",
                   error);
    }
    if (vector_fp_to_signed || vector_fp_to_unsigned) {
      std::memcpy(context_.vector[destination], output, vector_size);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  const uint32_t vector_fp_widen_narrow = instruction & 0xBF3FFC00u;
  const bool vector_fp_narrow = vector_fp_widen_narrow == 0x0E216800u;
  const bool vector_fp_narrow_round_odd =
      vector_fp_widen_narrow == 0x2E616800u;
  const bool vector_fp_widen = vector_fp_widen_narrow == 0x0E217800u;
  if (vector_fp_narrow || vector_fp_narrow_round_odd || vector_fp_widen) {
    // bits[22]（sz）决定元素宽度对：0 = 16↔32（4H↔4S），1 = 32↔64（2S↔2D）；
    // bits[30]（Q）选择 FCVT{L,N}2 取源/写目标的上半区。先前把 sz 掩掉，
    // 导致 FCVTL Vd.2D, Vn.2S 被当作 4H→4S 执行。
    const bool half_pair = (instruction & 0x00400000u) == 0;
    const size_t narrow_size = half_pair ? 2u : 4u;
    const size_t wide_size = half_pair ? 4u : 8u;
    const unsigned narrow_type = half_pair ? 2u : 0u;
    const unsigned wide_type = half_pair ? 0u : 1u;
    const bool upper_half = (instruction & 0x40000000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t src_bytes[16];
    uint8_t out_bytes[16];
    std::memcpy(src_bytes, context_.vector[source], 16);
    std::memcpy(out_bytes, context_.vector[destination], 16);
    auto read_lane = [](const uint8_t* base, size_t offset,
                        unsigned type) -> long double {
      if (type == 1u) {
        double d = 0;
        std::memcpy(&d, base + offset, sizeof(d));
        return d;
      }
      if (type == 2u) {
        uint16_t h = 0;
        std::memcpy(&h, base + offset, sizeof(h));
        return HalfToFloat(h);
      }
      float f = 0;
      std::memcpy(&f, base + offset, sizeof(f));
      return f;
    };
    auto write_lane = [](uint8_t* base, size_t offset, unsigned type,
                         long double value) {
      if (type == 1u) {
        const double d = static_cast<double>(value);
        std::memcpy(base + offset, &d, sizeof(d));
      } else if (type == 2u) {
        const uint16_t h = FloatToHalf(static_cast<float>(value));
        std::memcpy(base + offset, &h, sizeof(h));
      } else {
        const float f = static_cast<float>(value);
        std::memcpy(base + offset, &f, sizeof(f));
      }
    };
    if (vector_fp_widen) {
      const size_t source_offset = upper_half ? 8u : 0;
      const size_t lane_count = half_pair ? 4u : 2u;
      for (size_t lane = 0; lane < lane_count; ++lane) {
        const long double value =
            read_lane(src_bytes, source_offset + lane * narrow_size,
                      narrow_type);
        write_lane(out_bytes, lane * wide_size, wide_type, value);
      }
    } else {
      const size_t destination_offset = upper_half ? 8u : 0;
      const size_t lane_count = half_pair ? 4u : 2u;
      if (!upper_half) {
        std::memset(out_bytes + 8, 0, 8);
      }
      for (size_t lane = 0; lane < lane_count; ++lane) {
        const long double value =
            read_lane(src_bytes, lane * wide_size, wide_type);
        long double result = value;
        if (vector_fp_narrow_round_odd) {
          result = RoundToOddFloat(static_cast<double>(value));
        }
        write_lane(out_bytes, destination_offset + lane * narrow_size,
                   narrow_type, result);
      }
    }
    std::memcpy(context_.vector[destination], out_bytes, 16);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xBFFFFC00u) == 0x0E020000u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int table = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int indices = static_cast<int>((instruction >> 16) & 0x1Fu);
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    uint8_t output[16] = {};
    for (size_t index = 0; index < vector_size; ++index) {
      const uint8_t selector = context_.vector[indices][index];
      output[index] =
          selector < vector_size ? context_.vector[table][selector] : 0;
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    *handled = true; return true;
  }
  const uint32_t vector_permute = instruction & 0xBFE0FC00u;
  if (vector_permute == 0x0E001800u || vector_permute == 0x0E003800u ||
      vector_permute == 0x0E002800u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const size_t lanes = vector_size / element_size;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t lane = 0; lane < lanes; ++lane) {
      size_t source_lane = lane;
      bool second = false;
      if (vector_permute == 0x0E001800u) {
        const size_t half = lanes / 2;
        second = lane >= half;
        source_lane = (lane % half) * 2;
      } else if (vector_permute == 0x0E003800u) {
        second = (lane & 1u) != 0;
        source_lane = (lane - (second ? 1 : 0)) / 2;
      } else {
        second = (lane & 1u) != 0;
        source_lane = lane - (second ? 1 : 0);
      }
      const int source = second ? right : left;
      std::memcpy(output + lane * element_size,
                  context_.vector[source] + source_lane * element_size,
                  element_size);
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xBFF8FC00u) == 0x2E004000u) {
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const unsigned byte_offset = (instruction >> 11) & 0xFu;
    if (byte_offset >= vector_size) {
      if (error != nullptr) *error = "nativevm: invalid SIMD EXT offset";
      *handled = true; return false;
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t index = 0; index < vector_size; ++index) {
      const size_t source_index = index + byte_offset;
      output[index] = source_index < vector_size
                          ? context_.vector[left][source_index]
                          : context_.vector[right][source_index - vector_size];
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xBFFFFC00u) == 0x0E205800u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const size_t lanes = (instruction & 0x40000000u) != 0 ? 16 : 8;
    for (size_t lane = 0; lane < lanes; ++lane) {
      uint8_t value = context_.vector[source][lane];
      uint8_t count = 0;
      while (value != 0) {
        count += value & 1u;
        value >>= 1;
      }
      context_.vector[destination][lane] = count;
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  return true;
}

} // namespace nestvm::nativevm
