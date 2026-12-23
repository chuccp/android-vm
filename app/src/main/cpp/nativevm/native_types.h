#pragma once

#include <cstdint>
#include <string>

namespace nestvm::nativevm {

inline constexpr uint64_t kExternalThunkBase = 0xdec0d00000000000ULL;
inline constexpr uint64_t kReturnSentinel = 0xdec0dfffffffffffULL;

struct GuestModuleId {
  uint32_t value = 0;
};

struct GuestSymbol {
  GuestModuleId module;
  uint64_t address = 0;
  uint64_t size = 0;
  std::string name;
  bool is_ifunc = false;
};

struct GuestPc {
  uint32_t module_generation = 0;
  uint64_t address = 0;
};

struct GuestNativeBinding {
  GuestPc entry;
  std::string descriptor;
};

}  // namespace nestvm::nativevm
