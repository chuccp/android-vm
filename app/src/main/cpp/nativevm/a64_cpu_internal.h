#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

#include "nativevm/a64_cpu.h"

namespace nestvm::nativevm::a64_internal {

constexpr int kRegSp = 31;

struct ScalarMemoryOperation {
  bool load;
  bool prefetch;
  bool sign_extend;
  bool destination_64;
};

inline ScalarMemoryOperation DecodeScalarMemoryOperation(unsigned size,
                                                         unsigned opc) {
  const bool store = opc == 0;
  const bool prefetch = opc == 3 && size >= 2;
  return {
      .load = !store && !prefetch,
      .prefetch = prefetch,
      .sign_extend = opc >= 2,
      .destination_64 = opc == 2 || (opc == 1 && size == 3),
  };
}

inline uint64_t SignExtend(uint64_t value, unsigned bits) {
  if (bits >= 64) return value;
  const uint64_t sign = 1ULL << (bits - 1);
  const uint64_t mask = (1ULL << bits) - 1;
  value &= mask;
  return (value ^ sign) - sign;
}

inline uint64_t WidthMask(unsigned bits) {
  return bits >= 64 ? std::numeric_limits<uint64_t>::max()
                    : ((1ULL << bits) - 1);
}

inline uint64_t ExtendRegisterOffset(uint64_t value, unsigned option, unsigned shift) {
  uint64_t extended = 0;
  switch (option) {
  case 0: // UXTB
    extended = value & 0xFFu;
    break;
  case 1: // UXTH
    extended = value & 0xFFFFu;
    break;
  case 2: // UXTW
    extended = value & 0xFFFFFFFFu;
    break;
  case 3: // LSL, also encoded as UXTX
    extended = value;
    break;
  case 4: // SXTB
    extended =
        static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(value)));
    break;
  case 5: // SXTH
    extended = static_cast<uint64_t>(
        static_cast<int64_t>(static_cast<int16_t>(value)));
    break;
  case 6: // SXTW
    extended = static_cast<uint64_t>(
        static_cast<int64_t>(static_cast<int32_t>(value)));
    break;
  case 7: // SXTX
    extended = value;
    break;
  }
  return extended << shift;
}

inline uint64_t RotateRightWidth(uint64_t value, unsigned rotation, unsigned bits) {
  const uint64_t mask = WidthMask(bits);
  value &= mask;
  rotation &= bits - 1;
  if (rotation == 0) return value;
  return ((value >> rotation) | (value << (bits - rotation))) & mask;
}

inline unsigned LeadingZeroCount(uint64_t value, unsigned bits) {
  if (bits == 32) value &= 0xFFFFFFFFu;
  unsigned count = 0;
  for (unsigned bit = bits; bit != 0; --bit) {
    if ((value & (uint64_t{1} << (bit - 1))) != 0) break;
    ++count;
  }
  return count;
}

inline bool DecodeLogicalImmediate(uint32_t n, uint32_t immr, uint32_t imms,
                            unsigned bits, uint64_t* out) {
  if (out == nullptr) return false;
  const uint32_t encoded = (n << 6) | ((~imms) & 0x3Fu);
  int length = 0;
  for (int bit = 6; bit >= 0; --bit) {
    if ((encoded & (1u << bit)) != 0) {
      length = bit;
      break;
    }
  }
  if (length < 1 || length > 6) return false;
  const unsigned element_bits = 1u << length;
  const uint32_t level_mask = element_bits - 1u;
  const uint32_t s = imms & level_mask;
  const uint32_t r = immr & level_mask;
  if (element_bits > bits || s == level_mask) return false;
  uint64_t element = s + 1 >= 64 ? std::numeric_limits<uint64_t>::max()
                                 : (1ULL << (s + 1)) - 1;
  element = RotateRightWidth(element, r, element_bits);
  uint64_t result = 0;
  for (unsigned offset = 0; offset < bits; offset += element_bits) {
    result |= element << offset;
  }
  *out = result & WidthMask(bits);
  return true;
}

