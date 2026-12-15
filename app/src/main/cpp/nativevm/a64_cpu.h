#pragma once

#include <cstddef>
#include <cstdint>
#include <atomic>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nativevm/a64_thread_context.h"
#include "nativevm/guest_address_space.h"

namespace dexvm::nativevm {

enum class A64CallTermination {
  kReturned,
  kExited,
  kCancelled,
};

enum class A64FaultKind {
  kNone,
  kSegv,
  kIll,
  kTrap,
  kAlignment,
  kFpe,
};

inline std::atomic<bool>& A64BlockCacheEnabledStorage() {
  static std::atomic<bool> enabled{false};
  return enabled;
}
inline std::atomic<uint64_t>& A64BlockExecutionStorage() {
  static std::atomic<uint64_t> executions{0};
  return executions;
}
inline void SetA64BlockCacheEnabled(bool enabled) {
  A64BlockCacheEnabledStorage().store(enabled, std::memory_order_release);
}
inline bool A64BlockCacheEnabled() {
  return A64BlockCacheEnabledStorage().load(std::memory_order_acquire);
}
inline uint64_t A64BlockExecutionCount() {
  return A64BlockExecutionStorage().load(std::memory_order_relaxed);
}
inline std::atomic<bool>& A64JitEnabledStorage() {
  static std::atomic<bool> enabled{true};
  return enabled;
}
inline std::atomic<uint64_t>& A64JitExecutionStorage() {
  static std::atomic<uint64_t> executions{0};
  return executions;
}
inline std::atomic<uint64_t>& A64JitInstructionStorage() {
  static std::atomic<uint64_t> instructions{0};
  return instructions;
}
inline std::atomic<uint64_t>& A64JitFallbackStorage() {
  static std::atomic<uint64_t> fallbacks{0};
  return fallbacks;
}
inline std::atomic<uint64_t>& A64JitBoundaryStorage() {
  static std::atomic<uint64_t> boundaries{0};
  return boundaries;
}
inline std::atomic<uint64_t>& A64JitUnsupportedPcStorage() {
  static std::atomic<uint64_t> pc{0};
  return pc;
}
inline std::atomic<uint32_t>& A64JitUnsupportedInstructionStorage() {
  static std::atomic<uint32_t> instruction{0};
  return instruction;
}
inline std::atomic<uint64_t>& A64JitBlockCountStorage() {
  static std::atomic<uint64_t> blocks{0};
  return blocks;
}
inline void SetA64JitEnabled(bool enabled) {
  A64JitEnabledStorage().store(enabled, std::memory_order_release);
}
inline bool A64JitEnabled() {
  return A64JitEnabledStorage().load(std::memory_order_acquire);
}
inline uint64_t A64JitExecutionCount() {
  return A64JitExecutionStorage().load(std::memory_order_relaxed);
}
inline uint64_t A64JitInstructionCount() {
  return A64JitInstructionStorage().load(std::memory_order_relaxed);
}
inline uint64_t A64JitFallbackCount() {
  return A64JitFallbackStorage().load(std::memory_order_relaxed);
}
inline uint64_t A64JitBoundaryCount() {
  return A64JitBoundaryStorage().load(std::memory_order_relaxed);
}
inline uint64_t A64JitLastUnsupportedPc() {
  return A64JitUnsupportedPcStorage().load(std::memory_order_relaxed);
}
inline uint32_t A64JitLastUnsupportedInstruction() {
  return A64JitUnsupportedInstructionStorage().load(std::memory_order_relaxed);
}
// Optional host ISA features that the native JIT can use. The interpreter
// emulates these families regardless; the JIT only emits them when the host
// exposes the corresponding feature at runtime.
enum : uint32_t {
  kA64JitCryptoAes = 1u << 0,
  kA64JitCryptoPmull = 1u << 1,
  kA64JitCryptoSha1 = 1u << 2,
  kA64JitCryptoSha2 = 1u << 3,
  kA64JitCryptoSha3 = 1u << 4,
  kA64JitCryptoSha512 = 1u << 5,
};
uint32_t A64JitHostCryptoFeatures();
inline uint64_t A64JitCompiledBlockCount() {
  return A64JitBlockCountStorage().load(std::memory_order_relaxed);
}

struct A64CallResult {
  bool ok = false;
  uint64_t value = 0;
  uint64_t steps = 0;
  uint64_t first_pc = 0;
  uint64_t last_pc = 0;
  std::string error;
  A64CallTermination termination = A64CallTermination::kReturned;
};

struct NativeInstructionLocation {
  uint32_t code_offset = 0;
  uint64_t guest_pc = 0;
  uint32_t instruction = 0;
};

class A64Cpu {
public:
  using ExternalCall =
      std::function<bool(uint64_t token, A64Cpu &cpu, std::string *error)>;
  using CancellationCheck = std::function<bool()>;
  using SyscallHandler = std::function<bool(A64Cpu &cpu, std::string *error)>;
  using BoundaryCheck = std::function<bool(A64Cpu &cpu, std::string *error)>;
  using FaultHandler =
      std::function<bool(A64FaultKind kind, A64Cpu &cpu, std::string *error)>;

