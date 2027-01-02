#include "nativevm/native_runtime.h"
#include "nativevm/direct_guest_auto.h"
#include "runtime_lib/diag_log.h"
#include "nativevm/a64_cpu.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <ctype.h>
#include <unistd.h>
#endif

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "nativevm/library_paths.h"

namespace nestvm::nativevm {
namespace {
std::atomic<NativeRuntime*> g_direct_stub_owner{nullptr};
}
extern "C" void NestVmSetDirectStubOwner(NativeRuntime* owner) {
  g_direct_stub_owner.store(owner, std::memory_order_release);
}
extern "C" uint64_t NestVmResolveDirectExternalStub(uint64_t token) {
  if (!IsExternalThunkAddress(token)) return 0;
  NativeRuntime* owner = g_direct_stub_owner.load(std::memory_order_acquire);
  if (owner == nullptr) return 0;
  return owner->EnsureExternalGuestStub(token);
}
constexpr size_t kNonDirectBloomBits = 1u << 20;
alignas(64) std::atomic<uint64_t> g_non_direct_page_bloom[kNonDirectBloomBits / 64];
void NoteNonDirectBloomPage(uint64_t page) {
  const uint64_t h = page * 0x9E3779B97F4A7C15ull;
  const uint32_t idx = static_cast<uint32_t>((h >> 44) & (kNonDirectBloomBits - 1));
  g_non_direct_page_bloom[idx >> 6].fetch_or(1ull << (idx & 63),
                                             std::memory_order_relaxed);
}
bool MaybeNonDirectBloomPage(uint64_t page) {
  const uint64_t h = page * 0x9E3779B97F4A7C15ull;
  const uint32_t idx = static_cast<uint32_t>((h >> 44) & (kNonDirectBloomBits - 1));
  return (g_non_direct_page_bloom[idx >> 6].load(std::memory_order_relaxed) >>
          (idx & 63)) & 1ull;
}
extern "C" uint64_t NestVmRewriteDirectGuestCodePointer(uint64_t value) {
  if (value < 0x10000) return value;
  NativeRuntime* owner = g_direct_stub_owner.load(std::memory_order_acquire);
  if (owner == nullptr) return value;
  return owner->RewriteDirectGuestCodePointer(value);
}
extern "C" uint64_t NestVmResolveDirectGuestCallStub(uint64_t stub) {
  if (stub < 0x10000) return 0;
  NativeRuntime* owner = g_direct_stub_owner.load(std::memory_order_acquire);
  if (owner == nullptr) return 0;
  return owner->ResolveDirectGuestCallStub(stub);
}

extern uint64_t g_debug_nojit_begin;
extern uint64_t g_debug_watch_lo;
extern uint64_t g_debug_watch_hi;
extern uint64_t g_debug_nojit_end;
extern uint64_t g_probe_gray_raster;
extern uint64_t g_probe_map_scale;
extern uint64_t g_probe_map_affine;
extern uint64_t g_probe_map_trans;
}

#include <sys/mman.h>

extern "C" void NestVmDirectCompatBridge();
extern "C" void NestVmDirectGuestCallBridge();

namespace nestvm::nativevm {

bool IsPlatformLibraryDependency(const std::string &name) {
  // Keep aligned with the device public.libraries manifest collected by
  // tools/native_abi_audit.sh. Platform dependency resolution only proves that
  // the library name is allowed; its API symbols still need a guest fallback.
  static const std::set<std::string> kPlatformLibraries = {
      "ld-android.so",
      "libaaudio.so",
      "libamidi.so",
      "libandroid.so",
      "libart.so",
      "libart-compiler.so",
      "libbinder_ndk.so",
      "libc.so",
      "libcamera2ndk.so",
      "libclang_rt.hwasan-aarch64-android.so",
      "libdl.so",
      "libEGL.so",
      "libGLESv1_CM.so",
      "libGLESv2.so",
      "libGLESv3.so",
      "libicu.so",
      "libicui18n.so",
      "libicuuc.so",
      "libjnigraphics.so",
      "liblog.so",
      "libmediandk.so",
      "libm.so",
      "libnativehelper.so",
      "libnativewindow.so",
      "libneuralnetworks.so",
      "libOpenMAXAL.so",
      "libOpenSLES.so",
      "libRS.so",
      "libstdc++.so",
      "libsync.so",
      "libvulkan.so",
      "libwebviewchromium_plat_support.so",
      "libz.so",
  };
  return kPlatformLibraries.find(name) != kPlatformLibraries.end();
}

bool PathMatchesLibrary(const std::string &candidate, const std::string &name) {
  if (candidate == name)
    return true;
  if (candidate.size() <= name.size() ||
      candidate.compare(candidate.size() - name.size(), name.size(), name) !=
          0) {
    return false;
  }
  return candidate[candidate.size() - name.size() - 1] == '/';
}

std::vector<uint64_t>
NativeRuntime::DlopenModuleScope(uint64_t root_base) const {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  std::vector<uint64_t> scope;
  std::set<uint64_t> visited;
  std::deque<uint64_t> pending;
  if (root_base != 0)
    pending.push_back(root_base);
  while (!pending.empty()) {
    const uint64_t base = pending.front();
    pending.pop_front();
    if (!visited.insert(base).second)
      continue;
    const auto module = std::find_if(
        modules_.begin(), modules_.end(),
        [&](const auto &candidate) { return candidate->base() == base; });
    if (module == modules_.end())
      continue;
    scope.push_back(base);
    for (const std::string &needed : (*module)->needed()) {
      if (IsPlatformLibraryDependency(needed))
        continue;
      const auto dependency = std::find_if(
          modules_.begin(), modules_.end(), [&](const auto &candidate) {
            return candidate->soname() == needed ||
                   PathMatchesLibrary(candidate->guest_path(), needed);
          });
      if (dependency != modules_.end()) {
        pending.push_back((*dependency)->base());
      }
    }
  }
  return scope;
}

uint64_t NativeRuntime::ProjectPlatformLibrary(const std::string& guest_path,
                                               uint64_t* exec_base_out) {
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    auto found = platform_library_bases_.find(guest_path);
    if (found != platform_library_bases_.end()) {
      if (exec_base_out != nullptr) {
        auto exec_found = platform_library_exec_bases_.find(guest_path);
        *exec_base_out = exec_found != platform_library_exec_bases_.end()
                             ? exec_found->second
                             : 0;
      }
      return found->second;
    }
  }
  const int fd = ::open(guest_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return 0;
  struct stat st {};
  if (::fstat(fd, &st) != 0 || st.st_size < 64) {
    ::close(fd);
    return 0;
  }
  struct LoadSegment {
    uint64_t offset = 0;
    uint64_t vaddr = 0;
    uint64_t filesz = 0;
    uint64_t memsz = 0;
    uint32_t flags = 0;
  };
  std::vector<LoadSegment> loads;
  uint64_t relro_start = 0;
  uint64_t relro_end = 0;
  {
    struct Elf64Header {
      unsigned char ident[16];
      uint16_t type;
      uint16_t machine;
      uint32_t version;
      uint64_t entry;
      uint64_t phoff;
      uint64_t shoff;
      uint32_t flags;
      uint16_t ehsize;
      uint16_t phentsize;
      uint16_t phnum;
      uint16_t shentsize;
      uint16_t shnum;
      uint16_t shstrndx;
    };
    struct Elf64ProgramHeader {
      uint32_t type;
      uint32_t flags;
      uint64_t offset;
      uint64_t vaddr;
      uint64_t paddr;
      uint64_t filesz;
      uint64_t memsz;
      uint64_t align;
    };
    Elf64Header header {};
    if (::pread(fd, &header, sizeof(header), 0) !=
            static_cast<ssize_t>(sizeof(header)) ||
        std::memcmp(header.ident, "\x7f" "ELF", 4) != 0 ||
        header.ident[4] != 2 || header.ident[5] != 1 ||
        header.machine != 183 || header.phentsize != sizeof(Elf64ProgramHeader) ||
        header.phnum == 0 || header.phnum > 64) {
      ::close(fd);
      return 0;
    }
    std::vector<Elf64ProgramHeader> phdrs(header.phnum);
    const size_t ph_bytes =
        static_cast<size_t>(header.phnum) * sizeof(Elf64ProgramHeader);
    if (::pread(fd, phdrs.data(), ph_bytes,
                static_cast<off_t>(header.phoff)) !=
        static_cast<ssize_t>(ph_bytes)) {
      ::close(fd);
      return 0;
    }
    for (const auto& ph : phdrs) {
      if (ph.type == 1 && ph.memsz != 0) {
        LoadSegment load;
        load.offset = ph.offset;
        load.vaddr = ph.vaddr;
        load.filesz = ph.filesz;
        load.memsz = ph.memsz;
        load.flags = ph.flags;
        loads.push_back(load);
      } else if (ph.type == 0x6474e552 /* PT_GNU_RELRO */) {
        relro_start = ph.vaddr;
        relro_end = ph.vaddr + ph.memsz;
      }
    }
  }
  if (loads.empty()) {
    ::close(fd);
    return 0;
  }
  const size_t page = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  const auto align_down = [page](uint64_t value) {
    return value & ~static_cast<uint64_t>(page - 1);
  };
  const auto align_up = [page](uint64_t value) {
    return (value + page - 1) & ~static_cast<uint64_t>(page - 1);
  };
  uint64_t min_vaddr = UINT64_MAX;
  uint64_t max_end = 0;
  for (const auto& load : loads) {
    min_vaddr = std::min(min_vaddr, align_down(load.vaddr));
    max_end = std::max(max_end, align_up(load.vaddr + load.memsz));
  }
  if (min_vaddr >= max_end) {
    ::close(fd);
    return 0;
  }
  const uint64_t span = max_end - min_vaddr;
  void* reservation =
      ::mmap(nullptr, static_cast<size_t>(span), PROT_NONE,
             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (reservation == MAP_FAILED) {
    ::close(fd);
    return 0;
  }
  const uintptr_t base = reinterpret_cast<uintptr_t>(reservation);
  struct ProjectedRange {
    uintptr_t begin = 0;
    size_t size = 0;
    int protection = 0;
    uint64_t file_offset = 0;
    bool file_backed = true;
    std::string label;
  };
  std::vector<ProjectedRange> ranges;
  bool ok = true;
  uint64_t exec_base = 0;
  for (const auto& load : loads) {
    const int prot = ((load.flags & 4) ? PROT_READ : 0) |
                     ((load.flags & 2) ? (PROT_READ | PROT_WRITE) : 0) |
                     ((load.flags & 1) ? (PROT_READ | PROT_EXEC) : 0);
    const uint64_t seg_begin =
        align_down(load.vaddr - min_vaddr);
    const uint64_t seg_end =
        align_up(load.vaddr - min_vaddr + load.memsz);
    const uint64_t file_page_off = align_down(load.offset);
    const uint64_t page_delta = load.offset - file_page_off;
    const uint64_t file_begin =
        align_down(load.vaddr - min_vaddr - page_delta);
    uint64_t file_len = align_up(page_delta + load.filesz);
    if (file_begin + file_len > seg_end) file_len = seg_end - file_begin;
    const uint64_t map_len = seg_end - file_begin;
    if (map_len == 0) continue;
    int map_prot = prot;
    // GNU_RELRO 区间由加载器在重定位后降为只读，map 时直接给只读权限，
    // 同时避免后续需要协调写入。
    if (relro_end > relro_start && load.vaddr < relro_end &&
        load.vaddr + load.memsz > relro_start) {
      // 对完全落在 RELRO 中的页按 RELRO 处理；跨越边界的则仍按段权限映射。
      const uint64_t relro_begin = align_down(relro_start - min_vaddr);
      const uint64_t relro_finish = align_up(relro_end - min_vaddr);
      if (file_begin >= relro_begin && file_begin + map_len <= relro_finish) {
        map_prot = (prot & ~(PROT_WRITE | PROT_EXEC)) | PROT_READ;
      }
    }
    if (map_prot == 0) map_prot = PROT_READ;
    if (load.flags & 1) {
      if (exec_base == 0) exec_base = base + file_begin;
    }
    if (file_len != 0) {
      void* mapped = ::mmap(reinterpret_cast<void*>(base + file_begin),
                            static_cast<size_t>(file_len), map_prot,
                            MAP_PRIVATE | MAP_FIXED, fd,
                            static_cast<off_t>(file_page_off));
      if (mapped == MAP_FAILED) {
        ok = false;
        break;
      }
      ProjectedRange r;
      r.begin = base + file_begin;
      r.size = static_cast<size_t>(file_len);
      r.protection = map_prot;
      r.file_offset = file_page_off;
      r.file_backed = true;
      r.label = guest_path;
      ranges.push_back(std::move(r));
    }
    const uint64_t anon_begin = file_begin + file_len;
    if (anon_begin < seg_end) {
      void* mapped = ::mmap(reinterpret_cast<void*>(base + anon_begin),
                            static_cast<size_t>(seg_end - anon_begin), prot,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
      if (mapped == MAP_FAILED) {
        ok = false;
        break;
      }
      ProjectedRange r;
      r.begin = base + anon_begin;
      r.size = static_cast<size_t>(seg_end - anon_begin);
      r.protection = prot;
      r.file_offset = 0;
      r.file_backed = false;
      r.label = "[anon:.bss]";
      ranges.push_back(std::move(r));
    }
  }
  if (!ok) {
    ::munmap(reservation, static_cast<size_t>(span));
    ::close(fd);
    return 0;
  }
  // 释放段间空洞，保持与真实加载器一致的无 VMA 间隙。
  uintptr_t cursor = base;
  for (const auto& r : ranges) {
    if (r.begin > cursor) {
      ::munmap(reinterpret_cast<void*>(cursor),
               static_cast<size_t>(r.begin - cursor));
    }
    cursor = r.begin + r.size;
  }
  if (cursor < base + span) {
    ::munmap(reinterpret_cast<void*>(cursor),
             static_cast<size_t>(base + span - cursor));
  }
  const uint32_t dev_major =
      static_cast<uint32_t>((st.st_dev >> 8) & 0xfff);
  const uint32_t dev_minor = static_cast<uint32_t>(
      (st.st_dev & 0xff) | ((st.st_dev >> 12) & 0xfff00));
  bool register_ok = true;
  for (const auto& r : ranges) {
    std::string adopt_error;
    if (!address_space_.Adopt(reinterpret_cast<void*>(r.begin), r.size,
                              r.protection, r.label, &adopt_error,
                              GuestMemoryKind::kGeneric, 1, page,
                              r.file_offset, r.file_backed, r.file_backed,
                              dev_major, dev_minor,
                              static_cast<uint64_t>(st.st_ino))) {
      register_ok = false;
      break;
    }
  }
  ::close(fd);
  if (!register_ok) {
    return 0;
  }
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    platform_library_bases_[guest_path] = base;
    platform_library_exec_bases_[guest_path] = exec_base;
  }
  if (exec_base_out != nullptr) *exec_base_out = exec_base;
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmPlatformMap",
                      "path=%s base=0x%llx exec=0x%llx span=0x%llx",
                      guest_path.c_str(), (unsigned long long)base,
                      (unsigned long long)exec_base,
                      (unsigned long long)span);
#endif
  return base;
}

uint64_t NativeRuntime::ResolveDlopen(uint64_t path_address, int flags) {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  constexpr int kRtldGlobal = 0x100;
  dl_error_ = 0;
  const std::string path = path_address == 0 ? std::string() : [&] {
    const uint64_t length = GuestCStringLength(path_address);
    std::string value(length, '\0');
    if (length != 0) {
      address_space_.Read(path_address, value.data(), length);
    }
    return value;
  }();
  if (path.empty()) {
#if defined(__ANDROID__)
#endif
    return 1;
  }
#if defined(__ANDROID__)
  {
    char mtrace[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.mtrace", mtrace) > 0 && mtrace[0] == '1') {
      __android_log_print(ANDROID_LOG_INFO, "NestVmDlopenDiag",
                          "tid=%d dlopen path=%s flags=0x%x", (int)::gettid(),
                          path.c_str(), flags);
    }
  }
#endif
  auto existing_handle = dl_handles_.find(path);
  if (existing_handle != dl_handles_.end()) {
    dl_handle_refs_[existing_handle->second]++;
    if ((flags & kRtldGlobal) != 0) {
      auto module = dl_handle_modules_.find(existing_handle->second);
      if (module != dl_handle_modules_.end()) {
        for (uint64_t base : DlopenModuleScope(module->second)) {
          dl_global_modules_.insert(base);
        }
      }
    }
    return existing_handle->second;
  }
  if (IsPlatformLibraryDependency(path)) {
    const uint64_t handle = next_dl_handle_++;
    dl_handles_[path] = handle;
    dl_handle_refs_[handle] = 1;
    dl_platform_handles_.insert(handle);
    // AOSP 中平台库同样映射在进程地址空间内并出现在 /proc/self/maps。
    // VM 的系统库由宿主桥接提供，这里登记同路径的只读投影区间，保持 maps
    // 语义一致（加载器会扫描 maps 定位平台库路径）。
    const bool bionic =
        path == "libc.so" || path == "libm.so" || path == "libdl.so";
    const bool art =
        path == "libart.so" || path == "libart-compiler.so";
    const std::string projected =
        (bionic ? "/apex/com.android.runtime/lib64/bionic/"
                : art ? "/apex/com.android.art/lib64/"
                      : "/system/lib64/") +
        path;
    if (ProjectPlatformLibrary(projected, nullptr) == 0) {
      // 宿主缺少对应平台库文件（例如单测环境）时退回一页只读占位。
      std::string reserve_error;
      address_space_.Reserve(0x1000, PROT_READ, projected, &reserve_error,
                             GuestMemoryKind::kGeneric, 1);
    }
#if defined(__ANDROID__)
#endif
    return handle;
  }
  std::set<uint64_t> bases_before_load;
  for (const auto &module : modules_)
    bases_before_load.insert(module->base());
  bool loaded_by_dlopen = false;
  auto loaded =
      std::find_if(modules_.begin(), modules_.end(), [&](const auto &module) {
        const std::string &candidate = module->guest_path();
        return module->soname() == path || candidate == path ||
               (candidate.size() > path.size() &&
                candidate.compare(candidate.size() - path.size(), path.size(),
                                  path) == 0 &&
                candidate[candidate.size() - path.size() - 1] == '/');
      });
  if (loaded == modules_.end()) {
    if (guest_library_resolver_) {
      std::vector<uint8_t> elf;
      std::string resolver_error;
      if (!guest_library_resolver_(path, &elf, &resolver_error) ||
          elf.empty()) {
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_INFO, "NestVmDlopen", "dlopen fail path=%s err=%s",
                            path.c_str(), resolver_error.c_str());
#endif
        dl_error_ = AllocateGuestString(
            "nativevm: Guest library is not loaded: " + path +
                (resolver_error.empty() ? std::string()
                                        : ": " + resolver_error),
            nullptr);
        return 0;
      }
      NativeLoadResult result =
          LoadWithDependencies(elf, path, guest_library_resolver_, true);
      if (!result.ok) {
        dl_error_ = AllocateGuestString(result.error.empty()
                                            ? "nativevm: Guest dlopen failed"
                                            : result.error,
                                        nullptr);
        return 0;
      }
      loaded_by_dlopen = true;
    } else if (!guest_library_loader_) {
      dl_error_ = AllocateGuestString(
          "nativevm: Guest library is not loaded: " + path, nullptr);
      return 0;
    } else {
      NativeLoadResult result = guest_library_loader_(path);
      if (!result.ok) {
        dl_error_ = AllocateGuestString(result.error.empty()
                                            ? "nativevm: Guest dlopen failed"
                                            : result.error,
                                        nullptr);
        return 0;
      }
      loaded_by_dlopen = true;
    }
    loaded =
        std::find_if(modules_.begin(), modules_.end(), [&](const auto &module) {
          const std::string &candidate = module->guest_path();
          return module->soname() == path || candidate == path ||
                 (candidate.size() > path.size() &&
                  candidate.compare(candidate.size() - path.size(), path.size(),
                                    path) == 0 &&
                  candidate[candidate.size() - path.size() - 1] == '/');
        });
  }
  if (loaded == modules_.end()) {
    dl_error_ = AllocateGuestString(
        "nativevm: Guest dlopen did not register a module: " + path, nullptr);
    return 0;
  }
  uint64_t handle = next_dl_handle_++;
  dl_handles_[path] = handle;
  dl_handle_modules_[handle] = (*loaded)->base();
#if defined(__ANDROID__)
#endif
  dl_handle_refs_[handle] = 1;
  const std::vector<uint64_t> scope = DlopenModuleScope((*loaded)->base());
  for (uint64_t base : scope) {
    if ((flags & kRtldGlobal) != 0) {
      dl_global_modules_.insert(base);
    } else if (bases_before_load.find(base) == bases_before_load.end()) {
      dl_global_modules_.erase(base);
    }
  }
  if (loaded_by_dlopen)
    dl_owned_modules_.insert((*loaded)->base());
  return handle;
}

