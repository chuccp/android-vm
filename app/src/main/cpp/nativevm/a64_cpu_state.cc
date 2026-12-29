#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_cpu_jit_internal.h"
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
#include <sys/system_properties.h>
#endif

#include "nativevm/native_types.h"


namespace nestvm::nativevm {
using namespace a64_internal;

A64Cpu::A64Cpu(GuestAddressSpace& address_space, A64ThreadContext& context,
               ExternalCall external_call)
    : address_space_(address_space), context_(context),
      external_call_(std::move(external_call)) {
  context_.direct_cpu = this;
  A64CpuLiveCountStorage().fetch_add(1, std::memory_order_relaxed);
}

// 解释器不支持、但 JIT 支持的指令：强制编译该块并从故障指令重试，而不是把
// kIll 当作 guest SIGILL 上报。每 CPU 重试次数有上限，防止 JIT 也失败时死循环。
bool A64Cpu::TryArmInterpreterJitFallback(const std::string& error) {
  if (!A64JitEnabled()) return false;
#if defined(__ANDROID__)
  // debug.nestvm.jitfallback=0 可关闭兜底，用于设备侧 A/B（关闭后解释器缺口
  // 恢复为原来的 guest SIGILL 口径）。
  static std::atomic<int> fallback_enabled{-1};
  int enabled = fallback_enabled.load(std::memory_order_relaxed);
  if (enabled < 0) {
    char buffer[PROP_VALUE_MAX] = {};
    enabled = (__system_property_get("debug.nestvm.jitfallback", buffer) > 0 &&
               std::strcmp(buffer, "0") == 0) ? 0 : 1;
    fallback_enabled.store(enabled, std::memory_order_relaxed);
  }
  if (enabled == 0) return false;
#endif
  // 只接「解释器不认识这条指令」：kIll，或错误串里明确写着 unsupported。
  // 内存/对齐/浮点异常等真实运行期故障不接，保持原有 guest 信号语义。
  if (fault_kind_ != A64FaultKind::kNone && fault_kind_ != A64FaultKind::kIll) {
    return false;
  }
  const bool unsupported = fault_kind_ == A64FaultKind::kIll ||
                           error.find("unsupported") != std::string::npos;
  if (!unsupported) return false;
  if (interpreter_fallback_retries_ == 0) return false;
  const uint64_t pc = fault_address_ != 0 ? fault_address_ : context_.pc;
  uint32_t instruction = 0;
  if (pc == 0 || !address_space_.ReadU32(pc, &instruction)) return false;
  const bool compilable = IsNativeCompilableInstruction(instruction);
#if defined(__ANDROID__)
  static std::atomic<uint32_t> fallback_logs{0};
  if (fallback_logs.fetch_add(1, std::memory_order_relaxed) < 48) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJitFallback",
                        "interpreter gap pc=0x%llx insn=%08x jit_compilable=%d "
                        "retries_left=%u err=%s",
                        static_cast<unsigned long long>(pc), instruction,
                        compilable ? 1 : 0, interpreter_fallback_retries_,
                        error.c_str());
  }
#endif
  if (!compilable) return false;
  --interpreter_fallback_retries_;
  context_.pc = pc;
  force_jit_pc_ = pc;
  force_jit_armed_ = true;
  fault_kind_ = A64FaultKind::kNone;
  return true;
}

// 每线程 JIT 表按需分配：链缓存 64KB + 块缓存 24KB + 热度表 64KB。calloc 的
// 大块走匿名映射，只有真正写入的槽位才常驻，空闲 guest 线程不付物理内存。
bool A64Cpu::EnsureJitTables() {
  // 热路径每次进入 JIT 都需要热度表；链缓存 / 块缓存只有真正命中或编译出
  // 共享块后才需要。把 64KB 热度表和 32KB 执行表拆开，绝大多数只做解释器
  // 冷代码或挂起后的空闲线程不再为 chain/native cache 付物理页。
  if (jit_hotness_ == nullptr) {
    jit_hotness_ = static_cast<JitHotnessEntry*>(
        std::calloc(kJitHotnessSize, sizeof(JitHotnessEntry)));
    if (jit_hotness_ == nullptr) return false;
  }
  return true;
}

bool A64Cpu::EnsureExecutionTables() {
  static_assert(kChainCacheSize == (size_t{1} << kChainCacheBits) &&
                    kNativeBlockCacheSize == (size_t{1} << 8),
                "generated chain hash/ubfx and NativeBlockCacheSlot assume "
                "these table sizes");
  if (chain_cache_ == nullptr) {
    chain_cache_ = static_cast<ChainCacheEntry*>(
        std::calloc(kChainCacheSize, sizeof(ChainCacheEntry)));
    if (chain_cache_ == nullptr) return false;
  }
  if (native_block_cache_ == nullptr) {
    native_block_cache_ = static_cast<NativeBlockCacheEntry*>(
        std::calloc(kNativeBlockCacheSize, sizeof(NativeBlockCacheEntry)));
    if (native_block_cache_ == nullptr) return false;
  }
  return true;
}

