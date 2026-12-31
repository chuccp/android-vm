// Guest Heap：非移动 arena + 空闲链复用 + mark-sweep（docs 02 章）
// + 分配失败 GC 重试链（docs 12 章 22.10 AllocateInternalWithGc）
// + 批次 1：元数据并发保护与 GC locked accessor
//   （docs/multi-carrier-coroutine-implementation.md §8.1）
//
// 锁口径（§8.1）：
//   Alloc / Free / Sweep / Pin / Unpin        -> mu_ 独占锁
//   IsHeapStart / ClassifyPtr / ObjectIdentity -> mu_ 共享锁
//   GC owner                                   -> GcExclusiveLock（独占）+ *Locked 接口
//   分配路径触发 GC 前必须已释放 mu_（GC 自行取独占锁，避免自锁）
#include "memory/heap.h"

#include <sys/mman.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/prctl.h>
#ifndef PR_SET_VMA
#define PR_SET_VMA 0x53564d41
#endif
#ifndef PR_SET_VMA_ANON_NAME
#define PR_SET_VMA_ANON_NAME 0
#endif
#endif

#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace nestvm::mem {

namespace {
constexpr size_t kAlign = 16;
size_t AlignUp(size_t n) { return (n + kAlign - 1) & ~(kAlign - 1); }
std::atomic<uint32_t> g_next_object_identity{1};
// 堆实例代号：进程内单调递增、永不复用（陈旧缓存归属校验用）。
std::atomic<uint64_t> g_next_heap_id{1};

uint32_t NextObjectIdentity() {
  uint32_t identity;
  do {
    identity = g_next_object_identity.fetch_add(1, std::memory_order_relaxed);
  } while (identity == 0u || identity == 0xFFFFFFFFu);
  return identity;
}

// 堆不变量诊断（低量：仅新建 region / 坏块时打点）。设备 logcat 标签 NestVmHeap；
// 宿主测试无 android/log.h → printf。
void HeapLog(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
#if defined(__ANDROID__)
  __android_log_vprint(ANDROID_LOG_INFO, "NestVmHeap", fmt, ap);
#else
  std::vfprintf(stderr, fmt, ap);
  std::fputc('\n', stderr);
#endif
  va_end(ap);
}

// 挂起 GuestTask 栈区枚举接缝（gc.cc 消费；core/builtins.cc 装接协程侧）。
// VM 级注册表（§7.3）：不再是 thread_local —— GC owner 必须枚举全部 Carrier/
// Scheduler 安装的栈区提供者；只看本线程那一份会漏扫其他 M 上挂起的 fiber 栈。
std::mutex g_stack_provider_mu;
std::vector<std::pair<StackRangeVisitorFn, void*>> g_stack_providers;

// GC 独占锁的本线程持有者（§8.1 自锁识别）。按线程作用域记录：GC 持锁期间
// 其他线程调用公共 Heap API 属正常排队（阻塞在 mu_ 上），只有「本线程持锁后
// 再进公共 API」才是自锁——DEBUG 断言与 Alloc 快速失败都按此判定。
thread_local const Heap* g_gc_lock_owner = nullptr;
}  // namespace

namespace {
// 宿主直址范围登记表：见 heap.h 注释。按 begin 排序，查询 O(log n)。
struct HostAccessibleRange {
  size_t size = 0;
  bool writable = true;
};
std::mutex g_host_accessible_mutex;
std::map<uintptr_t, HostAccessibleRange> g_host_accessible_ranges;
}  // namespace

void RegisterHostAccessibleRange(uintptr_t begin, size_t size, bool writable) {
  if (begin == 0 || size == 0 || begin > std::numeric_limits<uintptr_t>::max() - size) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_host_accessible_mutex);
  g_host_accessible_ranges[begin] = HostAccessibleRange{size, writable};
}

void UnregisterHostAccessibleRange(uintptr_t begin) {
  if (begin == 0) return;
  std::lock_guard<std::mutex> lock(g_host_accessible_mutex);
  g_host_accessible_ranges.erase(begin);
}

size_t HostAccessibleSpanFrom(uintptr_t address, size_t max_size,
                              bool require_writable) {
  if (address == 0 || max_size == 0) return 0;
  std::lock_guard<std::mutex> lock(g_host_accessible_mutex);
  auto it = g_host_accessible_ranges.upper_bound(address);
  if (it == g_host_accessible_ranges.begin()) return 0;
  --it;
  const uintptr_t begin = it->first;
  const uintptr_t end = begin + it->second.size;
  if (address < begin || address >= end) return 0;
  if (require_writable && !it->second.writable) return 0;
  const size_t avail = static_cast<size_t>(end - address);
  return std::min(max_size, avail);
}

bool HostAccessibleRangeCovers(uintptr_t address, size_t size,
                               bool require_writable) {
  if (address == 0 || size == 0) return false;
  return HostAccessibleSpanFrom(address, size, require_writable) >= size;
}

void SetGlobalStackProvider(StackRangeVisitorFn fn, void* ctx) {
  std::lock_guard<std::mutex> lk(g_stack_provider_mu);
  g_stack_providers.clear();
  if (fn != nullptr) g_stack_providers.emplace_back(fn, ctx);
}

void AddGlobalStackProvider(StackRangeVisitorFn fn, void* ctx) {
  if (fn == nullptr) return;
  std::lock_guard<std::mutex> lk(g_stack_provider_mu);
  for (const auto& e : g_stack_providers) {
    if (e.first == fn && e.second == ctx) return;  // 幂等
  }
  g_stack_providers.emplace_back(fn, ctx);
}

void RemoveGlobalStackProvider(StackRangeVisitorFn fn, void* ctx) {
  std::lock_guard<std::mutex> lk(g_stack_provider_mu);
  g_stack_providers.erase(
      std::remove_if(g_stack_providers.begin(), g_stack_providers.end(),
                     [&](const std::pair<StackRangeVisitorFn, void*>& e) {
                       return e.first == fn && e.second == ctx;
                     }),
      g_stack_providers.end());
}

void VisitGlobalStackRanges(StackRangeAddFn add, void* arg) {
  // 快照后锁外回调：提供者回调里再注册/注销不得自锁。
  std::vector<std::pair<StackRangeVisitorFn, void*>> snapshot;
  {
    std::lock_guard<std::mutex> lk(g_stack_provider_mu);
    snapshot = g_stack_providers;
  }
  for (const auto& e : snapshot) e.first(e.second, add, arg);
}

void Heap::IndexRegionLocked(Region* region, uint8_t* base, size_t size) {
  const uintptr_t begin = reinterpret_cast<uintptr_t>(base);
  const uintptr_t end = begin + size;
  const uintptr_t first = begin >> 20;
  const uintptr_t last = (end - 1) >> 20;
  for (uintptr_t page = first; page <= last; ++page) {
    region_buckets_[page & (kRegionBucketCount - 1)].store(region, std::memory_order_release);
  }
}


// 诊断：给匿名映射打内核 VMA 名（内核 5.17+ PR_SET_VMA_ANON_NAME），smaps 里会显示
// 为 [anon:名字]。否则 guest 预留/堆区在 smaps 里全是无名 [anon]，283MB 那一档无法
// 归因。失败无副作用。debug.nestvm.vmaname=1 开启。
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
  ::prctl(PR_SET_VMA, PR_SET_VMA_ANON_NAME,
          reinterpret_cast<unsigned long>(base), static_cast<unsigned long>(size),
          reinterpret_cast<unsigned long>(name));
