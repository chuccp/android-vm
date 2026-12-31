#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "core/execution_context.h"
#include "core/interpreter.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_cpu_jit_internal.h"
#include "nativevm/a64_crypto.h"

#include <algorithm>
#include <vector>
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

// A64Cpu::TryExecuteNativeBlock：块分派、内联链式执行循环、watch/probe 诊断钩子。

namespace {
// 跟踪开关用全局原子：每个 JIT 基本块都会检查它，不能走 TLS descriptor。
std::atomic<bool> g_block_trace_on{false};
thread_local uint64_t* g_block_trace = nullptr;
thread_local size_t g_block_trace_count = 0;

// 进程级共享 JIT 热度计数表（1M 槽 × 4B = 4MB 静态 BSS，零初始化、按需
// 触页）。旧实现是每线程 4096 项 4 路组相联（每线程 64KB + 触页，几百个
// guest 线程最多十几 MB）：4 路组相联在启动期 20 万唯一 PC 下会互相踢出，
// 热点计数永远到不了门槛，只能退回解释器空转；换成共享哈希计数后，同一
// 基本块的所有线程/所有调用累计同一槽位，冷块执行一次仍留在解释器，热块
// 很快达到门槛编译一次全局共享。
constexpr size_t kJitHotnessSlots = 1u << 20;
std::atomic<uint32_t> g_jit_hotness_counters[kJitHotnessSlots];
inline size_t JitHotnessSlot(uint64_t pc) {
  return static_cast<size_t>(
      (static_cast<uint32_t>(pc >> 2) * 2654435761u) >> 12);
}
}
extern "C" void NestVmBlockTraceBegin() {
  if (g_block_trace == nullptr) g_block_trace = new uint64_t[4096];
  g_block_trace_on.store(true, std::memory_order_release);
  g_block_trace_count = 0;
}
extern "C" void NestVmBlockTraceEnd() {
  g_block_trace_on.store(false, std::memory_order_release);
  g_block_trace_count = 0;
}
extern "C" void NestVmBlockTraceDump() {
  g_block_trace_on.store(false, std::memory_order_release);
#if defined(__ANDROID__)
  if (g_block_trace == nullptr) return;
  char line[512];
  size_t count = g_block_trace_count;
  size_t start = count > 512 ? count - 512 : 0;
  size_t i = start;
  while (i < count) {
    size_t at = 0;
    for (size_t k = 0; k < 12 && i < count; ++k, ++i) {
      int n = std::snprintf(line + at, sizeof(line) - at, "%s%llx",
                            k == 0 ? "" : " ",
                            static_cast<unsigned long long>(g_block_trace[i]));
      if (n > 0) at += static_cast<size_t>(n);
      if (at + 40 >= sizeof(line)) break;
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmBlk", "%s", line);
  }
#endif
  g_block_trace_count = 0;
}
bool PcProfileEnabled() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.pcprof", value) > 0 &&
           value[0] == '1';
  }();
  return enabled;
#else
  return false;
#endif
}

// 轻量临时热点采样：debug.nestvm.pcprof=1 时按 JIT 块入口 PC 做 32K 直接
// 映射计数，每 2M 次采样把 Top 64 打到 logcat（NestVmPcProf）；默认关闭。
struct PcProfSlot {
  std::atomic<uint64_t> pc{0};
  std::atomic<uint32_t> count{0};
};
constexpr size_t kPcProfSlots = 32768;
PcProfSlot g_pc_prof[kPcProfSlots];
std::atomic<uint64_t> g_pc_prof_samples{0};
std::mutex g_pc_prof_dump_mutex;