inline bool Is64(uint32_t instruction) {
  return (instruction & 0x80000000u) != 0;
}

inline uint64_t ExpandFpImmediate(uint32_t imm8, bool double_precision) {
  const uint64_t sign = (imm8 >> 7) & 1u;
  const uint64_t exponent_high = (~(imm8 >> 6)) & 1u;
  const uint64_t repeated = (imm8 >> 6) & 1u;
  const uint64_t exponent_mid = (imm8 >> 4) & 0x3u;
  const uint64_t fraction = static_cast<uint64_t>(imm8 & 0xFu) << 48;
  if (double_precision) {
    const uint64_t exponent =
        (exponent_high << 10) | (repeated ? 0xFFull << 2 : 0) | exponent_mid;
    return (sign << 63) | (exponent << 52) | fraction;
  }
  const uint64_t exponent =
      (exponent_high << 7) | (repeated ? 0x1Full << 2 : 0) | exponent_mid;
  return ((sign << 31) | (exponent << 23) | (fraction >> 29)) & 0xFFFFFFFFu;
}

inline double ReadScalarDouble(const A64ThreadContext& context, int reg) {
  double value = 0;
  std::memcpy(&value, context.vector[reg], sizeof(value));
  return value;
}

inline float ReadScalarFloat(const A64ThreadContext& context, int reg) {
  float value = 0;
  std::memcpy(&value, context.vector[reg], sizeof(value));
  return value;
}

inline void WriteScalarDouble(A64ThreadContext& context, int reg, double value) {
  std::memcpy(context.vector[reg], &value, sizeof(value));
}

inline void WriteScalarFloat(A64ThreadContext& context, int reg, float value) {
  std::memcpy(context.vector[reg], &value, sizeof(value));
}

constexpr uint32_t kFpInvalid = 1u << 0;
constexpr uint32_t kFpDivideByZero = 1u << 1;
constexpr uint32_t kFpOverflow = 1u << 2;
constexpr uint32_t kFpUnderflow = 1u << 3;
constexpr uint32_t kFpInexact = 1u << 4;
constexpr uint32_t kFpCumulativeMask = 0x1Fu;

inline void SetFpFlags(A64ThreadContext& context, uint32_t flags) {
  context.fpsr |= flags & kFpCumulativeMask;
}

inline bool FpExceptionTrapped(const A64ThreadContext& context, uint32_t flags) {
  const uint32_t raised = flags & kFpCumulativeMask;
  const uint32_t enabled = (context.fpcr >> 8) & kFpCumulativeMask;
  return (raised & enabled) != 0;
}

enum class FpClassificationPrecision : uint8_t {
  kSingle = 0,
  kDouble = 1,
  kHalf = 2,
};

inline float HalfToFloat(uint16_t half);
inline uint16_t FloatToHalf(float value);

inline long double RoundFpClassificationResult(
    long double result, FpClassificationPrecision precision) {
  if (precision == FpClassificationPrecision::kHalf) {
    return HalfToFloat(FloatToHalf(static_cast<float>(result)));
  }
  if (precision == FpClassificationPrecision::kSingle) {
    return static_cast<float>(result);
  }
  return static_cast<double>(result);
}

inline long double FpMinimumNormal(FpClassificationPrecision precision) {
  if (precision == FpClassificationPrecision::kHalf) {
    return 0x1p-14L;
  }
  if (precision == FpClassificationPrecision::kSingle) {
    return static_cast<long double>(std::numeric_limits<float>::min());
  }
  return static_cast<long double>(std::numeric_limits<double>::min());
}

