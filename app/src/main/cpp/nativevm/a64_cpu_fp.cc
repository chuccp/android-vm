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

bool A64Cpu::ExecuteFloatingPointSimd(uint32_t instruction,
                                         uint64_t current_pc,
                                         bool* handled,
                                         std::string* error) {
  *handled = false;
  static const bool trace = std::getenv("NESTVM_A64_TRACE") != nullptr;
  if ((instruction & 0xFFFFFC00u) == 0x9E670000u ||
      (instruction & 0xFFFFFC00u) == 0x9E660000u ||
      (instruction & 0xFFFFFC00u) == 0x1E270000u ||
      (instruction & 0xFFFFFC00u) == 0x1E260000u) {
    const int low_register = static_cast<int>(instruction & 0x1Fu);
    const int high_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const bool to_vector = (instruction & 0x00010000u) != 0;
    const bool double_width = (instruction & 0x80000000u) != 0;
    const size_t width = double_width ? 8 : 4;
    if (to_vector) {
      const uint64_t value = ReadZ(high_register);
      std::memcpy(context_.vector[low_register], &value, width);
    } else {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[high_register], width);
      WriteZ(low_register, value, double_width);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xFF201FE0u) == 0x1E201000u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const unsigned precision = (instruction >> 22) & 0x3u;
    const uint32_t imm8 = (instruction >> 13) & 0xFFu;
    if (precision == 0) {
      const uint32_t bits =
          static_cast<uint32_t>(ExpandFpImmediate(imm8, false));
      std::memcpy(context_.vector[destination], &bits, sizeof(bits));
    } else if (precision == 1) {
      const uint64_t bits = ExpandFpImmediate(imm8, true);
      std::memcpy(context_.vector[destination], &bits, sizeof(bits));
    } else {
      if (error != nullptr) *error = "nativevm: unsupported FMOV immediate";
      *handled = true; return false;
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xFF200C00u) == 0x1E200C00u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int condition = static_cast<int>((instruction >> 12) & 0xFu);
    const int source = ConditionHolds(condition) ? left : right;
    if (double_precision) {
      WriteScalarDouble(context_, destination,
                        ReadScalarDouble(context_, source));
    } else {
      WriteScalarFloat(context_, destination,
                       ReadScalarFloat(context_, source));
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  // FRECPE/FRECPX/FRSQRTE（标量，S/D）：encoding class 区分 bits[23:21]，
  // 旧掩码 0xFF20FC00 忽略了 size 位，会把标量 SCVTF/UCVTF（0x5E61D800 /
  // 0x7E61D800）误判成单精度 FRECPE 并写成 +inf/NaN。
  const uint32_t fp_estimate = instruction & 0xFFE0FC00u;
  if (fp_estimate == 0x5EA0D800u || fp_estimate == 0x5EE0D800u ||
      fp_estimate == 0x7EA0D800u || fp_estimate == 0x7EE0D800u) {
    const bool reciprocal =
        fp_estimate == 0x5EA0D800u || fp_estimate == 0x5EE0D800u;
    const unsigned type = (instruction >> 22) & 0x1u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const long double input = ReadFpValue(context_, source, type);
    uint32_t raised = 0;
    long double result = 0;
    if (std::isnan(input)) {
      result = input;
    } else if (reciprocal) {
      if (input == 0) {
        raised |= kFpDivideByZero;
        result = std::isinf(input) ? 0
                                   : std::copysign(
                                         std::numeric_limits<long double>::infinity(),
                                         input);
      } else {
        result = 1.0L / input;
      }
    } else if (input < 0) {
      raised |= kFpInvalid;
      result = std::numeric_limits<long double>::quiet_NaN();
    } else if (input == 0) {
      raised |= kFpDivideByZero;
      result = std::copysign(
          std::numeric_limits<long double>::infinity(), input);
    } else {
      result = 1.0L / std::sqrt(input);
    }
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      *handled = true; return Fault(A64FaultKind::kFpe, current_pc, "FP estimate", error);
    }
    WriteFpValue(context_, destination, type, result);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0xFF00FC00u) == 0x5E00FC00u) {
    const bool reciprocal = (instruction & 0x00800000u) == 0;
    const unsigned type = (instruction >> 22) & 0x1u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const long double a = ReadFpValue(context_, left, type);
    const long double b = ReadFpValue(context_, right, type);
    const long double product = a * b;
    long double result = 0;
    uint32_t raised = 0;
    if (std::isnan(product)) {
      result = std::numeric_limits<long double>::quiet_NaN();
    } else if (reciprocal) {
      result = 2.0L - product;
    } else {
      result = (3.0L - product) * 0.5L;
    }
    raised |= ClassifyFpArithmetic(
        a, b, product, 0,
        type == 0 ? FpClassificationPrecision::kSingle
                  : FpClassificationPrecision::kDouble);
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      return Fault(A64FaultKind::kFpe, current_pc, "FP reciprocal step",
                   error);
    }
    WriteFpValue(context_, destination, type, result);
    context_.pc += 4;
    *handled = true;
    return true;
  }
  // FABD（scalar, 2 source）：0x7E20D400（bit22=1 double / 0 single）。
  // libpdd_secure 的 arm64 代码使用 FABD Dd, Dn, Dm 做 abs(a-b)。
  if ((instruction & 0xFF20FC00u) == 0x7E20D400u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const long double a = ReadFpValue(context_, left, double_precision ? 1 : 0);
    const long double b = ReadFpValue(context_, right, double_precision ? 1 : 0);
    const long double result = std::fabs(a - b);
    const double result_d = static_cast<double>(result);
    const float result_f = static_cast<float>(result);
    const uint32_t raised = ClassifyFpArithmetic(
        a, b, double_precision ? static_cast<long double>(result_d)
                               : static_cast<long double>(result_f),
        3, double_precision ? FpClassificationPrecision::kDouble
                            : FpClassificationPrecision::kSingle);
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      *handled = true;
      return Fault(A64FaultKind::kFpe, current_pc, "scalar FABD", error);
    }
    if (double_precision) {
      WriteScalarDouble(context_, destination, result_d);
    } else {
      WriteScalarFloat(context_, destination, result_f);
    }
    context_.pc += 4;
    *handled = true;
    return true;
  }
  const uint32_t fp_scalar_opcode = instruction & 0xFF20FC00u;
  if (fp_scalar_opcode == 0x1E200800u ||
      fp_scalar_opcode == 0x1E201000u ||
      fp_scalar_opcode == 0x1E201800u ||
      fp_scalar_opcode == 0x1E202800u ||
      fp_scalar_opcode == 0x1E203800u ||
      fp_scalar_opcode == 0x1E204800u ||
      fp_scalar_opcode == 0x1E205800u ||
      fp_scalar_opcode == 0x1E206800u ||
      fp_scalar_opcode == 0x1E207800u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int operation = static_cast<int>((instruction >> 12) & 0x7u);
    if (operation >= 4) {
      const unsigned width = double_precision ? 64u : 32u;
      uint64_t left_bits = 0;
      uint64_t right_bits = 0;
      std::memcpy(&left_bits, context_.vector[left], width / 8);
      std::memcpy(&right_bits, context_.vector[right], width / 8);
      bool invalid = false;
      const uint64_t result_bits = FpMaxMinBits(
          left_bits, right_bits, width, operation == 5 || operation == 7,
          operation >= 6, &invalid);
      const uint32_t raised = invalid ? kFpInvalid : 0;
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        *handled = true;
        return Fault(A64FaultKind::kFpe, current_pc, "scalar FP min/max",
                     error);
      }
      std::memcpy(context_.vector[destination], &result_bits, width / 8);
      context_.pc += 4;
      *handled = true;
      return true;
    }
    if (double_precision) {
      const double a = ReadScalarDouble(context_, left);
      const double b = ReadScalarDouble(context_, right);
      double result = 0;
      switch (operation) {
      case 0:
        result = a * b;
        break;
      case 1:
        result = a / b;
        break;
      case 2:
        result = a + b;
        break;
      case 3:
        result = a - b;
        break;
      case 4:
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<double>::quiet_NaN()
                     : std::fmax(a, b);
        break;
      case 5:
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<double>::quiet_NaN()
                     : std::fmin(a, b);
        break;
      case 6:
        result = std::fmax(a, b);
        break;
      case 7:
        result = std::fmin(a, b);
        break;
      default:
        break;
      }
      const uint32_t raised =
          ClassifyFpArithmetic(a, b, result, static_cast<unsigned>(operation),
                               FpClassificationPrecision::kDouble);
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        *handled = true; return Fault(A64FaultKind::kFpe, current_pc, "scalar FP arithmetic",
                     error);
      }
      WriteScalarDouble(context_, destination, result);
    } else {
      const float a = ReadScalarFloat(context_, left);
      const float b = ReadScalarFloat(context_, right);
      float result = 0;
      switch (operation) {
      case 0:
        result = a * b;
        break;
      case 1:
        result = a / b;
        break;
      case 2:
        result = a + b;
        break;
      case 3:
        result = a - b;
        break;
      case 4:
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<float>::quiet_NaN()
                     : std::fmax(a, b);
        break;
      case 5:
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<float>::quiet_NaN()
                     : std::fmin(a, b);
        break;
      case 6:
        result = std::fmax(a, b);
        break;
      case 7:
        result = std::fmin(a, b);
        break;
      default:
        break;
      }
      const uint32_t raised =
          ClassifyFpArithmetic(a, b, result, static_cast<unsigned>(operation),
                               FpClassificationPrecision::kSingle);
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        *handled = true; return Fault(A64FaultKind::kFpe, current_pc, "scalar FP arithmetic",
                     error);
      }
      WriteScalarFloat(context_, destination, result);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x5F200000u) == 0x1E200000u &&
      (instruction & 0x0000FC00u) >= 0x00004000u &&
      (instruction & 0x0000FC00u) <= 0x0000FC00u) {
    const unsigned type = (instruction >> 22) & 0x3u;
    const unsigned operation = (instruction >> 15) & 0x3Fu;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const long double input = ReadFpValue(context_, source, type);
    if (operation == 0) {
      // FMOV Sd/Dd/Hd, Sn/Dn/Hn：按原样复制位模式，保留符号位与 NaN payload。
      const size_t width = type == 0 ? 4 : type == 1 ? 8 : type == 3 ? 2 : 0;
      if (width == 0) {
        if (error != nullptr) *error = "nativevm: unsupported FMOV register type";
        *handled = true; return false;
      }
      std::memmove(context_.vector[destination], context_.vector[source], width);
    } else if (operation == 1) {
      WriteFpValue(context_, destination, type, std::fabs(input));
    } else if (operation == 2) {
      WriteFpValue(context_, destination, type, -input);
    } else if (operation == 3) {
      uint32_t raised = 0;
      if (input < 0) raised |= kFpInvalid;
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        *handled = true; return Fault(A64FaultKind::kFpe, current_pc, "FP square root", error);
      }
      WriteFpValue(context_, destination, type, std::sqrt(input));
    } else if (operation == 4 && (type == 1 || type == 3)) {
      WriteFpValue(context_, destination, 0, input);
    } else if (operation == 5 && (type == 0 || type == 3)) {
      WriteFpValue(context_, destination, 1, input);
    } else if (operation == 7 && (type == 0 || type == 1)) {
      WriteFpValue(context_, destination, 3, input);
    } else if (operation >= 8 && operation <= 15) {
      const unsigned rounding_mode =
          operation == 8 ? 0u
          : operation == 9 ? 1u
          : operation == 10 ? 2u
          : operation == 11 ? 3u
          : 0u;
      const uint32_t rounding_fpcr =
          operation >= 13
              ? context_.fpcr
              : (context_.fpcr & ~uint64_t{0x00C00000u}) |
                    (static_cast<uint64_t>(rounding_mode) << 22);
      const long double rounded =
          RoundFloating(static_cast<double>(input), rounding_fpcr);
      if (operation == 12) {
        const long double away =
            input >= 0 ? std::floor(input + 0.5L) : std::ceil(input - 0.5L);
        WriteFpValue(context_, destination, type, away);
      } else {
        WriteFpValue(context_, destination, type, rounded);
      }
    } else {
      if (error != nullptr) {
        char text[96];
        std::snprintf(text, sizeof(text),
                      "nativevm: unsupported FP one-source opcode %u",
                      operation);
        *error = text;
      }
      *handled = true; return false;
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if (fp_scalar_opcode == 0x1E202000u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const bool compare_zero = (instruction & 0x8u) != 0;
    const bool signaling = (instruction & 0x10u) != 0;
    const long double a = ReadFpValue(context_, left, double_precision ? 1 : 0);
    const long double b =
        compare_zero ? 0.0L
                     : ReadFpValue(context_, right, double_precision ? 1 : 0);
    const unsigned width = double_precision ? 64u : 32u;
    uint64_t left_bits = 0;
    uint64_t right_bits = 0;
    std::memcpy(&left_bits, context_.vector[left], width / 8);
    if (!compare_zero) {
      std::memcpy(&right_bits, context_.vector[right], width / 8);
    }
    const unsigned left_nan = ClassifyFpNaNBits(left_bits, width);
    const unsigned right_nan = ClassifyFpNaNBits(right_bits, width);
    const uint32_t raised =
        left_nan == 1 || right_nan == 1 ||
                (signaling && (left_nan == 2 || right_nan == 2))
            ? kFpInvalid
            : 0;
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      *handled = true;
      return Fault(A64FaultKind::kFpe, current_pc, "FP compare", error);
    }
    const bool unordered = std::isnan(a) || std::isnan(b);
    if (unordered) {
      SetNzcv(false, false, true, true);
    } else {
      const bool equal = a == b;
      const bool less = a < b;
      SetNzcv(less, equal, !less, false);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x5F200C10u) == 0x1E200400u) {
    const unsigned precision = (instruction >> 22) & 0x3u;
    if (precision > 1) {
      if (error != nullptr) *error = "nativevm: invalid FCCMP precision";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "FCCMP", error);
    }
    const int condition = static_cast<int>((instruction >> 12) & 0xFu);
    if (!ConditionHolds(static_cast<uint32_t>(condition))) {
      context_.nzcv = instruction & 0xFu;
    } else {
      const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
      const long double a = ReadFpValue(context_, left, precision);
      const long double b = ReadFpValue(context_, right, precision);
      const unsigned width = precision == 0 ? 32u : 64u;
      uint64_t left_bits = 0;
      uint64_t right_bits = 0;
      std::memcpy(&left_bits, context_.vector[left], width / 8);
      std::memcpy(&right_bits, context_.vector[right], width / 8);
      const unsigned left_nan = ClassifyFpNaNBits(left_bits, width);
      const unsigned right_nan = ClassifyFpNaNBits(right_bits, width);
      const uint32_t raised =
          left_nan == 1 || right_nan == 1 ||
                  ((instruction & 0x10u) != 0 &&
                   (left_nan == 2 || right_nan == 2))
              ? kFpInvalid
              : 0;
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        *handled = true;
        return Fault(A64FaultKind::kFpe, current_pc, "FCCMP", error);
      }
      if (std::isnan(a) || std::isnan(b)) {
        SetNzcv(false, false, true, true);
      } else {
        SetNzcv(a < b, a == b, a >= b, false);
      }
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  const uint32_t fp_integer_class = instruction & 0x7F3E7C00u;
  // FCVT{N,A,P,M,Z}{S,U}（标量，整数结果）：0x1E200000 / 0x1E240000 /
  // 0x1E280000 / 0x1E300000 / 0x1E380000 五组舍入模式。此前只接 0x1E380000
  // （零舍入 FCVTZS/ZU），其余会在 libGXAnalyzeCore.so 的 FCVTPU 上失败。
  const bool fp_to_integer_class =
      fp_integer_class == 0x1E200000u ||
      fp_integer_class == 0x1E240000u ||
      fp_integer_class == 0x1E280000u ||
      fp_integer_class == 0x1E300000u ||
      fp_integer_class == 0x1E380000u;
  if ((fp_integer_class == 0x1E220000u || fp_to_integer_class) &&
      (instruction & 0x00008000u) == 0) {
    const bool width64 = Is64(instruction);
    const unsigned type = (instruction >> 22) & 0x3u;
    const unsigned rounding_mode = (instruction >> 19) & 0x3u;
    const unsigned operation = (instruction >> 16) & 0x7u;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    if (fp_integer_class == 0x1E220000u) {
      uint64_t integer = ReadZ(source);
      if (!width64) integer = static_cast<uint32_t>(integer);
      const bool unsigned_value = operation == 3;
      const long double value =
          unsigned_value
              ? static_cast<long double>(integer)
              : static_cast<long double>(
                    width64 ? static_cast<int64_t>(integer)
                            : static_cast<int32_t>(integer));
      WriteFpValue(context_, destination, type, value);
    } else {
      uint32_t raised = 0;
      // 舍入模式由 [20:18] 决定：0 RN、1 RA（四舍五入远离零）、2 +inf、
      // 4 -inf、6 零舍入。ConvertFpToInteger 的 0..3 对应 RN/ceil/floor/trunc。
      const unsigned rounding_kind = (instruction >> 18) & 0x7u;
      long double input_value = ReadFpValue(context_, source, type);
      unsigned effective_rounding = 0;
      switch (rounding_kind) {
        case 0: effective_rounding = 0; break;
        case 2: effective_rounding = 1; break;
        case 4: effective_rounding = 2; break;
        case 6: effective_rounding = 3; break;
        case 1: {
          const double raw = static_cast<double>(input_value);
          if (std::isfinite(raw)) {
            input_value = raw >= 0 ? std::floor(raw + 0.5)
                                   : std::ceil(raw - 0.5);
          }
          effective_rounding = 0;
          break;
        }
        default:
          effective_rounding = rounding_mode;
          break;
      }
      const bool unsigned_result = (instruction & 0x00010000u) != 0;
      const uint64_t converted = ConvertFpToInteger(
          input_value, width64, unsigned_result, effective_rounding,
          &raised);
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        *handled = true; return Fault(A64FaultKind::kFpe, current_pc, "FP to integer", error);
      }
      WriteZ(destination, converted, width64);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  // FCVTZS/FCVTZU（向量与标量形式）：浮点 -> 有符号/无符号整数，零舍入，
  // 越界/NaN 按 ARM 语义饱和（NaN→0，正溢出→MAX，负溢出→MIN）。标量形式
  // 写 D/S 低 64/32 位并清零寄存器其余字节；向量形式按 Q 与元素宽度逐 lane。
  if ((instruction & 0xCFBFFFFFu) == 0x4EA1B801u) {
    const bool scalar_form = (instruction & 0x10000000u) != 0;
    const bool unsigned_result = (instruction & 0x20000000u) != 0;
    const bool wide = (instruction & 0x00400000u) != 0;  // D(64) vs S(32)
    const bool q_bit = (instruction & 0x40000000u) != 0;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const size_t elem_size = wide ? 8u : 4u;
    size_t lanes = 1;
    if (!scalar_form) {
      const size_t total_bytes = q_bit ? 16u : 8u;
      lanes = total_bytes / elem_size;
    }
    uint8_t src_bytes[16];
    std::memcpy(src_bytes, context_.vector[source], 16);
    uint8_t* out = context_.vector[destination];
    std::memset(out, 0, 16);
    auto saturate = [&](long double x) -> uint64_t {
      if (x != x) return 0;
      if (unsigned_result) {
        if (wide) {
          if (x <= 0.0L) return 0;
          const long double lim = 18446744073709551616.0L;  // 2^64
          if (x >= lim) return std::numeric_limits<uint64_t>::max();
          return static_cast<uint64_t>(x);
        }
        if (x <= 0.0L) return 0;
        const long double lim = 4294967296.0L;  // 2^32
        if (x >= lim) return std::numeric_limits<uint32_t>::max();
        return static_cast<uint32_t>(x);
      }
      if (wide) {
        const long double hi = 9223372036854775808.0L;  // 2^63
        if (x >= hi) return static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
        if (x <= -hi) return static_cast<uint64_t>(std::numeric_limits<int64_t>::min());
        return static_cast<uint64_t>(static_cast<int64_t>(x));
      }
      const long double hi = 2147483648.0L;  // 2^31
      if (x >= hi) return static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
      if (x <= -hi) return static_cast<uint32_t>(std::numeric_limits<int32_t>::min());
      return static_cast<uint32_t>(static_cast<int32_t>(x));
    };
    for (size_t lane = 0; lane < lanes; lane++) {
      long double x = 0.0L;
      if (wide) {
        double d = 0.0;
        std::memcpy(&d, src_bytes + lane * 8u, sizeof(d));
        x = static_cast<long double>(d);
      } else {
        float f = 0.0f;
        std::memcpy(&f, src_bytes + lane * 4u, sizeof(f));
        x = static_cast<long double>(f);
      }
      const uint64_t bits = saturate(std::trunc(x));
      if (wide) {
        for (size_t b = 0; b < 8; b++) out[lane * 8u + b] = static_cast<uint8_t>(bits >> (8 * b));
      } else {
        for (size_t b = 0; b < 4; b++) out[lane * 4u + b] = static_cast<uint8_t>(bits >> (8 * b));
      }
    }
    context_.pc += 4;
    *handled = true;
    return true;
  }
  // 标量 fused multiply-add（FMADD/FMSUB/FNMADD/FNMSUB，S/D）：
  // bits[31:23] 固定为 0001 1111 0；bit22 为精度，bit21 取反加数（以及整体结果
  // 的符号），bit15 选择 addend - product 形式。旧掩码 0xFF200000 把 bit21 也锁
  // 成 0，导致 FNMSUB/FNMADD 落到“unsupported A64 instruction”。
  if ((instruction & 0xFF800000u) == 0x1F000000u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const bool negate_addend = (instruction & 0x00200000u) != 0;
    const bool negate_product = (instruction & 0x00008000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int addend = static_cast<int>((instruction >> 10) & 0x1Fu);
    const bool flip_left = negate_product != negate_addend;
    if (double_precision) {
      const double a = ReadScalarDouble(context_, left);
      const double b = ReadScalarDouble(context_, right);
      const double c = ReadScalarDouble(context_, addend);
      const double signed_a = flip_left ? -a : a;
      const double signed_c = negate_addend ? -c : c;
      const double result = std::fma(signed_a, b, signed_c);
      const uint32_t raised = ClassifyFpFma(
          signed_a, b, signed_c, result, FpClassificationPrecision::kDouble);
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        *handled = true;
        return Fault(A64FaultKind::kFpe, current_pc, "scalar FP FMA", error);
      }
      WriteScalarDouble(context_, destination, result);
    } else {
      const float a = ReadScalarFloat(context_, left);
      const float b = ReadScalarFloat(context_, right);
      const float c = ReadScalarFloat(context_, addend);
      const float signed_a = flip_left ? -a : a;
      const float signed_c = negate_addend ? -c : c;
      const float result = std::fma(signed_a, b, signed_c);
      const uint32_t raised = ClassifyFpFma(
          signed_a, b, signed_c, result, FpClassificationPrecision::kSingle);
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        *handled = true;
        return Fault(A64FaultKind::kFpe, current_pc, "scalar FP FMA", error);
      }
      WriteScalarFloat(context_, destination, result);
    }
    context_.pc += 4;
    *handled = true; return true;
  }
  bool vector_handled = false;
  if (!ExecuteVectorPairwise(instruction, current_pc, &vector_handled, error) ||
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
  if ((instruction & 0x9F80FC00u) == 0x0F00A400u) {
    const bool unsigned_values = (instruction & 0x20000000u) != 0;
    const bool upper = (instruction & 0x40000000u) != 0;
    const uint32_t immh = (instruction >> 19) & 0xFu;
    if (immh == 0) {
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
  const bool vector_shift_signed_right =
      vector_immediate_shift == 0x0F003C00u;
  const bool vector_shift_unsigned_right =
      vector_immediate_shift == 0x2F003C00u;
  const bool vector_shift_signed_accumulate =
      vector_immediate_shift == 0x0F001400u;
  const bool vector_shift_unsigned_accumulate =
      vector_immediate_shift == 0x2F001400u;
  const bool vector_shift_insert = vector_immediate_shift == 0x2F004400u;
  const bool vector_shift_left_insert = vector_immediate_shift == 0x2F005400u;
  if (vector_shift_left || vector_shift_signed_right ||
      vector_shift_unsigned_right || vector_shift_signed_accumulate ||
      vector_shift_unsigned_accumulate || vector_shift_insert ||
      vector_shift_left_insert) {
    const uint32_t immh = (instruction >> 19) & 0xFu;
    if (immh == 0) {
      if (error != nullptr) *error = "nativevm: invalid vector shift";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "vector shift", error);
    }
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
    const unsigned amount = vector_shift_left || vector_shift_left_insert
                                ? immb
                                : 2u * element_bits - immb;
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
      uint64_t result = 0;
      if (vector_shift_left) {
        result = (source_value << amount) & mask;
      } else if (vector_shift_signed_right) {
        result = static_cast<uint64_t>(
            SignedLane(source_value, element_bits) >> amount);
      } else if (vector_shift_unsigned_right) {
        result = source_value >> amount;
      } else if (vector_shift_signed_accumulate) {
        const uint64_t shifted = static_cast<uint64_t>(
            SignedLane(source_value, element_bits) >> amount);
        result = destination_value + shifted;
      } else if (vector_shift_unsigned_accumulate) {
        result = destination_value + (source_value >> amount);
      } else if (vector_shift_insert) {
        const uint64_t mask_width = mask >> amount;
        const uint64_t preserved = destination_value & ~mask_width;
        result = preserved | (source_value >> amount);
      } else {
        const uint64_t mask_width = mask & ~(mask >> amount);
        result = (destination_value & ~mask_width) |
                 ((source_value << amount) & mask_width);
      }
      std::memcpy(output + offset, &result, element_size);
    }
    std::memcpy(context_.vector[destination], output, vector_size);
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
  if ((instruction & 0x9F800400u) == 0x0F000400u) {
    const bool invert = (instruction & 0x20000000u) != 0;
    const unsigned cmode = (instruction >> 12) & 0xFu;
    const uint64_t imm8 =
        (static_cast<uint64_t>((instruction >> 16) & 0x7u) << 5) |
        ((instruction >> 5) & 0x1Fu);
    uint64_t expanded = 0;
    switch (cmode) {
    case 0x0:
    case 0x2:
    case 0x4:
    case 0x6: {
      const uint64_t word = imm8 << ((cmode >> 1) * 8);
      expanded = word | (word << 32);
      break;
    }
    case 0x8:
    case 0xA: {
      const uint16_t half =
          static_cast<uint16_t>(imm8 << (cmode == 0xA ? 8 : 0));
      for (unsigned shift = 0; shift < 64; shift += 16) {
        expanded |= static_cast<uint64_t>(half) << shift;
      }
      break;
    }
    case 0xC:
      for (unsigned shift = 0; shift < 64; shift += 8) {
        expanded |= imm8 << shift;
      }
      break;
    case 0xE:
      if (!invert) {
        for (unsigned shift = 0; shift < 64; shift += 8) {
          expanded |= imm8 << shift;
        }
      } else {
        expanded = imm8 | (imm8 << 32);
      }
      break;
    default:
      if (error != nullptr) *error = "nativevm: unsupported SIMD MOVI mode";
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "SIMD MOVI", error);
    }
    if (invert && cmode != 0xE) expanded = ~expanded;
    if (trace) {
      std::fprintf(stderr, "A64 MOVI cmode=%u imm8=0x%llx value=0x%llx\n",
                   cmode, static_cast<unsigned long long>(imm8),
                   static_cast<unsigned long long>(expanded));
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const uint64_t repeated[2] = {expanded, expanded};
    std::memcpy(context_.vector[destination], repeated, vector_size);
    context_.pc += 4;
    *handled = true; return true;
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
    WriteZ(rd, result, width64);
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

bool A64Cpu::ExecuteAtomicMemory(uint32_t instruction,
                                        uint64_t current_pc,
                                        bool* handled,
                                        std::string* error) {
  *handled = false;
  const uint32_t exclusive_pattern = instruction & 0x3F200C00u;
  const bool exclusive_non_pair = exclusive_pattern == 0x08000C00u;
  const bool exclusive_pair = (instruction & 0x3F000C00u) == 0x08000C00u &&
                              (instruction & 0x00200000u) != 0 &&
                              ((instruction >> 10) & 0x1Fu) != 0x1Fu;
  if (exclusive_non_pair || exclusive_pair) {
    const unsigned encoded_size = instruction >> 30;
    const bool pair = (instruction & 0x00200000u) != 0;
    const bool load = (instruction & 0x00400000u) != 0;
    if (pair && encoded_size != 2) {
      if (error != nullptr) *error = "nativevm: unsupported exclusive size";
      *handled = true; return false;
    }
    const size_t size = pair ? sizeof(uint64_t) : (size_t{1} << encoded_size);
    const int status_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int first_register = static_cast<int>(instruction & 0x1Fu);
    const int second_register = static_cast<int>((instruction >> 10) & 0x1Fu);
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size - 1)) != 0) {
      *handled = true; return Fault(A64FaultKind::kAlignment, address,
                   "unaligned exclusive access", error);
    }
    if (load) {
      uint64_t first = 0;
      uint64_t second = 0;
      if (!ReadMemoryValue(address, size, &first, "exclusive load", error) ||
          (pair && !ReadMemoryValue(address + size, size, &second,
                                    "exclusive pair load", error))) {
        *handled = true; return false;
      }
      WriteZ(first_register, first, size == 8);
      if (pair) WriteX(second_register, second);
      if (!exclusive_monitor_registered_) {
        address_space_.AcquireExclusiveMonitor();
        exclusive_monitor_registered_ = true;
      }
      exclusive_address_ = address;
      exclusive_epoch_ = address_space_.MemoryEpoch();
      exclusive_size_ = size;
      exclusive_value_ = first;
      exclusive_value_2_ = second;
      exclusive_pair_ = pair;
      context_.pc += 4;
      *handled = true; return true;
    }
    uint64_t first = ReadZ(first_register);
    uint64_t second = pair ? ReadZ(second_register) : 0;
    if (!pair && status_register == kRegSp) {
      if (!WriteMemoryValue(address, size, first, "store-release", error)) {
        *handled = true; return false;
      }
      context_.pc += 4;
      *handled = true; return true;
    }
    const bool reserved = exclusive_address_ == address &&
                          exclusive_size_ == size && exclusive_pair_ == pair &&
                          exclusive_epoch_ == address_space_.MemoryEpoch();
    uint32_t status = 1;
    if (reserved) {
      if (pair) {
        uint64_t current_first = 0;
        uint64_t current_second = 0;
        if (!ReadMemoryValue(address, size, &current_first, "exclusive store",
                             error) ||
            !ReadMemoryValue(address + size, size, &current_second,
                             "exclusive pair store", error)) {
          *handled = true; return false;
        }
        if (current_first == exclusive_value_ &&
            current_second == exclusive_value_2_) {
          status = 0;
          if (!WriteMemoryValue(address, size, first, "exclusive store",
                                error) ||
              !WriteMemoryValue(address + size, size, second,
                                "exclusive pair store", error)) {
            *handled = true; return false;
          }
        }
      } else {
        uint64_t current = 0;
        if (!address_space_.CompareExchange(address, size, exclusive_value_,
                                            first, &current)) {
          *handled = true; return MemoryFault(address, "exclusive store", error);
        }
        if (current == exclusive_value_) {
          status = 0;
        }
      }
    }
    ClearExclusiveMonitor();
    WriteW(status_register, status);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x3B200C00u) == 0x38200000u) {
    const unsigned encoded_size = instruction >> 30;
    const size_t size = size_t{1} << encoded_size;
    const int operand_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int result_register = static_cast<int>(instruction & 0x1Fu);
    const unsigned operation = (instruction >> 12) & 0xFu;
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size - 1)) != 0) {
      *handled = true; return Fault(A64FaultKind::kAlignment, address,
                   "unaligned atomic access", error);
    }
    const uint64_t mask = WidthMask((encoded_size + 1) * 8);
    const uint64_t operand = ReadZ(operand_register) & mask;
    GuestAtomicOperation atomic_operation;
    switch (operation) {
    case 0:
      atomic_operation = GuestAtomicOperation::kAdd;
      break;
    case 1:
      atomic_operation = GuestAtomicOperation::kClear;
      break;
    case 2:
      atomic_operation = GuestAtomicOperation::kXor;
      break;
    case 3:
      atomic_operation = GuestAtomicOperation::kOr;
      break;
    case 4:
      atomic_operation = GuestAtomicOperation::kSignedMax;
      break;
    case 5:
      atomic_operation = GuestAtomicOperation::kSignedMin;
      break;
    case 6:
      atomic_operation = GuestAtomicOperation::kUnsignedMax;
      break;
    case 7:
      atomic_operation = GuestAtomicOperation::kUnsignedMin;
      break;
    case 8:
      atomic_operation = GuestAtomicOperation::kSwap;
      break;
    default:
      if (error != nullptr) {
        *error = "nativevm: unsupported atomic memory operation";
      }
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "atomic memory operation",
                   error);
    }
    uint64_t old = 0;
    if (!address_space_.AtomicReadModifyWrite(address, size, operand,
                                              atomic_operation, &old)) {
      *handled = true; return MemoryFault(address, "atomic memory operation", error);
    }
    WriteZ(result_register, old & mask, encoded_size == 3);
    ClearExclusiveMonitor();
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x3F200C00u) == 0x08200C00u &&
      (instruction & 0x00800000u) == 0) {
    const unsigned encoded_size = instruction >> 30;
    const size_t size = size_t{4} << encoded_size;
    const int expected_register =
        static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int desired_register = static_cast<int>(instruction & 0x1Fu);
    if ((expected_register & 1) != 0 || (desired_register & 1) != 0 ||
        expected_register >= 31 || desired_register >= 31) {
      *handled = true;
      return Fault(A64FaultKind::kIll, current_pc, "CASP register pair",
                   error);
    }
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size * 2 - 1)) != 0) {
      *handled = true;
      return Fault(A64FaultKind::kAlignment, address, "unaligned CASP", error);
    }
    uint64_t old_a = 0;
    uint64_t old_b = 0;
    const uint64_t mask = WidthMask(encoded_size == 0 ? 32 : 64);
    if (!address_space_.CompareExchangePair(
            address, size, ReadZ(expected_register) & mask,
            ReadZ(expected_register + 1) & mask,
            ReadZ(desired_register) & mask, ReadZ(desired_register + 1) & mask,
            &old_a, &old_b)) {
      *handled = true;
      return MemoryFault(address, "CASP", error);
    }
    WriteZ(expected_register, old_a, encoded_size == 1);
    WriteZ(expected_register + 1, old_b, encoded_size == 1);
    ClearExclusiveMonitor();
    context_.pc += 4;
    *handled = true;
    return true;
  }
  if ((instruction & 0x3F200C00u) == 0x08200C00u) {
    const unsigned encoded_size = instruction >> 30;
    const size_t size = size_t{1} << encoded_size;
    const int expected_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int desired_register = static_cast<int>(instruction & 0x1Fu);
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size - 1)) != 0) {
      *handled = true; return Fault(A64FaultKind::kAlignment, address,
                   "unaligned compare-exchange", error);
    }
    const uint64_t mask = WidthMask((encoded_size + 1) * 8);
    const uint64_t expected = ReadZ(expected_register) & mask;
    uint64_t old = 0;
    if (!address_space_.CompareExchange(address, size, expected,
                                        ReadZ(desired_register) & mask, &old)) {
      *handled = true; return MemoryFault(address, "compare-exchange", error);
    }
    WriteZ(desired_register, old, encoded_size == 3);
    ClearExclusiveMonitor();
    context_.pc += 4;
    *handled = true; return true;
  }
  return true;
}

} // namespace nestvm::nativevm