void DumpPcProfile() {
  std::lock_guard<std::mutex> lock(g_pc_prof_dump_mutex);
  std::vector<std::pair<uint32_t, uint64_t>> items;
  items.reserve(kPcProfSlots);
  for (const auto& slot : g_pc_prof) {
    const uint32_t c = slot.count.load(std::memory_order_relaxed);
    const uint64_t pc = slot.pc.load(std::memory_order_relaxed);
    if (c != 0 && pc != 0) items.emplace_back(c, pc);
  }
  std::sort(items.begin(), items.end(),
            [](const auto& a, const auto& b) { return a.first > b.first; });
  const size_t limit = std::min<size_t>(items.size(), 64);
  for (size_t i = 0; i < limit; i += 8) {
    char line[512];
    size_t at = 0;
    for (size_t k = i; k < limit && k < i + 8; ++k) {
      const int n = std::snprintf(
          line + at, sizeof(line) - at, "%s%llx:%u", k == i ? "" : " ",
          static_cast<unsigned long long>(items[k].second), items[k].first);
      if (n > 0) at += static_cast<size_t>(n);
      if (at + 64 >= sizeof(line)) break;
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmPcProf", "%s", line);
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmPcProf", "samples=%llu slots=%zu",
                      static_cast<unsigned long long>(
                          g_pc_prof_samples.load(std::memory_order_relaxed)),
                      items.size());
  for (auto& slot : g_pc_prof) {
    slot.count.store(0, std::memory_order_relaxed);
    slot.pc.store(0, std::memory_order_relaxed);
  }
}

inline void RecordPcProfile(uint64_t pc) {
  if (!PcProfileEnabled()) return;
  const uint32_t hash = static_cast<uint32_t>(pc >> 2) * 2654435761u;
  PcProfSlot& slot = g_pc_prof[hash & (kPcProfSlots - 1)];
  uint64_t expected = slot.pc.load(std::memory_order_relaxed);
  if (expected != pc) {
    if (expected == 0) {
      slot.pc.compare_exchange_strong(expected, pc, std::memory_order_relaxed);
    } else {
      slot.count.store(0, std::memory_order_relaxed);
      slot.pc.store(pc, std::memory_order_relaxed);
    }
  }
  slot.count.fetch_add(1, std::memory_order_relaxed);
  const uint64_t total = g_pc_prof_samples.fetch_add(1, std::memory_order_relaxed) + 1;
  if ((total & 0x1fffff) == 0) DumpPcProfile();
}

inline void NestVmBlockTraceRecord(uint64_t pc) {
  if (!g_block_trace_on.load(std::memory_order_relaxed)) return;
  // 开关是全局的，但轨迹缓冲是 per-thread 且只在 Begin 所属线程分配：
  // 其他线程看到开关为真时不能写自己尚未分配的缓冲（否则空指针写入 SIGSEGV）。
  if (g_block_trace == nullptr) return;
  g_block_trace[g_block_trace_count % 2048] = pc;
  ++g_block_trace_count;
  if (g_block_trace_count > 4096) {
    // keep the most recent window bounded while preserving order
    g_block_trace_count = 4096;
  }
}

namespace {
constexpr size_t kBlockRingSlots = 64;
thread_local uint64_t g_block_ring_pc[kBlockRingSlots];
thread_local uint64_t g_block_ring_x0[kBlockRingSlots];
thread_local uint64_t g_block_ring_x30[kBlockRingSlots];
thread_local uint64_t g_block_ring_sp[kBlockRingSlots];
thread_local uint32_t g_block_ring_count = 0;
bool BlockRingEnabled() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.blkring", value) > 0 &&
           value[0] == '1';
  }();
  return enabled;
#else
  return false;
#endif
}
inline void RecordBlockRing(uint64_t pc, const A64ThreadContext& ctx) {
  const size_t slot = g_block_ring_count % kBlockRingSlots;
  g_block_ring_pc[slot] = pc;
  g_block_ring_x0[slot] = ctx.x[0];
  g_block_ring_x30[slot] = ctx.x[30];
  g_block_ring_sp[slot] = ctx.sp;
  ++g_block_ring_count;
}
}  // namespace
extern "C" void NestVmBlockRingDump() {
  if (!BlockRingEnabled()) return;
#if defined(__ANDROID__)
  const uint32_t total = g_block_ring_count;
  const uint32_t avail = total < kBlockRingSlots ? total : kBlockRingSlots;
  const uint32_t start = total - avail;
  for (uint32_t i = start; i < total; ++i) {
    const size_t slot = i % kBlockRingSlots;
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmBlkRing",
        "seq=%u pc=0x%llx x0=0x%llx x30=0x%llx sp=0x%llx",
        i, (unsigned long long)g_block_ring_pc[slot],
        (unsigned long long)g_block_ring_x0[slot],
        (unsigned long long)g_block_ring_x30[slot],
        (unsigned long long)g_block_ring_sp[slot]);
  }
#endif
}

namespace {
std::atomic<uint64_t> g_watch_base{0};
std::atomic<uint32_t> g_watch_seq{0};
inline bool NestVmWatchActive() {
  return g_watch_base.load(std::memory_order_relaxed) != 0;
}
bool WatchOffset(uint64_t off, uint64_t* out) {
  switch (off) {
    case 0x55858: case 0x55ec0: case 0x55aa0: case 0x552d8:
    case 0x55c6c: case 0x55ca4: case 0x56190: case 0x56194:
    // wv35: trace init-sequence around the unified-security registration
    // function 0xcebb0 and its callers to see why (7,1,1,tbl=1) is absent.
    case 0xa2e70: case 0xcebb0: case 0xcec18: case 0xcec80:
    case 0xcec98: case 0xceca0: case 0xcecac: case 0xa2ed4:
    case 0x1124b8: case 0xe2ae4: case 0xda784: case 0xdab88:
      *out = off;
      return true;
    default:
      return false;
  }
}
}
extern "C" void NestVmWatchSetBase(uint64_t base) {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.watch", value) > 0 &&
           value[0] == '1';
  }();
  if (!enabled) return;
#endif
  g_watch_base.store(base, std::memory_order_relaxed);
  g_watch_seq.store(0, std::memory_order_relaxed);
}
extern "C" void NestVmWatchBlockDump(uint64_t pc, const A64ThreadContext& ctx) {
  uint64_t base = g_watch_base.load(std::memory_order_relaxed);
  if (base == 0 || pc < base) return;
  uint64_t off = 0;
  if (!WatchOffset(pc - base, &off)) return;
  // Filter: log all 0x55858 registrations; for dispatch/lookup only key (7,1,1).
  if (off == 0x55aa0) {
    if (!(ctx.x[0] == 7 && ctx.x[1] == 1 && ctx.x[2] == 1)) return;
  } else if (off == 0x552d8) {
    if (!(ctx.x[1] == 7 && ctx.x[2] == 1 && ctx.x[3] == 1)) return;
  } else if (off == 0x55858) {
    // all
  } else if (off == 0x55c6c || off == 0x55ca4) {
    // keep
  } else if (off == 0xcec98) {
    // only when reached from the 0xcebb0 init function
    uint64_t caller = ctx.x[30] >= base ? ctx.x[30] - base : 0;
    if (caller < 0xceb00 || caller > 0xcf400) return;
  }
  uint32_t seq = g_watch_seq.fetch_add(1, std::memory_order_relaxed);
  if (seq > 30000) return;
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmWatch",
                      "tid=%d off=%llx x0=%llx x1=%llx x2=%llx x3=%llx x4=%llx x5=%llx x8=%llx x19=%llx x23=%llx x30=%llx",
                      (int)syscall(SYS_gettid),
                      (unsigned long long)off,
                      (unsigned long long)ctx.x[0], (unsigned long long)ctx.x[1],
                      (unsigned long long)ctx.x[2], (unsigned long long)ctx.x[3],
                      (unsigned long long)ctx.x[4], (unsigned long long)ctx.x[5],
                      (unsigned long long)ctx.x[8], (unsigned long long)ctx.x[19],
                      (unsigned long long)ctx.x[23], (unsigned long long)ctx.x[30]);
