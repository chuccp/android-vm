#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "nativevm/fork_mutex_reset.h"
#include "nativevm/vm_address_space.h"

namespace nestvm::nativevm {

// Guest native libc malloc/free 后端：按 size class 从少量 guest 页块里切分，
// 复用释放块，避免每次 malloc/free 都走 GuestAddressSpace::Reserve/Unmap
// 的 mmap、区间排序与全线程 shared_mutex 广播。
class GuestHeapAllocator {
 public:
  explicit GuestHeapAllocator(GuestAddressSpace &address_space);
  ~GuestHeapAllocator();

  uint64_t Allocate(size_t size, size_t alignment, std::string *error);
  uint64_t Calloc(size_t count, size_t size, std::string *error);
  uint64_t Realloc(uint64_t address, size_t new_size, std::string *error);
  void Free(uint64_t address);
  size_t UsableSize(uint64_t address) const;
  // 诊断用：定位 payload 地址所在的 guest malloc 块，返回块起始与分配状态。
  struct BlockInfo {
    uint64_t block_start = 0;
    uint32_t magic = 0;
    uint32_t class_index = 0;
    uint64_t requested = 0;
    uint64_t block_size = 0;
    bool dedicated = false;
  };
  bool DescribeAllocation(uint64_t address, BlockInfo* out) const;
  // 诊断：扫描 address 所在 slab 的块布局与附近合法块头（只看宿主内存，不写 guest）。
  std::string DumpNeighborhood(uint64_t address) const;
  struct DebugEvent {
    uint64_t seq = 0;
    uint64_t lr = 0;
    uint64_t chain[3] = {};
    uint64_t requested = 0;
    uint32_t tid = 0;
    char op = 0;
  };
  void SetDebugOrigin(uint64_t payload, uint64_t lr,
                      const uint64_t* chain = nullptr);
  uint64_t DebugOrigin(uint64_t payload) const;
  void DebugOriginChain(uint64_t payload, uint64_t out[4]) const;
  void RecordDebugEvent(uint64_t payload, char op, uint64_t lr,
                        const uint64_t* chain, uint32_t tid);
  void DebugHistory(uint64_t payload, std::vector<DebugEvent>* out) const;
  uint64_t DebugLatestSeq(uint64_t payload) const;
  void ResetMutexesAfterForkChild() { ResetMutexAfterForkChild(mutex_); }
  // 线程退出时归还其私有 tcache（由线程本地对象析构调用），避免
  // 线程池反复创建/销毁线程导致 tcache 块和 slab 永久泄漏。
  void FlushTcacheArrays(const uint8_t* counts, const uint64_t* entries);
  // Guest malloc UAF/崩溃链路诊断（origin/chain/history）开销很大，默认关闭，
  // 需要排查时 setprop debug.nestvm.guestheapdebug 1 后再启动宿主。
  bool DebugTrackingEnabled() const { return debug_enabled_; }
  // 堆块写入越界取证（debug.nestvm.heapdump=1）：每个块前加 64B 历史记录、
  // 块尾加 16B canary，记录最近一次 alloc/free 的 guest LR/TID/序号。
  static void SetTraceGuest(uint64_t lr, uint32_t tid);

