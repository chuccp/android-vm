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
#include <chrono>
#include <cstring>
#include <ctime>
#include <limits>
#include <mutex>
#include <thread>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#include <ucontext.h>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#include <malloc.h>
#include <atomic>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <unistd.h>
#endif
#if defined(__aarch64__) && defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__aarch64__) && defined(__linux__)
#include <sys/auxv.h>
#endif

#include "nativevm/native_types.h"


namespace nestvm::nativevm {
using namespace a64_internal;


// JIT 热度门槛：默认 kA64JitHotnessThreshold，可用 debug.nestvm.jitthreshold
// 覆盖（0 = 执行即编译，恢复旧行为）。冷代码留在解释器里，不占代码页与块元数据。
uint32_t A64JitHotnessThreshold() {
  static std::atomic<int> cached{-1};
  int value = cached.load(std::memory_order_relaxed);
  if (value < 0) {
    value = static_cast<int>(kA64JitHotnessThreshold);
#if defined(__ANDROID__)
    char buffer[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.jitoff", buffer) > 0 &&
        buffer[0] == '1') {
      // 诊断用：禁止按热度编译，但 force_jit（解释器缺口）仍可编译。
      value = 0x10000000;
    } else if (__system_property_get("debug.nestvm.jitthreshold", buffer) > 0) {
      const int parsed = std::atoi(buffer);
      if (parsed >= 0 && parsed <= 262144) value = parsed;
    }
#endif
    cached.store(value, std::memory_order_relaxed);
  }
  return static_cast<uint32_t>(value);
}

// 进程级 JIT 代码预算（字节）。默认 256MB；debug.nestvm.jitbudget=<MB> 可调
// （64..1024）。实测把预算从「不设上限（339.5MB）」收紧到 256MB 后帧率无退化
// （mean_gap 19.3 -> 19.2ms、max_gap 4023 -> 2767ms），memfd PSS 省约 80MB；
// 更低的预算对帧率的影响见设备侧 A/B。
int64_t A64JitCodeBudget() {
  static const int64_t budget = [] {
#if defined(__ANDROID__)
    char buffer[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.jitbudget", buffer) > 0) {
      const long long mb = std::atoll(buffer);
      if (mb >= 16 && mb <= 1024) {
        return static_cast<int64_t>(mb) * 1024 * 1024;
      }
    }
#endif
    return kA64JitCodeBudgetBytes;
  }();
  return budget;
}

size_t A64JitGlobalBlockLimit() {
  static const size_t limit = [] {
    size_t value = kA64JitGlobalBlockLimit;
#if defined(__ANDROID__)
    char buffer[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.jitblocks", buffer) > 0) {
      const long parsed = std::strtol(buffer, nullptr, 10);
      if (parsed >= 4096 && parsed <= 262144) {
        value = static_cast<size_t>(parsed);
      }
    }
#endif
    return value;
  }();
  return limit;
}

uint64_t g_debug_nojit_begin = 0;
uint64_t g_debug_nojit_end = 0;
uint64_t g_probe_gray_raster = 0;
uint64_t g_probe_map_scale = 0;
uint64_t g_probe_map_affine = 0;
uint64_t g_probe_map_trans = 0;
int g_probe_gray_n = 0;
int g_probe_map_n = 0;
uint64_t g_probe_last_scale_dst = 0;
int g_probe_last_scale_count = 0;

#if defined(__ANDROID__)
bool JitOverlapCheckEnabled() {
  static std::atomic<int> cached{-1};
  int v = cached.load(std::memory_order_relaxed);
  if (v < 0) {
    char buf[PROP_VALUE_MAX] = {};
    v = (__system_property_get("debug.nestvm.jitcheck", buf) > 0 &&
         std::strcmp(buf, "1") == 0) ? 1 : 0;
    cached.store(v, std::memory_order_relaxed);
  }
  return v == 1;
}
#endif

// ---- JIT 统计 / 诊断计数 / 后台日志 ----

// 链缓存槽位数（2^8 = 256 = A64Cpu::kChainCacheSize）。ChainCacheIndex 掩码与
// 生成链式出口的 ubfx 位宽都必须取这个常量，否则 JIT 代码会读到越界槽位。
size_t ChainCacheIndex(uint64_t key) {
  // 2 路组相联：每 2048 组 2 项，共 4096 槽。索引只用 hash 的 bit2..12，
  // 路号取 bit13；两个不同模块/代码区的高位地址不再因为低 14 位相同而
  // 在唯一的直接映射槽里互相逐出。槽号 = 组号 * 2 + 路号。
  const uint64_t h = key ^ (key >> 15);
  const size_t set =
      static_cast<size_t>((h >> 2) & ((1u << kChainCacheSetBits) - 1u));
  const size_t way = static_cast<size_t>((h >> (2 + kChainCacheSetBits)) & 1u);
  return set * kChainCacheWays + way;
}

// 内存诊断：每个 A64Cpu（每 guest 线程）各自编译一份块，跨线程重复编译是
// 常驻内存的主要放大源。用 128KB 布隆位图估算"唯一 guest PC"数量，与全局
// 活跃块数对比即可量化重复率（不引入每块内存开销）。
std::atomic<uint64_t> g_jit_pc_bloom[1 << 14];
std::atomic<uint64_t> g_jit_compile_seq{0};

bool NoteJitPc(uint64_t pc) {
  const uint64_t h = pc * 0x9E3779B97F4A7C15ull;
  const uint64_t bit = 1ull << ((h >> 44) & 63u);
  const uint64_t old = g_jit_pc_bloom[(h >> 50) & ((1u << 14) - 1)].fetch_or(
      bit, std::memory_order_relaxed);
  return (old & bit) != 0;
}

// 全局唯一 PC 估算（8M bits 布隆，约 1MB）：跨线程去重率诊断。
std::atomic<uint64_t> g_jit_global_bloom[(1u << 17)];
std::atomic<uint64_t> g_jit_unique_pcs{0};
bool MaybeJitPcGlobal(uint64_t pc) {
  const uint64_t h1 = pc * 0x9E3779B97F4A7C15ull;
  const uint64_t h2 = h1 ^ (h1 >> 29);
  const uint64_t b1 = 1ull << ((h1 >> 26) & 63u);
  const uint64_t b2 = 1ull << ((h2 >> 26) & 63u);
  const uint64_t w1 =
      g_jit_global_bloom[(h1 >> 32) & ((1u << 17) - 1)].load(std::memory_order_relaxed);
  if ((w1 & b1) == 0) return false;
  const uint64_t w2 =
      g_jit_global_bloom[(h2 >> 32) & ((1u << 17) - 1)].load(std::memory_order_relaxed);
  return (w2 & b2) != 0;
}

bool NoteJitPcGlobal(uint64_t pc) {
  const uint64_t h1 = pc * 0x9E3779B97F4A7C15ull;
  const uint64_t h2 = h1 ^ (h1 >> 29);
  const uint64_t b1 = 1ull << ((h1 >> 26) & 63u);
  const uint64_t b2 = 1ull << ((h2 >> 26) & 63u);
  std::atomic<uint64_t>& w1 = g_jit_global_bloom[(h1 >> 32) & ((1u << 17) - 1)];
  uint64_t old1 = w1.fetch_or(b1, std::memory_order_relaxed);
  std::atomic<uint64_t>& w2 = g_jit_global_bloom[(h2 >> 32) & ((1u << 17) - 1)];
  uint64_t old2 = w2.fetch_or(b2, std::memory_order_relaxed);
  if ((old1 & b1) == 0 || (old2 & b2) == 0) {
    g_jit_unique_pcs.fetch_add(1, std::memory_order_relaxed);
    return true;
  }
  return false;
}

// 诊断：块形态（prologue/body/tail 指令数，FP 块占比）与重编译率。
JitShapeStats g_jit_shape;
std::atomic<uint64_t> g_code_epoch_bumps{0};
std::atomic<uint64_t> g_publish_dups{0};
std::atomic<uint64_t> g_epoch_full{0};
std::atomic<uint64_t> g_epoch_range{0};
void MaybeLogJitShape() {
  const uint64_t blocks = g_jit_shape.blocks.load(std::memory_order_relaxed);
  const uint64_t fp = g_jit_shape.fp_blocks.load(std::memory_order_relaxed);
  const uint64_t rec = g_jit_shape.recompiles.load(std::memory_order_relaxed);
  const uint64_t gi = g_jit_shape.guest_insns.load(std::memory_order_relaxed);
  const uint64_t pro = g_jit_shape.prologue_insns.load(std::memory_order_relaxed);
  const uint64_t body = g_jit_shape.body_insns.load(std::memory_order_relaxed);
  const uint64_t tail = g_jit_shape.tail_insns.load(std::memory_order_relaxed);
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmJitShape",
      "blocks=%llu recompiles=%llu(%.0f%%) fp=%llu(%.0f%%) single=%llu "
      "avg_guest=%.1f avg_pro=%.1f avg_body=%.1f avg_tail=%.1f "
      "evict_budget=%llu evict_cap=%llu evict_chunks=%llu unique_global=%llu shared_hits=%llu "
      "epoch_bumps=%llu pub_dups=%llu epoch_full=%llu epoch_range=%llu",
      static_cast<unsigned long long>(blocks), static_cast<unsigned long long>(rec),
      blocks ? 100.0 * rec / blocks : 0.0,
      static_cast<unsigned long long>(fp),
      blocks ? 100.0 * fp / blocks : 0.0,
      static_cast<unsigned long long>(g_jit_shape.single_insn_blocks.load()),
      blocks ? static_cast<double>(gi) / blocks : 0.0,
      blocks ? static_cast<double>(pro) / blocks : 0.0,
      blocks ? static_cast<double>(body) / blocks : 0.0,
      blocks ? static_cast<double>(tail) / blocks : 0.0,
      static_cast<unsigned long long>(g_jit_shape.evict_budget.load()),
      static_cast<unsigned long long>(g_jit_shape.evict_cap.load()),
      static_cast<unsigned long long>(g_jit_shape.evict_chunks.load()),
      static_cast<unsigned long long>(g_jit_unique_pcs.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(g_jit_shape.shared_hits.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(g_code_epoch_bumps.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(g_publish_dups.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(g_epoch_full.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(g_epoch_range.load(std::memory_order_relaxed)));
}

size_t CountJitPcBloom() {
  size_t bits = 0;
  for (const auto& word : g_jit_pc_bloom) {
    bits += static_cast<size_t>(
        __builtin_popcountll(word.load(std::memory_order_relaxed)));
  }
  return bits;
}

std::atomic<uint64_t> g_jit_code_budget_refusals{0};
std::atomic<uint64_t> g_jit_block_evictions{0};

// debug.nestvm.jitevict=0 退回旧口径（超进程预算直接拒绝、不淘汰本线程块），
// 用于设备侧 A/B：确认「超预算先淘汰」是否与 guest 会话自行退出有关。
bool JitBudgetEvictEnabled() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return !(__system_property_get("debug.nestvm.jitevict", value) > 0 &&
             std::strcmp(value, "0") == 0);
  }();
  return enabled;
#else
  return true;
#endif
}

// debug.nestvm.jitmandatory=0 退回旧口径：必须编译的块（块内含解释器跑不了的指令）
// 完全跳过进程级代码预算，直接 GrowDualMappedChunk。默认开启：超预算时 mandatory
// 块也先回收本线程最老块腾空间，回收不出来才继续增长 chunk（正确性仍优先，绝不
// 拒绝 mandatory 块）。实测旧口径下 247 个 guest 线程各攒几个 256KB chunk，
// jit_code_mb 顶到 339.5MB（预算 256MB），而 code_refusals 只有 110。
bool JitMandatoryRecycleEnabled() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return !(__system_property_get("debug.nestvm.jitmandatory", value) > 0 &&
             std::strcmp(value, "0") == 0);
  }();
  return enabled;
#else
  return true;
#endif
}
void MaybeLogJitMem() {
  const uint64_t seq = g_jit_compile_seq.fetch_add(1, std::memory_order_relaxed);
  if (seq % 32768 != 0) return;
#if defined(__ANDROID__)
  const struct mallinfo mi = mallinfo();
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmMem",
      "compiles=%llu a64_cpu_live=%lld jit_code_mb=%.1f jit_live_mb=%.1f "
      "jit_blocks=%llu unique_pcs~=%zu scudo_inuse_mb=%zu deferred=%llu "
      "budget_refusals=%llu hot_threshold=%u code_refusals=%llu evictions=%llu",
      static_cast<unsigned long long>(seq),
      static_cast<long long>(
          A64CpuLiveCountStorage().load(std::memory_order_relaxed)),
      static_cast<double>(
          A64JitCodeBytesStorage().load(std::memory_order_relaxed)) / 1048576.0,
      static_cast<double>(
          A64JitCodeLiveBytesStorage().load(std::memory_order_relaxed)) /
          1048576.0,
      static_cast<unsigned long long>(
          A64JitBlockCountStorage().load(std::memory_order_relaxed)),
      CountJitPcBloom(),
      static_cast<size_t>(mi.uordblks / (1024 * 1024)),
      static_cast<unsigned long long>(
          A64JitDeferredStorage().load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(
          A64JitBudgetRefusalStorage().load(std::memory_order_relaxed)),
      A64JitHotnessThreshold(),
      static_cast<unsigned long long>(
          g_jit_code_budget_refusals.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(
          g_jit_block_evictions.load(std::memory_order_relaxed)));
#endif
}
constexpr size_t kFallbackHistogramSlots = 2048;
struct FallbackHistogramEntry {
  std::atomic<uint32_t> key{0};
  std::atomic<uint64_t> count{0};
};
FallbackHistogramEntry g_fallback_histogram[kFallbackHistogramSlots];
FallbackHistogramEntry g_boundary_histogram[kFallbackHistogramSlots];

void RecordBoundaryInstruction(uint32_t instruction) {
  if (instruction == 0) return;
  size_t index = ((static_cast<uint64_t>(instruction) * 2654435761ull) >>
                  (64 - 11)) & (kFallbackHistogramSlots - 1);
  for (size_t probe = 0; probe < 4; ++probe) {
    auto& entry = g_boundary_histogram[(index + probe) &
                                       (kFallbackHistogramSlots - 1)];
    uint32_t key = entry.key.load(std::memory_order_relaxed);
    if (key == instruction ||
        (key == 0 && entry.key.compare_exchange_strong(
                         key, instruction, std::memory_order_relaxed))) {
      entry.count.fetch_add(1, std::memory_order_relaxed);
      return;
    }
  }
}

void RecordUnsupportedInstruction(uint32_t instruction) {
  if (instruction == 0) return;
  size_t index = ((static_cast<uint64_t>(instruction) * 2654435761ull) >>
                  (64 - 11)) & (kFallbackHistogramSlots - 1);
  for (size_t probe = 0; probe < 4; ++probe) {
    auto& entry = g_fallback_histogram[(index + probe) &
                                       (kFallbackHistogramSlots - 1)];
    uint32_t key = entry.key.load(std::memory_order_relaxed);
    if (key == instruction ||
        (key == 0 && entry.key.compare_exchange_strong(
                         key, instruction, std::memory_order_relaxed))) {
      entry.count.fetch_add(1, std::memory_order_relaxed);
      return;
    }
  }
}

std::string A64JitFallbackTopString() {
  struct Pair { uint64_t count; uint32_t key; };
  std::vector<Pair> entries;
  entries.reserve(64);
  for (const auto& entry : g_fallback_histogram) {
    uint64_t count = entry.count.load(std::memory_order_relaxed);
    if (count == 0) continue;
    entries.push_back({count, entry.key.load(std::memory_order_relaxed)});
  }
  std::sort(entries.begin(), entries.end(),
            [](const Pair& a, const Pair& b) { return a.count > b.count; });
  std::string out;
  const size_t limit = std::min<size_t>(entries.size(), 12);
  char buf[64];
  for (size_t i = 0; i < limit; ++i) {
    if (i != 0) out += ",";
    std::snprintf(buf, sizeof(buf), "0x%08x:%llu", entries[i].key,
                  static_cast<unsigned long long>(entries[i].count));
    out += buf;
  }
  return out;
}

std::string A64JitBoundaryTopString() {
  struct Pair { uint64_t count; uint32_t key; };
  std::vector<Pair> entries;
  entries.reserve(64);
  for (const auto& entry : g_boundary_histogram) {
    uint64_t count = entry.count.load(std::memory_order_relaxed);
    if (count == 0) continue;
    entries.push_back({count, entry.key.load(std::memory_order_relaxed)});
  }
  std::sort(entries.begin(), entries.end(),
            [](const Pair& a, const Pair& b) { return a.count > b.count; });
  std::string out;
  const size_t limit = std::min<size_t>(entries.size(), 12);
  char buf[64];
  for (size_t i = 0; i < limit; ++i) {
    if (i != 0) out += ",";
    std::snprintf(buf, sizeof(buf), "0x%08x:%llu", entries[i].key,
                  static_cast<unsigned long long>(entries[i].count));
    out += buf;
  }
  return out;
}

bool JitChainDisabled() {
#if defined(__ANDROID__)
  static const bool disabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.nochain", value) > 0 &&
           value[0] == '1';
  }();
  return disabled;
#else
  return false;
#endif
}

uint32_t A64JitHostCryptoFeatures() {
  return HostCryptoFeatures();
}

bool A64Cpu::IsNativeCompilableInstruction(uint32_t instruction) const {
  NativeGprPlan plan;
  return ClassifyNativeInstructionGprFields(instruction, &plan);
}


}  // namespace nestvm::nativevm
