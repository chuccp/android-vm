#include "nativevm/a64_cpu.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <unistd.h>

namespace nestvm::nativevm {
namespace {

constexpr int kRegSp = 31;

}  // namespace

bool A64Cpu::MemoryFault(uint64_t address, const char* operation,
                         std::string* error) {
  return Fault(A64FaultKind::kSegv, address, operation, error);
}

bool A64Cpu::Fault(A64FaultKind kind, uint64_t address, const char* operation,
                   std::string* error) {
  fault_kind_ = kind;
  fault_address_ = address;
#if defined(__ANDROID__)
  {
    static std::atomic<uint32_t> fault_log_count{0};
    const uint32_t seq = fault_log_count.fetch_add(1, std::memory_order_relaxed);
    if (seq < 96) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmFault",
                          "kind=%d addr=0x%llx op=%s pc=0x%llx tid=%d seq=%u",
                          static_cast<int>(kind),
                          static_cast<unsigned long long>(address),
                          operation != nullptr ? operation : "?",
                          static_cast<unsigned long long>(context_.pc),
                          static_cast<int>(::gettid()), seq);
    }
  }
#endif
  if (error != nullptr) {
    // 此前把十进制 std::to_string 直接拼在 "0x" 后（看着像十六进制实则十进制），
    // 且非法指令/FP 异常路径传入的是 current_pc 而非地址，日志很误导。
    char suffix[48] = {};
    if (kind == A64FaultKind::kSegv || kind == A64FaultKind::kAlignment) {
      std::snprintf(suffix, sizeof(suffix), " fault address=0x%llx",
                    static_cast<unsigned long long>(address));
    } else {
      std::snprintf(suffix, sizeof(suffix), " at pc=0x%llx",
                    static_cast<unsigned long long>(address));
    }
    *error = "nativevm: " + std::string(operation) + suffix;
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
#if defined(__ANDROID__)
  if (size == 8 && (value == 0xbc600 || (value & 0xffff000000000000ULL) == 0xdec0000000000000ULL)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmWatch",
                        "wmv pc=0x%llx addr=0x%llx val=0x%llx",
                        (unsigned long long)context_.pc,
                        (unsigned long long)address,
                        (unsigned long long)value);
  }
#endif
  if (!address_space_.Write(address, &value, size)) {
    return MemoryFault(address, operation, error);
  }
  return true;
}

