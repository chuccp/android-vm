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

Heap::Heap(size_t capacity)
    : id_(g_next_heap_id.fetch_add(1, std::memory_order_relaxed)), capacity_(capacity) {
  // 降低启动期大量分配触发的 unordered_map 反复 rehash；小容量测试堆按比例缩小。
  allocations_.reserve(std::min<size_t>(65536, capacity_ / 128 + 256));
  constexpr size_t kInitialRegionSize = 8 * 1024 * 1024;
  uint8_t* base = nullptr;
  if (CreateRegionLocked(kInitialRegionSize, 0, &base)) {
    published_region_count_.store(region_count_, std::memory_order_release);
    HeapLog("new region %p..%p (initial)", base, base + kInitialRegionSize);
  }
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
    allocations_[p] = {size, NextObjectIdentity()};
    used_ += size;
    std::memset(p, 0, size);
    {
      const uintptr_t base = reinterpret_cast<uintptr_t>(owner->base);
      const size_t idx = (a - base) / kAlign;
      owner->starts[idx >> 6].fetch_or(1ull << (idx & 63), std::memory_order_relaxed);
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
        allocations_[p] = {size, NextObjectIdentity()};
        used_ += size;
        std::memset(p, 0, size);
        // 已知 region：直接置位图 bit，避免 MarkStartLocked 再扫一遍 region。
        const size_t idx = cur / kAlign;
        r.starts[idx >> 6].fetch_or(1ull << (idx & 63), std::memory_order_relaxed);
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
  allocations_[p] = {size, NextObjectIdentity()};
  Region& created = regions_[region_count_ - 1];
  created.starts[0].fetch_or(1ull, std::memory_order_relaxed);
  bump_hint_ = region_count_ - 1;
  published_region_count_.store(region_count_, std::memory_order_release);
  HeapLog("new region %p..%p used=%zu total=%zu", base, base + rs, size, used_);
  return p;
}

bool Heap::IsHeapStartLocked(const void* p) const {
  return allocations_.find(const_cast<void*>(p)) != allocations_.end();
}

uint32_t Heap::ObjectIdentityLocked(const void* p) const {
  auto it = allocations_.find(const_cast<void*>(p));
  return it != allocations_.end() ? it->second.identity : 0;
}

Heap::PtrShape Heap::ClassifyPtrLocked(const void* p, const void** owner,
                                       size_t* owner_off) const {
  if (owner != nullptr) *owner = nullptr;
  if (owner_off != nullptr) *owner_off = 0;
  if (p == nullptr) return PtrShape::kNull;
  void* key = const_cast<void*>(p);
  if (allocations_.find(key) != allocations_.end()) return PtrShape::kHeapStart;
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
  for (const auto& [op, info] : allocations_) {
    uintptr_t ob = reinterpret_cast<uintptr_t>(op);
    if (addr > ob && addr < ob + info.size) {
      if (owner != nullptr) *owner = op;
      if (owner_off != nullptr) *owner_off = static_cast<size_t>(addr - ob);
      return PtrShape::kHeapInterior;
    }
  }
  return PtrShape::kReclaimed;
}

void Heap::ForEachAllocatedLocked(void (*fn)(void* obj, void* arg), void* arg) const {
  for (const auto& [p, info] : allocations_) {
    (void)info;
    fn(p, arg);
  }
}

std::vector<void*> Heap::PinnedLocked() const { return pinned_; }

size_t Heap::bytes_allocated_locked() const { return used_; }

void Heap::NoteGcRunLocked(size_t freed_bytes) {
  gc_runs_++;
  gc_freed_bytes_ += freed_bytes;
}

void Heap::SweepLocked(const std::vector<void*>& live) {
  std::unordered_map<void*, AllocationInfo> next;
  next.reserve(live.size() + pinned_.size());
  size_t used = 0;
  for (void* p : live) {
    auto it = allocations_.find(p);
    if (it == allocations_.end()) continue;
    next[p] = it->second;
    used += it->second.size;
  }
  // 钉住根恒保留（传递闭包由 gc.cc 标记；这里兜底防测试驱动 Sweep 漏标）
  for (void* p : pinned_) {
    if (next.find(p) != next.end()) continue;
    auto it = allocations_.find(p);
    if (it == allocations_.end()) continue;
    next[p] = it->second;
    used += it->second.size;
  }
  for (const auto& [p, info] : allocations_) {
    if (next.find(p) == next.end()) {
      free_lists_[info.size].push_back(p);
      ClearStartLocked(p);
    }
  }
  allocations_.swap(next);
  used_ = used;
}

// ---- 公共接口（自行取锁）----

void Heap::SetGcTrigger(GcTriggerFn fn, void* ctx) {
  AssertNoGcLock("SetGcTrigger");
  runtime_lib::VmSharedMutexUniqueLock lock(mu_);
  gc_trigger_ = fn;
  gc_ctx_ = ctx;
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
  return allocations_.size();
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
  {
    runtime_lib::VmSharedMutexUniqueLock lock(mu_);
    p = AllocRawLocked(size);
    // AllocRawLocked 在返回前已校验空闲链块并保证 bump/new-region 落在 region
    // 内；这里不再重复 O(#regions) 扫区（每次分配热路径少一次全 region 遍历）。
    trigger = gc_trigger_;
    trigger_ctx = gc_ctx_;
  }
  if (p != nullptr || trigger == nullptr) return p;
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

bool Heap::IsHeapStart(const void* p) const {
  if (p == nullptr) return false;
  AssertNoGcLock("IsHeapStart");
  const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
  if ((addr & (kAlign - 1)) != 0) return false;
  const size_t count = published_region_count_.load(std::memory_order_acquire);
  // 先查最近发布的 4 个 region（分配局部性所在；region 元数据发布后只读，
  // acquire 计数建立 happens-before）。直接读成员表，不经过 thread_local——
  // libdexvm 被 dlopen 时动态 TLS resolver 在每次 CheckRef 热路径上都很贵。
  const size_t recent_begin = count > 4 ? count - 4 : 0;
  for (size_t i = count; i > recent_begin;) {
    const Region& r = regions_[--i];
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (addr < base || addr >= base + r.size) continue;
    if (r.starts == nullptr) return false;
    const size_t idx = (addr - base) / kAlign;
    const uint64_t word = r.starts[idx >> 6].load(std::memory_order_relaxed);
    return (word & (1ull << (idx & 63))) != 0;
  }
  // 未命中最近 region：回退全表线性扫描（旧对象/老 region 场景）。
  for (size_t i = recent_begin; i > 0;) {
    const Region& r = regions_[--i];
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (addr < base || addr >= base + r.size) continue;
    if (r.starts == nullptr) return false;
    const size_t idx = (addr - base) / kAlign;
    const uint64_t word = r.starts[idx >> 6].load(std::memory_order_relaxed);
    return (word & (1ull << (idx & 63))) != 0;
  }
  return false;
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
