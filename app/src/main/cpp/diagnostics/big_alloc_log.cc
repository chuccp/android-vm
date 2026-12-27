// 临时诊断（仅 NESTVM_BIG_ALLOC_LOG 构建）：把本库的堆分配归因到调用点。
//  1) 按 malloc_usable_size（即 scudo size class）分桶统计累计与存活字节；
//  2) >= 256 B 的分配按 (bucket, 调用点) 累计字节，首次出现时抓一次回溯；
//  3) >= 2 MB 的分配额外按指针跟踪存活，区分常驻缓冲与瞬时缓冲。
// 默认构建不编译本文件，因此不影响常规 APK。
#include <android/log.h>
#include <malloc.h>
#include <unwind.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <time.h>

namespace {

constexpr size_t kBigAllocThreshold = 2u << 20;
constexpr size_t kSiteMinBytes = 16;
constexpr size_t kLiveMinBytes = 16;
constexpr uint32_t kBuckets = 40;
constexpr uint32_t kSiteSlots = 65536;
constexpr uint32_t kLiveSlots = 1u << 23;
constexpr uint32_t kFilterWords = 1024;
constexpr uint32_t kMaxBacktraceLogs = 400;
constexpr int kMaxFrames = 10;
constexpr int64_t kSummaryIntervalNs = 5000000000ll;
constexpr uint32_t kClockCheckMask = 8191;

struct Bucket {
  uint64_t count = 0;
  uint64_t bytes = 0;
};

struct SiteEntry {
  const void* pc = nullptr;
  uint32_t bucket = 0;
  uint64_t count = 0;
  uint64_t bytes = 0;
  uint64_t live_bytes = 0;
  int depth = 0;
  void* frames[kMaxFrames] = {};
};

constexpr size_t kLiveTombstone = ~static_cast<size_t>(0);
struct LiveSlot {
  void* ptr = nullptr;
  size_t size = 0;
  const void* pc = nullptr;
};

Bucket g_hist[kBuckets];
std::atomic<uint64_t> g_live[kBuckets];
std::atomic<uint64_t> g_live_count[kBuckets];
SiteEntry g_sites[kSiteSlots];
LiveSlot g_live_slots[kLiveSlots];
std::atomic<uint64_t> g_big_filter[kFilterWords];
std::atomic<uint32_t> g_backtrace_logs{0};
std::atomic<int64_t> g_next_summary_ns{0};
std::atomic<uint64_t> g_alloc_seq{0};
thread_local bool t_in_logger = false;

int64_t NowNs() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000000000ll + ts.tv_nsec;
}

uint32_t BucketOf(size_t size) {
  if (size == 0) return 0;
  const uint32_t lg = 63u - static_cast<uint32_t>(__builtin_clzll(size));
  return lg < kBuckets ? lg : kBuckets - 1;
}

uint32_t HashPtr(const void* p) {
  uint64_t v = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p));
  v ^= v >> 31;
  v *= 0x9e3779b97f4a7c15ull;
  v ^= v >> 29;
  return static_cast<uint32_t>(v);
}

bool FilterTest(uint32_t h) {
  const uint32_t bit = h & (kFilterWords * 64u - 1u);
  return (g_big_filter[bit >> 6].load(std::memory_order_relaxed) >> (bit & 63u)) & 1u;
}

void FilterSet(uint32_t h) {
  const uint32_t bit = h & (kFilterWords * 64u - 1u);
  g_big_filter[bit >> 6].fetch_or(1ull << (bit & 63u), std::memory_order_relaxed);
}

struct UnwindState {
  void** frames;
  int depth;
  int max;
};

_Unwind_Reason_Code UnwindCallback(struct _Unwind_Context* ctx, void* arg) {
  UnwindState* st = static_cast<UnwindState*>(arg);
  const uintptr_t ip = _Unwind_GetIP(ctx);
  if (ip == 0) return _URC_END_OF_STACK;
  if (st->depth >= st->max) return _URC_END_OF_STACK;
  st->frames[st->depth++] = reinterpret_cast<void*>(ip);
  return _URC_NO_REASON;
}

SiteEntry* FindOrAddSite(uint32_t bucket, const void* pc) {
  const uint32_t start = (HashPtr(pc) ^ (bucket * 0x9e3779b1u)) % kSiteSlots;
  for (uint32_t i = 0; i < kSiteSlots; i++) {
    SiteEntry& s = g_sites[(start + i) % kSiteSlots];
    if (s.pc == pc && s.bucket == bucket) return &s;
    if (s.pc == nullptr) {
      s.pc = pc;
      s.bucket = bucket;
      UnwindState st{s.frames, 0, kMaxFrames};
      _Unwind_Backtrace(UnwindCallback, &st);
      s.depth = st.depth;
      return &s;
    }
  }
  return nullptr;
}