  A64Cpu(GuestAddressSpace &address_space, A64ThreadContext &context,
         ExternalCall external_call);
  ~A64Cpu();

  bool SetStack(uintptr_t stack_base, size_t stack_size, std::string *error);
  A64CallResult Call(uint64_t guest_pc, const std::vector<uint64_t> &arguments,
                     uint64_t max_steps = 1000000);
  A64CallResult CallNested(uint64_t guest_pc,
                           const std::vector<uint64_t> &arguments,
                           uint64_t max_steps = 1000000);

  uint64_t ReadX(int index) const;
  float ReadFloat(int index) const;
  double ReadDouble(int index) const;
  void SetReturnValue(uint64_t value) { WriteX(0, value); }
  void SetFloatReturn(float value);
  void SetDoubleReturn(double value);
  void RequestThreadExit(uint64_t value) {
    requested_termination_ = A64CallTermination::kExited;
    termination_requested_ = true;
    requested_return_value_ = value;
  }
  void RequestCancellation() {
    requested_termination_ = A64CallTermination::kCancelled;
    termination_requested_ = true;
  }
  void SetCancellationCheck(CancellationCheck check) {
    cancellation_check_ = std::move(check);
  }
  void SetSyscallHandler(SyscallHandler handler) {
    syscall_handler_ = std::move(handler);
  }
  void SetBoundaryCheck(BoundaryCheck check) {
    boundary_check_ = std::move(check);
  }
  void SetFaultHandler(FaultHandler handler) {
    fault_handler_ = std::move(handler);
  }
  A64FaultKind LastFault() const { return fault_kind_; }
  uint64_t FaultAddress() const { return fault_address_; }
  A64ThreadContext &context() { return context_; }
  bool IsNativeCompilableInstruction(uint32_t instruction) const;

private:
  enum class BlockRunResult {
    kNotApplicable,
    kExecuted,
    kRuntimeBoundary,
    kFailed,
  };
  struct DecodedBlock {
    uint64_t code_epoch = 0;
    std::vector<uint32_t> instructions;
  };
  struct NativeBlock {
    uint8_t* code = nullptr;
    size_t code_size = 0;
    uint64_t code_epoch = 0;
    size_t instruction_count = 0;
    size_t native_instruction_count = 0;
    bool runtime_boundary = false;
    size_t guest_code_offset = 0;
    size_t guest_code_size = 0;
    std::vector<NativeInstructionLocation> instructions;
  };
  bool Step(std::string *error);
  BlockRunResult ExecuteDecodedBlock(size_t *executed, std::string *error);
  BlockRunResult TryExecuteNativeBlock(size_t *executed, std::string *error);
  bool CompileNativeBlock(uint64_t guest_pc, size_t max_instructions,
                          std::string *error);
  void PurgeNativeBlocks();
  bool HandleExternal(uint64_t token, std::string *error);
  bool PollCancellation();
  bool ReadMemoryValue(uint64_t address, size_t size, uint64_t *value,
                       const char *operation, std::string *error);
  bool WriteMemoryValue(uint64_t address, size_t size, uint64_t value,
                        const char *operation, std::string *error);
  bool Fault(A64FaultKind kind, uint64_t address, const char *operation,
             std::string *error);
  void ClearExclusiveMonitor();
  bool ExecuteStructureLoadStore(uint32_t instruction, uint64_t current_pc,
                                 std::string *error);
  bool ExecuteStructureReplicate(uint32_t instruction, uint64_t current_pc,
                                 std::string *error);
  bool ExecuteStructureSingle(uint32_t instruction, uint64_t current_pc,
                              std::string *error);
  bool ExecuteVectorPairwise(uint32_t instruction, uint64_t current_pc,
                             bool *handled, std::string *error);
  bool ExecuteVectorComparison(uint32_t instruction, uint64_t current_pc,
                               bool *handled, std::string *error);
  bool ExecuteVectorIntegerUnary(uint32_t instruction, uint64_t current_pc,
                                 bool *handled, std::string *error);
  bool ExecuteVectorSaturatingNarrow(uint32_t instruction, uint64_t current_pc,
                                     bool *handled, std::string *error);
  bool ExecuteVectorSaturatingMultiplyHigh(uint32_t instruction,
                                           uint64_t current_pc, bool *handled,
                                           std::string *error);
  bool ExecuteVectorShiftNarrow(uint32_t instruction, uint64_t current_pc,
                                bool *handled, std::string *error);
  bool ExecuteVectorLongMultiply(uint32_t instruction, uint64_t current_pc,
                                 bool *handled, std::string *error);
  bool ExecuteFloatingPointSimd(uint32_t instruction, uint64_t current_pc,
                                bool *handled, std::string *error);
  bool ExecuteAtomicMemory(uint32_t instruction, uint64_t current_pc,
                           bool *handled, std::string *error);
  bool AccessVector(uint64_t address, int reg, size_t size, bool load,
                    std::string *error);
  bool MemoryFault(uint64_t address, const char *operation, std::string *error);

