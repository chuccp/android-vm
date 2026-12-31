#pragma once

#include <cstddef>
#include <cstdint>
#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <initializer_list>
#include <new>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nativevm/a64_thread_context.h"
#include "nativevm/native_types.h"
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
uint64_t A64DirectGuestCallCount();
// 直执行 guest 调用字：NativeRuntime 拥有并只追加发布不可变 vector；
// A64Cpu 只读指针（原子替换），未启用直执行时每个 Run 循环只多一次判空。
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
// 进程级 nativevm 计数（内存诊断）：存活 A64Cpu 数与已映射 JIT 代码字节数。
inline std::atomic<int64_t>& A64CpuLiveCountStorage() {
  static std::atomic<int64_t> cpus{0};
  return cpus;
}
inline std::atomic<int64_t>& A64JitCodeBytesStorage() {
  static std::atomic<int64_t> bytes{0};
  return bytes;
}
// 当前存活 JIT 块占用的实际代码字节数（块粒度、64B 对齐）。预算按它计算：
// 旧口径按 chunk 映射总量计费，256KB/线程的最小 chunk 让百来个 guest 线程
// 仅「每线程第一页」就吃掉 40+MB 预算，预算很早见底后触发 2e7 次拒绝与
// 大量淘汰/重编译。mapped 字节仍由 A64JitCodeBytesStorage 记录用于日志。
inline std::atomic<int64_t>& A64JitCodeLiveBytesStorage() {
  static std::atomic<int64_t> bytes{0};
  return bytes;
}
// 进程级 JIT 代码预算：每个 guest 线程原本各占一份代码缓存，几十个线程叠加
// 后常驻代码可达数百 MB（直装同一份 native 代码只映射一次）。超预算后新块
// 不再编译，回落解释执行，保证 JIT 代码总量有上限。
// 实测 32MB 预算即可完整加载大型应用首页/地图，且 JIT PSS
// 比 64MB 默认低约 11MB（冷块会按预算淘汰，不触发上限冻结）。
inline constexpr int64_t kA64JitCodeBudgetBytes = 64 * 1024 * 1024;
// 实际生效的进程级代码预算（字节）：默认取 kA64JitCodeBudgetBytes，可用
// debug.nestvm.jitbudget=<MB>（64..1024）覆盖，用于设备侧量化「代码预算 vs 帧率」。
int64_t A64JitCodeBudget();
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
// 每线程块上限：32768 块，防止单线程把全局块额度吃满。实测 8192 时热线程
// 会在每线程表上反复 FIFO 淘汰 + 重编译（09:46 实验 90s 内 9 万次淘汰），
// 实际常驻由全局块上限与代码预算约束，每线程上限只需防止独占。
inline constexpr size_t kA64JitNativeBlockLimit = 4096;
// 进程级块上限：块元数据实测 ~136B(NativeBlock)+map/deque 项，JIT 代码 ~0.7KB/块。
// 采用带租约摘除的近似 LRU 淘汰。32768 可省 ~35MB 代码/元数据，但持续运行
// 遇到大工作集时重编译停顿明显（实测 max_gap 8.7s / mean 29ms）；65536 在
// 16384 热度门槛下稳态 mean_gap 22ms，内存仍显著低于直装，故保留 65536。
inline constexpr size_t kA64JitGlobalBlockLimit = 65536;
// 可由 debug.nestvm.jitblocks 覆盖。
size_t A64JitGlobalBlockLimit();
// JIT 热度门槛：guest PC 需解释执行达到该次数才编译；0 表示执行即编译。
// 默认 4096：冷代码留在解释器里，不占代码页与块元数据。实测（大型应用启动 40s）：
// 执行即编译时 387 万次编译、92% 是淘汰后的重编译、JIT 代码 267MB；
// 门槛 16 时编译降到 19.6 万次、JIT 代码 89MB，内存与 CPU 抖动同时大幅下降。
// 解释器不认识的指令由 TryArmInterpreterJitFallback 强制编译并重试；
// debug.nestvm.jitthreshold=N 可覆盖（0 = 恢复执行即编译）。
inline constexpr uint32_t kA64JitHotnessThreshold = 64;
uint32_t A64JitHotnessThreshold();
// 因热度不足而推迟编译的次数，以及因全局块预算被拒绝编译的次数。
inline std::atomic<uint64_t>& A64JitDeferredStorage() {
  static std::atomic<uint64_t> deferred{0};
  return deferred;
}
inline std::atomic<uint64_t>& A64JitBudgetRefusalStorage() {
  static std::atomic<uint64_t> refusals{0};
  return refusals;
}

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

