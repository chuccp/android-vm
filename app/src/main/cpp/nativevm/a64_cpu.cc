#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_crypto.h"

#include <algorithm>
#include <array>
#include <atomic>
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
#include "nativevm/native_runtime.h"


namespace nestvm::nativevm {
using namespace a64_internal;
uint64_t g_debug_watch_lo = 0;
uint64_t g_debug_watch_hi = 0;
#if defined(__ANDROID__)
static void WatchStoreEvent(const char* kind, uint64_t pc, uint64_t addr,
                            uint64_t value, size_t size) {
  if (g_debug_watch_lo == 0 || addr < g_debug_watch_lo ||
      addr >= g_debug_watch_hi) {
    return;
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmGotWrite",
                      "%s pc=0x%llx addr=0x%llx val=0x%llx size=%zu", kind,
                      (unsigned long long)pc, (unsigned long long)addr,
                      (unsigned long long)value, size);
}
#endif
namespace { std::atomic<uint64_t> g_diag_throw_pc{0}; }
void SetDiagThrowPc(uint64_t pc) { g_diag_throw_pc.store(pc, std::memory_order_relaxed); }

A64Cpu::BlockRunResult A64Cpu::ExecuteDecodedBlock(size_t* executed,
                                                   std::string* error) {
  if (executed == nullptr) return BlockRunResult::kNotApplicable;
  *executed = 0;
  if (!A64BlockCacheEnabled()) return BlockRunResult::kNotApplicable;
  const uint64_t start = context_.pc;
  const uint64_t code_epoch = address_space_.CodeEpoch();
  auto cached = block_cache_.find(start);
  if (cached == block_cache_.end() || cached->second.code_epoch != code_epoch) {
    DecodedBlock block;
    block.code_epoch = code_epoch;
    uint64_t pc = start;
    for (size_t count = 0; count < 32; ++count) {
      uint32_t instruction = 0;
      if (!address_space_.ReadU32(pc, &instruction)) break;
      block.instructions.push_back(instruction);
      pc += 4;
    }
    if (block.instructions.empty()) {
      block_cache_.erase(start);
      return BlockRunResult::kNotApplicable;
    }
    cached = block_cache_.insert_or_assign(start, std::move(block)).first;
  }
  const DecodedBlock& block = cached->second;
  size_t instruction_index = 0;
  for (uint32_t instruction : block.instructions) {
    const uint64_t expected_pc = context_.pc;
    injected_instruction_ = instruction;
    injected_instruction_active_ = true;
    // 第一条指令照常做 boundary/cancel 检查；同一解码块后续指令不再重复
    // 调用边界回调与取消轮询，降低非 JIT 回退块逐指令的固定开销。
    if (!Step(error, instruction_index == 0)) {
      injected_instruction_active_ = false;
      return BlockRunResult::kFailed;
    }
    ++instruction_index;
    injected_instruction_active_ = false;
    ++*executed;
    if (context_.pc != expected_pc + 4 ||
        address_space_.CodeEpoch() != block.code_epoch) {
      break;
    }
  }
  A64BlockExecutionStorage().fetch_add(1, std::memory_order_relaxed);
  return *executed == 0 ? BlockRunResult::kNotApplicable
                        : BlockRunResult::kExecuted;
}

bool A64Cpu::Step(std::string* error, bool check_boundary) {
  fault_kind_ = A64FaultKind::kNone;
  fault_address_ = 0;
  if (check_boundary) {
    if (boundary_check_ &&
        !boundary_check_(boundary_check_ctx_, *this, error)) return false;
    if (PollCancellation()) return true;
  }
  uint32_t instruction = 0;
  const bool injected = injected_instruction_active_;
  if (injected) {
    instruction = injected_instruction_;
    injected_instruction_active_ = false;
  } else {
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
  }
  const uint64_t current_pc = context_.pc;
#if defined(__ANDROID__)
  if (current_pc != 0 && current_pc == g_diag_throw_pc.load(std::memory_order_relaxed)) {
    static std::atomic<int> throw_logs{0};
    if (throw_logs.fetch_add(1) < 40) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmThrowHit",
                          "tid=%u host=%d lr=0x%llx x0=0x%llx x2=0x%llx",
                          static_cast<int>(::gettid()),
                          static_cast<unsigned long long>(ReadX(30)),
                          static_cast<unsigned long long>(ReadX(0)),
                          static_cast<unsigned long long>(ReadX(2)));
      uint64_t fp = ReadX(29);
      for (int i = 0; i < 12 && fp != 0; ++i) {
        uint64_t prev = 0, ret = 0;
        if (!ReadGuestMemory(fp, &prev, 8) || !ReadGuestMemory(fp + 8, &ret, 8) ||
            prev == fp) break;
        __android_log_print(ANDROID_LOG_INFO, "NestVmThrowHit",
                            " frame#%d fp=0x%llx ret=0x%llx", i,
                            static_cast<unsigned long long>(fp),
                            static_cast<unsigned long long>(ret));
        fp = prev;
      }
    }
  }
