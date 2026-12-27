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
  if (!ExecuteFpScalar(instruction, current_pc, handled, error)) return false;
  if (*handled) return true;
  if (!ExecuteFpSimdCopy(instruction, current_pc, handled, error)) return false;
  if (*handled) return true;
  if (!ExecuteFpSimdWide(instruction, current_pc, handled, error)) return false;
  if (*handled) return true;
  if (!ExecuteFpSimdByElement(instruction, current_pc, handled, error)) return false;
  if (*handled) return true;
  if (!ExecuteFpSimdFloat(instruction, current_pc, handled, error)) return false;
  if (*handled) return true;
  if (!ExecuteScalarCtrl(instruction, current_pc, handled, error)) return false;
  if (*handled) return true;
  return ExecuteScalarAlu(instruction, current_pc, handled, error);
}

bool A64Cpu::ExecuteFpScalar(uint32_t instruction, uint64_t current_pc,
                                     bool* handled,
                                     std::string* error) {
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
      fp_scalar_opcode == 0x1E207800u ||
      fp_scalar_opcode == 0x1E208800u /* FNMUL */) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int operation = static_cast<int>((instruction >> 12) & 0xFu);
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
      case 8:
        // FNMUL：-(a*b)，异常分类按乘法口径（操作数取 -a 不改变 invalid/inexact）。
        result = -(a * b);
        break;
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
      const uint32_t classify_op =
          operation == 8 ? 0u : static_cast<unsigned>(operation);
      const long double classify_left =
          (operation == 8 && double_precision) ? -a : a;
      const uint32_t raised =
          ClassifyFpArithmetic(classify_left, b, result, classify_op,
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
      case 8:
        // FNMUL：-(a*b)，异常分类按乘法口径（操作数取 -a 不改变 invalid/inexact）。
        result = -(a * b);
        break;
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
      const uint32_t classify_op =
          operation == 8 ? 0u : static_cast<unsigned>(operation);
      const long double classify_left =
          operation == 8 ? -static_cast<long double>(a)
                         : static_cast<long double>(a);
      const uint32_t raised =
          ClassifyFpArithmetic(classify_left, b, result, classify_op,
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
  // FP 1-source：bits[20:15] 为操作码，bits[14:10] 固定 0b010000（bit15 是
  // 操作码最低位的一部分：fmov=0、fabs=1、fneg=2、fsqrt=3…）。此前误用
  // 0xFC00 掩码把 bit15 也算进固定位，导致 fabs/fsqrt/frint* 等 bit15=1
  // 的 1-source 指令全部漏判，解释器回退 JIT 失败时会报非法指令。
  if ((instruction & 0x5F200000u) == 0x1E200000u &&
      (instruction & 0x00007C00u) == 0x00004000u) {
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
  // 标量定点转换（带 #fbits 的 SCVTF/UCVTF/FCVTZS/FCVTZU，标量形式）。
  // 布局：sf[31] type(double)[22] unsigned[16] scale[15:10] (=64-fbits)
  //   dest[4:0] src[9:5]；与上面的非定点类（bit17 等不同）不冲突。
  // 例：scvtf d0, w0, #31 = 0x1E428400 曾被报 unsupported。
  if ((instruction & 0x7F3E0000u) == 0x1E020000u) {
    const bool width64 = (instruction >> 31) != 0;
    const unsigned type = (instruction >> 22) & 0x1u;  // 0=S, 1=D
    const bool unsigned_value = (instruction & 0x10000u) != 0;
    const unsigned scale = (instruction >> 10) & 0x3Fu;
    const unsigned fbits = 64u - scale;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    uint64_t integer = ReadZ(source);
    if (!width64) integer = static_cast<uint32_t>(integer);
    const long double integer_value =
        unsigned_value
            ? static_cast<long double>(integer)
            : static_cast<long double>(
                  width64 ? static_cast<int64_t>(integer)
                          : static_cast<int32_t>(integer));
    const long double value = std::ldexp(integer_value, -static_cast<int>(fbits));
    WriteFpValue(context_, destination, type, value);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x7F3E0000u) == 0x1E180000u) {
    const bool width64 = (instruction >> 31) != 0;
    const unsigned type = (instruction >> 22) & 0x1u;  // 0=S, 1=D
    const bool unsigned_result = (instruction & 0x10000u) != 0;
    const unsigned scale = (instruction >> 10) & 0x3Fu;
    const unsigned fbits = 64u - scale;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    long double x = ReadFpValue(context_, source, type);
    x = std::ldexp(x, static_cast<int>(fbits));
    uint64_t converted;
    if (unsigned_result) {
      if (x != x) converted = 0;
      else if (x <= 0.0L) converted = 0;
      else if (width64) {
        const long double lim = 18446744073709551616.0L;  // 2^64
        converted = x >= lim ? std::numeric_limits<uint64_t>::max()
                             : static_cast<uint64_t>(std::trunc(x));
      } else {
        const long double lim = 4294967296.0L;  // 2^32
        converted = x >= lim ? static_cast<uint64_t>(std::numeric_limits<uint32_t>::max())
                             : static_cast<uint64_t>(static_cast<uint32_t>(std::trunc(x)));
      }
    } else if (width64) {
      const long double hi = 9223372036854775808.0L;  // 2^63
      if (x != x) converted = 0;
      else if (x >= hi) converted = static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
      else if (x <= -hi) converted = static_cast<uint64_t>(std::numeric_limits<int64_t>::min());
      else converted = static_cast<uint64_t>(static_cast<int64_t>(std::trunc(x)));
    } else {
      const long double hi = 2147483648.0L;  // 2^31
      if (x != x) converted = 0;
      else if (x >= hi) converted = static_cast<uint64_t>(std::numeric_limits<int32_t>::max());
      else if (x <= -hi) converted = static_cast<uint64_t>(static_cast<uint32_t>(std::numeric_limits<int32_t>::min()));
      else converted = static_cast<uint64_t>(static_cast<uint32_t>(static_cast<int32_t>(std::trunc(x))));
    }
    WriteZ(destination, converted, width64);
    context_.pc += 4;
    *handled = true; return true;
  }
  // FCVTZS/FCVTZU（向量与标量形式）：浮点 -> 有符号/无符号整数，零舍入，
  // 越界/NaN 按 ARM 语义饱和（NaN→0，正溢出→MAX，负溢出→MIN）。标量形式
  // 写 D/S 低 64/32 位并清零寄存器其余字节；向量形式按 Q 与元素宽度逐 lane。
  // 统一覆盖标量（0x5E.../0x7E...）与向量（0x0E/0x4E/0x6E...）形式：
  // 旧掩码 0xCFBFFFFF 锁死 bit28=0（排除标量）且 bit22=0（排除 D/2D），
  // 导致 libamap 热路径上的 `fcvtzs s1, s9`（0x5EA1B921）报 unsupported。
  // 0x8FBFFC00 去掉 Q(30)/U(29)/sz(22)/Rd(4:0)/Rn(9:5) 字段。
  if ((instruction & 0x8FBFFC00u) == 0x0EA1B800u) {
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
  // 向量定点转换（带 #fbits 的 FCVTZS/FCVTZU/SCVTF/UCVTF，Q=0/1 向量形式）：
  // 布局 0 Q U 011110 immh immb opcode[15:10] Rn Rd，immh:immb(7bit)=2*esize-fbits；
  // opcode=0x3F 是 FCVTZS/U，0x39 是 SCVTF/UCVTF。libamap 色彩/坐标换算热路径
  // 使用 `fcvtzu.2s v0, v0, #0x1`(0x2F3FFC00) 等指令。
  {
    const uint32_t fixed_mask = instruction & 0x9F80FC00u;
    const bool fixed_immh_nonzero = ((instruction >> 19) & 0xFu) != 0;
    const bool fixed_to_int = fixed_immh_nonzero && fixed_mask == 0x0F00FC00u;
    const bool fixed_from_int = fixed_immh_nonzero && fixed_mask == 0x0F00E400u;
    if (fixed_to_int || fixed_from_int) {
      const bool q_bit = (instruction & 0x40000000u) != 0;
      const bool unsigned_op = (instruction & 0x20000000u) != 0;
      const uint32_t imm7 = (instruction >> 16) & 0x7Fu;
      const uint32_t immh = imm7 >> 3;
      const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int destination = static_cast<int>(instruction & 0x1Fu);
      unsigned elem_bits = 0;
      if (immh != 0) {
        elem_bits = 8;
        for (unsigned bit = 1; bit < 4; ++bit) {
          if ((immh & (uint32_t{1} << bit)) != 0) elem_bits = 8u << bit;
        }
      }
      const size_t elem_size = elem_bits / 8;
      const size_t vector_size = q_bit ? 16u : 8u;
      if (elem_bits == 0 || elem_size > vector_size) {
        if (error != nullptr) *error = "nativevm: invalid fixed-point conversion";
        *handled = true;
        return Fault(A64FaultKind::kIll, current_pc, "fixed-point conversion",
                     error);
      }
      const unsigned fbits = 2u * elem_bits - imm7;
      const size_t lanes = vector_size / elem_size;
      uint8_t source_bytes[16] = {};
      std::memcpy(source_bytes, context_.vector[source], 16);
      uint8_t output[16] = {};
      uint32_t raised = 0;
      for (size_t lane = 0; lane < lanes; ++lane) {
        if (fixed_to_int) {
          long double value = 0.0L;
          if (elem_bits == 64) {
            double d = 0.0;
            std::memcpy(&d, source_bytes + lane * 8u, sizeof(d));
            value = static_cast<long double>(d);
          } else {
            float f = 0.0f;
            std::memcpy(&f, source_bytes + lane * 4u, sizeof(f));
            value = static_cast<long double>(f);
          }
          value = std::ldexp(value, static_cast<int>(fbits));
          const uint64_t converted = ConvertFpToInteger(
              value, elem_bits == 64, unsigned_op, 3 /*trunc*/, &raised);
          for (size_t b = 0; b < elem_size; ++b) {
            output[lane * elem_size + b] =
                static_cast<uint8_t>(converted >> (8 * b));
          }
        } else {
          uint64_t integer = 0;
          std::memcpy(&integer, source_bytes + lane * elem_size, elem_size);
          if (!unsigned_op && elem_bits < 64) {
            integer = static_cast<uint64_t>(
                SignExtend(integer, static_cast<int>(elem_bits)));
          }
          const long double integer_value =
              unsigned_op
                  ? static_cast<long double>(integer)
                  : static_cast<long double>(
                        elem_bits == 64 ? static_cast<int64_t>(integer)
                                        : static_cast<int64_t>(
                                              static_cast<int32_t>(integer)));
          const long double value =
              std::ldexp(integer_value, -static_cast<int>(fbits));
          if (elem_bits == 64) {
            const double d = static_cast<double>(value);
            std::memcpy(output + lane * 8u, &d, sizeof(d));
          } else {
            const float f = static_cast<float>(value);
            std::memcpy(output + lane * 4u, &f, sizeof(f));
          }
        }
      }
      if (fixed_to_int) SetFpFlags(context_, raised);
      // AArch64 规定写 V 低 64 位会清零高 64 位（Q=0/标量），必须整 16 字节写回，
      // 否则高 64 位残留旧值，后续 128-bit 运算会读到脏 lane。
      std::memcpy(context_.vector[destination], output, 16);
      context_.pc += 4;
      *handled = true;
      return true;
    }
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
  return true;
}

} // namespace nestvm::nativevm
