#include "nativevm/guest_address_space.h"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <limits>

namespace dexvm::nativevm {
namespace {

bool AddOverflows(uintptr_t address, size_t size) {
  return size > std::numeric_limits<uintptr_t>::max() - address;
}

uint64_t SignExtendValue(uint64_t value, unsigned bits) {
  const uint64_t sign = uint64_t{1} << (bits - 1);
  const uint64_t mask =
      bits == 64 ? std::numeric_limits<uint64_t>::max()
                 : (uint64_t{1} << bits) - 1;
  value &= mask;
  return (value ^ sign) - sign;
}

}  // namespace

GuestAddressSpace::~GuestAddressSpace() {
  Clear();
}

void* GuestAddressSpace::Reserve(size_t size, int protection,
                                 const std::string& name, std::string* error,
                                 GuestMemoryKind kind, uint32_t generation,
                                 size_t page_size) {
  if (size == 0) {
    if (error != nullptr) *error = "nativevm: cannot reserve zero bytes";
    return nullptr;
  }
  const size_t host_page_size =
      static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  const size_t alignment =
      page_size > host_page_size ? page_size : host_page_size;
  if (size > std::numeric_limits<size_t>::max() - alignment) {
    if (error != nullptr) *error = "nativevm: guest mapping size overflow";
    return nullptr;
  }
  const size_t reservation = size + alignment;
  void* raw =
      ::mmap(nullptr, reservation, protection, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (raw == MAP_FAILED) {
    if (error != nullptr) *error = "nativevm: mmap failed";
    return nullptr;
  }
  const uintptr_t raw_begin = reinterpret_cast<uintptr_t>(raw);
  const uintptr_t aligned_begin =
      (raw_begin + alignment - 1) & ~(static_cast<uintptr_t>(alignment) - 1);
  const size_t prefix = aligned_begin - raw_begin;
  if (prefix != 0) ::munmap(reinterpret_cast<void*>(raw_begin), prefix);
  const size_t suffix = reservation - prefix - size;
  if (suffix != 0) {
    ::munmap(reinterpret_cast<void*>(aligned_begin + size), suffix);
  }
  void* base = reinterpret_cast<void*>(aligned_begin);
  GuestMapping mapping;
  mapping.base = base;
  mapping.size = size;
  mapping.protection = protection;
  mapping.kind = kind;
  mapping.page_size = page_size;
  mapping.generation = generation;
  mapping.name = name;
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!RegisterLocked(reinterpret_cast<uintptr_t>(base), size, protection, name,
                      kind, generation, page_size, error)) {
    ::munmap(base, size);
    return nullptr;
  }
  mappings_.push_back(std::move(mapping));
  return base;
}

bool GuestAddressSpace::Register(uintptr_t begin, size_t size, int protection,
                                 const std::string& name, std::string* error,
                                 GuestMemoryKind kind, uint32_t generation,
                                 size_t page_size) {
  std::unique_lock<std::shared_mutex> lock(mutex_);
  return RegisterLocked(begin, size, protection, name, kind, generation,
                        page_size, error);
}

bool GuestAddressSpace::Adopt(void* base, size_t size, int protection,
                              const std::string& name, std::string* error,
                              GuestMemoryKind kind, uint32_t generation,
                              size_t page_size) {
  if (base == nullptr) {
    if (error != nullptr) *error = "nativevm: cannot adopt null mapping";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!RegisterLocked(reinterpret_cast<uintptr_t>(base), size, protection,
                      name, kind, generation, page_size, error)) {
    return false;
  }
  mappings_.push_back(GuestMapping{base, size, protection, kind, page_size,
                                   generation, name});
  return true;
}

bool GuestAddressSpace::Unmap(uintptr_t begin, size_t size,
                              std::string* error) {
  if (size == 0 || AddOverflows(begin, size)) {
    if (error != nullptr) *error = "nativevm: invalid unmap range";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  auto mapping = std::find_if(
      mappings_.begin(), mappings_.end(), [&](const GuestMapping& candidate) {
        return reinterpret_cast<uintptr_t>(candidate.base) == begin &&
               candidate.size == size;
      });
  if (mapping == mappings_.end()) {
    if (error != nullptr) {
      *error = "nativevm: unmap must cover one exact guest mapping";
    }
    return false;
  }
  if (::munmap(mapping->base, mapping->size) != 0) {
    if (error != nullptr) *error = "nativevm: munmap failed";
    return false;
  }
  const uintptr_t end = begin + size;
  TouchCodeLocked(begin, size);
  ranges_.erase(
      std::remove_if(ranges_.begin(), ranges_.end(),
                     [&](const GuestRange& range) {
                       return range.begin >= begin && range.end <= end;
                     }),
      ranges_.end());
  mappings_.erase(mapping);
  return true;
}

bool GuestAddressSpace::Protect(uintptr_t begin, size_t size, int protection,
                                std::string* error) {
  if (size == 0 || AddOverflows(begin, size)) {
    if (error != nullptr) *error = "nativevm: invalid mprotect range";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!ContainsLocked(begin, size)) {
    if (error != nullptr) *error = "nativevm: mprotect outside guest memory";
    return false;
  }
  if (::mprotect(reinterpret_cast<void*>(begin), size, protection) != 0) {
    if (error != nullptr) *error = "nativevm: mprotect failed";
    return false;
  }
  TouchCodeLocked(begin, size);
  const uintptr_t end = begin + size;
  std::vector<GuestRange> updated;
  updated.reserve(ranges_.size() + 2);
  for (const GuestRange& range : ranges_) {
    if (range.end <= begin || range.begin >= end) {
      updated.push_back(range);
      continue;
    }
    if (range.begin < begin) {
      GuestRange left = range;
      left.end = begin;
      updated.push_back(std::move(left));
    }
    GuestRange changed = range;
    changed.begin = std::max(range.begin, begin);
    changed.end = std::min(range.end, end);
    changed.protection = protection;
    updated.push_back(std::move(changed));
    if (range.end > end) {
      GuestRange right = range;
      right.begin = end;
      updated.push_back(std::move(right));
    }
  }
  ranges_ = std::move(updated);
  return true;
}

bool GuestAddressSpace::RegisterLocked(
    uintptr_t begin, size_t size, int protection, const std::string& name,
    GuestMemoryKind kind, uint32_t generation, size_t page_size,
    std::string* error) {
  if (size == 0 || AddOverflows(begin, size)) {
    if (error != nullptr) *error = "nativevm: invalid guest range";
    return false;
  }
  const uintptr_t end = begin + size;
  for (const GuestRange& existing : ranges_) {
    if (begin < existing.end && end > existing.begin) {
      if (error != nullptr) *error = "nativevm: overlapping guest range";
      return false;
    }
  }
  if (page_size == 0) {
    page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  }
  ranges_.push_back(GuestRange{begin, end, protection, kind, page_size,
                               generation, code_epoch_, name});
  std::sort(ranges_.begin(), ranges_.end(),
            [](const GuestRange& left, const GuestRange& right) {
              return left.begin < right.begin;
            });
  return true;
}

void GuestAddressSpace::Clear() {
  std::unique_lock<std::shared_mutex> lock(mutex_);
  for (const GuestMapping& mapping : mappings_) {
    if (mapping.base != nullptr && mapping.size != 0) {
      ::munmap(mapping.base, mapping.size);
    }
  }
  mappings_.clear();
  ranges_.clear();
}

bool GuestAddressSpace::Contains(uintptr_t address, size_t size) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  return ContainsLocked(address, size);
}

bool GuestAddressSpace::ContainsLocked(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  for (const GuestRange& range : ranges_) {
    if (address >= range.begin && end <= range.end) return true;
  }
  return false;
}

bool GuestAddressSpace::IsReadable(uintptr_t address, size_t size) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  return IsReadableLocked(address, size);
}