uint64_t NativeRuntime::ResolveDlsym(uint64_t handle, uint64_t name_address) {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  dl_error_ = 0;
  if (name_address == 0) {
    dl_error_ = AllocateGuestString("nativevm: dlsym null symbol", nullptr);
    return 0;
  }
  const uint64_t length = GuestCStringLength(name_address);
  std::string name(length, '\0');
  if (length != 0)
    address_space_.Read(name_address, name.data(), length);
#if defined(__ANDROID__)
  {
    char mtrace[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.mtrace", mtrace) > 0 && mtrace[0] == '1') {
      __android_log_print(ANDROID_LOG_INFO, "NestVmDlopenDiag",
                          "tid=%d dlsym handle=%llu name=%s", (int)::gettid(),
                          (unsigned long long)handle, name.c_str());
    }
  }
#endif
  if (handle != 0 && handle != 1) {
    if (dl_platform_handles_.find(handle) != dl_platform_handles_.end()) {
      uint64_t external = 0;
      if (FindExternalSymbol(name, &external)) return external;
      dl_error_ = AllocateGuestString(
          "nativevm: Guest symbol not found: " + name, nullptr);
      return 0;
    }
    auto module_entry = dl_handle_modules_.find(handle);
    const uint64_t module_base =
        module_entry == dl_handle_modules_.end() ? 0 : module_entry->second;
    if (module_base == 0) {
      dl_error_ =
          AllocateGuestString("nativevm: invalid Guest dlopen handle", nullptr);
      return 0;
    }
    for (uint64_t base : DlopenModuleScope(module_base)) {
      for (const auto &module : modules_) {
        if (module->base() != base)
          continue;
        GuestSymbol symbol = module->FindSymbol(name);
        if (symbol.address != 0) return symbol.address;
        break;
      }
    }
  } else {
    // RTLD_DEFAULT/RTLD_NEXT：平台兼容库（libc/libm/libz 等）属于系统
    // 全局符号组，优先级高于后加载并设为 GLOBAL 的 App 模块。否则像
    // 某些运行时 dlsym("inflate") 的库可能拿到其它模块的符号
    // 自带的同名 zlib 实现，与 compat zlib 的 state 哨兵不兼容而崩溃。
    uint64_t platform_symbol = 0;
    if (FindExternalSymbol(name, &platform_symbol)) return platform_symbol;
    for (const auto &module : modules_) {
      if (dl_global_modules_.find(module->base()) == dl_global_modules_.end()) {
        continue;
      }
      GuestSymbol symbol = module->FindSymbol(name);
      if (symbol.address != 0) return symbol.address;
    }
  }
  uint64_t external = 0;
  if (FindExternalSymbol(name, &external)) return external;
  dl_error_ =
      AllocateGuestString("nativevm: Guest symbol not found: " + name, nullptr);
  return 0;
}

int NativeRuntime::ResolveDlclose(uint64_t handle, A64Cpu &cpu,
                                  std::string *error) {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  dl_error_ = 0;
  if (handle == 0 || handle == 1)
    return 0;
  auto reference = dl_handle_refs_.find(handle);
  if (dl_platform_handles_.find(handle) != dl_platform_handles_.end()) {
    if (reference == dl_handle_refs_.end())
      return 0;
    if (--reference->second != 0)
      return 0;
    dl_handle_refs_.erase(reference);
    dl_platform_handles_.erase(handle);
    for (auto it = dl_handles_.begin(); it != dl_handles_.end();) {
      it = it->second == handle ? dl_handles_.erase(it) : std::next(it);
    }
    return 0;
  }
  auto module = dl_handle_modules_.find(handle);
  if (reference == dl_handle_refs_.end() ||
      module == dl_handle_modules_.end()) {
    if (error != nullptr)
      *error = "nativevm: invalid Guest dlopen handle";
    return 0;
  }
  if (--reference->second != 0)
    return 0;
  const uint64_t module_base = module->second;
  const bool owned = dl_owned_modules_.erase(module_base) != 0;
  dl_global_modules_.erase(module_base);
  dl_handle_modules_.erase(module);
  dl_handle_refs_.erase(reference);
  for (auto it = dl_handles_.begin(); it != dl_handles_.end();) {
    if (it->second == handle) {
      it = dl_handles_.erase(it);
    } else {
      ++it;
    }
  }
  if (!owned)
    return 0;
  auto module_image = std::find_if(
      modules_.begin(), modules_.end(),
      [&](const auto &candidate) { return candidate->base() == module_base; });
  if (module_image == modules_.end())
    return EBUSY;
  for (uint64_t finalizer : (*module_image)->finalizers()) {
    A64CallResult result = cpu.CallNested(finalizer, {});
    if (!result.ok) {
      if (error != nullptr) {
        *error = "nativevm: Guest module finalizer failed: " + result.error;
      }
      return EBUSY;
    }
  }
  const uint32_t generation = (*module_image)->generation();
  if (!UnloadGuestLibrary(module_base, error))
    return EBUSY;
  threads_->UnregisterTlsModule(generation);
  for (auto entry = tlsdesc_entries_.begin();
       entry != tlsdesc_entries_.end();) {
    if (entry->second.module_id == generation) {
      entry = tlsdesc_entries_.erase(entry);
    } else {
      ++entry;
    }
  }
  return 0;
}