void LogBacktrace(const SiteEntry& s) {
  if (s.depth <= 0) return;
  char buf[768];
  int off = snprintf(buf, sizeof(buf), "SITE bucket=%u pc=%p frames=%d", s.bucket, s.pc,
                     s.depth);
  for (int i = 0; i < s.depth && off < static_cast<int>(sizeof(buf)) - 24; i++) {
    off += snprintf(buf + off, sizeof(buf) - off, " %p", s.frames[i]);
  }
  __android_log_write(ANDROID_LOG_INFO, "NestVmBigAlloc", buf);
}

void DumpGlobalLiveSites();

void DumpSummary() {
  uint64_t live_total = 0;
  for (uint32_t b = 0; b < kBuckets; b++) {
    live_total += g_live[b].load(std::memory_order_relaxed);
  }
  char head[192];
  snprintf(head, sizeof(head), "SUMMARY live_mb=%.1f",
           static_cast<double>(live_total) / 1048576.0);
  __android_log_write(ANDROID_LOG_INFO, "NestVmBigAlloc", head);
  for (uint32_t b = 0; b < kBuckets; b++) {
    const uint64_t live = g_live[b].load(std::memory_order_relaxed);
    const Bucket& bk = g_hist[b];
    if (live < (1u << 20) && bk.bytes < (8u << 20)) continue;
    char line[224];
    snprintf(line, sizeof(line),
             "BUCKET log2=%u class>=%llu count=%llu cum_mb=%.1f live_mb=%.1f live_n=%llu", b,
             b == 0 ? 0ull : (1ull << b), static_cast<unsigned long long>(bk.count),
             static_cast<double>(bk.bytes) / 1048576.0,
             static_cast<double>(live) / 1048576.0,
             static_cast<unsigned long long>(
                 g_live_count[b].load(std::memory_order_relaxed)));
    __android_log_write(ANDROID_LOG_INFO, "NestVmBigAlloc", line);
    SiteEntry* picked[3] = {};
    for (uint32_t rank = 0; rank < 3; rank++) {
      SiteEntry* best = nullptr;
      for (uint32_t i = 0; i < kSiteSlots; i++) {
        SiteEntry& s = g_sites[i];
        if (s.pc == nullptr || s.bucket != b || s.bytes == 0) continue;
        bool done = false;
        for (uint32_t k = 0; k < rank; k++) {
          if (picked[k] == &s) {
            done = true;
            break;
          }
        }
        if (done) continue;
        if (best == nullptr || s.bytes > best->bytes) best = &s;
      }
      if (best == nullptr || best->bytes < (256u << 10)) break;
      picked[rank] = best;
      snprintf(line, sizeof(line),
               "  site=%p count=%llu cum_mb=%.1f live_mb=%.1f", best->pc,
               static_cast<unsigned long long>(best->count),
               static_cast<double>(best->bytes) / 1048576.0,
               static_cast<double>(best->live_bytes) / 1048576.0);
      __android_log_write(ANDROID_LOG_INFO, "NestVmBigAlloc", line);
      if (g_backtrace_logs.load(std::memory_order_relaxed) < kMaxBacktraceLogs) {
        g_backtrace_logs.fetch_add(1, std::memory_order_relaxed);
        LogBacktrace(*best);
      }
    }
    // 常驻（live）排行：累计大但已释放的临时缓冲与真正常驻的对象要分开看。
    SiteEntry* live_picked[4] = {};
    for (uint32_t rank = 0; rank < 4; rank++) {
      SiteEntry* best = nullptr;
      for (uint32_t i = 0; i < kSiteSlots; i++) {
        SiteEntry& s = g_sites[i];
        if (s.pc == nullptr || s.bucket != b || s.live_bytes == 0) continue;
        bool done = false;
        for (uint32_t k = 0; k < rank; k++) {
          if (live_picked[k] == &s) {
            done = true;
            break;
          }
        }
        if (done) continue;
        if (best == nullptr || s.live_bytes > best->live_bytes) best = &s;
      }
      if (best == nullptr || best->live_bytes < (128u << 10)) break;
      live_picked[rank] = best;
      snprintf(line, sizeof(line),
               "  livesite=%p count=%llu cum_mb=%.1f live_mb=%.1f", best->pc,
               static_cast<unsigned long long>(best->count),
               static_cast<double>(best->bytes) / 1048576.0,
               static_cast<double>(best->live_bytes) / 1048576.0);
      __android_log_write(ANDROID_LOG_INFO, "NestVmBigAlloc", line);
      if (g_backtrace_logs.load(std::memory_order_relaxed) < kMaxBacktraceLogs) {
        g_backtrace_logs.fetch_add(1, std::memory_order_relaxed);
        LogBacktrace(*best);
      }
    }
  }
  DumpGlobalLiveSites();
}