#endif
}

#if defined(__ANDROID__)
static void DumpGrayRasterProbe(const GuestAddressSpace& as,
                                const A64ThreadContext& ctx) {
  const int idx = g_probe_gray_n++;
  if (idx >= 40) return;
  const uint64_t params = ctx.x[1];
  uint64_t target = 0, source = 0;
  uint32_t flags = 0;
  as.ReadU64(params, &target);
  as.ReadU64(params + 8, &source);
  as.ReadU32(params + 16, &flags);
  uint32_t hdr = 0;
  as.ReadU32(source, &hdr);
  const int16_t nc = static_cast<int16_t>(hdr & 0xFFFFu);
  const int16_t np = static_cast<int16_t>(hdr >> 16);
  uint64_t points = 0, tags = 0, contours = 0;
  uint32_t oflags = 0;
  as.ReadU64(source + 8, &points);
  as.ReadU64(source + 16, &tags);
  as.ReadU64(source + 24, &contours);
  as.ReadU32(source + 32, &oflags);
  uint32_t rows = 0, width = 0, ng = 0;
  int32_t pitch = 0;
  uint64_t buffer = 0;
  as.ReadU32(target, &rows);
  as.ReadU32(target + 4, &width);
  uint32_t pitch_u = 0;
  as.ReadU32(target + 8, &pitch_u);
  pitch = static_cast<int32_t>(pitch_u);
  as.ReadU64(target + 16, &buffer);
  as.ReadU32(target + 24, &ng);
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmGray",
      "n=%d flags=0x%x src=0x%llx nc=%d np=%d pts=0x%llx tags=0x%llx cont=0x%llx of=0x%x "
      "tgt=0x%llx rows=%u width=%u pitch=%d buf=0x%llx ng=0x%x",
      idx, flags, (unsigned long long)source, (int)nc, (int)np,
      (unsigned long long)points, (unsigned long long)tags,
      (unsigned long long)contours, oflags, (unsigned long long)target, rows,
      width, pitch, (unsigned long long)buffer, ng);
  if (idx < 3) {
    uint64_t fp = ctx.x[29];
    uint64_t lr = ctx.x[30];
    __android_log_print(ANDROID_LOG_INFO, "NestVmGray", "n=%d bt lr=0x%llx fp=0x%llx", idx,
                        (unsigned long long)lr, (unsigned long long)fp);
    for (int f = 0; f < 16 && fp != 0; ++f) {
      uint64_t prev = 0, ret = 0;
      if (!as.ReadU64(fp, &prev) || !as.ReadU64(fp + 8, &ret)) break;
      __android_log_print(ANDROID_LOG_INFO, "NestVmGray", "n=%d bt#%d ret=0x%llx", idx, f,
                          (unsigned long long)ret);
      if (prev <= fp) break;
      fp = prev;
    }
  }
  if (g_probe_last_scale_dst != 0 && g_probe_last_scale_count > 0) {
    char lspath[128];
    snprintf(lspath, sizeof(lspath), "/data/user/0/com.nestvm.host/files/gray_%02d_ls.bin", idx);
    FILE* lsf = fopen(lspath, "wb");
    if (lsf) {
      int32_t n = g_probe_last_scale_count;
      fwrite(&n, 4, 1, lsf);
      for (int k = 0; k < n * 2; ++k) {
        uint32_t v = 0;
        as.ReadU32(g_probe_last_scale_dst + (uint64_t)k * 4, &v);
        float fv = 0;
        std::memcpy(&fv, &v, 4);
        fwrite(&fv, 4, 1, lsf);
      }
      fclose(lsf);
    }
  }
  if (g_probe_last_scale_dst != 0) {
    uint32_t dv[16] = {0};
    for (int i = 0; i < 16; ++i) as.ReadU32(g_probe_last_scale_dst + i * 4, &dv[i]);
    float df[16];
    std::memcpy(df, dv, sizeof(df));
    __android_log_print(ANDROID_LOG_INFO, "NestVmGray",
                        "n=%d lastscale dst=0x%llx f=[%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f]",
                        idx, (unsigned long long)g_probe_last_scale_dst,
                        df[0], df[1], df[2], df[3], df[4], df[5], df[6], df[7],
                        df[8], df[9], df[10], df[11], df[12], df[13], df[14], df[15]);
  }
  if (np > 0 && np <= 256) {
    char spath[128];
    snprintf(spath, sizeof(spath), "/data/user/0/com.nestvm.host/files/gray_%02d_scan.bin", idx);
    FILE* sf = fopen(spath, "wb");
    if (sf) {
      uint64_t scan_start = points > 256 ? points - 256 : points;
      for (uint64_t off = 0; off < 4096; off += 4) {
        uint32_t v = 0;
        if (!as.ReadU32(scan_start + off, &v)) break;
        fwrite(&v, 4, 1, sf);
      }
      fclose(sf);
    }
  }
  // Dump up to 4096 points and all contours as raw binary for offline analysis.
  char path[128];
  snprintf(path, sizeof(path), "/data/user/0/com.nestvm.host/files/gray_%02d.bin", idx);
  FILE* f = fopen(path, "wb");
  if (f) {
    int32_t h[6] = {nc, np, (int32_t)rows, (int32_t)width, pitch, (int32_t)flags};
    fwrite(h, sizeof(int32_t), 6, f);
    const int lim = np > 4096 ? 4096 : np;
    for (int i = 0; i < lim; ++i) {
      uint64_t px = 0, py = 0;
      as.ReadU64(points + (uint64_t)i * 16, &px);
      as.ReadU64(points + (uint64_t)i * 16 + 8, &py);
      int64_t v[2] = {static_cast<int64_t>(px), static_cast<int64_t>(py)};
      fwrite(v, 8, 2, f);
    }
    for (int i = 0; i < nc && i < 256; ++i) {
      uint16_t c = 0;
      as.ReadU16(contours + (uint64_t)i * 2, &c);
      fwrite(&c, 2, 1, f);
    }
    {
      uint8_t tbyte = 0;
      for (int i = 0; i < lim; ++i) {
        as.ReadU8(tags + (uint64_t)i, &tbyte);
        fwrite(&tbyte, 1, 1, f);
      }
    }
    fclose(f);
  }
  if (np > 0 && np <= 4096) {
    int64_t minx = std::numeric_limits<int64_t>::max(), maxx = std::numeric_limits<int64_t>::min();
    int64_t miny = std::numeric_limits<int64_t>::max(), maxy = std::numeric_limits<int64_t>::min();
    for (int i = 0; i < np; ++i) {
      uint64_t px = 0, py = 0;
      as.ReadU64(points + (uint64_t)i * 16, &px);
      as.ReadU64(points + (uint64_t)i * 16 + 8, &py);
      int64_t x = static_cast<int64_t>(px), y = static_cast<int64_t>(py);
      if (x < minx) minx = x; if (x > maxx) maxx = x;
      if (y < miny) miny = y; if (y > maxy) maxy = y;
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmGray",
                        "n=%d bbox x=[%lld,%lld] y=[%lld,%lld]", idx,
                        (long long)minx, (long long)maxx, (long long)miny,
                        (long long)maxy);
  }
}