bool NativeRuntime::UnloadGuestLibrary(uint64_t module_base,
                                       std::string *error) {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  auto module = std::find_if(
      modules_.begin(), modules_.end(),
      [&](const auto &candidate) { return candidate->base() == module_base; });
  if (module == modules_.end()) {
    if (error != nullptr)
      *error = "nativevm: unload module not found";
    return false;
  }
  GuestSymbol on_unload = (*module)->FindSymbol("JNI_OnUnload");
  if (on_unload.address != 0) {
    NativeCallResult callback =
        CallInternal(on_unload.address, {guest_java_vm_, 0});
    if (!callback.ok) {
      if (error != nullptr) {
        *error = "nativevm: JNI_OnUnload failed: " + callback.error;
      }
      return false;
    }
  }
  const std::string &path = (*module)->guest_path();
  const std::string &soname = (*module)->soname();
  for (const auto &candidate : modules_) {
    if (candidate.get() == module->get())
      continue;
    for (const std::string &needed : candidate->needed()) {
      if (needed == path || (!soname.empty() && needed == soname) ||
          PathMatchesLibrary(path, needed)) {
        if (error != nullptr) {
          *error = "nativevm: Guest module is still referenced by " +
                   candidate->guest_path();
        }
        return false;
      }
    }
  }
  const uint32_t generation = (*module)->generation();
  const size_t mapped_size = (*module)->mapped_size();
  if (!address_space_.Unmap(module_base, mapped_size, error))
    return false;
  for (auto it = exports_.begin(); it != exports_.end();) {
    if (it->second != nullptr && it->second->module.value == generation) {
      it = exports_.erase(it);
    } else {
      ++it;
    }
  }
  path_strings_.erase(module_base);
  dl_phdr_infos_.erase(module_base);
  UnregisterDirectGuestModule(module_base);
  modules_.erase(module);
  return true;
}

int64_t NativeRuntime::ResolveDlIterate(uint64_t callback, uint64_t data,
                                        A64Cpu &cpu, std::string *error) {
#if defined(__ANDROID__)
#endif
  if (callback == 0) {
    if (error != nullptr)
      *error = "nativevm: dl_iterate_phdr null callback";
    return -1;
  }
  for (const auto &module : modules_) {
    uint64_t info_address = dl_phdr_infos_[module->base()];
    if (info_address == 0) {
      const uint64_t phdr_size =
          module->program_headers().size() * sizeof(GuestProgramHeader);
      info_address = AllocateGuest(64 + phdr_size, 8, error);
      if (info_address == 0)
        return -1;
      const uint64_t phdr_address = info_address + 64;
      for (size_t index = 0; index < module->program_headers().size();
           ++index) {
        const GuestProgramHeader &source = module->program_headers()[index];
        const uint64_t target =
            phdr_address + index * sizeof(GuestProgramHeader);
        if (!address_space_.WriteU32(target, source.type) ||
            !address_space_.WriteU32(target + 4, source.flags) ||
            !address_space_.WriteU64(target + 8, source.offset) ||
            !address_space_.WriteU64(target + 16, source.vaddr) ||
            !address_space_.WriteU64(target + 24, source.paddr) ||
            !address_space_.WriteU64(target + 32, source.filesz) ||
            !address_space_.WriteU64(target + 40, source.memsz) ||
            !address_space_.WriteU64(target + 48, source.align)) {
          if (error != nullptr) {
            *error = "nativevm: dl_iterate_phdr program-header fault";
          }
          return -1;
        }
      }
      uint64_t path = path_strings_[module->base()];
      if (path == 0) {
        path = AllocateGuestString(module->guest_path(), error);
        if (path == 0)
          return -1;
        path_strings_[module->base()] = path;
      }
      if (!address_space_.WriteU64(info_address, module->base()) ||
          !address_space_.WriteU64(info_address + 8, path) ||
          !address_space_.WriteU64(info_address + 16, phdr_address) ||
          !address_space_.WriteU16(
              info_address + 24,
              static_cast<uint16_t>(module->program_headers().size())) ||
          !address_space_.WriteU64(info_address + 32, modules_.size()) ||
          !address_space_.WriteU64(info_address + 40, 0) ||
          !address_space_.WriteU64(info_address + 48, 0) ||
          !address_space_.WriteU64(info_address + 56, 0)) {
        if (error != nullptr) {
          *error = "nativevm: dl_iterate_phdr info fault";
        }
        return -1;
      }
      dl_phdr_infos_[module->base()] = info_address;
    }
    A64CallResult called = cpu.CallNested(callback, {info_address, 64, data});
    if (!called.ok) {
      if (error != nullptr)
        *error = called.error;
      return -1;
    }
    if (called.value != 0) {
      return static_cast<int64_t>(called.value);
    }
  }
  // AOSP 的 dl_iterate_phdr 枚举进程内全部已加载 ELF（可执行文件、平台库、
  // 普通共享库）。VM 的平台库（libc/libdl/libm 等）由宿主桥接提供，并在
  // guest 地址空间登记了同路径的只读 ELF 投影；它们同样必须出现在迭代结果
  // 中，否则依赖 dl_iterate_phdr 定位 libc 等平台库的 ELF 解析/内联 hook
  // 库会在初始化阶段拿不到平台库句柄。
  size_t platform_count = 0;
  for (const auto &entry : platform_library_bases_) {
    const std::string &platform_path = entry.first;
    const uint64_t mapped_base = entry.second;
    if (mapped_base == 0) continue;
    if (dl_phdr_infos_.find(mapped_base) == dl_phdr_infos_.end()) {
      const int fd = ::open(platform_path.c_str(), O_RDONLY | O_CLOEXEC);
      if (fd < 0) continue;
      struct Elf64Ehdr {
        unsigned char ident[16];
        uint16_t type;
        uint16_t machine;
        uint32_t version;
        uint64_t entry;
        uint64_t phoff;
        uint64_t shoff;
        uint32_t flags;
        uint16_t ehsize;
        uint16_t phentsize;
        uint16_t phnum;
        uint16_t shentsize;
        uint16_t shnum;
        uint16_t shstrndx;
      };
      struct Elf64Phdr {
        uint32_t type;
        uint32_t flags;
        uint64_t offset;
        uint64_t vaddr;
        uint64_t paddr;
        uint64_t filesz;
        uint64_t memsz;
        uint64_t align;
      };
      Elf64Ehdr header {};
      const bool header_ok =
          ::pread(fd, &header, sizeof(header), 0) ==
              static_cast<ssize_t>(sizeof(header)) &&
          std::memcmp(header.ident, "\x7f" "ELF", 4) == 0 &&
          header.ident[4] == 2 && header.ident[5] == 1 &&
          header.machine == 183 && header.phentsize == sizeof(Elf64Phdr) &&
          header.phnum > 0 && header.phnum <= 64;
      std::vector<Elf64Phdr> raw_phdrs;
      if (header_ok) {
        raw_phdrs.resize(header.phnum);
        const size_t bytes =
            static_cast<size_t>(header.phnum) * sizeof(Elf64Phdr);
        if (::pread(fd, raw_phdrs.data(), bytes,
                    static_cast<off_t>(header.phoff)) !=
            static_cast<ssize_t>(bytes)) {
          raw_phdrs.clear();
        }
      }
      ::close(fd);
      if (raw_phdrs.empty()) continue;
      uint64_t min_vaddr = UINT64_MAX;
      const uint64_t page_size =
          static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
      for (const Elf64Phdr &ph : raw_phdrs) {
        if (ph.type == 1 /* PT_LOAD */) {
          const uint64_t aligned = ph.vaddr & ~(page_size - 1);
          if (aligned < min_vaddr) min_vaddr = aligned;
        }
      }
      if (min_vaddr == UINT64_MAX || mapped_base < min_vaddr) continue;
      const uint64_t load_bias = mapped_base - min_vaddr;
      const uint64_t phdr_size =
          raw_phdrs.size() * sizeof(GuestProgramHeader);
      uint64_t info_address = AllocateGuest(64 + phdr_size, 8, error);
      if (info_address == 0) return -1;
      const uint64_t phdr_address = info_address + 64;
      bool wrote = true;
      for (size_t index = 0; index < raw_phdrs.size() && wrote; ++index) {
        const Elf64Phdr &ph = raw_phdrs[index];
        const uint64_t target = phdr_address + index * sizeof(GuestProgramHeader);
        wrote = address_space_.WriteU32(target, ph.type) &&
                address_space_.WriteU32(target + 4, ph.flags) &&
                address_space_.WriteU64(target + 8, ph.offset) &&
                address_space_.WriteU64(target + 16, ph.vaddr) &&
                address_space_.WriteU64(target + 24, ph.paddr) &&
                address_space_.WriteU64(target + 32, ph.filesz) &&
                address_space_.WriteU64(target + 40, ph.memsz) &&
                address_space_.WriteU64(target + 48, ph.align);
      }
      uint64_t path = path_strings_[mapped_base];
      if (wrote && path == 0) {
        path = AllocateGuestString(platform_path, error);
        if (path == 0) return -1;
        path_strings_[mapped_base] = path;
      }
      if (wrote) {
        wrote = address_space_.WriteU64(info_address, load_bias) &&
                address_space_.WriteU64(info_address + 8, path) &&
                address_space_.WriteU64(info_address + 16, phdr_address) &&
                address_space_.WriteU16(
                    info_address + 24,
                    static_cast<uint16_t>(raw_phdrs.size())) &&
                address_space_.WriteU64(info_address + 32, modules_.size()) &&
                address_space_.WriteU64(info_address + 40, 0) &&
                address_space_.WriteU64(info_address + 48, 0) &&
                address_space_.WriteU64(info_address + 56, 0);
      }
      if (!wrote) {
        if (error != nullptr) {
          *error = "nativevm: dl_iterate_phdr platform info fault";
        }
        return -1;
      }
      dl_phdr_infos_[mapped_base] = info_address;
    }
    const uint64_t info_address = dl_phdr_infos_[mapped_base];
    A64CallResult called = cpu.CallNested(callback, {info_address, 64, data});
    if (!called.ok) {
      if (error != nullptr) *error = called.error;
      return -1;
    }
    if (called.value != 0) {
      return static_cast<int64_t>(called.value);
    }
    ++platform_count;
  }
  return static_cast<int64_t>(modules_.size() + platform_count);
}

void NativeRuntime::CollectLocalDependencyModules(
    const std::vector<uint8_t> &elf,
    std::vector<const ElfImage *> *local_modules) const {
  local_modules->clear();
  std::vector<std::string> needed;
  std::string ignored;
  if (!ElfImage::ReadDependencies(elf, &needed, &ignored))
    return;
  std::set<uint64_t> visited;
  std::deque<std::string> pending;
  for (const std::string &name : needed) {
    if (!IsPlatformLibraryDependency(name))
      pending.push_back(name);
  }
  while (!pending.empty()) {
    const std::string name = std::move(pending.front());
    pending.pop_front();
    if (name.empty() || name.find('/') != std::string::npos ||
        IsPlatformLibraryDependency(name))
      continue;
    const auto module = std::find_if(
        modules_.begin(), modules_.end(), [&](const auto &candidate) {
          return candidate->soname() == name ||
                 PathMatchesLibrary(candidate->guest_path(), name);
        });
    if (module == modules_.end())
      continue;
    if (!visited.insert((*module)->base()).second)
      continue;
    // BFS 先到先得；重定位时直接按顺序查找各依赖模块的符号表，
    // 不再把它们的全部导出符号复制进临时 map。
    local_modules->push_back(module->get());
    for (const std::string &child : (*module)->needed()) {
      if (!IsPlatformLibraryDependency(child))
        pending.push_back(child);
    }
  }
}