void DumpGlobalLiveSites() {
  char line[192];
  SiteEntry* picked[24] = {};
  for (uint32_t rank = 0; rank < 24; rank++) {
    SiteEntry* best = nullptr;
    for (uint32_t i = 0; i < kSiteSlots; i++) {
      SiteEntry& s = g_sites[i];
      if (s.pc == nullptr || s.live_bytes == 0) continue;
      bool done = false;
      for (uint32_t k = 0; k < rank; k++) {
        if (picked[k] == &s) { done = true; break; }
      }
      if (done) continue;
      if (best == nullptr || s.live_bytes > best->live_bytes) best = &s;
    }
    if (best == nullptr || best->live_bytes < (512u << 10)) break;
    picked[rank] = best;
    snprintf(line, sizeof(line),
             "  top=%p count=%llu cum_mb=%.1f live_mb=%.1f", best->pc,
             static_cast<unsigned long long>(best->count),
             static_cast<double>(best->bytes) / 1048576.0,
             static_cast<double>(best->live_bytes) / 1048576.0);
    __android_log_write(ANDROID_LOG_INFO, "NestVmBigAlloc", line);
  }
}

void NoteAlloc(void* ptr, const void* pc) {
  if (t_in_logger) return;
  t_in_logger = true;
  const size_t usable = malloc_usable_size(ptr);
  const uint32_t bucket = BucketOf(usable);
  g_hist[bucket].count += 1;
  g_hist[bucket].bytes += usable;
  g_live[bucket].fetch_add(usable, std::memory_order_relaxed);
  g_live_count[bucket].fetch_add(1, std::memory_order_relaxed);
  if (usable >= kSiteMinBytes) {
    if (SiteEntry* s = FindOrAddSite(bucket, pc)) {
      s->count += 1;
      s->bytes += usable;
      s->live_bytes += usable;
    }
    if (usable >= kLiveMinBytes) {
      const uint32_t h = HashPtr(ptr);
      FilterSet(h);
      const uint32_t start = h % kLiveSlots;
      LiveSlot* tombstone = nullptr;
      for (uint32_t i = 0; i < kLiveSlots; i++) {
        LiveSlot& s = g_live_slots[(start + i) % kLiveSlots];
        if (s.ptr == nullptr && s.size == 0) {
          LiveSlot* dst = tombstone != nullptr ? tombstone : &s;
          dst->ptr = ptr;
          dst->size = usable;
          dst->pc = pc;
          break;
        }
        if (s.ptr == nullptr && s.size == kLiveTombstone && tombstone == nullptr) {
          tombstone = &s;
        }
      }
    }
  }
  const uint64_t seq = g_alloc_seq.fetch_add(1, std::memory_order_relaxed);
  if ((seq & kClockCheckMask) == 0) {
    const int64_t now = NowNs();
    const int64_t next = g_next_summary_ns.load(std::memory_order_relaxed);
    if (next == 0) {
      g_next_summary_ns.store(now + kSummaryIntervalNs, std::memory_order_relaxed);
    } else if (now >= next) {
      g_next_summary_ns.store(now + kSummaryIntervalNs, std::memory_order_relaxed);
      DumpSummary();
    }
  }
  t_in_logger = false;
}

void NoteFree(void* ptr) {
  if (t_in_logger) return;
  t_in_logger = true;
  const size_t usable = malloc_usable_size(ptr);
  const uint32_t bucket = BucketOf(usable);
  g_live[bucket].fetch_sub(usable, std::memory_order_relaxed);
  g_live_count[bucket].fetch_sub(1, std::memory_order_relaxed);
  if (usable < kSiteMinBytes) {
    t_in_logger = false;
    return;
  }
  if (usable < kLiveMinBytes) {
    t_in_logger = false;
    return;
  }
  const uint32_t h = HashPtr(ptr);
  if (FilterTest(h)) {
    const uint32_t start = h % kLiveSlots;
    for (uint32_t i = 0; i < kLiveSlots; i++) {
      LiveSlot& s = g_live_slots[(start + i) % kLiveSlots];
      if (s.ptr == ptr) {
        if (SiteEntry* site = FindOrAddSite(bucket, s.pc)) {
          if (site->live_bytes >= s.size) site->live_bytes -= s.size;
          else site->live_bytes = 0;
        }
        s.ptr = nullptr;
        s.size = kLiveTombstone;
        s.pc = nullptr;
        break;
      }
      if (s.ptr == nullptr && s.size == 0) break;
    }
  }
  t_in_logger = false;
}

}  // namespace

