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

Heap::Heap(size_t capacity)
    : id_(g_next_heap_id.fetch_add(1, std::memory_order_relaxed)), capacity_(capacity) {
  Region r;
  r.size = 8 * 1024 * 1024;
  r.base = static_cast<uint8_t*>(
      ::mmap(nullptr, r.size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  r.used = 0;
  if (r.base != MAP_FAILED) {
    regions_.push_back(r);
    HeapLog("new region %p..%p (initial)", r.base, r.base + r.size);
  }
}

Heap::~Heap() {
  for (auto& r : regions_) ::munmap(r.base, r.size);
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
#if !defined(NDEBUG)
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
  for (const Region& r : regions_) {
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
    // 发现坏块：丢弃并记账诊断，继续尝试下一条/走 bump。
    if (!InAnyRegionLocked(p, size)) {
      bad_free_blocks_++;
      HeapLog("BAD-FREE-BLOCK free_lists_[%zu] p=%p regions=%zu (dropped)",
              size, p, regions_.size());
      continue;
    }
    allocations_[p] = {size, NextObjectIdentity()};
    used_ += size;
    std::memset(p, 0, size);
    return p;
  }
  // 2. arena bump
  if (used_ + size > capacity_) return nullptr;
  for (auto& r : regions_) {
    if (r.used + size <= r.size) {
      void* p = r.base + r.used;
      r.used += size;
      allocations_[p] = {size, NextObjectIdentity()};
      used_ += size;
      std::memset(p, 0, size);
      return p;
    }
  }
  size_t rs = size < 8 * 1024 * 1024 ? 8 * 1024 * 1024 : size;
  Region r;
  r.base = static_cast<uint8_t*>(
      ::mmap(nullptr, rs, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  if (r.base == MAP_FAILED) return nullptr;
  r.size = rs;
  r.used = size;
  used_ += size;
  void* p = r.base;
  std::memset(p, 0, size);
  regions_.push_back(r);
  allocations_[p] = {size, NextObjectIdentity()};
  HeapLog("new region %p..%p used=%zu total=%zu", r.base, r.base + rs, size, used_);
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
  for (const Region& r : regions_) {
    uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (addr >= base && addr < base + r.used) {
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
    if (next.find(p) == next.end()) free_lists_[info.size].push_back(p);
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
  if (g_gc_lock_owner == this) return nullptr;

  void* p = nullptr;
  GcTriggerFn trigger = nullptr;
  void* trigger_ctx = nullptr;
  {
    runtime_lib::VmSharedMutexUniqueLock lock(mu_);
    p = AllocRawLocked(size);
    // 分配点不变量：返回块必须落在 region 内（否则调用方 new (mem) 会写坏页
    // → SEGV_ACCERR）。坏块按分配失败处理（抛 OOM 可 catch），不让线程死。
    if (p != nullptr && !InAnyRegionLocked(p, size)) {
      bad_free_blocks_++;
      HeapLog("BAD-ALLOC p=%p size=%zu regions=%zu (treated as OOM)", p, size,
              regions_.size());
      p = nullptr;
    }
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
  AssertNoGcLock("IsHeapStart");
  runtime_lib::VmSharedLock lock(mu_);
  return IsHeapStartLocked(p);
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
  runtime_lib::VmSharedLock lock(mu_);
  const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
  for (const Region& r : regions_) {
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (addr >= base && addr < base + r.used) return true;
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