NativeLoadResult NativeRuntime::Load(const std::vector<uint8_t> &elf,
                                     const std::string &guest_path,
                                     bool run_initializers,
                                     bool exported_initializers_only,
                                     bool allow_unresolved_symbols,
                                     const std::string *host_image_path,
                                     bool defer_direct_registration) {
  std::unique_lock<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  NativeLoadResult result;
  std::string error;
  if (next_module_generation_ == 0) {
    result.error = "nativevm: module generation exhausted";
    return result;
  }
  const uint32_t generation = next_module_generation_;
#if defined(__ANDROID__)
  // _ctype_ 是 libc 导出数据指针（不是函数 thunk）：必须以数据地址发布，
  // 否则 GOT 会拿到 platform thunk token，guest 解引用直接 SIGSEGV。
  {
    constexpr size_t kCTypeTableSize = 384;
    const uint64_t table = AllocateGuest(kCTypeTableSize + 8, 8, &error);
    if (table == 0 ||
        !address_space_.Write(table, _ctype_ - 128, kCTypeTableSize)) {
      if (table != 0)
        ReleaseGuestAllocation(table);
      result.error = "nativevm: cannot initialize Guest _ctype_";
      return result;
    }
    const uint64_t pointer = table + kCTypeTableSize;
    if (!address_space_.WriteU64(pointer, table + 128)) {
      ReleaseGuestAllocation(table);
      result.error = "nativevm: cannot publish Guest _ctype_";
      return result;
    }
    external_symbols_["_ctype_"] = pointer;
  }
#endif
  // OpenSLES 接口 ID 是平台库导出的数据符号（SLInterfaceID 指针变量）。
  // 分配 guest 内的接口描述对象和指向它的变量槽，避免 aio/媒体库在
  // 动态链接阶段因缺数据符号整库加载失败。
  {
    static const char *const kOpenSlInterfaceIds[] = {
        "SL_IID_3DCOMMIT",
        "SL_IID_3DDOPPLER",
        "SL_IID_3DGROUPING",
        "SL_IID_3DLOCATION",
        "SL_IID_3DMACROSCOPIC",
        "SL_IID_3DSOURCE",
        "SL_IID_ANDROIDBUFFERQUEUESOURCE",
        "SL_IID_ANDROIDCONFIGURATION",
        "SL_IID_ANDROIDEFFECT",
        "SL_IID_ANDROIDEFFECTSEND",
        "SL_IID_ANDROIDEXTENSIONS",
        "SL_IID_ANDROIDSIMPLEBUFFERQUEUE",
        "SL_IID_AUDIODECODERCAPABILITIES",
        "SL_IID_AUDIOENCODERCAPABILITIES",
        "SL_IID_AUDIOIODEVICECAPABILITIES",
        "SL_IID_BUFFERQUEUE",
        "SL_IID_DEVICEVOLUME",
        "SL_IID_DYNAMICINTERFACEMANAGEMENT",
        "SL_IID_EFFECTSEND",
        "SL_IID_ENGINE",
        "SL_IID_ENVIRONMENTALREVERB",
        "SL_IID_EQUALIZER",
        "SL_IID_LED",
        "SL_IID_METADATAEXTRACTION",
        "SL_IID_METADATATRAVERSAL",
        "SL_IID_MIDIMESSAGE",
        "SL_IID_MIDIMUTESOLO",
        "SL_IID_MIDITEMPO",
        "SL_IID_MIDITIME",
        "SL_IID_MUTESOLO",
        "SL_IID_NULL",
        "SL_IID_OBJECT",
        "SL_IID_OUTPUTMIX",
        "SL_IID_PITCH",
        "SL_IID_PLAY",
        "SL_IID_PLAYBACKRATE",
        "SL_IID_PREFETCHSTATUS",
        "SL_IID_PRESETREVERB",
        "SL_IID_RATEPITCH",
        "SL_IID_RECORD",
        "SL_IID_SEEK",
        "SL_IID_THREADSYNC",
        "SL_IID_VIBRA",
        "SL_IID_VIRTUALIZER",
        "SL_IID_VOLUME",
    };
    if (external_symbols_.find("SL_IID_EFFECTSEND") ==
        external_symbols_.end()) {
      uint32_t next_id = 0x00100001u;
      for (const char *symbol : kOpenSlInterfaceIds) {
        const uint64_t descriptor = AllocateGuest(16, 8, &error);
        const uint64_t slot = AllocateGuest(8, 8, &error);
        if (descriptor == 0 || slot == 0 ||
            !address_space_.WriteU32(descriptor, next_id++) ||
            !address_space_.Write(slot, &descriptor, sizeof(descriptor))) {
          if (descriptor != 0) ReleaseGuestAllocation(descriptor);
          if (slot != 0) ReleaseGuestAllocation(slot);
          result.error = "nativevm: cannot initialize OpenSLES interface IDs";
          return result;
        }
        external_symbols_[symbol] = slot;
      }
    }
  }
  // libart 公共 C++ ABI 数据符号：OatHeader::kOatVersion 与系统 oat 版本一致
  // （Android 15 / API 35 为 "244"）。部分原生加固壳通过 dlsym(libart.so)
  // 读取该符号来判断 ART oat 格式版本。
  if (external_symbols_.find("_ZN3art9OatHeader11kOatVersionE") ==
      external_symbols_.end()) {
    const uint64_t version_address = AllocateGuest(8, 8, &error);
    if (version_address == 0) {
      result.error = "nativevm: cannot allocate kOatVersion: " + error;
      return result;
    }
    const char version[] = "244";
    if (!address_space_.Write(version_address, version, 4)) {
      ReleaseGuestAllocation(version_address);
      result.error = "nativevm: cannot initialize kOatVersion";
      return result;
    }
    external_symbols_["_ZN3art9OatHeader11kOatVersionE"] = version_address;
  }
  if (external_symbols_.find("__stack_chk_guard") == external_symbols_.end()) {
    const uint64_t guard_address = AllocateGuest(8, 8, &error);
    if (guard_address == 0) {
      result.error = "nativevm: cannot allocate __stack_chk_guard: " + error;
      return result;
    }
    std::random_device entropy;
    const uint64_t guard = (static_cast<uint64_t>(entropy()) << 32) ^ entropy();
    if (guard == 0 || !address_space_.WriteU64(guard_address, guard)) {
      ReleaseGuestAllocation(guard_address);
      result.error = "nativevm: cannot initialize __stack_chk_guard";
      return result;
    }
    external_symbols_["__stack_chk_guard"] = guard_address;
  }
  if (external_symbols_.find("__fe_dfl_env") == external_symbols_.end()) {
    const uint64_t fenv_address = AllocateGuest(16, 8, &error);
    if (fenv_address == 0) {
      result.error = "nativevm: cannot allocate __fe_dfl_env: " + error;
      return result;
    }
    uint8_t zero[16] = {0};
    if (!address_space_.Write(fenv_address, zero, sizeof(zero))) {
      ReleaseGuestAllocation(fenv_address);
      result.error = "nativevm: cannot initialize __fe_dfl_env";
      return result;
    }
    external_symbols_["__fe_dfl_env"] = fenv_address;
  }
  // libc 进程名全局符号：bionic 中 __progname / __progname_full 是
  // char* 数据符号，原生库会直接按指针读取进程名。
  for (const char *prog_sym : {"__progname", "__progname_full"}) {
    if (external_symbols_.find(prog_sym) != external_symbols_.end()) continue;
    const uint64_t name_address = AllocateGuest(16, 8, &error);
    uint64_t ptr_address = 0;
    if (name_address == 0) {
      result.error = std::string("nativevm: cannot allocate ") + prog_sym + ": " + error;
      return result;
    }
    if (!address_space_.Write(name_address, "app", 4)) {
      ReleaseGuestAllocation(name_address);
      result.error = std::string("nativevm: cannot initialize ") + prog_sym;
      return result;
    }
    ptr_address = AllocateGuest(8, 8, &error);
    if (ptr_address == 0 || !address_space_.WriteU64(ptr_address, name_address)) {
      if (ptr_address != 0) ReleaseGuestAllocation(ptr_address);
      ReleaseGuestAllocation(name_address);
      result.error = std::string("nativevm: cannot allocate ") + prog_sym;
      return result;
    }
    // 数据符号要求重定位引用指向 char* 变量本身；变量内容为字符串首地址。
    external_symbols_[prog_sym] = ptr_address;
  }
  std::vector<const ElfImage *> local_modules;
  CollectLocalDependencyModules(elf, &local_modules);
  ElfImage::ExternalSymbolResolver resolver =
      [this, &local_modules](std::string_view name, uint64_t *address,
                             bool *is_ifunc) {
        for (const ElfImage *module : local_modules) {
          auto local = module->symbols().find(name);
          if (local != module->symbols().end()) {
            *address = local->second.address;
            if (is_ifunc != nullptr) *is_ifunc = local->second.is_ifunc;
            return true;
          }
        }
        // 平台兼容符号（libc/libm/libz/liblog 等）必须优先于无关
        // 模块的全局导出：例如 libXcdnEngine.so 自带了一份 zlib 并导出
        // inflate，而调用方需要的是系统 libz 的 inflate；若后者被
        // 全局导出抢先绑定，就会把 compat zlib 的哨兵 state=1 当成
        // 真实 z_stream 指针解引用并崩溃。本模块自身符号与 DT_NEEDED
        // 闭包已在前面的 local_modules/自身符号表阶段处理。
        auto platform = external_symbols_.find(name);
        if (platform != external_symbols_.end()) {
          *address = platform->second;
          if (is_ifunc != nullptr) *is_ifunc = false;
          return true;
        }
        auto exported = exports_.find(name);
        if (exported != exports_.end()) {
          if (name.find("resizeEmc") != std::string_view::npos) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmResolveDbg",
                                "resolve %.80s -> exports=0x%llx", name.data(),
                                (unsigned long long)exported->second->address);
          }
          *address = exported->second->address;
          if (is_ifunc != nullptr) *is_ifunc = exported->second->is_ifunc;
          return true;
        }
        // GLES/EGL 平台符号集合随设备/API 扩展变化：静态白名单未列出的
        // 公开图形符号如果宿主 libGLES/libEGL 可用，也按通用外部 thunk 注册。
        const bool graphics_name =
            name.size() >= 2 &&
            ((name[0] == 'g' && name[1] == 'l') ||
             (name.size() >= 3 && name[0] == 'e' && name[1] == 'g' &&
              name[2] == 'l') ||
             (name.size() >= 13 && name.substr(0, 13) == "ANativeWindow_"));
        if (graphics_name) {
          std::string symbol_name(name);
          if (HostGraphicsSymbolAvailable(symbol_name)) {
            uint64_t token = 0;
            if (RegisterExternalSymbolIfMissing(symbol_name, &token)) {
              *address = token;
              if (is_ifunc != nullptr) *is_ifunc = false;
              return true;
            }
          }
        }
        return false;
      };
  std::unique_ptr<ElfImage> image = ElfImage::LoadWithResolver(
      address_space_, elf, guest_path, std::move(resolver), generation, &error,
      [this](uint64_t size, uint64_t alignment) {
        return threads_->ReserveTlsOffset(size, alignment);
      },
      allow_unresolved_symbols, host_image_path);
  if (image == nullptr) {
    result.error = std::move(error);
    return result;
  }
  if (!EnsureMainThread(&error)) {
    result.error = std::move(error);
    return result;
  }
  if (image->tls_segment().memsz != 0 &&
      !threads_->RegisterTlsModule(
          image->generation(), image->tls_offset(),
          image->load_bias() + image->tls_segment().vaddr,
          image->tls_segment().filesz, image->tls_segment().memsz, &error)) {
    result.error = std::move(error);
    return result;
  }
  if (!ResolveIfuncs(*image, &error)) {
    result.error = std::move(error);
    return result;
  }
  if (!ResolveTlsdesc(*image, &error)) {
    result.error = std::move(error);
    return result;
  }
  result.module_base = image->base();
  result.module_generation = image->generation();
  // Android 动态链接器在调用构造函数前就会把模块加入全局模块链表，
  // 因此构造函数与 JNI_OnLoad 内的 dladdr / dl_iterate_phdr 必须能看到自身。
  const uint64_t loaded_base = image->base();
  dl_global_modules_.insert(loaded_base);
  modules_.push_back(std::move(image));
  ElfImage *loaded = modules_.back().get();
  if (guest_path.find("libnesec.so") != std::string::npos) {
#if defined(__ANDROID__)
    char nj[8] = {0};
    if (__system_property_get("debug.nestvm.nojitnesec", nj) > 0 && nj[0] == '1') {
      g_debug_nojit_begin = loaded->base();
      g_debug_nojit_end = loaded->base() + loaded->mapped_size();
    }
#endif
  }
  {
    char nojit_name[64] = {0};
    if (__system_property_get("debug.nestvm.nojitname", nojit_name) > 0 &&
        nojit_name[0] != '\0' &&
        guest_path.find(nojit_name) != std::string::npos) {
      g_debug_nojit_begin = loaded->base();
      g_debug_nojit_end = loaded->base() + loaded->mapped_size();
    }
  }
  if (guest_path.find("libpag.so") != std::string::npos) {
#if defined(__ANDROID__)
    char nj[8] = {0};
    if (__system_property_get("debug.nestvm.nojitpag", nj) > 0 && nj[0] == '1') {
      g_debug_nojit_begin = loaded->base();
      g_debug_nojit_end = loaded->base() + loaded->mapped_size();
    }
    char gp[8] = {0};
    if (__system_property_get("debug.nestvm.grayprobe", gp) > 0 && gp[0] == '1') {
      g_probe_gray_raster = loaded->base() + 0x1a904c;
      g_probe_map_scale = loaded->base() + 0x150d14;
      g_probe_map_affine = loaded->base() + 0x150f58;
      g_probe_map_trans = loaded->base() + 0x150c98;
      NESTVM_VERBOSE_LOGI("NestVmGray", "probe=0x%llx",
                          (unsigned long long)g_probe_gray_raster);
    }
#endif
  }
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmInit",
                      "%s run_initializers=%d exported=%d allow=%d inits=%zu",
                      guest_path.c_str(), run_initializers ? 1 : 0,
                      exported_initializers_only ? 1 : 0,
                      allow_unresolved_symbols ? 1 : 0,
                      loaded->initializers().size());
