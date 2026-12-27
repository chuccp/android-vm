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
  // 字段按对齐排序：address/size 在前、module+bool 打包到尾部的 8B 里，
  // 从 32B 缩到 24B（符号表节点数量大，结构体每 8B 都是实打实的常驻）。
  uint64_t address = 0;
  uint64_t size = 0;
  GuestModuleId module;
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