inline uint32_t ClassifyFpArithmetic(long double left, long double right,
                              long double result, unsigned operation,
                              FpClassificationPrecision precision) {
  uint32_t flags = 0;
  bool invalid = false;
  bool divide_by_zero = false;
  long double exact = 0;
  if (operation == 0) {
    invalid = (std::isinf(left) && right == 0) ||
              (std::isinf(right) && left == 0);
    exact = left * right;
  } else if (operation == 1) {
    invalid = (left == 0 && right == 0) ||
              (std::isinf(left) && std::isinf(right));
    divide_by_zero = !invalid && right == 0 && left != 0;
    exact = left / right;
  } else if (operation == 2) {
    invalid = std::isinf(left) && std::isinf(right) &&
              std::signbit(left) != std::signbit(right);
    exact = left + right;
  } else if (operation == 3) {
    invalid = std::isinf(left) && std::isinf(right) &&
              std::signbit(left) == std::signbit(right);
    exact = left - right;
  }
  const long double rounded_result =
      RoundFpClassificationResult(result, precision);
  if (invalid) flags |= kFpInvalid;
  if (divide_by_zero) flags |= kFpDivideByZero;
  if (std::isfinite(left) && std::isfinite(right) &&
      std::isinf(rounded_result)) {
    flags |= kFpOverflow | kFpInexact;
  }
  if (std::isfinite(exact) && std::isfinite(rounded_result)) {
    if (exact != rounded_result) flags |= kFpInexact;
    if (operation == 1 && right != 0 &&
        std::fma(rounded_result, right, -left) != 0) {
      flags |= kFpInexact;
    }
    const long double minimum_normal = FpMinimumNormal(precision);
    if (exact != 0 &&
        (std::fabs(exact) < minimum_normal ||
         std::fabs(rounded_result) < minimum_normal)) {
      flags |= kFpUnderflow | kFpInexact;
    }
  }
  return flags;
}

inline uint32_t ClassifyFpFma(long double left, long double right,
                              long double addend, long double result,
                              FpClassificationPrecision precision) {
  uint32_t flags = 0;
  const long double product = left * right;
  const bool invalid =
      (std::isinf(left) && right == 0) ||
      (std::isinf(right) && left == 0) ||
      (std::isinf(product) && std::isinf(addend) &&
       std::signbit(product) != std::signbit(addend));
  if (invalid) flags |= kFpInvalid;

  const long double rounded_result =
      RoundFpClassificationResult(result, precision);
  if (std::isfinite(left) && std::isfinite(right) && std::isfinite(addend) &&
      std::isinf(rounded_result)) {
    flags |= kFpOverflow | kFpInexact;
  }

  const long double exact = std::fma(left, right, addend);
  if (std::isfinite(exact) && std::isfinite(rounded_result)) {
    if (exact != rounded_result) flags |= kFpInexact;
    if (precision == FpClassificationPrecision::kDouble &&
        std::isfinite(left) && std::isfinite(right) &&
        std::isfinite(addend)) {
      const double double_left = static_cast<double>(left);
      const double double_right = static_cast<double>(right);
      const double double_addend = static_cast<double>(addend);
      const double product = double_left * double_right;
      const double product_error =
          std::fma(double_left, double_right, -product);
      const double sum = product + double_addend;
      const double virtual_addend = sum - product;
      const double sum_error =
          (product - (sum - virtual_addend)) +
          (double_addend - virtual_addend);
      if (product_error + sum_error != 0) flags |= kFpInexact;
    }
    const long double minimum_normal = FpMinimumNormal(precision);
    if (exact != 0 &&
        (std::fabs(exact) < minimum_normal ||
         std::fabs(rounded_result) < minimum_normal)) {
      flags |= kFpUnderflow | kFpInexact;
    }
  }
  return flags;
}

