#include "nativevm/vm_heap_allocator.h"

#include <sys/mman.h>
#include <unistd.h>

#include <android/log.h>

#include <algorithm>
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

}  // namespace

GuestHeapAllocator::GuestHeapAllocator(GuestAddressSpace &address_space)
    : address_space_(address_space) {
  // 16B 起步、最大 64KB 的 16B 倍数 size class。
  class_sizes_ = {16,   32,   48,   64,    96,    128,   192,   256,
                  384,  512,  768,  1024,  1536,  2048,  3072,  4096,
                  6144, 8192, 12288, 16384, 24576, 32768, 49152, 65536};
  free_heads_.assign(class_sizes_.size(), 0);
}

GuestHeapAllocator::~GuestHeapAllocator() {
  // 通常进程结束时直接回收；显式归还仍持有的 slab/large 映射。
  std::lock_guard<std::mutex> lock(mutex_);
  std::string ignored;
  for (const Slab &slab : slabs_) {
    address_space_.Unmap(slab.base, slab.size, &ignored);
  }
  slabs_.clear();
}

uint64_t GuestHeapAllocator::ReserveSlabLocked(std::string *error) {
  uint64_t base = reinterpret_cast<uint64_t>(address_space_.Reserve(
      kSlabSize, PROT_READ | PROT_WRITE, "guest-malloc", error,
      GuestMemoryKind::kHeap));
  if (base == 0) return 0;
  slabs_.push_back({base, kSlabSize});
  bump_slab_ = base;
  bump_offset_ = 0;
  bump_size_ = kSlabSize;
  return base;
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
      if (free_heads_[class_index] == 0) {
        // 从 bump slab 切出一块，头部紧贴 payload 之前（32B 对齐）。
        const size_t block_total = sizeof(Header) + payload;
        if (bump_slab_ == 0 ||
            bump_offset_ + block_total > bump_size_) {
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
        return header_address + sizeof(Header);
      }
      uint64_t payload_address = free_heads_[class_index];
      auto next_it = free_next_.find(payload_address);
      if (next_it != free_next_.end()) {
        free_heads_[class_index] = next_it->second;
        free_next_.erase(next_it);
      } else {
        free_heads_[class_index] = 0;
      }
      Header *header = reinterpret_cast<Header *>(payload_address -
                                                  sizeof(Header));
      header->magic = kMagic;
      header->class_index = static_cast<uint32_t>(class_index);
      header->requested = size;
      header->block_size = payload;
      return payload_address;
    }
  }
  // 大块或高对齐申请：单独映射，paylaod 按 alignment 对齐。
  const size_t total = RoundUp(size + alignment + sizeof(Header), kPageSize);
  const uint64_t base = reinterpret_cast<uint64_t>(address_space_.Reserve(
      total, PROT_READ | PROT_WRITE, "guest-malloc-large", error,
      GuestMemoryKind::kHeap));
  if (base == 0) return 0;
  const uint64_t payload_address = AlignUp(base + sizeof(Header), alignment);
  const uint64_t header_address = payload_address - sizeof(Header);
  auto *header = reinterpret_cast<Header *>(header_address);
  header->magic = kMagic;
  header->class_index = kDedicated;
  header->requested = size;
  header->block_size = total;
  header->slab_base = base;
  dedicated_[header_address] = total;
  return payload_address;
}

uint64_t GuestHeapAllocator::Allocate(size_t size, size_t alignment,
                                       std::string *error) {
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
  for (const Slab &slab : slabs_) {
    if (header_address >= slab.base &&
        header_address + sizeof(Header) <= slab.base + slab.size) {
      return true;
    }
  }
  return false;
}

void GuestHeapAllocator::FreeLocked(uint64_t address) {
  if (address <= sizeof(Header)) return;
  const uint64_t header_address = address - sizeof(Header);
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
  if (header->magic != kMagic || header->class_index >= free_heads_.size()) {
    return;
  }
  header->magic = 0;
  free_next_[address] = free_heads_[header->class_index];
  free_heads_[header->class_index] = address;
}

void GuestHeapAllocator::Free(uint64_t address) {
  std::lock_guard<std::mutex> lock(mutex_);
  FreeLocked(address);
}

uint64_t GuestHeapAllocator::Realloc(uint64_t address, size_t new_size,
                                     std::string *error) {
  if (address == 0) return Allocate(new_size, 16, error);
  if (new_size == 0) {
    Free(address);
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (address <= sizeof(Header)) return 0;
  const uint64_t header_address = address - sizeof(Header);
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
  if (address <= sizeof(Header)) return 0;
  std::lock_guard<std::mutex> lock(mutex_);
  const uint64_t header_address = address - sizeof(Header);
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

}  // namespace nestvm::nativevm
