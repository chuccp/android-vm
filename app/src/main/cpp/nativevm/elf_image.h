#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nativevm/vm_address_space.h"
#include "nativevm/native_types.h"
#include "core/vm_types.h"

namespace nestvm::nativevm {

// 透明哈希：允许用 std::string_view 直接查 std::string 键，无需在重定位
// 热路径上为每个符号名构造临时 std::string。
struct TransparentStringHash {
  using is_transparent = void;
  size_t operator()(std::string_view value) const noexcept {
    return std::hash<std::string_view>{}(value);
  }
  size_t operator()(const std::string& value) const noexcept {
    return std::hash<std::string_view>{}(value);
  }
  size_t operator()(const char* value) const noexcept {
    return std::hash<std::string_view>{}(value);
  }
  size_t operator()(const nestvm::runtime::VmString& value) const noexcept {
    return std::hash<std::string_view>{}(value.view());
  }
};
// 符号名改为 16B 的 VmString（进程级去重池，dex/ELF 符号共用），
// 相比 std::string 键去掉 16B/节点的键体与每条独立堆字符串。
using GuestSymbolMap = std::unordered_map<nestvm::runtime::VmString, GuestSymbol,
                                         TransparentStringHash,
                                         std::equal_to<>>;

struct GuestProgramHeader {
  uint32_t type = 0;
  uint32_t flags = 0;
  uint64_t offset = 0;
  uint64_t vaddr = 0;
  uint64_t paddr = 0;
  uint64_t filesz = 0;
  uint64_t memsz = 0;
  uint64_t align = 0;
};

struct GuestIfuncRelocation {
  uint64_t target = 0;
  uint64_t resolver = 0;
};

struct GuestTlsdescRelocation {
  uint64_t target = 0;
  uint32_t module_id = 0;
  uint64_t offset = 0;
};

struct GuestTlsSegment {
  uint64_t vaddr = 0;
  uint64_t filesz = 0;
  uint64_t memsz = 0;
  uint64_t align = 0;
};

class ElfImage {
 public:
  using TlsOffsetAllocator =
      std::function<uint64_t(uint64_t size, uint64_t alignment)>;
  // 外部符号解析回调：按 ELF 符号名（可能带 @/@@ 版本后缀）查询地址与
  // STT_GNU_IFUNC 标记。避免 NativeRuntime 每次 load 都复制全量符号表。
  using ExternalSymbolResolver =
      std::function<bool(std::string_view name, uint64_t* address,
                         bool* is_ifunc)>;

  static std::unique_ptr<ElfImage> Load(
      GuestAddressSpace& address_space,
      const std::vector<uint8_t>& bytes,
      const std::string& guest_path,
      const std::map<std::string, uint64_t, std::less<>>& external_symbols,
      uint32_t generation,
      std::string* error,
      const std::set<std::string>& external_ifunc_symbols = {},
      TlsOffsetAllocator tls_offset_allocator = {},
      bool allow_unresolved_symbols = false,
      // 可选：宿主侧真实 ELF 文件路径。命中且字节数一致时，PT_LOAD 的文件
      // 部分直接用 MAP_PRIVATE 文件映射承接（按需缺页 + 写时 COW），不再把
      // 整库（含从未执行的代码页）提前拷进匿名脏页。
      const std::string* host_image_path = nullptr);

  static std::unique_ptr<ElfImage> LoadWithResolver(
      GuestAddressSpace& address_space,
      const std::vector<uint8_t>& bytes,
      const std::string& guest_path,
      ExternalSymbolResolver resolver,
      uint32_t generation,
      std::string* error,
      TlsOffsetAllocator tls_offset_allocator = {},
      bool allow_unresolved_symbols = false,
      const std::string* host_image_path = nullptr);

  bool ResolvePendingRelocations(
      GuestAddressSpace& address_space,
      const std::map<std::string, uint64_t, std::less<>>& external_symbols,
      std::string* error);

  static bool ReadDependencies(const std::vector<uint8_t>& bytes,
                               std::vector<std::string>* dependencies,
                               std::string* error);