inline unsigned ClassifyFpNaNBits(uint64_t bits, unsigned width) {
  const unsigned exponent_bits = width == 16 ? 5u : width == 32 ? 8u : 11u;
  const unsigned fraction_bits = width - exponent_bits - 1;
  const uint64_t exponent_mask =
      ((uint64_t{1} << exponent_bits) - 1) << fraction_bits;
  const uint64_t fraction_mask = (uint64_t{1} << fraction_bits) - 1;
  if ((bits & exponent_mask) != exponent_mask ||
      (bits & fraction_mask) == 0) {
    return 0;
  }
  const uint64_t quiet_bit = uint64_t{1} << (fraction_bits - 1);
  return (bits & quiet_bit) == 0 ? 1u : 2u;
}

inline uint64_t QuietFpNaNBits(uint64_t bits, unsigned width) {
  const unsigned exponent_bits = width == 16 ? 5u : width == 32 ? 8u : 11u;
  const unsigned fraction_bits = width - exponent_bits - 1;
  return bits | (uint64_t{1} << (fraction_bits - 1));
}

inline uint64_t FpMaxMinBits(uint64_t left_bits, uint64_t right_bits,
                             unsigned width, bool minimum, bool number_only,
                             bool* invalid) {
  const unsigned left_nan = ClassifyFpNaNBits(left_bits, width);
  const unsigned right_nan = ClassifyFpNaNBits(right_bits, width);
  const bool signaling = left_nan == 1 || right_nan == 1;
  if (invalid != nullptr) *invalid = signaling;
  if (signaling) {
    const uint64_t selected = left_nan == 1 ? left_bits : right_bits;
    return QuietFpNaNBits(selected, width);
  }
  if (left_nan != 0 || right_nan != 0) {
    if (!number_only) {
      return QuietFpNaNBits(left_nan != 0 ? left_bits : right_bits, width);
    }
    if (left_nan != 0 && right_nan != 0) {
      return QuietFpNaNBits(left_bits, width);
    }
    return left_nan != 0 ? right_bits : left_bits;
  }

  long double left = 0;
  long double right = 0;
  if (width == 16) {
    left = HalfToFloat(static_cast<uint16_t>(left_bits));
    right = HalfToFloat(static_cast<uint16_t>(right_bits));
  } else if (width == 32) {
    float left_float = 0;
    float right_float = 0;
    const uint32_t left32 = static_cast<uint32_t>(left_bits);
    const uint32_t right32 = static_cast<uint32_t>(right_bits);
    std::memcpy(&left_float, &left32, sizeof(left_float));
    std::memcpy(&right_float, &right32, sizeof(right_float));
    left = left_float;
    right = right_float;
  } else {
    double left_double = 0;
    double right_double = 0;
    std::memcpy(&left_double, &left_bits, sizeof(left_double));
    std::memcpy(&right_double, &right_bits, sizeof(right_double));
    left = left_double;
    right = right_double;
  }

  if (left == right) {
    if (left == 0) {
      const bool left_negative = (left_bits >> (width - 1)) != 0;
      const bool right_negative = (right_bits >> (width - 1)) != 0;
      if (left_negative != right_negative) {
        const bool choose_negative = minimum || left_negative;
        return choose_negative ? (left_negative ? left_bits : right_bits)
                               : (left_negative ? right_bits : left_bits);
      }
    }
    return left_bits;
  }
  return (left < right) == minimum ? left_bits : right_bits;
}

inline float RoundToOddFloat(double value) {
  if (!std::isfinite(value) || value == 0.0) {
    return static_cast<float>(value);
  }
  const bool negative = std::signbit(value);
  const double magnitude = std::fabs(value);
  float result = 0;
  const double minimum_normal = std::ldexp(1.0, -126);
  if (magnitude < minimum_normal) {
    const long double scaled =
        static_cast<long double>(magnitude) * std::ldexp(1.0L, 149);
    uint64_t significand = static_cast<uint64_t>(scaled);
    if (scaled != static_cast<long double>(significand)) significand |= 1u;
    result = static_cast<float>(std::ldexp(
        static_cast<long double>(significand), -149));
  } else {
    int exponent = 0;
    const double fraction = std::frexp(magnitude, &exponent);
    const long double scaled =
        std::ldexp(static_cast<long double>(fraction), 24);
    uint64_t significand = static_cast<uint64_t>(scaled);
    if (scaled != static_cast<long double>(significand)) significand |= 1u;
    result = static_cast<float>(
        std::ldexp(static_cast<long double>(significand), exponent - 24));
  }
  return negative ? -result : result;
}