bool GuestAddressSpace::IsReadableLocked(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  for (const GuestRange& range : ranges_) {
    if (address >= range.begin && end <= range.end &&
        (range.protection & PROT_READ) != 0) {
      return true;
    }
  }
  return false;
}

bool GuestAddressSpace::IsWritable(uintptr_t address, size_t size) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  return IsWritableLocked(address, size);
}

size_t GuestAddressSpace::WritableBytesFrom(uintptr_t address) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  for (const GuestRange& range : ranges_) {
    if (address < range.begin || address >= range.end ||
        (range.protection & PROT_WRITE) == 0) {
      continue;
    }
    return static_cast<size_t>(range.end - address);
  }
  return 0;
}

bool GuestAddressSpace::IsWritableLocked(uintptr_t address, size_t size) const {
  if (size == 0 || AddOverflows(address, size)) return false;
  const uintptr_t end = address + size;
  for (const GuestRange& range : ranges_) {
    if (address >= range.begin && end <= range.end &&
        (range.protection & PROT_WRITE) != 0) {
      return true;
    }
  }
  return false;
}

bool GuestAddressSpace::HasExecutableRange() const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  for (const GuestRange& range : ranges_) {
    if ((range.protection & PROT_EXEC) != 0) return true;
  }
  return false;
}