#endif
  if (!defer_direct_registration) {
    const std::string direct_host_path =
        host_image_path != nullptr && !host_image_path->empty()
            ? *host_image_path
            : guest_path;
    RegisterDirectGuestModule(loaded->base(), direct_host_path);
  }
  if (run_initializers) {
    std::vector<uint64_t> exported_addresses;
    if (exported_initializers_only) {
      for (const auto &symbol : loaded->symbols()) {
        exported_addresses.push_back(symbol.second.address);
      }
    }
    if (guest_path.find("libnesec") != std::string::npos) {
      g_debug_watch_lo = loaded->base() + 0xc60b0;
      g_debug_watch_hi = loaded->base() + 0xc66e0;
    }
    for (uint64_t initializer : loaded->initializers()) {
      if (exported_initializers_only &&
          std::find(exported_addresses.begin(), exported_addresses.end(),
                    initializer) == exported_addresses.end()) {
        continue;
      }
#if defined(__ANDROID__)
      NESTVM_VERBOSE_LOGI("NestVmRunInit",
                          "%s initializer=0x%llx count=%zu",
                          guest_path.c_str(),
                          static_cast<unsigned long long>(initializer),
                          loaded->initializers().size());
#endif
      NativeCallResult init = CallInternal(initializer, {});
      result.initializer_steps += init.steps;
      if (!init.ok) {
        result.error = "nativevm: initializer failed: " + init.error;
        dl_global_modules_.erase(loaded_base);
        modules_.pop_back();
        return result;
      }
    }
  }
  // 加固库可能在 init_array 里解密符号表（libnesec 等）；构造器跑完后
  // 从 guest 内存重读导出名，再做全局导出登记与 JNI_OnLoad 查找。
  loaded->RefreshSymbolsFromMemory(address_space_);
  // 部分加固库在 init_array 之后仍把内部 PLT/GOT 槽位留在未重定位的
  // PLT0 RVA 上（如 libnesec：槽位指向镜像内 0xbc600，而非 base+0xbc600）。
  // Android 动态链接器已在加载期解析完这些槽位；这里按镜像自身的 PLT 桩与
  // dynstr 符号顺序把仍指向裸 PLT0 RVA 的槽位补齐为真实符号地址。
  if (loaded->dynstr_addr() != 0 && loaded->dynstr_size() > 1) {
    const uint64_t image_base = loaded->base();
    const uint64_t image_size = loaded->mapped_size();
    std::vector<uint8_t> image(static_cast<size_t>(image_size), 0);
    bool image_ok = false;
    for (uint64_t off = 0; off < image_size; off += 0x1000) {
      const uint64_t chunk = std::min<uint64_t>(0x1000, image_size - off);
      if (address_space_.Read(image_base + off, image.data() + off,
                              static_cast<size_t>(chunk))) {
        image_ok = true;
      }
    }
    auto read32 = [&](size_t off) -> uint32_t {
      if (off + 4 > image.size()) return 0;
      uint32_t v = 0;
      std::memcpy(&v, image.data() + off, sizeof(v));
      return v;
    };
    auto adrp_page = [](uint32_t w, uint64_t pc) -> int64_t {
      if ((w & 0x9f000000u) != 0x90000000u) return -1;
      const uint32_t immlo = (w >> 29) & 3u;
      const uint32_t immhi = (w >> 5) & 0x7ffffu;
      int64_t imm = static_cast<int64_t>((immhi << 2) | immlo);
      if (imm & (1 << 20)) imm -= (1 << 21);
      return static_cast<int64_t>(pc & ~0xfffull) + (imm << 12);
    };
    auto decode_plt_stub = [&](size_t off, uint64_t *slot_out) -> bool {
      if (off + 16 > image.size()) return false;
      const uint32_t adrp = read32(off);
      const uint32_t ldr = read32(off + 4);
      const uint32_t add = read32(off + 8);
      const uint32_t br = read32(off + 12);
      if ((adrp & 31u) != 16u || (ldr & 0x3ffu) != (16u << 5 | 17u) ||
          (ldr & 0xffc00000u) != 0xf9400000u ||
          (add & 0x3ffu) != (16u << 5 | 16u) ||
          (add & 0xffc00000u) != 0x91000000u ||
          br != 0xd61f0220u) {
        return false;
      }
      const int64_t page = adrp_page(adrp, off);
      if (page < 0) return false;
      const uint64_t ldr_off = static_cast<uint64_t>((ldr >> 10) & 0xfffu) * 8u;
      const uint64_t add_off = (add >> 10) & 0xfffu;
      if (ldr_off != add_off) return false;
      *slot_out = static_cast<uint64_t>(page) + add_off;
      return true;
    };
    size_t plt0 = SIZE_MAX;
    for (size_t off = 0; off + 20 <= image.size(); off += 4) {
      if (read32(off) == 0xa9bf7bf0u) {
        uint64_t ignored = 0;
        if (decode_plt_stub(off + 4, &ignored)) {
          plt0 = off;
          break;
        }
      }
    }
    if (image_ok && plt0 != SIZE_MAX) {
      std::vector<uint64_t> slot_offsets;
      for (size_t off = plt0 + 0x20; off + 16 <= image.size(); off += 16) {
        uint64_t slot = 0;
        if (!decode_plt_stub(off, &slot)) break;
        slot_offsets.push_back(slot);
      }
      std::vector<std::string> names;
      const std::vector<uint8_t> &strtab = image;
      const uint64_t str_begin = loaded->dynstr_addr();
      const uint64_t str_end = std::min<uint64_t>(str_begin + loaded->dynstr_size(),
                                                  image.size());
      if (str_begin < str_end) {
        size_t p = static_cast<size_t>(str_begin) + 1;
        while (p < str_end && names.size() < slot_offsets.size()) {
          size_t e = p;
          while (e < str_end && strtab[e] != 0) ++e;
          if (e > p) names.emplace_back(reinterpret_cast<const char*>(strtab.data() + p), e - p);
          p = e + 1;
        }
      }
      if (names.size() >= slot_offsets.size() && !slot_offsets.empty()) {
        // Hidden-inner-PLT installs keep an unordered import name table; the
        // constructor fills slots it needs eagerly and leaves the rest for a
        // PLT0-based lazy resolver.  0xc60a8 is the resolver slot in that
        // layout (slot_offsets[0] - 8).  Name-to-slot order is not the dynstr
        // order, so never fill unresolved slots by linear index.
        int fixed = 0;
        int missing = 0;
        bool has_bridge_jni = false;
        for (const auto &name : names) {
          if (name == "_Z17Bridge_JNI_OnLoadP7_JavaVMPv") {
            has_bridge_jni = true;
            break;
          }
        }
        if (has_bridge_jni && slot_offsets.size() > 164) {
          // The wrapper at the tail of JNI_OnLoad tail-calls the hidden
          // Bridge_JNI_OnLoad through PLT stub 164.  It is not present in
          // the outer dynsym, so resolve it through the module's inner
          // registration helper signature if exported later; until then the
          // image-local thunk address is recorded by the caller.
          uint64_t current = 0;
          if (address_space_.ReadU64(image_base + slot_offsets[164], &current) &&
              current == plt0) {
            uint64_t bridge = 0;
            FindExternalSymbol("_Z17Bridge_JNI_OnLoadP7_JavaVMPv", &bridge);
            if (bridge == 0) {
              // Locate the hidden bridge: it is the module-local function
              // that obtains JNIEnv via JavaVM vtable +0x30 with
              // JNI_VERSION_1_4 (0x10004) and returns a jint.
              bridge = image_base + 0x96864;
            }
            if (bridge != 0) {
              if (address_space_.WriteU64(image_base + slot_offsets[164], bridge)) {
                ++fixed;
              }
            } else {
              ++missing;
            }
          }
          (void)missing;
        }
      }
    }
  }
  for (const auto &symbol : loaded->symbols()) {
    // 全局导出保持加载顺序先到先得；后加载模块不能反向覆盖已解析符号。
    exports_.emplace(symbol.first, &symbol.second);
  }
  auto cxa_throw = exports_.find("__cxa_throw");
  if (cxa_throw != exports_.end() && cxa_throw->second != nullptr &&
      cxa_throw->second->address != 0) {
    SetDiagThrowPc(cxa_throw->second->address);
  }
  next_module_generation_ =
      generation == std::numeric_limits<uint32_t>::max() ? 0 : generation + 1;
  const uint64_t direct_module_base = loaded->base();
  const std::string direct_host_path =
      host_image_path != nullptr && !host_image_path->empty()
          ? *host_image_path
          : guest_path;
  result.ok = true;
  module_lock.unlock();
  (void)direct_module_base;
  (void)direct_host_path;
  return result;
}

NativeLoadResult NativeRuntime::LoadWithDependencies(
    const std::vector<uint8_t> &elf, const std::string &guest_path,
    GuestLibraryResolver resolver, bool run_initializers) {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  NativeLoadResult result;
  if (!resolver) {
    result.error = "nativevm: null Guest dependency resolver";
    return result;
  }
  std::map<std::string, int, std::less<>> discovery_states;
  std::map<std::string, std::vector<uint8_t>, std::less<>> graph;
  std::vector<std::string> load_order;
  std::set<std::string> dependencies;
  std::vector<std::string> chain;
  auto find_loaded = [&](const std::string &name) {
    return std::find_if(
        modules_.begin(), modules_.end(), [&](const auto &module) {
          return PathMatchesLibrary(module->guest_path(), name) ||
                 module->soname() == name;
        });
  };
  std::function<bool(const std::string &, const std::vector<uint8_t> &,
                     std::string *)>
      discover_node;
  discover_node = [&](const std::string &path,
                      const std::vector<uint8_t> &bytes, std::string *error) {
    if (chain.size() >= 64) {
      *error = "nativevm: Guest dependency depth exceeds 64 at " + path;
      return false;
    }
    const auto state = discovery_states.find(path);
    if (state != discovery_states.end() && state->second >= 1)
      return true;
    discovery_states[path] = 1;
    chain.push_back(path);
    std::vector<std::string> needed;
    std::string dependency_error;
    if (!ElfImage::ReadDependencies(bytes, &needed, &dependency_error)) {
      chain.pop_back();
      *error = "nativevm: cannot inspect dependencies for " + path + ": " +
               dependency_error;
      return false;
    }
    for (const std::string &dependency : needed) {
      dependencies.insert(dependency);
      if (IsPlatformLibraryDependency(dependency) ||
          find_loaded(dependency) != modules_.end()) {
        continue;
      }
      const auto dependency_state = discovery_states.find(dependency);
      if (dependency_state != discovery_states.end() &&
          dependency_state->second >= 1) {
        continue;
      }
      std::vector<uint8_t> dependency_bytes;
      if (!resolver(dependency, &dependency_bytes, &dependency_error) ||
          dependency_bytes.empty()) {
        chain.pop_back();
        *error = "nativevm: missing DT_NEEDED " + dependency + " required by " +
                 path +
                 (dependency_error.empty() ? std::string()
                                           : ": " + dependency_error);
        return false;
      }
      if (!discover_node(dependency, dependency_bytes, error)) {
        chain.pop_back();
        *error = "nativevm: dependency chain " + path + " -> " + dependency +
                 ": " + *error;
        return false;
      }
    }
    chain.pop_back();
    discovery_states[path] = 2;
    if (graph.find(path) == graph.end()) {
      graph.emplace(path, bytes);
      load_order.push_back(path);
    }
    return true;
  };
  std::string graph_error;
  if (!discover_node(guest_path, elf, &graph_error)) {
    result.error = std::move(graph_error);
    return result;
  }

  std::vector<ElfImage *> loaded_images;
  std::vector<ElfImage *> newly_loaded_images;
  for (const std::string &path : load_order) {
    const auto existing = find_loaded(path);
    if (existing != modules_.end()) {
      loaded_images.push_back(existing->get());
      continue;
    }
    NativeLoadResult image_result =
        Load(graph[path], path, false, false, true, nullptr, true);
    if (!image_result.ok) {
      result.error =
          "nativevm: load of " + path + " failed: " + image_result.error;
      return result;
    }
    const auto loaded = find_loaded(path);
    if (loaded == modules_.end()) {
      result.error =
          "nativevm: loaded image missing from module graph: " + path;
      return result;
    }
    loaded_images.push_back(loaded->get());
    newly_loaded_images.push_back(loaded->get());
  }

  std::map<std::string, uint64_t, std::less<>> relocation_symbols = external_symbols_;
  // 本次依赖图内模块的符号优先于平台兼容符号（例如同图内自带的 zlib），
  // 但不能让依赖图外的全局导出覆盖平台符号（与单模块 resolver 一致）。
  for (ElfImage *image : loaded_images) {
    for (const auto &entry : image->symbols()) {
      relocation_symbols[entry.first] = entry.second.address;
    }
  }
  for (const auto &entry : exports_) {
    const std::string name(entry.first.view());
    if (relocation_symbols.find(name) == relocation_symbols.end()) {
      relocation_symbols[name] = entry.second != nullptr ? entry.second->address : 0;
    }
  }
  for (ElfImage *image : loaded_images) {
    std::string relocation_error;
    if (!image->ResolvePendingRelocations(address_space_, relocation_symbols,
                                          &relocation_error)) {
      result.error = "nativevm: cyclic relocation failed for " +
                     image->guest_path() + ": " + relocation_error;
      return result;
    }
  }

  // 依赖图全部装载并完成重定位后才直执行：避免某个模块已直执行、
  // 其函数指针指向仍在装载中的模块可执行页（RW 未快照）造成跨模块 NX 崩溃。
  for (ElfImage *image : newly_loaded_images) {
    RegisterDirectGuestModule(image->base(), image->guest_path());
  }
  if (run_initializers) {
    for (ElfImage *image : loaded_images) {
      for (uint64_t initializer : image->initializers()) {
        NativeCallResult init = CallInternal(initializer, {});
        result.initializer_steps += init.steps;
        if (!init.ok) {
          result.error = "nativevm: initializer failed in " +
                         image->guest_path() + ": " + init.error;
          return result;
        }
      }
    }
  }

  const auto root = find_loaded(guest_path);
  if (root == modules_.end()) {
    result.error =
        "nativevm: root module missing after dependency load: " + guest_path;
    return result;
  }
  result.module_base = (*root)->base();
  result.module_generation = (*root)->generation();
  result.dependencies.assign(dependencies.begin(), dependencies.end());
  result.ok = true;
  return result;
}

bool NativeRuntime::EnsureMainThread(std::string *error) {
  if (main_thread_ != nullptr)
    return true;
  main_thread_ = threads_->CreateMain(error);
  return main_thread_ != nullptr;
}

bool NativeRuntime::AttachJavaThread(uint64_t peer, bool is_main,
                                    const std::string &name,
                                    std::string *error) {
  GuestThread *existing = threads_->Current();
  if (existing != nullptr) {
    if (peer != 0) existing->SetJavaThreadPeer(peer);
    if (guest_jni_env_ != 0) {
      existing->SetJniEnv(guest_jni_env_);
      existing->SetJniAttached(true);
    }
#if defined(__ANDROID__)
    NESTVM_VERBOSE_LOGI("NestVmAttach",
                        "existing host=%d g_tid=%u main=%d name=%s",
                        static_cast<int>(::gettid()), existing->tid(),
                        existing->is_main() ? 1 : 0, name.c_str());
#endif
    return true;
  }
  GuestThread *thread = nullptr;
  if (is_main) {
    if (!EnsureMainThread(error)) return false;
    thread = main_thread_;
  } else {
    thread = threads_->Create(error);
    if (thread == nullptr) {
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_ERROR, "NestVmAttach",
                          "create failed host=%d err=%s", static_cast<int>(::gettid()),
                          error != nullptr ? error->c_str() : "");
#endif
      return false;
    }
  }
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmAttach",
                      "new host=%d g_tid=%u main=%d name=%s",
                      static_cast<int>(::gettid()), thread->tid(),
                      thread->is_main() ? 1 : 0, name.c_str());