// 每条 guest 指令的宿主代码偏移 + 指令字。guest PC 不入表：表项按序追加，
// 恒为 block_pc + index*4，由 ResolveJitGuestPcFrom 推导。每条从 24B 降到 8B，
// 实测 23 万块 × 约 10.5 条/块约省 40MB 常驻元数据。
struct NativeInstructionLocation {
  uint32_t code_offset = 0;
  uint32_t instruction = 0;
};

struct A64JitBlockMeta {
  uintptr_t code_begin = 0;
  uintptr_t code_end = 0;
  const NativeInstructionLocation* instructions = nullptr;
  uint64_t block_pc = 0;
  // Inline chain-cache key: block_pc | (uses_fp_or_vector ? 1 : 0)，用于区分
  // 纯整数块与保留 SIMD/FP 状态的块，避免跨类型链式跳转破坏 FP 寄存器状态。
  uint64_t chain_key = 0;
  uint32_t instruction_count = 0;
  // Host register holding guest x18 while this block executes; -1 when the
  // block never touches guest x18 and host x18 stays the JIT frame pointer.
  int32_t guest_x18_host_reg = -1;
};
static_assert(sizeof(A64JitBlockMeta) == 48, "A64JitBlockMeta compact layout");

// 跨线程共享的已编译块：进程内同一 GuestAddressSpace 的同一 guest_pc 只编译
// 一份机器码，由所有线程以引用计数租约共享（此前每线程各自编译一份，实测
// 200+ 线程下唯一 PC 仅 ~17.6 万，累计编译却超过 120 万块、反复淘汰重编译）。
struct NativeBlock {
  // 字段重排 + 32/16 位整数压缩 + 移除编译后不再读取的冗余字段：
  // 192B -> 112B（移除编译后不再读取的 code_rw，热路径更少 cache line）。
  uint8_t* code = nullptr;
  uint64_t code_epoch = 0;
  uint64_t guest_pc = 0;
  uintptr_t address_space_key = 0;
  A64JitBlockMeta meta;
  // 指令定位项（NativeInstructionLocation[]）紧跟在 NativeBlock 尾部做单次
  // 分配：省去每块 vector 对象（24B→0）与独立堆块/allocator 元数据。
  uint32_t code_size = 0;
  uint32_t chain_entry_offset = 0;
  uint32_t guest_code_offset = 0;
  uint32_t guest_code_size = 0;
  uint32_t native_instruction_count = 0;
  std::atomic<uint32_t> ref_count{0};
  uint16_t instruction_count = 0;
  uint8_t dual_mapped = 0;
  uint8_t runtime_boundary = 0;
  uint8_t uses_fp_or_vector = 0;
  uint8_t retired = 0;  // 已从全局表摘除、仅等各线程租约释放后回收元数据
  // 最近一次确认该块所在 GuestRange 代码代次仍有效的 touch 序号（快速校验用）。
  std::atomic<uint32_t> validated_touch_seq{0};
  // 全局共享缓存的 LRU 链表（仅在表中时挂接；cache_prev 朝更新端）。
  NativeBlock* cache_prev = nullptr;
  NativeBlock* cache_next = nullptr;

  NativeInstructionLocation* instructions_data() {
    return reinterpret_cast<NativeInstructionLocation*>(this + 1);
  }
  const NativeInstructionLocation* instructions_data() const {
    return reinterpret_cast<const NativeInstructionLocation*>(this + 1);
  }
  static NativeBlock* Allocate(size_t instruction_location_count) {
    void* mem = ::operator new(sizeof(NativeBlock) +
                               instruction_location_count *
                                   sizeof(NativeInstructionLocation));
    return new (mem) NativeBlock();
  }
  static void Free(NativeBlock* block) {
    if (block == nullptr) return;
    ::operator delete(static_cast<void*>(block));
  }
};

// 会话挂起时回收该 GuestAddressSpace 的全部共享块（代码页 punch-hole 归还，
// 仍被线程本地租约引用的 NativeBlock 元数据延后到租约释放再 free）。
void RetireSharedNativeBlocksForAddressSpace(uintptr_t address_space_key);
// 诊断：查询宿主地址落在哪个共享 JIT 块的代码区间，返回 guest_pc 与块起址/大小。
// 仅由显式诊断开关调用，不参与热路径。
bool NestVmLookupJitCodeAddress(uint64_t host_address, uint64_t* guest_pc,
                                uint64_t* block_base, uint64_t* block_size);