uint64_t GuestAddressSpace::CodeEpoch() const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  return code_epoch_;
}

uint64_t GuestAddressSpace::CodeEpochFor(uintptr_t address) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  for (const GuestRange& range : ranges_) {
    if (address >= range.begin && address < range.end) {
      return range.code_epoch;
    }
  }
  return 0;
}

uint64_t GuestAddressSpace::MemoryEpoch() const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  return memory_epoch_;
}

bool GuestAddressSpace::InvalidateCode(uintptr_t begin, uintptr_t end,
                                       std::string* error) {
  if (end <= begin || AddOverflows(begin, end - begin)) {
    if (error != nullptr) *error = "nativevm: invalid code invalidation range";
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!ContainsLocked(begin, end - begin)) {
    if (error != nullptr) {
      *error = "nativevm: code invalidation outside guest memory";
    }
    return false;
  }
  TouchCodeLocked(begin, end - begin);
  return true;
}

uint64_t GuestAddressSpace::TouchCodeLocked(uintptr_t begin, uintptr_t size) {
  if (size == 0) return code_epoch_;
  ++code_epoch_;
  const uintptr_t end = begin + size;
  for (GuestRange& range : ranges_) {
    if (begin < range.end && end > range.begin) {
      range.code_epoch = code_epoch_;
    }
  }
  return code_epoch_;
}

bool GuestAddressSpace::Read(uintptr_t address, void* out, size_t size) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  if (out == nullptr || !IsReadableLocked(address, size)) return false;
  std::memcpy(out, reinterpret_cast<const void*>(address), size);
  return true;
}

bool GuestAddressSpace::Write(uintptr_t address, const void* data, size_t size) {
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (data == nullptr || !IsWritableLocked(address, size)) return false;
  ++memory_epoch_;
  if (std::memcmp(reinterpret_cast<const void*>(address), data, size) == 0) {
    return true;
  }
  std::memcpy(reinterpret_cast<void*>(address), data, size);
  TouchCodeLocked(address, size);
  return true;
}

bool GuestAddressSpace::ReadU8(uintptr_t address, uint8_t* out) const {
  return Read(address, out, sizeof(*out));
}

bool GuestAddressSpace::ReadU16(uintptr_t address, uint16_t* out) const {
  return Read(address, out, sizeof(*out));
}

bool GuestAddressSpace::ReadU32(uintptr_t address, uint32_t* out) const {
  return Read(address, out, sizeof(*out));
}

bool GuestAddressSpace::ReadU64(uintptr_t address, uint64_t* out) const {
  return Read(address, out, sizeof(*out));
}

bool GuestAddressSpace::WriteU8(uintptr_t address, uint8_t value) {
  return Write(address, &value, sizeof(value));
}

bool GuestAddressSpace::WriteU16(uintptr_t address, uint16_t value) {
  return Write(address, &value, sizeof(value));
}

bool GuestAddressSpace::WriteU32(uintptr_t address, uint32_t value) {
  return Write(address, &value, sizeof(value));
}

bool GuestAddressSpace::WriteU64(uintptr_t address, uint64_t value) {
  return Write(address, &value, sizeof(value));
}