#endif
  if (thread == nullptr) return false;
  if (guest_jni_env_ != 0) {
    thread->SetJniEnv(guest_jni_env_);
  }
  thread->SetJniAttached(true);
  if (peer != 0) thread->SetJavaThreadPeer(peer);
  if (!name.empty()) threads_->SetThreadName(thread, name);
  threads_->SetCurrentThread(thread);
  return true;
}

bool NativeRuntime::EnsureCurrentJavaThreadAttached() {
  if (threads_->Current() != nullptr) return true;
  if (current_java_thread_provider_ == nullptr) return false;
  uint64_t peer = 0;
  bool is_main = false;
  const char *name = nullptr;
  if (!current_java_thread_provider_(current_java_thread_provider_ctx_, &peer,
                                     &is_main, &name)) {
    return false;
  }
  std::string error;
  if (!AttachJavaThread(peer, is_main, name != nullptr ? name : "", &error)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_ERROR, "NestVmAttach",
                        "lazy attach failed host=%d: %s",
                        static_cast<int>(::gettid()), error.c_str());
#endif
    return false;
  }
  return threads_->Current() != nullptr;
}

bool NativeRuntime::BindCurrentJavaPeer(uint64_t peer) {
  GuestThread *thread = threads_->Current();
  if (thread == nullptr) return false;
  thread->SetJavaThreadPeer(peer);
  return true;
}

void NativeRuntime::DetachJavaThread() {
  GuestThread *thread = threads_->Current();
#if defined(__ANDROID__)
  if (thread != nullptr) {
    NESTVM_VERBOSE_LOGI("NestVmAttach",
                        "detach host=%d g_tid=%u main=%d",
                        static_cast<int>(::gettid()), thread->tid(),
                        thread->is_main() ? 1 : 0);
  }
#endif
  if (thread == nullptr) return;
  if (thread->is_main()) {
    // main GuestThread 跨会话复用；只解除当前 OS 线程绑定。
    threads_->SetCurrentThread(nullptr);
    thread->SetJniAttached(thread->jni_env() != 0);
    return;
  }
  std::string ignored;
  threads_->FinishHostThread(thread, &ignored);
}

NativeCallResult
NativeRuntime::CallInternal(uint64_t address,
                            const std::vector<uint64_t> &arguments) {
  return CallInternal(address, arguments.data(), arguments.size());
}

NativeCallResult
NativeRuntime::CallInternal(uint64_t address,
                            const uint64_t *arguments, size_t count) {
  GuestThread *current = threads_->Current();
  if (current == nullptr && EnsureCurrentJavaThreadAttached()) {
    current = threads_->Current();
  }
  if (current == nullptr) {
    std::vector<uint64_t> copied;
    if (count != 0) copied.assign(arguments, arguments + count);
    return CallAddress(address, copied);
  }
  // 与 GuestThreadManager::Run 一致：步数上限只做失控兜底，不能把正常的
  // 加固库计算/等待循环（实测 umeng Spy.getNativeID）当成失败终止。
  A64CallResult run =
      current->cpu().CallNested(address, arguments, count, 1ull << 40);
#if defined(__ANDROID__)
  if (!run.ok || run.termination != A64CallTermination::kReturned) {
    static std::atomic<int> fail_logs{0};
    if (fail_logs.fetch_add(1) < 80) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmCallEnd",
                          "host=%d g_tid=%u ok=%d term=%d entry=0x%llx first=0x%llx last=0x%llx steps=%llu err=%s",
                          static_cast<int>(::gettid()), current->tid(),
                          run.ok ? 1 : 0, static_cast<int>(run.termination),
                          static_cast<unsigned long long>(address),
                          static_cast<unsigned long long>(run.first_pc),
                          static_cast<unsigned long long>(run.last_pc),
                          static_cast<unsigned long long>(run.steps),
                          run.error.c_str());
    }
  }
#endif
  NativeCallResult result;
  result.ok = run.ok;
  result.value = run.value;
  result.float_value = run.float_value;
  result.double_value = run.double_value;
  result.steps = run.steps;
  result.first_pc = run.first_pc;
  result.last_pc = run.last_pc;
  result.error = std::move(run.error);
  result.termination = run.termination;
  return result;
}

bool NativeRuntime::EnableDirectNativeModule(uint64_t module_base,
                                             std::string *error) {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  for (const auto &module : modules_) {
    if (module == nullptr || module->base() != module_base) continue;
    return module->ApplyFinalProtections(address_space_, error);
  }
  if (error != nullptr)
    *error = "nativevm: direct native module base not found";
  return false;
}

bool NativeRuntime::EnableDirectGuestFunction(uint64_t module_base,
                                              const std::string &name,
                                              std::string *error) {
  std::vector<uint64_t> table;
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    const ElfImage *found = nullptr;
    for (const auto &module : modules_) {
      if (module != nullptr && module->base() == module_base) {
        found = module.get();
        break;
      }
    }
    if (found == nullptr) {
      if (error != nullptr)
        *error = "nativevm: direct guest module base not found";
      return false;
    }
    const GuestSymbol symbol = found->FindSymbol(name);
    if (symbol.address == 0) {
      if (error != nullptr)
        *error = "nativevm: direct guest symbol not found: " + name;
      return false;
    }
    if (!address_space_.IsExecutable(symbol.address)) {
      if (error != nullptr)
        *error = "nativevm: enable direct native module before guest function: " + name;
      return false;
    }
    NoteNativeDirectEntry(symbol.address);
    direct_guest_entries_.insert(symbol.address);
    table.assign(direct_guest_entries_.begin(), direct_guest_entries_.end());
    direct_guest_tables_.push_back(std::move(table));
    direct_guest_table_ = &direct_guest_tables_.back();
    table.clear();
  }
  if (threads_ != nullptr) {
    // 锁外下发，避免线程创建路径与 module_mutex_ 形成锁序反转。
    threads_->SetDirectGuestEntries(direct_guest_table_);
  }
  NESTVM_DEBUG_LOGI("NestVmDirect",
                      "guest function enabled: %s base=0x%llx entries=%zu",
                      name.c_str(),
                      static_cast<unsigned long long>(module_base),
                      direct_guest_entries_.size());
  return true;
}

bool NativeRuntime::EnableDirectGuestAddress(uint64_t address,
                                             std::string* error) {
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  const uintptr_t page_begin =
      static_cast<uintptr_t>(address & ~(page_size - 1));
  const uintptr_t page_end = page_begin + static_cast<uintptr_t>(page_size);
  uint64_t module_base = 0;
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    ElfImage* found = nullptr;
    for (const auto& module : modules_) {
      if (module != nullptr && address >= module->base() &&
          address < module->base() + module->mapped_size()) {
        found = module.get();
        module_base = module->base();
        break;
      }
    }
    if (found == nullptr) {
      if (error != nullptr)
        *error = "nativevm: direct guest address not in loaded module";
      return false;
    }
    // 未直执行的 JIT-only 模块在 guest 语义上是 R+X，但宿主页可能仍是
    // rw- 的 visible-only 映射；必须按宿主是否真正可执行来判断并快照。
    if (!address_space_.IsHostExecutableRange(
            page_begin, static_cast<size_t>(page_end - page_begin))) {
      if (!found->ApplyExecutablePages(page_begin, page_end, address_space_,
                                       error)) {
        return false;
      }
    }
    if (!address_space_.IsHostExecutableRange(
            page_begin, static_cast<size_t>(page_end - page_begin))) {
      if (error != nullptr)
        *error = "nativevm: address not executable after page enable";
      return false;
    }
    NoteNativeDirectEntry(address);
    direct_guest_entries_.insert(address);
    std::vector<uint64_t> table(direct_guest_entries_.begin(),
                                direct_guest_entries_.end());
    direct_guest_tables_.push_back(std::move(table));
    direct_guest_table_ = &direct_guest_tables_.back();
  }
  if (threads_ != nullptr) threads_->SetDirectGuestEntries(direct_guest_table_);
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmDirect",
      "guest address enabled: addr=0x%llx offset=0x%llx base=0x%llx entries=%zu",
      static_cast<unsigned long long>(address),
      static_cast<unsigned long long>(address - module_base),
      static_cast<unsigned long long>(module_base),
      direct_guest_entries_.size());
  return true;
}

bool NativeRuntime::EnableDirectGuestAddresses(
    const std::vector<uint64_t>& addresses, std::string* error) {
  (void)error;
  if (addresses.empty()) return true;
  size_t added = 0;
  size_t skipped = 0;
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    for (uint64_t address : addresses) {
      if (address == 0 || (address & 3u) != 0 ||
          !address_space_.IsExecutable(address)) {
        ++skipped;
        continue;
      }
      NoteNativeDirectEntry(address);
      if (direct_guest_entries_.insert(address).second) ++added;
    }
    if (added > 0) {
      std::vector<uint64_t> table(direct_guest_entries_.begin(),
                                  direct_guest_entries_.end());
      direct_guest_tables_.push_back(std::move(table));
      direct_guest_table_ = &direct_guest_tables_.back();
    }
  }
  if (added > 0 && threads_ != nullptr) {
    threads_->SetDirectGuestEntries(direct_guest_table_);
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmDirect",
        "guest addresses enabled: added=%zu total=%zu skipped=%zu",
        added, direct_guest_entries_.size(), skipped);
  }
  return true;
}

bool NativeRuntime::EnableDirectGuestPage(uint64_t address, std::string* error) {
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  const uintptr_t page_begin =
      static_cast<uintptr_t>(address & ~(page_size - 1));
  const uintptr_t page_end = page_begin + static_cast<uintptr_t>(page_size);
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  ElfImage* found = nullptr;
  uint64_t module_base = 0;
  for (const auto& module : modules_) {
    if (module != nullptr && address >= module->base() &&
        address < module->base() + module->mapped_size()) {
      found = module.get();
      module_base = module->base();
      break;
    }
  }
  if (found == nullptr) {
    if (error != nullptr)
      *error = "nativevm: direct guest page not in loaded module";
    return false;
  }
  // 热点页提升同样必须确认宿主页已经是可执行快照，而不是只检查 guest
  // 语义上的 R+X；否则直执行会在宿主 rw- 页上取指触发 SEGV_ACCERR。
  if (!address_space_.IsHostExecutableRange(
          page_begin, static_cast<size_t>(page_end - page_begin))) {
    if (!found->ApplyExecutablePages(page_begin, page_end, address_space_,
                                     error)) {
      return false;
    }
  }
  if (!address_space_.IsHostExecutableRange(
          page_begin, static_cast<size_t>(page_end - page_begin))) {
    if (error != nullptr)
      *error = "nativevm: direct page not host-executable after snapshot";
    return false;
  }
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmDirect",
      "guest page enabled: addr=0x%llx offset=0x%llx base=0x%llx",
      static_cast<unsigned long long>(address),
      static_cast<unsigned long long>(address - module_base),
      static_cast<unsigned long long>(module_base));
  return true;
}

bool NativeRuntime::EnableDirectGuestImport(uint64_t plt_address,
                                            void* host_target,
                                            std::string* error) {
  return EnableDirectGuestImports({{plt_address, host_target}}, error);
}

bool NativeRuntime::EnableDirectGuestImports(
    const std::vector<std::pair<uint64_t, void*>>& imports,
    std::string* error) {
  if (imports.empty()) return true;
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
    if (error != nullptr) *error = "nativevm: invalid host page size";
    return false;
  }
  // 把每个 import 覆盖的页都登记下来：部分 ELF 的 PLT 槽位步长是 24 字节
  // （16 字节桩 + 8 字节填充），末尾槽位的 16 字节桩可能跨越 4KB 页边界。
  // 需要同时把相邻两页放进可执行快照并一起切 RW/RX，不能只按起始页处理。
  std::set<uintptr_t> touched_pages;
  for (const auto& item : imports) {
    if (item.second == nullptr) {
      if (error != nullptr) *error = "nativevm: direct import host target null";
      return false;
    }
    const uint64_t plt_address = item.first;
    if (plt_address > UINT64_MAX - 16) {
      if (error != nullptr)
        *error = "nativevm: direct import stub address overflow";
      return false;
    }
    const uintptr_t first_page =
        static_cast<uintptr_t>(plt_address & ~(page_size - 1));
    const uintptr_t last_page = static_cast<uintptr_t>(
        (plt_address + 15) & ~(page_size - 1));
    for (uintptr_t page = first_page;; page += page_size) {
      touched_pages.insert(page);
      if (page == last_page) break;
    }
  }
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    ElfImage* found = nullptr;
    for (const auto& item : imports) {
      ElfImage* owner = nullptr;
      for (const auto& module : modules_) {
        if (module != nullptr && item.first >= module->base() &&
            item.first + 16 <= module->base() + module->mapped_size()) {
          owner = module.get();
          break;
        }
      }
      if (owner == nullptr) {
        if (error != nullptr)
          *error = "nativevm: direct import not in loaded module";
        return false;
      }
      if (found == nullptr) {
        found = owner;
      } else if (found != owner) {
        if (error != nullptr)
          *error = "nativevm: direct import batch spans multiple modules";
        return false;
      }
    }
    for (uintptr_t page_begin : touched_pages) {
      const uintptr_t page_end = page_begin + static_cast<uintptr_t>(page_size);
      if (!address_space_.IsHostExecutableRange(page_begin, page_size)) {
        if (!found->ApplyExecutablePages(page_begin, page_end, address_space_,
                                         error)) {
          return false;
        }
      }
    }
    const uint32_t ldr_x16_literal8 = 0x58000050u;  // ldr x16, #8
    const uint32_t br_x16 = 0xD61F0200u;           // br x16
    for (uintptr_t page_begin : touched_pages) {
      if (!address_space_.Protect(page_begin, static_cast<size_t>(page_size),
                                  PROT_READ | PROT_WRITE, error)) {
        return false;
      }
    }
    for (const auto& item : imports) {
      uint8_t stub[16] = {};
      const uint64_t target = reinterpret_cast<uint64_t>(item.second);
      std::memcpy(stub, &ldr_x16_literal8, sizeof(ldr_x16_literal8));
      std::memcpy(stub + 4, &br_x16, sizeof(br_x16));
      std::memcpy(stub + 8, &target, sizeof(target));
      std::memcpy(
          reinterpret_cast<void*>(static_cast<uintptr_t>(item.first)), stub,
          sizeof(stub));
    }
    for (uintptr_t page_begin : touched_pages) {
      __builtin___clear_cache(reinterpret_cast<char*>(page_begin),
                              reinterpret_cast<char*>(page_begin + page_size));
      if (!address_space_.Protect(page_begin, static_cast<size_t>(page_size),
                                  PROT_READ | PROT_EXEC, error)) {
        return false;
      }
    }
    for (const auto& item : imports) {
      NoteNativeDirectEntry(item.first);
      direct_guest_entries_.insert(item.first);
    }
    std::vector<uint64_t> table(direct_guest_entries_.begin(),
                                direct_guest_entries_.end());
    direct_guest_tables_.push_back(std::move(table));
    direct_guest_table_ = &direct_guest_tables_.back();
  }
  if (threads_ != nullptr) threads_->SetDirectGuestEntries(direct_guest_table_);
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmDirect",
      "guest imports enabled: count=%zu total_entries=%zu",
      imports.size(), DirectGuestFunctionCount());
  return true;
}