// 每线程对共享块的租约：LRU 时间戳、编译序号与 mandatory 标记是本线程私有的。
struct NativeBlockLease {
  NativeBlock* block = nullptr;
  uint32_t compile_id = 0;
  // 31 位 LRU 时间戳 + 1 位 mandatory；96k+ 租约节点从 24B 压到 16B。
  uint32_t last_use_tick : 31;
  uint32_t mandatory : 1;
};
static_assert(sizeof(NativeBlockLease) == 16, "NativeBlockLease compact layout");


// 直执行入口布隆过滤器：JIT 内联链式出口用同一张表快速判断目标 PC 是否
// 已是原生直执行入口；只增不减（无假阴性），误报只多一次 C++ 分派。
constexpr size_t kNativeDirectBloomSize = 131072;
uint8_t* NativeDirectBloomTable();
void NoteNativeDirectEntry(uint64_t pc);

extern "C" uint64_t NestVmResolveDirectExternalStub(uint64_t token);
extern "C" uint64_t NestVmRewriteDirectGuestCodePointer(uint64_t value);
extern "C" uint64_t NestVmResolveDirectGuestCallStub(uint64_t stub);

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
  bool CallNestedFromContext(uint64_t target, uint64_t stack_pointer,
                             uint64_t out_x[2], uint8_t out_v0[16],
                             A64CallResult *result);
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
  bool IsTerminationRequested() const { return termination_requested_; }
  // 直执行 compat 桥接内轮询取消：guest 热点函数内部循环频繁调用外部导入时，
  // 也能在会话关闭/切换时及时退出，而不是无限占用 carrier 线程。
  bool PollDirectCancellation() { return termination_requested_ || PollCancellation(); }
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
  // 会话挂起且当前线程不在 A64 调用栈内时，释放本线程 JIT 块租约（后台 App
  // 不再占用全局 JIT 块预算/代码页）；切回前台后由热度表重新编译热点。
  bool ReleaseNativeBlocksForSessionSuspend();
  // fork() 后子进程与父进程共享 memfd 上的 JIT 双映射代码页；子进程写入新
  // 编译块会覆盖父进程正在执行的代码。子进程必须在返回 guest 前把本 CPU 的
  // JIT 代码块复制到新的私有 memfd 并原地重映射。
  void PrivatizeJitCodeAfterForkChild();
  void SetFaultHandler(FaultHandler handler) {
    fault_handler_ = std::move(handler);
  }
  // 原生直执行入口表（升序、不可变 vector，由 NativeRuntime 持有生命周期）。
  void SetDirectGuestEntries(const std::vector<uint64_t>* entries) {
    direct_guest_entries_.store(entries, std::memory_order_release);
    const uint64_t bloom =
        (entries != nullptr && !entries->empty())
            ? reinterpret_cast<uint64_t>(NativeDirectBloomTable())
            : 0;
    __atomic_store_n(&context_.direct_entry_bloom, bloom,
                     __ATOMIC_RELEASE);
  }
  // 通用热函数发现采样钩子：JIT 块分派循环每 64 个块回调一次块入口 PC，
  // 由 NativeRuntime 侧的 DirectGuestAutoOptimizer 做热点统计与安全函数提升。
  using DirectHotCallback = void (*)(void*, uint64_t);
  void SetDirectHotCallback(DirectHotCallback callback, void* ctx) {
    direct_hot_callback_ = callback;
    direct_hot_ctx_ = ctx;
  }
  A64FaultKind LastFault() const { return fault_kind_; }
  uint64_t FaultAddress() const { return fault_address_; }
  A64ThreadContext &context() { return context_; }
  // 直执行 guest 代码内命中 compat 导入时，由宿主桥接恢复 guest 参数到
  // context 后调用这里，复用解释器/JIT 的完整外部符号分派表。
  bool DispatchDirectExternal(uint64_t token, std::string *error) {
    if (!external_call_) {
      if (error != nullptr) *error = "nativevm: external call unavailable";
      return false;
    }
    if (!external_call_(token, *this, error)) return false;
    // 直执行代码不能跳到裸 token 伪地址；兼容实现若返回外部函数指针
    // （eglGetProcAddress/dlsym/GL 过程地址等），统一替换成 guest 可执行 stub。
    if (IsExternalThunkAddress(context_.x[0])) {
      const uint64_t stub = NestVmResolveDirectExternalStub(context_.x[0]);
      if (stub != 0) context_.x[0] = stub;
    }
    // dlsym/回调查询等兼容实现也可能返回指向 JIT-only/加固 guest 模块的
    // 函数地址；直执行代码不能直接跳未 RX 页，统一改写成 guest-call stub。
    context_.x[0] = NestVmRewriteDirectGuestCodePointer(context_.x[0]);
    return true;
  }
  bool IsNativeCompilableInstruction(uint32_t instruction) const;

