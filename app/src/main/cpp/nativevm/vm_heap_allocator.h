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
  void ResetMutexesAfterForkChild() { ResetMutexAfterForkChild(mutex_); }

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
  // 空闲链表 next 指针外置：guest native 代码对已释放块的使用后写入
  // 不应破坏分配器元数据（对齐 scudo/ART 将 freelist 元数据与 payload
  // 隔离的语义，避免一次 UAF 写就让下一次 malloc 读到垃圾地址崩溃）。
  std::unordered_map<uint64_t, uint64_t> free_next_;
  std::vector<size_t> class_sizes_;
  struct Slab {
    uint64_t base;
    size_t size;
  };
  std::vector<Slab> slabs_;
  std::unordered_map<uint64_t, size_t> dedicated_;
  bool HeaderInSlab(uint64_t header_address) const;
  uint64_t bump_slab_ = 0;
  size_t bump_offset_ = 0;
  size_t bump_size_ = 0;
};

}  // namespace nestvm::nativevm