  uint64_t ReadZ(int index) const;
  uint64_t ReadSp() const;
  void WriteX(int index, uint64_t value);
  void WriteW(int index, uint32_t value);
  void WriteZ(int index, uint64_t value, bool width64);
  void WriteSp(uint64_t value);
  void SetNzcv(bool negative, bool zero, bool carry, bool overflow);
  bool ConditionHolds(uint32_t condition) const;

  GuestAddressSpace &address_space_;
  A64ThreadContext &context_;
  ExternalCall external_call_;
  SyscallHandler syscall_handler_;
  BoundaryCheck boundary_check_;
  FaultHandler fault_handler_;
  A64FaultKind fault_kind_ = A64FaultKind::kNone;
  uint64_t fault_address_ = 0;
  CancellationCheck cancellation_check_;
  bool termination_requested_ = false;
  A64CallTermination requested_termination_ = A64CallTermination::kReturned;
  uint64_t requested_return_value_ = 0;
  uint64_t exclusive_address_ = 0;
  uint64_t exclusive_value_ = 0;
  uint64_t exclusive_value_2_ = 0;
  uint64_t exclusive_epoch_ = 0;
  size_t exclusive_size_ = 0;
  bool exclusive_pair_ = false;
  std::unordered_map<uint64_t, DecodedBlock> block_cache_;
  std::unordered_map<uint64_t, NativeBlock> native_blocks_;
  std::deque<uint64_t> native_block_order_;
  uint64_t native_code_epoch_ = 0;
  bool injected_instruction_active_ = false;
  uint32_t injected_instruction_ = 0;
};

} // namespace dexvm::nativevm