bool A64Cpu::ExecuteStructureLoadStore(uint32_t instruction,
                                       uint64_t current_pc,
                                       std::string* error) {
  const unsigned opcode = (instruction >> 12) & 0xFu;
  unsigned register_count = 0;
  bool interleaved = false;
  switch (opcode) {
  case 0x2:
  case 0x6:
  case 0xA:
  case 0x7:
    register_count = opcode == 0x7 ? 1u : opcode == 0xA ? 2u
                                    : opcode == 0x6 ? 3u
                                                    : 4u;
    break;
  case 0x0:
  case 0x4:
  case 0x8:
    register_count = opcode == 0x8 ? 2u : opcode == 0x4 ? 3u : 4u;
    interleaved = true;
    break;
  default:
    if (error != nullptr) *error = "nativevm: invalid structure opcode";
    return Fault(A64FaultKind::kIll, current_pc, "structure load/store",
                 error);
  }
  const unsigned size = (instruction >> 10) & 0x3u;
  const size_t element_size = size_t{1} << size;
  const bool wide_vector = (instruction & 0x40000000u) != 0;
  const size_t vector_size = wide_vector ? 16u : 8u;
  if (element_size > vector_size || register_count == 0) {
    if (error != nullptr) *error = "nativevm: invalid structure load/store";
    return Fault(A64FaultKind::kIll, current_pc, "structure load/store",
                 error);
  }
  const bool load = (instruction & 0x00400000u) != 0;
  const bool post_index = (instruction & 0x00800000u) != 0;
  const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int first_register = static_cast<int>(instruction & 0x1Fu);
  if (first_register + static_cast<int>(register_count) > 32) {
    if (error != nullptr) *error = "nativevm: invalid structure register list";
    return Fault(A64FaultKind::kIll, current_pc, "structure load/store",
                 error);
  }
  const uint64_t base =
      base_register == kRegSp ? ReadSp() : ReadZ(base_register);
  const size_t transfer_size = vector_size * register_count;
  if (!interleaved) {
    for (unsigned reg = 0; reg < register_count; ++reg) {
      const uint64_t address = base + reg * vector_size;
      if (!AccessVector(address, first_register + static_cast<int>(reg),
                        vector_size, load, error)) {
        return false;
      }
    }
  } else if (load) {
    for (size_t lane = 0; lane < vector_size / element_size; ++lane) {
      for (unsigned reg = 0; reg < register_count; ++reg) {
        const uint64_t address =
            base + (lane * register_count + reg) * element_size;
        if (!address_space_.Read(
                address,
                context_.vector[first_register + static_cast<int>(reg)] +
                    lane * element_size,
                element_size)) {
          return MemoryFault(address, "structure load", error);
        }
      }
    }
  } else {
    for (size_t lane = 0; lane < vector_size / element_size; ++lane) {
      for (unsigned reg = 0; reg < register_count; ++reg) {
        const uint64_t address =
            base + (lane * register_count + reg) * element_size;
        if (!address_space_.Write(
                address,
                context_.vector[first_register + static_cast<int>(reg)] +
                    lane * element_size,
                element_size)) {
          return MemoryFault(address, "structure store", error);
        }
      }
    }
  }
  if (post_index) {
    const int offset_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const uint64_t offset = offset_register == kRegSp
                                ? transfer_size
                                : ReadZ(offset_register);
    const uint64_t updated = base + offset;
    if (base_register == kRegSp) {
      WriteSp(updated);
    } else {
      WriteX(base_register, updated);
    }
  }
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteStructureReplicate(uint32_t instruction,
                                       uint64_t current_pc,
                                       std::string* error) {
  const unsigned register_count =
      1u + (((instruction >> 13) & 1u) << 1 | ((instruction >> 21) & 1u));
  const unsigned size = (instruction >> 10) & 0x3u;
  const size_t element_size = size_t{1} << size;
  const size_t vector_size =
      (instruction & 0x40000000u) != 0 ? 16u : 8u;
  const int first_register = static_cast<int>(instruction & 0x1Fu);
  if (element_size > vector_size ||
      first_register + static_cast<int>(register_count) > 32) {
    if (error != nullptr) *error = "nativevm: invalid structure replicate";
    return Fault(A64FaultKind::kIll, current_pc, "structure replicate", error);
  }
  const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
  const uint64_t base =
      base_register == kRegSp ? ReadSp() : ReadZ(base_register);
  for (unsigned reg = 0; reg < register_count; ++reg) {
    uint64_t element = 0;
    const uint64_t address = base + reg * element_size;
    if (!address_space_.Read(address, &element, element_size)) {
      return MemoryFault(address, "structure replicate", error);
    }
    uint8_t* vector = context_.vector[first_register + static_cast<int>(reg)];
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      std::memcpy(vector + offset, &element, element_size);
    }
  }
  if ((instruction & 0x00800000u) != 0) {
    const int offset_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const uint64_t offset =
        offset_register == kRegSp ? register_count * element_size
                                  : ReadZ(offset_register);
    if (base_register == kRegSp) {
      WriteSp(base + offset);
    } else {
      WriteX(base_register, base + offset);
    }
  }
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteStructureSingle(uint32_t instruction, uint64_t current_pc,
                                    std::string* error) {
  const unsigned opcode = (instruction >> 13) & 0x7u;
  const unsigned scale = (opcode >> 1) & 0x3u;
  if (scale == 3) return false;
  const bool s_field = (instruction & 0x00001000u) != 0;
  const unsigned size = (instruction >> 10) & 0x3u;
  const bool q_field = (instruction & 0x40000000u) != 0;
  const bool r_field = (instruction & 0x00200000u) != 0;
  const unsigned register_count = ((opcode & 1u) << 1 | (r_field ? 1u : 0u)) +
                                  1u;
  unsigned index = 0;
  unsigned element_size = 0;
  if (scale == 0) {
    element_size = 1;
    index = (q_field ? 8u : 0u) | (s_field ? 4u : 0u) | size;
  } else if (scale == 1) {
    if ((size & 1u) != 0) {
      if (error != nullptr) *error = "nativevm: invalid H lane encoding";
      return Fault(A64FaultKind::kIll, current_pc, "structure lane", error);
    }
    element_size = 2;
    index = (q_field ? 4u : 0u) | (s_field ? 2u : 0u) | (size >> 1);
  } else if ((size & 1u) == 0) {
    element_size = 4;
    index = (q_field ? 2u : 0u) | (s_field ? 1u : 0u);
  } else if (!s_field) {
    element_size = 8;
    index = q_field ? 1u : 0u;
  } else {
    if (error != nullptr) *error = "nativevm: invalid D lane encoding";
    return Fault(A64FaultKind::kIll, current_pc, "structure lane", error);
  }
  const size_t vector_size = q_field ? 16u : 8u;
  if ((index + 1) * element_size > vector_size) {
    if (error != nullptr) *error = "nativevm: lane index outside vector";
    return Fault(A64FaultKind::kIll, current_pc, "structure lane", error);
  }
  const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int first_register = static_cast<int>(instruction & 0x1Fu);
  if (first_register + static_cast<int>(register_count) > 32) {
    if (error != nullptr) *error = "nativevm: invalid structure register list";
    return Fault(A64FaultKind::kIll, current_pc, "structure lane", error);
  }
  const uint64_t base =
      base_register == kRegSp ? ReadSp() : ReadZ(base_register);
  const bool load = (instruction & 0x00400000u) != 0;
  for (unsigned structure = 0; structure < register_count; ++structure) {
    const uint64_t address = base + structure * element_size;
    uint8_t* lane =
        context_.vector[first_register + static_cast<int>(structure)] +
        index * element_size;
    const bool success = load ? address_space_.Read(address, lane, element_size)
                              : address_space_.Write(address, lane,
                                                     element_size);
    if (!success) {
      return MemoryFault(address,
                         load ? "structure lane load" : "structure lane store",
                         error);
    }
  }
  if ((instruction & 0x00800000u) != 0) {
    const int offset_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const uint64_t offset =
        offset_register == kRegSp ? register_count * element_size
                                  : ReadZ(offset_register);
    if (base_register == kRegSp) {
      WriteSp(base + offset);
    } else {
      WriteX(base_register, base + offset);
    }
  }
  context_.pc += 4;
  return true;
}

void A64Cpu::ClearExclusiveMonitor() {
  if (exclusive_monitor_registered_) {
    address_space_.ReleaseExclusiveMonitor();
    exclusive_monitor_registered_ = false;
  }
  exclusive_address_ = 0;
  exclusive_epoch_ = 0;
  exclusive_size_ = 0;
  exclusive_value_ = 0;
  exclusive_value_2_ = 0;
  exclusive_pair_ = false;
}

}  // namespace nestvm::nativevm
