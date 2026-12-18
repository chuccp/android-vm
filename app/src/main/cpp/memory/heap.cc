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

namespace dexvm::mem {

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

// 堆不变量诊断（低量：仅新建 region / 坏块时打点）。设备 logcat 标签 DexVmHeap；
// 宿主测试无 android/log.h → printf。
void HeapLog(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
#if defined(__ANDROID__)
  __android_log_vprint(ANDROID_LOG_INFO, "DexVmHeap", fmt, ap);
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
  Region& r = regions_[region_count_];
  r.base = base;
  r.size = size;
  r.used.store(initial_used, std::memory_order_relaxed);
  r.starts = starts;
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


namespace {
inline size_t HashAllocationPtr(const void* p) {
  uint64_t x = reinterpret_cast<uintptr_t>(p);
  x >>= 4;
  x *= 0x9E3779B97F4A7C15ull;
  return static_cast<size_t>(x ^ (x >> 32));
}
inline size_t MinimumAllocationCapacity(size_t entries) {
  size_t cap = 1024;
  while (cap < entries * 2) cap <<= 1;
  return cap;
}
}  // namespace

Heap::AllocationEntry* Heap::FindAllocationLocked(const void* p) {
  const size_t cap = alloc_table_.size();
  if (cap == 0) return nullptr;
  const size_t mask = cap - 1;
  size_t i = HashAllocationPtr(p) & mask;
  for (;;) {
    AllocationEntry& e = alloc_table_[i];
    if (e.key == p) return &e;
    if (e.key == nullptr) return nullptr;
    i = (i + 1) & mask;
  }
}

const Heap::AllocationEntry* Heap::FindAllocationLocked(const void* p) const {
  const size_t cap = alloc_table_.size();
  if (cap == 0) return nullptr;
  const size_t mask = cap - 1;
  size_t i = HashAllocationPtr(p) & mask;
  for (;;) {
    const AllocationEntry& e = alloc_table_[i];
    if (e.key == p) return &e;
    if (e.key == nullptr) return nullptr;
    i = (i + 1) & mask;
  }
}

void Heap::RehashAllocationsLocked(size_t min_capacity) {
  size_t cap = 1024;
  while (cap < min_capacity) cap <<= 1;
  std::vector<AllocationEntry> next(cap);
  const size_t mask = cap - 1;
  for (const AllocationEntry& e : alloc_table_) {
    if (e.key == nullptr) continue;
    size_t i = HashAllocationPtr(e.key) & mask;
    while (next[i].key != nullptr) i = (i + 1) & mask;
    next[i] = e;
  }
  alloc_table_.swap(next);
}

void Heap::InsertAllocationLocked(void* p, size_t size, uint32_t identity) {
  if (alloc_table_.empty() || (alloc_count_ + 1) * 10 >= alloc_table_.size() * 7) {
    RehashAllocationsLocked(alloc_table_.empty() ? 2048 : (alloc_count_ + 1) * 2);
  }
  const size_t mask = alloc_table_.size() - 1;
  size_t i = HashAllocationPtr(p) & mask;
  while (alloc_table_[i].key != nullptr && alloc_table_[i].key != p) {
    i = (i + 1) & mask;
  }
  if (alloc_table_[i].key == nullptr) {
    alloc_table_[i].key = p;
    alloc_count_++;
  }
  alloc_table_[i].size = static_cast<uint32_t>(size);
  // 对象身份按需分配：绝大多数启动对象不会调用 identityHashCode/UI 身份
  // 投影，避免每次分配做一次全局原子 fetch_add。
  alloc_table_[i].identity = identity;
}

Heap::Heap(size_t capacity)
    : id_(g_next_heap_id.fetch_add(1, std::memory_order_relaxed)), capacity_(capacity) {
  // 降低启动期大量分配触发的 unordered_map 反复 rehash；小容量测试堆按比例缩小。
  for (size_t i = 0; i < kRegionBucketCount; ++i) {
    region_buckets_[i].store(nullptr, std::memory_order_relaxed);
  }
  // 按堆容量预估存活对象规模一次到位，避免启动期多次 rehash 清零/拷贝。
  const size_t init_cap = std::max<size_t>(
      1024, std::min<size_t>(1u << 20, capacity_ / 256));
  RehashAllocationsLocked(init_cap);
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
#if defined(DEXVM_HEAP_SELF_LOCK_CHECK)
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

void* Heap::AllocRawLocked(size_t size) {
  // 1. 空闲链复用（精确尺寸键）
  auto fit = free_lists_.find(size);
  while (fit != free_lists_.end() && !fit->second.empty()) {
    void* p = fit->second.back();
    fit->second.pop_back();
    // 不变量：空闲链块必须落在某个 region 内（坏块=堆元数据被踩，
    // 直接复用会把「野指针」交给 new (mem) VObject() → SEGV_ACCERR 写保护页）。
    // 校验时直接拿到归属 region，随后直接置位图 bit，避免再次全 region 扫描。
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    Region* owner = nullptr;
    for (size_t i = 0; i < region_count_; ++i) {
      Region& r = regions_[i];
      const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
      if (a >= base && a + size <= base + r.size) {
        owner = &r;
        break;
      }
    }
    if (owner == nullptr || owner->starts == nullptr) {
      bad_free_blocks_++;
      HeapLog("BAD-FREE-BLOCK free_lists_[%zu] p=%p regions=%zu (dropped)",
              size, p, region_count_);
      continue;
    }
    InsertAllocationLocked(p, size);
    used_ += size;
    std::memset(p, 0, size);
    {
      const uintptr_t base = reinterpret_cast<uintptr_t>(owner->base);
      const size_t idx = (a - base) / kAlign;
      SetStartBitLocked(owner->starts, idx);
    }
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
        InsertAllocationLocked(p, size);
        used_ += size;
        std::memset(p, 0, size);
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
  std::memset(p, 0, size);
  InsertAllocationLocked(p, size);
  Region& created = regions_[region_count_ - 1];
  SetStartBitLocked(created.starts, 0);
  bump_hint_ = region_count_ - 1;
  published_region_count_.store(region_count_, std::memory_order_release);
  HeapLog("new region %p..%p used=%zu total=%zu", base, base + rs, size, used_);
  return p;
}

bool Heap::IsHeapStartLocked(const void* p) const {
  return FindAllocationLocked(p) != nullptr;
}

uint32_t Heap::ObjectIdentityLocked(const void* p) const {
  AllocationEntry* e = const_cast<Heap*>(this)->FindAllocationLocked(p);
  if (e == nullptr) return 0;
  uint32_t id = __atomic_load_n(&e->identity, __ATOMIC_RELAXED);
  if (id != 0) return id;
  const uint32_t next = NextObjectIdentity();
  uint32_t expected = 0;
  if (__atomic_compare_exchange_n(&e->identity, &expected, next, false,
                                  __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
    return next;
  }
  return expected;
}

Heap::PtrShape Heap::ClassifyPtrLocked(const void* p, const void** owner,
                                       size_t* owner_off) const {
  if (owner != nullptr) *owner = nullptr;
  if (owner_off != nullptr) *owner_off = 0;
  if (p == nullptr) return PtrShape::kNull;
  void* key = const_cast<void*>(p);
  if (FindAllocationLocked(key) != nullptr) return PtrShape::kHeapStart;
  const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
  bool in_alloc_zone = false;
  for (size_t i = 0; i < region_count_; ++i) {
    const Region& r = regions_[i];
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    const size_t used = r.used.load(std::memory_order_relaxed);
    if (addr >= base && addr < base + used) {
      in_alloc_zone = true;
      break;
    }
  }
  if (!in_alloc_zone) return PtrShape::kOutside;
  // 存活对象内部？（含已回收块：不命中即残骸）
  for (const AllocationEntry& e : alloc_table_) {
    if (e.key == nullptr) continue;
    uintptr_t ob = reinterpret_cast<uintptr_t>(e.key);
    if (addr > ob && addr < ob + e.size) {
      if (owner != nullptr) *owner = e.key;
      if (owner_off != nullptr) *owner_off = static_cast<size_t>(addr - ob);
      return PtrShape::kHeapInterior;
    }
  }
  return PtrShape::kReclaimed;
}

void Heap::ForEachAllocatedLocked(void (*fn)(void* obj, void* arg), void* arg) const {
  for (const AllocationEntry& e : alloc_table_) {
    if (e.key != nullptr) fn(e.key, arg);
  }
}

std::vector<void*> Heap::PinnedLocked() const { return pinned_; }

size_t Heap::bytes_allocated_locked() const { return used_; }

void Heap::NoteGcRunLocked(size_t freed_bytes) {
  gc_runs_++;
  gc_freed_bytes_ += freed_bytes;
  // 以本轮清扫后的 used_ 重算下一水位（GC 期间 used_ 只减不增）。
  gc_watermark_ = NextGcWatermarkLocked(used_);
}

void Heap::SweepLocked(const std::vector<void*>& live) {
  std::vector<AllocationEntry> next(MinimumAllocationCapacity(live.size() + pinned_.size() + 1));
  const size_t mask = next.size() - 1;
  size_t next_count = 0;
  size_t used = 0;
  auto insert_kept = [&](const AllocationEntry& e) {
    size_t i = HashAllocationPtr(e.key) & mask;
    while (next[i].key != nullptr) {
      if (next[i].key == e.key) return;
      i = (i + 1) & mask;
    }
    next[i] = e;
    next_count++;
    used += e.size;
  };
  auto keep = [&](void* p) {
    const AllocationEntry* e = FindAllocationLocked(p);
    if (e != nullptr) insert_kept(*e);
  };
  for (void* p : live) keep(p);
  for (void* p : pinned_) keep(p);
  for (const AllocationEntry& e : alloc_table_) {
    if (e.key == nullptr) continue;
    size_t i = HashAllocationPtr(e.key) & mask;
    bool found = false;
    while (next[i].key != nullptr) {
      if (next[i].key == e.key) { found = true; break; }
      i = (i + 1) & mask;
    }
    if (!found) {
      free_lists_[e.size].push_back(e.key);
      ClearStartLocked(e.key);
    }
  }
  alloc_table_.swap(next);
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

void Heap::NoteGcRun(size_t freed_bytes) {
  AssertNoGcLock("NoteGcRun");
  runtime_lib::VmSharedMutexUniqueLock lock(mu_);
  NoteGcRunLocked(freed_bytes);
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

void* Heap::Alloc(size_t size) {
  // 0 字节块给最小块：否则 bump 在 r.used==r.size 时满足
  // `r.used + 0 <= r.size`，返回 region 末地址（一过性越界指针），写对象头即
  // SEGV_ACCERR（AllocObject(object_size=0) 曾实证踩中）。
  size = AlignUp(size == 0 ? 1 : size);

  // 本线程已持 GC 独占锁时的嵌套分配直接失败（防自锁；§8.1 要求分配路径
  // 不得在持写锁状态下进入 GC，反向亦然——GC 期间不允许继续分配）。
  // 其他线程在 GC 期间分配则正常阻塞在 mu_ 上，GC 结束后继续。
#if defined(DEXVM_HEAP_SELF_LOCK_CHECK)
  if (g_gc_lock_owner == this) return nullptr;
#endif

  void* p = nullptr;
  GcTriggerFn trigger = nullptr;
  void* trigger_ctx = nullptr;
  bool proactive = false;
  {
    runtime_lib::VmSharedMutexUniqueLock lock(mu_);
    p = AllocRawLocked(size);
    // AllocRawLocked 在返回前已校验空闲链块并保证 bump/new-region 落在 region
    // 内；这里不再重复 O(#regions) 扫区（每次分配热路径少一次全 region 遍历）。
    trigger = gc_trigger_;
    trigger_ctx = gc_ctx_;
    if (p != nullptr && trigger != nullptr && gc_watermark_ != 0 &&
        used_ >= gc_watermark_ && g_gc_lock_owner != this) {
      proactive = true;
      // 先抬水位：即使本轮触发被合并进在跑的 GC（CollectGarbage 直接返回 0），
      // 也不会在后续每次分配上反复触发。
      gc_watermark_ = NextGcWatermarkLocked(used_);
    }
  }
  if (p != nullptr) {
    if (proactive) {
      // 刚分配出的块还没交给调用方，本轮清扫看不到它——先钉住再触发。
      struct PinGuard {
        Heap* h;
        void* o;
        ~PinGuard() { h->Unpin(o); }
      } guard{this, p};
      Pin(p);
      trigger(trigger_ctx);  // 不持 mu_ 进入 GC；GC 自行取独占锁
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
  runtime_lib::VmSharedLock lock(mu_);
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

}  // namespace dexvm::mem
