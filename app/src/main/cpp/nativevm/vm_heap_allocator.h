#pragma once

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
  // Guest malloc UAF/崩溃链路诊断（origin/chain/history）开销很大，默认关闭，
  // 需要排查时 setprop debug.nestvm.guestheapdebug 1 后再启动宿主。
  bool DebugTrackingEnabled() const { return debug_enabled_; }

 private:
  struct Header {
    uint32_t magic;
    uint32_t class_index;
    uint64_t requested;
    uint64_t block_size;
    uint64_t slab_base;
  };
  static_assert(sizeof(Header) == 32, "guest heap header size");

  static constexpr uint32_t kMagic = 0x47554850u;  // "GUHP"
  static constexpr uint32_t kDedicated = 0xFFFFFFFFu;

  uint64_t AllocateLocked(size_t size, size_t alignment, std::string *error);
  uint64_t ReserveSlabLocked(std::string *error);
  void FreeLocked(uint64_t address);

  GuestAddressSpace &address_space_;
  mutable std::mutex mutex_;
  std::vector<uint64_t> free_heads_;
  // 空闲链表 next 指针放在紧贴 payload 前的 Header::slab_base 字段里：
  // 仍与 payload 隔离（UAF 写 payload 不会碰 Header），同时彻底去掉原来
  // 每个空闲块的 unordered_map 节点（~500k 节点 ≈ 6MB+ 常驻 + 每次
  // malloc/free 哈希查找）。Header 对 slab 块已不再需要 slab_base。
  std::vector<size_t> class_sizes_;
  struct Slab {
    uint64_t base;
    size_t size;
  };
  std::vector<Slab> slabs_;
  std::unordered_map<uint64_t, size_t> dedicated_;
  mutable std::mutex origin_mutex_;
  std::unordered_map<uint64_t, uint64_t> origin_;
  std::unordered_map<uint64_t, std::vector<uint64_t>> origin_chain_;
  std::unordered_map<uint64_t, std::vector<DebugEvent>> debug_history_;
  uint64_t debug_seq_ = 0;
  bool debug_enabled_ = false;
  bool HeaderInSlab(uint64_t header_address) const;
  uint64_t bump_slab_ = 0;
  size_t bump_offset_ = 0;
  size_t bump_size_ = 0;
};

}  // namespace nestvm::nativevm