// 链接期 --wrap：把本库内所有对 libc 分配器的引用改到 __wrap_*，从而连 C 侧
// malloc/calloc/realloc/memalign 一起归因（不只是 operator new）。
extern "C" {
void* __real_malloc(size_t);
void __real_free(void*);
void* __real_calloc(size_t, size_t);
void* __real_realloc(void*, size_t);
void* __real_memalign(size_t, size_t);
int __real_posix_memalign(void**, size_t, size_t);
void* __real_aligned_alloc(size_t, size_t);

void* __wrap_malloc(size_t size) {
  void* p = __real_malloc(size);
  if (p != nullptr) NoteAlloc(p, __builtin_return_address(0));
  return p;
}
void __wrap_free(void* p) {
  if (p != nullptr) NoteFree(p);
  __real_free(p);
}
void* __wrap_calloc(size_t n, size_t size) {
  void* p = __real_calloc(n, size);
  if (p != nullptr) NoteAlloc(p, __builtin_return_address(0));
  return p;
}
void* __wrap_realloc(void* old, size_t size) {
  const void* pc = __builtin_return_address(0);
  if (old != nullptr) NoteFree(old);  // 在 realloc 前统计旧块（usable_size 仍有效）
  void* p = __real_realloc(old, size);
  if (p != nullptr) {
    NoteAlloc(p, pc);
  } else if (old != nullptr) {
    NoteAlloc(old, pc);  // 失败时旧块仍存活，回补
  }
  return p;
}
void* __wrap_memalign(size_t alignment, size_t size) {
  void* p = __real_memalign(alignment, size);
  if (p != nullptr) NoteAlloc(p, __builtin_return_address(0));
  return p;
}
int __wrap_posix_memalign(void** out, size_t alignment, size_t size) {
  int rc = __real_posix_memalign(out, alignment, size);
  if (rc == 0 && out != nullptr && *out != nullptr) {
    NoteAlloc(*out, __builtin_return_address(0));
  }
  return rc;
}
void* __wrap_aligned_alloc(size_t alignment, size_t size) {
  void* p = __real_aligned_alloc(alignment, size);
  if (p != nullptr) NoteAlloc(p, __builtin_return_address(0));
  return p;
}
}  // extern "C"

#define NESTVM_BIG_NEW_IMPL(NAME, CALL)                            \
  __attribute__((visibility("default"))) void* NAME(size_t size) { \
    void* p = CALL;                                                \
    if (p != nullptr) NoteAlloc(p, __builtin_return_address(0));   \
    if (p == nullptr) __builtin_abort();                           \
    return p;                                                      \
  }

NESTVM_BIG_NEW_IMPL(operator new, __real_malloc(size != 0 ? size : 1))
NESTVM_BIG_NEW_IMPL(operator new[], __real_malloc(size != 0 ? size : 1))

__attribute__((visibility("default"))) void* operator new(
    size_t size, std::align_val_t alignment) {
  void* p = __real_memalign(static_cast<size_t>(alignment), size != 0 ? size : 1);
  if (p != nullptr) NoteAlloc(p, __builtin_return_address(0));
  if (p == nullptr) __builtin_abort();
  return p;
}

__attribute__((visibility("default"))) void operator delete(void* p) noexcept {
  if (p != nullptr) NoteFree(p);
  __real_free(p);
}

__attribute__((visibility("default"))) void operator delete[](void* p) noexcept {
  if (p != nullptr) NoteFree(p);
  __real_free(p);
}

__attribute__((visibility("default"))) void operator delete(void* p,
                                                            size_t size) noexcept {
  (void)size;
  if (p != nullptr) NoteFree(p);
  __real_free(p);
}

__attribute__((visibility("default"))) void operator delete[](void* p,
                                                              size_t size) noexcept {
  (void)size;
  if (p != nullptr) NoteFree(p);
  __real_free(p);
}

__attribute__((visibility("default"))) void operator delete(
    void* p, std::align_val_t) noexcept {
  if (p != nullptr) NoteFree(p);
  __real_free(p);
}

__attribute__((visibility("default"))) void operator delete(
    void* p, size_t, std::align_val_t) noexcept {
  if (p != nullptr) NoteFree(p);
  __real_free(p);
}

__attribute__((visibility("default"))) void* operator new[](
    size_t size, std::align_val_t alignment) {
  void* p = __real_memalign(static_cast<size_t>(alignment), size != 0 ? size : 1);
  if (p != nullptr) NoteAlloc(p, __builtin_return_address(0));
  if (p == nullptr) __builtin_abort();
  return p;
}

__attribute__((visibility("default"))) void operator delete[](
    void* p, std::align_val_t) noexcept {
  if (p != nullptr) NoteFree(p);
  __real_free(p);
}