inline double RoundFloating(double value, uint32_t fpcr) {
  if (!std::isfinite(value) || value == 0.0) return value;
  const unsigned mode = (fpcr >> 22) & 0x3u;
  if (mode == 1) return std::ceil(value);
  if (mode == 2) return std::floor(value);
  if (mode == 3) return std::trunc(value);
  const double lower = std::floor(value);
  const double fraction = value - lower;
  if (fraction < 0.5) return lower;
  if (fraction > 0.5) return lower + 1.0;
  const double candidate = std::fmod(std::fabs(lower), 2.0) == 0.0
                               ? lower
                               : lower + 1.0;
  return std::signbit(value) && candidate == 0.0 ? -0.0 : candidate;
}

inline uint64_t ConvertFpToInteger(long double value, bool width64,
                            bool unsigned_result, unsigned rounding_mode,
                            uint32_t* raised_flags) {
  const uint32_t fake_fpcr = rounding_mode << 22;
  const long double rounded = RoundFloating(static_cast<double>(value),
                                            fake_fpcr);
  if (std::isnan(rounded)) {
    if (raised_flags != nullptr) *raised_flags |= kFpInvalid;
    return 0;
  }
  if (width64) {
    const long double minimum =
        unsigned_result ? 0.0L
                        : -9223372036854775808.0L;
    const long double maximum_exclusive =
        unsigned_result ? 18446744073709551616.0L
                        : 9223372036854775808.0L;
    if (rounded < minimum && !unsigned_result) {
      if (raised_flags != nullptr) {
        *raised_flags |= kFpOverflow | kFpInexact;
      }
      return static_cast<uint64_t>(static_cast<int64_t>(INT64_MIN));
    }
    if (rounded >= maximum_exclusive) {
      if (raised_flags != nullptr) {
        *raised_flags |= kFpOverflow | kFpInexact;
      }
      return unsigned_result ? UINT64_MAX
                             : static_cast<uint64_t>(INT64_MAX);
    }
    if (rounded < minimum) {
      if (raised_flags != nullptr) {
        *raised_flags |= kFpOverflow | kFpInexact;
      }
      return 0;
    }
    if (unsigned_result) return static_cast<uint64_t>(rounded);
    return static_cast<uint64_t>(static_cast<int64_t>(rounded));
  }
  const long double minimum = unsigned_result ? 0.0L : -2147483648.0L;
  const long double maximum_exclusive =
      unsigned_result ? 4294967296.0L : 2147483648.0L;
  if (rounded < minimum && !unsigned_result) {
    if (raised_flags != nullptr) {
      *raised_flags |= kFpOverflow | kFpInexact;
    }
    return static_cast<uint32_t>(INT32_MIN);
  }
  if (rounded >= maximum_exclusive) {
    if (raised_flags != nullptr) {
      *raised_flags |= kFpOverflow | kFpInexact;
    }
    return unsigned_result ? UINT32_MAX : INT32_MAX;
  }
  if (rounded < minimum) {
    if (raised_flags != nullptr) {
      *raised_flags |= kFpOverflow | kFpInexact;
    }
    return 0;
  }
  return unsigned_result ? static_cast<uint32_t>(rounded)
                         : static_cast<uint32_t>(static_cast<int32_t>(rounded));
}