static void DumpMapPtsProbe(const GuestAddressSpace& as,
                            const A64ThreadContext& ctx, const char* kind) {
  const int idx = g_probe_map_n++;
  if (idx >= 120) return;
  const int32_t count = static_cast<int32_t>(ctx.x[3]);
  if (count < 4 || count > 4096) return;
  const uint64_t matrix = ctx.x[0];
  const uint64_t src = ctx.x[2];
  const uint64_t dst = ctx.x[1];
  uint32_t m[9] = {0};
  for (int i = 0; i < 9; ++i) as.ReadU32(matrix + i * 4, &m[i]);
  float mf[9];
  std::memcpy(mf, m, sizeof(mf));
  uint32_t s[8] = {0};
  for (int i = 0; i < 8; ++i) as.ReadU32(src + i * 4, &s[i]);
  float sf[8];
  std::memcpy(sf, s, sizeof(sf));
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmMapPts",
      "i=%d kind=%s count=%d src=0x%llx dst=0x%llx m=[%.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f] "
      "s=[%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f]",
      idx, kind, (int)count, (unsigned long long)src, (unsigned long long)dst,
      mf[0], mf[1], mf[2], mf[3], mf[4], mf[5], mf[6], mf[7], mf[8],
      sf[0], sf[1], sf[2], sf[3], sf[4], sf[5], sf[6], sf[7]);
  if (strcmp(kind, "Scale") == 0) { g_probe_last_scale_dst = dst; g_probe_last_scale_count = count; }
  if (idx < 3) {
    uint64_t fp = ctx.x[29];
    for (int f = 0; f < 10 && fp != 0; ++f) {
      uint64_t prev = 0, ret = 0;
      if (!as.ReadU64(fp, &prev) || !as.ReadU64(fp + 8, &ret)) break;
      __android_log_print(ANDROID_LOG_INFO, "NestVmMapPts", "i=%d bt#%d ret=0x%llx", idx, f,
                          (unsigned long long)ret);
      if (prev <= fp) break;
      fp = prev;
    }
  }
}
#endif

bool A64Cpu::IsNativeBlockCodeValid(NativeBlock* block) {
  if (block == nullptr) return false;
  const uint32_t seq =
      static_cast<uint32_t>(address_space_.CodeTouchSeq());
  if (block->validated_touch_seq.load(std::memory_order_relaxed) == seq) {
    return true;
  }
  if (address_space_.CodeEpochFor(block->guest_pc) != block->code_epoch) {
    return false;
  }
  block->validated_touch_seq.store(seq, std::memory_order_relaxed);
  return true;
}

