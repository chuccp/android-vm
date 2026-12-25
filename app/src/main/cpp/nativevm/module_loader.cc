#include "nativevm/native_runtime.h"
#include "runtime_lib/diag_log.h"
#include "nativevm/a64_cpu.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <ctype.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cerrno>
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
  std::lock_guard<std::recursive_mutex> module_lock(module_mutex_);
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

uint64_t NativeRuntime::ResolveDlopen(uint64_t path_address, int flags) {
  std::lock_guard<std::recursive_mutex> module_lock(module_mutex_);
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
  __android_log_print(ANDROID_LOG_INFO, "NestVmDlopen", "dlopen path=%s flags=0x%x",
                      path.c_str(), flags);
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
    std::string reserve_error;
    address_space_.Reserve(0x1000, PROT_READ, projected, &reserve_error,
                           GuestMemoryKind::kGeneric, 1);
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
  std::lock_guard<std::recursive_mutex> module_lock(module_mutex_);
  dl_error_ = 0;
  if (name_address == 0) {
    dl_error_ = AllocateGuestString("nativevm: dlsym null symbol", nullptr);
    return 0;
  }
  const uint64_t length = GuestCStringLength(name_address);
  std::string name(length, '\0');
  if (length != 0)
    address_space_.Read(name_address, name.data(), length);
  __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym",
                      "call h=0x%llx name=%s",
                      (unsigned long long)handle, name.c_str());
  uint64_t dlsym_ret = 0;
  if (handle != 0 && handle != 1) {
    if (dl_platform_handles_.find(handle) != dl_platform_handles_.end()) {
      uint64_t external = 0;
      if (FindExternalSymbol(name, &external)) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym",
                            "platform hit %s=0x%llx", name.c_str(),
                            (unsigned long long)external);
#if defined(__ANDROID__)
        if (name.find("OatVersion") != std::string::npos)
          __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym",
                              "hit %s=0x%llx", name.c_str(),
                              static_cast<unsigned long long>(external));
#endif
        return external;
      }
#if defined(__ANDROID__)
      if (name.find("art") != std::string::npos ||
          name.find("Art") != std::string::npos ||
          name.find("Dex") != std::string::npos ||
          name.find("Oat") != std::string::npos)
        __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym", "miss %s",
                            name.c_str());
#endif
      __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym",
                          "platform miss %s", name.c_str());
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
        if (symbol.address != 0) {
          __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym",
                              "module hit %s=0x%llx", name.c_str(),
                              (unsigned long long)symbol.address);
          return symbol.address;
        }
        break;
      }
    }
  } else {
    for (const auto &module : modules_) {
      if (dl_global_modules_.find(module->base()) == dl_global_modules_.end()) {
        continue;
      }
      GuestSymbol symbol = module->FindSymbol(name);
      if (symbol.address != 0) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym",
                            "global module hit %s=0x%llx", name.c_str(),
                            (unsigned long long)symbol.address);
        return symbol.address;
      }
    }
  }
  uint64_t external = 0;
  if (FindExternalSymbol(name, &external)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym",
                        "external hit %s=0x%llx", name.c_str(),
                        (unsigned long long)external);
    return external;
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmDlsym",
                      "overall miss %s", name.c_str());
  dl_error_ =
      AllocateGuestString("nativevm: Guest symbol not found: " + name, nullptr);
  return 0;
}

int NativeRuntime::ResolveDlclose(uint64_t handle, A64Cpu &cpu,
                                  std::string *error) {
  std::lock_guard<std::recursive_mutex> module_lock(module_mutex_);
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
  std::lock_guard<std::recursive_mutex> module_lock(module_mutex_);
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
    if (it->second.module.value == generation) {
      it = exports_.erase(it);
    } else {
      ++it;
    }
  }
  path_strings_.erase(module_base);
  dl_phdr_infos_.erase(module_base);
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
  __android_log_print(ANDROID_LOG_INFO, "NestVmApi",
                      "dl_iterate_phdr cb=0x%llx data=0x%llx mods=%zu",
                      (unsigned long long)callback, (unsigned long long)data,
                      modules_.size());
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
  return static_cast<int64_t>(modules_.size());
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
                                     bool allow_unresolved_symbols) {
  std::lock_guard<std::recursive_mutex> module_lock(module_mutex_);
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
  // （Android 15 / API 35 为 "244"）。libjiagu 等原生壳通过 dlsym(libart.so)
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
        auto exported = exports_.find(name);
        if (exported != exports_.end()) {
          *address = exported->second.address;
          if (is_ifunc != nullptr) *is_ifunc = exported->second.is_ifunc;
          return true;
        }
        auto platform = external_symbols_.find(name);
        if (platform != external_symbols_.end()) {
          *address = platform->second;
          if (is_ifunc != nullptr) *is_ifunc = false;
          if (name.find("stack_chk") != std::string_view::npos) {
            __android_log_print(ANDROID_LOG_ERROR, "NestVmChkTrace",
                                "resolve-platform name=%.*s addr=0x%llx",
                                (int)name.size(), name.data(),
                                (unsigned long long)*address);
          }
          return true;
        }
        if (name.find("stack_chk") != std::string_view::npos) {
          __android_log_print(ANDROID_LOG_ERROR, "NestVmChkTrace",
                              "resolve-FAIL name=%.*s",
                              (int)name.size(), name.data());
        }
        return false;
      };
  std::unique_ptr<ElfImage> image = ElfImage::LoadWithResolver(
      address_space_, elf, guest_path, std::move(resolver), generation, &error,
      [this](uint64_t size, uint64_t alignment) {
        return threads_->ReserveTlsOffset(size, alignment);
      },
      allow_unresolved_symbols);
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
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                      "loaded %s base=0x%llx bias=0x%llx size=0x%llx",
                      guest_path.c_str(),
                      (unsigned long long)loaded->base(),
                      (unsigned long long)loaded->load_bias(),
                      (unsigned long long)loaded->mapped_size());
