#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "nativevm/guest_address_space.h"
#include "nativevm/guest_native_types.h"

namespace dexvm::nativevm {

class ElfImage {
 public:
  static std::unique_ptr<ElfImage> Load(
      GuestAddressSpace& address_space,
      const std::vector<uint8_t>& bytes,
      const std::string& guest_path,
      const std::map<std::string, uint64_t>& external_symbols,
      uint32_t generation,
      std::string* error);

  bool has_symbol(const std::string& name) const;
  GuestSymbol FindSymbol(const std::string& name) const;
  const std::map<std::string, GuestSymbol>& symbols() const { return symbols_; }

  const std::string& guest_path() const { return guest_path_; }
  const std::vector<std::string>& needed() const { return needed_; }
  const std::vector<uint64_t>& initializers() const { return initializers_; }
  uintptr_t base() const { return base_; }
  uintptr_t load_bias() const { return load_bias_; }
  size_t mapped_size() const { return mapped_size_; }
  uint32_t generation() const { return generation_; }
  size_t external_symbol_count() const { return external_symbol_count_; }

 private:
  ElfImage() = default;

  std::string guest_path_;
  std::vector<std::string> needed_;
  std::vector<uint64_t> initializers_;
  std::map<std::string, GuestSymbol> symbols_;
  uintptr_t base_ = 0;
  uintptr_t load_bias_ = 0;
  size_t mapped_size_ = 0;
  uint32_t generation_ = 0;
  size_t external_symbol_count_ = 0;
};

}  // namespace dexvm::nativevm