#endif
  static const bool trace = std::getenv("NESTVM_A64_TRACE") != nullptr;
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
  if ((instruction & 0xFFFFF01Fu) == 0xD503201Fu) {
    // Guest hints include NOP, barriers, BTI and PAC instructions. PAC is
    // deliberately disabled for the virtual CPU, so signed return addresses
    // remain ordinary Guest pointers and authenticate as successful no-ops.
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFF09Fu) == 0xD503309Fu ||
      instruction == 0xD5033F9Fu || instruction == 0xD5033FBFu ||
      instruction == 0xD5033FDFu || instruction == 0xD5033F5Fu) {
    // DSB / DMB / ISB / CLREX are ordering hints for the guest memory model;
    // the interpreter executes guest memory accesses in program order.
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7420u) {
    // DC ZVA, Xt：Rt 在指令低 5 位，任意 Rt 都要按对齐到 64B 的行清零。
    const uint64_t address =
        ReadZ(static_cast<int>(instruction & 0x1Fu)) & ~uint64_t{63};
    const std::array<uint8_t, 64> zero{};
    if (!address_space_.Write(address, zero.data(), zero.size())) {
      return MemoryFault(address, "DC ZVA", error);
    }
    context_.pc += 4;
    return true;
  }
  if (instruction == 0xD508751Fu || instruction == 0xD508711Fu) {
    std::string ignored;
    address_space_.InvalidateCode(0, UINT64_MAX, &ignored);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFF00000u) == 0xD5300000u ||
      (instruction & 0xFFF00000u) == 0xD5100000u) {
    const bool read = (instruction & 0x00200000u) != 0;
    const uint16_t system_register = (instruction >> 5) & 0xFFFFu;
    const int rt = static_cast<int>(instruction & 0x1Fu);
    uint64_t value = 0;
    if (read) {
      switch (system_register) {
      case 0xD801:
        value = 0x8444u;
        break;
      case 0xC000:
        value = 0x410FD034u;
        break;
      case 0xC005:
        value = 0x80000000u;
        break;
      case 0xC006:
        value = 0;
        break;
      case 0xC020:
        value = 0x000000000000FF11ULL;
        break;
      case 0xC021:
        value = 0;
        break;
      case 0xC030:
        value = 0x0000000000000100ULL;
        break;
      case 0xC031:
      case 0xC032:
      case 0xC038:
      case 0xC039:
      case 0xC03A:
        value = 0;
        break;
      case 0xC080:
        value = 0;
        break;
      case 0xDA10:
        value = static_cast<uint64_t>(context_.nzcv) << 28;
        break;
      case 0xDA11:
        value = context_.daif;
        break;
      case 0xDA20:
        value = context_.fpcr;
        break;
      case 0xDA21:
        value = context_.fpsr;
        break;
      case 0xDE82:
        value = context_.tpidr_el0;
        break;
      case 0xDE83:
        value = context_.tpidrro_el0;
        break;
      case 0xDF00:
        value = 1000000000ULL;
        break;
      case 0xDF01:
      case 0xDF02: {
        timespec now{};
        if (::clock_gettime(CLOCK_MONOTONIC_RAW, &now) != 0) {
          if (error != nullptr) *error = "nativevm: CNTVCT_EL0 read failed";
          return false;
        }
        value = static_cast<uint64_t>(now.tv_sec) * 1000000000ULL +
                static_cast<uint64_t>(now.tv_nsec);
        break;
      }
      case 0xDCE8: {
        timespec now{};
        if (::clock_gettime(CLOCK_MONOTONIC_RAW, &now) != 0) {
          if (error != nullptr) *error = "nativevm: PMCCNTR_EL0 read failed";
          return false;
        }
        value = static_cast<uint64_t>(now.tv_sec) * 1000000000ULL +
                static_cast<uint64_t>(now.tv_nsec);
        break;
      }
      default:
        if (error != nullptr) {
          char text[96];
          std::snprintf(text, sizeof(text),
                        "nativevm: unsupported MRS system register 0x%x",
                        system_register);
          *error = text;
          fault_kind_ = A64FaultKind::kIll;
          fault_address_ = current_pc;
        }
        return false;
      }
      WriteX(rt, value);
    } else {
      value = ReadZ(rt);
      switch (system_register) {
      case 0xDA10:
        context_.nzcv = static_cast<uint32_t>(value >> 28) & 0xFu;
        break;
      case 0xDA11:
        context_.daif = static_cast<uint32_t>(value) & 0x3C0u;
        break;
      case 0xDA20:
        context_.fpcr = static_cast<uint32_t>(value);
        break;
      case 0xDA21:
        context_.fpsr = static_cast<uint32_t>(value) & 0x0800001Fu;
        break;
      case 0xDE82:
        context_.tpidr_el0 = value;
        break;
      default:
        if (error != nullptr) {
          char text[96];
          std::snprintf(text, sizeof(text),
                        "nativevm: unsupported MSR system register 0x%x",
                        system_register);
          *error = text;
          fault_kind_ = A64FaultKind::kIll;
          fault_address_ = current_pc;
        }
        return false;
      }
    }
    context_.pc += 4;
    return true;
  }
  bool fp_handled = false;
  const bool fp_result = ExecuteFloatingPointSimd(
      instruction, current_pc, &fp_handled, error);
  if (!fp_result) return false;
  if (fp_handled) return true;
  bool atomic_handled = false;
  const bool atomic_result =
      ExecuteAtomicMemory(instruction, current_pc, &atomic_handled, error);
  if (!atomic_result) return false;
  if (atomic_handled) return true;
  if ((instruction & 0x3A000000u) == 0x28000000u) {
    const bool vector = (instruction & 0x04000000u) != 0;
    const uint32_t opc = (instruction >> 30) & 0x3u;
    const bool load = (instruction & 0x00400000u) != 0;
    const uint32_t index_mode = (instruction >> 23) & 0x3u;
    int64_t immediate = SignExtend((instruction >> 15) & 0x7Fu, 7);
    const unsigned element_size = vector ? (opc == 0   ? 4u
                                            : opc == 1 ? 8u
                                                       : 16u)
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
      uint64_t value =
          element_size == 4 ? static_cast<uint32_t>(ReadZ(reg)) : ReadZ(reg);
#if defined(__ANDROID__)
      WatchStoreEvent("pairstore", current_pc, where, value, element_size);
#endif
      return address_space_.Write(where, &value, element_size);
    };
    if (load) {
      if (trace) {
        std::fprintf(
            stderr,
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
        std::fprintf(
            stderr,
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
  if ((instruction & 0x3B000000u) == 0x18000000u) {
    const uint32_t opc = (instruction >> 30) & 0x3u;
    const bool vector = (instruction & 0x04000000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    const uint64_t address =
        static_cast<uint64_t>(static_cast<int64_t>(current_pc) + offset);
    if (!vector && opc == 3) {
      context_.pc += 4;
      return true;
    }
    size_t size = 0;
    if (vector) {
      size = opc == 0 ? 4u : opc == 1 ? 8u : opc == 2 ? 16u : 0u;
    } else {
      size = opc == 0 ? 4u : 8u;
    }
    if (size == 0) {
      if (error != nullptr) *error = "nativevm: invalid literal load";
      return Fault(A64FaultKind::kIll, current_pc, "literal load", error);
    }
    if (vector) {
      if (!address_space_.Read(address, context_.vector[destination], size)) {
        return MemoryFault(address, "literal vector load", error);
      }
    } else {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, size)) {
        return MemoryFault(address, "literal load", error);
      }
      if (opc == 2) {
        value = static_cast<uint64_t>(SignExtend(value, 32));
        WriteX(destination, value);
      } else {
        WriteZ(destination, value, opc == 1);
      }
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t scalar_memory_pattern = instruction & 0x3F200000u;
  const unsigned scalar_memory_size = instruction >> 30;
  const unsigned scalar_memory_opc = (instruction >> 22) & 0x3u;
  if ((scalar_memory_size != 0 || scalar_memory_opc >= 2) &&
      (scalar_memory_pattern == 0x3D000000u ||
       scalar_memory_pattern == 0x3C000000u)) {
    const unsigned opc = scalar_memory_opc;
    const bool quad = scalar_memory_size == 0 && opc >= 2;
    if (!quad && opc > 1) {
      if (error != nullptr)
        *error = "nativevm: unsupported SIMD load/store opc";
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
      offset =
          static_cast<int64_t>((instruction >> 10) & 0xFFFu) * offset_scale;
    } else {
      // Unscaled / pre-index / post-index LDUR/STUR-style forms carry a
      // signed 9-bit byte offset (imm9 is not scaled by the access size).
      offset = SignExtend((instruction >> 12) & 0x1FFu, 9);
    }
    const bool writeback = scalar_memory_pattern == 0x3C000000u &&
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
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
    const uint64_t offset = static_cast<uint64_t>((instruction >> 10) & 0xFFFu)
                            << size;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    uint64_t address = rn == kRegSp ? ReadSp() : ReadZ(rn);
    address += offset;
    const unsigned bits = 8u << size;
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    if (operation.load) {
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
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
      size_t bytes = 1u << size;
#if defined(__ANDROID__)
      WatchStoreEvent("store", context_.pc, address, value, bytes);
#endif
      if (!address_space_.Write(address, &value, bytes)) {
        return MemoryFault(address, "store", error);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200C00u) == 0x38200800u) {
    const bool vector = (instruction & 0x04000000u) != 0;
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const unsigned option = (instruction >> 13) & 0x7u;
    const unsigned shift = (instruction >> 12) & 0x1u;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    if (vector) {
      const bool quad = size == 0 && opc >= 2;
      if (!quad && opc > 1) {
        if (error != nullptr) {
          *error = "nativevm: unsupported SIMD register-offset load/store";
        }
        return false;
      }
      const unsigned access_size = quad ? 16u : (1u << size);
      const unsigned shift_amount = quad ? 4u : (shift != 0 ? size : 0u);
      const uint64_t index =
          ExtendRegisterOffset(ReadZ(rm), option, shift_amount);
      const uint64_t address = (rn == kRegSp ? ReadSp() : ReadZ(rn)) + index;
      const bool load = quad ? opc == 3 : opc == 1;
      if (!AccessVector(address, rt, access_size, load, error)) return false;
      context_.pc += 4;
      return true;
    }
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    const uint64_t index =
        ExtendRegisterOffset(ReadZ(rm), option, shift != 0 ? size : 0);
    const uint64_t address = (rn == kRegSp ? ReadSp() : ReadZ(rn)) + index;
    const unsigned bits = 8u << size;
    if (operation.load) {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, 1u << size)) {
        return MemoryFault(address, "register-offset load", error);
      }
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
#if defined(__ANDROID__)
      WatchStoreEvent("storer", context_.pc, address, value, 1u << size);
#endif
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
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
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
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    if (operation.load) {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, 1u << size)) {
        return MemoryFault(address, "unscaled load", error);
      }
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
#if defined(__ANDROID__)
      WatchStoreEvent("storeu", context_.pc, address, value, 1u << size);
#endif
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

A64CallResult A64Cpu::Call(uint64_t guest_pc,
                           const std::vector<uint64_t>& arguments,
                           uint64_t max_steps) {
  return Call(guest_pc, arguments.data(), arguments.size(), max_steps);
}

A64CallResult A64Cpu::Call(uint64_t guest_pc, const uint64_t* arguments,
                           size_t argument_count, uint64_t max_steps) {
  const size_t gp_count = std::min<size_t>(argument_count, 8);
  const size_t stack_count = argument_count > 8 ? argument_count - 8 : 0;
  return CallTyped(guest_pc, arguments, gp_count, nullptr, 0,
                   stack_count != 0 ? arguments + 8 : nullptr, stack_count, max_steps);
}

A64CallResult A64Cpu::CallTyped(uint64_t guest_pc, const uint64_t* gp,
                                size_t gp_count, const uint64_t* fp,
                                size_t fp_count, const uint64_t* stack_arguments,
                                size_t stack_count, uint64_t max_steps) {
  A64CallResult result;
  struct JitStatsFlushGuard {
    A64Cpu* cpu;
    ~JitStatsFlushGuard() { cpu->FlushJitStats(); }
  } jit_stats_flush_guard{this};
  termination_requested_ = false;
  requested_termination_ = A64CallTermination::kReturned;
  requested_return_value_ = 0;
  result.first_pc = guest_pc;
  result.last_pc = guest_pc;
  context_.pc = guest_pc;
  WriteX(30, kReturnSentinel);
  for (size_t i = 0; i < gp_count && i < 8; ++i) {
    WriteX(static_cast<int>(i), gp[i]);
  }
  for (size_t i = 0; i < fp_count && i < 8; ++i) {
    const uint64_t bits = fp[i];
    std::memcpy(context_.vector[i], &bits, sizeof(bits));
  }
  // AAPCS64：寄存器溢出的参数经栈传递，调用者分配 16 字节对齐参数区并
  // 按声明顺序铺入 8 字节槽。返回时恢复 sp，保持嵌套 Call 上下文干净。
  const uint64_t saved_entry_sp = context_.sp;
  struct StackArgRestore {
    A64ThreadContext* ctx;
    uint64_t sp;
    ~StackArgRestore() { ctx->sp = sp; }
  } stack_arg_restore{&context_, saved_entry_sp};
  if (stack_count != 0) {
    const uint64_t area = (static_cast<uint64_t>(stack_count) * 8u + 15u) & ~uint64_t{15};
    const uint64_t new_sp = (context_.sp - area) & ~uint64_t{15};
    for (size_t i = 0; i < stack_count; ++i) {
      if (!WriteMemoryValue(new_sp + static_cast<uint64_t>(i) * 8u, 8,
                            stack_arguments[i], "stack argument", &result.error)) {
        return result;
      }
    }
    context_.sp = new_sp;
  }
  // 仅按 recent_count 读写已写入槽位，无需每次 native Call 清零 2KB 环形缓冲。
  std::array<uint64_t, 256> recent_pcs;
  std::array<uint32_t, 256> recent_instructions;
  size_t recent_count = 0;
  auto make_failure = [&](std::string error, bool* handled) {
#if defined(__ANDROID__)
    // 同一故障被反复触发时限制诊断日志总量，避免 logd 洪泛拖慢宿主。
    static std::atomic<int> fault_diag_budget{120};
    const bool diag_enabled = fault_diag_budget.fetch_sub(1, std::memory_order_relaxed) > 0;
    if (fault_kind_ != A64FaultKind::kNone && diag_enabled) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                          "kind=%d err=%s pc=0x%llx sp=0x%llx stack_top=0x%llx x2=0x%llx x10=0x%llx x14=0x%llx x30=0x%llx",
                          static_cast<int>(fault_kind_), error.c_str(),
                          static_cast<unsigned long long>(result.last_pc),
                          static_cast<unsigned long long>(context_.sp),
                          static_cast<unsigned long long>(context_.stack_top),
                          static_cast<unsigned long long>(context_.x[2]),
                          static_cast<unsigned long long>(context_.x[10]),
                          static_cast<unsigned long long>(context_.x[14]),
                          static_cast<unsigned long long>(context_.x[30]));
      uint64_t mem_x4 = 0, mem_x5 = 0, mem_x19m18 = 0, mem_x19m110 = 0;
      address_space_.ReadU64(context_.x[4], &mem_x4);
      address_space_.ReadU64(context_.x[5], &mem_x5);
      address_space_.ReadU64(context_.x[19] - 0x18, &mem_x19m18);
      address_space_.ReadU64(context_.x[19] - 0x110, &mem_x19m110);
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                          "x0=0x%llx x1=0x%llx x4=0x%llx x5=0x%llx x19=0x%llx x20=0x%llx x21=0x%llx x29=0x%llx m4=0x%llx m5=0x%llx m19m18=0x%llx m19m110=0x%llx",
                          static_cast<unsigned long long>(context_.x[0]),
                          static_cast<unsigned long long>(context_.x[1]),
                          static_cast<unsigned long long>(context_.x[4]),
                          static_cast<unsigned long long>(context_.x[5]),
                          static_cast<unsigned long long>(context_.x[19]),
                          static_cast<unsigned long long>(context_.x[20]),
                          static_cast<unsigned long long>(context_.x[21]),
                          static_cast<unsigned long long>(context_.x[29]),
                          static_cast<unsigned long long>(mem_x4),
                          static_cast<unsigned long long>(mem_x5),
                          static_cast<unsigned long long>(mem_x19m18),
                          static_cast<unsigned long long>(mem_x19m110));
      const size_t avail = std::min(recent_count, recent_pcs.size());
      const size_t first = (recent_count - avail) % recent_pcs.size();
      const size_t start = avail > 16 ? avail - 16 : 0;
      std::string trace = "recent:";
      for (size_t index = start; index < avail; ++index) {
        const size_t slot = (first + index) % recent_pcs.size();
        char item[64];
        std::snprintf(item, sizeof(item), " %llx/%08x",
                      static_cast<unsigned long long>(recent_pcs[slot]),
                      recent_instructions[slot]);
        trace += item;
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                          trace.c_str());
      if (context_.x[30] >= 0x10) {
        uint32_t caller_words[8] = {};
        if (address_space_.Read(context_.x[30] - 0x10, caller_words,
                                sizeof(caller_words))) {
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmFaultDiag",
              "caller@lr-0x10: %08x %08x %08x %08x | %08x %08x %08x %08x",
              caller_words[0], caller_words[1], caller_words[2],
              caller_words[3], caller_words[4], caller_words[5],
              caller_words[6], caller_words[7]);
        }
      }
      {
        uint64_t slots[8] = {};
        if (context_.x[16] != 0 &&
            address_space_.Read(context_.x[16] - 0x20, slots,
                                sizeof(slots))) {
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmFaultDiag",
              "x16[-0x20..]: %llx %llx %llx %llx | %llx %llx %llx %llx",
              (unsigned long long)slots[0], (unsigned long long)slots[1],
              (unsigned long long)slots[2], (unsigned long long)slots[3],
              (unsigned long long)slots[4], (unsigned long long)slots[5],
              (unsigned long long)slots[6], (unsigned long long)slots[7]);
        }
      }
      if (boundary_check_ != nullptr && boundary_check_ctx_ != nullptr) {
        const auto *rt = static_cast<const NativeRuntime *>(boundary_check_ctx_);
        const uint64_t x22v = context_.x[22];
        const uint64_t lrv = context_.x[30];
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmFaultDiag",
            "mod x22=0x%llx:%s+0x%llx lr=0x%llx:%s+0x%llx x1=0x%llx:%s+0x%llx x19=0x%llx:%s+0x%llx",
            (unsigned long long)x22v, rt->FindModulePathAt(x22v).c_str(),
            (unsigned long long)(x22v - rt->FindModuleBaseAt(x22v)),
            (unsigned long long)lrv, rt->FindModulePathAt(lrv).c_str(),
            (unsigned long long)(lrv - rt->FindModuleBaseAt(lrv)),
            (unsigned long long)context_.x[1],
            rt->FindModulePathAt(context_.x[1]).c_str(),
            (unsigned long long)(context_.x[1] - rt->FindModuleBaseAt(context_.x[1])),
            (unsigned long long)context_.x[19],
            rt->FindModulePathAt(context_.x[19]).c_str(),
            (unsigned long long)(context_.x[19] - rt->FindModuleBaseAt(context_.x[19])));
      }
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmFaultDiag",
          "regs x6=0x%llx x7=0x%llx x8=0x%llx x9=0x%llx x11=0x%llx x12=0x%llx "
          "x13=0x%llx x15=0x%llx x16=0x%llx x17=0x%llx x18=0x%llx x22=0x%llx",
          (unsigned long long)context_.x[6], (unsigned long long)context_.x[7],
          (unsigned long long)context_.x[8], (unsigned long long)context_.x[9],
          (unsigned long long)context_.x[11], (unsigned long long)context_.x[12],
          (unsigned long long)context_.x[13], (unsigned long long)context_.x[15],
          (unsigned long long)context_.x[16], (unsigned long long)context_.x[17],
          (unsigned long long)context_.x[18], (unsigned long long)context_.x[22]);
      {
        uint32_t code_words[16] = {};
        const uint64_t code_begin =
            result.last_pc >= 0x20 ? result.last_pc - 0x20 : 0;
        if (address_space_.Read(code_begin, code_words, sizeof(code_words))) {
          char code_text[256];
          int used = std::snprintf(code_text, sizeof(code_text), "code:");
          for (int ci = 0; ci < 16 && used + 12 < (int)sizeof(code_text); ++ci) {
            used += std::snprintf(code_text + used, sizeof(code_text) - used,
                                  " %08x", code_words[ci]);
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                              code_text);
        }
      }
    }