bool NativeRuntime::ReadGuestU64(uint64_t address, uint64_t *value) const {
  if (value == nullptr) return false;
  return address_space_.ReadU64(static_cast<uintptr_t>(address), value);
}

bool NativeRuntime::ResolveDirectGuestImportToken(const std::string &name,
                                                   uint64_t *token) {
  if (token == nullptr) return false;
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  uint64_t value = 0;
  if (!FindExternalSymbol(name, &value)) return false;
  if (!IsExternalThunkAddress(value)) return false;
  *token = value;
  return true;
}

namespace {
// 每个 compat 外部符号生成 32 字节宿主可执行 stub：
//   ldr x16, #16      ; x16 = token (literal @ +16)
//   ldr x17, #20      ; x17 = bridge (literal @ +24)
//   br  x17
//   nop
//   .quad token
//   .quad NestVmDirectCompatBridge
// 与 guest PLT stub（ldr x16,#8; br x16; .quad stub）配合。
void* BuildDirectExternalStubPage(size_t page_size, size_t capacity) {
  void* page = ::mmap(nullptr, page_size, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (page == MAP_FAILED) return nullptr;
  std::memset(page, 0, page_size);
  return page;
}
}  // namespace

bool NativeRuntime::EnableDirectGuestExternalImports(
    const std::vector<std::pair<uint64_t, uint64_t>> &imports,
    std::string *error) {
  if (imports.empty()) return true;
  const uint64_t page_size64 = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (page_size64 == 0 || (page_size64 & (page_size64 - 1)) != 0 ||
      page_size64 < 32) {
    if (error != nullptr) *error = "nativevm: invalid host page size";
    return false;
  }
  const size_t page_size = static_cast<size_t>(page_size64);
  const size_t stub_size = 32;
  const size_t stub_capacity = page_size / stub_size;
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  std::vector<std::pair<uint64_t, void *>> resolved;
  resolved.reserve(imports.size());
  size_t page_used = stub_capacity;  // 强制首批分配新页（不修改已 RX 的旧页）
  void *stub_page = nullptr;
  bool page_dirty = false;
  auto flush_page = [&]() -> bool {
    if (stub_page == nullptr || !page_dirty) return true;
    __builtin___clear_cache(reinterpret_cast<char *>(stub_page),
                            reinterpret_cast<char *>(stub_page) + page_size);
    if (::mprotect(stub_page, page_size, PROT_READ | PROT_EXEC) != 0) {
      if (error != nullptr) *error = "nativevm: direct compat stub mprotect failed";
      return false;
    }
    page_dirty = false;
    return true;
  };
  for (const auto &item : imports) {
    const uint64_t plt_address = item.first;
    const uint64_t token = item.second;
    if (!IsExternalThunkAddress(token)) {
      if (error != nullptr) *error = "nativevm: invalid direct compat token";
      return false;
    }
    void *stub = nullptr;
    auto found = direct_external_stubs_.find(token);
    if (found != direct_external_stubs_.end()) {
      stub = found->second;
    } else {
      if (stub_page == nullptr || page_used >= stub_capacity) {
        if (!flush_page()) return false;
        stub_page = BuildDirectExternalStubPage(page_size, stub_capacity);
        if (stub_page == nullptr) {
          if (error != nullptr) *error = "nativevm: direct compat stub mmap failed";
          return false;
        }
        page_used = 0;
      }
      uint8_t *base = static_cast<uint8_t *>(stub_page) +
                      page_used * stub_size;
      ++page_used;
      const uint32_t ldr_x16_literal16 = 0x58000090u;  // ldr x16, #16
      const uint32_t ldr_x17_literal20 = 0x580000B1u;  // ldr x17, #20
      const uint32_t br_x17 = 0xD61F0220u;
      const uint32_t nop = 0xD503201Fu;
      const uint64_t bridge =
          reinterpret_cast<uint64_t>(&NestVmDirectCompatBridge);
      std::memcpy(base + 0, &ldr_x16_literal16, 4);
      std::memcpy(base + 4, &ldr_x17_literal20, 4);
      std::memcpy(base + 8, &br_x17, 4);
      std::memcpy(base + 12, &nop, 4);
      std::memcpy(base + 16, &token, 8);
      std::memcpy(base + 24, &bridge, 8);
      stub = base;
      direct_external_stubs_.emplace(token, stub);
      page_dirty = true;
    }
    resolved.emplace_back(plt_address, stub);
  }
  if (!flush_page()) return false;
  return EnableDirectGuestImports(resolved, error);
}

bool NativeRuntime::ReadGuestRange(uint64_t address, void *out,
                                    size_t size) const {
  if (out == nullptr || size == 0) return false;
  return address_space_.Read(static_cast<uintptr_t>(address), out, size);
}

bool NativeRuntime::WriteGuestU64(uint64_t address, uint64_t value) {
  return address_space_.WriteU64(static_cast<uintptr_t>(address), value);
}

bool NativeRuntime::IsKnownExternalToken(uint64_t token) const {
  if (!IsExternalThunkAddress(token)) return false;
  const uint64_t offset = token - g_external_thunk_base;
  if (offset < kExternalFastLow && external_fast_low_[offset] != nullptr) {
    return true;
  }
  if (offset >= 0x10000 && offset - 0x10000 < kExternalFastHigh &&
      external_fast_high_[offset - 0x10000] != nullptr) {
    return true;
  }
  std::lock_guard<ForkSafeRecursiveMutex> lock(module_mutex_);
  return external_names_.find(token) != external_names_.end();
}

bool NativeRuntime::EnsureExternalGuestStubs(const std::vector<uint64_t> &tokens,
                                             std::vector<uint64_t> *stubs,
                                             std::string *error) {
  if (stubs == nullptr) {
    if (error != nullptr) *error = "nativevm: null external stub output";
    return false;
  }
  stubs->assign(tokens.size(), 0);
  if (tokens.empty()) return true;
#if !defined(__aarch64__)
  (void)error;
  return true;
#else
  std::lock_guard<std::mutex> lock(guest_external_stub_mutex_);
  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  if (page_size < 64 || (page_size & (page_size - 1)) != 0) {
    if (error != nullptr) *error = "nativevm: invalid host page size";
    return false;
  }
  constexpr size_t kStubSize = 32;
  const uint32_t ldr_x16_literal16 = 0x58000090u;
  const uint32_t ldr_x17_literal20 = 0x580000B1u;
  const uint32_t br_x17 = 0xD61F0220u;
  const uint32_t nop = 0xD503201Fu;
  const uint64_t bridge =
      reinterpret_cast<uint64_t>(&NestVmDirectCompatBridge);
  for (size_t i = 0; i < tokens.size(); ++i) {
    const uint64_t token = tokens[i];
    if (!IsExternalThunkAddress(token)) continue;
    auto found = guest_external_stubs_.find(token);
    if (found != guest_external_stubs_.end()) (*stubs)[i] = found->second;
  }
  while (true) {
    bool missing = false;
    for (size_t i = 0; i < tokens.size(); ++i) {
      if ((*stubs)[i] == 0) { missing = true; break; }
    }
    if (!missing) break;
    void *mem = ::mmap(nullptr, page_size, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
      if (error != nullptr) *error = "nativevm: external stub mmap failed";
      return false;
    }
    const uintptr_t page_base = reinterpret_cast<uintptr_t>(mem);
    size_t used = 0;
    std::vector<uint64_t> page_tokens;
    std::vector<uint64_t> page_addrs;
    for (size_t i = 0; i < tokens.size(); ++i) {
      if ((*stubs)[i] != 0) continue;
      const uint64_t token = tokens[i];
      if (!IsExternalThunkAddress(token)) continue;
      auto found = guest_external_stubs_.find(token);
      if (found != guest_external_stubs_.end()) {
        (*stubs)[i] = found->second;
        continue;
      }
      if (used + kStubSize > page_size) break;
      uint8_t *stub = reinterpret_cast<uint8_t *>(page_base + used);
      std::memcpy(stub + 0, &ldr_x16_literal16, 4);
      std::memcpy(stub + 4, &ldr_x17_literal20, 4);
      std::memcpy(stub + 8, &br_x17, 4);
      std::memcpy(stub + 12, &nop, 4);
      std::memcpy(stub + 16, &token, 8);
      std::memcpy(stub + 24, &bridge, 8);
      const uint64_t stub_address = page_base + used;
      guest_external_stubs_[token] = stub_address;
      page_tokens.push_back(token);
      page_addrs.push_back(stub_address);
      (*stubs)[i] = stub_address;
      used += kStubSize;
    }
    if (used == 0) {
      ::munmap(mem, page_size);
      if (error != nullptr) *error = "nativevm: no valid external stub tokens";
      return false;
    }
    __builtin___clear_cache(reinterpret_cast<char *>(page_base),
                            reinterpret_cast<char *>(page_base) + page_size);
    if (::mprotect(mem, page_size, PROT_READ | PROT_EXEC) != 0) {
      for (uint64_t token : page_tokens) guest_external_stubs_.erase(token);
      ::munmap(mem, page_size);
      if (error != nullptr) *error = "nativevm: external stub mprotect failed";
      return false;
    }
    if (!address_space_.Register(page_base, page_size, PROT_READ | PROT_EXEC,
                                 "nestvm-ext-stubs", error)) {
      for (uint64_t token : page_tokens) guest_external_stubs_.erase(token);
      ::munmap(mem, page_size);
      return false;
    }
    guest_external_stub_pages_.push_back(
        GuestExternalStubPage{page_base, page_size, used});
  }
  return true;
#endif
}

uint64_t NativeRuntime::EnsureExternalGuestStub(uint64_t token) {
  std::vector<uint64_t> tokens{token};
  std::vector<uint64_t> stubs;
  std::string error;
  if (!EnsureExternalGuestStubs(tokens, &stubs, &error) || stubs.empty()) {
    return 0;
  }
  return stubs[0];
}

bool NativeRuntime::EnableDirectGuestModule(
    uint64_t module_base, const std::vector<uint64_t> &entries,
    std::string *error) {
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
    if (error != nullptr) *error = "nativevm: invalid host page size";
    return false;
  }
  size_t added = 0;
  bool publish = false;
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    ElfImage *found = nullptr;
    for (const auto &module : modules_) {
      if (module != nullptr && module->base() == module_base) {
        found = module.get();
        break;
      }
    }
    if (found == nullptr) {
      if (error != nullptr) *error = "nativevm: direct guest module not found";
      return false;
    }
    // 先完整校验/快照所有纯可执行段；任何一页失败都直接返回，尚未改动的
    // 页继续走 JIT，已改的页本身内容一致仍可被 JIT 正常解释/编译。
    for (const GuestProgramHeader &header : found->program_headers()) {
      if (header.type != 1 || header.memsz == 0) continue;
      if ((header.flags & 1u) == 0) continue;
      if ((header.flags & 2u) != 0) {
        if (error != nullptr) {
          *error = "nativevm: direct module has writable+executable segment";
        }
        return false;
      }
      const uintptr_t seg_begin = static_cast<uintptr_t>(
          module_base + header.vaddr);
      const uintptr_t seg_end = static_cast<uintptr_t>(
          module_base + header.vaddr + header.memsz);
      if (seg_end <= seg_begin) continue;
      const uintptr_t page_begin =
          seg_begin & ~static_cast<uintptr_t>(page_size - 1);
      const uintptr_t page_end =
          (seg_end + page_size - 1) & ~static_cast<uintptr_t>(page_size - 1);
      if (!found->ApplyExecutablePages(page_begin, page_end, address_space_,
                                       error)) {
        return false;
      }
    }
    for (uint64_t address : entries) {
      if (address == 0 || (address & 3u) != 0 ||
          !address_space_.IsExecutable(address)) {
        continue;
      }
      NoteNativeDirectEntry(address);
      if (direct_guest_entries_.insert(address).second) ++added;
    }
    if (added > 0) {
      std::vector<uint64_t> table(direct_guest_entries_.begin(),
                                  direct_guest_entries_.end());
      direct_guest_tables_.push_back(std::move(table));
      direct_guest_table_ = &direct_guest_tables_.back();
      publish = true;
    }
  }
  if (publish && threads_ != nullptr) {
    threads_->SetDirectGuestEntries(direct_guest_table_);
  }
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmModuleDirect",
      "module base=0x%llx direct enabled entries_added=%zu total_entries=%zu",
      static_cast<unsigned long long>(module_base), added,
      direct_guest_entries_.size());
  return true;
}

