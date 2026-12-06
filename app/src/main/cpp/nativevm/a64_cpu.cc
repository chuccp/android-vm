#include "nativevm/a64_cpu.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include "nativevm/guest_native_types.h"

namespace dexvm::nativevm {
namespace {

constexpr int kRegSp = 31;

uint64_t SignExtend(uint64_t value, unsigned bits) {
  const uint64_t sign = 1ULL << (bits - 1);
  const uint64_t mask = (1ULL << bits) - 1;
  value &= mask;
  return (value ^ sign) - sign;
}

uint64_t WidthMask(unsigned bits) {
  return bits >= 64 ? std::numeric_limits<uint64_t>::max()
                    : ((1ULL << bits) - 1);
}

uint64_t RotateRightWidth(uint64_t value, unsigned rotation, unsigned bits) {
  const uint64_t mask = WidthMask(bits);
  value &= mask;
  rotation &= bits - 1;
  if (rotation == 0) return value;
  return ((value >> rotation) | (value << (bits - rotation))) & mask;
}

unsigned LeadingZeroCount(uint64_t value, unsigned bits) {
  if (bits == 32) value &= 0xFFFFFFFFu;
  unsigned count = 0;
  for (unsigned bit = bits; bit != 0; --bit) {
    if ((value & (uint64_t{1} << (bit - 1))) != 0) break;
    ++count;
  }
  return count;
}

bool DecodeLogicalImmediate(uint32_t n, uint32_t immr, uint32_t imms,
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
  uint64_t element =
      s + 1 >= 64 ? std::numeric_limits<uint64_t>::max() : (1ULL << (s + 1)) - 1;
  element = RotateRightWidth(element, r, element_bits);
  uint64_t result = 0;
  for (unsigned offset = 0; offset < bits; offset += element_bits) {
    result |= element << offset;
  }
  *out = result & WidthMask(bits);
  return true;
}

bool Is64(uint32_t instruction) {
  return (instruction & 0x80000000u) != 0;
}

uint64_t ExpandFpImmediate(uint32_t imm8, bool double_precision) {
  const uint64_t sign = (imm8 >> 7) & 1u;
  const uint64_t exponent_high = (~(imm8 >> 6)) & 1u;
  const uint64_t repeated = (imm8 >> 6) & 1u;
  const uint64_t exponent_mid = (imm8 >> 4) & 0x3u;
  const uint64_t fraction = static_cast<uint64_t>(imm8 & 0xFu) << 48;
  if (double_precision) {
    const uint64_t exponent = (exponent_high << 10) |
                              (repeated ? 0xFFull << 2 : 0) |
                              exponent_mid;
    return (sign << 63) | (exponent << 52) | fraction;
  }
  const uint64_t exponent = (exponent_high << 7) |
                            (repeated ? 0x1Full << 2 : 0) |
                            exponent_mid;
  return ((sign << 31) | (exponent << 23) | (fraction >> 29)) &
         0xFFFFFFFFu;
}

double ReadScalarDouble(const A64ThreadContext& context, int reg) {
  double value = 0;
  std::memcpy(&value, context.vector[reg], sizeof(value));
  return value;
}

float ReadScalarFloat(const A64ThreadContext& context, int reg) {
  float value = 0;
  std::memcpy(&value, context.vector[reg], sizeof(value));
  return value;
}

void WriteScalarDouble(A64ThreadContext& context, int reg, double value) {
  std::memcpy(context.vector[reg], &value, sizeof(value));
}

void WriteScalarFloat(A64ThreadContext& context, int reg, float value) {
  std::memcpy(context.vector[reg], &value, sizeof(value));
}

}  // namespace

A64Cpu::A64Cpu(GuestAddressSpace& address_space, A64ThreadContext& context,
               ExternalCall external_call)
    : address_space_(address_space), context_(context),
      external_call_(std::move(external_call)) {}

bool A64Cpu::SetStack(uintptr_t stack_base, size_t stack_size, std::string* error) {
  if (stack_size < 4096 ||
      !address_space_.IsWritable(stack_base, stack_size)) {
    if (error != nullptr) *error = "nativevm: invalid guest stack";
    return false;
  }
  context_.stack_top = stack_base + stack_size;
  context_.sp = context_.stack_top & ~uint64_t{15};
  context_.tpidr_el0 = stack_base + 0x100;
  return true;
}

uint64_t A64Cpu::ReadX(int index) const {
  if (index == kRegSp) return context_.sp;
  if (index < 0 || index >= 31) return 0;
  return context_.x[index];
}

float A64Cpu::ReadFloat(int index) const {
  if (index < 0 || index >= 32) return 0.0f;
  float value = 0.0f;
  std::memcpy(&value, context_.vector[index], sizeof(value));
  return value;
}

double A64Cpu::ReadDouble(int index) const {
  if (index < 0 || index >= 32) return 0.0;
  double value = 0.0;
  std::memcpy(&value, context_.vector[index], sizeof(value));
  return value;
}

void A64Cpu::SetFloatReturn(float value) {
  std::memcpy(context_.vector[0], &value, sizeof(value));
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  WriteW(0, bits);
}

void A64Cpu::SetDoubleReturn(double value) {
  std::memcpy(context_.vector[0], &value, sizeof(value));
  uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  WriteX(0, bits);
}

uint64_t A64Cpu::ReadZ(int index) const {
  return index == kRegSp ? 0 : ReadX(index);
}

uint64_t A64Cpu::ReadSp() const {
  return context_.sp;
}

void A64Cpu::WriteX(int index, uint64_t value) {
  if (index == kRegSp) {
    context_.sp = value;
    return;
  }
  if (index >= 0 && index < 31) context_.x[index] = value;
}

void A64Cpu::WriteW(int index, uint32_t value) {
  WriteX(index, value);
}

void A64Cpu::WriteZ(int index, uint64_t value, bool width64) {
  if (index == kRegSp) return;
  if (width64) {
    WriteX(index, value);
  } else {
    WriteW(index, static_cast<uint32_t>(value));
  }
}

void A64Cpu::WriteSp(uint64_t value) {
  context_.sp = value;
}

void A64Cpu::SetNzcv(bool negative, bool zero, bool carry, bool overflow) {
  context_.nzcv = (negative ? 8u : 0u) | (zero ? 4u : 0u) | (carry ? 2u : 0u) |
          (overflow ? 1u : 0u);
}

bool A64Cpu::ConditionHolds(uint32_t condition) const {
  const bool n = (context_.nzcv & 8u) != 0;
  const bool z = (context_.nzcv & 4u) != 0;
  const bool c = (context_.nzcv & 2u) != 0;
  const bool v = (context_.nzcv & 1u) != 0;
  bool base = false;
  switch (condition >> 1) {
    case 0:
      base = z;
      break;
    case 1:
      base = c;
      break;
    case 2:
      base = n;
      break;
    case 3:
      base = v;
      break;
    case 4:
      base = c && !z;
      break;
    case 5:
      base = n == v;
      break;
    case 6:
      base = n == v && !z;
      break;
    case 7:
      base = true;
      break;
    default:
      break;
  }
  return (condition & 1u) != 0 ? !base : base;
}

bool A64Cpu::HandleExternal(uint64_t token, std::string* error) {
  if (!external_call_ || !external_call_(token, *this, error)) {
    if (error != nullptr && error->empty()) {
      *error = "nativevm: external call failed";
    }
    return false;
  }
  if (termination_requested_) {
    context_.pc = kReturnSentinel;
    WriteX(0, requested_return_value_);
    return true;
  }
  context_.pc = ReadX(30);
  return true;
}

bool A64Cpu::PollCancellation() {
  if (termination_requested_ || !cancellation_check_ ||
      !cancellation_check_()) {
    return false;
  }
  RequestCancellation();
  context_.pc = kReturnSentinel;
  return true;
}

bool A64Cpu::MemoryFault(uint64_t address, const char* operation,
                         std::string* error) {
  fault_kind_ = A64FaultKind::kSegv;
  fault_address_ = address;
  if (error != nullptr) {
    *error = "nativevm: " + std::string(operation) +
             " fault address=0x" + std::to_string(address);
  }
  return false;
}

bool A64Cpu::AccessVector(uint64_t address, int reg, size_t size, bool load,
                          std::string* error) {
  if (reg < 0 || reg >= 32 || size > sizeof(context_.vector[reg])) {
    if (error != nullptr) *error = "nativevm: invalid SIMD register access";
    return false;
  }
  if (load) {
    if (address_space_.Read(address, context_.vector[reg], size)) return true;
    return MemoryFault(address, "SIMD load", error);
  }
  if (address_space_.Write(address, context_.vector[reg], size)) return true;
  return MemoryFault(address, "SIMD store", error);
}

bool A64Cpu::ReadMemoryValue(uint64_t address, size_t size, uint64_t* value,
                             const char* operation, std::string* error) {
  if (value == nullptr || (size != 1 && size != 2 && size != 4 && size != 8)) {
    if (error != nullptr) *error = "nativevm: invalid atomic access size";
    return false;
  }
  *value = 0;
  if (!address_space_.Read(address, value, size)) {
    return MemoryFault(address, operation, error);
  }
  return true;
}

bool A64Cpu::WriteMemoryValue(uint64_t address, size_t size, uint64_t value,
                              const char* operation, std::string* error) {
  if (size != 1 && size != 2 && size != 4 && size != 8) {
    if (error != nullptr) *error = "nativevm: invalid atomic access size";
    return false;
  }
  if (!address_space_.Write(address, &value, size)) {
    return MemoryFault(address, operation, error);
  }
  return true;
}

void A64Cpu::ClearExclusiveMonitor() {
  exclusive_address_ = 0;
  exclusive_epoch_ = 0;
  exclusive_size_ = 0;
  exclusive_value_ = 0;
  exclusive_value_2_ = 0;
  exclusive_pair_ = false;
}

bool A64Cpu::Step(std::string* error) {
  fault_kind_ = A64FaultKind::kNone;
  fault_address_ = 0;
  if (boundary_check_ && !boundary_check_(*this, error)) return false;
  if (PollCancellation()) return true;
  uint32_t instruction = 0;
  if (!address_space_.ReadU32(context_.pc, &instruction)) {
    if (context_.pc >= kExternalThunkBase && context_.pc < kReturnSentinel) {
      return HandleExternal(context_.pc, error);
    }
    fault_kind_ = A64FaultKind::kSegv;
    fault_address_ = context_.pc;
    if (error != nullptr) {
      *error = "nativevm: instruction fetch outside guest memory at 0x" +
               std::to_string(context_.pc);
    }
    return false;
  }
  const uint64_t current_pc = context_.pc;
  static const bool trace = std::getenv("DEXVM_A64_TRACE") != nullptr;
  if (trace) {
    std::fprintf(stderr,
                 "A64 pc=0x%llx sp=0x%llx x0=0x%llx x30=0x%llx "
                 "nzcv=0x%x insn=0x%08x\n",
                 static_cast<unsigned long long>(context_.pc),
                 static_cast<unsigned long long>(context_.sp),
                 static_cast<unsigned long long>(ReadX(0)),
                 static_cast<unsigned long long>(ReadX(30)), context_.nzcv,
                 instruction);
  }

  if ((instruction & 0xFFE0001Fu) == 0xD4000001u) {
    if (!syscall_handler_ || !syscall_handler_(*this, error)) {
      if (error != nullptr && error->empty()) {
        *error = "nativevm: Guest SVC syscall failed";
      }
      return false;
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFE0001Fu) == 0xD4200000u) {
    fault_kind_ = A64FaultKind::kTrap;
    fault_address_ = current_pc;
    if (error != nullptr) {
      *error = "nativevm: Guest BRK at 0x" + std::to_string(current_pc);
    }
    return false;
  }
  if ((instruction & 0xFFFFF01Fu) == 0xD503201Fu ||
      instruction == 0xD503245Fu ||
      instruction == 0xD503233Fu || instruction == 0xD50323BFu ||
      instruction == 0xD503237Fu || instruction == 0xD50323FFu) {
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD53BD040u) {
    WriteX(static_cast<int>(instruction & 0x1Fu), context_.tpidr_el0);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD53B0020u) {
    // CTR_EL0: 16-byte I/D cache lines, without IDC/DIC shortcuts.
    WriteX(static_cast<int>(instruction & 0x1Fu), 0x8444u);
    context_.pc += 4;
    return true;
  }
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
    return true;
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
      return false;
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t fp_scalar_opcode = instruction & 0xFF20FC00u;
  if (fp_scalar_opcode >= 0x1E200800u &&
      fp_scalar_opcode <= 0x1E207800u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int operation = static_cast<int>((instruction >> 12) & 0x7u);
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
        case 6:
          result = std::isnan(a) || std::isnan(b) ? a + b : std::fmax(a, b);
          break;
        case 5:
        case 7:
          result = std::isnan(a) || std::isnan(b) ? a + b : std::fmin(a, b);
          break;
        default:
          break;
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
        case 6:
          result = std::isnan(a) || std::isnan(b) ? a + b : std::fmax(a, b);
          break;
        case 5:
        case 7:
          result = std::isnan(a) || std::isnan(b) ? a + b : std::fmin(a, b);
          break;
        default:
          break;
      }
      WriteScalarFloat(context_, destination, result);
    }
    context_.pc += 4;
    return true;
  }
  if (fp_scalar_opcode == 0x1E20C000u ||
      fp_scalar_opcode == 0x1E204000u ||
      fp_scalar_opcode == 0x1E21C000u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const size_t width = double_precision ? sizeof(double) : sizeof(float);
    if (fp_scalar_opcode == 0x1E20C000u) {
      std::memcpy(context_.vector[destination], context_.vector[source], width);
      if (double_precision) {
        context_.vector[destination][7] &= 0x7F;
      } else {
        context_.vector[destination][3] &= 0x7F;
      }
    } else if (fp_scalar_opcode == 0x1E204000u) {
      std::memcpy(context_.vector[destination], context_.vector[source], width);
      if (double_precision) {
        context_.vector[destination][7] ^= 0x80;
      } else {
        context_.vector[destination][3] ^= 0x80;
      }
    } else if (double_precision) {
      WriteScalarDouble(context_, destination,
                        std::sqrt(ReadScalarDouble(context_, source)));
    } else {
      WriteScalarFloat(context_, destination,
                       std::sqrt(ReadScalarFloat(context_, source)));
    }
    context_.pc += 4;
    return true;
  }
  if (fp_scalar_opcode == 0x1E202000u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const bool unordered =
        double_precision
            ? std::isnan(ReadScalarDouble(context_, left)) ||
                  std::isnan(ReadScalarDouble(context_, right))
            : std::isnan(ReadScalarFloat(context_, left)) ||
                  std::isnan(ReadScalarFloat(context_, right));
    if (unordered) {
      SetNzcv(false, false, true, true);
    } else {
      const bool equal =
          double_precision
              ? ReadScalarDouble(context_, left) ==
                    ReadScalarDouble(context_, right)
              : ReadScalarFloat(context_, left) ==
                    ReadScalarFloat(context_, right);
      const bool less =
          double_precision
              ? ReadScalarDouble(context_, left) <
                    ReadScalarDouble(context_, right)
              : ReadScalarFloat(context_, left) <
                    ReadScalarFloat(context_, right);
      SetNzcv(less, equal, !less, false);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFF200000u) == 0x1F000000u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const bool negate_product = (instruction & 0x00200000u) != 0;
    const bool subtract = (instruction & 0x00008000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int addend = static_cast<int>((instruction >> 10) & 0x1Fu);
    if (double_precision) {
      const double a = ReadScalarDouble(context_, left);
      const double b = negate_product ? -ReadScalarDouble(context_, right)
                                      : ReadScalarDouble(context_, right);
      const double c = subtract ? -ReadScalarDouble(context_, addend)
                                : ReadScalarDouble(context_, addend);
      WriteScalarDouble(context_, destination, std::fma(a, b, c));
    } else {
      const float a = ReadScalarFloat(context_, left);
      const float b = negate_product ? -ReadScalarFloat(context_, right)
                                     : ReadScalarFloat(context_, right);
      const float c = subtract ? -ReadScalarFloat(context_, addend)
                               : ReadScalarFloat(context_, addend);
      WriteScalarFloat(context_, destination, std::fma(a, b, c));
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_three_same = instruction & 0xBF20FC00u;
  if (vector_three_same == 0x0E208400u ||
      vector_three_same == 0x2E208400u) {
    const bool subtract = vector_three_same == 0x2E208400u;
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      const uint64_t value =
          (subtract ? a - b : a + b) & WidthMask(element_size * 8);
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    return true;
  }
  if (vector_three_same == 0x0E209C00u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      const uint64_t value =
          (a * b) & WidthMask(element_size * 8);
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_logical = instruction & 0xBFE0FC00u;
  if (vector_logical == 0x0E201C00u ||
      vector_logical == 0x0EA01C00u ||
      vector_logical == 0x0E601C00u ||
      vector_logical == 0x2E201C00u ||
      vector_logical == 0x2E601C00u) {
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
      } else {
        value = (a & b) | (context_.vector[destination][index] & ~b);
      }
      context_.vector[destination][index] = value;
    }
    context_.pc += 4;
    return true;
  }
  if (vector_three_same == 0x2E208C00u ||
      vector_three_same == 0x0E203400u ||
      vector_three_same == 0x2E203400u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    const unsigned bits = 8u << size;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      bool match = false;
      if (vector_three_same == 0x2E208C00u) {
        match = a == b;
      } else if (vector_three_same == 0x0E203400u) {
        const int64_t signed_a =
            static_cast<int64_t>(SignExtend(a, bits));
        const int64_t signed_b =
            static_cast<int64_t>(SignExtend(b, bits));
        match = signed_a > signed_b;
      } else {
        match = a > b;
      }
      const uint64_t value = match ? WidthMask(bits) : 0;
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    return true;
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
    return true;
  }
  const uint32_t vector_permute = instruction & 0xBFE0FC00u;
  if (vector_permute == 0x0E001800u ||
      vector_permute == 0x0E003800u ||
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
    return true;
  }
  if ((instruction & 0xBFF8FC00u) == 0x2E004000u) {
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const unsigned byte_offset = (instruction >> 11) & 0xFu;
    if (byte_offset >= vector_size) {
      if (error != nullptr) *error = "nativevm: invalid SIMD EXT offset";
      return false;
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t index = 0; index < vector_size; ++index) {
      const size_t source_index = index + byte_offset;
      output[index] =
          source_index < vector_size
              ? context_.vector[left][source_index]
              : context_.vector[right][source_index - vector_size];
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    return true;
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
    return true;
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
    return true;
  }
  if ((instruction & 0xBFE0FC00u) == 0x0E000C00u) {
    const unsigned immediate = (instruction >> 16) & 0x1Fu;
    const size_t element_size =
        static_cast<size_t>(immediate & (~immediate + 1));
    if (element_size != 1 && element_size != 2 && element_size != 4 &&
        element_size != 8) {
      if (error != nullptr) *error = "nativevm: invalid SIMD DUP immediate";
      return false;
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint64_t value = element_size == 8
                               ? ReadZ(source)
                               : static_cast<uint32_t>(ReadZ(source));
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    for (size_t offset = 0; offset < vector_size;
         offset += element_size) {
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFC00000u) == 0x3DC00000u ||
      (instruction & 0xFFC00000u) == 0x3D800000u) {
    const bool load = (instruction & 0x00400000u) != 0;
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int vector_register = static_cast<int>(instruction & 0x1Fu);
    const uint64_t offset = ((instruction >> 10) & 0xFFFu) * 16u;
    const uint64_t base = base_register == kRegSp
                              ? ReadSp()
                              : ReadZ(base_register);
    const uint64_t address = base + offset;
    if (load) {
      if (!address_space_.Read(address, context_.vector[vector_register], 16)) {
        return MemoryFault(address, "SIMD load", error);
      }
    } else if (!address_space_.Write(address, context_.vector[vector_register],
                                     16)) {
      return MemoryFault(address, "SIMD store", error);
    }
    context_.pc += 4;
    return true;
  }
  if (instruction == 0xD5033B9Fu ||
      instruction == 0xD5033FDFu) {
    // Guest cache barriers are host no-ops; fetches always go through
    // GuestAddressSpace and JIT caches use code epochs.
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7B20u) {
    // DC CVAU: the interpreter has no data cache to clean.
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7520u) {
    const uint64_t address =
        ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    std::string ignored;
    address_space_.InvalidateCode(address, address + 64, &ignored);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD65F0000u) {
    context_.pc = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD61F0000u) {
    context_.pc = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD63F0000u) {
    const uint64_t target = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    WriteX(30, context_.pc + 4);
    context_.pc = target;
    return true;
  }
  if ((instruction & 0x7C000000u) == 0x14000000u) {
    const bool link = (instruction & 0x80000000u) != 0;
    const int64_t offset = SignExtend(instruction & 0x03FFFFFFu, 26) << 2;
    if (link) WriteX(30, context_.pc + 4);
    context_.pc = static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset);
    return true;
  }
  if ((instruction & 0xFF000010u) == 0x54000000u) {
    const uint32_t condition = instruction & 0xFu;
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    context_.pc = ConditionHolds(condition)
              ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
              : context_.pc + 4;
    return true;
  }
  if ((instruction & 0x7E000000u) == 0x34000000u) {
    const bool width64 = Is64(instruction);
    const bool not_zero = (instruction & 0x01000000u) != 0;
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const uint64_t value = width64 ? ReadZ(rt) : static_cast<uint32_t>(ReadZ(rt));
    const bool zero = value == 0;
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    const bool take = not_zero ? !zero : zero;
    context_.pc = take ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
               : context_.pc + 4;
    return true;
  }
  if ((instruction & 0x7E000000u) == 0x36000000u) {
    const bool not_zero = (instruction & 0x01000000u) != 0;
    const unsigned bit =
        static_cast<unsigned>(((instruction >> 26) & 0x20u) |
                              ((instruction >> 19) & 0x1Fu));
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const bool set = ((ReadZ(rt) >> bit) & 1u) != 0;
    const int64_t offset = SignExtend((instruction >> 5) & 0x3FFFu, 14) << 2;
    const bool take = not_zero ? set : !set;
    context_.pc = take ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
               : context_.pc + 4;
    return true;
  }
  if ((instruction & 0x1F000000u) == 0x10000000u) {
    const bool page = (instruction & 0x80000000u) != 0;
    const uint64_t immlo = (instruction >> 29) & 0x3u;
    const uint64_t immhi = (instruction >> 5) & 0x7FFFFu;
    const int64_t immediate = static_cast<int64_t>((immhi << 2) | immlo);
    const uint64_t base = page ? (context_.pc & ~uint64_t{0xFFF}) : context_.pc;
    const uint64_t delta = page ? static_cast<uint64_t>(SignExtend(immediate, 21) << 12)
                                : static_cast<uint64_t>(SignExtend(immediate, 21));
    WriteX(static_cast<int>(instruction & 0x1Fu), base + delta);
    context_.pc += 4;
    return true;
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
      return true;
    }
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t right = conditional_immediate
                               ? ((instruction >> 16) & 0x1Fu)
                               : (ReadZ(static_cast<int>((instruction >> 16) &
                                                         0x1Fu)) &
                                  mask);
    const uint64_t result =
        subtract ? (left - right) & mask : (left + right) & mask;
    const bool carry = subtract ? left >= right : result < left;
    const uint64_t sign_bit = 1ULL << (bits - 1);
    const bool overflow =
        subtract
            ? ((left ^ right) & (left ^ result) & sign_bit) != 0
            : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
    SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1F000000u) == 0x11000000u) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const int shift = static_cast<int>((instruction >> 22) & 0x3u);
    const uint64_t immediate =
        static_cast<uint64_t>((instruction >> 10) & 0xFFFu) << (shift == 1 ? 12 : 0);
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
      const bool overflow = subtract
                                ? ((left ^ right) & (left ^ result) & sign_bit) != 0
                                : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
      SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    }
    if (!set_flags && rd == kRegSp) {
      WriteSp(result);
    } else {
      WriteZ(rd, result, width64);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1FE00000u) == 0x1A800000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(width);
    const int condition = static_cast<int>((instruction >> 12) & 0xFu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int operation =
        static_cast<int>(((instruction >> 30) & 0x1u) << 1 |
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
    return true;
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
      right = amount == 0 ? right
                          : ((right >> amount) |
                             (right << ((bits - amount) & (bits - 1))));
      right &= mask;
    }
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t result =
        subtract ? (left - right) & mask : (left + right) & mask;
    if (set_flags) {
      const bool carry = subtract ? left >= right : result < left;
      const uint64_t sign_bit = 1ULL << (bits - 1);
      const bool overflow = subtract
                                ? ((left ^ right) & (left ^ result) & sign_bit) != 0
                                : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
      SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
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
    return true;
  }
  if ((instruction & 0x7FE0FC00u) == 0x1B407C00u ||
      (instruction & 0x7FE0FC00u) == 0x1BC07C00u) {
    const bool unsigned_multiply =
        (instruction & 0x7FE0FC00u) == 0x1BC07C00u;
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
      result = static_cast<uint64_t>(
          static_cast<unsigned __int128>(product) >> 64);
    }
    WriteX(rd, result);
    context_.pc += 4;
    return true;
  }
  const uint32_t long_multiply_class = instruction & 0x7FE08000u;
  if (long_multiply_class == 0x1B200000u ||
      long_multiply_class == 0x1BA00000u) {
    const bool subtract = (instruction & 0x00008000u) != 0;
    const bool unsigned_multiply = long_multiply_class == 0x1BA00000u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int ra = static_cast<int>((instruction >> 10) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int64_t left = unsigned_multiply
                             ? static_cast<int64_t>(ReadZ(rn) & 0xFFFFFFFFu)
                             : static_cast<int64_t>(
                                   static_cast<int32_t>(ReadZ(rn) & 0xFFFFFFFFu));
    const int64_t right = unsigned_multiply
                              ? static_cast<int64_t>(ReadZ(rm) & 0xFFFFFFFFu)
                              : static_cast<int64_t>(
                                    static_cast<int32_t>(ReadZ(rm) & 0xFFFFFFFFu));
    const uint64_t accumulator = ReadZ(ra);
    const uint64_t product = static_cast<uint64_t>(left * right);
    WriteX(rd, subtract ? accumulator - product : accumulator + product);
    context_.pc += 4;
    return true;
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
        if (signed_divide && signed_numerator == std::numeric_limits<int64_t>::min() &&
            signed_divisor == -1) {
          result = static_cast<uint64_t>(signed_numerator);
        } else {
          result = signed_divide
                       ? static_cast<uint64_t>(signed_numerator / signed_divisor)
                       : ReadZ(rn) / divisor;
        }
      }
    } else {
      const uint32_t divisor = static_cast<uint32_t>(ReadZ(rm));
      if (divisor != 0) {
        const int32_t signed_numerator = static_cast<int32_t>(ReadZ(rn));
        const int32_t signed_divisor = static_cast<int32_t>(divisor);
        if (signed_divide && signed_numerator == std::numeric_limits<int32_t>::min() &&
            signed_divisor == -1) {
          result = static_cast<uint32_t>(signed_numerator);
        } else {
          result = signed_divide
                       ? static_cast<uint32_t>(signed_numerator / signed_divisor)
                       : static_cast<uint32_t>(ReadZ(rn)) / divisor;
        }
      }
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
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
      right = amount == 0 ? right
                          : ((right >> amount) |
                             (right << ((bits - amount) & (bits - 1))));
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
    return true;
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
      return false;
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
    return true;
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
    return true;
  }
  if ((instruction & 0xFFFFFC00u) == 0x93407C00u) {
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    WriteX(rd, static_cast<uint64_t>(
                   static_cast<int64_t>(static_cast<int32_t>(ReadZ(rn)))));
    context_.pc += 4;
    return true;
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
      return true;
    }
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t right = immediate & mask;
    const uint64_t result =
        add ? (left + right) & mask : (left - right) & mask;
    const bool carry = add ? result < left : left >= right;
    const uint64_t sign_bit = 1ULL << (bits - 1);
    const bool overflow =
        add ? (((~(left ^ right)) & (left ^ result) & sign_bit) != 0)
            : (((left ^ right) & (left ^ result) & sign_bit) != 0);
    SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    context_.pc += 4;
    return true;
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
      result = (source_value >> immr) &
               (field_width == 64 ? UINT64_MAX
                                  : ((uint64_t{1} << field_width) - 1));
    } else {
      const unsigned field_width = imms + 1;
      const uint64_t field =
          source_value &
          (field_width == 64 ? UINT64_MAX : ((uint64_t{1} << field_width) - 1));
      result = field << (width - immr);
    }
    WriteZ(destination, result, width64);
    context_.pc += 4;
    return true;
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
      const uint64_t field =
          (source_value >> immr) & WidthMask(field_width);
      result = static_cast<uint64_t>(
          SignExtend(field, field_width));
    } else {
      const unsigned field_width = imms + 1;
      const uint64_t field = source_value & WidthMask(field_width);
      const uint64_t signed_field = static_cast<uint64_t>(
          SignExtend(field, field_width));
      result = signed_field << (width - immr);
      const uint64_t destination_mask = WidthMask(width - immr);
      result |= ReadZ(destination) & destination_mask;
    }
    WriteZ(destination, result, width64);
    context_.pc += 4;
    return true;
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
      case 0: {  // RBIT
        for (unsigned bit = 0; bit < bits; ++bit) {
          if ((input & (uint64_t{1} << bit)) != 0) {
            result |= uint64_t{1} << (bits - 1 - bit);
          }
        }
        break;
      }
      case 1: {  // REV16
        const uint64_t bytes = bits / 8;
        for (unsigned index = 0; index < bytes; ++index) {
          const unsigned source_byte =
              index ^ 1u;
          result |= ((input >> (source_byte * 8)) & 0xFFu)
                    << (index * 8);
        }
        break;
      }
      case 2: {  // REV32 (REV for 32-bit)
        if (!width64) {
          for (unsigned index = 0; index < 4; ++index) {
            result |= ((input >> (index * 8)) & 0xFFu)
                      << ((3 - index) * 8);
          }
        } else {
          const uint32_t low = static_cast<uint32_t>(input);
          const uint32_t high = static_cast<uint32_t>(input >> 32);
          const auto reverse = [](uint32_t value) {
            return ((value & 0x000000FFu) << 24) |
                   ((value & 0x0000FF00u) << 8) |
                   ((value & 0x00FF0000u) >> 8) |
                   ((value & 0xFF000000u) >> 24);
          };
          result = static_cast<uint64_t>(reverse(low)) << 32 |
                   reverse(high);
        }
        break;
      }
      case 3: {  // REV
        const unsigned bytes = bits / 8;
        for (unsigned index = 0; index < bytes; ++index) {
          result |= ((input >> (index * 8)) & 0xFFu)
                    << ((bytes - 1 - index) * 8);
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
        return false;
    }
    WriteZ(destination, result & mask, width64);
    context_.pc += 4;
    return true;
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
      const unsigned field_width = imms + 1;
      const unsigned lsb = (width - immr) & (width - 1);
      mask = (WidthMask(field_width) << lsb) & WidthMask(width);
      inserted = ((source_value & WidthMask(field_width)) << lsb) & mask;
    } else {
      const unsigned lsb = immr;
      const unsigned field_width = imms - immr + 1;
      mask = (WidthMask(field_width) << lsb) & WidthMask(width);
      inserted = ((source_value & WidthMask(field_width)) << lsb) & mask;
    }
    WriteZ(destination, (destination_value & ~mask) | inserted, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7FE0FC00u) == 0x1AC02000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(width);
    const unsigned operation = (instruction >> 10) & 0x3u;
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const unsigned amount =
        static_cast<unsigned>(ReadZ(right)) & (width - 1);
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
    return true;
  }
  if ((instruction & 0xFFFFFC00u) == 0x6F00E400u) {
    const int vd = static_cast<int>(instruction & 0x1Fu);
    std::memset(context_.vector[vd], 0, sizeof(context_.vector[vd]));
    context_.pc += 4;
    return true;
  }
  const uint32_t exclusive_pattern = instruction & 0x3F200C00u;
  const bool exclusive_non_pair = exclusive_pattern == 0x08000C00u;
  const bool exclusive_pair =
      (instruction & 0x3F000C00u) == 0x08000C00u &&
      (instruction & 0x00200000u) != 0 &&
      ((instruction >> 10) & 0x1Fu) != 0x1Fu;
  if (exclusive_non_pair || exclusive_pair) {
    const unsigned encoded_size = instruction >> 30;
    const bool pair = (instruction & 0x00200000u) != 0;
    const bool load = (instruction & 0x00400000u) != 0;
    if ((!pair && encoded_size < 2) || (pair && encoded_size != 2)) {
      if (error != nullptr) *error = "nativevm: unsupported exclusive size";
      return false;
    }
    const size_t size = pair ? sizeof(uint64_t) : (size_t{1} << encoded_size);
    const int status_register =
        static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register =
        static_cast<int>((instruction >> 5) & 0x1Fu);
    const int first_register = static_cast<int>(instruction & 0x1Fu);
    const int second_register =
        static_cast<int>((instruction >> 10) & 0x1Fu);
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if (load) {
      uint64_t first = 0;
      uint64_t second = 0;
      if (!ReadMemoryValue(address, size, &first, "exclusive load", error) ||
          (pair && !ReadMemoryValue(address + size, size, &second,
                                    "exclusive pair load", error))) {
        return false;
      }
      WriteZ(first_register, first, size == 8);
      if (pair) WriteX(second_register, second);
      exclusive_address_ = address;
      exclusive_epoch_ = address_space_.MemoryEpoch();
      exclusive_size_ = size;
      exclusive_value_ = first;
      exclusive_value_2_ = second;
      exclusive_pair_ = pair;
      context_.pc += 4;
      return true;
    }
    uint64_t first = ReadZ(first_register);
    uint64_t second = pair ? ReadZ(second_register) : 0;
    const bool reserved =
        exclusive_address_ == address && exclusive_size_ == size &&
        exclusive_pair_ == pair &&
        exclusive_epoch_ == address_space_.MemoryEpoch();
    uint32_t status = 1;
    if (reserved) {
      if (pair) {
        uint64_t current_first = 0;
        uint64_t current_second = 0;
        if (!ReadMemoryValue(address, size, &current_first,
                             "exclusive store", error) ||
            !ReadMemoryValue(address + size, size, &current_second,
                             "exclusive pair store", error)) {
          return false;
        }
        if (current_first == exclusive_value_ &&
            current_second == exclusive_value_2_) {
          status = 0;
          if (!WriteMemoryValue(address, size, first, "exclusive store",
                                error) ||
              !WriteMemoryValue(address + size, size, second,
                                "exclusive pair store", error)) {
            return false;
          }
        }
      } else {
        uint64_t current = 0;
        if (!ReadMemoryValue(address, size, &current, "exclusive store",
                             error)) {
          return false;
        }
        if (current == exclusive_value_) {
          status = 0;
          if (!WriteMemoryValue(address, size, first, "exclusive store",
                                error)) {
            return false;
          }
        }
      }
    }
    ClearExclusiveMonitor();
    WriteW(status_register, status);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200C00u) == 0x38200000u) {
    const unsigned encoded_size = instruction >> 30;
    const size_t size = size_t{1} << encoded_size;
    const int operand_register =
        static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register =
        static_cast<int>((instruction >> 5) & 0x1Fu);
    const int result_register = static_cast<int>(instruction & 0x1Fu);
    const unsigned operation = (instruction >> 12) & 0xFu;
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    uint64_t old = 0;
    if (!ReadMemoryValue(address, size, &old, "atomic memory operation",
                         error)) {
      return false;
    }
    const uint64_t mask = WidthMask(encoded_size * 8);
    const uint64_t operand = ReadZ(operand_register) & mask;
    uint64_t next = old;
    switch (operation) {
      case 0:
        next = old + operand;
        break;
      case 1:
        next = old & ~operand;
        break;
      case 2:
        next = old ^ operand;
        break;
      case 3:
        next = old | operand;
        break;
      case 4: {
        const int64_t left =
            static_cast<int64_t>(SignExtend(old, encoded_size * 8));
        const int64_t right =
            static_cast<int64_t>(SignExtend(operand, encoded_size * 8));
        next = static_cast<uint64_t>(left > right ? left : right);
        break;
      }
      case 5: {
        const int64_t left =
            static_cast<int64_t>(SignExtend(old, encoded_size * 8));
        const int64_t right =
            static_cast<int64_t>(SignExtend(operand, encoded_size * 8));
        next = static_cast<uint64_t>(left < right ? left : right);
        break;
      }
      case 6:
        next = old > operand ? old : operand;
        break;
      case 7:
        next = old < operand ? old : operand;
        break;
      case 8:
        next = operand;
        break;
      default:
        if (error != nullptr) {
          *error = "nativevm: unsupported atomic memory operation";
        }
        return false;
    }
    if (!WriteMemoryValue(address, size, next & mask, "atomic memory store",
                          error)) {
      return false;
    }
    WriteZ(result_register, old & mask, encoded_size == 3);
    ClearExclusiveMonitor();
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3F200C00u) == 0x08200C00u) {
    const unsigned encoded_size = instruction >> 30;
    if (encoded_size < 2) {
      if (error != nullptr) *error = "nativevm: unsupported compare-exchange size";
      return false;
    }
    const size_t size = size_t{1} << encoded_size;
    const int expected_register =
        static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register =
        static_cast<int>((instruction >> 5) & 0x1Fu);
    const int desired_register = static_cast<int>(instruction & 0x1Fu);
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    const uint64_t mask = WidthMask(encoded_size * 8);
    const uint64_t expected = ReadZ(expected_register) & mask;
    uint64_t old = 0;
    if (!ReadMemoryValue(address, size, &old, "compare-exchange load",
                         error)) {
      return false;
    }
    if (old == expected &&
        !WriteMemoryValue(address, size, ReadZ(desired_register) & mask,
                          "compare-exchange store", error)) {
      return false;
    }
    WriteZ(desired_register, old, encoded_size == 3);
    ClearExclusiveMonitor();
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3A000000u) == 0x28000000u) {
    const bool vector = (instruction & 0x04000000u) != 0;
    const uint32_t opc = (instruction >> 30) & 0x3u;
    const bool load = (instruction & 0x00400000u) != 0;
    const uint32_t index_mode = (instruction >> 23) & 0x3u;
    int64_t immediate = SignExtend((instruction >> 15) & 0x7Fu, 7);
    const unsigned element_size =
        vector ? (opc == 0 ? 4u : opc == 1 ? 8u : 16u)
               : (opc == 0 ? 4u : 8u);
    immediate *= element_size;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const int rt2 = static_cast<int>((instruction >> 10) & 0x1Fu);
    uint64_t base = rn == kRegSp ? ReadSp() : ReadZ(rn);
    const uint64_t address =
        index_mode == 2 || index_mode == 3
            ? static_cast<uint64_t>(static_cast<int64_t>(base) + immediate)
            : base;
    const uint64_t second = address + element_size;
    auto read_element = [&](uint64_t where, int reg) -> bool {
      if (vector) {
        return address_space_.Read(where, context_.vector[reg], element_size);
      }
      uint64_t value = 0;
      if (!address_space_.Read(where, &value, element_size)) return false;
      if (element_size == 4) {
        WriteW(reg, static_cast<uint32_t>(value));
      } else {
        WriteX(reg, value);
      }
      return true;
    };
    auto write_element = [&](uint64_t where, int reg) -> bool {
      if (vector) {
        return address_space_.Write(where, context_.vector[reg], element_size);
      }
      uint64_t value = element_size == 4 ? static_cast<uint32_t>(ReadZ(reg)) : ReadZ(reg);
      return address_space_.Write(where, &value, element_size);
    };
    if (load) {
      if (trace) {
        std::fprintf(stderr,
                     "PAIR load pc=0x%llx addr=0x%llx rt=%d/%llx rt2=%d/%llx size=%u\n",
                     static_cast<unsigned long long>(current_pc),
                     static_cast<unsigned long long>(address), rt,
                     static_cast<unsigned long long>(ReadZ(rt)), rt2,
                     static_cast<unsigned long long>(ReadZ(rt2)), element_size);
      }
      if (!read_element(address, rt)) {
        return MemoryFault(address, "pair load", error);
      }
      if (!read_element(second, rt2)) {
        return MemoryFault(second, "pair load", error);
      }
    } else {
      if (trace) {
        std::fprintf(stderr,
                     "PAIR store pc=0x%llx addr=0x%llx rt=%d/%llx rt2=%d/%llx size=%u\n",
                     static_cast<unsigned long long>(current_pc),
                     static_cast<unsigned long long>(address), rt,
                     static_cast<unsigned long long>(ReadZ(rt)), rt2,
                     static_cast<unsigned long long>(ReadZ(rt2)), element_size);
      }
      if (!write_element(address, rt)) {
        return MemoryFault(address, "pair store", error);
      }
      if (!write_element(second, rt2)) {
        return MemoryFault(second, "pair store", error);
      }
    }
    if (index_mode == 1 || index_mode == 3) {
      const uint64_t writeback =
          static_cast<uint64_t>(static_cast<int64_t>(base) + immediate);
      if (rn == kRegSp) {
        WriteSp(writeback);
      } else {
        WriteX(rn, writeback);
      }
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t scalar_memory_pattern =
      instruction & 0x3F200C00u;
  const unsigned scalar_memory_size = instruction >> 30;
  const unsigned scalar_memory_opc = (instruction >> 22) & 0x3u;
  if ((scalar_memory_size != 0 ||
       scalar_memory_opc >= 2) &&
      (scalar_memory_pattern == 0x3D000000u ||
       scalar_memory_pattern == 0x3C000000u)) {
    const unsigned opc = scalar_memory_opc;
    const bool quad = scalar_memory_size == 0 && opc >= 2;
    if (!quad && opc > 1) {
      if (error != nullptr) *error = "nativevm: unsupported SIMD load/store opc";
      return false;
    }
    const int reg = static_cast<int>(instruction & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint64_t base =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    const unsigned access_size = quad ? 16u : (1u << scalar_memory_size);
    const unsigned offset_scale = quad ? 1u : access_size;
    const unsigned index_mode = (instruction >> 10) & 0x3u;
    int64_t offset = 0;
    if (scalar_memory_pattern == 0x3D000000u) {
      offset = static_cast<int64_t>((instruction >> 10) & 0xFFFu) *
               offset_scale;
    } else {
      offset = SignExtend((instruction >> 12) & 0x1FFu, 9) * offset_scale;
    }
    const bool writeback =
        scalar_memory_pattern == 0x3C000000u &&
        (index_mode == 1 || index_mode == 3);
    const uint64_t address = static_cast<uint64_t>(
        static_cast<int64_t>(base) +
        (scalar_memory_pattern == 0x3D000000u || index_mode != 1 ? offset : 0));
    const bool load = quad ? opc == 3 : opc == 1;
    if (!AccessVector(address, reg, access_size, load, error)) {
      return false;
    }
    if (writeback) {
      const uint64_t updated =
          static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
      if (base_register == kRegSp) {
        WriteSp(updated);
      } else {
        WriteX(base_register, updated);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B000000u) == 0x39000000u) {
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    if (opc == 3) {
      if (error != nullptr) *error = "nativevm: unsupported load/store opc";
      return false;
    }
    const uint64_t offset =
        static_cast<uint64_t>((instruction >> 10) & 0xFFFu) << size;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    uint64_t address = rn == kRegSp ? ReadSp() : ReadZ(rn);
    address += offset;
    const bool load = opc != 0;
    const unsigned bits = 8u << size;
    if (load) {
      uint64_t value = 0;
      bool memory_ok = false;
      if (size == 0) {
        uint8_t v = 0;
        memory_ok = address_space_.ReadU8(address, &v);
        if (memory_ok) value = v;
      } else if (size == 1) {
        uint16_t v = 0;
        memory_ok = address_space_.ReadU16(address, &v);
        if (memory_ok) value = v;
      } else if (size == 2) {
        uint32_t v = 0;
        memory_ok = address_space_.ReadU32(address, &v);
        if (memory_ok) value = v;
      } else {
        memory_ok = address_space_.ReadU64(address, &value);
      }
      if (!memory_ok) {
        return MemoryFault(address, "load", error);
      }
      if (opc == 2) value = static_cast<uint64_t>(SignExtend(value, bits));
      WriteZ(rt, value, size == 3);
    } else {
      uint64_t value = ReadZ(rt);
      size_t bytes = 1u << size;
      if (!address_space_.Write(address, &value, bytes)) {
        return MemoryFault(address, "store", error);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200C00u) == 0x38200800u) {
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const unsigned option = (instruction >> 13) & 0x7u;
    const unsigned shift = (instruction >> 12) & 0x1u;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    uint64_t index = ReadZ(rm);
    if (option == 2) index = static_cast<uint64_t>(static_cast<int32_t>(index));
    if (option == 3) index &= 0xFFFFFFFFu;
    if (option > 3) {
      if (error != nullptr) *error = "nativevm: unsupported register offset extend";
      return false;
    }
    if (shift != 0) index <<= size;
    const uint64_t address =
        (rn == kRegSp ? ReadSp() : ReadZ(rn)) + index;
    const unsigned bits = 8u << size;
    if (opc != 0) {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, 1u << size)) {
        return MemoryFault(address, "register-offset load", error);
      }
      if (opc == 2) value = static_cast<uint64_t>(SignExtend(value, bits));
      WriteZ(rt, value, size == 3);
    } else {
      uint64_t value = ReadZ(rt);
      if (!address_space_.Write(address, &value, 1u << size)) {
        return MemoryFault(address, "register-offset store", error);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200000u) == 0x38000000u) {
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    if (opc == 3) {
      if (error != nullptr) *error = "nativevm: unsupported unscaled load/store";
      return false;
    }
    const int64_t offset = SignExtend((instruction >> 12) & 0x1FFu, 9);
    const unsigned index_mode = (instruction >> 10) & 0x3u;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const uint64_t base = rn == kRegSp ? ReadSp() : ReadZ(rn);
    const bool writeback = index_mode == 1 || index_mode == 3;
    const uint64_t address = static_cast<uint64_t>(
        static_cast<int64_t>(base) +
        (index_mode == 0 || index_mode == 2 || index_mode == 3 ? offset : 0));
    const unsigned bits = 8u << size;
    if (opc != 0) {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, 1u << size)) {
        return MemoryFault(address, "unscaled load", error);
      }
      if (opc == 2) value = static_cast<uint64_t>(SignExtend(value, bits));
      WriteZ(rt, value, size == 3);
    } else {
      uint64_t value = ReadZ(rt);
      if (!address_space_.Write(address, &value, 1u << size)) {
        return MemoryFault(address, "unscaled store", error);
      }
    }
    if (writeback) {
      const uint64_t updated =
          static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
      if (rn == kRegSp) {
        WriteSp(updated);
      } else {
        WriteX(rn, updated);
      }
    }
    context_.pc += 4;
    return true;
  }

  if (error != nullptr) {
    fault_kind_ = A64FaultKind::kIll;
    fault_address_ = current_pc;
    char text[96];
    std::snprintf(text, sizeof(text),
                  "nativevm: unsupported A64 instruction 0x%08x at 0x%llx",
                  instruction, static_cast<unsigned long long>(current_pc));
    *error = text;
  }
  return false;
}

A64CallResult A64Cpu::Call(uint64_t guest_pc, const std::vector<uint64_t>& arguments,
                           uint64_t max_steps) {
  A64CallResult result;
  termination_requested_ = false;
  requested_termination_ = A64CallTermination::kReturned;
  requested_return_value_ = 0;
  result.first_pc = guest_pc;
  result.last_pc = guest_pc;
  context_.pc = guest_pc;
  WriteX(30, kReturnSentinel);
  for (size_t i = 0; i < arguments.size() && i < 8; ++i) {
    WriteX(static_cast<int>(i), arguments[i]);
  }
  std::array<uint64_t, 256> recent_pcs{};
  std::array<uint32_t, 256> recent_instructions{};
  size_t recent_count = 0;
  for (uint64_t step = 0; step < max_steps; ++step) {
    result.steps = step + 1;
    result.last_pc = context_.pc;
    if (context_.pc == kReturnSentinel) {
      result.termination = requested_termination_;
      result.ok = termination_requested_
                      ? requested_termination_ != A64CallTermination::kCancelled
                      : true;
      result.value = requested_termination_ == A64CallTermination::kCancelled
                         ? std::numeric_limits<uint64_t>::max()
                         : ReadX(0);
      if (requested_termination_ == A64CallTermination::kExited) {
#if defined(__ANDROID__)
        __android_log_print(
            ANDROID_LOG_INFO, "DexVmA64Trace",
            "guest exited value=%llu pc=0x%llx sp=0x%llx lr=0x%llx",
            static_cast<unsigned long long>(result.value),
            static_cast<unsigned long long>(result.last_pc),
            static_cast<unsigned long long>(context_.sp),
            static_cast<unsigned long long>(ReadX(30)));
        if (result.value == 134) {
          const size_t available =
              std::min(recent_count, recent_pcs.size());
          const size_t first =
              (recent_count - available) % recent_pcs.size();
          for (size_t index = 0; index < available; ++index) {
            const size_t slot = (first + index) % recent_pcs.size();
            __android_log_print(
                ANDROID_LOG_INFO, "DexVmA64Trace",
                "pc=0x%llx insn=%08x",
                static_cast<unsigned long long>(recent_pcs[slot]),
                recent_instructions[slot]);
          }
        }
#endif
      }
      return result;
    }
    uint32_t traced_instruction = 0;
    const uint64_t traced_pc = context_.pc;
    if (address_space_.ReadU32(traced_pc, &traced_instruction)) {
      const size_t slot = recent_count % recent_pcs.size();
      recent_pcs[slot] = traced_pc;
      recent_instructions[slot] = traced_instruction;
      ++recent_count;
    }
    std::string error;
    if (!Step(&error)) {
      if (fault_kind_ != A64FaultKind::kNone && fault_handler_ &&
          fault_handler_(fault_kind_, *this, &error)) {
        continue;
      }
      result.error = std::move(error) + " (guest pc=0x" +
                     [&] {
                       char pc_text[32];
                       std::snprintf(pc_text, sizeof(pc_text), "%llx",
                                     static_cast<unsigned long long>(result.last_pc));
                       return std::string(pc_text);
                     }() +
                     ")";
      const size_t available = std::min(recent_count, recent_pcs.size());
      const size_t first = (recent_count - available) % recent_pcs.size();
      for (size_t index = 0; index < available; ++index) {
        const size_t slot = (first + index) % recent_pcs.size();
        char line[96];
        std::snprintf(line, sizeof(line), "pc=0x%llx insn=%08x",
                      static_cast<unsigned long long>(recent_pcs[slot]),
                      recent_instructions[slot]);
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_INFO, "DexVmA64Trace", "%s", line);
#else
        std::fprintf(stderr, "A64TRACE %s\n", line);
#endif
      }
      return result;
    }
  }
  result.error = "nativevm: instruction step limit exceeded";
#if defined(__ANDROID__)
  __android_log_print(
      ANDROID_LOG_INFO, "DexVmA64Trace",
      "step limit exceeded pc=0x%llx sp=0x%llx lr=0x%llx",
      static_cast<unsigned long long>(result.last_pc),
      static_cast<unsigned long long>(context_.sp),
      static_cast<unsigned long long>(ReadX(30)));
  const size_t available = std::min(recent_count, recent_pcs.size());
  const size_t first = (recent_count - available) % recent_pcs.size();
  for (size_t index = 0; index < available; ++index) {
    const size_t slot = (first + index) % recent_pcs.size();
    __android_log_print(
        ANDROID_LOG_INFO, "DexVmA64Trace", "pc=0x%llx insn=%08x",
        static_cast<unsigned long long>(recent_pcs[slot]),
        recent_instructions[slot]);
  }
#endif
  return result;
}

A64CallResult A64Cpu::CallNested(uint64_t guest_pc,
                                 const std::vector<uint64_t>& arguments,
                                 uint64_t max_steps) {
  const A64ThreadContext saved_context = context_;
  const bool saved_termination_requested = termination_requested_;
  const A64CallTermination saved_termination = requested_termination_;
  const uint64_t saved_return_value = requested_return_value_;
  A64CallResult result = Call(guest_pc, arguments, max_steps);
  context_ = saved_context;
  termination_requested_ = saved_termination_requested;
  requested_termination_ = saved_termination;
  requested_return_value_ = saved_return_value;
  return result;
}

}  // namespace dexvm::nativevm