#endif
    *handled = fault_kind_ != A64FaultKind::kNone && fault_handler_ &&
               fault_handler_(fault_kind_, *this, &error);
    if (*handled) return result;
    result.error = std::move(error) + " (guest pc=0x" + [&] {
      char pc_text[32];
      std::snprintf(pc_text, sizeof(pc_text), "%llx",
                    static_cast<unsigned long long>(result.last_pc));
      return std::string(pc_text);
    }() + ")";
    const size_t available = std::min(recent_count, recent_pcs.size());
    const size_t first = (recent_count - available) % recent_pcs.size();
    for (size_t index = 0; index < available; ++index) {
      const size_t slot = (first + index) % recent_pcs.size();
      char line[96];
      std::snprintf(line, sizeof(line), "pc=0x%llx insn=%08x",
                    static_cast<unsigned long long>(recent_pcs[slot]),
                    recent_instructions[slot]);
#if defined(__ANDROID__)
#else
      std::fprintf(stderr, "A64TRACE %s\n", line);
#endif
    }
    return result;
  };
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
      result.float_value = ReadFloat(0);
      result.double_value = ReadDouble(0);
      if (requested_termination_ == A64CallTermination::kExited) {
#if defined(__ANDROID__)
        if (result.value == 134) {
          const size_t available = std::min(recent_count, recent_pcs.size());
          const size_t first = (recent_count - available) % recent_pcs.size();
          for (size_t index = 0; index < available; ++index) {
            const size_t slot = (first + index) % recent_pcs.size();
          }
        }
#endif
      }
      return result;
    }
    size_t native_operations = 0;
    std::string native_error;
    const BlockRunResult native_result =
        TryExecuteNativeBlock(&native_operations, &native_error);
    if (context_.pc == kReturnSentinel) continue;
    if (native_result == BlockRunResult::kExecuted) {
      if (native_operations > 1) step += native_operations - 1;
      result.steps = step + 1;
      result.last_pc = context_.pc;
      continue;
    }
    if (native_result == BlockRunResult::kRuntimeBoundary) {
      if (native_operations > 1) step += native_operations - 1;
      result.steps = step + 1;
      result.last_pc = context_.pc;
    }
    if (native_result == BlockRunResult::kFailed) {
      result.last_pc = context_.pc;
      bool handled = false;
      A64CallResult failure = make_failure(std::move(native_error), &handled);
      if (handled) continue;
      return failure;
    }
    if (native_result != BlockRunResult::kRuntimeBoundary) {
      size_t block_operations = 0;
      std::string block_error;
      const BlockRunResult block_result =
          ExecuteDecodedBlock(&block_operations, &block_error);
      if (block_result == BlockRunResult::kFailed) {
        result.last_pc = context_.pc;
        bool handled = false;
        A64CallResult failure = make_failure(std::move(block_error), &handled);
        if (handled) continue;
        return failure;
      }
      if (block_result == BlockRunResult::kExecuted) {
        if (block_operations > 1) step += block_operations - 1;
        result.steps = step + 1;
        result.last_pc = context_.pc;
        continue;
      }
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
      bool handled = false;
      A64CallResult failure = make_failure(std::move(error), &handled);
      if (handled) continue;
      return failure;
    }
  }
  result.error = "nativevm: instruction step limit exceeded";