  bool has_symbol(const std::string& name) const;
  GuestSymbol FindSymbol(const std::string& name) const;
  const GuestSymbolMap& symbols() const { return symbols_; }
  // 部分加固库在 init_array 构造器里原地解密 .dynstr/.dynsym（如网易
  // libnesec 的符号加密壳）。AOSP dlopen 在构造器之后才 dlsym JNI_OnLoad/
  // Java_*，因此在构造器执行后从 guest 内存重读符号名并刷新导出表。
  bool RefreshSymbolsFromMemory(GuestAddressSpace& address_space);
  // 试点原生直执行：按 PT_LOAD 的 PF_R/W/X 重新设置各页宿主权限
  // （代码页 RX、只读数据 R、可写数据 RW），拒绝同一页同时可写可执行。
  // 必须在重定位与初始化完成后调用；之后 JIT 仍可读代码页并继续执行。
  bool ApplyFinalProtections(GuestAddressSpace& address_space,
                             std::string* error) const;
  // 只投影 guest 可见的 PT_LOAD 页权限（不改宿主页保护），供解释器/JIT-only
  // 模块在 /proc/self/maps 中保持真实加载器布局。
  bool ApplyVisibleProtections(GuestAddressSpace& address_space,
                               std::string* error) const;
  // 混合直执行细粒度页启用：只把 [begin,end) 覆盖的工作页从文件/匿名 RW 映射
  // 快照成同地址匿名 RX（每页 4KB COW，避免整个 32MB 库复制成匿名 RSS）；
  // 要求每个页都落在唯一可执行 PT_LOAD 中且不与其他可写段共享。
  bool ApplyExecutablePages(uintptr_t begin, uintptr_t end,
                            GuestAddressSpace& address_space,
                            std::string* error) const;
  uint64_t dynstr_addr() const { return dynstr_addr_; }
  uint64_t dynstr_size() const { return dynstr_size_; }

  const std::string& guest_path() const { return guest_path_; }
  const std::string& soname() const { return soname_; }
  const std::vector<std::string>& needed() const { return needed_; }
  const std::vector<uint64_t>& initializers() const { return initializers_; }
  const std::vector<uint64_t>& finalizers() const { return finalizers_; }
  const std::vector<GuestTlsdescRelocation>& tlsdesc_relocations() const {
    return tlsdesc_relocations_;
  }
  const GuestTlsSegment& tls_segment() const { return tls_segment_; }
  uint64_t tls_offset() const { return tls_offset_; }
  const std::vector<GuestProgramHeader>& program_headers() const {
    return program_headers_;
  }
  const std::vector<GuestIfuncRelocation>& ifunc_relocations() const {
    return ifunc_relocations_;
  }
  const std::map<std::string, std::string>& versioned_symbols() const;
  uintptr_t base() const { return base_; }
  uintptr_t load_bias() const { return load_bias_; }
  size_t mapped_size() const { return mapped_size_; }
  uint32_t generation() const { return generation_; }
  size_t external_symbol_count() const { return external_symbol_count_; }

 private:
  ElfImage() = default;

  struct PendingRelocation {
    uintptr_t target = 0;
    std::string symbol;
    std::string version;
    int64_t addend = 0;
    bool hidden_version = false;
  };

  std::string guest_path_;
  std::string soname_;
  std::vector<std::string> needed_;
  std::vector<uint64_t> initializers_;
  std::vector<uint64_t> finalizers_;
  std::vector<GuestTlsdescRelocation> tlsdesc_relocations_;
  GuestTlsSegment tls_segment_;
  uint64_t tls_offset_ = 0;
  std::vector<GuestProgramHeader> program_headers_;
  std::vector<GuestIfuncRelocation> ifunc_relocations_;
  // versioned_symbols_ 仅在诊断/测试读取时按紧凑 blob 懒解析，避免每个动态
  // 库加载时都构建一棵 std::map<string,string>。
  mutable std::map<std::string, std::string> versioned_symbols_;
  mutable bool versioned_symbols_ready_ = false;
  std::string versioned_symbols_blob_;
  GuestSymbolMap symbols_;
  uint64_t dynsym_addr_ = 0;
  uint64_t dynsym_size_ = 0;
  uint64_t dynsym_entsize_ = 0;
  uint64_t dynstr_addr_ = 0;
  uint64_t dynstr_size_ = 0;
  uintptr_t base_ = 0;
  uintptr_t load_bias_ = 0;
  size_t mapped_size_ = 0;
  uint32_t generation_ = 0;
  size_t external_symbol_count_ = 0;
  std::vector<PendingRelocation> pending_relocations_;
};

}  // namespace nestvm::nativevm