private:
  enum class BlockRunResult {
    kNotApplicable,
    kExecuted,
    kRuntimeBoundary,
    kFailed,
  };
  struct DecodedBlock {
    // 内联 32 条指令，避免每个缓存项再各自堆分配一个 vector（解释回退高频
    // 换入换出时，每个未命中都会产生 vector 分配 + unordered_map 节点分配）。
    static constexpr size_t kMaxInstructions = 32;
    uint64_t code_epoch = 0;
    uint32_t count = 0;
    uint32_t touch_seq = 0;
    uint32_t instructions[kMaxInstructions] = {};
  };
  bool Step(std::string *error, bool check_boundary = true);
  BlockRunResult ExecuteDecodedBlock(size_t *executed, std::string *error);
  BlockRunResult TryExecuteNativeBlock(size_t *executed, std::string *error);
  bool CompileNativeBlock(uint64_t guest_pc, size_t max_instructions,
                          std::string *error);
  void PurgeNativeBlocks();
  bool IsNativeBlockCodeValid(NativeBlock* block);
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
  bool ExecuteVectorAcrossLanes(uint32_t instruction, uint64_t current_pc,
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
  // ExecuteFloatingPointSimd 按执行顺序拆出的分段实现（语义与原单函数一致：
  // 未命中返回 true 且不修改 *handled，命中则置 *handled = true）。
  bool ExecuteFpScalar(uint32_t instruction, uint64_t current_pc, bool *handled,
                       std::string *error);
  bool ExecuteFpSimdCopy(uint32_t instruction, uint64_t current_pc,
                         bool *handled, std::string *error);
  bool ExecuteFpSimdWide(uint32_t instruction, uint64_t current_pc,
                         bool *handled, std::string *error);
  bool ExecuteFpSimdByElement(uint32_t instruction, uint64_t current_pc,
                              bool *handled, std::string *error);
  bool ExecuteFpSimdFloat(uint32_t instruction, uint64_t current_pc,
                          bool *handled, std::string *error);
  bool ExecuteScalarCtrl(uint32_t instruction, uint64_t current_pc,
                         bool *handled, std::string *error);
  bool ExecuteScalarAlu(uint32_t instruction, uint64_t current_pc,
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
  std::atomic<const std::vector<uint64_t>*> direct_guest_entries_{nullptr};
  DirectHotCallback direct_hot_callback_ = nullptr;
  void* direct_hot_ctx_ = nullptr;
  uint32_t direct_hot_tick_ = 0;
  A64FaultKind fault_kind_ = A64FaultKind::kNone;
  uint64_t fault_address_ = 0;
  CancellationCheck cancellation_check_ = nullptr;
  void *cancellation_check_ctx_ = nullptr;
  // 最近一次完整取消检查所见的全局取消代次；代次未变直接返回 false。
  uint64_t cancel_poll_epoch_ = ~0ull;
  uint64_t pending_jit_execs_ = 0;
  uint64_t pending_jit_insns_ = 0;
  // 本线程当前 A64Cpu::Call 嵌套深度；用于判断 GuestSessionMaybeSuspend 时
  // 是否仍有 JIT/解释执行栈帧引用块代码，只有深度 0 才允许回收全部租约。
  int active_call_depth_ = 0;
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
  // 解码块缓存：固定 64 槽直接映射，按需 calloc（热路径零堆分配）。
  // 之前用 unordered_map<uint64_t, DecodedBlock>（每项 144B 内联 + 节点/桶），
  // 解释回退换入换出时 25s 内产生 400 万次 insert/erase 小堆分配/释放，
  // 既是 scudo primary 碎片/常驻的推手，也拖慢 UI 线程。直接映射槽命中与否
  // 只影响是否重新解码 32 条指令（几十次 guest 取指），不占额外语义。
  struct DecodedBlockCacheSlot {
    uint64_t pc = 0;
    DecodedBlock block;
  };
  static constexpr size_t kDecodedBlockLimit = 64;
  DecodedBlockCacheSlot* decoded_block_cache_ = nullptr;
  std::unordered_map<uint64_t, NativeBlockLease> native_blocks_;
  std::deque<std::pair<uint64_t, uint32_t>> native_block_order_;
  uint32_t jit_use_tick_ = 0;
  uint32_t chain_touch_tick_ = 0;
  uint32_t native_block_compile_seq_ = 0;
  struct ChainCacheEntry {
    uint64_t key;
    const A64JitBlockMeta* meta;
    uintptr_t entry;
    uint64_t padding;
  };
  // 直接映射链缓存：256 槽 × 32B = 8KB/线程（原 512 槽 = 16KB/线程）。
  // 链缓存只是块间直接跳转的快速通道，未命中会回落到 C++ 块查找（同样正确）。
  // 首次编译前 calloc 一次：大块 calloc 走匿名映射，未触碰的页不常驻。
  static constexpr size_t kChainCacheSize = 4096;
  ChainCacheEntry* chain_cache_ = nullptr;
  // 链式出口未命中目标的一次性编译提示：该目标已处于热点 JIT 循环中，
  // 下一次分派直接绕过热度门槛编译，避免继续落回解码块解释器。
  uint64_t chain_exit_hot_pc_ = 0;
  // 复用的临时向量：TouchChainResidentSharedBlocks / TrimLocalNativeBlockTable
  // 在热路径上被调用数万次，之前每次 reserve(256) 产生 200+MB/30s 的
  // malloc/free 抖动（bigalloc 实测），并把 scudo 的 PSS 撑大。
  std::vector<const A64JitBlockMeta*> jit_hot_meta_scratch_;
  std::vector<NativeBlock*> jit_hot_block_scratch_;
  struct NativeBlockCacheEntry {
    uint64_t epoch;
    uint64_t pc;
    NativeBlock* block;
    NativeBlockLease* lease;
  };
  // 256 槽 × 32B = 8KB/线程（原 512 槽 = 16KB/线程），按需分配。
  static constexpr size_t kNativeBlockCacheSize = 512;
  NativeBlockCacheEntry* native_block_cache_ = nullptr;
  bool EnsureExecutionTables();
  // 解释器在 JIT 可编译的指令上报 kIll 时，改为强制编译该块并原地重试：
  // 热度门槛把冷代码交给解释器后，解释器缺口不能再以 guest SIGILL 暴露。
  uint64_t force_jit_pc_ = 0;
  bool force_jit_armed_ = false;
  uint32_t interpreter_fallback_retries_ = 65536;
  // 本次编译是否为「必须编译」（解释器跑不了该块）。必须编译的块不受任何
  // 预算约束：拒绝它们等于让解释器以 guest SIGILL 结束。
  bool compile_mandatory_ = false;
  bool TryArmInterpreterJitFallback(const std::string& error);
  uint64_t native_block_table_epoch_ = 1;
  bool AllocateNativeCode(size_t size, uint8_t** code, uint8_t** code_rw,
                          size_t* mapped_size, bool* dual_mapped,
                          std::string* error, bool mandatory = false);
  void ReleaseNativeCodeExtent(uint8_t* code, size_t size);
  // max_evictions：本次最多淘汰多少个块（过期条目不计）。默认不限，保持既有口径；
  // mandatory 块超预算回收时传小上限，避免碎片下把整线程块表清空造成重编译抖动。
  bool EvictOldestNativeBlockForSpace(
      size_t aligned_size, size_t max_evictions = static_cast<size_t>(-1),
      bool require_cold = false);
  void TrimLocalNativeBlockTable();
  void TouchChainResidentSharedBlocks();
  uint64_t native_code_epoch_ = 0;
  bool injected_instruction_active_ = false;
  uint32_t injected_instruction_ = 0;
  // 调试：debug.nestvm.cputrace=1 时记录解释器最近执行的指令与 x0..x3，
  // 用于定位 guest 寄存器在原生库内被写成异常值的来源指令。
  struct FaultTraceEntry {
    uint64_t pc = 0;
    uint64_t x0 = 0;
    uint64_t x1 = 0;
    uint64_t x2 = 0;
    uint64_t x3 = 0;
    uint32_t insn = 0;
  };
  static constexpr size_t kFaultTraceSlots = 32;
  FaultTraceEntry fault_trace_[kFaultTraceSlots] = {};
  uint64_t fault_trace_count_ = 0;
};

} // namespace nestvm::nativevm
