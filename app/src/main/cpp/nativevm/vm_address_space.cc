#include <chrono>
#include "nativevm/vm_address_space.h"
#include "nativevm/a64_cpu_jit_internal.h"

#include <sys/mman.h>
#include <unistd.h>

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif
#if defined(__linux__)
#include <sys/prctl.h>
#ifndef PR_SET_VMA
#define PR_SET_VMA 0x53564d41
#endif
#ifndef PR_SET_VMA_ANON_NAME
#define PR_SET_VMA_ANON_NAME 0
#endif
#endif

#include <algorithm>
#include <cstring>
#include <cerrno>
#include <atomic>
#include <limits>

#include "memory/heap.h"

#include <atomic>
#if defined(__ANDROID__)
#include <android/log.h>
#include <unistd.h>
#include <sys/syscall.h>
#endif
namespace nestvm::nativevm {

namespace {
uint64_t RetireNowMs() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch()).count());
}
}  // namespace
extern thread_local uint64_t g_nestvm_watch_pc;
extern std::atomic<uint64_t> g_nestvm_stack_watch_lo;
extern std::atomic<uint64_t> g_nestvm_stack_watch_hi;
extern std::atomic<uint32_t> g_nestvm_stack_watch_logs;
}
using nestvm::nativevm::g_nestvm_watch_pc;
using nestvm::nativevm::g_nestvm_stack_watch_lo;
using nestvm::nativevm::g_nestvm_stack_watch_hi;
using nestvm::nativevm::g_nestvm_stack_watch_logs;
namespace {
inline void NestVmStackWatchCheck(uintptr_t address, const void* data, size_t size) {
#if defined(__ANDROID__)
  const uint64_t lo = g_nestvm_stack_watch_lo.load(std::memory_order_relaxed);
  if (lo == 0) return;
  const uint64_t hi = g_nestvm_stack_watch_hi.load(std::memory_order_relaxed);
  const uint64_t a = static_cast<uint64_t>(address);
  if (a + size <= lo || a >= hi) return;
  if (size > 16) return;
  bool bits_only = true;
  for (size_t i = 0; i < size; ++i) {
    if (static_cast<const uint8_t*>(data)[i] > 1) { bits_only = false; break; }
  }
  if (!bits_only) return;
  if (g_nestvm_stack_watch_logs.fetch_add(1, std::memory_order_relaxed) >= 500) return;
  uint64_t v = 0;
  std::memcpy(&v, data, size < 8 ? size : 8);
  __android_log_print(ANDROID_LOG_INFO, "NestVmStkW",
                      "pc=0x%llx tid=%d addr=0x%llx val=0x%llx size=%zu",
                      (unsigned long long)g_nestvm_watch_pc,
                      (int)syscall(SYS_gettid), (unsigned long long)a,
                      (unsigned long long)v, size);
#endif
}
}  // namespace
namespace nestvm::nativevm {
namespace {

// 诊断：给匿名映射打内核 VMA 名（内核 5.17+ PR_SET_VMA_ANON_NAME），smaps 里会显示
// 为 [anon:名字]。否则 guest 预留/堆区在 smaps 里全是无名 [anon]，无法归因。失败无
// 副作用。debug.nestvm.vmaname=1 开启。
void NameAnonVma(void* base, size_t size, const char* name) {
#if defined(__linux__)
  static const bool enabled = []() {
#if defined(__ANDROID__)
    char prop[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.vmaname", prop) > 0 && prop[0] == '1';
#else
    return false;
#endif
  }();
  // prctl(PR_SET_VMA_ANON_NAME) 要拿进程级 mmap 写锁。实测放在每条 guest mmap 的
  // 热路径上会把 176 个线程的缺页全部串行化：compiles 从约 8 万/秒掉到约 300/秒，
  // VMA 数从约 7000 涨到 9083（命名后相邻匿名 VMA 不再合并）。只给 >=1MB 的映射
  // 命名，调用次数从「每条 mmap」降到几百次量级。
  constexpr size_t kNameMinBytes = size_t{1} << 20;
  if (!enabled || base == nullptr || size < kNameMinBytes || name == nullptr ||
      name[0] == '\0') {
    return;
  }
  const int rc = ::prctl(PR_SET_VMA, PR_SET_VMA_ANON_NAME,
          reinterpret_cast<unsigned long>(base), static_cast<unsigned long>(size),
          reinterpret_cast<unsigned long>(name));
  if (rc != 0) {
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 6) {
      __android_log_print(ANDROID_LOG_WARN, "NestVmVmaName",
                          "prctl name=%s size=%zu failed errno=%d", name, size, errno);
    }
  }
#else
  (void)base;
  (void)size;
  (void)name;
#endif
}

bool AddOverflows(uintptr_t address, size_t size) {
  return size > std::numeric_limits<uintptr_t>::max() - address;
}

uint64_t SignExtendValue(uint64_t value, unsigned bits) {
  const uint64_t sign = uint64_t{1} << (bits - 1);
  const uint64_t mask =
      bits == 64 ? std::numeric_limits<uint64_t>::max()
                 : (uint64_t{1} << bits) - 1;
  value &= mask;
  return (value ^ sign) - sign;
}

// 跨线程共享的只读 range 直映缓存：避免 libnestvm 作为 dlopen DSO 时
// thread_local 走动态 TLS resolver。每槽用 seq 奇偶 seqlock 保护；结构变更由
// range_generation_ 统一失效，旧 generation 条目不再命中。
struct CachedGuestRange {
  std::atomic<uint32_t> seq{0};
  std::atomic<const void*> space{nullptr};
  std::atomic<uint64_t> generation{0};
  std::atomic<uintptr_t> begin{0};
  std::atomic<uintptr_t> end{0};
  std::atomic<int> protection{0};
  std::atomic<uint64_t> code_epoch{0};
};

constexpr size_t kGuestRangeCacheSize = 8192;
CachedGuestRange shared_guest_range_cache[kGuestRangeCacheSize];

size_t GuestRangeCacheSlot(uintptr_t address) {
  return ((address >> 12) ^ (address >> 20) ^ (address >> 28)) &
         (kGuestRangeCacheSize - 1);
}

bool LookupCachedGuestRange(const void* space, uint64_t generation,
                            uintptr_t address, uintptr_t end,
                            int* protection, uintptr_t* range_end_out = nullptr,
                            uint64_t* code_epoch_out = nullptr) {
  CachedGuestRange& entry = shared_guest_range_cache[GuestRangeCacheSlot(address)];
  for (int attempt = 0; attempt < 4; ++attempt) {
    const uint32_t seq1 = entry.seq.load(std::memory_order_acquire);
    if ((seq1 & 1u) != 0) continue;
    if (entry.space.load(std::memory_order_relaxed) != space ||
        entry.generation.load(std::memory_order_relaxed) != generation) {
      return false;
    }
    const uintptr_t begin = entry.begin.load(std::memory_order_relaxed);
    const uintptr_t range_end = entry.end.load(std::memory_order_relaxed);
    const int range_protection =
        entry.protection.load(std::memory_order_relaxed);
    const uint64_t range_code_epoch =
        entry.code_epoch.load(std::memory_order_relaxed);
    const uint32_t seq2 = entry.seq.load(std::memory_order_acquire);
    if (seq1 != seq2) continue;
    if (address < begin || end > range_end) return false;
    if (protection != nullptr) *protection = range_protection;
    if (range_end_out != nullptr) *range_end_out = range_end;
    if (code_epoch_out != nullptr) *code_epoch_out = range_code_epoch;
    return true;
  }
  return false;
}

void StoreCachedGuestRange(const void* space, uint64_t generation,
                           uintptr_t address, const GuestRange& range) {
  CachedGuestRange& entry = shared_guest_range_cache[GuestRangeCacheSlot(address)];
  uint32_t seq = entry.seq.load(std::memory_order_relaxed);
  if ((seq & 1u) != 0) return;
  if (!entry.seq.compare_exchange_strong(seq, seq + 1,
                                         std::memory_order_acq_rel,
                                         std::memory_order_relaxed)) {
    return;
  }
  entry.space.store(space, std::memory_order_relaxed);
  entry.generation.store(generation, std::memory_order_relaxed);
  entry.begin.store(range.begin, std::memory_order_relaxed);
  entry.end.store(range.end, std::memory_order_relaxed);
  entry.protection.store(range.protection, std::memory_order_relaxed);
  entry.code_epoch.store(range.code_epoch, std::memory_order_relaxed);
  entry.seq.store(seq + 2, std::memory_order_release);
}

// 某个 GuestRange 的 code_epoch 推进后，把该地址空间内覆盖此范围的所有
// range 直映缓存条目的 epoch 一并更新（调用方已持 ranges 独占锁）。
void UpdateCachedRangeEpoch(const void* space, uintptr_t begin, uintptr_t end,
                            uint64_t epoch) {
  for (size_t i = 0; i < kGuestRangeCacheSize; ++i) {
    CachedGuestRange& entry = shared_guest_range_cache[i];
    if (entry.space.load(std::memory_order_relaxed) != space) continue;
    const uintptr_t eb = entry.begin.load(std::memory_order_relaxed);
    const uintptr_t ee = entry.end.load(std::memory_order_relaxed);
    if (eb < end && ee > begin) {
      entry.code_epoch.store(epoch, std::memory_order_release);
    }
  }
}

// 共享缓存已覆盖热路径范围检查；不再为每个线程保留 thread_local 缓存。
// libnestvm 作为 dlopen DSO 时 thread_local 访问会走动态 TLS resolver，
// 在每次 guest 内存读写上引入额外间接调用开销。
inline bool LookupThreadRange(const GuestAddressSpace* space,
                              uint64_t generation, uintptr_t address,
                              uintptr_t end, int* protection,
                              uintptr_t* range_end_out = nullptr) {
  (void)space;
  (void)generation;
  (void)address;
  (void)end;
  (void)protection;
  (void)range_end_out;
  return false;
}
inline void RememberThreadRange(const GuestAddressSpace* space,
                                uint64_t generation, uintptr_t begin,
                                uintptr_t end, int protection) {
  (void)space;
  (void)generation;
  (void)begin;
  (void)end;
  (void)protection;
}

}  // namespace

GuestAddressSpace::~GuestAddressSpace() {
  Clear();
}

void* GuestAddressSpace::Reserve(size_t size, int protection,
                                 const std::string& name, std::string* error,
                                 GuestMemoryKind kind, uint32_t generation,
                                 size_t page_size) {
  if (size == 0) {
    if (error != nullptr) *error = "nativevm: cannot reserve zero bytes";
    return nullptr;
  }
  const size_t host_page_size =
      static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  const size_t alignment =
      page_size > host_page_size ? page_size : host_page_size;
  if (size > std::numeric_limits<size_t>::max() - alignment) {
    if (error != nullptr) *error = "nativevm: guest mapping size overflow";
    return nullptr;
  }
  // Host mmap returned addresses are already host-page aligned. Only reserve an
  // extra alignment page when the guest asks for a stricter alignment (larger
  // guest page size); the common case needs no prefix/suffix munmap, which
  // avoids splitting/merging VMAs on every guest mmap/munmap.
  const bool extra_alignment = alignment > host_page_size;
  const size_t reservation = extra_alignment ? size + alignment : size;
  void* raw =
      ::mmap(nullptr, reservation, protection, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (raw == MAP_FAILED) {
    if (error != nullptr) *error = "nativevm: mmap failed";
    return nullptr;
  }
#if defined(MADV_HUGEPAGE)
  // 设备 THP 实测 enabled=[madvise]、defrag=[madvise]：被 MADV_HUGEPAGE 标记的区域
  // 缺页时内核会直接做内存规整去凑 2MB 大页。实测 A/B（同 APK、同口径、各约 190s）：
  //   GC 停顿 488,783/356,948us -> 33,954/25,915us（约 14x 更快）
  //   帧间隔均值 85.6ms -> 70.7ms、over25ms 540 -> 395、presented 53 -> 61
  //   每 JIT 块常驻 3.72KB -> 3.56KB（内存无回归，nohuge 臂同期多跑 2.7x 编译）
  // 代价：最差单次帧间隔 6.6s -> 9.6s。默认关闭大页，与 memory/heap.cc 堆区口径一致；
  // debug.nestvm.nohuge=0 可退回旧口径。
  static const bool huge_ok = []() {
#if defined(__ANDROID__)
    char prop[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.nohuge", prop) > 0) {
      return prop[0] == '0';
    }
#endif
    return false;
  }();
  if (huge_ok && reservation >= (2u << 20)) {
    ::madvise(raw, reservation, MADV_HUGEPAGE);
  }
#endif
  const uintptr_t raw_begin = reinterpret_cast<uintptr_t>(raw);
  const uintptr_t aligned_begin =
      (raw_begin + alignment - 1) & ~(static_cast<uintptr_t>(alignment) - 1);
  if (extra_alignment) {
    const size_t prefix = aligned_begin - raw_begin;
    if (prefix != 0) ::munmap(reinterpret_cast<void*>(raw_begin), prefix);
    const size_t suffix = reservation - prefix - size;
    if (suffix != 0) {
      ::munmap(reinterpret_cast<void*>(aligned_begin + size), suffix);
    }
  }
  void* base = reinterpret_cast<void*>(aligned_begin);
  NameAnonVma(base, size, name.c_str());
  GuestMapping mapping;
  mapping.base = base;
  mapping.size = size;
  mapping.protection = protection;
  mapping.kind = kind;
  mapping.page_size = page_size;
  mapping.generation = generation;
  mapping.name = name;
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!RegisterLocked(reinterpret_cast<uintptr_t>(base), size, protection, name,
                      kind, generation, page_size, error)) {
    ::munmap(base, size);
    return nullptr;
  }
  mappings_.push_back(std::move(mapping));
  return base;
}

bool GuestAddressSpace::Register(uintptr_t begin, size_t size, int protection,
                                 const std::string& name, std::string* error,
                                 GuestMemoryKind kind, uint32_t generation,
                                 size_t page_size) {
  std::unique_lock<std::shared_mutex> lock(mutex_);
  EraseRetiredOverlappingLocked(begin, begin + size);
  return RegisterLocked(begin, size, protection, name, kind, generation,
                        page_size, error);
}

bool GuestAddressSpace::Adopt(void* base, size_t size, int protection,
                              const std::string& name, std::string* error,
                              GuestMemoryKind kind, uint32_t generation,
                              size_t page_size, uint64_t file_offset,
                              bool file_backed, bool has_file_identity,
                              uint32_t dev_major, uint32_t dev_minor,
                              uint64_t inode) {
  if (base == nullptr) {
    if (error != nullptr) *error = "nativevm: cannot adopt null mapping";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!RegisterLocked(reinterpret_cast<uintptr_t>(base), size, protection,
                      name, kind, generation, page_size, error)) {
    return false;
  }
  for (GuestRange& range : ranges_) {
    if (range.begin != reinterpret_cast<uintptr_t>(base)) continue;
    range.file_offset = file_offset;
    range.file_backed = file_backed;
    range.has_file_identity = has_file_identity;
    range.dev_major = dev_major;
    range.dev_minor = dev_minor;
    range.inode = inode;
    break;
  }
  EraseRetiredOverlappingLocked(reinterpret_cast<uintptr_t>(base),
                                reinterpret_cast<uintptr_t>(base) + size);
  mappings_.push_back(GuestMapping{base, size, protection, kind, page_size,
                                   generation, name});
  return true;
}

bool GuestAddressSpace::Unmap(uintptr_t begin, size_t size,
                              std::string* error) {
  if (size == 0 || AddOverflows(begin, size)) {
    if (error != nullptr) *error = "nativevm: invalid unmap range";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  const uintptr_t end = begin + size;
  bool changed = false;
  bool host_error = false;

  // Linux munmap/MAP_FIXED 语义：允许范围跨越多个映射、部分裁剪映射，
  // 也允许范围内包含未映射的空洞（munmap 对空洞返回成功）。
  std::vector<GuestMapping> updated_mappings;
  updated_mappings.reserve(mappings_.size() + 1);
  for (GuestMapping& mapping : mappings_) {
    const uintptr_t mapping_begin = reinterpret_cast<uintptr_t>(mapping.base);
    const uintptr_t mapping_end = mapping_begin + mapping.size;
    if (mapping_end <= begin || mapping_begin >= end) {
      updated_mappings.push_back(std::move(mapping));
      continue;
    }
    const uintptr_t cut_begin = std::max(mapping_begin, begin);
    const uintptr_t cut_end = std::min(mapping_end, end);
    const size_t cut_size = cut_end - cut_begin;
    const GuestRange* cut_range = FindRangeLocked(cut_begin);
    const bool tiny_exec_rwx =
        cut_size <= 65536 && mapping.kind == GuestMemoryKind::kGeneric &&
        mapping.name.rfind("guest-mmap", 0) == 0 && cut_range != nullptr &&
        cut_range->end >= cut_end &&
        (cut_range->protection & (PROT_READ | PROT_WRITE | PROT_EXEC)) ==
            (PROT_READ | PROT_WRITE | PROT_EXEC);
    if (tiny_exec_rwx) {
      ReapRetiredLocked(false);
      if (::mprotect(reinterpret_cast<void*>(cut_begin), cut_size,
                     PROT_READ) == 0) {
        retired_ranges_[cut_begin] =
            RetiredRange{cut_end, RetireNowMs() + 2000};
        retired_bytes_ += cut_size;
      } else if (::munmap(reinterpret_cast<void*>(cut_begin), cut_size) != 0) {
        host_error = true;
      }
    } else if (::munmap(reinterpret_cast<void*>(cut_begin), cut_size) != 0) {
      host_error = true;
    }
    changed = true;
    if (mapping_begin < cut_begin) {
      GuestMapping left = mapping;
      left.size = cut_begin - mapping_begin;
      updated_mappings.push_back(std::move(left));
    }
    if (cut_end < mapping_end) {
      GuestMapping right = mapping;
      right.base = reinterpret_cast<void*>(cut_end);
      right.size = mapping_end - cut_end;
      updated_mappings.push_back(std::move(right));
    }
  }
  if (host_error) {
    if (error != nullptr) *error = "nativevm: munmap failed";
    return false;
  }
  mappings_ = std::move(updated_mappings);

  std::vector<GuestRange> updated_ranges;
  updated_ranges.reserve(ranges_.size() + 2);
  bool removed_executable = false;
  for (const GuestRange& range : ranges_) {
    if (range.end <= begin || range.begin >= end) {
      updated_ranges.push_back(range);
      continue;
    }
    changed = true;
    if ((range.protection & PROT_EXEC) != 0) removed_executable = true;
    if (range.begin < begin) {
      GuestRange left = range;
      left.end = begin;
      updated_ranges.push_back(std::move(left));
    }
    if (range.end > end) {
      GuestRange right = range;
      right.begin = end;
      updated_ranges.push_back(std::move(right));
    }
  }
  if (!changed) return true;
  // 只有解除可执行映射才可能让已编译 JIT 块失效；普通数据区 munmap
  // 不应推进全局 code_epoch（否则每次堆/线程栈释放都会清空所有线程的 JIT）。
  if (removed_executable) TouchCodeLocked(begin, size);
  range_generation_.fetch_add(1, std::memory_order_acq_rel);
  ranges_ = std::move(updated_ranges);
  range_generation_.fetch_add(1, std::memory_order_release);
  return true;
}

namespace {
void SliceGuestRange(const GuestRange& source, uintptr_t new_begin,
                     uintptr_t new_end, GuestRange* out) {
  *out = source;
  out->begin = new_begin;
  out->end = new_end;
  if (source.kind == GuestMemoryKind::kModuleImage && source.file_backed) {
    out->file_offset = source.file_offset + (new_begin - source.begin);
  }
}
}  // namespace

bool GuestAddressSpace::Protect(uintptr_t begin, size_t size, int protection,
                                std::string* error) {
  if (size == 0 || AddOverflows(begin, size)) {
    if (error != nullptr) *error = "nativevm: invalid mprotect range";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  // Linux mprotect 语义：范围可以跨越多个相邻映射（VMA）分别改保护，
  // 只要整段都已映射；仅当范围内存在未映射空洞或越界时才失败。
  const uintptr_t span_end = begin + size;
  uintptr_t covered = begin;
  for (const GuestRange& range : ranges_) {
    if (range.end <= covered) continue;
    if (range.begin > covered) break;
    if (range.end > covered) covered = range.end;
    if (covered >= span_end) break;
  }
  if (covered < span_end) {
    if (error != nullptr) *error = "nativevm: mprotect outside guest memory";
    return false;
  }
  if (::mprotect(reinterpret_cast<void*>(begin), size, protection) != 0) {
    if (error != nullptr) *error = "nativevm: mprotect failed";
    return false;
  }
  const uintptr_t end = begin + size;
  bool code_affecting = (protection & PROT_EXEC) != 0;
  bool protection_changed = false;
  for (const GuestRange& range : ranges_) {
    if (range.end <= begin || range.begin >= end) continue;
    if ((range.protection & PROT_EXEC) != 0) code_affecting = true;
    if (range.protection != protection) protection_changed = true;
  }
  if (code_affecting && protection_changed) TouchCodeLocked(begin, size);
#if defined(__ANDROID__)
  if ((protection & PROT_WRITE) == 0) {
    for (const GuestRange& r : ranges_) {
      if (r.end <= begin || r.begin >= end) continue;
      if ((r.protection & PROT_WRITE) != 0 && r.kind == GuestMemoryKind::kHeap) {
        __android_log_print(ANDROID_LOG_WARN, "NestVmMemGuard",
            "protect-heap-ro begin=0x%llx size=%zu prot=0x%x "
            "range=[0x%llx,0x%llx) name=%s",
            (unsigned long long)begin, size, protection,
            (unsigned long long)r.begin, (unsigned long long)r.end,
            r.name.c_str());
      }
    }
  }
#endif
  std::vector<GuestRange> updated;
  updated.reserve(ranges_.size() + 2);
  for (const GuestRange& range : ranges_) {
    if (range.end <= begin || range.begin >= end) {
      updated.push_back(range);
      continue;
    }
    if (range.begin < begin) {
      GuestRange left;
      SliceGuestRange(range, range.begin, begin, &left);
      updated.push_back(std::move(left));
    }
    GuestRange changed;
    SliceGuestRange(range, std::max(range.begin, begin),
                    std::min(range.end, end), &changed);
    changed.protection = protection;
    changed.host_writable = (protection & (PROT_WRITE | PROT_EXEC)) ==
                            (PROT_WRITE | PROT_EXEC);
    changed.visible_only = false;
    updated.push_back(std::move(changed));
    if (range.end > end) {
      GuestRange right;
      SliceGuestRange(range, end, range.end, &right);
      updated.push_back(std::move(right));
    }
  }
  if (!updated.empty()) {
    // 与 Linux VMA 语义一致：一次 mprotect 后，相邻且属性相同的区间
    // 合并回单个 range，避免同一保护区域残留人为分裂边界。
    std::vector<GuestRange> merged;
    merged.reserve(updated.size());
    for (GuestRange& range : updated) {
      if (!merged.empty()) {
        GuestRange& last = merged.back();
        if (last.end == range.begin &&
            last.protection == range.protection && last.kind == range.kind &&
            last.page_size == range.page_size &&
            last.generation == range.generation &&
            last.code_epoch == range.code_epoch && last.name == range.name &&
            last.host_writable == range.host_writable &&
            last.visible_only == range.visible_only &&
            (last.kind != GuestMemoryKind::kModuleImage ||
             (last.file_backed == range.file_backed &&
              (!last.file_backed ||
               last.file_offset + (last.end - last.begin) ==
                   range.file_offset)))) {
          last.end = range.end;
          continue;
        }
      }
      merged.push_back(std::move(range));
    }
    updated.swap(merged);
  }
  range_generation_.fetch_add(1, std::memory_order_acq_rel);
  ranges_ = std::move(updated);
  range_generation_.fetch_add(1, std::memory_order_release);
  return true;
}

bool GuestAddressSpace::ProtectVisible(uintptr_t begin, size_t size,
                                       int protection, std::string* error,
                                       uint64_t file_offset, const char* label,
                                       bool file_backed) {
  if (size == 0 || AddOverflows(begin, size)) {
    if (error != nullptr) *error = "nativevm: invalid visible mprotect range";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  const uintptr_t span_end = begin + size;
  uintptr_t covered = begin;
  for (const GuestRange& range : ranges_) {
    if (range.end <= covered) continue;
    if (range.begin > covered) break;
    if (range.end > covered) covered = range.end;
    if (covered >= span_end) break;
  }
  if (covered < span_end) {
    if (error != nullptr) *error = "nativevm: visible mprotect outside guest memory";
    return false;
  }
  const uintptr_t end = begin + size;
  bool code_affecting = (protection & PROT_EXEC) != 0;
  bool protection_changed = false;
  for (const GuestRange& range : ranges_) {
    if (range.end <= begin || range.begin >= end) continue;
    if ((range.protection & PROT_EXEC) != 0) code_affecting = true;
    if (range.protection != protection) protection_changed = true;
  }
  if (code_affecting && protection_changed) TouchCodeLocked(begin, size);
  std::vector<GuestRange> updated;
  updated.reserve(ranges_.size() + 2);
  for (const GuestRange& range : ranges_) {
    if (range.end <= begin || range.begin >= end) {
      updated.push_back(range);
      continue;
    }
    if (range.begin < begin) {
      GuestRange left;
      SliceGuestRange(range, range.begin, begin, &left);
      updated.push_back(std::move(left));
    }
    GuestRange changed;
    SliceGuestRange(range, std::max(range.begin, begin),
                    std::min(range.end, end), &changed);
    changed.protection = protection;
    changed.host_writable = true;
    changed.visible_only = true;
    if (label != nullptr) {
      changed.name = label;
      changed.kind = GuestMemoryKind::kGeneric;
    }
    if (file_backed) {
      if (file_offset != ~uint64_t{0}) {
        changed.file_offset = file_offset + (changed.begin - begin);
      }
    } else {
      changed.file_backed = false;
      changed.file_offset = 0;
    }
    updated.push_back(std::move(changed));
    if (range.end > end) {
      GuestRange right;
      SliceGuestRange(range, end, range.end, &right);
      updated.push_back(std::move(right));
    }
  }
  std::vector<GuestRange> merged;
  merged.reserve(updated.size());
  for (GuestRange& range : updated) {
    if (!merged.empty()) {
      GuestRange& last = merged.back();
      if (last.end == range.begin &&
          last.protection == range.protection && last.kind == range.kind &&
          last.page_size == range.page_size &&
          last.generation == range.generation &&
          last.code_epoch == range.code_epoch && last.name == range.name &&
          last.host_writable == range.host_writable &&
            last.visible_only == range.visible_only &&
            (last.kind != GuestMemoryKind::kModuleImage ||
             (last.file_backed == range.file_backed &&
              (!last.file_backed ||
               last.file_offset + (last.end - last.begin) ==
                   range.file_offset)))) {
        last.end = range.end;
        continue;
      }
    }
    merged.push_back(std::move(range));
  }
  range_generation_.fetch_add(1, std::memory_order_acq_rel);
  ranges_ = std::move(merged);
  range_generation_.fetch_add(1, std::memory_order_release);
  return true;
}

bool GuestAddressSpace::IsVisibleOnlyRange(uintptr_t begin, size_t size) const {
  if (size == 0 || AddOverflows(begin, size)) return false;
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const uintptr_t end = begin + size;
  uintptr_t covered = begin;
  for (const GuestRange& range : ranges_) {
    if (range.end <= covered) continue;
    if (range.begin > covered) return false;
    if (!range.visible_only) return false;
    if (range.end > covered) covered = range.end;
    if (covered >= end) return true;
  }
  return covered >= end;
}

bool GuestAddressSpace::IsHostExecutableRange(uintptr_t begin, size_t size) const {
  if (size == 0 || AddOverflows(begin, size)) return false;
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const uintptr_t end = begin + size;
  uintptr_t covered = begin;
  for (const GuestRange& range : ranges_) {
    if (range.end <= covered) continue;
    if (range.begin > covered) return false;
    if ((range.protection & PROT_EXEC) == 0 || range.visible_only) return false;
    if (range.end > covered) covered = range.end;
    if (covered >= end) return true;
  }
  return covered >= end;
}

bool GuestAddressSpace::SnapshotExecutableRange(uintptr_t begin, size_t size,
                                               std::string* error,
                                               bool guest_writable) {
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
    if (error != nullptr) *error = "nativevm: invalid host page size";
    return false;
  }
  if (size == 0 || AddOverflows(begin, size) ||
      (begin % static_cast<uintptr_t>(page_size)) != 0 ||
      (size % static_cast<size_t>(page_size)) != 0) {
    if (error != nullptr) *error = "nativevm: invalid page snapshot range";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  const uintptr_t end = begin + size;
  // 校验整段已被映射、可读、非可写、非可执行（调用方已按 ELF PT_LOAD 检查过，
  // 这里在锁内再校验一次，防止并发 Protect/Unmap 改变状态）。
  uintptr_t covered = begin;
  bool any_host_exec = false;
  bool any_visible_only = false;
  for (const GuestRange& range : ranges_) {
    if (range.end <= covered) continue;
    if (range.begin > covered) break;
    if ((range.protection & PROT_READ) == 0) {
      if (error != nullptr) *error = "nativevm: page snapshot not readable";
      return false;
    }
    if ((range.protection & PROT_EXEC) != 0) {
      if (range.visible_only) {
        any_visible_only = true;
      } else {
        any_host_exec = true;
      }
    }
    if (range.end > covered) covered = range.end;
    if (covered >= end) break;
  }
  if (covered < end) {
    if (error != nullptr) *error = "nativevm: page snapshot outside guest memory";
    return false;
  }
  // 目标语义权限：guest 要求 RWX 时宿主页仍然只映射 RX（Android 应用域
  // 不允许 W^X），但 ranges_ 记录 WRITE|EXEC，后续 guest 写入经
  // GuestAddressSpace::Write 临时切 RW 写完再切回 RX。
  const int target_protection =
      PROT_READ | PROT_EXEC | (guest_writable ? PROT_WRITE : 0);
  if (any_host_exec && !any_visible_only) {
    // 已经处于可执行快照页：只需更新 guest 语义保护位（例如 RX->RWX）。
  } else {
  std::vector<uint8_t> copy(size);
  std::memcpy(copy.data(), reinterpret_cast<const void*>(begin), size);
  // 不能 mmap(MAP_FIXED, 匿名 RW)+memcpy+再 mprotect RX：mmap 清零到 memcpy
  // 完成之间存在零指令窗口，其它解释/JIT 线程读到 0x00000000 会触发 guest
  // SIGILL（直执行提升可执行页时实测命中）。也不能直接
  // 对 app_data 文件映射 mprotect(PROT_EXEC)（SELinux 禁止）。这里先把有效
  // 指令写入 memfd，再用 MAP_FIXED 直接映射成 RX：VA 原子切换到已填充内容
  // 的可执行页，无零窗口，且与 JIT 的 execmem 映射同一放行路径。整个连续段
  // 只创建一个 memfd 并一次映射，避免大库逐页 syscall。
  bool mapped_ready = false;
#if defined(__linux__) && defined(SYS_memfd_create)
  {
    const int fd = static_cast<int>(
        ::syscall(SYS_memfd_create, "nestvm-exec", 1 /* MFD_CLOEXEC */));
    if (fd >= 0) {
      bool prepared = (::ftruncate(fd, static_cast<off_t>(size)) == 0);
      ssize_t offset = 0;
      while (prepared && offset < static_cast<ssize_t>(size)) {
        const ssize_t n = ::pwrite(
            fd, copy.data() + offset, static_cast<size_t>(size - offset),
            static_cast<off_t>(offset));
        if (n <= 0) {
          prepared = false;
          break;
        }
        offset += n;
      }
      if (prepared) {
        void* mapped = ::mmap(reinterpret_cast<void*>(begin), size,
                              PROT_READ | PROT_EXEC,
                              MAP_SHARED | MAP_FIXED, fd, 0);
        if (mapped == reinterpret_cast<void*>(begin)) mapped_ready = true;
      }
      ::close(fd);
    }
  }
#endif
  if (!mapped_ready) {
    void* remapped = ::mmap(reinterpret_cast<void*>(begin), size,
                            PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (remapped != reinterpret_cast<void*>(begin)) {
      if (error != nullptr) *error = "nativevm: anonymous page remap failed";
      return false;
    }
    std::memcpy(remapped, copy.data(), size);
    if (::mprotect(remapped, size, PROT_READ | PROT_EXEC) != 0) {
      if (error != nullptr) *error = "nativevm: page snapshot mprotect failed";
      return false;
    }
  }
  }
  TouchCodeLocked(begin, size);
  std::vector<GuestRange> updated;
  updated.reserve(ranges_.size() + 2);
  for (const GuestRange& range : ranges_) {
    if (range.end <= begin || range.begin >= end) {
      updated.push_back(range);
      continue;
    }
    if (range.begin < begin) {
      GuestRange left;
      SliceGuestRange(range, range.begin, begin, &left);
      updated.push_back(std::move(left));
    }
    GuestRange changed;
    SliceGuestRange(range, std::max(range.begin, begin),
                    std::min(range.end, end), &changed);
    changed.protection = target_protection;
    changed.host_writable = false;
    changed.visible_only = false;
    updated.push_back(std::move(changed));
    if (range.end > end) {
      GuestRange right;
      SliceGuestRange(range, end, range.end, &right);
      updated.push_back(std::move(right));
    }
  }
  std::vector<GuestRange> merged;
  merged.reserve(updated.size());
  for (GuestRange& range : updated) {
    if (!merged.empty()) {
      GuestRange& last = merged.back();
      if (last.end == range.begin &&
          last.protection == range.protection && last.kind == range.kind &&
          last.page_size == range.page_size &&
          last.generation == range.generation &&
          last.code_epoch == range.code_epoch && last.name == range.name &&
            last.host_writable == range.host_writable &&
            last.visible_only == range.visible_only &&
            (last.kind != GuestMemoryKind::kModuleImage ||
             (last.file_backed == range.file_backed &&
              (!last.file_backed ||
               last.file_offset + (last.end - last.begin) ==
                   range.file_offset)))) {
        last.end = range.end;
        continue;
      }
    }
    merged.push_back(std::move(range));
  }
  range_generation_.fetch_add(1, std::memory_order_acq_rel);
  ranges_ = std::move(merged);
  range_generation_.fetch_add(1, std::memory_order_release);
  return true;
}

bool GuestAddressSpace::RegisterLocked(
    uintptr_t begin, size_t size, int protection, const std::string& name,
    GuestMemoryKind kind, uint32_t generation, size_t page_size,
    std::string* error) {
  if (size == 0 || AddOverflows(begin, size)) {
    if (error != nullptr) *error = "nativevm: invalid guest range";
    return false;
  }
  const uintptr_t end = begin + size;
  for (const GuestRange& existing : ranges_) {
    if (begin < existing.end && end > existing.begin) {
      if (error != nullptr) *error = "nativevm: overlapping guest range";
      return false;
    }
  }
  if (page_size == 0) {
    page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  }
  // 新增区间不改变既有区间（下面已校验不重叠），因此无需递增
  // range_generation_ 去失效全局缓存：新增映射只影响全新地址，旧缓存项
  // 仍然有效。仅 Unmap/Protect/Clear 改变既有区间时才递增 generation。
  GuestRange range{begin, end, protection, kind, page_size,
                   generation, code_epoch_.load(std::memory_order_relaxed), name,
                   (protection & (PROT_WRITE | PROT_EXEC)) ==
                       (PROT_WRITE | PROT_EXEC)};
  const auto position = std::lower_bound(
      ranges_.begin(), ranges_.end(), begin,
      [](const GuestRange& existing, uintptr_t value) {
        return existing.begin < value;
      });
  ranges_.insert(position, std::move(range));
  return true;
}

void GuestAddressSpace::ReapRetiredLocked(bool expire_all) {
  if (retired_ranges_.empty()) return;
  const uint64_t now = RetireNowMs();
  for (auto it = retired_ranges_.begin(); it != retired_ranges_.end();) {
    const bool expired = expire_all || now >= it->second.deadline_ms;
    const bool too_many = retired_ranges_.size() > 256;
    const bool too_big = retired_bytes_ > (2u << 20);
    if (!expired && !too_many && !too_big) { ++it; continue; }
    const size_t len = it->second.end - it->first;
    ::munmap(reinterpret_cast<void*>(it->first), len);
    if (retired_bytes_ >= len) retired_bytes_ -= len; else retired_bytes_ = 0;
    it = retired_ranges_.erase(it);
  }
}

bool GuestAddressSpace::RetiredReadableLocked(uintptr_t address,
                                              size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  auto it = retired_ranges_.upper_bound(address);
  if (it == retired_ranges_.begin()) return false;
  --it;
  return address >= it->first && address + size <= it->second.end;
}

void GuestAddressSpace::EraseRetiredOverlappingLocked(uintptr_t begin,
                                                      uintptr_t end) {
  if (retired_ranges_.empty()) return;
  for (auto it = retired_ranges_.begin(); it != retired_ranges_.end();) {
    if (it->second.end <= begin || it->first >= end) { ++it; continue; }
    if (it->first >= begin && it->second.end <= end) {
      const size_t len = it->second.end - it->first;
      if (retired_bytes_ >= len) retired_bytes_ -= len; else retired_bytes_ = 0;
      // MAP_FIXED 已覆盖或在 Adopt 前由调用方覆盖该地址，只清记录不再 munmap。
      it = retired_ranges_.erase(it);
    } else {
      // 罕见的部分重叠：直接释放保留页，避免残留交集记录误放行。
      ::munmap(reinterpret_cast<void*>(it->first),
               it->second.end - it->first);
      const size_t len = it->second.end - it->first;
      if (retired_bytes_ >= len) retired_bytes_ -= len; else retired_bytes_ = 0;
      it = retired_ranges_.erase(it);
    }
  }
}

void GuestAddressSpace::Clear() {
  std::unique_lock<std::shared_mutex> lock(mutex_);
  for (const GuestMapping& mapping : mappings_) {
    if (mapping.base != nullptr && mapping.size != 0) {
      ::munmap(mapping.base, mapping.size);
    }
  }
  ReapRetiredLocked(true);
  mappings_.clear();
  range_generation_.fetch_add(1, std::memory_order_acq_rel);
  ranges_.clear();
  range_generation_.fetch_add(1, std::memory_order_release);
}

bool GuestAddressSpace::Contains(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  const uint64_t generation1 =
      range_generation_.load(std::memory_order_acquire);
  if ((generation1 & 1u) == 0) {
    int protection = 0;
    if (LookupCachedGuestRange(this, generation1, address, end, &protection)) {
      const uint64_t generation2 =
          range_generation_.load(std::memory_order_acquire);
      if (generation1 == generation2) return true;
    }
  }
  std::shared_lock<std::shared_mutex> lock(mutex_);
  return ContainsLocked(address, size);
}

const GuestRange* GuestAddressSpace::FindRangeLocked(
    uintptr_t address) const {
  if (ranges_.empty()) return nullptr;
  const auto it = std::upper_bound(
      ranges_.begin(), ranges_.end(), address,
      [](uintptr_t value, const GuestRange& range) {
        return value < range.begin;
      });
  if (it == ranges_.begin()) return nullptr;
  const GuestRange& range = *(it - 1);
  return address < range.end ? &range : nullptr;
}

bool GuestAddressSpace::SpanProtectionLocked(uintptr_t address, uintptr_t end,
                                            int* protection) const {
  if (address >= end || ranges_.empty()) return false;
  auto it = std::upper_bound(
      ranges_.begin(), ranges_.end(), address,
      [](uintptr_t value, const GuestRange& range) {
        return value < range.begin;
      });
  if (it == ranges_.begin()) return false;
  --it;
  uintptr_t cursor = address;
  int combined = PROT_READ | PROT_WRITE | PROT_EXEC;
  while (cursor < end) {
    if (cursor < it->begin || cursor >= it->end) return false;
    combined &= it->protection;
    cursor = std::min(end, it->end);
    if (cursor < end) {
      ++it;
      if (it == ranges_.end() || it->begin != cursor) return false;
    }
  }
  if (protection != nullptr) *protection = combined;
  return true;
}

bool GuestAddressSpace::ContainsLocked(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  return SpanProtectionLocked(address, end, nullptr);
}

bool GuestAddressSpace::IsReadable(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  const uint64_t generation1 =
      range_generation_.load(std::memory_order_acquire);
  if ((generation1 & 1u) == 0) {
    int protection = 0;
    if (LookupCachedGuestRange(this, generation1, address, end, &protection)) {
      const uint64_t generation2 =
          range_generation_.load(std::memory_order_acquire);
      if (generation1 == generation2) {
        return (protection & PROT_READ) != 0;
      }
    }
  }
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const uint64_t generation = range_generation_.load(std::memory_order_acquire);
  const GuestRange* range = FindRangeLocked(address);
  if (range != nullptr && end <= range->end) {
    if ((generation & 1u) == 0) {
      StoreCachedGuestRange(this, generation, address, *range);
    }
    return (range->protection & PROT_READ) != 0;
  }
  int protection = 0;
  if (SpanProtectionLocked(address, end, &protection)) {
    return (protection & PROT_READ) != 0;
  }
  if (RetiredReadableLocked(address, size)) return true;
  return nestvm::mem::HostAccessibleRangeCovers(address, size, false);
}

bool GuestAddressSpace::IsReadableLocked(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  int protection = 0;
  return SpanProtectionLocked(address, end, &protection) &&
         (protection & PROT_READ) != 0;
}

bool GuestAddressSpace::IsWritable(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  const uint64_t generation1 =
      range_generation_.load(std::memory_order_acquire);
  if ((generation1 & 1u) == 0) {
    int protection = 0;
    if (LookupCachedGuestRange(this, generation1, address, end, &protection)) {
      const uint64_t generation2 =
          range_generation_.load(std::memory_order_acquire);
      if (generation1 == generation2) {
        return (protection & PROT_WRITE) != 0;
      }
    }
  }
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const uint64_t generation = range_generation_.load(std::memory_order_acquire);
  const GuestRange* range = FindRangeLocked(address);
  if (range != nullptr && end <= range->end) {
    if ((generation & 1u) == 0) {
      StoreCachedGuestRange(this, generation, address, *range);
    }
    return (range->protection & PROT_WRITE) != 0;
  }
  int protection = 0;
  if (SpanProtectionLocked(address, end, &protection)) {
    return (protection & PROT_WRITE) != 0;
  }
  return nestvm::mem::HostAccessibleRangeCovers(address, size);
}

size_t GuestAddressSpace::WritableBytesFrom(uintptr_t address) const {
  int protection = 0;
  uintptr_t range_end = 0;
  const uint64_t generation1 =
      range_generation_.load(std::memory_order_acquire);
  if ((generation1 & 1u) == 0 &&
      LookupCachedGuestRange(this, generation1, address, address + 1,
                             &protection, &range_end)) {
    const uint64_t generation2 =
        range_generation_.load(std::memory_order_acquire);
    if (generation1 == generation2) {
      if ((protection & PROT_WRITE) == 0 || range_end <= address) return 0;
      return static_cast<size_t>(range_end - address);
    }
  }
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const GuestRange* range = FindRangeLocked(address);
  if (range == nullptr) {
    return nestvm::mem::HostAccessibleSpanFrom(address, static_cast<size_t>(-1));
  }
  if ((range->protection & PROT_WRITE) == 0) return 0;
  if ((range_generation_.load(std::memory_order_acquire) & 1u) == 0) {
    StoreCachedGuestRange(this, range_generation_.load(std::memory_order_acquire),
                          address, *range);
  }
  return static_cast<size_t>(range->end - address);
}

bool GuestAddressSpace::IsWritableLocked(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  int protection = 0;
  return SpanProtectionLocked(address, end, &protection) &&
         (protection & PROT_WRITE) != 0;
}

bool GuestAddressSpace::IsExecutable(uintptr_t address) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const GuestRange* range = FindRangeLocked(address);
  return range != nullptr && (range->protection & PROT_EXEC) != 0;
}

bool GuestAddressSpace::HostWritableExecutableRange(uintptr_t address,
                                                    size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  std::shared_lock<std::shared_mutex> lock(mutex_);
  uintptr_t covered = address;
  for (const GuestRange& range : ranges_) {
    if (range.end <= covered) continue;
    if (range.begin > covered) break;
    if ((range.protection & (PROT_WRITE | PROT_EXEC)) !=
            (PROT_WRITE | PROT_EXEC) ||
        !range.host_writable) {
      return false;
    }
    if (range.end > covered) covered = range.end;
    if (covered >= end) break;
  }
  return covered >= end;
}

bool GuestAddressSpace::HasExecutableRange() const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  for (const GuestRange& range : ranges_) {
    if ((range.protection & PROT_EXEC) != 0) return true;
  }
  return false;
}

uint64_t GuestAddressSpace::CodeEpoch() const {
  return code_epoch_.load(std::memory_order_acquire);
}

uint64_t GuestAddressSpace::CodeEpochFor(uintptr_t address) const {
  const uint64_t generation = range_generation_.load(std::memory_order_acquire);
  uint64_t epoch = 0;
  if (LookupCachedGuestRange(this, generation, address, address + 1, nullptr,
                             nullptr, &epoch)) {
    return epoch;
  }
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const GuestRange* range = FindRangeLocked(address);
  if (range == nullptr) return 0;
  const uint64_t current_generation =
      range_generation_.load(std::memory_order_relaxed);
  if ((current_generation & 1u) == 0) {
    StoreCachedGuestRange(this, current_generation, address, *range);
  }
  return range->code_epoch;
}

bool GuestAddressSpace::IsRuntimeGeneratedExecutable(
    uintptr_t address) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const GuestRange* range = FindRangeLocked(address);
  return range != nullptr && (range->protection & PROT_EXEC) != 0 &&
         !range->file_backed;
}


uint64_t GuestAddressSpace::CodeTouchSeq() const {
  return code_touch_seq_.load(std::memory_order_acquire);
}

uint64_t GuestAddressSpace::MemoryEpoch() const {
  return memory_epoch_.load(std::memory_order_acquire);
}

void GuestAddressSpace::NoteMemoryWrite() {
  if (exclusive_monitors_.load(std::memory_order_relaxed) != 0) {
    memory_epoch_.fetch_add(1, std::memory_order_release);
  }
}

void GuestAddressSpace::AcquireExclusiveMonitor() {
  exclusive_monitors_.fetch_add(1, std::memory_order_acq_rel);
}

void GuestAddressSpace::ReleaseExclusiveMonitor() {
  exclusive_monitors_.fetch_sub(1, std::memory_order_acq_rel);
}

void GuestAddressSpace::InvalidateAllCode() {
  g_code_epoch_bumps.fetch_add(1, std::memory_order_relaxed);
  std::unique_lock<std::shared_mutex> lock(mutex_);
  const uint64_t epoch =
      code_epoch_.fetch_add(1, std::memory_order_acq_rel) + 1;
  for (GuestRange& range : ranges_) range.code_epoch = epoch;
  UpdateCachedRangeEpoch(this, 0, std::numeric_limits<uintptr_t>::max(), epoch);
  code_touch_seq_.fetch_add(1, std::memory_order_release);
}

bool GuestAddressSpace::InvalidateCode(uintptr_t begin, uintptr_t end,
                                       std::string* error) {
  if (end <= begin || AddOverflows(begin, end - begin)) {
    if (error != nullptr) *error = "nativevm: invalid code invalidation range";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!ContainsLocked(begin, end - begin)) {
    if (error != nullptr) {
      *error = "nativevm: code invalidation outside guest memory";
    }
    return false;
  }
  TouchCodeLocked(begin, end - begin);
  return true;
}

uint64_t GuestAddressSpace::TouchCodeLocked(uintptr_t begin, uintptr_t size) {
  if (size == 0) return code_epoch_.load(std::memory_order_relaxed);
  g_code_epoch_bumps.fetch_add(1, std::memory_order_relaxed);
  if (size >= (uint64_t{1} << 62)) {
    g_epoch_full.fetch_add(1, std::memory_order_relaxed);
  } else {
    g_epoch_range.fetch_add(1, std::memory_order_relaxed);
  }
  const uint64_t epoch =
      code_epoch_.fetch_add(1, std::memory_order_acq_rel) + 1;
  const uintptr_t end = begin + size;
  for (GuestRange& range : ranges_) {
    if (begin < range.end && end > range.begin) {
      range.code_epoch = epoch;
    }
  }
  UpdateCachedRangeEpoch(this, begin, end, epoch);
  code_touch_seq_.fetch_add(1, std::memory_order_release);
  return epoch;
}

bool GuestAddressSpace::Read(uintptr_t address, void* out, size_t size) const {
  if (out == nullptr || size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  const uint64_t generation1 =
      range_generation_.load(std::memory_order_acquire);
  if ((generation1 & 1u) == 0) {
    int protection = 0;
    if (LookupThreadRange(this, generation1, address, end, &protection)) {
      if ((protection & PROT_READ) == 0) return false;
      if (size == 1) {
        *reinterpret_cast<uint8_t*>(out) =
            *reinterpret_cast<const uint8_t*>(address);
      } else if (size == 4) {
        uint32_t value;
        std::memcpy(&value, reinterpret_cast<const void*>(address), 4);
        std::memcpy(out, &value, 4);
      } else {
        std::memcpy(out, reinterpret_cast<const void*>(address), size);
      }
      return true;
    }
    if (LookupCachedGuestRange(this, generation1, address, end, &protection)) {
      const uint64_t generation2 =
          range_generation_.load(std::memory_order_acquire);
      if (generation1 == generation2) {
        RememberThreadRange(this, generation1, address, end, protection);
        if ((protection & PROT_READ) == 0) return false;
        std::memcpy(out, reinterpret_cast<const void*>(address), size);
        return true;
      }
    }
  }
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const uint64_t generation =
      range_generation_.load(std::memory_order_acquire);
  const GuestRange* range = FindRangeLocked(address);
  if (range == nullptr || end > range->end) {
    int protection = 0;
    if (SpanProtectionLocked(address, end, &protection)) {
      if ((protection & PROT_READ) == 0) return false;
      std::memcpy(out, reinterpret_cast<const void*>(address), size);
      return true;
    }
    if (RetiredReadableLocked(address, size)) {
      std::memcpy(out, reinterpret_cast<const void*>(address), size);
      return true;
    }
    if (nestvm::mem::HostAccessibleRangeCovers(address, size, false)) {
      std::memcpy(out, reinterpret_cast<const void*>(address), size);
      return true;
    }
    return false;
  }
  if ((range->protection & PROT_READ) == 0) return false;
  if ((generation & 1u) == 0) {
    StoreCachedGuestRange(this, generation, address, *range);
    RememberThreadRange(this, generation, range->begin, range->end,
                        range->protection);
  }
  std::memcpy(out, reinterpret_cast<const void*>(address), size);
  return true;
}

size_t GuestAddressSpace::ReadableBytesFrom(uintptr_t address,
                                            size_t max_size) const {
  if (max_size == 0) return 0;
  int protection = 0;
  uintptr_t range_end = 0;
  const uint64_t generation1 =
      range_generation_.load(std::memory_order_acquire);
  if ((generation1 & 1u) == 0) {
    if (LookupThreadRange(this, generation1, address, address + 1,
                          &protection, &range_end)) {
      if ((protection & PROT_READ) == 0 || range_end <= address) return 0;
      return std::min<size_t>(max_size, range_end - address);
    }
    if (LookupCachedGuestRange(this, generation1, address, address + 1,
                               &protection, &range_end)) {
      const uint64_t generation2 =
          range_generation_.load(std::memory_order_acquire);
      if (generation1 == generation2) {
        RememberThreadRange(this, generation1, address, range_end, protection);
        if ((protection & PROT_READ) == 0 || range_end <= address) return 0;
        return std::min<size_t>(max_size, range_end - address);
      }
    }
  }
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const uint64_t generation = range_generation_.load(std::memory_order_acquire);
  const GuestRange* range = FindRangeLocked(address);
  if (range == nullptr) {
    auto rit = retired_ranges_.upper_bound(address);
    if (rit != retired_ranges_.begin()) {
      --rit;
      if (address >= rit->first && address < rit->second.end) {
        return std::min<size_t>(max_size, rit->second.end - address);
      }
    }
    return nestvm::mem::HostAccessibleSpanFrom(address, max_size, false);
  }
  if ((range->protection & PROT_READ) == 0) return 0;
  if ((generation & 1u) == 0) {
    StoreCachedGuestRange(this, generation, address, *range);
    RememberThreadRange(this, generation, range->begin, range->end,
                        range->protection);
  }
  return std::min<size_t>(max_size, range->end - address);
}

GuestAddressSpace::CStringReadResult GuestAddressSpace::ReadCString(
    uintptr_t address, size_t max_len, std::string* out) const {
  if (out == nullptr) return CStringReadResult::kFault;
  out->clear();
  if (address == 0) return CStringReadResult::kFault;
  size_t total = 0;
  while (total < max_len) {
    const size_t span = ReadableBytesFrom(address + total, max_len - total);
    if (span == 0) {
      return total == 0 ? CStringReadResult::kFault
                        : CStringReadResult::kNoTerminator;
    }
    const char* base = reinterpret_cast<const char*>(address + total);
    const void* nul = std::memchr(base, 0, span);
    if (nul != nullptr) {
      const size_t len =
          total + static_cast<size_t>(static_cast<const char*>(nul) - base);
      out->assign(reinterpret_cast<const char*>(address), len);
      return CStringReadResult::kOk;
    }
    total += span;
  }
  return CStringReadResult::kNoTerminator;
}

uint64_t GuestAddressSpace::CStringLength(uintptr_t address,
                                          size_t max_len) const {
  if (address == 0) return 0;
  size_t total = 0;
  while (total < max_len) {
    const size_t span = ReadableBytesFrom(address + total, max_len - total);
    if (span == 0) return total;
    const char* base = reinterpret_cast<const char*>(address + total);
    const void* nul = std::memchr(base, 0, span);
    if (nul != nullptr) {
      return total + static_cast<size_t>(static_cast<const char*>(nul) - base);
    }
    total += span;
  }
  return total;
}

bool GuestAddressSpace::MoveMemory(uintptr_t destination, uintptr_t source,
                                   size_t size) {
  if (size == 0) return true;
  if (AddOverflows(destination, size) || AddOverflows(source, size)) return false;
  if (!IsReadable(source, size) || !IsWritable(destination, size)) return false;
  if (ReadableBytesFrom(source, size) >= size &&
      WritableBytesFrom(destination) >= size &&
      (!IsExecutable(destination) ||
       HostWritableExecutableRange(destination, size))) {
    NoteMemoryWrite();
    std::memmove(reinterpret_cast<void*>(destination),
                 reinterpret_cast<const void*>(source), size);
    return true;
  }
  const bool backwards = destination > source && destination < source + size;
  uint8_t buffer[4096];
  size_t processed = 0;
  while (processed < size) {
    const size_t remaining = size - processed;
    const size_t want = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
    const size_t probe = backwards ? size - processed - want : processed;
    const size_t rspan = ReadableBytesFrom(source + probe, want);
    const size_t wspan = std::min<size_t>(WritableBytesFrom(destination + probe), want);
    size_t n = rspan < wspan ? rspan : wspan;
    if (n > want) n = want;
    if (n == 0) return false;
    const size_t off = backwards ? size - processed - n : processed;
    if (!Read(source + off, buffer, n) ||
        !Write(destination + off, buffer, n)) {
      return false;
    }
    processed += n;
  }
  return true;
}

bool GuestAddressSpace::FillMemory(uintptr_t destination, uint8_t value,
                                   size_t size) {
  if (size == 0) return true;
  if (AddOverflows(destination, size) || !IsWritable(destination, size)) {
    return false;
  }
  if (WritableBytesFrom(destination) >= size &&
      (!IsExecutable(destination) ||
       HostWritableExecutableRange(destination, size))) {
    NoteMemoryWrite();
    std::memset(reinterpret_cast<void*>(destination), value, size);
    return true;
  }
  uint8_t buffer[4096];
  std::memset(buffer, value, sizeof(buffer));
  size_t processed = 0;
  while (processed < size) {
    const size_t remaining = size - processed;
    const size_t wspan = std::min<size_t>(WritableBytesFrom(destination + processed), remaining);
    if (wspan == 0) return false;
    size_t n = wspan < remaining ? wspan : remaining;
    if (n > sizeof(buffer)) n = sizeof(buffer);
    if (!Write(destination + processed, buffer, n)) return false;
    processed += n;
  }
  return true;
}

bool GuestAddressSpace::Write(uintptr_t address, const void* data, size_t size) {
  if (data == nullptr || size == 0 || AddOverflows(address, size)) return false;
  NestVmStackWatchCheck(address, data, size);
  const uintptr_t end = address + size;
  const uint64_t generation1 =
      range_generation_.load(std::memory_order_acquire);
  if ((generation1 & 1u) == 0) {
    int protection = 0;
    if (LookupThreadRange(this, generation1, address, end, &protection)) {
      if ((protection & PROT_WRITE) == 0) return false;
      if ((protection & PROT_EXEC) == 0) {
        NoteMemoryWrite();
        if (size == 1) {
          *reinterpret_cast<uint8_t*>(address) =
              *reinterpret_cast<const uint8_t*>(data);
        } else if (size == 4) {
          uint32_t value;
          std::memcpy(&value, data, 4);
          std::memcpy(reinterpret_cast<void*>(address), &value, 4);
        } else {
          std::memcpy(reinterpret_cast<void*>(address), data, size);
        }
        return true;
      }
    }
    if (LookupCachedGuestRange(this, generation1, address, end, &protection)) {
      const uint64_t generation2 =
          range_generation_.load(std::memory_order_acquire);
      if (generation1 == generation2) {
        RememberThreadRange(this, generation1, address, end, protection);
        if ((protection & PROT_WRITE) == 0) {
#if defined(__ANDROID__)
          __android_log_print(ANDROID_LOG_WARN, "NestVmMemGuard",
              "write-deny-cache addr=0x%llx size=%zu prot=0x%x gen=%llu",
              (unsigned long long)address, size, protection,
              (unsigned long long)generation1);
#endif
          return false;
        }
        if ((protection & PROT_EXEC) == 0) {
          NoteMemoryWrite();
          std::memcpy(reinterpret_cast<void*>(address), data, size);
          return true;
        }
      }
    }
  }
  {
    // 普通数据写入不修改 ranges_ 结构，使用 shared_lock，避免频繁写入触发
    // shared_mutex 独占解锁时的 condvar 广播；多线程写不同 guest 地址可并行。
    std::shared_lock<std::shared_mutex> lock(mutex_);
    const uint64_t generation =
        range_generation_.load(std::memory_order_acquire);
    const GuestRange* range = FindRangeLocked(address);
    if (range == nullptr || end > range->end) {
      int protection = 0;
      if (SpanProtectionLocked(address, end, &protection)) {
        if ((protection & PROT_WRITE) == 0) {
#if defined(__ANDROID__)
          __android_log_print(ANDROID_LOG_WARN, "NestVmMemGuard",
              "write-deny-span-shared addr=0x%llx size=%zu prot=0x%x",
              (unsigned long long)address, size, protection);
#endif
          return false;
        }
        if ((protection & PROT_EXEC) == 0) {
          NoteMemoryWrite();
          std::memcpy(reinterpret_cast<void*>(address), data, size);
          return true;
        }
        // 跨 range 且含可执行段：交给下面的独占锁慢路径处理。
      } else if (nestvm::mem::HostAccessibleRangeCovers(address, size)) {
        std::memcpy(reinterpret_cast<void*>(address), data, size);
        return true;
      } else {
        return false;
      }
    } else if ((range->protection & PROT_WRITE) == 0) {
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_WARN, "NestVmMemGuard",
          "write-deny-range addr=0x%llx size=%zu prot=0x%x gen=%llu "
          "range=[0x%llx,0x%llx) kind=%d name=%s",
          (unsigned long long)address, size, range->protection,
          (unsigned long long)generation,
          (unsigned long long)range->begin, (unsigned long long)range->end,
          static_cast<int>(range->kind), range->name.c_str());
#endif
      return false;
    }
    if ((generation & 1u) == 0) {
      StoreCachedGuestRange(this, generation, address, *range);
      RememberThreadRange(this, generation, range->begin, range->end,
                          range->protection);
    }
    if ((range->protection & PROT_EXEC) == 0) {
      NoteMemoryWrite();
      std::memcpy(reinterpret_cast<void*>(address), data, size);
      return true;
    }
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  const GuestRange* range = FindRangeLocked(address);
  if (range == nullptr || end > range->end) {
    int protection = 0;
    if (SpanProtectionLocked(address, end, &protection)) {
      if ((protection & PROT_WRITE) == 0) {
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_WARN, "NestVmMemGuard",
            "write-deny-span addr=0x%llx size=%zu prot=0x%x",
            (unsigned long long)address, size, protection);
#endif
        return false;
      }
      // 跨相邻 range：按段拷贝。若某段为宿主 RX（guest RWX）则临时切 RW 再恢复 RX。
      const uintptr_t host_page =
          static_cast<uintptr_t>(::sysconf(_SC_PAGESIZE));
      const bool host_page_valid =
          host_page != 0 && (host_page & (host_page - 1)) == 0;
      const bool has_exec = (protection & PROT_EXEC) != 0;
      if (has_exec && !host_page_valid) return false;
      auto it = std::upper_bound(
          ranges_.begin(), ranges_.end(), address,
          [](uintptr_t value, const GuestRange& r) {
            return value < r.begin;
          });
      if (it == ranges_.begin()) return false;
      --it;
      uintptr_t cursor = address;
      while (cursor < end) {
        if (cursor < it->begin || cursor >= it->end) return false;
        const uintptr_t chunk_end = std::min(end, it->end);
        const size_t chunk = static_cast<size_t>(chunk_end - cursor);
        const uint8_t* src =
            reinterpret_cast<const uint8_t*>(data) + (cursor - address);
        if ((it->protection & PROT_EXEC) != 0 && !it->host_writable) {
          const uintptr_t page_begin = cursor & ~(host_page - 1);
          const uintptr_t page_end = (chunk_end + host_page - 1) &
                                     ~(host_page - 1);
          if (::mprotect(reinterpret_cast<void*>(page_begin),
                         page_end - page_begin, PROT_READ | PROT_WRITE) != 0) {
            return false;
          }
          std::memcpy(reinterpret_cast<void*>(cursor), src, chunk);
          if (::mprotect(reinterpret_cast<void*>(page_begin),
                         page_end - page_begin, PROT_READ | PROT_EXEC) != 0) {
            return false;
          }
        } else {
          std::memcpy(reinterpret_cast<void*>(cursor), src, chunk);
        }
        cursor = chunk_end;
        if (cursor < end) {
          ++it;
          if (it == ranges_.end() || it->begin != cursor) return false;
        }
      }
      NoteMemoryWrite();
      if (has_exec) TouchCodeLocked(address, size);
      return true;
    }
    if (nestvm::mem::HostAccessibleRangeCovers(address, size)) {
      std::memcpy(reinterpret_cast<void*>(address), data, size);
      return true;
    }
    return false;
  }
  if ((range->protection & PROT_WRITE) == 0) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmMemGuard",
        "write-deny-range2 addr=0x%llx size=%zu prot=0x%x "
        "range=[0x%llx,0x%llx) kind=%d name=%s",
        (unsigned long long)address, size, range->protection,
        (unsigned long long)range->begin, (unsigned long long)range->end,
        static_cast<int>(range->kind), range->name.c_str());
#endif
    return false;
  }
  NoteMemoryWrite();
  if ((range->protection & PROT_EXEC) != 0 &&
      (range->protection & PROT_WRITE) != 0 && !range->host_writable) {
    // guest 语义 RWX 页但宿主页是只读+可执行（memfd 快照/Android W^X）：
    // 写时临时切 RW，写完立刻恢复 RX，避免 execmod/WX 崩溃。匿名 execmem
    // 页宿主本身保持 RWX（host_writable=true），走下面的直接 memcpy 快路径。
    const uintptr_t host_page =
        static_cast<uintptr_t>(::sysconf(_SC_PAGESIZE));
    if (host_page == 0 || (host_page & (host_page - 1)) != 0) {
      return false;
    }
    const uintptr_t page_begin = address & ~(host_page - 1);
    const uintptr_t page_end = (end + host_page - 1) & ~(host_page - 1);
    if (::mprotect(reinterpret_cast<void*>(page_begin),
                   page_end - page_begin, PROT_READ | PROT_WRITE) != 0) {
      return false;
    }
    std::memcpy(reinterpret_cast<void*>(address), data, size);
    if (::mprotect(reinterpret_cast<void*>(page_begin),
                   page_end - page_begin, PROT_READ | PROT_EXEC) != 0) {
      return false;
    }
  } else {
    std::memcpy(reinterpret_cast<void*>(address), data, size);
  }
  // 只有可执行映射中的写入才可能修改 guest 指令，通用数据写入无需推进
  // code_epoch，否则会不必要地清空 JIT 块缓存。
  if ((range->protection & PROT_EXEC) != 0) {
    TouchCodeLocked(address, size);
  }
  return true;
}