#endif
  if (guest_path.find("libnesec.so") != std::string::npos) {
#if defined(__ANDROID__)
    char nj[8] = {0};
    if (__system_property_get("debug.nestvm.nojitnesec", nj) > 0 && nj[0] == '1') {
      g_debug_nojit_begin = loaded->base();
      g_debug_nojit_end = loaded->base() + loaded->mapped_size();
      __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                          "nojitnesec begin=0x%llx end=0x%llx",
                          (unsigned long long)g_debug_nojit_begin,
                          (unsigned long long)g_debug_nojit_end);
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
      __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                          "nojitname=%s begin=0x%llx end=0x%llx", nojit_name,
                          (unsigned long long)g_debug_nojit_begin,
                          (unsigned long long)g_debug_nojit_end);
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
#if defined(__ANDROID__)
  if (guest_path.find("libnesec") != std::string::npos) {
    uint64_t probe = 0;
    address_space_.Read(loaded->base() + 0xc65d0, &probe, 8);
    __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                        "probe0 @init=0x%llx", (unsigned long long)probe);
    for (uint64_t off : {0xc0000ull, 0xc4000ull, 0xc6600ull, 0xc7000ull, 0xd0000ull}) {
      uint64_t v = 0;
      address_space_.Read(loaded->base() + off, &v, 8);
      __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                          "probe @0x%llx=0x%llx", (unsigned long long)off,
                          (unsigned long long)v);
    }
    uint32_t code[4] = {};
    address_space_.Read(loaded->base() + 0xbc600, code, 16);
    __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                        "code@bc600: %08x %08x %08x %08x", code[0], code[1],
                        code[2], code[3]);
    FILE *fp = fopen("/data/user/0/com.nestvm.host/files/nesec_dump.bin", "wb");
    int dumped_pages = 0;
    int failed_pages = 0;
    if (fp != nullptr) {
      std::vector<uint8_t> page(0x1000);
      for (uint64_t off = 0; off < loaded->mapped_size(); off += 0x1000) {
        size_t len = std::min<uint64_t>(0x1000, loaded->mapped_size() - off);
        if (address_space_.Read(loaded->base() + off, page.data(), len)) {
          fwrite(page.data(), 1, len, fp);
          ++dumped_pages;
        } else {
          std::vector<uint8_t> zeros(len, 0);
          fwrite(zeros.data(), 1, len, fp);
          ++failed_pages;
        }
      }
      fclose(fp);
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                        "dump fp=%p pages=%d failed=%d", fp, dumped_pages,
                        failed_pages);
  }
#endif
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
#if defined(__ANDROID__)
          __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                              "inner plt bridge slot164 -> 0x%llx fixed=%d",
                              (unsigned long long)(image_base + 0x96864), fixed);
#endif
        }
      }
    }
  }
  for (const auto &symbol : loaded->symbols()) {
    // 全局导出保持加载顺序先到先得；后加载模块不能反向覆盖已解析符号。
    exports_.emplace(symbol.first, symbol.second);
  }
  auto cxa_throw = exports_.find("__cxa_throw");
  if (cxa_throw != exports_.end() && cxa_throw->second.address != 0) {
    SetDiagThrowPc(cxa_throw->second.address);
  }
  next_module_generation_ =
      generation == std::numeric_limits<uint32_t>::max() ? 0 : generation + 1;
  result.ok = true;
  return result;
}

NativeLoadResult NativeRuntime::LoadWithDependencies(
    const std::vector<uint8_t> &elf, const std::string &guest_path,
    GuestLibraryResolver resolver, bool run_initializers) {
  std::lock_guard<std::recursive_mutex> module_lock(module_mutex_);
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
  for (const std::string &path : load_order) {
    const auto existing = find_loaded(path);
    if (existing != modules_.end()) {
      loaded_images.push_back(existing->get());
      continue;
    }
    NativeLoadResult image_result = Load(graph[path], path, false, false, true);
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
  }

  std::map<std::string, uint64_t, std::less<>> relocation_symbols = external_symbols_;
  for (const auto &entry : exports_) {
    relocation_symbols[entry.first] = entry.second.address;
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