inline float HalfToFloat(uint16_t half) {
  const uint32_t sign = static_cast<uint32_t>(half & 0x8000u) << 16;
  const uint32_t exponent = (half >> 10) & 0x1Fu;
  const uint32_t fraction = half & 0x3FFu;
  uint32_t bits = 0;
  if (exponent == 0) {
    if (fraction == 0) {
      bits = sign;
    } else {
      unsigned shift = 0;
      uint32_t value = fraction;
      while ((value & 0x400u) == 0) {
        value <<= 1;
        ++shift;
      }
      value &= 0x3FFu;
      bits = sign | ((127u - 14u - shift) << 23) | (value << 13);
    }
  } else if (exponent == 0x1Fu) {
    bits = sign | 0x7F800000u | (fraction << 13);
  } else {
    bits = sign | ((exponent + (127u - 15u)) << 23) | (fraction << 13);
  }
  float result = 0;
  std::memcpy(&result, &bits, sizeof(result));
  return result;
}

inline uint16_t FloatToHalf(float value);

inline long double ReadFpValue(const A64ThreadContext& context, int reg,
                               unsigned type) {
  if (type == 1) return ReadScalarDouble(context, reg);
  if (type == 3) {
    uint16_t half = 0;
    std::memcpy(&half, context.vector[reg], sizeof(half));
    return HalfToFloat(half);
  }
  return ReadScalarFloat(context, reg);
}

inline void WriteFpValue(A64ThreadContext& context, int reg, unsigned type,
                  long double value) {
  if (type == 1) {
    WriteScalarDouble(context, reg, static_cast<double>(value));
  } else if (type == 3) {
    const uint16_t half = FloatToHalf(static_cast<float>(value));
    std::memcpy(context.vector[reg], &half, sizeof(half));
  } else {
    WriteScalarFloat(context, reg, static_cast<float>(value));
  }
}

inline uint16_t FloatToHalf(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  const uint16_t sign = static_cast<uint16_t>((bits >> 16) & 0x8000u);
  const uint32_t exponent = (bits >> 23) & 0xFFu;
  const uint32_t fraction = bits & 0x7FFFFFu;
  if (exponent == 0xFFu) {
    return static_cast<uint16_t>(
        sign | 0x7C00u | (fraction == 0 ? 0 : 0x200u) |
        static_cast<uint16_t>(fraction >> 13));
  }
  const int32_t half_exponent = static_cast<int32_t>(exponent) - 127 + 15;
  if (half_exponent >= 0x1F) {
    return static_cast<uint16_t>(sign | 0x7C00u);
  }
  if (half_exponent <= 0) {
    if (half_exponent < -10) return sign;
    const uint32_t mantissa = fraction | 0x800000u;
    const unsigned shift = static_cast<unsigned>(14 - half_exponent);
    uint32_t rounded = mantissa >> shift;
    const uint32_t remainder = mantissa & ((1u << shift) - 1u);
    const uint32_t halfway = 1u << (shift - 1u);
    if (remainder > halfway || (remainder == halfway && (rounded & 1u) != 0)) {
      ++rounded;
    }
    return static_cast<uint16_t>(sign | rounded);
  }
  uint32_t rounded_fraction = fraction >> 13;
  const uint32_t remainder = fraction & 0x1FFFu;
  if (remainder > 0x1000u ||
      (remainder == 0x1000u && (rounded_fraction & 1u) != 0)) {
    ++rounded_fraction;
    if (rounded_fraction == 0x400u) {
      rounded_fraction = 0;
      if (half_exponent + 1 >= 0x1F) return sign | 0x7C00u;
      return static_cast<uint16_t>(sign | ((half_exponent + 1) << 10));
    }
  }
  return static_cast<uint16_t>(sign | (half_exponent << 10) |
                               rounded_fraction);
}