A64Cpu::~A64Cpu() {
  if (exclusive_monitor_registered_) {
    address_space_.ReleaseExclusiveMonitor();
    exclusive_monitor_registered_ = false;
  }
  PurgeNativeBlocks();
  std::free(chain_cache_);
  chain_cache_ = nullptr;
  std::free(native_block_cache_);
  native_block_cache_ = nullptr;
  std::free(decoded_block_cache_);
  decoded_block_cache_ = nullptr;
  std::free(jit_hotness_);
  jit_hotness_ = nullptr;
  A64CpuLiveCountStorage().fetch_sub(1, std::memory_order_relaxed);
}

void A64Cpu::PurgeNativeBlocks() {
  for (auto& kv : native_blocks_) {
    if (kv.second.block != nullptr) {
      ReleaseSharedNativeBlock(kv.second.block);
      kv.second.block = nullptr;
    }
  }
  native_blocks_.clear();
  native_block_order_.clear();
  if (chain_cache_ != nullptr) {
    for (size_t index = 0; index < kChainCacheSize; ++index) {
      chain_cache_[index].key = 0;
      chain_cache_[index].meta = nullptr;
      chain_cache_[index].entry = 0;
    }
  }
  if (native_block_cache_ != nullptr) {
    for (size_t index = 0; index < kNativeBlockCacheSize; ++index) {
      native_block_cache_[index] = NativeBlockCacheEntry{};
    }
  }
  context_.active_jit_meta = nullptr;
  ++native_block_table_epoch_;
}

bool A64Cpu::ReleaseNativeBlocksForSessionSuspend() {
  // 仅当本线程没有处于 JIT 块执行栈（active_jit_meta 非空）时才回收。
  // 普通 C++/解释器路径调用 GuestSessionMaybeSuspend 时 active_call_depth_ 虽然
  // 可能非 0，但 JIT 块并不在宿主栈上；此时释放安全，能避免大量 native 线程的
  // 租约继续钉住全局 JIT 预算。
  if (context_.active_jit_meta != nullptr) return false;
  const bool had_blocks = !native_blocks_.empty();
  if (had_blocks) {
    PurgeNativeBlocks();
    // 归还每线程链缓存 + 块缓存物理页，恢复时按需重新分配。热度表保留。
    if (chain_cache_ != nullptr) {
      std::free(chain_cache_);
      chain_cache_ = nullptr;
    }
    if (native_block_cache_ != nullptr) {
      std::free(native_block_cache_);
      native_block_cache_ = nullptr;
    }
    // clear() 会保留 unordered_map 的桶数组/deque 的块：空闲线程仍各钉着
    // 几 KB~几十 KB 原生堆（290 线程下实测数 MB）。挂起 2s 后彻底 swap 归还。
    if (native_blocks_.bucket_count() > 16) {
      std::unordered_map<uint64_t, NativeBlockLease>().swap(native_blocks_);
      std::deque<std::pair<uint64_t, uint32_t>>().swap(native_block_order_);
    }
  }
  // 解释回退解码块缓存也随空闲归还：固定 64 槽约 9.7KB；已无堆节点/map churn，
  // 恢复后首次未命中再 calloc，只是重新解码几十条指令。
  if (decoded_block_cache_ != nullptr) {
    std::free(decoded_block_cache_);
    decoded_block_cache_ = nullptr;
  }
  return had_blocks;
}

bool A64Cpu::SetStack(uintptr_t stack_base, size_t stack_size,
                      std::string* error) {
  if (stack_size < 4096 || !address_space_.IsWritable(stack_base, stack_size)) {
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

extern "C" __attribute__((weak)) uint64_t NestVmNativeCancelEpoch();

bool A64Cpu::PollCancellation() {
  if (termination_requested_ || cancellation_check_ == nullptr) {
    return false;
  }
  if (NestVmNativeCancelEpoch != nullptr) {
    const uint64_t epoch = NestVmNativeCancelEpoch();
    if (epoch == cancel_poll_epoch_) {
      return false;
    }
    cancel_poll_epoch_ = epoch;
  }
  if (!cancellation_check_(cancellation_check_ctx_)) {
    return false;
  }
  RequestCancellation();
  context_.pc = kReturnSentinel;
  return true;
}

} // namespace nestvm::nativevm

namespace nestvm::nativevm {
void A64Cpu::FlushJitStats() {
  if (pending_jit_execs_ != 0) {
    A64JitExecutionStorage().fetch_add(pending_jit_execs_,
                                       std::memory_order_relaxed);
    pending_jit_execs_ = 0;
  }
  if (pending_jit_insns_ != 0) {
    A64JitInstructionStorage().fetch_add(pending_jit_insns_,
                                         std::memory_order_relaxed);
    pending_jit_insns_ = 0;
  }
}
}  // namespace nestvm::nativevm