#if defined(__ANDROID__)
  const size_t available = std::min(recent_count, recent_pcs.size());
  const size_t first = (recent_count - available) % recent_pcs.size();
  for (size_t index = 0; index < available; ++index) {
    const size_t slot = (first + index) % recent_pcs.size();
  }
#endif
  return result;
}


A64CallResult A64Cpu::CallTypedNested(uint64_t guest_pc, const uint64_t* gp,
                                      size_t gp_count, const uint64_t* fp,
                                      size_t fp_count,
                                      const uint64_t* stack_arguments,
                                      size_t stack_count, uint64_t max_steps) {
  const A64ThreadContext saved_context = context_;
  const bool saved_termination_requested = termination_requested_;
  const A64CallTermination saved_termination = requested_termination_;
  const uint64_t saved_return_value = requested_return_value_;
  A64CallResult result = CallTyped(guest_pc, gp, gp_count, fp, fp_count,
                                   stack_arguments, stack_count, max_steps);
  context_ = saved_context;
  termination_requested_ = saved_termination_requested;
  requested_termination_ = saved_termination;
  requested_return_value_ = saved_return_value;
  return result;
}

A64CallResult A64Cpu::CallNested(uint64_t guest_pc,
                                 const std::vector<uint64_t>& arguments,
                                 uint64_t max_steps) {
  return CallNested(guest_pc, arguments.data(), arguments.size(), max_steps);
}

A64CallResult A64Cpu::CallNested(uint64_t guest_pc, const uint64_t* arguments,
                                 size_t argument_count, uint64_t max_steps) {
  const A64ThreadContext saved_context = context_;
  const bool saved_termination_requested = termination_requested_;
  const A64CallTermination saved_termination = requested_termination_;
  const uint64_t saved_return_value = requested_return_value_;
  A64CallResult result = Call(guest_pc, arguments, argument_count, max_steps);
  context_ = saved_context;
  termination_requested_ = saved_termination_requested;
  requested_termination_ = saved_termination;
  requested_return_value_ = saved_return_value;
  return result;
}

} // namespace nestvm::nativevm