inline long double ReadVectorFp(const A64ThreadContext& context, int reg,
                                size_t offset, unsigned scalar_type) {
  if (scalar_type == 1) {
    double value = 0;
    std::memcpy(&value, context.vector[reg] + offset, sizeof(value));
    return value;
  }
  if (scalar_type == 2) {
    uint16_t half = 0;
    std::memcpy(&half, context.vector[reg] + offset, sizeof(half));
    return HalfToFloat(half);
  }
  float value = 0;
  std::memcpy(&value, context.vector[reg] + offset, sizeof(value));
  return value;
}

inline void WriteVectorFp(A64ThreadContext& context, int reg, size_t offset,
                   unsigned scalar_type, long double value) {
  if (scalar_type == 1) {
    const double output = static_cast<double>(value);
    std::memcpy(context.vector[reg] + offset, &output, sizeof(output));
  } else if (scalar_type == 2) {
    const uint16_t output = FloatToHalf(static_cast<float>(value));
    std::memcpy(context.vector[reg] + offset, &output, sizeof(output));
  } else {
    const float output = static_cast<float>(value);
    std::memcpy(context.vector[reg] + offset, &output, sizeof(output));
  }
}

inline uint32_t Crc32Instruction(uint32_t crc, uint64_t data, unsigned bytes,
                          bool castagnoli) {
  const uint32_t polynomial = castagnoli ? 0x82F63B78u : 0xEDB88320u;
  for (unsigned bit = 0; bit < bytes * 8; ++bit) {
    const uint32_t input_bit =
        static_cast<uint32_t>((data >> bit) & 1u);
    const uint32_t mix = (crc ^ input_bit) & 1u;
    crc >>= 1;
    if (mix != 0) crc ^= polynomial;
  }
  return crc;
}

inline int64_t SignedLane(uint64_t value, unsigned bits) {
  return static_cast<int64_t>(SignExtend(value, bits));
}

inline uint64_t SaturatingAdd(uint64_t left, uint64_t right, unsigned bits,
                       bool signed_values, bool* saturated) {
  if (signed_values) {
    const __int128 sum = static_cast<__int128>(SignedLane(left, bits)) +
                         SignedLane(right, bits);
    const __int128 minimum = -(static_cast<__int128>(1) << (bits - 1));
    const __int128 maximum =
        (static_cast<__int128>(1) << (bits - 1)) - 1;
    if (sum < minimum) {
      if (saturated != nullptr) *saturated = true;
      return uint64_t{1} << (bits - 1);
    }
    if (sum > maximum) {
      if (saturated != nullptr) *saturated = true;
      return WidthMask(bits - 1);
    }
    return static_cast<uint64_t>(sum) & WidthMask(bits);
  }
  const unsigned __int128 sum =
      static_cast<unsigned __int128>(left & WidthMask(bits)) +
      (right & WidthMask(bits));
  if (sum > WidthMask(bits)) {
    if (saturated != nullptr) *saturated = true;
    return WidthMask(bits);
  }
  return static_cast<uint64_t>(sum);
}

inline uint64_t SaturatingSub(uint64_t left, uint64_t right, unsigned bits,
                       bool signed_values, bool* saturated) {
  if (signed_values) {
    const __int128 difference =
        static_cast<__int128>(SignedLane(left, bits)) -
        SignedLane(right, bits);
    const __int128 minimum = -(static_cast<__int128>(1) << (bits - 1));
    const __int128 maximum =
        (static_cast<__int128>(1) << (bits - 1)) - 1;
    if (difference < minimum) {
      if (saturated != nullptr) *saturated = true;
      return uint64_t{1} << (bits - 1);
    }
    if (difference > maximum) {
      if (saturated != nullptr) *saturated = true;
      return WidthMask(bits - 1);
    }
    return static_cast<uint64_t>(difference) & WidthMask(bits);
  }
  const uint64_t lhs = left & WidthMask(bits);
  const uint64_t rhs = right & WidthMask(bits);
  if (lhs < rhs) {
    if (saturated != nullptr) *saturated = true;
    return 0;
  }
  return lhs - rhs;
}

} // namespace nestvm::nativevm::a64_internal


