#pragma once

#include <cstdint>
#include <string>

namespace nestvm::nativevm {

// 兼容外部符号（libc/libm/liblog/JNI/GL 等）的地址空间起点。移动端运行时
// 会把它改到平台 libc 映射的代码段内，使 dlsym 返回的地址、/proc/self/maps
// 与内存可读性保持一致；宿主单元测试无平台库时保留占位地址。
inline uint64_t g_external_thunk_base = 0xdec0d00000000000ULL;
inline constexpr uint64_t kExternalTokenSpan = 0x40000;
inline constexpr uint64_t kReturnSentinel = 0xdec0dfffffffffffULL;

inline bool IsExternalThunkAddress(uint64_t address) {
  return address >= g_external_thunk_base &&
         address < g_external_thunk_base + kExternalTokenSpan;
}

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
