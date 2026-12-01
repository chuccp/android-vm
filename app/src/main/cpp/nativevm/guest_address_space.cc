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
  void* base = ::mmap(nullptr, size, protection, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (base == MAP_FAILED) {
    if (error != nullptr) *error = "nativevm: mmap failed";
    return nullptr;
  }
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
  ranges_.push_back(
      GuestRange{begin, end, protection, kind, page_size, generation, name});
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

bool GuestAddressSpace::Read(uintptr_t address, void* out, size_t size) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  if (out == nullptr || !IsReadableLocked(address, size)) return false;
  std::memcpy(out, reinterpret_cast<const void*>(address), size);
  return true;
}

bool GuestAddressSpace::Write(uintptr_t address, const void* data, size_t size) {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  if (data == nullptr || !IsWritableLocked(address, size)) return false;
  std::memcpy(reinterpret_cast<void*>(address), data, size);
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

bool GuestAddressSpace::WriteU32(uintptr_t address, uint32_t value) {
  return Write(address, &value, sizeof(value));
}

bool GuestAddressSpace::WriteU64(uintptr_t address, uint64_t value) {
  return Write(address, &value, sizeof(value));
}

}  // namespace dexvm::nativevm
