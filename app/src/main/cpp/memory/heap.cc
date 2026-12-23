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

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
#if defined(MADV_HUGEPAGE)
  // 大块匿名堆区优先映射透明大页（设备 THP=madvise），减少启动期
  // 数十 MB 新堆页的逐 4KB 缺页/清零开销。
  if (size >= 2 * 1024 * 1024) {
    ::madvise(base, size, MADV_HUGEPAGE);
  }
#endif
  const size_t slots = (size / kAlign + 63) / 64;
  auto* starts = new (std::nothrow) std::atomic<uint64_t>[slots];
  if (starts == nullptr) {
    ::munmap(base, size);
    return false;
  }
  for (size_t i = 0; i < slots; ++i) {
    starts[i].store(0, std::memory_order_relaxed);
  }
  // 直址元数据数组：每个 16B 槽位 2 字节（8MB 区 = 1MB），随 region 生命周期。
  const size_t meta_slots = size / kAlign;
  auto* meta = new (std::nothrow) uint16_t[meta_slots]();
  if (meta == nullptr) {
    delete[] starts;
    ::munmap(base, size);
    return false;
  }
  Region& r = regions_[region_count_];
  r.base = base;
  r.size = size;
  r.used.store(initial_used, std::memory_order_relaxed);
  r.starts = starts;
  r.meta = meta;
  IndexRegionLocked(&r, base, size);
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
  if (bucketed != nullptr) {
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
  const uint16_t code = static_cast<uint16_t>(r.meta[slot] & ~kMetaMark);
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
    r->meta[slot] = static_cast<uint16_t>(code);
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
  for (size_t i = 0; i < region_count_; ++i) {
    Region& r = regions_[i];
    delete[] r.starts;
    delete[] r.meta;
    if (r.base != nullptr) ::munmap(r.base, r.size);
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
}  // namespace

void* Heap::AllocRawLocked(size_t size, bool* deferred_zero) {
  // 1. 空闲链复用（精确尺寸键）；无空闲块时跳过哈希查找（常态热路径）。
  while (free_block_total_ != 0) {
    auto fit = free_lists_.find(size);
    if (fit == free_lists_.end() || fit->second.empty()) break;
    void* p = fit->second.back();
    fit->second.pop_back();
    free_block_total_--;
    // 不变量：空闲链块必须落在某个 region 内（坏块=堆元数据被踩，
    // 直接复用会把「野指针」交给 new (mem) VObject() → SEGV_ACCERR 写保护页）。
    // 校验时直接拿到归属 region，随后直接置位图 bit，避免再次全 region 扫描。
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    Region* owner = nullptr;
    {
      Region* bucketed =
          region_buckets_[(a >> 20) & (kRegionBucketCount - 1)].load(
              std::memory_order_acquire);
      if (bucketed != nullptr) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(bucketed->base);
        if (a >= base && a + size <= base + bucketed->size) owner = bucketed;
      }
    }
    if (owner == nullptr) {
      for (size_t i = 0; i < region_count_; ++i) {
        Region& r = regions_[i];
        const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
        if (a >= base && a + size <= base + r.size) {
          owner = &r;
          break;
        }
      }
    }
    if (owner == nullptr || owner->starts == nullptr || owner->meta == nullptr) {
      bad_free_blocks_++;
      HeapLog("BAD-FREE-BLOCK free_lists_[%zu] p=%p regions=%zu (dropped)",
              size, p, region_count_);
      continue;
    }
    if (__builtin_expect(size >= kDeferredZeroMinBytes && deferred_zero != nullptr,
                         0)) {
      // 大块复用块：已从空闲链摘除，但先不登记元数据/used_（GC 在锁外清零期间
      // 看不到它，也不会把它当成存活对象）；清零与登记在 Heap::Alloc 锁外/后完成。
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
  if ((addr & (kAlign - 1)) == 0 && (r->meta[slot] & ~kMetaMark) != 0) {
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
      if ((r.meta[slot] & ~kMetaMark) != 0) fn(r.base + slot * kAlign, arg);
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
}

void Heap::SweepLocked(const std::vector<void*>& live) {
  // 1) 标记阶段对象：live/pinned 里的对象起点在直址 meta 槽位打 kMetaMark。
  auto mark = [&](void* p) {
    size_t slot = 0;
    Region* r = FindRegionLocked(p, &slot);
    if (r == nullptr || r->meta == nullptr) return;
    if (slot >= r->used.load(std::memory_order_relaxed) / kAlign) return;
    const uint16_t v = r->meta[slot];
    if ((v & ~kMetaMark) != 0) r->meta[slot] = static_cast<uint16_t>(v | kMetaMark);
  };
  for (void* p : live) mark(p);
  for (void* p : pinned_) mark(p);
  // 2) 顺序扫描每个 region 的直址元数据：带标记=保留（清标记），否则回收进空闲链。
  size_t next_count = 0;
  size_t used = 0;
  const size_t count = published_region_count_.load(std::memory_order_acquire);
  for (size_t ri = 0; ri < count; ++ri) {
    Region& r = regions_[ri];
    if (r.meta == nullptr) continue;
    const size_t nslots = r.used.load(std::memory_order_relaxed) / kAlign;
    uint16_t* meta = r.meta;
    std::atomic<uint64_t>* starts = r.starts;
    uint8_t* base = r.base;
    for (size_t slot = 0; slot < nslots; ++slot) {
      const uint16_t v = meta[slot];
      if (v == 0) continue;
      if ((v & kMetaMark) != 0) {
        meta[slot] = static_cast<uint16_t>(v & ~kMetaMark);
        next_count++;
        used += SlotSizeLocked(r, slot);
      } else {
        const size_t sz = SlotSizeLocked(r, slot);
        void* p = base + slot * kAlign;
        if ((v & ~kMetaMark) == kMetaLarge) large_allocs_.erase(p);
        if (!identities_.empty()) identities_.erase(p);
        if (sz != 0) {
          free_lists_[sz].push_back(p);
          free_block_total_++;
        }
        meta[slot] = 0;
        if (starts != nullptr) {
          starts[slot >> 6].fetch_and(~(1ull << (slot & 63)),
                                       std::memory_order_relaxed);
        }
      }
    }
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
  bool deferred_zero = false;
  // 锁内收尾：记录 GC 触发器并在越过水位时抬水位、标记 proactive。
  auto capture_trigger_locked = [&]() {
    trigger = gc_trigger_;
    trigger_ctx = gc_ctx_;
    if (p != nullptr && trigger != nullptr && gc_watermark_ != 0 &&
        used_ >= gc_watermark_ && g_gc_lock_owner != this) {
      proactive = true;
      // 先抬水位：即使本轮触发被合并进在跑的 GC（CollectGarbage 直接返回 0），
      // 也不会在后续每次分配上反复触发。
      gc_watermark_ = NextGcWatermarkLocked(used_);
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
    if (proactive) {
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
  runtime_lib::VmSharedMutexUniqueLock lock(mu_);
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
  SweepLocked(live);
}

}  // namespace nestvm::mem