bool GuestAddressSpace::ReadU8(uintptr_t address, uint8_t* out) const {
  return Read(address, out, sizeof(*out));
}

bool GuestAddressSpace::ReadU16(uintptr_t address, uint16_t* out) const {
  return Read(address, out, sizeof(*out));
}

bool GuestAddressSpace::ReadU32(uintptr_t address, uint32_t* out) const {
  return Read(address, out, sizeof(*out));
}

bool GuestAddressSpace::ReadU64(uintptr_t address, uint64_t* out) const {
  return Read(address, out, sizeof(*out));
}

bool GuestAddressSpace::WriteU8(uintptr_t address, uint8_t value) {
  return Write(address, &value, sizeof(value));
}

bool GuestAddressSpace::WriteU16(uintptr_t address, uint16_t value) {
  return Write(address, &value, sizeof(value));
}

bool GuestAddressSpace::WriteU32(uintptr_t address, uint32_t value) {
  return Write(address, &value, sizeof(value));
}

bool GuestAddressSpace::WriteU64(uintptr_t address, uint64_t value) {
  return Write(address, &value, sizeof(value));
}

namespace {

uint64_t AtomicWidthMask(unsigned bits) {
  return bits >= 64 ? std::numeric_limits<uint64_t>::max()
                    : ((uint64_t{1} << bits) - 1);
}

uint64_t ComputeRmwValue(uint64_t old, uint64_t operand, unsigned bits,
                         GuestAtomicOperation operation) {
  const uint64_t mask = AtomicWidthMask(bits);
  operand &= mask;
  uint64_t updated = old & mask;
  switch (operation) {
    case GuestAtomicOperation::kAdd:
      updated = (updated + operand) & mask;
      break;
    case GuestAtomicOperation::kClear:
      updated = (updated & ~operand) & mask;
      break;
    case GuestAtomicOperation::kXor:
      updated = (updated ^ operand) & mask;
      break;
    case GuestAtomicOperation::kOr:
      updated = (updated | operand) & mask;
      break;
    case GuestAtomicOperation::kSignedMax:
    case GuestAtomicOperation::kSignedMin: {
      const int64_t left =
          static_cast<int64_t>(bits == 64 ? updated
                                          : (updated << (64 - bits)) >> (64 - bits));
      const int64_t right = static_cast<int64_t>(
          bits == 64 ? operand : (operand << (64 - bits)) >> (64 - bits));
      updated = static_cast<uint64_t>(operation == GuestAtomicOperation::kSignedMax
                                          ? (left > right ? left : right)
                                          : (left < right ? left : right));
      break;
    }
    case GuestAtomicOperation::kUnsignedMax:
      updated = updated > operand ? updated : operand;
      break;
    case GuestAtomicOperation::kUnsignedMin:
      updated = updated < operand ? updated : operand;
      break;
    case GuestAtomicOperation::kSwap:
      updated = operand;
      break;
  }
  return updated & mask;
}

template <typename T>
void AtomicRmwTyped(T* ptr, uint64_t operand, unsigned bits,
                    GuestAtomicOperation operation, uint64_t* previous) {
  T expected = __atomic_load_n(ptr, __ATOMIC_RELAXED);
  for (;;) {
    const uint64_t old = static_cast<uint64_t>(expected);
    const T desired =
        static_cast<T>(ComputeRmwValue(old, operand, bits, operation));
    if (__atomic_compare_exchange_n(ptr, &expected, desired, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
      *previous = old & AtomicWidthMask(bits);
      return;
    }
  }
}

template <typename T>
bool CompareExchangeTyped(T* ptr, uint64_t expected, uint64_t desired,
                          uint64_t* previous, bool* swapped) {
  T expected_typed = static_cast<T>(expected);
  const bool ok = __atomic_compare_exchange_n(
      ptr, &expected_typed, static_cast<T>(desired), false, __ATOMIC_ACQ_REL,
      __ATOMIC_ACQUIRE);
  *previous = static_cast<uint64_t>(expected_typed);
  *swapped = ok;
  return true;
}

}  // namespace

bool GuestAddressSpace::AtomicReadModifyWrite(
    uintptr_t address, size_t size, uint64_t operand,
    GuestAtomicOperation operation, uint64_t* previous) {
  if (previous == nullptr ||
      (size != 1 && size != 2 && size != 4 && size != 8)) {
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!IsReadableLocked(address, size) || !IsWritableLocked(address, size)) {
    return false;
  }
  // 原子性必须对 JIT 直接生成的普通 load/store 同样成立：这里用宿主硬件原子
  // 指令（LDXR/STXR、CAS 循环、LSE）完成读改写，而不再在 VM 锁内做
  // memcpy 读 + memcpy 写（与无锁的 JIT 访存之间存在撕裂/丢更新窗口）。
  const unsigned bits = static_cast<unsigned>(size * 8);
  uint64_t old = 0;
  switch (size) {
    case 1:
      AtomicRmwTyped(reinterpret_cast<uint8_t*>(address), operand, bits,
                     operation, &old);
      break;
    case 2:
      AtomicRmwTyped(reinterpret_cast<uint16_t*>(address), operand, bits,
                     operation, &old);
      break;
    case 4:
      AtomicRmwTyped(reinterpret_cast<uint32_t*>(address), operand, bits,
                     operation, &old);
      break;
    default:
      AtomicRmwTyped(reinterpret_cast<uint64_t*>(address), operand, bits,
                     operation, &old);
      break;
  }
  NoteMemoryWrite();
  const GuestRange* range = FindRangeLocked(address);
  if (range != nullptr && (range->protection & PROT_EXEC) != 0) {
    TouchCodeLocked(address, size);
  }
  *previous = old;
  return true;
}

bool GuestAddressSpace::CompareExchange(uintptr_t address, size_t size,
                                        uint64_t expected, uint64_t desired,
                                        uint64_t* previous) {
  if (previous == nullptr ||
      (size != 1 && size != 2 && size != 4 && size != 8)) {
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!IsReadableLocked(address, size) || !IsWritableLocked(address, size)) {
    return false;
  }
  const unsigned bits = static_cast<unsigned>(size * 8);
  const uint64_t mask = AtomicWidthMask(bits);
  expected &= mask;
  desired &= mask;
  uint64_t old = 0;
  bool swapped = false;
  switch (size) {
    case 1:
      CompareExchangeTyped(reinterpret_cast<uint8_t*>(address), expected,
                           desired, &old, &swapped);
      break;
    case 2:
      CompareExchangeTyped(reinterpret_cast<uint16_t*>(address), expected,
                           desired, &old, &swapped);
      break;
    case 4:
      CompareExchangeTyped(reinterpret_cast<uint32_t*>(address), expected,
                           desired, &old, &swapped);
      break;
    default:
      CompareExchangeTyped(reinterpret_cast<uint64_t*>(address), expected,
                           desired, &old, &swapped);
      break;
  }
  *previous = old & mask;
  if (swapped && old != desired) {
    NoteMemoryWrite();
    const GuestRange* range = FindRangeLocked(address);
    if (range != nullptr && (range->protection & PROT_EXEC) != 0) {
      TouchCodeLocked(address, size);
    }
  }
  return true;
}

bool GuestAddressSpace::LoadPairAtomic(uintptr_t address, size_t size,
                                       uint64_t* first, uint64_t* second) {
  if (first == nullptr || second == nullptr || (size != 4 && size != 8)) {
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!IsReadableLocked(address, size * 2)) return false;
  uint64_t a = 0, b = 0;
  std::memcpy(&a, reinterpret_cast<const void*>(address), size);
  std::memcpy(&b, reinterpret_cast<const void*>(address + size), size);
  *first = a;
  *second = b;
  return true;
}

bool GuestAddressSpace::CompareExchangePair(
    uintptr_t address, size_t size, uint64_t expected_a, uint64_t expected_b,
    uint64_t desired_a, uint64_t desired_b, uint64_t* previous_a,
    uint64_t* previous_b) {
  if (previous_a == nullptr || previous_b == nullptr ||
      (size != 4 && size != 8)) {
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!IsReadableLocked(address, size * 2) ||
      !IsWritableLocked(address, size * 2)) {
    return false;
  }
  const unsigned bits = static_cast<unsigned>(size * 8);
  const uint64_t mask = AtomicWidthMask(bits);
  expected_a &= mask;
  expected_b &= mask;
  desired_a &= mask;
  desired_b &= mask;
  bool swapped = false;
  uint64_t old_a = 0, old_b = 0;
  if (size == 4) {
    uint64_t expected = (expected_b << 32) | expected_a;
    const uint64_t desired = (desired_b << 32) | desired_a;
    const bool ok = __atomic_compare_exchange_n(
        reinterpret_cast<uint64_t*>(address), &expected, desired, false,
        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    old_a = expected & 0xFFFFFFFFull;
    old_b = expected >> 32;
    swapped = ok;
  } else {
    unsigned __int128 expected =
        (static_cast<unsigned __int128>(expected_b) << 64) | expected_a;
    const unsigned __int128 desired =
        (static_cast<unsigned __int128>(desired_b) << 64) | desired_a;
    const bool ok = __atomic_compare_exchange_n(
        reinterpret_cast<unsigned __int128*>(address), &expected, desired,
        false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    old_a = static_cast<uint64_t>(expected);
    old_b = static_cast<uint64_t>(expected >> 64);
    swapped = ok;
  }
  *previous_a = old_a & mask;
  *previous_b = old_b & mask;
  if (swapped && (old_a != desired_a || old_b != desired_b)) {
    NoteMemoryWrite();
    const GuestRange* range = FindRangeLocked(address);
    if (range != nullptr && (range->protection & PROT_EXEC) != 0) {
      TouchCodeLocked(address, size * 2);
    }
  }
  return true;
}

}  // namespace nestvm::nativevm