bool GuestAddressSpace::AtomicReadModifyWrite(
    uintptr_t address, size_t size, uint64_t operand,
    GuestAtomicOperation operation, uint64_t* previous) {
  if (previous == nullptr ||
      (size != 1 && size != 2 && size != 4 && size != 8)) {
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!IsReadableLocked(address, size) || !IsWritableLocked(address, size)) {
    return false;
  }
  uint64_t old = 0;
  std::memcpy(&old, reinterpret_cast<const void*>(address), size);
  const unsigned bits = static_cast<unsigned>(size * 8);
  const uint64_t mask =
      bits == 64 ? std::numeric_limits<uint64_t>::max()
                 : (uint64_t{1} << bits) - 1;
  operand &= mask;
  uint64_t updated = old;
  switch (operation) {
  case GuestAtomicOperation::kAdd:
    updated = old + operand;
    break;
  case GuestAtomicOperation::kClear:
    updated = old & ~operand;
    break;
  case GuestAtomicOperation::kXor:
    updated = old ^ operand;
    break;
  case GuestAtomicOperation::kOr:
    updated = old | operand;
    break;
  case GuestAtomicOperation::kSignedMax: {
    const int64_t left = static_cast<int64_t>(SignExtendValue(old, bits));
    const int64_t right =
        static_cast<int64_t>(SignExtendValue(operand, bits));
    updated = static_cast<uint64_t>(left > right ? left : right);
    break;
  }
  case GuestAtomicOperation::kSignedMin: {
    const int64_t left = static_cast<int64_t>(SignExtendValue(old, bits));
    const int64_t right =
        static_cast<int64_t>(SignExtendValue(operand, bits));
    updated = static_cast<uint64_t>(left < right ? left : right);
    break;
  }
  case GuestAtomicOperation::kUnsignedMax:
    updated = old > operand ? old : operand;
    break;
  case GuestAtomicOperation::kUnsignedMin:
    updated = old < operand ? old : operand;
    break;
  case GuestAtomicOperation::kSwap:
    updated = operand;
    break;
  }
  updated &= mask;
  ++memory_epoch_;
  if (updated != old) {
    std::memcpy(reinterpret_cast<void*>(address), &updated, size);
    TouchCodeLocked(address, size);
  }
  *previous = old;
  return true;
}

bool GuestAddressSpace::CompareExchange(uintptr_t address, size_t size,
                                        uint64_t expected, uint64_t desired,
                                        uint64_t* previous) {
  if (previous == nullptr ||
      (size != 1 && size != 2 && size != 4 && size != 8)) {
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!IsReadableLocked(address, size) || !IsWritableLocked(address, size)) {
    return false;
  }
  uint64_t old = 0;
  std::memcpy(&old, reinterpret_cast<const void*>(address), size);
  *previous = old;
  if (old != expected) return true;
  ++memory_epoch_;
  if (old != desired) {
    std::memcpy(reinterpret_cast<void*>(address), &desired, size);
    TouchCodeLocked(address, size);
  }
  return true;
}

bool GuestAddressSpace::CompareExchangePair(
    uintptr_t address, size_t size, uint64_t expected_a, uint64_t expected_b,
    uint64_t desired_a, uint64_t desired_b, uint64_t* previous_a,
    uint64_t* previous_b) {
  if (previous_a == nullptr || previous_b == nullptr ||
      (size != 4 && size != 8)) {
    return false;
  }
  std::unique_lock<std::shared_mutex> lock(mutex_);
  if (!IsReadableLocked(address, size * 2) ||
      !IsWritableLocked(address, size * 2)) {
    return false;
  }
  uint64_t old_a = 0;
  uint64_t old_b = 0;
  std::memcpy(&old_a, reinterpret_cast<const void*>(address), size);
  std::memcpy(&old_b, reinterpret_cast<const void*>(address + size), size);
  *previous_a = old_a;
  *previous_b = old_b;
  if (old_a != expected_a || old_b != expected_b) return true;
  ++memory_epoch_;
  std::memcpy(reinterpret_cast<void*>(address), &desired_a, size);
  std::memcpy(reinterpret_cast<void*>(address + size), &desired_b, size);
  TouchCodeLocked(address, size * 2);
  return true;
}

}  // namespace dexvm::nativevm
