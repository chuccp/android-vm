#pragma once

#include <cstddef>
#include <cstdint>
#include <atomic>
#include <deque>
#include <functional>
#include <initializer_list>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nativevm/a64_thread_context.h"
#include "nativevm/vm_address_space.h"

namespace nestvm::nativevm {

void SetDiagThrowPc(uint64_t pc);
int DiagTlsHeldMutexCount();
void DiagTlsResetHeld();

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
  static std::atomic<bool> enabled{true};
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
inline std::atomic<uint64_t>& A64JitChainHitStorage() {
  static std::atomic<uint64_t> hits{0};
  return hits;
}
inline uint64_t A64JitChainHitCount() {
  return A64JitChainHitStorage().load(std::memory_order_relaxed);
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
std::string A64JitFallbackTopString();
std::string A64JitBoundaryTopString();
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
inline constexpr size_t kA64JitNativeBlockLimit = 49152;

struct A64CallResult {
  bool ok = false;
  uint64_t value = 0;
  // AAPCS64: F/D return values arrive in v0 and are not part of value/x0.
  // Capture them before nested calls restore the caller's CPU context.
  float float_value = 0.0f;
  double double_value = 0.0;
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

struct A64JitBlockMeta {
  uintptr_t code_begin = 0;
  uintptr_t code_end = 0;
  const NativeInstructionLocation* instructions = nullptr;
  size_t instruction_count = 0;
  uint64_t block_pc = 0;
  // Host register holding guest x18 while this block executes; -1 when the
  // block never touches guest x18 and host x18 stays the JIT frame pointer.
  int guest_x18_host_reg = -1;
  // Inline chain-cache key: block_pc | (uses_fp_or_vector ? 1 : 0)，用于区分
  // 纯整数块与保留 SIMD/FP 状态的块，避免跨类型链式跳转破坏 FP 寄存器状态。
  uint64_t chain_key = 0;
};


class A64Cpu {
public:
  using ExternalCall =
      std::function<bool(uint64_t token, A64Cpu &cpu, std::string *error)>;
  using CancellationCheck = bool (*)(void *ctx);
  using SyscallHandler = std::function<bool(A64Cpu &cpu, std::string *error)>;
  using BoundaryCheck =
      bool (*)(void *ctx, A64Cpu &cpu, std::string *error);
  using FaultHandler =
      std::function<bool(A64FaultKind kind, A64Cpu &cpu, std::string *error)>;

  A64Cpu(GuestAddressSpace &address_space, A64ThreadContext &context,
         ExternalCall external_call);
  ~A64Cpu();

  bool SetStack(uintptr_t stack_base, size_t stack_size, std::string *error);
  A64CallResult Call(uint64_t guest_pc, const std::vector<uint64_t> &arguments,
                     uint64_t max_steps = 1000000);
  A64CallResult Call(uint64_t guest_pc, const uint64_t *arguments, size_t count,
                     uint64_t max_steps = 1000000);
  // 花括号参数列表优先绑定到 initializer_list，避免 {} 被误解析为
  // (const uint64_t*, size_t count) 而传入空指针。
  A64CallResult Call(uint64_t guest_pc, std::initializer_list<uint64_t> arguments,
                     uint64_t max_steps = 1000000) {
    return Call(guest_pc, arguments.begin(), arguments.size(), max_steps);
  }
  // AAPCS64/JNI typed call：gp 写入 x0..x7，fp 写入 v0..v7（原始位型），
  // 超出寄存器的 GP/FP 参数按声明顺序依次放入 stack（每槽 8 字节）。
  A64CallResult CallTyped(uint64_t guest_pc, const uint64_t *gp, size_t gp_count,
                          const uint64_t *fp, size_t fp_count,
                          const uint64_t *stack_arguments, size_t stack_count,
                          uint64_t max_steps = 1000000);
  A64CallResult CallTypedNested(uint64_t guest_pc, const uint64_t *gp, size_t gp_count,
                                const uint64_t *fp, size_t fp_count,
                                const uint64_t *stack_arguments, size_t stack_count,
                                uint64_t max_steps = 1000000);
  A64CallResult CallNested(uint64_t guest_pc,
                           const std::vector<uint64_t> &arguments,
                           uint64_t max_steps = 1000000);
  A64CallResult CallNested(uint64_t guest_pc, const uint64_t *arguments,
                           size_t count, uint64_t max_steps = 1000000);
  A64CallResult CallNested(uint64_t guest_pc,
                           std::initializer_list<uint64_t> arguments,
                           uint64_t max_steps = 1000000) {
    return CallNested(guest_pc, arguments.begin(), arguments.size(), max_steps);
  }

  uint64_t ReadX(int index) const;
  uint64_t ReadStackPointer() const { return ReadSp(); }
  bool ReadGuestMemory(uint64_t address, void* out, size_t size) const {
    return address_space_.Read(address, out, size);
  }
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
  void SetCancellationCheck(CancellationCheck check, void *ctx = nullptr) {
    cancellation_check_ = check;
    cancellation_check_ctx_ = ctx;
  }
  void SetSyscallHandler(SyscallHandler handler) {
    syscall_handler_ = std::move(handler);
  }
  void SetBoundaryCheck(BoundaryCheck check, void *ctx = nullptr) {
    boundary_check_ = check;
    boundary_check_ctx_ = ctx;
  }
  void FlushJitStats();
  // fork() 后子进程与父进程共享 memfd 上的 JIT 双映射代码页；子进程写入新
  // 编译块会覆盖父进程正在执行的代码。子进程必须在返回 guest 前把本 CPU 的
  // JIT 代码块复制到新的私有 memfd 并原地重映射。
  void PrivatizeJitCodeAfterForkChild();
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
    uint8_t* code_rw = nullptr;
    size_t code_size = 0;
    bool dual_mapped = false;
    uint64_t code_epoch = 0;
    size_t instruction_count = 0;
    size_t native_instruction_count = 0;
    bool runtime_boundary = false;
    bool uses_fp_or_vector = false;
    uint32_t chain_exec_count = 0;
    uint64_t compile_id = 0;
    size_t chain_entry_offset = 0;
    size_t guest_code_offset = 0;
    size_t guest_code_size = 0;
    std::vector<NativeInstructionLocation> instructions;
    A64JitBlockMeta meta;
  };
  bool Step(std::string *error, bool check_boundary = true);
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
  BoundaryCheck boundary_check_ = nullptr;
  void *boundary_check_ctx_ = nullptr;
  FaultHandler fault_handler_;
  A64FaultKind fault_kind_ = A64FaultKind::kNone;
  uint64_t fault_address_ = 0;
  CancellationCheck cancellation_check_ = nullptr;
  void *cancellation_check_ctx_ = nullptr;
  // 最近一次完整取消检查所见的全局取消代次；代次未变直接返回 false。
  uint64_t cancel_poll_epoch_ = ~0ull;
  uint64_t pending_jit_execs_ = 0;
  uint64_t pending_jit_insns_ = 0;
  bool termination_requested_ = false;
  // 每线程/JIT 热路径一次性状态：避免每个原生基本块都走 TLS descriptor /
  // sigaction 回读 / sigaltstack 检查（dlopen 库的 thread_local 每次都要动态解析）。
  bool jit_fault_handlers_ready_ = false;
  bool thread_signal_stack_ready_ = false;
  uint32_t jit_handler_drift_counter_ = 0;
  A64CallTermination requested_termination_ = A64CallTermination::kReturned;
  uint64_t requested_return_value_ = 0;
  uint64_t exclusive_address_ = 0;
  uint64_t exclusive_value_ = 0;
  uint64_t exclusive_value_2_ = 0;
  uint64_t exclusive_epoch_ = 0;
  size_t exclusive_size_ = 0;
  bool exclusive_pair_ = false;
  bool exclusive_monitor_registered_ = false;
  std::unordered_map<uint64_t, DecodedBlock> block_cache_;
  std::unordered_map<uint64_t, NativeBlock> native_blocks_;
  std::deque<std::pair<uint64_t, uint64_t>> native_block_order_;
  uint64_t native_block_compile_seq_ = 0;
  struct ChainCacheEntry {
    uint64_t key = 0;
    const A64JitBlockMeta* meta = nullptr;
    uintptr_t entry = 0;
    uint64_t padding = 0;
  };
  static constexpr size_t kChainCacheSize = 65536;
  alignas(64) ChainCacheEntry chain_cache_[kChainCacheSize] = {};
  struct NativeBlockCacheEntry {
    uint64_t epoch = 0;
    uint64_t pc = 0;
    NativeBlock* block = nullptr;
  };
  static constexpr size_t kNativeBlockCacheSize = 16384;
  std::array<NativeBlockCacheEntry, kNativeBlockCacheSize> native_block_cache_{};
  uint64_t native_block_table_epoch_ = 1;
  // 淘汰/失效 JIT 块时回收的可执行页，下一块编译按页大小复用，避免反复
  // mmap/munmap 系统调用；上限 32 页防止缓存收缩后常驻过多内存。
  struct JitCodeChunk {
    uint8_t* rw = nullptr;
    uint8_t* rx = nullptr;
    size_t size = 0;
    size_t used = 0;
    std::vector<std::pair<size_t, size_t>> free_extents;
  };
  std::vector<JitCodeChunk> native_code_chunks_;
  bool AllocateNativeCode(size_t size, uint8_t** code, uint8_t** code_rw,
                          size_t* mapped_size, bool* dual_mapped,
                          std::string* error);
  void ReleaseNativeCodeExtent(uint8_t* code, size_t size);
  bool EvictOldestNativeBlockForSpace(size_t aligned_size);
  bool GrowDualMappedChunk(size_t size, uint8_t** code, uint8_t** code_rw,
                           std::string* error);
  std::unordered_map<size_t, std::vector<uint8_t*>> native_code_pool_;
  size_t native_code_pool_pages_ = 0;
  uint64_t native_code_epoch_ = 0;
  bool injected_instruction_active_ = false;
  uint32_t injected_instruction_ = 0;
};

} // namespace nestvm::nativevm