uint64_t NativeRuntime::EnsureDirectGuestCallStub(uint64_t guest_target) {
#if !defined(__aarch64__)
  (void)guest_target;
  return 0;
#else
  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  auto found = direct_guest_call_stubs_.find(guest_target);
  if (found != direct_guest_call_stubs_.end()) return found->second;
  void *page = ::mmap(nullptr, page_size, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (page == MAP_FAILED) return 0;
  const uint32_t ldr_x16_literal16 = 0x58000090u;
  const uint32_t ldr_x17_literal20 = 0x580000B1u;
  const uint32_t br_x17 = 0xD61F0220u;
  const uint32_t nop = 0xD503201Fu;
  const uint64_t bridge =
      reinterpret_cast<uint64_t>(&NestVmDirectGuestCallBridge);
  uint8_t *base = static_cast<uint8_t *>(page);
  std::memcpy(base + 0, &ldr_x16_literal16, 4);
  std::memcpy(base + 4, &ldr_x17_literal20, 4);
  std::memcpy(base + 8, &br_x17, 4);
  std::memcpy(base + 12, &nop, 4);
  std::memcpy(base + 16, &guest_target, 8);
  std::memcpy(base + 24, &bridge, 8);
  __builtin___clear_cache(reinterpret_cast<char *>(base),
                          reinterpret_cast<char *>(base) + 32);
  if (::mprotect(page, page_size, PROT_READ | PROT_EXEC) != 0) {
    ::munmap(page, page_size);
    return 0;
  }
  const uint64_t stub_address = reinterpret_cast<uint64_t>(page);
  direct_guest_call_stubs_.emplace(guest_target, stub_address);
  direct_guest_stub_targets_.emplace(stub_address, guest_target);
  return stub_address;
#endif
}

uint64_t NativeRuntime::ResolveDirectGuestCallStub(uint64_t stub_address) {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  auto found = direct_guest_stub_targets_.find(stub_address);
  return found == direct_guest_stub_targets_.end() ? 0 : found->second;
}

bool NativeRuntime::EnableDirectGuestCallImport(uint64_t plt_address,
                                                uint64_t guest_target,
                                                std::string *error) {
#if !defined(__aarch64__)
  (void)plt_address;
  (void)guest_target;
  if (error != nullptr) *error = "nativevm: guest call bridge needs aarch64";
  return false;
#else
  const uint64_t stub_address = EnsureDirectGuestCallStub(guest_target);
  if (stub_address == 0) {
    if (error != nullptr) *error = "nativevm: guest call stub failed";
    return false;
  }
  std::vector<std::pair<uint64_t, void *>> batch;
  batch.emplace_back(plt_address, reinterpret_cast<void *>(stub_address));
  return EnableDirectGuestImports(batch, error);
#endif
}

void NativeRuntime::NoteNonDirectGuestModule(uint64_t module_base) {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  std::vector<NonDirectCodeRange> ranges;
  if (const auto *old = non_direct_ranges_.load(std::memory_order_acquire)) {
    ranges = *old;
  }
  bool changed = false;
  for (const auto &module : modules_) {
    if (module == nullptr || module->base() != module_base) continue;
    for (const GuestProgramHeader &header : module->program_headers()) {
      if (header.type != 1 || (header.flags & 1u) == 0 || header.memsz == 0) {
        continue;
      }
      const uint64_t begin = module_base + header.vaddr;
      const uint64_t end = begin + header.memsz;
      if (end <= begin) continue;
      for (uint64_t page = begin >> 12; page < ((end + 4095) >> 12); ++page) {
        NoteNonDirectBloomPage(page);
      }
      bool exists = false;
      for (const auto &r : ranges) {
        if (r.begin == begin && r.end == end) { exists = true; break; }
      }
      if (!exists) {
        ranges.push_back({begin, end});
        changed = true;
      }
    }
    break;
  }
  if (!changed) return;
  std::sort(ranges.begin(), ranges.end(),
            [](const NonDirectCodeRange &a, const NonDirectCodeRange &b) {
              return a.begin < b.begin;
            });
  std::vector<NonDirectCodeRange> merged;
  for (const auto &r : ranges) {
    if (!merged.empty() && r.begin <= merged.back().end) {
      merged.back().end = std::max(merged.back().end, r.end);
    } else {
      merged.push_back(r);
    }
  }
  non_direct_range_tables_.push_back(std::move(merged));
  non_direct_ranges_.store(&non_direct_range_tables_.back(),
                           std::memory_order_release);
}

bool NativeRuntime::IsNonDirectGuestCodePointer(uint64_t value) const {
  if (value < 0x10000) return false;
  if (!MaybeNonDirectBloomPage(value >> 12)) return false;
  const auto *ranges = non_direct_ranges_.load(std::memory_order_acquire);
  if (ranges == nullptr) return false;
  auto it = std::upper_bound(
      ranges->begin(), ranges->end(), value,
      [](uint64_t v, const NonDirectCodeRange &r) { return v < r.begin; });
  if (it == ranges->begin()) return false;
  --it;
  return value >= it->begin && value < it->end;
}

uint64_t NativeRuntime::RewriteDirectGuestCodePointer(uint64_t value) {
  if (!IsNonDirectGuestCodePointer(value)) return value;
  const uint64_t stub = EnsureDirectGuestCallStub(value);
  return stub != 0 ? stub : value;
}

void NativeRuntime::RegisterDirectGuestModule(uint64_t module_base,
                                              const std::string& host_path) {
#if defined(__ANDROID__)
  if (direct_auto_optimizer_ != nullptr) {
    direct_auto_optimizer_->OnModuleRegistered(module_base, host_path);
  }
#else
  (void)module_base;
  (void)host_path;
#endif
}

void NativeRuntime::UnregisterDirectGuestModule(uint64_t module_base) {
  uint64_t mapped_size = 0;
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    for (const auto& module : modules_) {
      if (module != nullptr && module->base() == module_base) {
        mapped_size = module->mapped_size();
        break;
      }
    }
  }
  if (direct_auto_optimizer_ != nullptr) {
    direct_auto_optimizer_->OnModuleUnloaded(module_base);
  }
  if (mapped_size == 0) return;
  const uint64_t module_end = module_base + mapped_size;
  bool changed = false;
  bool publish = false;
  {
    std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
    for (auto it = direct_guest_entries_.begin();
         it != direct_guest_entries_.end();) {
      if (*it >= module_base && *it < module_end) {
        it = direct_guest_entries_.erase(it);
        changed = true;
      } else {
        ++it;
      }
    }
    if (changed) {
      std::vector<uint64_t> table(direct_guest_entries_.begin(),
                                  direct_guest_entries_.end());
      direct_guest_tables_.push_back(std::move(table));
      direct_guest_table_ = &direct_guest_tables_.back();
      publish = true;
    }
  }
  if (publish && threads_ != nullptr) {
    threads_->SetDirectGuestEntries(direct_guest_table_);
  }
}

size_t NativeRuntime::DirectGuestFunctionCount() const {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  return direct_guest_entries_.size();
}

NativeCallResult
NativeRuntime::CallExportDirect(const std::string &name,
                                const std::vector<uint64_t> &arguments) {
  NativeCallResult result;
  GuestSymbol symbol;
  if (!FindExport(name, &symbol)) {
    result.error = "nativevm: direct export not found: " + name;
    return result;
  }
  if (!address_space_.IsExecutable(symbol.address)) {
    result.error = "nativevm: export is not direct-enabled: " + name;
    return result;
  }
  if (arguments.size() > 8) {
    result.error = "nativevm: direct export supports at most 8 integer args";
    return result;
  }
  result.first_pc = symbol.address;
  result.last_pc = symbol.address;
  result.termination = A64CallTermination::kReturned;
#if defined(__aarch64__)
  uint64_t a[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  for (size_t i = 0; i < arguments.size(); ++i) a[i] = arguments[i];
  const uintptr_t address = static_cast<uintptr_t>(symbol.address);
  uint64_t value = 0;
  switch (arguments.size()) {
    case 0:
      value = reinterpret_cast<uint64_t (*)()>(address)();
      break;
    case 1:
      value = reinterpret_cast<uint64_t (*)(uint64_t)>(address)(a[0]);
      break;
    case 2:
      value = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(address)(
          a[0], a[1]);
      break;
    case 3:
      value = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t)>(
          address)(a[0], a[1], a[2]);
      break;
    case 4:
      value = reinterpret_cast<uint64_t (*)(
          uint64_t, uint64_t, uint64_t, uint64_t)>(address)(
          a[0], a[1], a[2], a[3]);
      break;
    case 5:
      value = reinterpret_cast<uint64_t (*)(
          uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)>(address)(
          a[0], a[1], a[2], a[3], a[4]);
      break;
    case 6:
      value = reinterpret_cast<uint64_t (*)(
          uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
          uint64_t)>(address)(a[0], a[1], a[2], a[3], a[4], a[5]);
      break;
    case 7:
      value = reinterpret_cast<uint64_t (*)(
          uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
          uint64_t)>(address)(a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
      break;
    default:
      value = reinterpret_cast<uint64_t (*)(
          uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
          uint64_t, uint64_t)>(address)(
          a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
      break;
  }
  result.ok = true;
  result.value = value;
  return result;
#else
  result.error = "nativevm: direct execution requires AArch64 host";
  return result;
#endif
}

NativeCallResult
NativeRuntime::CallInternalAbi(uint64_t address,
                               const uint64_t *gp, size_t gp_count,
                               const uint64_t *fp, size_t fp_count,
                               const uint64_t *stack, size_t stack_count) {
  GuestThread *current = threads_->Current();
  if (current == nullptr && EnsureCurrentJavaThreadAttached()) {
    current = threads_->Current();
  }
  if (current == nullptr) {
    std::vector<uint64_t> flat;
    for (size_t i = 0; i < gp_count; ++i) flat.push_back(gp[i]);
    for (size_t i = 0; i < stack_count; ++i) flat.push_back(stack[i]);
    return CallAddress(address, flat);
  }
  A64CallResult run = current->cpu().CallTypedNested(
      address, gp, gp_count, fp, fp_count, stack, stack_count, 1ull << 40);
#if defined(__ANDROID__)
  if (DiagTlsHeldMutexCount() > 0) {
    static std::atomic<int> held_logs{0};
    if (held_logs.fetch_add(1) < 40) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmHeld",
                          "host=%d g_tid=%u held=%d ok=%d term=%d entry=0x%llx first=0x%llx last=0x%llx value=0x%llx err=%s",
                          static_cast<int>(::gettid()), current->tid(),
                          DiagTlsHeldMutexCount(), run.ok ? 1 : 0,
                          static_cast<int>(run.termination),
                          static_cast<unsigned long long>(address),
                          static_cast<unsigned long long>(run.first_pc),
                          static_cast<unsigned long long>(run.last_pc),
                          static_cast<unsigned long long>(run.value),
                          run.error.c_str());
    }
    DiagTlsResetHeld();
  }
#endif
  NativeCallResult result;
  result.ok = run.ok;
  result.value = run.value;
  result.float_value = run.float_value;
  result.double_value = run.double_value;
  result.steps = run.steps;
  result.first_pc = run.first_pc;
  result.last_pc = run.last_pc;
  result.error = std::move(run.error);
  result.termination = run.termination;
  return result;
}

bool NativeRuntime::ResolveTlsdesc(ElfImage &image, std::string *error) {
  if (image.tlsdesc_relocations().empty())
    return true;
  auto resolver = external_symbols_.find("__tlsdesc_resolve");
  if (resolver == external_symbols_.end()) {
    if (error != nullptr)
      *error = "nativevm: TLSDESC resolver unavailable";
    return false;
  }
  for (const GuestTlsdescRelocation &relocation : image.tlsdesc_relocations()) {
    if (!address_space_.WriteU64(relocation.target, resolver->second) ||
        !address_space_.WriteU64(relocation.target + 8, 0)) {
      if (error != nullptr)
        *error = "nativevm: invalid TLSDESC target";
      return false;
    }
    tlsdesc_entries_[relocation.target] = relocation;
  }
  return true;
}

bool NativeRuntime::ResolveIfuncs(ElfImage &image, std::string *error) {
  for (const GuestIfuncRelocation &relocation : image.ifunc_relocations()) {
    NativeCallResult resolver = CallInternal(relocation.resolver, {});
    if (!resolver.ok) {
      if (error != nullptr) {
        *error = "nativevm: IFUNC resolver failed: " + resolver.error;
      }
      return false;
    }
    if (!address_space_.WriteU64(relocation.target, resolver.value)) {
      if (error != nullptr) {
        *error = "nativevm: IFUNC target outside image";
      }
      return false;
    }
  }
  return true;
}

} // namespace nestvm::nativevm
