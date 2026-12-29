#include "nativevm/vm_heap_allocator.h"

#include <sys/mman.h>
#include <unistd.h>

#include <android/log.h>
#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstring>

namespace nestvm::nativevm {
namespace {

constexpr size_t kSlabSize = 512 * 1024;
constexpr size_t kPageSize = 4096;

size_t RoundUp(size_t value, size_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

uint64_t AlignUp(uint64_t value, uint64_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

constexpr uint64_t kCanary0 = 0x4e455354564d434eULL;  // "NESTVMCN"
constexpr uint64_t kCanaryPoison = 0xdeadbeefcafebabeULL;
thread_local uint64_t g_trace_guest_lr = 0;
thread_local uint32_t g_trace_guest_tid = 0;
thread_local uint64_t g_trace_guest_seq = 0;

// 每线程小对象 tcache：libzstd 解压等 guest 原生代码会高频 malloc/free
// 小对象，全部经过全局 mutex 时多个热线程在 futex 上互相等待（实测 3 个
// 线程各占 80-90% CPU 且堆栈都停在 GuestHeapAllocator 锁）。tcache 中的块
// 为当前线程独占，无锁完成分配/释放；满/空时回落全局分配器。
constexpr size_t kTcacheMaxClasses = 24;
constexpr size_t kTcacheMaxPerClass = 32;
// 只缓存小对象：大块 malloc（图片/地图缓存等）直接回全局 free_list，
// 使对应 slab 能立即整块 MADV_DONTNEED 归还物理内存；也避免每个线程
// 的 tcache 长期钉住过多内存。
constexpr size_t kTcacheMaxBlockSize = 1024;
struct HeapTcache {
  const void* owner = nullptr;
  uint64_t generation = 0;
  uint64_t entries[kTcacheMaxClasses][kTcacheMaxPerClass];
  uint8_t counts[kTcacheMaxClasses];
  ~HeapTcache();
};
thread_local HeapTcache g_heap_tcache;
std::atomic<uint64_t> g_heap_allocator_seq{1};

// 活跃 GuestHeapAllocator 注册表：线程退出时只按 generation 找回仍存活的
// allocator 并归还 tcache；故意用永不析构的静态对象避免进程退出顺序问题。
std::mutex& AllocatorRegistryMutex() {
  static std::mutex* mu = new std::mutex();
  return *mu;
}
std::unordered_map<uint64_t, GuestHeapAllocator*>& AllocatorRegistry() {
  static std::unordered_map<uint64_t, GuestHeapAllocator*>* map =
      new std::unordered_map<uint64_t, GuestHeapAllocator*>();
  return *map;
}

}  // namespace

HeapTcache::~HeapTcache() {
  if (owner == nullptr) return;
  bool any = false;
  for (size_t i = 0; i < kTcacheMaxClasses; ++i) {
    if (counts[i] != 0) { any = true; break; }
  }
  if (!any) { owner = nullptr; return; }
  std::lock_guard<std::mutex> reg_lock(AllocatorRegistryMutex());
  auto& reg = AllocatorRegistry();
  auto it = reg.find(generation);
  if (it != reg.end() && it->second != nullptr) {
    it->second->FlushTcacheArrays(
        counts, &entries[0][0]);
  }
  owner = nullptr;
  std::memset(counts, 0, sizeof(counts));
}

void GuestHeapAllocator::SetTraceGuest(uint64_t lr, uint32_t tid) {
  g_trace_guest_lr = lr;
  g_trace_guest_tid = tid;
}

void GuestHeapAllocator::WriteBlockCanary(Header* header, bool poison) {
  if (!heapdump_enabled_ || header->class_index == kDedicated) return;
  uint8_t* base = reinterpret_cast<uint8_t*>(header);
  uint64_t* canary = reinterpret_cast<uint64_t*>(
      base + HeaderBytes() + header->block_size);
  canary[0] = poison ? kCanaryPoison : kCanary0;
  canary[1] = poison ? kCanaryPoison
                     : (header->block_size ^ 0x9e3779b97f4a7c15ULL);
}

bool GuestHeapAllocator::CheckBlockCanary(const Header* header) const {
  if (!heapdump_enabled_ || header->class_index == kDedicated) return true;
  const uint8_t* base = reinterpret_cast<const uint8_t*>(header);
  const uint64_t* canary = reinterpret_cast<const uint64_t*>(
      base + HeaderBytes() + header->block_size);
  return canary[0] == kCanary0 &&
         canary[1] == (header->block_size ^ 0x9e3779b97f4a7c15ULL);
}

void GuestHeapAllocator::InitAllocHistory(Header* header, size_t requested) {
  if (!heapdump_enabled_) return;
  BlockHistory* history = reinterpret_cast<BlockHistory*>(header + 1);
  history->alloc_lr = g_trace_guest_lr;
  history->alloc_tid = g_trace_guest_tid;
  history->alloc_seq = ++g_trace_guest_seq;
  history->alloc_size = requested;
  history->free_lr = 0;
  history->free_tid = 0;
  history->free_seq = 0;
  history->reserveds = 0;
  WriteBlockCanary(header, false);
}

void GuestHeapAllocator::InitFreeHistory(Header* header) {
  if (!heapdump_enabled_) return;
  BlockHistory* history = reinterpret_cast<BlockHistory*>(header + 1);
  history->free_lr = g_trace_guest_lr;
  history->free_tid = g_trace_guest_tid;
  history->free_seq = ++g_trace_guest_seq;
  WriteBlockCanary(header, true);
}

GuestHeapAllocator::GuestHeapAllocator(GuestAddressSpace &address_space)
    : address_space_(address_space) {
  // 16B 起步、最大 64KB 的 16B 倍数 size class。
  class_sizes_ = {16,   32,   48,   64,    96,    128,   192,   256,
                  384,  512,  768,  1024,  1536,  2048,  3072,  4096,
                  6144, 8192, 12288, 16384, 24576, 32768, 49152, 65536};
  free_lists_.assign(class_sizes_.size(), {});
  instance_generation_ =
      g_heap_allocator_seq.fetch_add(1, std::memory_order_relaxed);
#if defined(__ANDROID__)
  char debug_value[PROP_VALUE_MAX] = {};
  if (__system_property_get("debug.nestvm.guestheapdebug", debug_value) > 0) {
    debug_enabled_ = std::strtol(debug_value, nullptr, 10) != 0;
  }
  if (__system_property_get("debug.nestvm.heapdump", debug_value) > 0) {
    heapdump_enabled_ = std::strtol(debug_value, nullptr, 10) != 0;
  }
#endif
  tcache_allowed_ = !debug_enabled_ && !heapdump_enabled_;
  {
    std::lock_guard<std::mutex> reg_lock(AllocatorRegistryMutex());
    AllocatorRegistry()[instance_generation_] = this;
  }
}

GuestHeapAllocator::~GuestHeapAllocator() {
  {
    std::lock_guard<std::mutex> reg_lock(AllocatorRegistryMutex());
    auto& reg = AllocatorRegistry();
    auto it = reg.find(instance_generation_);
    if (it != reg.end() && it->second == this) reg.erase(it);
  }
  // 通常进程结束时直接回收；显式归还仍持有的 slab/large 映射。
  std::lock_guard<std::mutex> lock(mutex_);
  std::string ignored;
  for (const Slab &slab : slabs_) {
    address_space_.Unmap(slab.base, slab.size, &ignored);
  }
  slabs_.clear();
  slabs_sorted_.clear();
  slab_index_.clear();
}

uint64_t GuestHeapAllocator::ReserveSlabLocked(std::string *error) {
  uint64_t base = reinterpret_cast<uint64_t>(address_space_.Reserve(
      kSlabSize, PROT_READ | PROT_WRITE, "guest-malloc", error,
      GuestMemoryKind::kHeap));
  if (base == 0) return 0;
  slabs_.push_back({base, kSlabSize, 0, 0});
  slab_index_[base] = slabs_.size() - 1;
  {
    auto pos = std::lower_bound(
        slabs_sorted_.begin(), slabs_sorted_.end(), base,
        [](const Slab &slab, uint64_t value) { return slab.base < value; });
    slabs_sorted_.insert(pos, {base, kSlabSize, 0, 0});
  }
  const uint64_t lo = slab_range_lo_.load(std::memory_order_relaxed);
  if (base < lo) slab_range_lo_.store(base, std::memory_order_relaxed);
  const uint64_t hi = slab_range_hi_.load(std::memory_order_relaxed);
  if (base + kSlabSize > hi) {
    slab_range_hi_.store(base + kSlabSize, std::memory_order_relaxed);
  }
  bump_slab_ = base;
  bump_offset_ = 0;
  bump_size_ = kSlabSize;
#if defined(__ANDROID__)
  if (slabs_.size() % 32 == 0) {
    uint64_t live_sum = 0, carved_sum = 0;
    for (const Slab& slab : slabs_) { live_sum += slab.live; carved_sum += slab.carved; }
    size_t free_sum = 0;
    for (const auto& fl : free_lists_) free_sum += fl.size();
    __android_log_print(ANDROID_LOG_INFO, "NestVmGuestHeap",
        "slabs=%zu live=%llu carved=%llu free_list=%zu released=%llu "
        "released_mb=%llu bump_off=%zu",
        slabs_.size(), (unsigned long long)live_sum,
        (unsigned long long)carved_sum, free_sum,
        (unsigned long long)released_slabs_,
        (unsigned long long)(released_slab_bytes_ >> 20), bump_offset_);
  }
#endif
  return base;
}

void GuestHeapAllocator::ReleaseSlabLocked(size_t slab_index) {
  if (slab_index >= slabs_.size()) return;
  Slab slab = slabs_[slab_index];
  if (slab.live != 0 || slab.base == bump_slab_) return;
  // 保留 VA 映射但 MADV_DONTNEED 归零：stale free-list/tcache 指针读取
  // 到零 magic 会被安全丢弃，不会在无锁快路径解引用未映射地址。
  ::madvise(reinterpret_cast<void*>(static_cast<uintptr_t>(slab.base)),
            slab.size, MADV_DONTNEED);
  auto pos = std::lower_bound(
      slabs_sorted_.begin(), slabs_sorted_.end(), slab.base,
      [](const Slab& s, uint64_t value) { return s.base < value; });
  if (pos != slabs_sorted_.end() && pos->base == slab.base) {
    slabs_sorted_.erase(pos);
  }
  const size_t last = slabs_.size() - 1;
  slab_index_.erase(slab.base);
  if (slab_index != last) {
    slabs_[slab_index] = slabs_[last];
    slab_index_[slabs_[slab_index].base] = slab_index;
  }
  slabs_.pop_back();
  ++released_slabs_;
  released_slab_bytes_ += slab.size;
}

void GuestHeapAllocator::MaybeReleaseBumpSlabLocked() {
  if (bump_slab_ == 0) return;
  auto it = slab_index_.find(bump_slab_);
  if (it == slab_index_.end()) return;
  const size_t idx = it->second;
  if (slabs_[idx].live != 0) return;
  // 仍作为当前 bump 的 slab 释放按 ReleaseSlabLocked 规则跳过；先摘掉
  // bump 标记再走统一释放路径（tail 未切出的空间一并归还）。
  bump_slab_ = 0;
  bump_offset_ = 0;
  bump_size_ = 0;
  ReleaseSlabLocked(idx);
}

uint64_t GuestHeapAllocator::AllocateLocked(size_t size, size_t alignment,
                                             std::string *error) {
  if (alignment < 16) alignment = 16;
  if ((alignment & (alignment - 1)) != 0) {
    size_t power = 16;
    while (power < alignment && power < kPageSize) power <<= 1;
    alignment = power;
  }
  if (size == 0) size = 1;
  if (size > (1ull << 40)) {
    if (error != nullptr) *error = "nativevm: guest malloc too large";
    return 0;
  }
  // 常规 16B 对齐且达到 size class 上限内的申请走 slab 复用路径。
  if (alignment <= 16 && size <= class_sizes_.back()) {
    size_t class_index = 0;
    while (class_index < class_sizes_.size() &&
           class_sizes_[class_index] < size) {
      ++class_index;
    }
    if (class_index < class_sizes_.size()) {
      const size_t payload = class_sizes_[class_index];
      auto &free_list = free_lists_[class_index];
      while (!free_list.empty()) {
        const uint64_t payload_address = free_list.back();
        free_list.pop_back();
        // 已整块归还（MADV_DONTNEED + 摘除）的 slab 上可能还留有 free_list
        // 条目：HeaderInSlab 为 false 属于预期惰性丢弃，不要刷屏告警。
        const uint64_t header_addr = payload_address - HeaderBytes();
        if (payload_address <= HeaderBytes() ||
            !HeaderInSlab(header_addr)) {
          continue;
        }
        if (!IsValidFreeBlockLocked(payload_address, class_index)) {
          __android_log_print(ANDROID_LOG_WARN, "NestVmHeapCorrupt",
              "drop bad free block class=%zu payload=%p", class_index,
              reinterpret_cast<void *>(static_cast<uintptr_t>(payload_address)));
          continue;
        }
        Header *header = reinterpret_cast<Header *>(payload_address -
                                                    HeaderBytes());
        header->magic = kMagic;
        header->class_index = static_cast<uint32_t>(class_index);
        header->requested = size;
        header->block_size = payload;
        InitAllocHistory(header, size);
        // 块进入 global free_list 时曾把所属 slab 的 live 计数减一；
        // 重新分配必须加回，否则 live 归零会误回收仍存活的 slab。
        auto slab_it = slab_index_.find(header->slab_base);
        if (slab_it != slab_index_.end()) {
          ++slabs_[slab_it->second].live;
        }
        return payload_address;
      }
      // 没有可用空闲块：从 bump slab 切出一块，头部紧贴 payload 之前（32B 对齐）。
      const size_t block_total = HeaderBytes() + payload + TailBytes();
      if (bump_slab_ == 0 ||
          bump_offset_ + block_total > bump_size_) {
        MaybeReleaseBumpSlabLocked();
        if (ReserveSlabLocked(error) == 0) return 0;
      }
      const uint64_t header_address =
          AlignUp(bump_slab_ + bump_offset_, 16);
      bump_offset_ =
          static_cast<size_t>(header_address - bump_slab_) + block_total;
      auto *header = reinterpret_cast<Header *>(header_address);
      header->magic = kMagic;
      header->class_index = static_cast<uint32_t>(class_index);
      header->requested = size;
      header->block_size = payload;
      header->slab_base = bump_slab_;
      InitAllocHistory(header, size);
      auto slab_it = slab_index_.find(bump_slab_);
      if (slab_it != slab_index_.end()) {
        Slab& slab = slabs_[slab_it->second];
        ++slab.carved;
        ++slab.live;
      }
      return header_address + HeaderBytes();
    }
  }
  // 大块或高对齐申请：单独映射，paylaod 按 alignment 对齐。
  const size_t total = RoundUp(size + alignment + HeaderBytes(), kPageSize);
  const uint64_t base = reinterpret_cast<uint64_t>(address_space_.Reserve(
      total, PROT_READ | PROT_WRITE, "guest-malloc-large", error,
      GuestMemoryKind::kHeap));
  if (base == 0) return 0;
  const uint64_t payload_address = AlignUp(base + HeaderBytes(), alignment);
  const uint64_t header_address = payload_address - HeaderBytes();
  auto *header = reinterpret_cast<Header *>(header_address);
  header->magic = kMagic;
  header->class_index = kDedicated;
  header->requested = size;
  header->block_size = total;
  header->slab_base = base;
  dedicated_[header_address] = total;
  InitAllocHistory(header, size);
  return payload_address;
}

uint64_t GuestHeapAllocator::SlabRangeLo() const {
  return slab_range_lo_.load(std::memory_order_relaxed);
}
uint64_t GuestHeapAllocator::SlabRangeHi() const {
  return slab_range_hi_.load(std::memory_order_relaxed);
}

uint64_t GuestHeapAllocator::AllocateTcache(uint64_t header_address,
                                            uint32_t class_index,
                                            size_t requested, size_t payload) {
  auto *header = reinterpret_cast<Header *>(header_address);
  header->magic = kMagic;
  header->class_index = class_index;
  header->requested = requested;
  header->block_size = payload;
  header->slab_base = 0;
  InitAllocHistory(header, requested);
  return header_address + HeaderBytes();
}

bool GuestHeapAllocator::FreeTcache(uint64_t payload_address) {
  if (!tcache_allowed_) return false;
  if ((payload_address & 15) != 0 || payload_address <= HeaderBytes()) {
    return false;
  }
  const uint64_t header_address = payload_address - HeaderBytes();
  // 先做无锁范围粗筛，避免非法指针直接解引用；真实块头校验放在读到 header
  // 之后（magic/class/block_size）。slab 列表只增不减，范围原子变量单调扩张。
  if (header_address < SlabRangeLo() || header_address >= SlabRangeHi()) {
    return false;
  }
  Header *header = reinterpret_cast<Header *>(header_address);
  if (header->magic != kMagic || header->class_index == kDedicated) return false;
  const uint32_t class_index = header->class_index;
  if (class_index >= kTcacheMaxClasses ||
      class_index >= class_sizes_.size() ||
      class_sizes_[class_index] > kTcacheMaxBlockSize) {
    return false;
  }
  if (header->block_size != class_sizes_[class_index]) return false;
  HeapTcache &tc = g_heap_tcache;
  if (tc.owner != this || tc.generation != instance_generation_) {
    tc.owner = this;
    tc.generation = instance_generation_;
    std::memset(tc.counts, 0, sizeof(tc.counts));
  }
  if (tc.counts[class_index] >= kTcacheMaxPerClass) return false;
  header->magic = kFreeMagic;
  InitFreeHistory(header);
  tc.entries[class_index][tc.counts[class_index]++] = payload_address;
  return true;
}

uint64_t GuestHeapAllocator::Allocate(size_t size, size_t alignment,
                                       std::string *error) {
  if (tcache_allowed_ && alignment <= 16 && size > 0 &&
      size <= class_sizes_.back()) {
    uint32_t class_index = 0;
    while (class_index < kTcacheMaxClasses &&
           class_sizes_[class_index] < size) {
      ++class_index;
    }
    if (class_index < kTcacheMaxClasses &&
        class_index < class_sizes_.size() &&
        class_sizes_[class_index] <= kTcacheMaxBlockSize) {
      HeapTcache &tc = g_heap_tcache;
      if (tc.owner == this && tc.generation == instance_generation_) {
        if (tc.counts[class_index] != 0) {
          const uint64_t payload_address =
              tc.entries[class_index][--tc.counts[class_index]];
          Header *header = reinterpret_cast<Header *>(
              payload_address - HeaderBytes());
          if (header->magic == kFreeMagic &&
              header->class_index == class_index &&
              header->block_size == class_sizes_[class_index]) {
            header->magic = kMagic;
            header->requested = size;
            return payload_address;
          }
        }
      }
    }
  }
  std::lock_guard<std::mutex> lock(mutex_);
  return AllocateLocked(size, alignment, error);
}

uint64_t GuestHeapAllocator::Calloc(size_t count, size_t size,
                                    std::string *error) {
  if (count != 0 && size > SIZE_MAX / count) {
    if (error != nullptr) *error = "nativevm: calloc overflow";
    return 0;
  }
  const size_t bytes = count * size;
  const uint64_t address = Allocate(bytes, 16, error);
  if (address != 0 && bytes != 0) {
    std::memset(reinterpret_cast<void *>(address), 0, bytes);
  }
  return address;
}

bool GuestHeapAllocator::HeaderInSlab(uint64_t header_address) const {
  auto it = std::upper_bound(
      slabs_sorted_.begin(), slabs_sorted_.end(), header_address,
      [](uint64_t value, const Slab &slab) { return value < slab.base; });
  if (it == slabs_sorted_.begin()) return false;
  --it;
  return header_address >= it->base &&
         header_address + HeaderBytes() <= it->base + it->size;
}

bool GuestHeapAllocator::IsValidFreeBlockLocked(uint64_t payload_address,
                                                size_t class_index) const {
  if ((payload_address & 15) != 0 || payload_address < HeaderBytes()) {
    return false;
  }
  const uint64_t header_address = payload_address - HeaderBytes();
  if (!HeaderInSlab(header_address)) return false;
  const Header *header = reinterpret_cast<const Header *>(header_address);
  return header->magic == kFreeMagic &&
         header->class_index == static_cast<uint32_t>(class_index) &&
         header->block_size == class_sizes_[class_index];
}

void GuestHeapAllocator::FreeLocked(uint64_t address) {
  if (address <= HeaderBytes()) return;
  const uint64_t header_address = address - HeaderBytes();
  auto dedicated = dedicated_.find(header_address);
  if (dedicated != dedicated_.end()) {
    const size_t total = dedicated->second;
    dedicated_.erase(dedicated);
    Header *header = reinterpret_cast<Header *>(header_address);
    const uint64_t base = header->slab_base;
    header->magic = 0;
    std::string ignored;
    address_space_.Unmap(base, total, &ignored);
    return;
  }
  if (!HeaderInSlab(header_address)) return;
  Header *header = reinterpret_cast<Header *>(header_address);
  if (header->magic != kMagic ||
      header->class_index >= free_lists_.size() ||
      header->block_size != class_sizes_[header->class_index]) {
    __android_log_print(ANDROID_LOG_WARN, "NestVmHeapCorrupt",
        "free invalid block ptr=%p hdr=%p magic=0x%x cls=%u req=%llu blk=%llu",
        reinterpret_cast<void *>(static_cast<uintptr_t>(address)),
        reinterpret_cast<void *>(static_cast<uintptr_t>(header_address)),
        header->magic, header->class_index,
        (unsigned long long)header->requested,
        (unsigned long long)header->block_size);
    return;
  }
  if (!CheckBlockCanary(header)) {
    const BlockHistory* h = HistoryOf(header);
    __android_log_print(ANDROID_LOG_WARN, "NestVmHeapCorrupt",
        "canary corrupt ptr=%p req=%llu alloc_lr=0x%llx alloc_tid=%llu "
        "alloc_seq=%llu free_seq=%llu",
        reinterpret_cast<void *>(static_cast<uintptr_t>(address)),
        (unsigned long long)header->requested,
        h ? (unsigned long long)h->alloc_lr : 0ull,
        h ? (unsigned long long)h->alloc_tid : 0ull,
        h ? (unsigned long long)h->alloc_seq : 0ull,
        h ? (unsigned long long)h->free_seq : 0ull);
  }
  InitFreeHistory(header);
  const uint64_t slab_base = header->slab_base;
  const uint32_t cls = header->class_index;
  header->magic = kFreeMagic;
  free_lists_[cls].push_back(address);
  auto slab_it = slab_index_.find(slab_base);
  if (slab_it != slab_index_.end()) {
    const size_t idx = slab_it->second;
    if (slabs_[idx].live > 0) --slabs_[idx].live;
    if (slabs_[idx].live == 0) ReleaseSlabLocked(idx);
  }
}

void GuestHeapAllocator::Free(uint64_t address) {
  if (FreeTcache(address)) return;
  std::lock_guard<std::mutex> lock(mutex_);
  FreeLocked(address);
}

void GuestHeapAllocator::FlushTcacheArrays(const uint8_t* counts,
                                           const uint64_t* entries) {
  if (counts == nullptr || entries == nullptr) return;
  std::lock_guard<std::mutex> lock(mutex_);
  for (size_t cls = 0; cls < kTcacheMaxClasses && cls < free_lists_.size();
       ++cls) {
    const uint32_t n = counts[cls];
    if (n > kTcacheMaxPerClass) continue;
    for (uint32_t i = 0; i < n; ++i) {
      const uint64_t payload = entries[cls * kTcacheMaxPerClass + i];
      if (payload <= HeaderBytes()) continue;
      Header* header = reinterpret_cast<Header*>(
          static_cast<uintptr_t>(payload - HeaderBytes()));
      if (header->magic != kFreeMagic || header->class_index != cls) continue;
      const uint64_t slab_base = header->slab_base;
      free_lists_[cls].push_back(payload);
      auto slab_it = slab_index_.find(slab_base);
      if (slab_it == slab_index_.end()) continue;
      const size_t idx = slab_it->second;
      if (slabs_[idx].live > 0) --slabs_[idx].live;
      if (slabs_[idx].live == 0) ReleaseSlabLocked(idx);
    }
  }
}

uint64_t GuestHeapAllocator::Realloc(uint64_t address, size_t new_size,
                                     std::string *error) {
  if (address == 0) return Allocate(new_size, 16, error);
  if (new_size == 0) {
    Free(address);
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (address <= HeaderBytes()) return 0;
  const uint64_t header_address = address - HeaderBytes();
  if (dedicated_.find(header_address) == dedicated_.end() &&
      !HeaderInSlab(header_address)) {
    return 0;
  }
  Header *header = reinterpret_cast<Header *>(header_address);
  if (header->magic != kMagic) return 0;
  const size_t old_size = static_cast<size_t>(header->requested);
  const size_t usable = header->class_index == kDedicated
                            ? old_size
                            : static_cast<size_t>(header->block_size);
  // 同 class 或缩小后仍放得下时原地复用，避免无谓拷贝。
  if (new_size <= usable) {
    header->requested = new_size;
    if (heapdump_enabled_) HistoryOf(header)->alloc_size = new_size;
    return address;
  }
  uint64_t replacement = AllocateLocked(new_size, 16, error);
  if (replacement == 0) return 0;
  std::memcpy(reinterpret_cast<void *>(replacement),
              reinterpret_cast<const void *>(address), old_size);
  FreeLocked(address);
  return replacement;
}

size_t GuestHeapAllocator::UsableSize(uint64_t address) const {
  if (address <= HeaderBytes()) return 0;
  // 合法存活块的 header 不依赖全局状态，直接读即可（malloc_usable_size 在
  // 分配/释放热路径上高频调用，避免为它再抢一次全局锁）。
  if ((address & 15) == 0) {
    const uint64_t header_address = address - HeaderBytes();
    if (header_address >= SlabRangeLo() && header_address < SlabRangeHi()) {
      const Header *header = reinterpret_cast<const Header *>(header_address);
      if (header->magic == kMagic && header->class_index != kDedicated &&
          header->class_index < class_sizes_.size() &&
          header->block_size == class_sizes_[header->class_index]) {
        return static_cast<size_t>(header->block_size);
      }
    }
  }
  std::lock_guard<std::mutex> lock(mutex_);
  const uint64_t header_address = address - HeaderBytes();
  if (dedicated_.find(header_address) == dedicated_.end() &&
      !HeaderInSlab(header_address)) {
    return 0;
  }
  const Header *header = reinterpret_cast<const Header *>(header_address);
  if (header->magic != kMagic) return 0;
  if (header->class_index == kDedicated) {
    return static_cast<size_t>(header->requested);
  }
  return static_cast<size_t>(header->block_size);
}



std::string GuestHeapAllocator::DumpNeighborhood(uint64_t address) const {
  std::lock_guard<std::mutex> lock(mutex_);
  char buf[768];
  std::string out;
  const Slab *own = nullptr;
  for (const Slab &slab : slabs_) {
    if (address >= slab.base && address < slab.base + slab.size) {
      own = &slab;
      break;
    }
  }
  if (own == nullptr) {
    std::snprintf(buf, sizeof(buf), "heapnear@%llx not-in-slab",
                  (unsigned long long)address);
    return buf;
  }
  uint64_t offset = 0;
  int blocks = 0;
  struct Rec { uint64_t hdr, payload, req, blk; uint32_t magic, cls; };
  std::vector<Rec> tail;
  bool failed = false;
  uint64_t fail_off = 0;
  uint32_t fail_magic = 0;
  uint64_t fail_blk = 0;
  while (offset + HeaderBytes() <= own->size) {
    uint64_t hdr_addr = (own->base + offset + 15) & ~15ull;
    if (hdr_addr + HeaderBytes() > own->base + own->size) break;
    const Header *h = reinterpret_cast<const Header *>(hdr_addr);
    if ((h->magic != kMagic && h->magic != kFreeMagic) ||
        h->class_index >= free_lists_.size() ||
        h->block_size == 0 || h->block_size != class_sizes_[h->class_index] ||
        hdr_addr + HeaderBytes() + h->block_size + TailBytes() > own->base + own->size) {
      failed = true;
      fail_off = hdr_addr - own->base;
      fail_magic = h->magic;
      fail_blk = h->block_size;
      break;
    }
    uint64_t payload = hdr_addr + HeaderBytes();
    tail.push_back(Rec{hdr_addr, payload, h->requested, h->block_size,
                       h->magic, h->class_index});
    if (tail.size() > 6) tail.erase(tail.begin());
    if (address >= payload && address < payload + h->block_size) {
      std::snprintf(buf, sizeof(buf),
                    "heapnear@%llx slab=%llx blk#%d hdr=%llx payload=%llx "
                    "end=%llx magic=0x%x cls=%u req=%llu blk=%llu off=0x%llx",
                    (unsigned long long)address,
                    (unsigned long long)own->base, blocks,
                    (unsigned long long)hdr_addr,
                    (unsigned long long)payload,
                    (unsigned long long)(payload + h->block_size), h->magic,
                    h->class_index, (unsigned long long)h->requested,
                    (unsigned long long)h->block_size,
                    (unsigned long long)(address - payload));
      out = buf;
    }
    offset = (payload + h->block_size + TailBytes()) - own->base;
    ++blocks;
  }
  std::snprintf(buf, sizeof(buf), " walk_blocks=%d fail=%d fail_off=0x%llx fail_magic=0x%x fail_blk=%llu near_addr_off=0x%llx",
                blocks, failed ? 1 : 0, (unsigned long long)fail_off,
                fail_magic, (unsigned long long)fail_blk,
                (unsigned long long)(address - own->base));
  out += buf;
  auto append_history = [&](const char* prefix, uint64_t hdr_addr) {
    if (!heapdump_enabled_) return;
    const Header *h = reinterpret_cast<const Header *>(hdr_addr);
    if (h->class_index >= free_lists_.size()) return;
    const BlockHistory *hist = HistoryOf(h);
    if (hist == nullptr) return;
    bool canary_ok = true;
    const uint8_t* base = reinterpret_cast<const uint8_t*>(h);
    const uint64_t* canary = reinterpret_cast<const uint64_t*>(
        base + HeaderBytes() + h->block_size);
    canary_ok = canary[0] == kCanary0 &&
                canary[1] == (h->block_size ^ 0x9e3779b97f4a7c15ULL);
    std::snprintf(buf, sizeof(buf),
                  " %s%llx alloc_lr=0x%llx alloc_tid=%llu alloc_seq=%llu "
                  "alloc_sz=%llu free_lr=0x%llx free_tid=%llu free_seq=%llu "
                  "canary=%s",
                  prefix, (unsigned long long)hdr_addr,
                  (unsigned long long)hist->alloc_lr,
                  (unsigned long long)hist->alloc_tid,
                  (unsigned long long)hist->alloc_seq,
                  (unsigned long long)hist->alloc_size,
                  (unsigned long long)hist->free_lr,
                  (unsigned long long)hist->free_tid,
                  (unsigned long long)hist->free_seq,
                  canary_ok ? "ok" : "CORRUPT");
    out += buf;
  };
  for (const Rec &r : tail) {
    std::snprintf(buf, sizeof(buf),
                  " tail hdr=%llx payload=%llx blk=%llu magic=0x%x cls=%u",
                  (unsigned long long)r.hdr, (unsigned long long)r.payload,
                  (unsigned long long)r.blk, r.magic, r.cls);
    out += buf;
    append_history("hist", r.hdr);
  }
  uint64_t floor = address > own->base + 2048 ? address - 2048 : own->base;
  int found = 0;
  for (uint64_t a = (address & ~15ull); a >= floor; a -= 16) {
    const Header *h = reinterpret_cast<const Header *>(a);
    if ((h->magic == kMagic || h->magic == kFreeMagic) &&
        h->class_index < free_lists_.size() &&
        h->block_size == class_sizes_[h->class_index]) {
      uint64_t payload = a + HeaderBytes();
      uint64_t end = payload + h->block_size;
      std::snprintf(buf, sizeof(buf),
                    " hdr@%llx magic=0x%x cls=%u req=%llu blk=%llu "
                    "payload=[%llx,%llx) covers=%d",
                    (unsigned long long)a, h->magic, h->class_index,
                    (unsigned long long)h->requested,
                    (unsigned long long)h->block_size,
                    (unsigned long long)payload, (unsigned long long)end,
                    (address >= payload && address < end) ? 1 : 0);
      out += buf;
      append_history("hist", a);
      if (++found >= 6) break;
    }
    if (a == 0) break;
  }
  return out;
}

bool GuestHeapAllocator::DescribeAllocation(uint64_t address,
                                            BlockInfo* out) const {
  if (out == nullptr || address == 0) return false;
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto &entry : dedicated_) {
    if (address >= entry.first + HeaderBytes() &&
        address < entry.first + entry.second) {
      const Header *header = reinterpret_cast<const Header *>(entry.first);
      out->block_start = entry.first;
      out->magic = header->magic;
      out->class_index = header->class_index;
      out->requested = header->requested;
      out->block_size = entry.second;
      out->dedicated = true;
      return true;
    }
  }
  for (const Slab &slab : slabs_) {
    if (address < slab.base || address >= slab.base + slab.size) continue;
    uint64_t offset = 0;
    for (int guard = 0; guard < 200000; ++guard) {
      const uint64_t header_address = (slab.base + offset + 15) & ~15ull;
      if (header_address + HeaderBytes() > slab.base + slab.size) return false;
      const Header *header = reinterpret_cast<const Header *>(header_address);
      if (header->block_size == 0 || header->block_size > slab.size) return false;
      const uint64_t payload = header_address + HeaderBytes();
      if (address >= payload && address < payload + header->block_size) {
        out->block_start = header_address;
        out->magic = header->magic;
        out->class_index = header->class_index;
        out->requested = header->requested;
        out->block_size = header->block_size;
        out->dedicated = false;
        return true;
      }
      offset = (payload + header->block_size + TailBytes()) - slab.base;
    }
    return false;
  }
  return false;
}

void GuestHeapAllocator::SetDebugOrigin(uint64_t payload, uint64_t lr,
                                        const uint64_t* chain) {
  if (!debug_enabled_) return;
  std::lock_guard<std::mutex> lock(origin_mutex_);
  if (payload == 0) return;
  if (lr == 0) {
    origin_.erase(payload);
    origin_chain_.erase(payload);
    return;
  }
  origin_[payload] = lr;
  if (chain != nullptr) {
    origin_chain_[payload] = {chain[0], chain[1], chain[2]};
  } else {
    origin_chain_.erase(payload);
  }
}

uint64_t GuestHeapAllocator::DebugOrigin(uint64_t payload) const {
  if (!debug_enabled_) return 0;
  std::lock_guard<std::mutex> lock(origin_mutex_);
  auto found = origin_.find(payload);
  return found == origin_.end() ? 0 : found->second;
}

void GuestHeapAllocator::DebugOriginChain(uint64_t payload,
                                          uint64_t out[4]) const {
  out[0] = out[1] = out[2] = out[3] = 0;
  if (!debug_enabled_) return;
  std::lock_guard<std::mutex> lock(origin_mutex_);
  auto found = origin_.find(payload);
  if (found != origin_.end()) out[0] = found->second;
  auto fc = origin_chain_.find(payload);
  if (fc != origin_chain_.end() && fc->second.size() >= 3) {
    out[1] = fc->second[0];
    out[2] = fc->second[1];
    out[3] = fc->second[2];
  }
}

void GuestHeapAllocator::RecordDebugEvent(uint64_t payload, char op,
                                          uint64_t lr,
                                          const uint64_t* chain,
                                          uint32_t tid) {
  if (!debug_enabled_) return;
  if (payload < HeaderBytes() + 16) return;
  Header header{};
  if (!address_space_.Read(static_cast<uintptr_t>(payload - HeaderBytes()),
                           &header, sizeof(header))) {
    return;
  }
  if (header.magic != kMagic) return;
  if (header.class_index != 11u && header.class_index != 15u &&
      header.class_index != 20u && header.class_index != 23u) return;
  std::lock_guard<std::mutex> lock(origin_mutex_);
  auto& events = debug_history_[payload];
  if (events.size() >= 16) events.erase(events.begin());
  DebugEvent event;
  event.seq = ++debug_seq_;
  event.lr = lr;
  if (chain != nullptr) {
    event.chain[0] = chain[0];
    event.chain[1] = chain[1];
    event.chain[2] = chain[2];
  }
  event.requested = header.requested;
  event.tid = tid;
  event.op = op;
  events.push_back(event);
}

uint64_t GuestHeapAllocator::DebugLatestSeq(uint64_t payload) const {
  if (!debug_enabled_) return 0;
  std::lock_guard<std::mutex> lock(origin_mutex_);
  auto it = debug_history_.find(payload);
  if (it == debug_history_.end() || it->second.empty()) return 0;
  return it->second.back().seq;
}

void GuestHeapAllocator::DebugHistory(
    uint64_t payload, std::vector<DebugEvent>* out) const {
  if (out == nullptr) return;
  out->clear();
  if (!debug_enabled_) return;
  std::lock_guard<std::mutex> lock(origin_mutex_);
  auto found = debug_history_.find(payload);
  if (found != debug_history_.end()) *out = found->second;
}

}  // namespace nestvm::nativevm