A64Cpu::BlockRunResult A64Cpu::TryExecuteNativeBlock(size_t* executed,
                                                    std::string* error) {
  if (executed == nullptr) return BlockRunResult::kNotApplicable;
  *executed = 0;
  if (!A64JitEnabled()) return BlockRunResult::kNotApplicable;
#if !defined(__aarch64__)
  return BlockRunResult::kNotApplicable;
#else
  const uint64_t guest_pc = context_.pc;
  if (g_debug_nojit_begin != 0 && guest_pc >= g_debug_nojit_begin &&
      guest_pc < g_debug_nojit_end) {
    return BlockRunResult::kNotApplicable;
  }
  // Boundary callbacks may dispatch Guest signals and re-enter Call(), which can
  // purge/rebuild this CPU's code cache. Complete them before taking any block
  // iterator or raw code pointer.
  if (boundary_check_ &&
      !boundary_check_(boundary_check_ctx_, *this, error)) {
    return BlockRunResult::kNotApplicable;
  }
  if (PollCancellation()) return BlockRunResult::kNotApplicable;
  if (auto* ec = nestvm::runtime::CurrentExecutionContext();
      ec != nullptr && ec->state != nullptr &&
      ec->state->native_address_space == nullptr) {
    ec->state->native_address_space = &address_space_;
  }
  NativeBlock* block = nullptr;
  NativeBlockLease* lease = nullptr;
  if (native_block_cache_ != nullptr) {
    auto& cache_slot =
        native_block_cache_[NativeBlockCacheSlot(guest_pc)];
    if (cache_slot.epoch == native_block_table_epoch_ &&
        cache_slot.pc == guest_pc && cache_slot.block != nullptr &&
        cache_slot.lease != nullptr &&
        IsNativeBlockCodeValid(cache_slot.block)) {
      block = cache_slot.block;
      lease = cache_slot.lease;
    }
  }
  if (block == nullptr) {
    auto found = native_blocks_.find(guest_pc);
    if (found == native_blocks_.end() || found->second.block == nullptr ||
        !IsNativeBlockCodeValid(found->second.block)) {
      // 命中已编译块时不需要再读 guest 指令判定边界；仅在未命中/失效时
      // 检查入口是否为 runtime boundary（boundary 指令永远不会被编译成块）。
      uint32_t entry_instruction = 0;
      if (!address_space_.ReadU32(guest_pc, &entry_instruction)) {
        return BlockRunResult::kNotApplicable;
      }
      if (IsNativeRuntimeBoundary(entry_instruction)) {
        A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
        RecordBoundaryInstruction(entry_instruction);
        return BlockRunResult::kRuntimeBoundary;
      }
      // 入口指令本身不被 JIT 支持时直接回退，避免每次执行都进入
      // CompileNativeBlock 生成错误串并失败；由解码块缓存批量执行。
      if (!IsNativeCompilableInstruction(entry_instruction)) {
        A64JitFallbackStorage().fetch_add(1, std::memory_order_relaxed);
        RecordUnsupportedInstruction(entry_instruction);
        A64JitUnsupportedPcStorage().store(guest_pc,
                                           std::memory_order_relaxed);
        A64JitUnsupportedInstructionStorage().store(
            entry_instruction, std::memory_order_relaxed);
        return BlockRunResult::kNotApplicable;
      }
      // 共享缓存快速挂接：其他线程（或已退出线程）编译过的块直接在
      // 这里租用执行，不再先解释 4096 次热度门槛后才在 CompileNativeBlock
      // 里发现共享命中。用只读布隆过滤器过滤冷 PC，避免每次解释执行都抢
      // 全局共享表互斥锁。
      const uint64_t guest_epoch = address_space_.CodeEpochFor(guest_pc);
      bool attached_shared = false;
      if (MaybeJitPcGlobal(guest_pc)) {
        if (NativeBlock* shared = LookupSharedNativeBlock(
                reinterpret_cast<uintptr_t>(&address_space_), guest_pc,
                guest_epoch)) {
          const uint32_t shared_compile_id = ++native_block_compile_seq_;
          auto old = native_blocks_.find(guest_pc);
          if (old != native_blocks_.end()) {
            if (old->second.block != nullptr) {
              NativeBlock* old_block = old->second.block;
              const size_t old_index =
                  ChainCacheIndex(old_block->meta.chain_key);
              if (chain_cache_ != nullptr &&
                  chain_cache_[old_index].meta == &old_block->meta) {
                chain_cache_[old_index].key = 0;
                chain_cache_[old_index].meta = nullptr;
                chain_cache_[old_index].entry = 0;
              }
              ReleaseSharedNativeBlock(old_block);
            }
            old->second =
                NativeBlockLease{shared, shared_compile_id, 0, compile_mandatory_};
          } else {
            native_blocks_.insert_or_assign(
                guest_pc,
                NativeBlockLease{shared, shared_compile_id, 0, compile_mandatory_});
          }
          ++native_block_table_epoch_;
          native_block_order_.push_back({guest_pc, shared_compile_id});
          g_jit_shape.shared_hits.fetch_add(1, std::memory_order_relaxed);
          attached_shared = true;
        }
      }
      if (attached_shared) {
        found = native_blocks_.find(guest_pc);
        if (found == native_blocks_.end() || found->second.block == nullptr) {
          return BlockRunResult::kNotApplicable;
        }
      } else {
        // 热度门槛：冷块先在解释器里跑够次数再编译。实测唯一 guest PC 约 21.9 万，
        // 而活跃块上限只有 13.1 万——一次性代码进 JIT 既占代码页又占每块约 530B
        // 元数据，还会把热块挤出去重编译。计数在决定编译时清零，块被淘汰后必须
        // 重新积累热度，进一步抑制淘汰/重编译抖动。
        // 解释器在 JIT 可编译的指令上报过 kIll：本次强制编译，不再受热度门槛约束。
        const bool chain_hot = (chain_exit_hot_pc_ == guest_pc);
        if (chain_hot) chain_exit_hot_pc_ = 0;
        const bool force_jit = force_jit_armed_ && force_jit_pc_ == guest_pc;
  #if defined(__ANDROID__)
        static const bool hot_compile_off = [] {
          char off_value[PROP_VALUE_MAX] = {};
          return __system_property_get("debug.nestvm.jitoff", off_value) > 0 &&
                 off_value[0] == '1';
        }();
        if (!force_jit && hot_compile_off) {
          return BlockRunResult::kNotApplicable;
        }
  #endif
        if (force_jit) {
          force_jit_armed_ = false;
          compile_mandatory_ = true;
        }
        uint32_t hotness_threshold =
            (force_jit || chain_hot) ? 0 : A64JitHotnessThreshold();
        if (!force_jit && hotness_threshold != 0 &&
            address_space_.IsRuntimeGeneratedExecutable(guest_pc)) {
          // 运行时生成/解密出的可执行页通常是线性一次性执行的代码（例如
          // 启动期解密、动态代码生成），重放次数远达不到常规热块门槛；
          // 留在解释器会把启动拖慢一个数量级。这类页首次执行即编译，
          // 内存仍由全局 JIT 代码预算与 LRU 淘汰兜底。
          hotness_threshold = 0;
        }
        if (hotness_threshold != 0) {
          std::atomic<uint32_t>& counter =
              g_jit_hotness_counters[JitHotnessSlot(guest_pc)];
          uint32_t count = counter.load(std::memory_order_relaxed);
          if (count < hotness_threshold) {
            count = counter.fetch_add(1, std::memory_order_relaxed) + 1;
            if (count < hotness_threshold) {
              static thread_local uint32_t tl_deferred = 0;
              if ((++tl_deferred & 0x3FFu) == 0) {
                A64JitDeferredStorage().fetch_add(1024, std::memory_order_relaxed);
              }
              return BlockRunResult::kNotApplicable;
            }
            // 本轮达到门槛：清零，编译失败/被淘汰后需重新积累一轮热度，
            // 避免在全局块上限处对同一个块反复重试编译。
            counter.store(0, std::memory_order_relaxed);
          }
        }
        if (!CompileNativeBlock(guest_pc, 64, error)) {
  #if defined(__ANDROID__)
          static std::atomic<uint32_t> compile_fail_logs{0};
          if (compile_fail_logs.fetch_add(1, std::memory_order_relaxed) < 16 ||
              force_jit) {
            static std::atomic<uint32_t> forced_fail_logs{0};
            if (!force_jit ||
                forced_fail_logs.fetch_add(1, std::memory_order_relaxed) < 24) {
              __android_log_print(
                  ANDROID_LOG_WARN, "NestVmJitCompileFail",
                  "pc=0x%llx forced=%d err=%s",
                  static_cast<unsigned long long>(guest_pc), force_jit ? 1 : 0,
                  error != nullptr ? error->c_str() : "");
            }
          }
  #endif
          return BlockRunResult::kNotApplicable;
        }
        found = native_blocks_.find(guest_pc);
        if (found == native_blocks_.end() || found->second.block == nullptr) {
          return BlockRunResult::kNotApplicable;
        }

      }
    }
    block = found->second.block;
    lease = &found->second;
    if (EnsureExecutionTables()) {
      auto& cache_slot =
          native_block_cache_[NativeBlockCacheSlot(guest_pc)];
      cache_slot.epoch = native_block_table_epoch_;
      cache_slot.pc = guest_pc;
      cache_slot.block = block;
      cache_slot.lease = lease;
    }
  }
  if ((context_.fpcr & 0x1F00u) != 0 && block->uses_fp_or_vector) {
    // 启用通用 SIMD/FP 指令原生执行后，只要 guest FPCR 的异常陷阱位被置位，
    // 就把含 FP/向量状态的块交回解释器逐条执行，保证 IEEE 陷阱语义一致。
    A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
    RecordBoundaryInstruction(block->meta.instruction_count == 0
                                  ? 0
                                  : block->meta.instructions[0].instruction);
    return BlockRunResult::kRuntimeBoundary;
  }
  auto make_entry = [](NativeBlock* b) {
    return reinterpret_cast<void (*)(A64ThreadContext*, void*)>(b->code);
  };
  if (__builtin_expect(!jit_fault_handlers_ready_, 0)) {
    EnsureJitFaultHandlers();
    jit_fault_handlers_ready_ = true;
  }
  if (__builtin_expect(!thread_signal_stack_ready_, 0)) {
    EnsureThreadSignalStack();
    thread_signal_stack_ready_ = true;
  }
  if (__builtin_expect((++jit_handler_drift_counter_ & 0xFFFFu) == 0, 0)) {
    NoteJitHandlerDrift();
  }
  JitFaultScope fault_scope;
  fault_scope.previous = current_jit_fault_scope;
  const bool block_ring = BlockRingEnabled();
  fault_scope.cpu = this;
  fault_scope.host_frame = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
  current_jit_fault_scope = &fault_scope;
  auto prepare_block = [&](NativeBlock* b) {
    fault_scope.code_begin =
        reinterpret_cast<uintptr_t>(b->code) + b->guest_code_offset;
    fault_scope.code_end = fault_scope.code_begin + b->guest_code_size;
    fault_scope.instructions = b->meta.instructions;
    fault_scope.instruction_count = b->meta.instruction_count;
    fault_scope.block_pc = b->meta.block_pc;
    fault_scope.guest_sp_entry = context_.sp;
    fault_scope.guest_x18_host_reg = b->meta.guest_x18_host_reg;
    fault_scope.restore_host_fp = b->uses_fp_or_vector ? 1 : 0;
    if (b->uses_fp_or_vector) {
      uint64_t fpcr = 0;
      uint64_t fpsr = 0;
      asm volatile("mrs %0, fpcr" : "=r"(fpcr) : : "memory");
      asm volatile("mrs %0, fpsr" : "=r"(fpsr) : : "memory");
      fault_scope.saved_host_fpcr = fpcr;
      fault_scope.saved_host_fpsr = fpsr;
    }
    fault_scope.completed_blocks = 0;
    fault_scope.completed_ops = 0;
  };
  prepare_block(block);
  const A64JitBlockMeta* previous_active_meta = context_.active_jit_meta;
  context_.active_jit_meta = &block->meta;
  const int recovered = sigsetjmp(fault_scope.jump, 0);
  if (recovered == 0) {
    // 正常返回时生成代码 epilogue 已恢复 host FPCR/FPSR，无需再次 msr。
    NativeBlock* current_block = block;
    NativeBlockLease* current_lease = lease;
    bool runtime_boundary = false;
    size_t total_ops = 0;
    constexpr size_t kMaxChainedBlocks = 128;
    auto maybe_promote_chain = [this](NativeBlock* candidate) {
      if (chain_cache_ == nullptr || JitChainDisabled()) {
        return;
      }
      const uint64_t key = candidate->meta.chain_key;
      const size_t index = ChainCacheIndex(key);
      ChainCacheEntry& slot = chain_cache_[index];
      if (slot.meta == &candidate->meta) return;
      // 链缓存是直接映射：C++ 每次分派都机会式写入当前块，使冷代码尽快接入
      // 链式执行；若槽位被热点占用则由后续热点重新填回，避免冷热互相饿死。
      slot.key = key;
      slot.meta = &candidate->meta;
      slot.entry = reinterpret_cast<uintptr_t>(
          candidate->code + candidate->chain_entry_offset);
    };
    for (size_t chained = 0;; ++chained) {
      maybe_promote_chain(current_block);
      NestVmBlockTraceRecord(current_block->meta.block_pc);
      RecordPcProfile(current_block->meta.block_pc);
      if (direct_hot_callback_ != nullptr &&
          ((++direct_hot_tick_ & 63u) == 0)) {
        direct_hot_callback_(direct_hot_ctx_, current_block->meta.block_pc);
      }
      if (block_ring) RecordBlockRing(current_block->meta.block_pc, context_);
      if (__builtin_expect(NestVmWatchActive(), 0)) {
        NestVmWatchBlockDump(current_block->meta.block_pc, context_);
      }
#if defined(__ANDROID__)
      if (g_probe_gray_raster != 0 &&
          current_block->meta.block_pc == g_probe_gray_raster) {
        DumpGrayRasterProbe(address_space_, context_);
      }
      if (g_probe_map_scale != 0) {
        const uint64_t probe_pc = current_block->meta.block_pc;
        if (probe_pc == g_probe_map_scale) {
          DumpMapPtsProbe(address_space_, context_, "Scale");
        } else if (probe_pc == g_probe_map_affine) {
          DumpMapPtsProbe(address_space_, context_, "Affine");
        } else if (probe_pc == g_probe_map_trans) {
          DumpMapPtsProbe(address_space_, context_, "Trans");
        }
      }
#endif
      // 近似 LRU 时间戳：每次执行块都刷新，淘汰采样时优先丢弃冷块。
      if (__builtin_expect(current_lease != nullptr, 1)) {
        current_lease->last_use_tick = ++jit_use_tick_;
      }
      // 链式执行不回到 C++，共享 LRU 看不到链缓存里持续运行的块；周期性
      // 把本线程链缓存驻留块 touch 到共享 LRU 头，避免热块被当冷块退休重编。
      // 链缓存 LRU touch 需要抢全局共享表锁，4096 次分派一次在长链上仍
      // 过于频繁；提高到 4M 次分派一次，热块仍会在百毫秒级内保持 MRU，
      // 同时把全局锁 traffic 压到可忽略。
      if (__builtin_expect((++chain_touch_tick_ & 0x3fffffu) == 0, 0)) {
        TouchChainResidentSharedBlocks();
      }
      const uint64_t diag_chain_before = context_.diag_chain_seq;
      make_entry(current_block)(&context_, chain_cache_);
      static std::atomic<uint64_t> g_chain_sessions{0};
      static std::atomic<uint64_t> g_chain_exits{0};
      static std::atomic<uint64_t> g_miss_slot_yes{0};
      static std::atomic<uint64_t> g_miss_slot_no{0};
      {
        const uint64_t d = context_.diag_chain_seq - diag_chain_before;
        const uint64_t s = g_chain_sessions.fetch_add(1, std::memory_order_relaxed) + 1;
        g_chain_exits.fetch_add(d, std::memory_order_relaxed);
        if (chain_cache_ != nullptr && context_.pc != kReturnSentinel) {
          const uint64_t npc = context_.pc;
          const size_t cset = ChainCacheIndex(npc) & ~size_t{1};
          const ChainCacheEntry* hit_slot = nullptr;
          for (size_t way = 0; way < kChainCacheWays; ++way) {
            const ChainCacheEntry& slot = chain_cache_[cset + way];
            if (slot.key == npc && slot.meta != nullptr) {
              hit_slot = &slot;
              break;
            }
          }
          if (hit_slot != nullptr) {
            g_miss_slot_yes.fetch_add(1, std::memory_order_relaxed);
          } else {
            g_miss_slot_no.fetch_add(1, std::memory_order_relaxed);
            if ((s % 65536u) == 1u && (s & 0x3FFFFu) != 0) {
              const ChainCacheEntry& slot = chain_cache_[cset];
              const NativeBlockCacheEntry& nc =
                  native_block_cache_[NativeBlockCacheSlot(npc)];
              __android_log_print(ANDROID_LOG_INFO, "NestVmChainMiss",
                                  "pc=%llx idx=%zu key=%llx meta=%p nc_pc=%llx nc_block=%p chained=%zu",
                                  (unsigned long long)npc, cset,
                                  (unsigned long long)slot.key,
                                  static_cast<const void*>(slot.meta),
                                  (unsigned long long)nc.pc,
                                  static_cast<const void*>(nc.block), chained);
            }
          }
        }
        if ((s & 0x3FFFFu) == 0) {
          size_t nz = 0;
          if (chain_cache_ != nullptr) {
            for (size_t ci = 0; ci < kChainCacheSize; ++ci) {
              if (chain_cache_[ci].meta != nullptr) ++nz;
            }
          }
          const uint64_t exits = g_chain_exits.load(std::memory_order_relaxed);
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmChainStat",
              "sessions=%llu exits=%llu ctx_seq=%llu hits=%llu avg=%.2f slots=%zu yes=%llu no=%llu",
              (unsigned long long)s, (unsigned long long)exits,
              (unsigned long long)context_.diag_chain_seq,
              (unsigned long long)context_.inline_chain_hits,
              static_cast<double>(exits) / static_cast<double>(s), nz,
              (unsigned long long)g_miss_slot_yes.load(std::memory_order_relaxed),
              (unsigned long long)g_miss_slot_no.load(std::memory_order_relaxed));
        }
      }
      total_ops += current_block->native_instruction_count;
      ++pending_jit_execs_;
      pending_jit_insns_ += current_block->native_instruction_count;
      fault_scope.completed_blocks = chained + 1;
      fault_scope.completed_ops = total_ops;
      if (current_block->runtime_boundary) {
        runtime_boundary = true;
        break;
      }
      if (chained + 1 >= kMaxChainedBlocks) break;
      if (context_.pc == kReturnSentinel) break;
      // 高频短块链上每块一次的取消/边界/代码代际查询摊薄到每 8 块一次；
      // 单次检查间隔仍只有约几百条 guest 指令，取消与 GC 安全点响应延迟可忽略。
      if ((chained & 7u) == 7u) {
        if (PollCancellation()) break;
        if (boundary_check_ &&
            !boundary_check_(boundary_check_ctx_, *this, error)) {
          break;
        }
        if (!IsNativeBlockCodeValid(current_block)) break;
      }
      const uint64_t next_pc = context_.pc;
      auto& next_slot =
          native_block_cache_[NativeBlockCacheSlot(next_pc)];
      if (next_slot.epoch != native_block_table_epoch_ ||
          next_slot.pc != next_pc || next_slot.block == nullptr ||
          next_slot.lease == nullptr ||
          !IsNativeBlockCodeValid(next_slot.block)) {
        // 链式出口目标未在本线程块缓存中：它已经处在连续 JIT 执行路径上，
        // 记下一次性提示让紧接着的分派绕过热度门槛直接编译，避免重新落回
        // 解码块解释器等待上万次执行。
        if (next_pc != kReturnSentinel) chain_exit_hot_pc_ = next_pc;
        break;
      }
      NativeBlock* next_block = next_slot.block;
      if (next_block->uses_fp_or_vector && (context_.fpcr & 0x1F00u) != 0) {
        break;
      }
      current_block = next_block;
      current_lease = next_slot.lease;
      prepare_block(current_block);
      context_.active_jit_meta = &current_block->meta;
    }
    context_.active_jit_meta = previous_active_meta;
    current_jit_fault_scope = fault_scope.previous;
    *executed = total_ops;
    if (runtime_boundary) {
      A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
      uint32_t boundary_instruction = 0;
      if (address_space_.ReadU32(context_.pc, &boundary_instruction)) {
        RecordBoundaryInstruction(boundary_instruction);
      }
      return BlockRunResult::kRuntimeBoundary;
    }
    return BlockRunResult::kExecuted;
  } else {
    context_.active_jit_meta = previous_active_meta;
    if (fault_scope.restore_host_fp) {
      asm volatile("msr fpcr, %0" : : "r"(fault_scope.saved_host_fpcr) : "memory");
      asm volatile("msr fpsr, %0" : : "r"(fault_scope.saved_host_fpsr) : "memory");
    }
    current_jit_fault_scope = fault_scope.previous;
    if (fault_scope.completed_blocks != 0) {
      pending_jit_execs_ += fault_scope.completed_blocks;
      pending_jit_insns_ += fault_scope.completed_ops;
    }
    fault_kind_ = fault_scope.fault_kind;
    fault_address_ = fault_scope.fault_address;
    if (fault_kind_ == A64FaultKind::kAlignment &&
        address_space_.Contains(fault_address_)) {
      fault_kind_ = A64FaultKind::kSegv;
    }
    context_.pc = fault_scope.guest_pc;
    if (error != nullptr) {
      *error = "nativevm: JIT fault signal=" +
               std::to_string(fault_scope.signal_number) + " pc=0x" + [&] {
                 char text[32];
                 std::snprintf(
                     text, sizeof(text), "%llx",
                     static_cast<unsigned long long>(fault_scope.guest_pc));
                 return std::string(text);
               }() + " address=0x" + [&] {
                 char text[32];
                 std::snprintf(
                     text, sizeof(text), "%llx",
                     static_cast<unsigned long long>(
                         fault_scope.fault_address));
                 return std::string(text);
               }();
    }
    *executed = static_cast<size_t>(fault_scope.completed_ops);
    return BlockRunResult::kFailed;
  }
#endif
}

}  // namespace nestvm::nativevm