 private:
  struct Header {
    uint32_t magic;
    uint32_t class_index;
    uint64_t requested;
    uint64_t block_size;
    uint64_t slab_base;
  };
  static_assert(sizeof(Header) == 32, "guest heap header size");
  struct BlockHistory {
    uint64_t alloc_lr;
    uint64_t alloc_tid;
    uint64_t alloc_seq;
    uint64_t alloc_size;
    uint64_t free_lr;
    uint64_t free_tid;
    uint64_t free_seq;
    uint64_t reserveds;
  };
  static_assert(sizeof(BlockHistory) == 64, "block history size");
  static constexpr size_t kCanaryBytes = 16;
  size_t HeaderBytes() const {
    return sizeof(Header) + (heapdump_enabled_ ? sizeof(BlockHistory) : 0);
  }
  size_t TailBytes() const { return heapdump_enabled_ ? kCanaryBytes : 0; }
  BlockHistory* HistoryOf(Header* header) {
    return heapdump_enabled_
               ? reinterpret_cast<BlockHistory*>(header + 1)
               : nullptr;
  }
  const BlockHistory* HistoryOf(const Header* header) const {
    return heapdump_enabled_
               ? reinterpret_cast<const BlockHistory*>(header + 1)
               : nullptr;
  }
  void InitAllocHistory(Header* header, size_t requested);
  void InitFreeHistory(Header* header);
  void WriteBlockCanary(Header* header, bool poison);
  bool CheckBlockCanary(const Header* header) const;

  static constexpr uint32_t kMagic = 0x47554850u;  // "GUHP"
  static constexpr uint32_t kFreeMagic = 0x47554652u;  // "GUFR"
  static constexpr uint32_t kDedicated = 0xFFFFFFFFu;

  uint64_t AllocateLocked(size_t size, size_t alignment, std::string *error);
  uint64_t ReserveSlabLocked(std::string *error);
  void FreeLocked(uint64_t address);
  void ReleaseSlabLocked(size_t slab_index);
  void MaybeReleaseBumpSlabLocked();

  GuestAddressSpace &address_space_;
  mutable std::mutex mutex_;
  // 空闲块地址栈保存在宿主内存里（每块 8B），不往 guest 空闲块内写 next
  // 指针：guest 的 UAF 写/越界写不会污染分配器元数据导致宿主 SIGSEGV。
  std::vector<std::vector<uint64_t>> free_lists_;
  std::vector<size_t> class_sizes_;
  struct Slab {
    uint64_t base;
    size_t size;
    uint32_t carved;  // 该 slab 已切出的块数（含当前在 global free_lists 的块）
    uint32_t live;    // 仍被占用或滞留在任意线程 tcache 中的块数
  };
  std::vector<Slab> slabs_;
  std::unordered_map<uint64_t, size_t> slab_index_;
  uint64_t released_slabs_ = 0;
  uint64_t released_slab_bytes_ = 0;
  // 按 base 升序排列的同一批 slab，用于 HeaderInSlab O(log n) 查找；
  // 之前线性扫描 3500+ slab 在每次锁内 free/alloc 校验时占满 CPU。
  std::vector<Slab> slabs_sorted_;
  std::unordered_map<uint64_t, size_t> dedicated_;
  mutable std::mutex origin_mutex_;
  std::unordered_map<uint64_t, uint64_t> origin_;
  std::unordered_map<uint64_t, std::vector<uint64_t>> origin_chain_;
  std::unordered_map<uint64_t, std::vector<DebugEvent>> debug_history_;
  uint64_t debug_seq_ = 0;
  bool debug_enabled_ = false;
  bool heapdump_enabled_ = false;
  // 每个会话/分配器实例唯一代次；线程本地 tcache 在其变化时清空，避免
  // 旧分配器的地址被新分配器误复用。
  uint64_t instance_generation_ = 0;
  bool tcache_allowed_ = true;
  uint64_t SlabRangeLo() const;
  uint64_t SlabRangeHi() const;
  uint64_t AllocateTcache(uint64_t header_address, uint32_t class_index,
                          size_t requested, size_t payload);
  bool FreeTcache(uint64_t payload_address);
  bool HeaderInSlab(uint64_t header_address) const;
  bool IsValidFreeBlockLocked(uint64_t payload_address,
                              size_t class_index) const;
  std::atomic<uint64_t> slab_range_lo_{~0ull};
  std::atomic<uint64_t> slab_range_hi_{0};
  uint64_t bump_slab_ = 0;
  size_t bump_offset_ = 0;
  size_t bump_size_ = 0;
};

}  // namespace nestvm::nativevm