#else
  (void)base;
  (void)size;
  (void)name;
#endif
}

// Region 元数据数组（starts/meta/mark_bits）走匿名 mmap 懒分配：原来
// new[]() 的零初始化会把整段数组立即写实（256MB 堆 => meta 32MB + starts
// 2MB + mark_bits 2MB 全部常驻），而实际只有已用区间的元数据页会被访问。
// mmap 零页按触碰才分配，未触及区间不占 PSS。释放走 munmap(等长)。
void* AllocZeroMeta(size_t bytes) {
  if (bytes == 0) bytes = 4096;
  void* p = ::mmap(nullptr, bytes, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  return p == MAP_FAILED ? nullptr : p;
}
void FreeZeroMeta(void* p, size_t bytes) {
  if (p == nullptr) return;
  if (bytes == 0) bytes = 4096;
  ::munmap(p, bytes);
}

bool Heap::CreateRegionLocked(size_t size, size_t initial_used, uint8_t** base_out) {
  if (base_out == nullptr) return false;
  *base_out = nullptr;
  if (region_count_ >= kMaxRegions) {
    HeapLog("region limit reached (%zu); refusing %zu bytes", kMaxRegions, size);
    return false;
  }
  uint8_t* base = static_cast<uint8_t*>(
      ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  if (base == MAP_FAILED) return false;
  RegisterHostAccessibleRange(reinterpret_cast<uintptr_t>(base), size);
#if defined(MADV_NOHUGEPAGE)
  // 堆区显式禁用透明大页。设备 THP=madvise + defrag=madvise：MADV_HUGEPAGE
  // 区里任一字节的缺页都会直接分配 2MB 大页，GC 收尾 madvise(DONTNEED) 裁掉的
  // 空闲区间随后只要被重新触碰，就整块 2MB 回来——裁剪等于白做，堆常驻因此长期
  // 是 live 的 2-3 倍。改回 4KB 页后裁剪才真正生效；代价是启动期缺页次数增加
  // （96MB 堆约 2.4 万次 4KB 缺页，量级几十毫秒）。
  if (size >= 2 * 1024 * 1024) {
    ::madvise(base, size, MADV_NOHUGEPAGE);
  }
#endif
  NameAnonVma(base, size, "guest-heap");
  const size_t slots = (size / kAlign + 63) / 64;
  const size_t starts_bytes = slots * sizeof(uint64_t);
  const size_t meta_bytes = (size / kAlign) * sizeof(uint8_t);
  const size_t marks_bytes = slots * sizeof(uint64_t);
  auto* starts = static_cast<std::atomic<uint64_t>*>(AllocZeroMeta(starts_bytes));
  auto* meta = static_cast<uint8_t*>(AllocZeroMeta(meta_bytes));
  auto* mark_bits = static_cast<uint64_t*>(AllocZeroMeta(marks_bytes));
  if (starts == nullptr || meta == nullptr || mark_bits == nullptr) {
    FreeZeroMeta(starts, starts_bytes);
    FreeZeroMeta(meta, meta_bytes);
    FreeZeroMeta(mark_bits, marks_bytes);
    UnregisterHostAccessibleRange(reinterpret_cast<uintptr_t>(base));
    ::munmap(base, size);
    return false;
  }
  // 直址元数据数组：每个 16B 槽位 1 字节（8MB 区 = 0.5MB），随 region 生命周期。
  Region& r = regions_[region_count_];
  r.base = base;
  r.size = size;
  r.used.store(initial_used, std::memory_order_relaxed);
  r.starts = starts;
  r.meta = meta;
  r.mark_bits = mark_bits;
  IndexRegionLocked(&r, base, size);
  const uintptr_t new_lo = reinterpret_cast<uintptr_t>(base);
  const uintptr_t new_hi = new_lo + size;
  if (new_lo < region_span_lo_) region_span_lo_ = new_lo;
  if (new_hi > region_span_hi_) region_span_hi_ = new_hi;
  ++region_count_;
  *base_out = base;
  return true;
}

void Heap::MarkStartLocked(void* p) {
  if (p == nullptr) return;
  const uintptr_t a = reinterpret_cast<uintptr_t>(p);
  for (size_t i = 0; i < region_count_; ++i) {
    Region& r = regions_[i];
    if (r.starts == nullptr) continue;
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (a < base || a >= base + r.size) continue;
    const size_t idx = (a - base) / kAlign;
    r.starts[idx >> 6].fetch_or(1ull << (idx & 63), std::memory_order_relaxed);
    return;
  }
}

void Heap::ClearStartLocked(void* p) {
  if (p == nullptr) return;
  const uintptr_t a = reinterpret_cast<uintptr_t>(p);
  for (size_t i = 0; i < region_count_; ++i) {
    Region& r = regions_[i];
    if (r.starts == nullptr) continue;
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (a < base || a >= base + r.size) continue;
    const size_t idx = (a - base) / kAlign;
    r.starts[idx >> 6].fetch_and(~(1ull << (idx & 63)),
                                  std::memory_order_relaxed);
    return;
  }
}


const Heap::Region* Heap::RegionContainingLocked(uintptr_t a) const {
  // 快路径：1MB 地址桶直指 Region（IsHeapStartLockedFast 同款索引）。
  const Region* bucketed =
      region_buckets_[(a >> 20) & (kRegionBucketCount - 1)].load(
          std::memory_order_acquire);
  if (bucketed == nullptr) {
    // IndexRegionLocked 会为其覆盖的每个 1MB 页写入非空指针且从不写回 null；
    // 桶为空说明该 1MB 页从未映射任何堆区，无需再线性扫描 regions_。
    return nullptr;
  }
  {
    const uintptr_t base = reinterpret_cast<uintptr_t>(bucketed->base);
    if (a >= base && a - base < bucketed->size) return bucketed;
  }
  const size_t count = published_region_count_.load(std::memory_order_acquire);
  for (size_t i = count; i > 0;) {
    const Region& r = regions_[--i];
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (a < base || a - base >= r.size) continue;
    return &r;
  }
  return nullptr;
}

Heap::Region* Heap::FindRegionLocked(const void* p, size_t* slot_out) {
  return const_cast<Heap::Region*>(
      static_cast<const Heap*>(this)->FindRegionLocked(p, slot_out));
}

const Heap::Region* Heap::FindRegionLocked(const void* p, size_t* slot_out) const {
  const uintptr_t a = reinterpret_cast<uintptr_t>(p);
  if ((a & (kAlign - 1)) != 0) return nullptr;
  const Region* r = RegionContainingLocked(a);
  if (r != nullptr && slot_out != nullptr) {
    *slot_out = (a - reinterpret_cast<uintptr_t>(r->base)) / kAlign;
  }
  return r;
}

size_t Heap::SlotSizeLocked(const Region& r, size_t slot) const {
  const uint8_t code = r.meta[slot];
  if (code == 0) return 0;
  if (code != kMetaLarge) return static_cast<size_t>(code) * kAlign;
  const void* p = r.base + slot * kAlign;
  auto it = large_allocs_.find(p);
  return it != large_allocs_.end() ? it->second : 0;
}

void Heap::InsertAllocationInRegionLocked(Region* r, size_t slot, void* p, size_t size) {
  if (__builtin_expect(r == nullptr || r->meta == nullptr, 0)) return;
  const size_t code = size / kAlign;
  if (__builtin_expect(code < kMetaLarge, 1)) {
    r->meta[slot] = static_cast<uint8_t>(code);
  } else {
    r->meta[slot] = kMetaLarge;
    large_allocs_[p] = size;
  }
  alloc_count_++;
}

void Heap::InsertAllocationLocked(void* p, size_t size) {
  size_t slot = 0;
  Region* r = FindRegionLocked(p, &slot);
  InsertAllocationInRegionLocked(r, slot, p, size);
}

size_t Heap::AllocationSizeLocked(const void* p) const {
  size_t slot = 0;
  const Region* r = FindRegionLocked(p, &slot);
  if (r == nullptr || r->meta == nullptr) return 0;
  return SlotSizeLocked(*r, slot);
}

Heap::Heap(size_t capacity)
    : id_(g_next_heap_id.fetch_add(1, std::memory_order_relaxed)), capacity_(capacity) {
  for (size_t i = 0; i < kRegionBucketCount; ++i) {
    region_buckets_[i].store(nullptr, std::memory_order_relaxed);
  }
  constexpr size_t kInitialRegionSize = 8 * 1024 * 1024;
  uint8_t* base = nullptr;
  if (CreateRegionLocked(kInitialRegionSize, 0, &base)) {
    published_region_count_.store(region_count_, std::memory_order_release);
    HeapLog("new region %p..%p (initial)", base, base + kInitialRegionSize);
  }
}

void Heap::SetCapacity(size_t capacity) {
  if (capacity > capacity_) capacity_ = capacity;
}

Heap::~Heap() {
  for (auto& entry : external_resources_) {
    if (entry.second.release != nullptr && entry.second.resource != nullptr) {
      entry.second.release(entry.second.resource);
    }
  }
  external_resources_.clear();
  for (size_t i = 0; i < region_count_; ++i) {
    Region& r = regions_[i];
    const size_t slots = (r.size / kAlign + 63) / 64;
    FreeZeroMeta(r.starts, slots * sizeof(uint64_t));
    FreeZeroMeta(r.meta, (r.size / kAlign) * sizeof(uint8_t));
    FreeZeroMeta(r.mark_bits, slots * sizeof(uint64_t));
    if (r.base != nullptr) {
      UnregisterHostAccessibleRange(reinterpret_cast<uintptr_t>(r.base));
      ::munmap(r.base, r.size);
    }
  }
}

// ---- GC 独占锁 ----

Heap::GcExclusiveLock::GcExclusiveLock(Heap& heap) : heap_(&heap) {
  heap_->mu_.Lock();
  prev_owner_ = g_gc_lock_owner;
  g_gc_lock_owner = &heap;
}

Heap::GcExclusiveLock::~GcExclusiveLock() {
  g_gc_lock_owner = prev_owner_;
  heap_->mu_.Unlock();
}

void Heap::AssertNoGcLock(const char* api) const {
#if defined(NESTVM_HEAP_SELF_LOCK_CHECK)
  if (g_gc_lock_owner == this) {
    std::fprintf(stderr,
                 "heap self-lock: public API %s called on the thread that "
                 "already holds the GC exclusive heap lock\n",
                 api);
    std::abort();
  }
#else
  (void)api;
#endif
}

// ---- 锁内实现（调用方持锁）----

bool Heap::InAnyRegionLocked(const void* p, size_t size) const {
  const uintptr_t a = reinterpret_cast<uintptr_t>(p);
  for (size_t i = 0; i < region_count_; ++i) {
    const Region& r = regions_[i];
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (a >= base && a + size <= base + r.size) return true;
  }
  return false;
}

namespace {
// 调用方持堆独占锁：同一位图字的写者互斥，读侧为 relaxed 原子读，
// 用普通 load/store 即可避免每次分配一条原子 RMW 指令。
inline void SetStartBitLocked(std::atomic<uint64_t>* starts, size_t idx) {
  uint64_t* word = reinterpret_cast<uint64_t*>(&starts[idx >> 6]);
  const uint64_t next = __atomic_load_n(word, __ATOMIC_RELAXED) |
                        (1ull << (idx & 63));
  __atomic_store_n(word, next, __ATOMIC_RELAXED);
}
}  // namespace

namespace {
// 大块空闲链复用：清零移出全局堆锁（>= 4KB，一页起 memset 有意义）。
constexpr size_t kDeferredZeroMinBytes = 4096;
constexpr uint32_t kFreeTokenSlotBits = 25;
constexpr uint32_t kFreeTokenSlotMask = (1u << kFreeTokenSlotBits) - 1u;
inline uint32_t MakeFreeToken(size_t region_index, size_t slot) {
  return (static_cast<uint32_t>(region_index) << kFreeTokenSlotBits) |
         (static_cast<uint32_t>(slot) & kFreeTokenSlotMask);
}
inline size_t FreeTokenRegion(uint32_t token) {
  return static_cast<size_t>(token >> kFreeTokenSlotBits);
}
inline size_t FreeTokenSlot(uint32_t token) {
  return static_cast<size_t>(token & kFreeTokenSlotMask);
}
}  // namespace

uint32_t Heap::AllocFreeNodeLocked(uint32_t token, uint32_t next,
                                   uint32_t bytes) {
  uint32_t index;
  if (free_node_free_head_ != 0xFFFFFFFFu) {
    index = free_node_free_head_;
    free_node_free_head_ = free_nodes_[index].next;
    free_nodes_[index].token = token;
    free_nodes_[index].next = next;
    free_nodes_[index].bytes = bytes;
  } else {
    index = static_cast<uint32_t>(free_nodes_.size());
    free_nodes_.push_back(FreeNode{token, next, bytes});
  }
  return index;
}

void Heap::ReleaseFreeNodeLocked(uint32_t index) {
  free_nodes_[index].next = free_node_free_head_;
  free_node_free_head_ = index;
}

void Heap::PushFreeBlockLocked(uint32_t token, size_t bytes) {
  if (bytes == 0 || (bytes % kAlign) != 0) return;
  if (bytes <= kSmallFreeMaxBytes) {
    const size_t bin = bytes / kAlign;
    const uint32_t old_head = small_free_heads_[bin];
    const uint32_t index = AllocFreeNodeLocked(
        token, old_head, static_cast<uint32_t>(bytes));
    small_free_heads_[bin] = index + 1;
    small_free_mask_[bin >> 6] |= (uint64_t{1} << (bin & 63));
  } else {
    size_t bin = (bytes - kSmallFreeMaxBytes) / kLargeFreeStepBytes;
    if (bin >= kLargeFreeBins) bin = kLargeFreeBins - 1;
    const uint32_t old_head = large_free_heads_[bin];
    const uint32_t index = AllocFreeNodeLocked(
        token, old_head, static_cast<uint32_t>(bytes));
    large_free_heads_[bin] = index + 1;
    large_free_mask_[bin >> 6] |= (uint64_t{1} << (bin & 63));
  }
  free_block_total_++;
}

bool Heap::PopSmallFreeBlockLocked(size_t bin, uint32_t* token) {
  if (bin == 0 || bin >= kSmallFreeBins) return false;
  const uint32_t head = small_free_heads_[bin];
  if (head == 0) return false;
  const uint32_t index = head - 1;
  const FreeNode node = free_nodes_[index];
  if (node.next == 0) {
    small_free_heads_[bin] = 0;
    small_free_mask_[bin >> 6] &= ~(uint64_t{1} << (bin & 63));
  } else {
    small_free_heads_[bin] = node.next;
  }
  ReleaseFreeNodeLocked(index);
  free_block_total_--;
  *token = node.token;
  return true;
}

bool Heap::PopLargeFreeBlockLocked(size_t min_bytes, size_t* block_bytes,
                                   uint32_t* token) {
  size_t min_bin = 0;
  if (min_bytes > kSmallFreeMaxBytes) {
    // 块桶 [low, low+4KB) 必须整桶满足 >= min_bytes：向上取整到下一桶，
    // 最多多要求 <4KB，换取 O(1) 无扫描无分配查找。
    min_bin = (min_bytes - kSmallFreeMaxBytes + kLargeFreeStepBytes - 1) /
              kLargeFreeStepBytes;
  }
  if (min_bin >= kLargeFreeBins) return false;
  size_t bin = kLargeFreeBins;
  for (size_t w = min_bin >> 6; w < kLargeFreeMaskWords; ++w) {
    uint64_t mask = large_free_mask_[w];
    if (w == (min_bin >> 6)) mask &= (~uint64_t{0} << (min_bin & 63));
    if (mask == 0) continue;
    bin = (w << 6) + static_cast<size_t>(__builtin_ctzll(mask));
    break;
  }
  if (bin >= kLargeFreeBins) return false;
  const uint32_t head = large_free_heads_[bin];
  if (head == 0) return false;
  const uint32_t index = head - 1;
  const FreeNode node = free_nodes_[index];
  if (node.next == 0) {
    large_free_heads_[bin] = 0;
    large_free_mask_[bin >> 6] &= ~(uint64_t{1} << (bin & 63));
  } else {
    large_free_heads_[bin] = node.next;
  }
  ReleaseFreeNodeLocked(index);
  free_block_total_--;
  *block_bytes = node.bytes;
  *token = node.token;
  return true;
}

void Heap::ClearFreeListsLocked() {
  small_free_heads_.fill(0);
  small_free_mask_.fill(0);
  large_free_heads_.fill(0);
  large_free_mask_.fill(0);
  free_nodes_.clear();
  free_node_free_head_ = 0xFFFFFFFFu;
  free_block_total_ = 0;
}

void* Heap::AllocRawLocked(size_t size, bool* deferred_zero) {
  // 1. 空闲链复用（best-fit，允许切分）：按空闲块大小升序找第一个 >= size 的块；
  // 切出所需的 size 后剩余部分重新入链。旧实现只按精确 size 匹配，对象尺寸一旦
  // 离散化就永远无法复用别的尺寸块，区域只增不减，最终撞上 kMaxRegions 上限，
  // 即使堆内仍有大量空闲空间也表现为 OOM（网易云匿名主界面类定义失败即此因）。
  while (free_block_total_ != 0) {
    size_t block_size = 0;
    uint32_t token = 0;
    bool found = false;
    if (size <= kSmallFreeMaxBytes) {
      const size_t min_bin = size / kAlign;
      for (size_t w = min_bin >> 6; w < kSmallFreeMaskWords; ++w) {
        uint64_t mask = small_free_mask_[w];
        if (w == (min_bin >> 6)) {
          mask &= (~uint64_t{0} << (min_bin & 63));
        }
        if (mask == 0) continue;
        const size_t bin = (w << 6) + static_cast<size_t>(__builtin_ctzll(mask));
        if (bin < kSmallFreeBins &&
            PopSmallFreeBlockLocked(bin, &token)) {
          block_size = bin * kAlign;
          found = true;
          break;
        }
      }
    }
    if (!found) {
      found = PopLargeFreeBlockLocked(size, &block_size, &token);
    }
    if (!found) break;
    // token 直接给出 region 下标与槽位号，无需再做地址范围/桶查找；坏 token
    // （堆元数据被踩）仍做边界校验后丢弃，避免把野指针交给对象构造器。
    const size_t ri = FreeTokenRegion(token);
    const size_t slot = FreeTokenSlot(token);
    Region* owner = ri < region_count_ ? &regions_[ri] : nullptr;
    void* p = nullptr;
    if (owner != nullptr && owner->base != nullptr && owner->starts != nullptr &&
        owner->meta != nullptr && slot < owner->size / kAlign &&
        slot * kAlign + block_size <= owner->size) {
      p = owner->base + slot * kAlign;
    }
    if (p == nullptr) {
      bad_free_blocks_++;
      HeapLog("BAD-FREE-BLOCK token=0x%x regions=%zu (dropped)",
              token, region_count_);
      continue;
    }
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    // 切掉尾部多余空间归还空闲链。所有分配尺寸已按 kAlign 对齐，剩余空间必为
    // kAlign 的整数倍；不足一块时直接整块交给本次分配（多余字节保持清零语义）。
    const size_t remainder = block_size - size;
    if (remainder >= kAlign) {
      const size_t rem_slot = slot + size / kAlign;
      if (rem_slot < owner->size / kAlign) {
        PushFreeBlockLocked(MakeFreeToken(ri, rem_slot), remainder);
      }
    }
    if (__builtin_expect(size >= kDeferredZeroMinBytes && deferred_zero != nullptr,
                         0)) {
      // 大块复用块：已从空闲链摘除，但先不登记元数据/used_（GC 在锁外清零期间
      // 看不到它，也不会把它当成存活对象）；清零与登记在 Heap::Alloc 锁外/后完成。
      deferred_blocks_.emplace_back(p, size);
      *deferred_zero = true;
      return p;
    }
    const uintptr_t base = reinterpret_cast<uintptr_t>(owner->base);
    const size_t idx = (a - base) / kAlign;
    InsertAllocationInRegionLocked(owner, idx, p, size);
    used_ += size;
    std::memset(p, 0, size);
    SetStartBitLocked(owner->starts, idx);
    return p;
  }
  // 2. arena bump（从上次成功的 region 开始尝试，避免每次从 0 扫满区）
  if (used_ + size > capacity_) return nullptr;
  if (region_count_ != 0) {
    const size_t start = bump_hint_ < region_count_ ? bump_hint_ : 0;
    for (size_t n = 0; n < region_count_; ++n) {
      const size_t i = (start + n) % region_count_;
      Region& r = regions_[i];
      const size_t cur = r.used.load(std::memory_order_relaxed);
      if (cur + size <= r.size) {
        void* p = r.base + cur;
        r.used.store(cur + size, std::memory_order_release);
        InsertAllocationInRegionLocked(&r, cur / kAlign, p, size);
        used_ += size;
        // bump 只推进从未被分配过的区域内存：MAP_ANONYMOUS 匿名页首次访问由内核
        // 按零页填充（与 mmap 语义一致），这里无需再 memset；原实现锁内 memset
        // 大数组会拉长全局堆锁临界区，令其余 guest 线程分配排队/唤醒。
        // 已知 region：直接置位图 bit，避免 MarkStartLocked 再扫一遍 region。
        const size_t idx = cur / kAlign;
        SetStartBitLocked(r.starts, idx);
        bump_hint_ = i;
        return p;
      }
    }
  }
  const size_t rs = size < 8 * 1024 * 1024 ? 8 * 1024 * 1024 : size;
  uint8_t* base = nullptr;
  if (!CreateRegionLocked(rs, size, &base)) return nullptr;
  used_ += size;
  void* p = base;
  // 新 region 是 mmap(MAP_ANONYMOUS) 的新鲜零页，无需 memset（同上）。
  Region& created = regions_[region_count_ - 1];
  InsertAllocationInRegionLocked(&created, 0, p, size);
  SetStartBitLocked(created.starts, 0);
  bump_hint_ = region_count_ - 1;
  published_region_count_.store(region_count_, std::memory_order_release);
  HeapLog("new region %p..%p used=%zu total=%zu", base, base + rs, size, used_);
  return p;
}

bool Heap::IsHeapStartLocked(const void* p) const {
  return IsHeapStartLockedFast(p);
}

uint32_t Heap::ObjectIdentityLocked(const void* p) const {
  if (!IsHeapStartLockedFast(p)) return 0;
  auto it = identities_.find(p);
  if (it != identities_.end()) return it->second;
  const uint32_t next = NextObjectIdentity();
  identities_.emplace(p, next);
  return next;
}

Heap::PtrShape Heap::ClassifyPtrLocked(const void* p, const void** owner,
                                       size_t* owner_off) const {
  if (owner != nullptr) *owner = nullptr;
  if (owner_off != nullptr) *owner_off = 0;
  if (p == nullptr) return PtrShape::kNull;
  const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
  const Region* r = RegionContainingLocked(addr);
  if (r == nullptr) return PtrShape::kOutside;
  const uintptr_t base = reinterpret_cast<uintptr_t>(r->base);
  const size_t used = r->used.load(std::memory_order_relaxed);
  if (r->meta == nullptr || addr - base >= used) return PtrShape::kOutside;
  const size_t slot = (addr - base) / kAlign;
  if ((addr & (kAlign - 1)) == 0 && r->meta[slot] != 0) {
    return PtrShape::kHeapStart;
  }
  // 存活对象内部？（在 starts 位图里向前找最近的对象起点，O(1) 字扫描）
  if (r->starts != nullptr && slot > 0) {
    size_t word_idx = slot >> 6;
    uint64_t word = r->starts[word_idx].load(std::memory_order_relaxed);
    const size_t bit_in_word = slot & 63;
    word &= (1ull << bit_in_word) - 1ull;
    for (;;) {
      if (word != 0) {
        const size_t bit = 63 - __builtin_clzll(word);
        const size_t prev = (word_idx << 6) + bit;
        const void* ob = r->base + prev * kAlign;
        const size_t sz = SlotSizeLocked(*r, prev);
        const uintptr_t ob_addr = reinterpret_cast<uintptr_t>(ob);
        if (sz != 0 && addr > ob_addr && addr < ob_addr + sz) {
          if (owner != nullptr) *owner = ob;
          if (owner_off != nullptr) *owner_off = addr - ob_addr;
          return PtrShape::kHeapInterior;
        }
        break;
      }
      if (word_idx == 0) break;
      word = r->starts[--word_idx].load(std::memory_order_relaxed);
    }
  }
  return PtrShape::kReclaimed;
}

void Heap::ForEachAllocatedLocked(void (*fn)(void* obj, void* arg), void* arg) const {
  const size_t count = published_region_count_.load(std::memory_order_acquire);
  for (size_t i = 0; i < count; ++i) {
    const Region& r = regions_[i];
    if (r.meta == nullptr) continue;
    const size_t nslots = r.used.load(std::memory_order_relaxed) / kAlign;
    for (size_t slot = 0; slot < nslots; ++slot) {
      if (r.meta[slot] != 0) fn(r.base + slot * kAlign, arg);
    }
  }
}

std::vector<void*> Heap::PinnedLocked() const { return pinned_; }

size_t Heap::bytes_allocated_locked() const { return used_; }

void Heap::NoteGcRunLocked(size_t freed_bytes, uint64_t elapsed_us) {
  gc_runs_++;
  gc_freed_bytes_ += freed_bytes;
  gc_time_us_ += elapsed_us;
  // 以本轮清扫后的 used_ 重算下一水位（GC 期间 used_ 只减不增）。
  gc_watermark_ = NextGcWatermarkLocked(used_);
  proactive_gc_pending_.store(false, std::memory_order_relaxed);
  // 清扫后把空闲页还给内核：region 只增不减、堆是一条只涨的高水位线，不回还会让
  // 宿主 RSS/PSS 长期停在历史峰值（实测清扫后 live 约 27MB 而 region 常驻约 200MB）。
  const size_t trimmed = TrimFreeMemoryLocked();
  if (trimmed != 0) {
    HeapLog("trim released=%zuKB used=%zuKB regions=%zu free_blocks=%zu",
            trimmed >> 10, used_ >> 10, region_count_, free_block_total_);
  }
}

size_t Heap::TrimFreeMemoryLocked() {
  const long sc_page = ::sysconf(_SC_PAGESIZE);
  const size_t page = sc_page > 0 ? static_cast<size_t>(sc_page) : 4096u;
  const uintptr_t page_mask = static_cast<uintptr_t>(page) - 1;
  size_t released = 0;
  size_t calls = 0;
  auto release = [&](uintptr_t begin, uintptr_t end) {
    const uintptr_t first = (begin + page_mask) & ~page_mask;
    const uintptr_t last = end & ~page_mask;
    if (last <= first || last - first < kTrimMinRunBytes) return;
    if (calls >= kTrimMaxRunsPerGc) return;
    ++calls;
    if (::madvise(reinterpret_cast<void*>(first),
                  static_cast<size_t>(last - first), MADV_DONTNEED) == 0) {
      released += static_cast<size_t>(last - first);
    }
  };
  for (size_t i = 0; i < region_count_; ++i) {
    const Region& r = regions_[i];
    if (r.base == nullptr || r.meta == nullptr || r.starts == nullptr) continue;
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    const size_t used = r.used.load(std::memory_order_relaxed);
    const size_t nslots = used / kAlign;
    const uint64_t* starts = reinterpret_cast<const uint64_t*>(r.starts);
    const size_t words = (nslots + 63) / 64;
    // 逐个存活对象跨步（用位图找下一个对象起点），对象之间的空档即连续空闲区间。
    size_t pos = 0;
    while (pos < nslots) {
      size_t word = pos >> 6;
      uint64_t bits = __atomic_load_n(starts + word, __ATOMIC_RELAXED) &
                      (~0ull << (pos & 63));
      size_t next = nslots;
      for (;;) {
        if (bits != 0) {
          next = (word << 6) + static_cast<size_t>(__builtin_ctzll(bits));
          break;
        }
        if (++word >= words) break;
        bits = __atomic_load_n(starts + word, __ATOMIC_RELAXED);
      }
      if (next > nslots) next = nslots;
      if (next > pos) release(base + pos * kAlign, base + next * kAlign);
      if (next >= nslots) break;
      const size_t size = SlotSizeLocked(r, next);
      const size_t slots = (size + kAlign - 1) / kAlign;
      pos = next + (slots == 0 ? 1 : slots);  // 尺寸异常兜底，避免原地打转
    }
    // region 尾段：used 之后的页从未被分配过（bump 只推进未分配内存），归还后再次
    // bump 到该区间时由内核按零页填充，与 mmap 语义一致。
    if (r.size > used) release(base + used, base + r.size);
  }
  trimmed_bytes_ += released;
  return released;
}

size_t Heap::trimmed_bytes() const {
  AssertNoGcLock("trimmed_bytes");
  runtime_lib::VmSharedLock lock(mu_);
  return trimmed_bytes_;
}

void Heap::RegisterExternalResource(void* owner, void* resource,
                                    ExternalReleaseFn release) {
  if (owner == nullptr || resource == nullptr || release == nullptr) return;
  AssertNoGcLock("RegisterExternalResource");
  void* old_resource = nullptr;
  ExternalReleaseFn old_release = nullptr;
  {
    runtime_lib::VmSharedMutexUniqueLock lock(mu_);
    auto it = external_resources_.find(owner);
    if (it != external_resources_.end()) {
      if (it->second.resource == resource) return;
      old_resource = it->second.resource;
      old_release = it->second.release;
    }
    external_resources_[owner] = ExternalResource{resource, release};
  }
  if (old_release != nullptr && old_resource != nullptr) old_release(old_resource);
}

void Heap::ReleaseExternalResource(void* owner) {
  if (owner == nullptr) return;
  AssertNoGcLock("ReleaseExternalResource");
  void* resource = nullptr;
  ExternalReleaseFn release = nullptr;
  {
    runtime_lib::VmSharedMutexUniqueLock lock(mu_);
    auto it = external_resources_.find(owner);
    if (it == external_resources_.end()) return;
    resource = it->second.resource;
    release = it->second.release;
    external_resources_.erase(it);
  }
  if (release != nullptr && resource != nullptr) release(resource);
}

void Heap::SweepExternalResourcesLocked() {
  for (auto it = external_resources_.begin(); it != external_resources_.end();) {
    const void* owner = it->first;
    bool live = false;
    if ((reinterpret_cast<uintptr_t>(owner) & 15u) == 0) {
      const uintptr_t addr = reinterpret_cast<uintptr_t>(owner);
      const Region* r = RegionContainingLocked(addr);
      if (r != nullptr && r->starts != nullptr && r->mark_bits != nullptr) {
        const size_t slot = (addr - reinterpret_cast<uintptr_t>(r->base)) / 16u;
        const uint64_t mask = 1ull << (slot & 63);
        const uint64_t start_word =
            reinterpret_cast<const std::atomic<uint64_t>*>(r->starts)[slot >> 6].load(
                std::memory_order_relaxed);
        live = (start_word & mask) != 0 && (r->mark_bits[slot >> 6] & mask) != 0;
      }
    }
    if (!live) {
      if (it->second.release != nullptr && it->second.resource != nullptr) {
        it->second.release(it->second.resource);
      }
      it = external_resources_.erase(it);
    } else {
      ++it;
    }
  }
}

void Heap::ClearMarkBitsLocked() {
  for (size_t i = 0; i < region_count_; ++i) {
    Region& r = regions_[i];
    if (r.mark_bits == nullptr) continue;
    // 标记位只会落在已用槽位（starts 位仅由分配在 [base, base+used) 内置位，
    // 且 used 单调不减），按 used 而非 r.size 全容量清位，省掉大 region 尾部空白。
    const size_t used_slots = r.used.load(std::memory_order_relaxed) / kAlign;
    const size_t slots = (used_slots + 63) / 64;
    if (slots == 0) continue;
    std::memset(r.mark_bits, 0, slots * sizeof(uint64_t));
  }
}

void Heap::SweepLocked() {
  // 身份表由独立锁保护（ObjectIdentity 不再持全堆 mu_）；扫描回收期间独占。
  runtime_lib::VmSharedMutexUniqueLock ident_lock(identity_mu_);
  // 顺序扫描每个 region 的对象起点位图（仅遍历已分配对象，不再扫全部 16B
  // 槽位），GC 标记位=保留（清标记），否则回收。清扫结束后按存活对象起点
  // 重建连续空闲区间：旧实现逐对象入空闲链，相邻死对象永不相邻合并，
  // 大对象无法复用碎片化空档，region 越 GC 越多；重建后每一段连续空档
  // 是单个空闲块，best-fit 能直接复用，TrimFreeMemoryLocked 也能整段归还。
  ClearFreeListsLocked();
  size_t next_count = 0;
  size_t used = 0;
  const size_t count = published_region_count_.load(std::memory_order_acquire);
  for (size_t ri = 0; ri < count; ++ri) {
    Region& r = regions_[ri];
    if (r.meta == nullptr || r.starts == nullptr) continue;
    const size_t nslots = r.used.load(std::memory_order_relaxed) / kAlign;
    const size_t words = (nslots + 63) / 64;
    uint8_t* meta = r.meta;
    uint64_t* starts = reinterpret_cast<uint64_t*>(r.starts);
    uint64_t* marks = r.mark_bits;
    const bool has_marks = marks != nullptr;
    const bool has_ident = !identities_.empty();
    for (size_t w = 0; w < words; ++w) {
      uint64_t bits = __atomic_load_n(starts + w, __ATOMIC_RELAXED);
      if (bits == 0) continue;
      uint64_t mark_word = has_marks ? marks[w] : 0;
      uint64_t new_bits = bits;
      while (bits != 0) {
        const unsigned bit = static_cast<unsigned>(__builtin_ctzll(bits));
        bits &= bits - 1;
        const size_t slot = (w << 6) + bit;
        if (slot >= nslots) {
          new_bits &= ~(1ull << bit);
          continue;
        }
        const uint8_t v = meta[slot];
        if (v == 0) {
          new_bits &= ~(1ull << bit);
          continue;
        }
        const uint64_t mark_mask = 1ull << bit;
        const bool live = has_marks && (mark_word & mark_mask) != 0;
        if (live) {
          mark_word &= ~mark_mask;
          next_count++;
          used += __builtin_expect(v == kMetaLarge, 0) ? SlotSizeLocked(r, slot)
                                                       : static_cast<size_t>(v) * kAlign;
        } else {
          void* p = r.base + slot * kAlign;
          if (__builtin_expect(v == kMetaLarge, 0)) large_allocs_.erase(p);
          if (__builtin_expect(has_ident, 0)) identities_.erase(p);
          meta[slot] = 0;
          new_bits &= ~mark_mask;
        }
      }
      if (has_marks) marks[w] = mark_word;
      if (new_bits != __atomic_load_n(starts + w, __ATOMIC_RELAXED)) {
        __atomic_store_n(starts + w, new_bits, __ATOMIC_RELAXED);
      }
    }
  }
  // 重建空闲链：每段连续空档一个块；跳过锁外清零中的 deferred 大块。
  std::vector<std::vector<std::pair<size_t, size_t>>> deferred_ranges(count);
  for (const auto& e : deferred_blocks_) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(e.first);
    for (size_t ri = 0; ri < count; ++ri) {
      Region& rr = regions_[ri];
      if (rr.base == nullptr) continue;
      const uintptr_t b = reinterpret_cast<uintptr_t>(rr.base);
      if (a < b || a >= b + rr.size) continue;
      deferred_ranges[ri].push_back(
          {(a - b) / kAlign, (e.second + kAlign - 1) / kAlign});
      break;
    }
  }
  for (size_t ri = 0; ri < count; ++ri) {
    Region& r = regions_[ri];
    if (r.meta == nullptr || r.starts == nullptr) continue;
    const size_t nslots = r.used.load(std::memory_order_relaxed) / kAlign;
    if (nslots == 0) continue;
    const size_t words = (nslots + 63) / 64;
    uint64_t* starts = reinterpret_cast<uint64_t*>(r.starts);
    const auto& defs = deferred_ranges[ri];
    size_t cursor = 0;
    auto add_free = [&](size_t from, size_t to) {
      if (to <= from) return;
      const size_t bytes = (to - from) * kAlign;
      if (bytes == 0 || ri >= kMaxRegions ||
          from >= (size_t{1} << kFreeTokenSlotBits)) return;
      PushFreeBlockLocked(MakeFreeToken(ri, from), bytes);
    };
    auto add_run = [&](size_t from, size_t to) {
      if (to <= from) return;
      if (defs.empty()) {
        add_free(from, to);
        return;
      }
      // 先减去 deferred 区间（锁外清零中的块不可入链），再逐段加入。
      std::vector<std::pair<size_t, size_t>> parts{{from, to}};
      for (const auto& d : defs) {
        const size_t d0 = d.first;
        const size_t d1 = d0 + d.second;
        std::vector<std::pair<size_t, size_t>> next;
        for (const auto& part : parts) {
          if (d1 <= part.first || d0 >= part.second) {
            next.push_back(part);
            continue;
          }
          if (d0 > part.first) next.push_back({part.first, std::min(d0, part.second)});
          if (d1 < part.second) next.push_back({std::max(d1, part.first), part.second});
        }
        parts.swap(next);
      }
      for (const auto& part : parts) add_free(part.first, part.second);
    };
    for (size_t w = 0; w < words; ++w) {
      uint64_t bits = __atomic_load_n(starts + w, __ATOMIC_RELAXED);
      while (bits != 0) {
        const unsigned bit = static_cast<unsigned>(__builtin_ctzll(bits));
        bits &= bits - 1;
        const size_t slot = (w << 6) + bit;
        if (slot >= nslots) continue;
        const uint8_t v = r.meta[slot];
        if (v == 0) continue;
        const size_t sz = __builtin_expect(v == kMetaLarge, 0)
                              ? SlotSizeLocked(r, slot)
                              : static_cast<size_t>(v) * kAlign;
        const size_t slots = sz == 0 ? 1 : (sz + kAlign - 1) / kAlign;
        if (slot > cursor) add_run(cursor, slot);
        if (slot + slots > cursor) cursor = slot + slots;
      }
    }
    if (cursor < nslots) add_run(cursor, nslots);
  }
  alloc_count_ = next_count;
  used_ = used;
}

// ---- 公共接口（自行取锁）----

void Heap::SetGcTrigger(GcTriggerFn fn, void* ctx) {
  AssertNoGcLock("SetGcTrigger");
  runtime_lib::VmSharedMutexUniqueLock lock(mu_);
  gc_trigger_ = fn;
  gc_ctx_ = ctx;
  // 首次装上触发器时按当前水位起算；之后每轮 GC 结束在 NoteGcRunLocked 里重算。
  if (fn != nullptr && gc_watermark_ == 0) {
    gc_watermark_ = NextGcWatermarkLocked(used_);
  }
  if (fn == nullptr) proactive_gc_pending_.store(false, std::memory_order_relaxed);
}

size_t Heap::NextGcWatermarkLocked(size_t used) const {
  size_t next = used + (used / 100) * kProactiveGcGrowthPercent;
  if (next < kMinProactiveGcBytes) next = kMinProactiveGcBytes;
  if (next > capacity_) next = capacity_;
  return next;
}

void Heap::Pin(void* obj) {
  if (obj == nullptr) return;
  AssertNoGcLock("Pin");
  runtime_lib::VmSharedMutexUniqueLock lock(mu_);
  for (void* p : pinned_) {
    if (p == obj) return;
  }
  pinned_.push_back(obj);
}

void Heap::Unpin(void* obj) {
  AssertNoGcLock("Unpin");
  runtime_lib::VmSharedMutexUniqueLock lock(mu_);
  pinned_.erase(std::remove(pinned_.begin(), pinned_.end(), obj), pinned_.end());
}

std::vector<void*> Heap::pinned() const {
  AssertNoGcLock("pinned");
  runtime_lib::VmSharedLock lock(mu_);
  return pinned_;
}

void Heap::NoteGcRun(size_t freed_bytes, uint64_t elapsed_us) {
  AssertNoGcLock("NoteGcRun");
  runtime_lib::VmSharedMutexUniqueLock lock(mu_);
  NoteGcRunLocked(freed_bytes, elapsed_us);
}

size_t Heap::gc_runs() const {
  AssertNoGcLock("gc_runs");
  runtime_lib::VmSharedLock lock(mu_);
  return gc_runs_;
}

size_t Heap::gc_freed_bytes() const {
  AssertNoGcLock("gc_freed_bytes");
  runtime_lib::VmSharedLock lock(mu_);
  return gc_freed_bytes_;
}

size_t Heap::gc_time_us() const {
  AssertNoGcLock("gc_time_us");
  runtime_lib::VmSharedLock lock(mu_);
  return gc_time_us_;
}

size_t Heap::alloc_recovered() const {
  AssertNoGcLock("alloc_recovered");
  runtime_lib::VmSharedLock lock(mu_);
  return alloc_recovered_;
}

namespace {
std::atomic<Heap::AllocObserverFn> g_alloc_observer{nullptr};
}
void Heap::SetAllocObserver(AllocObserverFn fn) {
  g_alloc_observer.store(fn, std::memory_order_release);
}

size_t Heap::bytes_allocated() const {
  AssertNoGcLock("bytes_allocated");
  runtime_lib::VmSharedLock lock(mu_);
  return used_;
}

size_t Heap::live_count() const {
  AssertNoGcLock("live_count");
  runtime_lib::VmSharedLock lock(mu_);
  return alloc_count_;
}

void* Heap::Alloc(size_t size, bool keep_pinned) {
  // 0 字节块给最小块：否则 bump 在 r.used==r.size 时满足
  // `r.used + 0 <= r.size`，返回 region 末地址（一过性越界指针），写对象头即
  // SEGV_ACCERR（AllocObject(object_size=0) 曾实证踩中）。
  size = AlignUp(size == 0 ? 1 : size);

  // 本线程已持 GC 独占锁时的嵌套分配直接失败（防自锁；§8.1 要求分配路径
  // 不得在持写锁状态下进入 GC，反向亦然——GC 期间不允许继续分配）。
  // 其他线程在 GC 期间分配则正常阻塞在 mu_ 上，GC 结束后继续。
#if defined(NESTVM_HEAP_SELF_LOCK_CHECK)
  if (g_gc_lock_owner == this) return nullptr;
#endif

  void* p = nullptr;
  GcTriggerFn trigger = nullptr;
  void* trigger_ctx = nullptr;
  bool proactive = false;
  bool proactive_urgent = false;
  bool deferred_zero = false;
  // 锁内收尾：记录 GC 触发器并在越过水位时抬水位、标记 proactive。
  // 普通越水位只挂 pending（会话空闲时 GC），避免在 UI 帧中途打断；
  // 堆接近容量（>=75%）才同步回收兜底。
  auto capture_trigger_locked = [&]() {
    trigger = gc_trigger_;
    trigger_ctx = gc_ctx_;
    if (p != nullptr && trigger != nullptr && gc_watermark_ != 0 &&
        g_gc_lock_owner != this) {
      const size_t hard_limit = capacity_ - capacity_ / 4;
      const size_t watermark = gc_watermark_;
      // 紧急档：越过水位后再涨 kProactiveGcUrgentSlackBytes 仍没有空闲窗口消费
      // pending，就在分配点同步 GC（堆只涨不回收时宿主 PSS 跟着堆上限走）。
      const size_t urgent_limit =
          std::min(hard_limit, watermark + kProactiveGcUrgentSlackBytes);
      if (used_ >= watermark || used_ >= hard_limit) {
        if (used_ >= urgent_limit || used_ >= hard_limit) {
          // 已越过紧急线仍没有空闲窗口消费 pending：在分配点同步 GC，
          // 防止启动/列表刷新期间 GC 一直排不上队让堆冲到容量上限附近。
          gc_watermark_ = NextGcWatermarkLocked(used_);
          proactive = true;
          proactive_urgent = true;
        } else {
          // 普通越线只挂 pending（会话空闲时 GC）。不能在这里抬水位：
          // 之前每次越线把水位 ×1.25，连续分配时水位永远跑在 used 前面，
          // 紧急线永远够不到，堆一路涨到 100MB+ 才被动回收。
          proactive_gc_pending_.store(true, std::memory_order_release);
        }
      }
    }
  };
  {
    runtime_lib::VmSharedMutexUniqueLock lock(mu_);
    p = AllocRawLocked(size, &deferred_zero);
    // AllocRawLocked 在返回前已校验空闲链块并保证 bump/new-region 落在 region
    // 内；这里不再重复 O(#regions) 扫区（每次分配热路径少一次全 region 遍历）。
    if (!deferred_zero) {
      if (p != nullptr && keep_pinned) pinned_.push_back(p);
      capture_trigger_locked();
    }
  }
  if (deferred_zero && p != nullptr) {
    // 大块复用：锁外清零（期间该块不在空闲链、未登记元数据、不计 used_，
    // GC 不会观察/回收它，其他线程也无法拿到它），完成后重新取锁提交登记。
    std::memset(p, 0, size);
    bool committed = false;
    {
      runtime_lib::VmSharedMutexUniqueLock lock(mu_);
      auto dit = std::find_if(deferred_blocks_.begin(), deferred_blocks_.end(),
                              [&](const auto& e) { return e.first == p; });
      if (dit != deferred_blocks_.end()) deferred_blocks_.erase(dit);
      size_t slot = 0;
      Region* r = FindRegionLocked(p, &slot);
      if (r != nullptr && r->meta != nullptr) {
        InsertAllocationInRegionLocked(r, slot, p, size);
        used_ += size;
        SetStartBitLocked(r->starts, slot);
        if (keep_pinned) pinned_.push_back(p);
        committed = true;
        capture_trigger_locked();
      }
    }
    if (!committed) p = nullptr;
  }
  if (p != nullptr) {
    if (proactive && proactive_urgent) {
      // 刚分配出的块还没交给调用方，本轮清扫看不到它——先钉住再触发。
      // keep_pinned 时堆锁内已登记钉住，本轮 GC 已可见，且钉住归调用方释放。
      if (keep_pinned) {
        trigger(trigger_ctx);  // 不持 mu_ 进入 GC；GC 自行取独占锁
      } else {
        struct PinGuard {
          Heap* h;
          void* o;
          ~PinGuard() { h->Unpin(o); }
        } guard{this, p};
        Pin(p);
        trigger(trigger_ctx);  // 不持 mu_ 进入 GC；GC 自行取独占锁
      }
    }
    Heap::AllocObserverFn obs = g_alloc_observer.load(std::memory_order_relaxed);
    if (obs != nullptr) obs(size);
    return p;
  }
  if (trigger == nullptr) return p;
  // 即使空堆也装不下：不必触发 GC
  if (size > capacity_) return nullptr;

  // docs 12 章 22.10 AllocateInternalWithGc 多阶段策略（对照 reference/art
  // gc/heap.cc AllocateInternalWithGc）：
  //   等待在跑 GC → 一轮阻塞 GC → 重试；仍失败循环全堆 GC（清 SoftReference
  //   语义后置——本轮 GC 无 ReferenceProcessor，注记于 gc.cc），要求每轮有
  //   回收增益（生产率条件），至 kMaxGcAttempts（ART=5）耗尽返回 nullptr。
  // 重试计数与重入状态属于本次调用栈（§8.1：不得是 Heap 或 OS 线程上的
  // 全局 bool；ExecutionContext 落地后迁入 per-task 状态）。
  for (int attempt = 0; attempt < kMaxGcAttempts; attempt++) {
    const size_t before = bytes_allocated();
    trigger(trigger_ctx);  // 不持 mu_ 进入 GC；GC 自行取独占锁
    runtime_lib::VmSharedMutexUniqueLock lock(mu_);
    p = AllocRawLocked(size);
    if (p != nullptr) {
      alloc_recovered_++;
      break;
    }
    if (used_ >= before) break;  // 无回收增益（生产率条件）：再试无意义
  }
  return p;
}

uint32_t Heap::ObjectIdentity(const void* p) const {
  AssertNoGcLock("ObjectIdentity");
  runtime_lib::VmSharedMutexUniqueLock lock(identity_mu_);
  return ObjectIdentityLocked(p);
}

// 快速路径：区域范围判别（解释器引用卫生墙常驻调用；O(#regions) 无哈希）。
bool Heap::IsHeapPointer(const void* p) const {
  if (p == nullptr) return false;
  AssertNoGcLock("IsHeapPointer");
  const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
  const size_t count = published_region_count_.load(std::memory_order_acquire);
  // 反向扫描：新 region/近期对象通常在数组尾部，与分配局部性一致。
  for (size_t i = count; i > 0; --i) {
    const Region& r = regions_[i - 1];
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    const size_t used = r.used.load(std::memory_order_acquire);
    if (addr >= base && addr < base + used) return true;
  }
  return false;
}

Heap::PtrShape Heap::ClassifyPtr(const void* p, const void** owner,
                                 size_t* owner_off) const {
  AssertNoGcLock("ClassifyPtr");
  runtime_lib::VmSharedLock lock(mu_);
  return ClassifyPtrLocked(p, owner, owner_off);
}

void Heap::ForEachAllocated(void (*fn)(void* obj, void* arg), void* arg) const {
  AssertNoGcLock("ForEachAllocated");
  runtime_lib::VmSharedLock lock(mu_);
  ForEachAllocatedLocked(fn, arg);
}

void Heap::Sweep(const std::vector<void*>& live) {
  AssertNoGcLock("Sweep");
  runtime_lib::VmSharedMutexUniqueLock lock(mu_);
  ClearMarkBitsLocked();
  for (void* p : live) {
    size_t slot = 0;
    Region* r = FindRegionLocked(p, &slot);
    if (r != nullptr && r->mark_bits != nullptr) {
      r->mark_bits[slot >> 6] |= (1ull << (slot & 63));
    }
  }
  SweepLocked();
}

}  // namespace nestvm::mem
