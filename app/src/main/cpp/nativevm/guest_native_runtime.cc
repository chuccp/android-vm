#include "nativevm/guest_native_runtime.h"

#include <sys/mman.h>
#include <unistd.h>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <cerrno>
#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <set>
#include <utility>

#include "nativevm/guest_format.h"
#include "nativevm/guest_math.h"
#include "nativevm/guest_string.h"

namespace dexvm::nativevm {
namespace {

int EmitGuestLog(int priority, const std::string& tag,
                 const std::string& message) {
#if defined(__ANDROID__)
  return __android_log_write(priority, tag.c_str(), message.c_str());
#else
  std::fprintf(stderr, "[guest:%d:%s] %s\n", priority, tag.c_str(),
               message.c_str());
  return static_cast<int>(
      std::min<size_t>(message.size(), static_cast<size_t>(INT_MAX)));
#endif
}

}  // namespace

GuestNativeRuntime::GuestNativeRuntime()
    : threads_(std::make_unique<GuestThreadManager>(
          address_space_, [this](uint64_t token, A64Cpu& cpu, std::string* error) {
            return HandleExternal(token, cpu, error);
          },
          [this](A64Cpu& cpu, std::string* error) {
            return HandleGuestSyscall(cpu, error);
          })) {
  signals_ =
      std::make_unique<GuestSignalDispatcher>(address_space_, *threads_);
  threads_->SetBoundaryCheck(
      [this](A64Cpu& cpu, std::string* error) {
        return signals_->CheckPending(cpu, error);
      });
  threads_->SetFaultHandler(
      [this](A64FaultKind kind, A64Cpu& cpu, std::string* error) {
        return signals_->HandleFault(kind, cpu, error);
      });
  syscalls_ = std::make_unique<GuestSyscallDispatcher>(
      address_space_, *threads_, 4096);
  environment_ = {
      {"PATH", "/system/bin"},
      {"ANDROID_ROOT", "/system"},
      {"ANDROID_DATA", "/data"},
  };
  threads_->SetExitCallback(
      [this](GuestThread& thread, A64Cpu& cpu, std::string* error) {
        return RunThreadKeyDestructors(thread, cpu, error);
      });
  const char* symbols[] = {
      "__cxa_finalize",       "__cxa_atexit",      "__register_atfork",
      "dlopen",               "dlsym",             "dlclose",
      "dlerror",              "dladdr",            "dl_iterate_phdr",
      "__android_log_print",  "__android_log_write", "__android_log_vprint",
      "__android_log_assert", "__android_log_buf_print",
      "__stack_chk_fail",     "fopen",             "fgets",
      "strtol",               "fclose",            "getpid",
      "fread",                "__fread_chk",
      "__sF",
      "memset",               "strlen",            "memcpy",
      "strcmp",               "fwrite",            "vfprintf",
      "fputc",                "vasprintf",         "android_set_abort_message",
      "openlog",              "syslog",            "closelog",
      "abort",                "malloc",            "free",
      "posix_memalign",       "realloc",           "memcmp",
      "memmove",              "memchr",            "snprintf",
      "vsnprintf",            "sprintf",           "vsprintf",
      "__snprintf_chk",       "__vsnprintf_chk",   "__sprintf_chk",
      "__vsprintf_chk",
      "read",                 "write",             "open",
      "__read_chk",
      "__open_2",
      "openat",               "close",             "lseek",
      "__clear_cache",
      "pread",                "pwrite",            "fstat",
      "stat",                 "lstat",             "fstatat",
      "mmap",
      "mmap64",               "munmap",            "mprotect",
      "msync",
      "fcntl",                "dup",               "dup2",
      "pipe",                 "pipe2",             "socket",
      "socketpair",           "shutdown",          "clock_gettime",
      "gettimeofday",         "nanosleep",         "getrandom",
      "ftruncate",            "access",
      "faccessat",            "readlinkat",        "mkdirat",
      "unlinkat",             "unlink",             "getcwd",
      "__getcwd_chk",
      "getpagesize",          "uname",             "getppid",
      "getuid",               "geteuid",           "getgid",
      "getegid",              "prctl",             "ptrace",
      "getresuid",            "getresgid",
      "getgroups",
      "getsid",               "getpgid",           "getpgrp",
      "sched_getaffinity",
      "__sched_cpucount",
      "__readlink_chk",
      "sysinfo",
      "sysconf",              "sched_yield",
      "pthread_mutex_init",   "pthread_mutex_destroy",
      "pthread_mutex_lock",   "pthread_mutex_trylock",
      "pthread_mutex_timedlock", "pthread_mutex_timedlock_monotonic_np",
      "pthread_mutex_clocklock", "pthread_mutex_unlock",
      "pthread_mutexattr_init", "pthread_mutexattr_destroy",
      "pthread_mutexattr_gettype", "pthread_mutexattr_settype",
      "pthread_mutexattr_getpshared", "pthread_mutexattr_setpshared",
      "pthread_mutexattr_getprotocol", "pthread_mutexattr_setprotocol",
      "pthread_attr_init",     "pthread_attr_destroy",
      "pthread_attr_getdetachstate", "pthread_attr_setdetachstate",
      "pthread_attr_getstacksize", "pthread_attr_setstacksize",
      "pthread_attr_getstack", "pthread_attr_setstack",
      "pthread_attr_getguardsize", "pthread_attr_setguardsize",
      "pthread_attr_getschedpolicy", "pthread_attr_setschedpolicy",
      "pthread_attr_getschedparam", "pthread_attr_setschedparam",
      "pthread_attr_getinheritsched", "pthread_attr_setinheritsched",
      "pthread_attr_getscope", "pthread_attr_setscope",
      "pthread_cond_init",    "pthread_cond_destroy",
      "pthread_condattr_init", "pthread_condattr_destroy",
      "pthread_condattr_getclock", "pthread_condattr_setclock",
      "pthread_condattr_getpshared", "pthread_condattr_setpshared",
      "pthread_cond_wait",    "pthread_cond_timedwait",
      "pthread_cond_timedwait_monotonic_np", "pthread_cond_clockwait",
      "pthread_cond_signal",  "pthread_cond_broadcast",
      "pthread_rwlock_init",  "pthread_rwlock_destroy",
      "pthread_rwlock_rdlock", "pthread_rwlock_tryrdlock",
      "pthread_rwlock_timedrdlock", "pthread_rwlock_timedrdlock_monotonic_np",
      "pthread_rwlock_clockrdlock",
      "pthread_rwlock_wrlock", "pthread_rwlock_trywrlock",
      "pthread_rwlock_timedwrlock", "pthread_rwlock_timedwrlock_monotonic_np",
      "pthread_rwlock_clockwrlock",
      "pthread_rwlock_unlock", "pthread_barrier_init",
      "pthread_rwlockattr_init", "pthread_rwlockattr_destroy",
      "pthread_rwlockattr_getpshared", "pthread_rwlockattr_setpshared",
      "pthread_rwlockattr_getkind_np", "pthread_rwlockattr_setkind_np",
      "pthread_barrier_destroy", "pthread_barrier_wait",
      "pthread_barrierattr_init", "pthread_barrierattr_destroy",
      "pthread_barrierattr_getpshared", "pthread_barrierattr_setpshared",
      "pthread_spin_init",     "pthread_spin_destroy",
      "pthread_spin_lock",     "pthread_spin_trylock",
      "pthread_spin_unlock",
      "calloc",               "pthread_getspecific", "pthread_once",
      "pthread_setspecific",  "pthread_key_delete", "pthread_key_create",
      "getauxval",            "__system_property_get", "strncmp",
      "getenv",               "setenv",             "unsetenv",
      "clearenv",
      "memfd_create",         "fprintf",           "fflush",
      "pthread_create",       "pthread_join",
      "pthread_detach",        "pthread_self",     "pthread_equal",
      "pthread_exit",          "__errno",          "syscall",
      "signal",                "sigaction",        "sigprocmask",
      "pthread_sigmask",       "raise",            "kill",
      "tgkill",                "pthread_kill",     "sigpending",
      "sigsuspend",            "sigwait",          "sigwaitinfo",
      "sigtimedwait",          "sigaltstack",      "sigemptyset",
      "sigfillset",            "sigaddset",        "sigdelset",
      "sigismember",           "sigreturn",        "__restore_rt",
      "alarm",                 "setitimer",         "getitimer",
      "__tls_get_addr",        "__tlsdesc_resolve",
      "pthread_getattr_np",    "pthread_gettid_np",
      "pthread_setname_np",    "pthread_getname_np",
      "pthread_setschedparam", "pthread_getschedparam", "pthread_setschedprio",
      "pthread_setaffinity_np", "pthread_getaffinity_np",
      "__pthread_cleanup_push", "__pthread_cleanup_pop",
      "__futex_wait",          "__futex_wait_ex",   "__futex_wake",
      "__futex_wake_ex",       "__futex_requeue",
  };
  uint64_t token = kExternalThunkBase + 1;
  for (const char* symbol : symbols) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  }
  VisitGuestMathSymbols([&](const std::string& symbol) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  });
  VisitGuestStringSymbols([&](const std::string& symbol) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  });
  const char* compatibility_symbols[] = {
      "__assert2",     "__memcpy_chk", "__memset_chk", "__readlinkat_chk",
      "__write_chk",   "_exit",        "accept",       "bind",
      "closedir",      "connect",      "dprintf",      "execv",
      "fork",          "fputs",        "getrlimit",    "getsockname",
      "getxattr",      "listen",       "opendir",      "pclose",
      "popen",         "readdir",      "realpath",     "sscanf",
      "statfs",        "statvfs",      "strtod",       "strtof",
      "strtold",       "swprintf",     "waitpid",      "wcslen",
      "wcstod",        "wcstof",       "wcstol",       "wcstold",
      "wcstoll",       "wcstoul",      "wcstoull",     "wmemchr",
      "wmemcmp",
  };
  for (const char* symbol : compatibility_symbols) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  }
  std::string environment_error;
  if (!RebuildGuestEnvironment(&environment_error)) {
    std::fprintf(stderr, "nativevm: %s\n", environment_error.c_str());
  }
}

bool GuestNativeRuntime::RebuildGuestEnvironment(std::string* error) {
  std::vector<std::pair<std::string, std::string>> entries;
  {
    std::lock_guard<std::mutex> lock(environment_mutex_);
    for (const auto& entry : environment_) {
      entries.push_back(entry);
    }
  }
  constexpr uint64_t kStorageSize = 0x4000;
  constexpr uint64_t kVectorOffset = 0x2000;
  if (guest_environ_storage_ == 0) {
    void* storage = address_space_.Reserve(
        kStorageSize, PROT_READ | PROT_WRITE, "guest-environ", error);
    if (storage == nullptr) return false;
    guest_environ_storage_ = reinterpret_cast<uint64_t>(storage);
  }
  std::vector<uint64_t> pointers;
  pointers.reserve(entries.size());
  for (const auto& entry : entries) {
    const uint64_t string_address =
        AllocateGuestString(entry.first + "=" + entry.second, error);
    if (string_address == 0) return false;
    pointers.push_back(string_address);
  }
  if (pointers.size() >= kVectorOffset / sizeof(uint64_t)) {
    if (error != nullptr) *error = "nativevm: Guest environment overflow";
    return false;
  }
  const uint64_t vector_address = guest_environ_storage_ + kVectorOffset;
  for (size_t index = 0; index < pointers.size(); ++index) {
    address_space_.WriteU64(vector_address + index * sizeof(uint64_t),
                            pointers[index]);
  }
  address_space_.WriteU64(
      vector_address + pointers.size() * sizeof(uint64_t), 0);
  address_space_.WriteU64(guest_environ_storage_, vector_address);
  external_symbols_["environ"] = guest_environ_storage_;
  external_symbols_["__environ"] = guest_environ_storage_;
  return true;
}

uint64_t GuestNativeRuntime::AllocateGuest(size_t size, size_t alignment,
                                           std::string* error) {
  if (size == 0) size = 1;
  if (alignment < 16) alignment = 16;
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (alignment > page_size || (alignment & (alignment - 1)) != 0) {
    alignment = page_size;
  }
  const size_t mapped_size =
      static_cast<size_t>((size + page_size - 1) & ~(page_size - 1));
  void* allocation = address_space_.Reserve(
      mapped_size, PROT_READ | PROT_WRITE, "guest-heap", error,
      GuestMemoryKind::kHeap);
  if (allocation == nullptr) return 0;
  const uint64_t address = reinterpret_cast<uint64_t>(allocation);
  {
    std::lock_guard<std::mutex> lock(allocation_mutex_);
    allocations_[address] = mapped_size;
  }
  return address;
}

uint64_t GuestNativeRuntime::AllocateGuestString(const std::string& value,
                                                 std::string* error) {
  uint64_t address = AllocateGuest(value.size() + 1, 8, error);
  if (address == 0) return 0;
  if (!address_space_.Write(address, value.c_str(), value.size() + 1)) {
    if (error != nullptr) *error = "nativevm: failed to write guest string";
    return 0;
  }
  return address;
}

bool GuestNativeRuntime::ResolveGuestRam(uint64_t address, uint64_t* begin,
                                         uint64_t* end) const {
  for (const auto& module : modules_) {
    const uint64_t module_begin = module->base();
    const uint64_t module_end = module_begin + module->mapped_size();
    if (address >= module_begin && address < module_end) {
      if (begin != nullptr) *begin = module_begin;
      if (end != nullptr) *end = module_end;
      return true;
    }
  }
  return false;
}

uint64_t GuestNativeRuntime::GuestCStringLength(uint64_t address) const {
  uint64_t length = 0;
  uint8_t value = 0;
  while (length < (1u << 20) && address_space_.ReadU8(address + length, &value) &&
         value != 0) {
    ++length;
  }
  return length;
}

NativeLoadResult GuestNativeRuntime::Load(const std::vector<uint8_t>& elf,
                                          const std::string& guest_path,
                                          bool run_initializers,
                                          bool exported_initializers_only) {
  NativeLoadResult result;
  std::string error;
  if (next_module_generation_ == 0) {
    result.error = "nativevm: module generation exhausted";
    return result;
  }
  const uint32_t generation = next_module_generation_;
  std::map<std::string, uint64_t> external = external_symbols_;
  std::set<std::string> external_ifuncs;
  for (const auto& entry : exports_) {
    external[entry.first] = entry.second.address;
    if (entry.second.is_ifunc) external_ifuncs.insert(entry.first);
  }
  std::unique_ptr<ElfImage> image =
      ElfImage::Load(address_space_, elf, guest_path, external, generation,
                     &error, external_ifuncs,
                     [this](uint64_t size, uint64_t alignment) {
                       return threads_->ReserveTlsOffset(size, alignment);
                     });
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
  if (run_initializers) {
    std::vector<uint64_t> exported_addresses;
    if (exported_initializers_only) {
      for (const auto& symbol : image->symbols()) {
        exported_addresses.push_back(symbol.second.address);
      }
    }
    for (uint64_t initializer : image->initializers()) {
      if (exported_initializers_only &&
          std::find(exported_addresses.begin(), exported_addresses.end(),
                    initializer) == exported_addresses.end()) {
        continue;
      }
      NativeCallResult init = CallInternal(initializer, {});
      result.initializer_steps += init.steps;
      if (!init.ok) {
        result.error = "nativevm: initializer failed: " + init.error;
        return result;
      }
    }
  }
  for (const auto& symbol : image->symbols()) {
    exports_[symbol.first] = symbol.second;
  }
  modules_.push_back(std::move(image));
  next_module_generation_ =
      generation == std::numeric_limits<uint32_t>::max() ? 0 : generation + 1;
  result.ok = true;
  return result;
}

bool GuestNativeRuntime::PrepareJniShell(std::string* error) {
  if (guest_java_vm_ != 0) return true;
  if (!EnsureMainThread(error)) return false;
  const uint64_t java_vm_table = AllocateGuest(64, 8, error);
  const uint64_t java_vm = AllocateGuest(8, 8, error);
  const uint64_t jni_env = main_thread_->jni_env();
  if (java_vm_table == 0 || java_vm == 0 || jni_env == 0) return false;
  constexpr uint64_t kGetEnvOffset = 0x30;
  const uint64_t get_env_token = kExternalThunkBase + 0x10000;
  external_names_[get_env_token] = "jni:GetEnv";
  if (!address_space_.WriteU64(java_vm, java_vm_table) ||
      !address_space_.WriteU64(java_vm_table + kGetEnvOffset, get_env_token)) {
    if (error != nullptr) *error = "nativevm: failed to build guest JavaVM table";
    return false;
  }
  guest_java_vm_ = java_vm;
  guest_jni_env_ = jni_env;
  return true;
}

NativeCallResult GuestNativeRuntime::CallJniOnLoad() {
  NativeCallResult result;
  if (guest_java_vm_ == 0) {
    result.error = "nativevm: guest JavaVM shell not prepared";
    return result;
  }
  return CallExport("JNI_OnLoad", {guest_java_vm_, 0});
}

uint64_t GuestNativeRuntime::RegisterExternalThunk(
    const std::string& logical_name) {
  const uint64_t token = next_external_token_++;
  external_names_[token] = logical_name;
  return token;
}

bool GuestNativeRuntime::FindExternalSymbol(const std::string& name,
                                            uint64_t* token) const {
  if (token == nullptr) return false;
  for (const auto& entry : external_symbols_) {
    if (entry.first == name) {
      *token = entry.second;
      return true;
    }
  }
  for (const auto& entry : external_names_) {
    if (entry.second == name) {
      *token = entry.first;
      return true;
    }
  }
  return false;
}

bool GuestNativeRuntime::BindJavaThreadPeer(uint64_t pthread_identity,
                                            uint64_t peer,
                                            std::string* error) {
  GuestThread* thread = threads_->FindByPthread(pthread_identity);
  if (thread == nullptr) {
    if (error != nullptr) *error = "nativevm: unknown Guest pthread identity";
    return false;
  }
  thread->SetJavaThreadPeer(peer);
  return true;
}

uint64_t GuestNativeRuntime::FindJavaThreadPeer(
    uint64_t pthread_identity) const {
  GuestThread* thread = threads_->FindByPthread(pthread_identity);
  return thread == nullptr ? 0 : thread->java_thread_peer();
}

uint64_t GuestNativeRuntime::CurrentGuestJniEnv() const {
  const GuestThread* thread = threads_->Current();
  return thread == nullptr ? guest_jni_env_ : thread->jni_env();
}

uint64_t GuestNativeRuntime::ResolveDlopen(uint64_t path_address, int flags) {
  (void)flags;
  dl_error_ = 0;
  const std::string path =
      path_address == 0 ? std::string() : [&] {
        const uint64_t length = GuestCStringLength(path_address);
        std::string value(length, '\0');
        if (length != 0) {
          address_space_.Read(path_address, value.data(), length);
        }
        return value;
      }();
  if (path.empty()) return 1;
  auto existing_handle = dl_handles_.find(path);
  if (existing_handle != dl_handles_.end()) {
    dl_handle_refs_[existing_handle->second]++;
    return existing_handle->second;
  }
  bool loaded_by_dlopen = false;
  auto loaded = std::find_if(
      modules_.begin(), modules_.end(), [&](const auto& module) {
        const std::string& candidate = module->guest_path();
        return candidate == path ||
               (candidate.size() > path.size() &&
                candidate.compare(candidate.size() - path.size(), path.size(),
                                  path) == 0 &&
                candidate[candidate.size() - path.size() - 1] == '/');
      });
  if (loaded == modules_.end()) {
    if (!guest_library_loader_) {
      dl_error_ = AllocateGuestString(
          "nativevm: Guest library is not loaded: " + path, nullptr);
      return 0;
    }
    NativeLoadResult result = guest_library_loader_(path);
    if (!result.ok) {
      dl_error_ = AllocateGuestString(
          result.error.empty() ? "nativevm: Guest dlopen failed" : result.error,
          nullptr);
      return 0;
    }
    loaded_by_dlopen = true;
    loaded = std::find_if(
        modules_.begin(), modules_.end(), [&](const auto& module) {
          const std::string& candidate = module->guest_path();
          return candidate == path ||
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
  dl_handle_refs_[handle] = 1;
  if (loaded_by_dlopen) dl_owned_modules_.insert((*loaded)->base());
  return handle;
}

uint64_t GuestNativeRuntime::ResolveDlsym(uint64_t handle,
                                          uint64_t name_address) {
  dl_error_ = 0;
  if (name_address == 0) {
    dl_error_ = AllocateGuestString("nativevm: dlsym null symbol", nullptr);
    return 0;
  }
  const uint64_t length = GuestCStringLength(name_address);
  std::string name(length, '\0');
  if (length != 0) address_space_.Read(name_address, name.data(), length);
  if (handle != 0 && handle != 1) {
    auto module_entry = dl_handle_modules_.find(handle);
    const uint64_t module_base =
        module_entry == dl_handle_modules_.end() ? 0 : module_entry->second;
    if (module_base == 0) {
      dl_error_ = AllocateGuestString("nativevm: invalid Guest dlopen handle",
                                      nullptr);
      return 0;
    }
    for (const auto& module : modules_) {
      if (module->base() != module_base) continue;
      GuestSymbol symbol = module->FindSymbol(name);
      if (symbol.address != 0) return symbol.address;
      break;
    }
  } else {
    GuestSymbol symbol;
    if (FindExport(name, &symbol)) return symbol.address;
  }
  dl_error_ = AllocateGuestString(
      "nativevm: Guest symbol not found: " + name, nullptr);
  return 0;
}

int GuestNativeRuntime::ResolveDlclose(uint64_t handle, A64Cpu& cpu,
                                       std::string* error) {
  dl_error_ = 0;
  if (handle == 0 || handle == 1) return 0;
  auto reference = dl_handle_refs_.find(handle);
  auto module = dl_handle_modules_.find(handle);
  if (reference == dl_handle_refs_.end() ||
      module == dl_handle_modules_.end()) {
    if (error != nullptr) *error = "nativevm: invalid Guest dlopen handle";
    return 0;
  }
  if (--reference->second != 0) return 0;
  const uint64_t module_base = module->second;
  const bool owned =
      dl_owned_modules_.erase(module_base) != 0;
  dl_handle_modules_.erase(module);
  dl_handle_refs_.erase(reference);
  for (auto it = dl_handles_.begin(); it != dl_handles_.end();) {
    if (it->second == handle) {
      it = dl_handles_.erase(it);
    } else {
      ++it;
    }
  }
  if (!owned) return 0;
  auto module_image = std::find_if(
      modules_.begin(), modules_.end(), [&](const auto& candidate) {
        return candidate->base() == module_base;
      });
  if (module_image == modules_.end()) return EBUSY;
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
  if (!UnloadGuestLibrary(module_base, error)) return EBUSY;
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

bool GuestNativeRuntime::UnloadGuestLibrary(uint64_t module_base,
                                            std::string* error) {
  auto module = std::find_if(
      modules_.begin(), modules_.end(), [&](const auto& candidate) {
        return candidate->base() == module_base;
      });
  if (module == modules_.end()) {
    if (error != nullptr) *error = "nativevm: unload module not found";
    return false;
  }
  const std::string& path = (*module)->guest_path();
  for (const auto& candidate : modules_) {
    if (candidate.get() == module->get()) continue;
    for (const std::string& needed : candidate->needed()) {
      if (needed == path ||
          (path.size() > needed.size() &&
           path.compare(path.size() - needed.size(), needed.size(), needed) ==
               0 &&
           path[path.size() - needed.size() - 1] == '/')) {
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
  if (!address_space_.Unmap(module_base, mapped_size, error)) return false;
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

int64_t GuestNativeRuntime::ResolveDlIterate(uint64_t callback, uint64_t data,
                                             A64Cpu& cpu,
                                             std::string* error) {
  if (callback == 0) {
    if (error != nullptr) *error = "nativevm: dl_iterate_phdr null callback";
    return -1;
  }
  for (const auto& module : modules_) {
    uint64_t info_address = dl_phdr_infos_[module->base()];
    if (info_address == 0) {
      const uint64_t phdr_size =
          module->program_headers().size() * sizeof(GuestProgramHeader);
      info_address = AllocateGuest(64 + phdr_size, 8, error);
      if (info_address == 0) return -1;
      const uint64_t phdr_address = info_address + 64;
      for (size_t index = 0; index < module->program_headers().size();
           ++index) {
        const GuestProgramHeader& source =
            module->program_headers()[index];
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
        if (path == 0) return -1;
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
    A64CallResult called =
        cpu.CallNested(callback, {info_address, 64, data});
    if (!called.ok) {
      if (error != nullptr) *error = called.error;
      return -1;
    }
    if (called.value != 0) {
      return static_cast<int64_t>(called.value);
    }
  }
  return static_cast<int64_t>(modules_.size());
}

bool GuestNativeRuntime::SetGuestPageSize(uint32_t page_size,
                                          std::string* error) {
  if (page_size != 4096 && page_size != 16384 && page_size != 65536) {
    if (error != nullptr) {
      *error = "nativevm: unsupported Guest page size";
    }
    return false;
  }
  syscalls_->SetGuestPageSize(page_size);
  return true;
}

bool GuestNativeRuntime::HandleGuestSyscall(A64Cpu& cpu,
                                            std::string* error) {
  GuestSyscallDispatcher::Arguments arguments{};
  for (size_t index = 0; index < arguments.size(); ++index) {
    arguments[index] = cpu.ReadX(static_cast<int>(index));
  }
  GuestSyscallResult result = syscalls_->Dispatch(
      cpu.ReadX(8), arguments, cpu, threads_->Current());
  if (result.terminate_thread) {
    cpu.RequestThreadExit(result.value);
    return true;
  }
  if (result.error != 0) {
    cpu.SetReturnValue(static_cast<uint64_t>(
        -static_cast<int64_t>(result.error)));
    return true;
  }
  cpu.SetReturnValue(result.value);
  return true;
}

bool GuestNativeRuntime::RunThreadKeyDestructors(GuestThread& thread,
                                                A64Cpu& cpu,
                                                std::string* error) {
  for (int iteration = 0; iteration < 4; ++iteration) {
    std::vector<std::pair<uint64_t, uint64_t>> pending;
    {
      std::lock_guard<std::mutex> lock(pthread_key_mutex_);
      for (const auto& destructor : pthread_key_destructors_) {
        auto value = thread.tls().pthread_specific.find(destructor.first);
        if (value != thread.tls().pthread_specific.end() && value->second != 0) {
          pending.emplace_back(destructor.second, value->second);
          value->second = 0;
        }
      }
    }
    if (pending.empty()) return true;
    for (const auto& entry : pending) {
      A64CallResult result = cpu.CallNested(entry.first, {entry.second});
      if (!result.ok) {
        if (error != nullptr) *error = result.error;
        return false;
      }
    }
  }
  return true;
}

bool GuestNativeRuntime::EnsureMainThread(std::string* error) {
  if (main_thread_ != nullptr) return true;
  main_thread_ = threads_->CreateMain(error);
  return main_thread_ != nullptr;
}

NativeCallResult GuestNativeRuntime::CallInternal(
    uint64_t address, const std::vector<uint64_t>& arguments) {
  GuestThread* current = threads_->Current();
  if (current == nullptr) return CallAddress(address, arguments);
  A64CallResult run = current->cpu().CallNested(address, arguments);
  NativeCallResult result;
  result.ok = run.ok;
  result.value = run.value;
  result.steps = run.steps;
  result.first_pc = run.first_pc;
  result.last_pc = run.last_pc;
  result.error = std::move(run.error);
  result.termination = run.termination;
  return result;
}

bool GuestNativeRuntime::ResolveTlsdesc(ElfImage& image, std::string* error) {
  if (image.tlsdesc_relocations().empty()) return true;
  auto resolver = external_symbols_.find("__tlsdesc_resolve");
  if (resolver == external_symbols_.end()) {
    if (error != nullptr) *error = "nativevm: TLSDESC resolver unavailable";
    return false;
  }
  for (const GuestTlsdescRelocation& relocation :
       image.tlsdesc_relocations()) {
    if (!address_space_.WriteU64(relocation.target, resolver->second) ||
        !address_space_.WriteU64(relocation.target + 8, 0)) {
      if (error != nullptr) *error = "nativevm: invalid TLSDESC target";
      return false;
    }
    tlsdesc_entries_[relocation.target] = relocation;
  }
  return true;
}

bool GuestNativeRuntime::ResolveIfuncs(ElfImage& image, std::string* error) {
  for (const GuestIfuncRelocation& relocation :
       image.ifunc_relocations()) {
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

bool GuestNativeRuntime::HandleExternal(uint64_t token, A64Cpu& cpu,
                                        std::string* error) {
  auto it = external_names_.find(token);
  if (it == external_names_.end()) {
    if (error != nullptr) {
      *error = "nativevm: unknown external thunk 0x" + std::to_string(token);
    }
    return false;
  }
  const std::string& name = it->second;
  GuestThread* current_thread = threads_->Current();
  if (IsGuestStringSymbol(name)) {
    return HandleGuestStringSymbol(name, cpu, address_space_, *threads_,
                                   current_thread, error);
  }
  if (IsGuestMathSymbol(name)) {
    return HandleGuestMathSymbol(name, cpu, error);
  }
  if (signals_ != nullptr && GuestSignalDispatcher::IsSignalSymbol(name)) {
    return signals_->HandleExternal(name, cpu, error);
  }
  auto set_result = [&](uint64_t value) {
    cpu.SetReturnValue(value);
    return true;
  };
  auto set_cancelable_result = [&](int status) {
    if (status == ECANCELED && current_thread != nullptr &&
        current_thread->should_cancel_at_point()) {
      cpu.RequestCancellation();
      return true;
    }
    return set_result(static_cast<uint64_t>(status));
  };
  auto set_negative_result = [&](int status) {
    if (status == ECANCELED && current_thread != nullptr &&
        current_thread->should_cancel_at_point()) {
      cpu.RequestCancellation();
      return true;
    }
    return set_result(static_cast<uint64_t>(
        static_cast<int64_t>(status == 0 ? 0 : -status)));
  };
  auto set_syscall_error = [&](int status) {
    if (current_thread == nullptr ||
        !address_space_.WriteU32(threads_->ErrnoAddress(current_thread),
                                 static_cast<uint32_t>(status))) {
      return set_result(UINT64_MAX);
    }
    return set_result(UINT64_MAX);
  };
  auto raise_guest_abort = [&]() {
    if (signals_ != nullptr && current_thread != nullptr &&
        !signals_->Deliver(6, current_thread, cpu, error)) {
      return false;
    }
    cpu.RequestThreadExit(128 + 6);
    return true;
  };
  auto dispatch_guest_syscall =
      [&](uint64_t number, const GuestSyscallDispatcher::Arguments& arguments,
          bool libc_abi) {
        GuestSyscallResult result = syscalls_->Dispatch(
            number, arguments, cpu, current_thread);
        if (result.error == ECANCELED && current_thread != nullptr &&
            current_thread->should_cancel_at_point()) {
          cpu.RequestCancellation();
          return true;
        }
        if (result.terminate_thread) {
          cpu.RequestThreadExit(result.value);
          return true;
        }
        if (result.error != 0) {
          return libc_abi
                     ? set_syscall_error(result.error)
                     : set_negative_result(result.error);
        }
        return set_result(result.value);
      };
  auto read_string = [&](uint64_t address) {
    const uint64_t length = GuestCStringLength(address);
    std::string value(length, '\0');
    if (length != 0 && !address_space_.Read(address, value.data(), length)) {
      value.clear();
    }
    return value;
  };
  auto guest_file = [&](uint64_t address) -> FILE* {
    FILE* file = reinterpret_cast<FILE*>(address);
    std::lock_guard<std::mutex> lock(file_mutex_);
    return guest_files_.find(file) == guest_files_.end() ? nullptr : file;
  };
  auto discard_allocation = [&](uint64_t address) {
    size_t size = 0;
    {
      std::lock_guard<std::mutex> lock(allocation_mutex_);
      auto allocation = allocations_.find(address);
      if (allocation == allocations_.end()) return;
      size = allocation->second;
      allocations_.erase(allocation);
    }
    std::string ignored;
    address_space_.Unmap(address, size, &ignored);
  };
  auto format_from_registers = [&](uint64_t format_address,
                                   unsigned first_gp_register,
                                   std::string* output) {
    std::string format;
    if (!ReadGuestCString(address_space_, format_address, 1u << 20, &format,
                          error)) {
      return false;
    }
    GuestVarargReader arguments = GuestVarargReader::FromRegisters(
        cpu, address_space_, first_gp_register);
    GuestFormatOutput formatted = FormatGuestString(arguments, format);
    if (!formatted.ok) {
      if (error != nullptr) *error = std::move(formatted.error);
      return false;
    }
    *output = std::move(formatted.text);
    return true;
  };
  auto format_from_va_list = [&](uint64_t format_address,
                                 uint64_t va_list_address,
                                 std::string* output) {
    std::string format;
    if (!ReadGuestCString(address_space_, format_address, 1u << 20, &format,
                          error)) {
      return false;
    }
    GuestVarargReader arguments = GuestVarargReader::FromVaList(
        cpu, address_space_, va_list_address);
    GuestFormatOutput formatted = FormatGuestString(arguments, format);
    if (!formatted.ok) {
      if (error != nullptr) *error = std::move(formatted.error);
      return false;
    }
    *output = std::move(formatted.text);
    return true;
  };
  auto store_formatted = [&](uint64_t destination, uint64_t capacity,
                             bool bounded, const std::string& text,
                             uint64_t* result) {
    if (bounded && capacity == 0) {
      *result = static_cast<uint64_t>(
          std::min<size_t>(text.size(), static_cast<size_t>(INT_MAX)));
      return true;
    }
    size_t writable = address_space_.WritableBytesFrom(destination);
    if (bounded && capacity - 1 < writable) writable = capacity - 1;
    if (writable > text.size()) writable = text.size();
    if (writable != 0 &&
        !address_space_.Write(destination, text.data(), writable)) {
      if (error != nullptr) *error = "nativevm: formatted output fault";
      return false;
    }
    if (!address_space_.WriteU8(destination + writable, 0)) {
      if (error != nullptr) *error = "nativevm: formatted NUL terminator fault";
      return false;
    }
    *result = static_cast<uint64_t>(
        std::min<size_t>(text.size(), static_cast<size_t>(INT_MAX)));
    return true;
  };
  auto read_deadline = [&](uint64_t timespec_address) {
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(timespec_address, &seconds) ||
        !address_space_.ReadU64(timespec_address + 8, &nanoseconds)) {
      return std::chrono::system_clock::time_point::max();
    }
    const auto duration =
        std::chrono::seconds(static_cast<int64_t>(seconds)) +
        std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds));
    return std::chrono::system_clock::time_point(
        std::chrono::duration_cast<std::chrono::system_clock::duration>(
            duration));
  };
  auto read_deadline_for_clock = [&](uint64_t timespec_address,
                                     int clock_id) {
    if (clock_id == 0) return read_deadline(timespec_address);
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(timespec_address, &seconds) ||
        !address_space_.ReadU64(timespec_address + 8, &nanoseconds)) {
      return std::chrono::system_clock::time_point::max();
    }
    const auto target =
        std::chrono::steady_clock::time_point(
            std::chrono::seconds(static_cast<int64_t>(seconds)) +
            std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds)));
    const auto now = std::chrono::steady_clock::now();
    if (target <= now) {
      return std::chrono::system_clock::now() - std::chrono::seconds(1);
    }
    return std::chrono::system_clock::now() +
           std::chrono::duration_cast<std::chrono::system_clock::duration>(
               target - now);
  };
  auto read_thread_attributes =
      [&](uint64_t address, GuestThreadAttributes* attributes) {
        if (address == 0) return true;
        uint64_t stack_base = 0;
        if (threads_->ThreadAttrGetDetachState(
                address, &attributes->detach_state) != 0 ||
            threads_->ThreadAttrGetStack(
                address, &stack_base, &attributes->stack_size) != 0 ||
            threads_->ThreadAttrGetGuardSize(
                address, &attributes->guard_size) != 0 ||
            threads_->ThreadAttrGetSchedPolicy(
                address, &attributes->sched_policy) != 0 ||
            threads_->ThreadAttrGetSchedPriority(
                address, &attributes->sched_priority) != 0 ||
            threads_->ThreadAttrGetInheritSched(
                address, &attributes->inherit_sched) != 0 ||
            threads_->ThreadAttrGetScope(address, &attributes->scope) != 0) {
          uint32_t flags = 0;
          uint64_t stack_base = 0;
          uint32_t sched_policy = 0;
          uint32_t sched_priority = 0;
          uint32_t inherit_sched = 0;
          uint32_t scope = 0;
          if (!address_space_.ReadU32(address, &flags) ||
              !address_space_.ReadU64(address + 8, &stack_base) ||
              !address_space_.ReadU64(address + 16, &attributes->stack_size) ||
              !address_space_.ReadU64(address + 24, &attributes->guard_size) ||
              !address_space_.ReadU32(address + 32, &sched_policy) ||
              !address_space_.ReadU32(address + 36, &sched_priority) ||
              !address_space_.ReadU32(address + 40, &inherit_sched) ||
              !address_space_.ReadU32(address + 44, &scope)) {
            return false;
          }
          attributes->detach_state = (flags & 1u) != 0 ? 1 : 0;
          attributes->stack_base = stack_base;
          attributes->sched_policy = static_cast<int>(sched_policy);
          attributes->sched_priority = static_cast<int>(sched_priority);
          attributes->inherit_sched = static_cast<int>(inherit_sched);
          attributes->scope = static_cast<int>(scope);
          return true;
        }
        attributes->stack_base = stack_base;
        return true;
      };

  if (name == "__cxa_atexit") {
    const uint64_t routine = cpu.ReadX(0);
    if (routine == 0) return set_result(0);
    cxa_finalizers_[cpu.ReadX(2)].emplace_back(routine, cpu.ReadX(1));
    return set_result(0);
  }
  if (name == "__cxa_finalize") {
    const uint64_t module_handle = cpu.ReadX(0);
    std::vector<std::pair<uint64_t, uint64_t>> finalizers;
    if (module_handle == 0) {
      for (auto& entry : cxa_finalizers_) {
        finalizers.insert(finalizers.end(), entry.second.begin(),
                          entry.second.end());
      }
      cxa_finalizers_.clear();
    } else {
      auto entry = cxa_finalizers_.find(module_handle);
      if (entry != cxa_finalizers_.end()) {
        finalizers = std::move(entry->second);
        cxa_finalizers_.erase(entry);
      }
    }
    for (auto entry = finalizers.rbegin(); entry != finalizers.rend();
         ++entry) {
      A64CallResult result = cpu.CallNested(entry->first, {entry->second});
      if (!result.ok) {
        if (error != nullptr) {
          *error = "nativevm: __cxa_finalize callback failed: " + result.error;
        }
        return false;
      }
    }
    return set_result(0);
  }
  if (name == "__register_atfork" || name == "openlog" ||
      name == "closelog") {
    return set_result(0);
  }
  if (name == "getpid") return set_result(static_cast<uint64_t>(::getpid()));
  if (name == "getresuid" || name == "getresgid") {
    const uint32_t id = static_cast<uint32_t>(
        name == "getresuid" ? ::getuid() : ::getgid());
    if (!address_space_.WriteU32(cpu.ReadX(0), id) ||
        !address_space_.WriteU32(cpu.ReadX(1), id) ||
        !address_space_.WriteU32(cpu.ReadX(2), id)) {
      return set_negative_result(EFAULT);
    }
    return set_result(0);
  }
  if (name == "getgroups") {
    return set_result(static_cast<uint64_t>(::getgroups(
        static_cast<int>(cpu.ReadX(0)),
        reinterpret_cast<gid_t*>(static_cast<uintptr_t>(cpu.ReadX(1))))));
  }
  if (name == "getsid") {
    return set_result(static_cast<uint64_t>(
        ::getsid(static_cast<pid_t>(cpu.ReadX(0)))));
  }
  if (name == "getpgid") {
    return set_result(static_cast<uint64_t>(
        ::getpgid(static_cast<pid_t>(cpu.ReadX(0)))));
  }
  if (name == "getpgrp") {
    return set_result(static_cast<uint64_t>(::getpgrp()));
  }
  if (name == "sched_getaffinity") {
    const uint64_t size = cpu.ReadX(1);
    if (size == 0 || size > 1024 ||
        !address_space_.IsWritable(cpu.ReadX(2), size)) {
      return set_negative_result(EINVAL);
    }
    std::vector<uint8_t> mask(static_cast<size_t>(size), 0);
    mask[0] = static_cast<uint8_t>((1u << 8) - 1);
    address_space_.Write(cpu.ReadX(2), mask.data(), mask.size());
    return set_result(0);
  }
  if (name == "__sched_cpucount") {
    const uint64_t size = cpu.ReadX(0);
    if (size == 0 || size > 1024 ||
        !address_space_.IsReadable(cpu.ReadX(1), size)) {
      return set_negative_result(EINVAL);
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    address_space_.Read(cpu.ReadX(1), bytes.data(), bytes.size());
    uint64_t count = 0;
    for (uint8_t byte : bytes) {
      while (byte != 0) {
        count += byte & 1u;
        byte >>= 1;
      }
    }
    return set_result(count);
  }
  if (name == "__readlink_chk") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2),
        0, 0};
    return dispatch_guest_syscall(
        guest_syscall_numbers::kReadlinkAt, arguments, true);
  }
  if (name == "sysinfo") {
    constexpr size_t kSysinfoSize = 112;
    if (!address_space_.IsWritable(cpu.ReadX(0), kSysinfoSize)) {
      return set_negative_result(EFAULT);
    }
    std::vector<uint8_t> info(kSysinfoSize, 0);
    address_space_.Write(cpu.ReadX(0), info.data(), info.size());
    return set_result(0);
  }
  if (name == "getenv") {
    const std::string key = read_string(cpu.ReadX(0));
    uint64_t value_address = 0;
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      auto value = environment_.find(key);
      if (value == environment_.end()) return set_result(0);
      auto cached = environment_strings_.find(key);
      if (cached != environment_strings_.end()) {
        return set_result(cached->second);
      }
    }
    std::string value;
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      value = environment_[key];
    }
    value_address = AllocateGuestString(value, error);
    if (value_address == 0) return false;
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      environment_strings_[key] = value_address;
    }
    return set_result(value_address);
  }
  if (name == "setenv") {
    const std::string key = read_string(cpu.ReadX(0));
    const std::string value = read_string(cpu.ReadX(1));
    if (key.empty() || key.find('=') != std::string::npos) {
      return set_negative_result(EINVAL);
    }
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      if (cpu.ReadX(2) != 0 || environment_.find(key) == environment_.end()) {
        environment_[key] = value;
        environment_strings_.erase(key);
      }
    }
    if (!RebuildGuestEnvironment(error)) return false;
    return set_result(0);
  }
  if (name == "unsetenv") {
    const std::string key = read_string(cpu.ReadX(0));
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      environment_.erase(key);
      environment_strings_.erase(key);
    }
    if (!RebuildGuestEnvironment(error)) return false;
    return set_result(0);
  }
  if (name == "clearenv") {
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      environment_.clear();
      environment_strings_.clear();
    }
    if (!RebuildGuestEnvironment(error)) return false;
    return set_result(0);
  }
  if (name == "__android_log_print") {
    const std::string tag = read_string(cpu.ReadX(1));
    std::string message;
    if (!format_from_registers(cpu.ReadX(2), 3, &message)) return false;
    return set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(0)), tag, message)));
  }
  if (name == "__android_log_write") {
    const std::string tag = read_string(cpu.ReadX(1));
    const std::string message = read_string(cpu.ReadX(2));
    return set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(0)), tag, message)));
  }
  if (name == "__android_log_vprint") {
    const std::string tag = read_string(cpu.ReadX(1));
    std::string message;
    if (!format_from_va_list(cpu.ReadX(2), cpu.ReadX(3), &message)) {
      return false;
    }
    return set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(0)), tag, message)));
  }
  if (name == "__android_log_buf_print") {
    const std::string tag = read_string(cpu.ReadX(2));
    std::string message;
    if (!format_from_registers(cpu.ReadX(3), 4, &message)) return false;
    return set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(1)), tag, message)));
  }
  if (name == "__android_log_assert") {
    const std::string tag = read_string(cpu.ReadX(1));
    std::string message;
    if (!format_from_registers(cpu.ReadX(2), 3, &message)) return false;
    EmitGuestLog(7, tag, message);
    return raise_guest_abort();
  }
  if (name == "android_set_abort_message") {
    EmitGuestLog(7, "GuestAbort", read_string(cpu.ReadX(0)));
    return set_result(0);
  }
  if (name == "syslog") {
    std::string message;
    if (!format_from_registers(cpu.ReadX(1), 2, &message)) return false;
    const int severity = static_cast<int>(cpu.ReadX(0)) & 0x7;
    const int android_priority =
        severity <= 3 ? 6 : severity == 4 ? 5 : severity < 7 ? 4 : 3;
    return set_result(static_cast<uint64_t>(
        EmitGuestLog(android_priority, "GuestSyslog", message)));
  }
  if (name == "abort") return raise_guest_abort();
  if (name == "jni:GetEnv") {
    const uint64_t out = cpu.ReadX(1);
    const uint64_t env = current_thread == nullptr
                             ? guest_jni_env_
                             : current_thread->jni_env();
    if (out == 0 || !address_space_.WriteU64(out, env)) {
      if (error != nullptr) *error = "nativevm: JNI GetEnv output fault";
      return false;
    }
    return set_result(0);
  }
  if (name == "strlen") return set_result(GuestCStringLength(cpu.ReadX(0)));
  if (name == "memset" || name == "__memset_chk") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t count = cpu.ReadX(2);
    if (!address_space_.IsWritable(destination, count)) {
      if (error != nullptr) *error = "nativevm: memset memory fault";
      return false;
    }
    std::memset(reinterpret_cast<void*>(destination), static_cast<int>(cpu.ReadX(1)), count);
    return set_result(destination);
  }
  if (name == "memcpy" || name == "__memcpy_chk") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (!address_space_.IsReadable(source, count) ||
        !address_space_.IsWritable(destination, count)) {
      if (error != nullptr) *error = "nativevm: memcpy memory fault";
      return false;
    }
    std::memmove(reinterpret_cast<void*>(destination),
                 reinterpret_cast<const void*>(source), count);
    return set_result(destination);
  }
  if (name == "memmove") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (!address_space_.IsReadable(source, count) ||
        !address_space_.IsWritable(destination, count)) {
      if (error != nullptr) {
        char detail[160];
        std::snprintf(detail, sizeof(detail),
                      "nativevm: memmove memory fault dst=0x%llx src=0x%llx size=%llu",
                      static_cast<unsigned long long>(destination),
                      static_cast<unsigned long long>(source),
                      static_cast<unsigned long long>(count));
        *error = detail;
      }
      return false;
    }
    std::memmove(reinterpret_cast<void*>(destination),
                 reinterpret_cast<const void*>(source), count);
    return set_result(destination);
  }
  if (name == "memcmp" || name == "strcmp" || name == "strncmp") {
    const uint64_t left = cpu.ReadX(0);
    const uint64_t right = cpu.ReadX(1);
    int result = 0;
    if (name == "memcmp") {
      const uint64_t count = cpu.ReadX(2);
      if (!address_space_.IsReadable(left, count) ||
          !address_space_.IsReadable(right, count)) {
        if (error != nullptr) *error = "nativevm: memcmp memory fault";
        return false;
      }
      result = std::memcmp(reinterpret_cast<const void*>(left),
                           reinterpret_cast<const void*>(right), count);
    } else {
      const uint64_t limit = name == "strncmp" ? cpu.ReadX(2) : (1u << 20);
      uint64_t index = 0;
      for (; index < limit; ++index) {
        uint8_t a = 0;
        uint8_t b = 0;
        if (!address_space_.ReadU8(left + index, &a) ||
            !address_space_.ReadU8(right + index, &b)) {
          if (error != nullptr) *error = "nativevm: strcmp memory fault";
          return false;
        }
        if (a != b) {
          result = static_cast<int>(a) - static_cast<int>(b);
          break;
        }
        if (a == 0) break;
      }
    }
    return set_result(static_cast<uint64_t>(static_cast<int64_t>(result)));
  }
  if (name == "memchr") {
    const uint64_t address = cpu.ReadX(0);
    const uint8_t needle = static_cast<uint8_t>(cpu.ReadX(1));
    const uint64_t count = cpu.ReadX(2);
    for (uint64_t i = 0; i < count; ++i) {
      uint8_t value = 0;
      if (!address_space_.ReadU8(address + i, &value)) break;
      if (value == needle) return set_result(address + i);
    }
    return set_result(0);
  }
  if (name == "malloc") {
    return set_result(AllocateGuest(cpu.ReadX(0), 16, error));
  }
  if (name == "calloc") {
    const uint64_t count = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(1);
    if (count != 0 && size > std::numeric_limits<uint64_t>::max() / count) {
      if (error != nullptr) *error = "nativevm: calloc overflow";
      return false;
    }
    return set_result(AllocateGuest(static_cast<size_t>(count * size), 16, error));
  }
  if (name == "realloc") {
    const uint64_t old_address = cpu.ReadX(0);
    const uint64_t new_size = cpu.ReadX(1);
    size_t old_size = 0;
    {
      std::lock_guard<std::mutex> lock(allocation_mutex_);
      auto old = allocations_.find(old_address);
      if (old != allocations_.end()) old_size = old->second;
    }
    uint64_t new_address = AllocateGuest(new_size, 16, error);
    if (new_address == 0) return set_result(0);
    if (old_size != 0) {
      const uint64_t copy_size = std::min<uint64_t>(old_size, new_size);
      if (copy_size != 0 &&
          !address_space_.Read(old_address, reinterpret_cast<void*>(new_address),
                               static_cast<size_t>(copy_size))) {
        discard_allocation(new_address);
        if (error != nullptr) *error = "nativevm: realloc copy fault";
        return false;
      }
      std::string ignored;
      address_space_.Unmap(old_address, old_size, &ignored);
      std::lock_guard<std::mutex> lock(allocation_mutex_);
      allocations_.erase(old_address);
    }
    return set_result(new_address);
  }
  if (name == "free") {
    discard_allocation(cpu.ReadX(0));
    return set_result(0);
  }
  if (name == "posix_memalign") {
    const uint64_t out = cpu.ReadX(0);
    const uint64_t address =
        AllocateGuest(cpu.ReadX(2), static_cast<size_t>(cpu.ReadX(1)), error);
    if (address == 0) {
      return set_result(static_cast<uint64_t>(ENOMEM));
    }
    if (out == 0 || !address_space_.WriteU64(out, address)) {
      discard_allocation(address);
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(0);
  }
  if (name == "fopen") {
    const std::string path = read_string(cpu.ReadX(0));
    const std::string mode = read_string(cpu.ReadX(1));
    FILE* file = std::fopen(path.c_str(), mode.c_str());
    if (file != nullptr) {
      std::lock_guard<std::mutex> lock(file_mutex_);
      guest_files_.insert(file);
    }
    return set_result(reinterpret_cast<uint64_t>(file));
  }
  if (name == "fgets") {
    const uint64_t buffer = cpu.ReadX(0);
    const int count = static_cast<int>(cpu.ReadX(1));
    FILE* file = guest_file(cpu.ReadX(2));
    if (file == nullptr) return set_result(0);
    if (!address_space_.IsWritable(buffer, count)) {
      if (error != nullptr) *error = "nativevm: fgets memory fault";
      return false;
    }
    char* result =
        std::fgets(reinterpret_cast<char*>(buffer), count, file);
    return set_result(result != nullptr ? buffer : 0);
  }
  if (name == "fclose") {
    FILE* file = guest_file(cpu.ReadX(0));
    if (file == nullptr) return set_result(static_cast<uint64_t>(-1LL));
    {
      std::lock_guard<std::mutex> lock(file_mutex_);
      guest_files_.erase(file);
    }
    return set_result(static_cast<uint64_t>(std::fclose(file)));
  }
  if (name == "strtol") {
    const std::string text = read_string(cpu.ReadX(0));
    return set_result(static_cast<uint64_t>(
        std::strtol(text.c_str(), nullptr, static_cast<int>(cpu.ReadX(2)))));
  }
  if (name == "fwrite") {
    FILE* file = guest_file(cpu.ReadX(3));
    if (file == nullptr) return set_result(0);
    return set_result(std::fwrite(reinterpret_cast<const void*>(cpu.ReadX(0)),
                                  cpu.ReadX(1), cpu.ReadX(2), file));
  }
  if (name == "fread" || name == "__fread_chk") {
    const uint64_t buffer = cpu.ReadX(0);
    const uint64_t size =
        name == "fread" ? cpu.ReadX(1) : cpu.ReadX(2);
    const uint64_t count =
        name == "fread" ? cpu.ReadX(2) : cpu.ReadX(3);
    FILE* file = guest_file(
        name == "fread" ? cpu.ReadX(3) : cpu.ReadX(4));
    if (file == nullptr || (size != 0 && count > (1u << 20) / size) ||
        !address_space_.IsWritable(buffer, size * count)) {
      return set_result(0);
    }
    return set_result(std::fread(reinterpret_cast<void*>(buffer), size,
                                 count, file));
  }
  if (name == "fputc") {
    FILE* file = guest_file(cpu.ReadX(1));
    if (file == nullptr) return set_result(static_cast<uint64_t>(-1LL));
    return set_result(static_cast<uint64_t>(std::fputc(
        static_cast<int>(cpu.ReadX(0)), file)));
  }
  if (name == "fputs") {
    FILE* file = guest_file(cpu.ReadX(1));
    const std::string value = read_string(cpu.ReadX(0));
    if (file == nullptr) return set_result(static_cast<uint64_t>(-1LL));
    return set_result(std::fputs(value.c_str(), file) < 0
                          ? static_cast<uint64_t>(-1LL)
                          : static_cast<uint64_t>(value.size()));
  }
  if (name == "fflush") {
    const uint64_t address = cpu.ReadX(0);
    FILE* file = address == 0 ? nullptr : guest_file(address);
    if (address != 0 && file == nullptr) {
      return set_result(static_cast<uint64_t>(-1LL));
    }
    return set_result(static_cast<uint64_t>(
        std::fflush(file)));
  }
  if (name == "snprintf" || name == "__snprintf_chk") {
    const uint64_t format_address =
        name == "snprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    const unsigned first_gp = name == "snprintf" ? 3 : 5;
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_registers(format_address, first_gp, &formatted) ||
        !store_formatted(cpu.ReadX(0), cpu.ReadX(1), true, formatted,
                         &result)) {
      return false;
    }
    return set_result(result);
  }
  if (name == "vsnprintf" || name == "__vsnprintf_chk") {
    const uint64_t format_address =
        name == "vsnprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    const uint64_t va_list_address =
        name == "vsnprintf" ? cpu.ReadX(3) : cpu.ReadX(5);
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_va_list(format_address, va_list_address, &formatted) ||
        !store_formatted(cpu.ReadX(0), cpu.ReadX(1), true, formatted,
                         &result)) {
      return false;
    }
    return set_result(result);
  }
  if (name == "sprintf" || name == "__sprintf_chk") {
    const uint64_t format_address =
        name == "sprintf" ? cpu.ReadX(1) : cpu.ReadX(3);
    const unsigned first_gp = name == "sprintf" ? 2 : 4;
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_registers(format_address, first_gp, &formatted) ||
        !store_formatted(cpu.ReadX(0), 0, false, formatted, &result)) {
      return false;
    }
    return set_result(result);
  }
  if (name == "vsprintf" || name == "__vsprintf_chk") {
    const uint64_t format_address =
        name == "vsprintf" ? cpu.ReadX(1) : cpu.ReadX(3);
    const uint64_t va_list_address =
        name == "vsprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_va_list(format_address, va_list_address, &formatted) ||
        !store_formatted(cpu.ReadX(0), 0, false, formatted, &result)) {
      return false;
    }
    return set_result(result);
  }
  if (name == "fprintf") {
    std::string formatted;
    if (!format_from_registers(cpu.ReadX(1), 2, &formatted)) return false;
    FILE* file = guest_file(cpu.ReadX(0));
    if (file == nullptr) return set_result(static_cast<uint64_t>(-1LL));
    const size_t written =
        std::fwrite(formatted.data(), 1, formatted.size(), file);
    return set_result(static_cast<uint64_t>(written));
  }
  if (name == "dprintf") {
    std::string formatted;
    if (!format_from_registers(cpu.ReadX(1), 2, &formatted)) return false;
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), 0, formatted.size(), 0, 0, 0};
    const uint64_t scratch = AllocateGuest(formatted.size() + 1, 16, error);
    if (scratch == 0) return false;
    address_space_.Write(scratch, formatted.c_str(), formatted.size() + 1);
    arguments[1] = scratch;
    return dispatch_guest_syscall(guest_syscall_numbers::kWrite, arguments,
                                  true);
  }
  if (name == "vfprintf") {
    std::string formatted;
    if (!format_from_va_list(cpu.ReadX(1), cpu.ReadX(2), &formatted)) {
      return false;
    }
    FILE* file = guest_file(cpu.ReadX(0));
    if (file == nullptr) return set_result(static_cast<uint64_t>(-1LL));
    const size_t written =
        std::fwrite(formatted.data(), 1, formatted.size(), file);
    return set_result(static_cast<uint64_t>(written));
  }
  if (name == "vasprintf") {
    std::string formatted;
    if (!format_from_va_list(cpu.ReadX(1), cpu.ReadX(2), &formatted)) {
      return false;
    }
    const uint64_t output_address = cpu.ReadX(0);
    if (output_address == 0) return set_syscall_error(EFAULT);
    const uint64_t output = AllocateGuest(formatted.size() + 1, 16, error);
    if (output == 0) {
      return set_syscall_error(ENOMEM);
    }
    if (!address_space_.Write(output, formatted.c_str(),
                              formatted.size() + 1)) {
      discard_allocation(output);
      return set_syscall_error(EFAULT);
    }
    if (!address_space_.WriteU64(output_address, output)) {
      discard_allocation(output);
      return set_syscall_error(EFAULT);
    }
    return set_result(static_cast<uint64_t>(
        std::min<size_t>(formatted.size(), static_cast<size_t>(INT_MAX))));
  }
  if (name == "pthread_key_create") {
    const uint64_t key_out = cpu.ReadX(0);
    const uint64_t destructor = cpu.ReadX(1);
    uint32_t key = 0;
    {
      std::lock_guard<std::mutex> lock(pthread_key_mutex_);
      key = next_pthread_key_++;
      if (destructor != 0) pthread_key_destructors_[key] = destructor;
    }
    if (!address_space_.WriteU32(key_out, key)) {
      if (error != nullptr) *error = "nativevm: pthread key output fault";
      return false;
    }
    return set_result(0);
  }
  if (name == "pthread_key_delete") {
    std::lock_guard<std::mutex> lock(pthread_key_mutex_);
    pthread_key_destructors_.erase(static_cast<uint32_t>(cpu.ReadX(0)));
    return set_result(0);
  }
  if (name == "pthread_setspecific") {
    threads_->SetSpecific(current_thread, static_cast<uint32_t>(cpu.ReadX(0)),
                          cpu.ReadX(1));
    return set_result(0);
  }
  if (name == "pthread_getspecific") {
    return set_result(threads_->GetSpecific(
        current_thread, static_cast<uint32_t>(cpu.ReadX(0))));
  }
  if (name == "pthread_once") {
    return set_result(static_cast<uint64_t>(threads_->Once(
        cpu.ReadX(0), cpu.ReadX(1), current_thread, error)));
  }
  if (name == "pthread_attr_init") {
    return set_result(
        static_cast<uint64_t>(threads_->ThreadAttrInit(cpu.ReadX(0))));
  }
  if (name == "pthread_attr_destroy") {
    return set_result(
        static_cast<uint64_t>(threads_->ThreadAttrDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_attr_getdetachstate") {
    int state = 0;
    const int status = threads_->ThreadAttrGetDetachState(cpu.ReadX(0), &state);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), state) ? 0
                                                                         : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_attr_setdetachstate") {
    return set_result(static_cast<uint64_t>(threads_->ThreadAttrSetDetachState(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_attr_getstacksize") {
    uint64_t size = 0;
    const int status = threads_->ThreadAttrGetStackSize(cpu.ReadX(0), &size);
    return status == 0
               ? set_result(address_space_.WriteU64(cpu.ReadX(1), size) ? 0
                                                                        : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_attr_setstacksize") {
    return set_result(static_cast<uint64_t>(threads_->ThreadAttrSetStackSize(
        cpu.ReadX(0), cpu.ReadX(1))));
  }
  if (name == "pthread_attr_getstack") {
    uint64_t base = 0;
    uint64_t size = 0;
    const int status =
        threads_->ThreadAttrGetStack(cpu.ReadX(0), &base, &size);
    if (status != 0) return set_result(static_cast<uint64_t>(status));
    if (!address_space_.WriteU64(cpu.ReadX(1), base) ||
        !address_space_.WriteU64(cpu.ReadX(2), size)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(0);
  }
  if (name == "pthread_attr_setstack") {
    return set_result(static_cast<uint64_t>(threads_->ThreadAttrSetStack(
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2))));
  }
  if (name == "pthread_attr_getguardsize") {
    uint64_t size = 0;
    const int status = threads_->ThreadAttrGetGuardSize(cpu.ReadX(0), &size);
    return status == 0
               ? set_result(address_space_.WriteU64(cpu.ReadX(1), size) ? 0
                                                                        : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_attr_setguardsize") {
    return set_result(static_cast<uint64_t>(threads_->ThreadAttrSetGuardSize(
        cpu.ReadX(0), cpu.ReadX(1))));
  }
  if (name == "pthread_attr_getschedpolicy") {
    int policy = 0;
    const int status =
        threads_->ThreadAttrGetSchedPolicy(cpu.ReadX(0), &policy);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), policy)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_attr_setschedpolicy") {
    return set_result(static_cast<uint64_t>(threads_->ThreadAttrSetSchedPolicy(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_attr_getschedparam") {
    int priority = 0;
    const int status =
        threads_->ThreadAttrGetSchedPriority(cpu.ReadX(0), &priority);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), priority)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_attr_setschedparam") {
    uint32_t priority = 0;
    if (!address_space_.ReadU32(cpu.ReadX(1), &priority)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(static_cast<uint64_t>(threads_->ThreadAttrSetSchedPriority(
        cpu.ReadX(0), static_cast<int>(priority))));
  }
  if (name == "pthread_attr_getinheritsched") {
    int inherit = 0;
    const int status =
        threads_->ThreadAttrGetInheritSched(cpu.ReadX(0), &inherit);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), inherit)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_attr_setinheritsched") {
    return set_result(static_cast<uint64_t>(threads_->ThreadAttrSetInheritSched(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_attr_getscope") {
    int scope = 0;
    const int status = threads_->ThreadAttrGetScope(cpu.ReadX(0), &scope);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), scope)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_attr_setscope") {
    return set_result(static_cast<uint64_t>(threads_->ThreadAttrSetScope(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_mutexattr_init") {
    return set_result(
        static_cast<uint64_t>(threads_->MutexAttrInit(cpu.ReadX(0))));
  }
  if (name == "pthread_mutexattr_destroy") {
    return set_result(
        static_cast<uint64_t>(threads_->MutexAttrDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_mutexattr_gettype") {
    int type = 0;
    const int status =
        threads_->MutexAttrGetType(cpu.ReadX(0), &type);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), type)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_mutexattr_settype") {
    return set_result(static_cast<uint64_t>(threads_->MutexAttrSetType(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_mutexattr_getpshared") {
    int pshared = 0;
    const int status =
        threads_->MutexAttrGetPshared(cpu.ReadX(0), &pshared);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), pshared)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_mutexattr_setpshared") {
    return set_result(static_cast<uint64_t>(threads_->MutexAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_mutexattr_getprotocol") {
    int protocol = 0;
    const int status =
        threads_->MutexAttrGetProtocol(cpu.ReadX(0), &protocol);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), protocol)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_mutexattr_setprotocol") {
    return set_result(static_cast<uint64_t>(threads_->MutexAttrSetProtocol(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_mutex_init") {
    int type = 0;
    int protocol = 0;
    if (cpu.ReadX(1) != 0) {
      if (threads_->MutexAttrGetType(cpu.ReadX(1), &type) != 0) {
        uint32_t guest_type = 0;
        if (address_space_.ReadU32(cpu.ReadX(1), &guest_type)) {
          type = static_cast<int>(guest_type);
        }
      }
      threads_->MutexAttrGetProtocol(cpu.ReadX(1), &protocol);
    }
    return set_result(static_cast<uint64_t>(
        threads_->MutexInit(cpu.ReadX(0), type, false, protocol)));
  }
  if (name == "pthread_mutex_destroy") {
    return set_result(static_cast<uint64_t>(
        threads_->MutexDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_mutex_lock") {
    return set_cancelable_result(
        threads_->MutexLock(cpu.ReadX(0), current_thread));
  }
  if (name == "pthread_mutex_trylock") {
    return set_result(static_cast<uint64_t>(
        threads_->MutexTryLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_mutex_timedlock") {
    return set_cancelable_result(threads_->MutexTimedLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1))));
  }
  if (name == "pthread_mutex_timedlock_monotonic_np") {
    return set_cancelable_result(threads_->MutexTimedLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(1), 1)));
  }
  if (name == "pthread_mutex_clocklock") {
    return set_cancelable_result(threads_->MutexTimedLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(
            cpu.ReadX(2), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_mutex_unlock") {
    return set_result(static_cast<uint64_t>(
        threads_->MutexUnlock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_cond_init") {
    int clock_id = 0;
    if (cpu.ReadX(1) != 0) {
      threads_->CondAttrGetClock(cpu.ReadX(1), &clock_id);
    }
    return set_result(
        static_cast<uint64_t>(threads_->CondInit(cpu.ReadX(0), clock_id)));
  }
  if (name == "pthread_cond_destroy") {
    return set_result(static_cast<uint64_t>(
        threads_->CondDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_condattr_init") {
    return set_result(
        static_cast<uint64_t>(threads_->CondAttrInit(cpu.ReadX(0))));
  }
  if (name == "pthread_condattr_destroy") {
    return set_result(
        static_cast<uint64_t>(threads_->CondAttrDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_condattr_getclock") {
    int clock_id = 0;
    const int status = threads_->CondAttrGetClock(cpu.ReadX(0), &clock_id);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), clock_id)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_condattr_setclock") {
    return set_result(static_cast<uint64_t>(threads_->CondAttrSetClock(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_condattr_getpshared") {
    int pshared = 0;
    const int status = threads_->CondAttrGetPshared(cpu.ReadX(0), &pshared);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), pshared)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_condattr_setpshared") {
    return set_result(static_cast<uint64_t>(threads_->CondAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_cond_wait") {
    return set_cancelable_result(
        threads_->CondWait(cpu.ReadX(0), cpu.ReadX(1), current_thread));
  }
  if (name == "pthread_cond_timedwait") {
    int clock_id = 0;
    threads_->CondGetClock(cpu.ReadX(0), &clock_id);
    return set_cancelable_result(threads_->CondTimedWait(
        cpu.ReadX(0), cpu.ReadX(1), current_thread,
        read_deadline_for_clock(cpu.ReadX(2), clock_id)));
  }
  if (name == "pthread_cond_timedwait_monotonic_np") {
    return set_cancelable_result(threads_->CondTimedWait(
        cpu.ReadX(0), cpu.ReadX(1), current_thread,
        read_deadline_for_clock(cpu.ReadX(2), 1)));
  }
  if (name == "pthread_cond_clockwait") {
    return set_cancelable_result(threads_->CondTimedWait(
        cpu.ReadX(0), cpu.ReadX(1), current_thread,
        read_deadline_for_clock(
            cpu.ReadX(3), static_cast<int>(cpu.ReadX(2)))));
  }
  if (name == "pthread_cond_signal") {
    return set_result(static_cast<uint64_t>(
        threads_->CondSignal(cpu.ReadX(0))));
  }
  if (name == "pthread_cond_broadcast") {
    return set_result(static_cast<uint64_t>(
        threads_->CondBroadcast(cpu.ReadX(0))));
  }
  if (name == "pthread_rwlock_init") {
    return set_result(static_cast<uint64_t>(
        threads_->RwLockInit(cpu.ReadX(0))));
  }
  if (name == "pthread_rwlock_destroy") {
    return set_result(static_cast<uint64_t>(
        threads_->RwLockDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_rwlock_rdlock") {
    return set_cancelable_result(
        threads_->RwLockReadLock(cpu.ReadX(0), current_thread));
  }
  if (name == "pthread_rwlock_timedrdlock") {
    return set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1))));
  }
  if (name == "pthread_rwlock_timedrdlock_monotonic_np") {
    return set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(1), 1)));
  }
  if (name == "pthread_rwlock_clockrdlock") {
    return set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(
            cpu.ReadX(2), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_rwlock_tryrdlock") {
    return set_result(static_cast<uint64_t>(
        threads_->RwLockTryReadLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_rwlock_wrlock") {
    return set_cancelable_result(
        threads_->RwLockWriteLock(cpu.ReadX(0), current_thread));
  }
  if (name == "pthread_rwlock_timedwrlock") {
    return set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1))));
  }
  if (name == "pthread_rwlock_timedwrlock_monotonic_np") {
    return set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(1), 1)));
  }
  if (name == "pthread_rwlock_clockwrlock") {
    return set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(
            cpu.ReadX(2), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_rwlock_trywrlock") {
    return set_result(static_cast<uint64_t>(
        threads_->RwLockTryWriteLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_rwlock_unlock") {
    return set_result(static_cast<uint64_t>(
        threads_->RwLockUnlock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_rwlockattr_init") {
    return set_result(
        static_cast<uint64_t>(threads_->RwLockAttrInit(cpu.ReadX(0))));
  }
  if (name == "pthread_rwlockattr_destroy") {
    return set_result(
        static_cast<uint64_t>(threads_->RwLockAttrDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_rwlockattr_getpshared") {
    int pshared = 0;
    const int status =
        threads_->RwLockAttrGetPshared(cpu.ReadX(0), &pshared);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), pshared)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_rwlockattr_setpshared") {
    return set_result(static_cast<uint64_t>(threads_->RwLockAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_rwlockattr_getkind_np") {
    int kind = 0;
    const int status = threads_->RwLockAttrGetKind(cpu.ReadX(0), &kind);
    return status == 0
               ? set_result(
                     address_space_.WriteU32(cpu.ReadX(1), kind) ? 0 : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_rwlockattr_setkind_np") {
    return set_result(static_cast<uint64_t>(threads_->RwLockAttrSetKind(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_barrier_init") {
    return set_result(static_cast<uint64_t>(threads_->BarrierInit(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(2)))));
  }
  if (name == "pthread_barrier_destroy") {
    return set_result(static_cast<uint64_t>(
        threads_->BarrierDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_barrier_wait") {
    return set_cancelable_result(
        threads_->BarrierWait(cpu.ReadX(0), current_thread));
  }
  if (name == "pthread_barrierattr_init") {
    return set_result(
        static_cast<uint64_t>(threads_->BarrierAttrInit(cpu.ReadX(0))));
  }
  if (name == "pthread_barrierattr_destroy") {
    return set_result(
        static_cast<uint64_t>(threads_->BarrierAttrDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_barrierattr_getpshared") {
    int pshared = 0;
    const int status =
        threads_->BarrierAttrGetPshared(cpu.ReadX(0), &pshared);
    return status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), pshared)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_barrierattr_setpshared") {
    return set_result(static_cast<uint64_t>(threads_->BarrierAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_spin_init") {
    return set_result(
        static_cast<uint64_t>(threads_->SpinInit(cpu.ReadX(0))));
  }
  if (name == "pthread_spin_destroy") {
    return set_result(
        static_cast<uint64_t>(threads_->SpinDestroy(cpu.ReadX(0))));
  }
  if (name == "pthread_spin_lock") {
    return set_result(
        static_cast<uint64_t>(threads_->SpinLock(cpu.ReadX(0))));
  }
  if (name == "pthread_spin_trylock") {
    return set_result(
        static_cast<uint64_t>(threads_->SpinTryLock(cpu.ReadX(0))));
  }
  if (name == "pthread_spin_unlock") {
    return set_result(
        static_cast<uint64_t>(threads_->SpinUnlock(cpu.ReadX(0))));
  }
  if (name == "__futex_wait") {
    const uint64_t timeout = cpu.ReadX(2);
    return set_negative_result(threads_->FutexWait(
        cpu.ReadX(0), static_cast<uint32_t>(cpu.ReadX(1)), current_thread,
        timeout == 0 ? std::chrono::system_clock::time_point::max()
                     : read_deadline(timeout),
        timeout != 0));
  }
  if (name == "__futex_wait_ex") {
    const uint64_t timeout = cpu.ReadX(4);
    return set_negative_result(threads_->FutexWait(
        cpu.ReadX(0), static_cast<uint32_t>(cpu.ReadX(2)), current_thread,
        timeout == 0 ? std::chrono::system_clock::time_point::max()
                     : read_deadline(timeout),
        timeout != 0));
  }
  if (name == "__futex_wake") {
    if (cpu.ReadX(0) == 0) return set_negative_result(EINVAL);
    return set_result(static_cast<uint64_t>(threads_->FutexWake(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(1)))));
  }
  if (name == "__futex_wake_ex") {
    if (cpu.ReadX(0) == 0) return set_negative_result(EINVAL);
    return set_result(static_cast<uint64_t>(threads_->FutexWake(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(2)))));
  }
  if (name == "__futex_requeue") {
    if (cpu.ReadX(0) == 0 || cpu.ReadX(1) == 0) {
      return set_negative_result(EINVAL);
    }
    return set_result(static_cast<uint64_t>(threads_->FutexRequeue(
        cpu.ReadX(0), cpu.ReadX(1), static_cast<unsigned>(cpu.ReadX(2)),
        static_cast<unsigned>(cpu.ReadX(3)))));
  }
  if (name == "getpagesize") {
    return set_result(syscalls_->guest_page_size());
  }
  if (name == "sysconf") {
    constexpr uint64_t kScPageSize = 30;
    if (cpu.ReadX(0) != kScPageSize) return set_negative_result(EINVAL);
    return set_result(syscalls_->guest_page_size());
  }
  if (name == "read" || name == "__read_chk" || name == "write" ||
      name == "__write_chk" ||
      name == "close" ||
      name == "lseek" || name == "pread" || name == "pwrite" ||
      name == "fstat" || name == "mmap" || name == "mmap64" ||
      name == "munmap" || name == "mprotect" || name == "msync" ||
      name == "fcntl" ||
      name == "dup" || name == "pipe" || name == "pipe2" ||
      name == "socket" || name == "socketpair" || name == "shutdown" ||
      name == "clock_gettime" || name == "getrandom" ||
      name == "gettimeofday" || name == "nanosleep" ||
      name == "memfd_create" || name == "ftruncate" ||
      name == "sched_yield" || name == "uname" ||
      name == "getppid" || name == "getuid" || name == "geteuid" ||
      name == "getgid" || name == "getegid" || name == "prctl" ||
      name == "ptrace") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    uint64_t number = 0;
    if (name == "read" || name == "__read_chk") {
      number = guest_syscall_numbers::kRead;
    }
    if (name == "write" || name == "__write_chk") {
      number = guest_syscall_numbers::kWrite;
    }
    if (name == "close") number = guest_syscall_numbers::kClose;
    if (name == "lseek") number = guest_syscall_numbers::kLseek;
    if (name == "pread") number = guest_syscall_numbers::kPread;
    if (name == "pwrite") number = guest_syscall_numbers::kPwrite;
    if (name == "fstat") number = guest_syscall_numbers::kFstat;
    if (name == "mmap" || name == "mmap64") {
      number = guest_syscall_numbers::kMmap;
    }
    if (name == "munmap") number = guest_syscall_numbers::kMunmap;
    if (name == "mprotect") number = guest_syscall_numbers::kMprotect;
    if (name == "msync") number = guest_syscall_numbers::kMsync;
    if (name == "fcntl") number = guest_syscall_numbers::kFcntl;
    if (name == "dup") number = guest_syscall_numbers::kDup;
    if (name == "pipe" || name == "pipe2") {
      number = guest_syscall_numbers::kPipe2;
      if (name == "pipe") arguments[1] = 0;
    }
    if (name == "socket") number = guest_syscall_numbers::kSocket;
    if (name == "socketpair") {
      number = guest_syscall_numbers::kSocketPair;
    }
    if (name == "shutdown") number = guest_syscall_numbers::kShutdown;
    if (name == "clock_gettime") {
      number = guest_syscall_numbers::kClockGettime;
    }
    if (name == "gettimeofday") {
      number = guest_syscall_numbers::kGettimeofday;
    }
    if (name == "nanosleep") number = guest_syscall_numbers::kNanosleep;
    if (name == "getrandom") number = guest_syscall_numbers::kGetrandom;
    if (name == "memfd_create") {
      number = guest_syscall_numbers::kMemfdCreate;
    }
    if (name == "ftruncate") number = guest_syscall_numbers::kFtruncate;
    if (name == "sched_yield") number = guest_syscall_numbers::kSchedYield;
    if (name == "uname") number = guest_syscall_numbers::kUname;
    if (name == "getppid") number = guest_syscall_numbers::kGetppid;
    if (name == "getuid") number = guest_syscall_numbers::kGetuid;
    if (name == "geteuid") number = guest_syscall_numbers::kGeteuid;
    if (name == "getgid") number = guest_syscall_numbers::kGetgid;
    if (name == "getegid") number = guest_syscall_numbers::kGetegid;
    if (name == "prctl") number = guest_syscall_numbers::kPrctl;
    if (name == "ptrace") number = guest_syscall_numbers::kPtrace;
    return dispatch_guest_syscall(number, arguments, true);
  }
  if (name == "open" || name == "__open_2") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2),
        0, 0};
    return dispatch_guest_syscall(
        guest_syscall_numbers::kOpenAt, arguments, true);
  }
  if (name == "openat" || name == "fstatat" || name == "faccessat" ||
      name == "readlinkat" || name == "mkdirat" || name == "unlinkat" ||
      name == "__getcwd_chk" || name == "__readlinkat_chk") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    uint64_t number = guest_syscall_numbers::kOpenAt;
    if (name == "fstatat") number = guest_syscall_numbers::kNewfstatat;
    if (name == "faccessat") number = guest_syscall_numbers::kFaccessAt;
    if (name == "readlinkat" || name == "__readlinkat_chk") {
      number = guest_syscall_numbers::kReadlinkAt;
    }
    if (name == "mkdirat") number = guest_syscall_numbers::kMkdirAt;
    if (name == "unlinkat") number = guest_syscall_numbers::kUnlinkAt;
    if (name == "__getcwd_chk") {
      number = guest_syscall_numbers::kGetcwd;
    }
    return dispatch_guest_syscall(number, arguments, true);
  }
  if (name == "stat" || name == "lstat") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0), cpu.ReadX(1),
        name == "lstat" ? 0x100u : 0u, 0, 0};
    return dispatch_guest_syscall(
        guest_syscall_numbers::kNewfstatat, arguments, true);
  }
  if (name == "dup2") {
    GuestSyscallDispatcher::Arguments arguments{cpu.ReadX(0), cpu.ReadX(1), 0,
                                                0, 0, 0};
    return dispatch_guest_syscall(
        guest_syscall_numbers::kDup3, arguments, true);
  }
  if (name == "access") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0};
    return dispatch_guest_syscall(
        guest_syscall_numbers::kFaccessAt, arguments, true);
  }
  if (name == "unlink") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0), 0, 0, 0, 0};
    return dispatch_guest_syscall(
        guest_syscall_numbers::kUnlinkAt, arguments, true);
  }
  if (name == "syscall") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index + 1));
    }
    return dispatch_guest_syscall(cpu.ReadX(0), arguments, true);
  }
  if (name == "pthread_create") {
    const uint64_t thread_out = cpu.ReadX(0);
    const uint64_t attr_address = cpu.ReadX(1);
    const uint64_t start_routine = cpu.ReadX(2);
    const uint64_t start_arg = cpu.ReadX(3);
    GuestThreadAttributes attributes;
    if (!read_thread_attributes(attr_address, &attributes)) {
      return set_result(static_cast<uint64_t>(EINVAL));
    }
    std::string create_error;
    GuestThread* thread = threads_->Create(attributes, &create_error);
    if (thread == nullptr ||
        !threads_->Start(thread, start_routine, {start_arg}, &create_error) ||
        !address_space_.WriteU64(thread_out, thread->pthread_identity())) {
      return set_result(static_cast<uint64_t>(EAGAIN));
    }
    if (attributes.detach_state != 0 &&
        threads_->Detach(thread->tid(), &create_error) != 0) {
      return set_result(static_cast<uint64_t>(EAGAIN));
    }
    return set_result(0);
  }
  if (name == "pthread_join") {
    GuestThread* target =
        threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    uint64_t joined_value = 0;
    std::string join_error;
    const int result = threads_->Join(target->tid(), &joined_value, &join_error);
    const uint64_t result_out = cpu.ReadX(1);
    if (result == 0 && result_out != 0 &&
        !address_space_.WriteU64(result_out, joined_value)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_cancelable_result(result);
  }
  if (name == "pthread_detach") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    std::string detach_error;
    return set_result(static_cast<uint64_t>(threads_->Detach(
        target->tid(), &detach_error)));
  }
  if (name == "pthread_self") {
    return set_result(current_thread == nullptr
                          ? 0
                          : current_thread->pthread_identity());
  }
  if (name == "pthread_equal") {
    return set_result(cpu.ReadX(0) == cpu.ReadX(1) ? 1 : 0);
  }
  if (name == "pthread_getattr_np") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    GuestThreadAttributes attributes;
    const int read_status = threads_->GetThreadAttributes(target, &attributes);
    if (read_status != 0) return set_result(static_cast<uint64_t>(read_status));
    const uint64_t attr_out = cpu.ReadX(1);
    int status = threads_->ThreadAttrInit(attr_out);
    if (status == 0) {
      status = threads_->ThreadAttrSetDetachState(
          attr_out, attributes.detach_state);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetStack(
          attr_out, attributes.stack_base, attributes.stack_size);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetGuardSize(
          attr_out, attributes.guard_size);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetSchedPolicy(
          attr_out, attributes.sched_policy);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetSchedPriority(
          attr_out, attributes.sched_priority);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetInheritSched(
          attr_out, attributes.inherit_sched);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetScope(attr_out, attributes.scope);
    }
    return set_result(static_cast<uint64_t>(status));
  }
  if (name == "pthread_gettid_np") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    return set_result(target == nullptr ? ESRCH : target->tid());
  }
  if (name == "pthread_setname_np") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    const std::string thread_name = read_string(cpu.ReadX(1));
    return set_result(static_cast<uint64_t>(
        threads_->SetThreadName(target, thread_name)));
  }
  if (name == "pthread_getname_np") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    const uint64_t capacity = cpu.ReadX(2);
    if (capacity == 0) return set_result(static_cast<uint64_t>(EINVAL));
    std::string thread_name;
    const int status = threads_->GetThreadName(target, &thread_name);
    if (status != 0) return set_result(static_cast<uint64_t>(status));
    if (capacity < thread_name.size() + 1) {
      return set_result(static_cast<uint64_t>(ERANGE));
    }
    if (!address_space_.Write(cpu.ReadX(1), thread_name.c_str(),
                              thread_name.size() + 1)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(0);
  }
  if (name == "pthread_setschedparam") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    uint32_t priority = 0;
    if (!address_space_.ReadU32(cpu.ReadX(2), &priority)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(static_cast<uint64_t>(threads_->SetThreadSchedParam(
        target, static_cast<int>(cpu.ReadX(1)), static_cast<int>(priority))));
  }
  if (name == "pthread_getschedparam") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    int policy = 0;
    int priority = 0;
    const int status =
        threads_->GetThreadSchedParam(target, &policy, &priority);
    if (status != 0) return set_result(static_cast<uint64_t>(status));
    if (!address_space_.WriteU32(cpu.ReadX(1), policy) ||
        !address_space_.WriteU32(cpu.ReadX(2), priority)) {
      return set_result(static_cast<uint64_t>(EFAULT));
    }
    return set_result(0);
  }
  if (name == "pthread_setschedprio") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    int policy = 0;
    int priority = 0;
    threads_->GetThreadSchedParam(target, &policy, &priority);
    return set_result(static_cast<uint64_t>(threads_->SetThreadSchedParam(
        target, policy, static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "pthread_setaffinity_np") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    const size_t size = static_cast<size_t>(cpu.ReadX(1));
    const uint64_t mask = cpu.ReadX(2);
    if (size < kGuestCpuSetSize || !address_space_.IsReadable(mask, size)) {
      return set_result(static_cast<uint64_t>(EINVAL));
    }
    return set_result(static_cast<uint64_t>(threads_->SetThreadAffinity(
        target, reinterpret_cast<const void*>(mask), size)));
  }
  if (name == "pthread_getaffinity_np") {
    GuestThread* target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr) return set_result(static_cast<uint64_t>(ESRCH));
    const size_t size = static_cast<size_t>(cpu.ReadX(1));
    const uint64_t mask = cpu.ReadX(2);
    if (size < kGuestCpuSetSize || !address_space_.IsWritable(mask, size)) {
      return set_result(static_cast<uint64_t>(EINVAL));
    }
    return set_result(static_cast<uint64_t>(threads_->GetThreadAffinity(
        target, reinterpret_cast<void*>(mask), size)));
  }
  if (name == "pthread_exit") {
    cpu.RequestThreadExit(cpu.ReadX(0));
    return true;
  }
  if (name == "__pthread_cleanup_push") {
    return set_result(static_cast<uint64_t>(threads_->PushCleanup(
        current_thread, cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2))));
  }
  if (name == "__pthread_cleanup_pop") {
    return set_result(static_cast<uint64_t>(threads_->PopCleanup(
        current_thread, cpu.ReadX(0), cpu.ReadX(1) != 0, cpu, error)));
  }
  if (name == "__errno") {
    return set_result(threads_->ErrnoAddress(current_thread));
  }
  if (name == "__clear_cache") {
    if (!address_space_.InvalidateCode(cpu.ReadX(0), cpu.ReadX(1), error)) {
      return false;
    }
    return set_result(0);
  }
  if (name == "__tls_get_addr") {
    uint64_t module_id = 0;
    uint64_t offset = 0;
    if (!address_space_.ReadU64(cpu.ReadX(0), &module_id) ||
        !address_space_.ReadU64(cpu.ReadX(0) + 8, &offset) ||
        module_id > UINT32_MAX) {
      return set_result(0);
    }
    return set_result(threads_->TlsGetAddr(
        current_thread, static_cast<uint32_t>(module_id), offset));
  }
  if (name == "__tlsdesc_resolve") {
    auto descriptor = tlsdesc_entries_.find(cpu.ReadX(0));
    if (descriptor == tlsdesc_entries_.end() || current_thread == nullptr) {
      return set_result(0);
    }
    const uint64_t address =
        threads_->TlsGetAddr(current_thread, descriptor->second.module_id,
                             descriptor->second.offset);
    return set_result(address == 0
                          ? 0
                          : address - current_thread->tls().block);
  }
  if (name == "getauxval") {
    constexpr uint64_t kAtPagesz = 6;
    if (cpu.ReadX(0) == kAtPagesz) {
      return set_result(syscalls_->guest_page_size());
    }
    return set_result(0);
  }
  if (name == "__system_property_get") {
    const std::string key = read_string(cpu.ReadX(0));
    uint64_t out = cpu.ReadX(1);
    const char* value = "";
    if (key == "ro.build.version.sdk") value = "37";
#if defined(__x86_64__)
    if (key == "ro.product.cpu.abi") value = "x86_64";
#elif defined(__aarch64__)
    if (key == "ro.product.cpu.abi") value = "arm64-v8a";
#endif
    const size_t length = std::strlen(value);
    if (out != 0 && !address_space_.Write(out, value, length + 1)) {
      if (error != nullptr) *error = "nativevm: property output fault";
      return false;
    }
    return set_result(length);
  }
  if (name == "dlopen") {
    return set_result(ResolveDlopen(cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))));
  }
  if (name == "dlsym") {
    return set_result(ResolveDlsym(cpu.ReadX(0), cpu.ReadX(1)));
  }
  if (name == "dlclose") {
    return set_result(static_cast<uint64_t>(
        ResolveDlclose(cpu.ReadX(0), cpu, error)));
  }
  if (name == "dl_iterate_phdr") {
    return set_result(static_cast<uint64_t>(ResolveDlIterate(
        cpu.ReadX(0), cpu.ReadX(1), cpu, error)));
  }
  if (name == "dlerror") {
    const uint64_t error = dl_error_;
    dl_error_ = 0;
    return set_result(error);
  }
  if (name == "dladdr") {
    const uint64_t address = cpu.ReadX(0);
    const uint64_t info = cpu.ReadX(1);
    uint64_t begin = 0;
    uint64_t end = 0;
    if (!ResolveGuestRam(address, &begin, &end)) return set_result(0);
    const ElfImage* owner = nullptr;
    for (const auto& module : modules_) {
      if (module->base() == begin) {
        owner = module.get();
        break;
      }
    }
    if (owner == nullptr) return set_result(0);
    auto existing = path_strings_.find(begin);
    uint64_t path = existing == path_strings_.end() ? 0 : existing->second;
    if (path == 0) {
      path = AllocateGuestString(owner->guest_path(), error);
      if (path == 0) return false;
      path_strings_[begin] = path;
    }
    if (!address_space_.WriteU64(info, path) ||
        !address_space_.WriteU64(info + 8, begin) ||
        !address_space_.WriteU64(info + 16, 0) ||
        !address_space_.WriteU64(info + 24, address)) {
      if (error != nullptr) *error = "nativevm: dladdr output fault";
      return false;
    }
    return set_result(1);
  }
  if (name == "_exit") {
    cpu.RequestThreadExit(static_cast<uint32_t>(cpu.ReadX(0)));
    return true;
  }
  if (name == "__assert2") {
    EmitGuestLog(7, "GuestAssert", read_string(cpu.ReadX(0)));
    return raise_guest_abort();
  }
  if (name == "opendir" || name == "popen") {
    return set_syscall_error(ENOSYS);
  }
  if (name == "readdir") return set_result(0);
  if (name == "closedir") return set_result(0);
  if (name == "pclose") return set_negative_result(ENOSYS);
  if (name == "fork" || name == "execv" || name == "waitpid" ||
      name == "accept" || name == "bind" || name == "connect" ||
      name == "getsockname" || name == "listen") {
    return set_negative_result(ENOSYS);
  }
  if (name == "getrlimit") {
    constexpr uint64_t kRlimitNofile = 7;
    if (!address_space_.IsWritable(cpu.ReadX(1), 16)) {
      return set_negative_result(EFAULT);
    }
    const uint64_t limit = cpu.ReadX(0) == kRlimitNofile ? 1024 : 0;
    address_space_.WriteU64(cpu.ReadX(1), limit);
    address_space_.WriteU64(cpu.ReadX(1) + 8, limit);
    return set_result(0);
  }
  if (name == "getxattr") return set_negative_result(ENODATA);
  if (name == "realpath") {
    const std::string path = read_string(cpu.ReadX(0));
    if (cpu.ReadX(1) == 0) {
      return set_result(AllocateGuestString(path, error));
    }
    if (!address_space_.IsWritable(cpu.ReadX(1), path.size() + 1) ||
        !address_space_.Write(cpu.ReadX(1), path.c_str(), path.size() + 1)) {
      return set_negative_result(EFAULT);
    }
    return set_result(cpu.ReadX(1));
  }
  if (name == "statfs" || name == "statvfs") {
    constexpr size_t kFilesystemInfoSize = 256;
    if (!address_space_.IsWritable(cpu.ReadX(1), kFilesystemInfoSize)) {
      return set_negative_result(EFAULT);
    }
    std::vector<uint8_t> info(kFilesystemInfoSize, 0);
    address_space_.Write(cpu.ReadX(1), info.data(), info.size());
    return set_result(0);
  }
  if (name == "sscanf" || name == "swprintf") return set_result(0);
  if (name == "strtod" || name == "strtof" || name == "strtold") {
    const std::string text = read_string(cpu.ReadX(0));
    char* end = nullptr;
    const long double value = std::strtold(text.c_str(), &end);
    if (cpu.ReadX(1) != 0) {
      address_space_.WriteU64(
          cpu.ReadX(1),
          cpu.ReadX(0) + static_cast<uint64_t>(end - text.c_str()));
    }
    if (name == "strtof") cpu.SetFloatReturn(static_cast<float>(value));
    else if (name == "strtod") cpu.SetDoubleReturn(static_cast<double>(value));
    else {
      long double out = value;
      std::memcpy(cpu.context().vector[0], &out, sizeof(out));
    }
    return true;
  }
  if (name == "wcslen") {
    uint64_t length = 0;
    uint32_t value = 1;
    while (length < (1u << 20) &&
           address_space_.ReadU32(cpu.ReadX(0) + length * 4, &value) &&
           value != 0) {
      ++length;
    }
    return set_result(length);
  }
  if (name == "wmemcmp" || name == "wmemchr") {
    const uint64_t count = cpu.ReadX(2);
    if (count > (1u << 20) ||
        !address_space_.IsReadable(cpu.ReadX(0), count * 4) ||
        (name == "wmemcmp" &&
         !address_space_.IsReadable(cpu.ReadX(1), count * 4))) {
      return set_negative_result(EFAULT);
    }
    if (name == "wmemcmp") {
      std::vector<uint32_t> left(static_cast<size_t>(count));
      std::vector<uint32_t> right(static_cast<size_t>(count));
      address_space_.Read(cpu.ReadX(0), left.data(), left.size() * 4);
      address_space_.Read(cpu.ReadX(1), right.data(), right.size() * 4);
      int result = 0;
      for (size_t index = 0; index < left.size(); ++index) {
        if (left[index] != right[index]) {
          result = left[index] < right[index] ? -1 : 1;
          break;
        }
      }
      return set_result(static_cast<uint64_t>(static_cast<int64_t>(result)));
    }
    const uint32_t needle = static_cast<uint32_t>(cpu.ReadX(1));
    for (uint64_t index = 0; index < count; ++index) {
      uint32_t value = 0;
      address_space_.ReadU32(cpu.ReadX(0) + index * 4, &value);
      if (value == needle) return set_result(cpu.ReadX(0) + index * 4);
    }
    return set_result(0);
  }
  if (name == "wcstod" || name == "wcstof" || name == "wcstol" ||
      name == "wcstold" || name == "wcstoll" || name == "wcstoul" ||
      name == "wcstoull") {
    return set_result(0);
  }
  if (name == "__stack_chk_fail") {
    EmitGuestLog(7, "GuestAbort", "stack canary failure");
    return raise_guest_abort();
  }
  if (external_fallback_) {
    return external_fallback_(token, cpu, error);
  }
  if (error != nullptr) *error = "nativevm: unsupported external " + name;
  return false;
}

NativeCallResult GuestNativeRuntime::CallExport(
    const std::string& name, const std::vector<uint64_t>& arguments) {
  NativeCallResult result;
  GuestSymbol symbol;
  if (!FindExport(name, &symbol)) {
    result.error = "nativevm: export not found: " + name;
    return result;
  }
  return CallAddress(symbol.address, arguments);
}

bool GuestNativeRuntime::FindExport(const std::string& name,
                                    GuestSymbol* symbol) const {
  auto it = exports_.find(name);
  if (it == exports_.end() || symbol == nullptr) return false;
  *symbol = it->second;
  return true;
}

NativeCallResult GuestNativeRuntime::CallAddress(
    uint64_t address, const std::vector<uint64_t>& arguments) {
  NativeCallResult result;
  if (main_thread_ == nullptr) {
    result.error = "nativevm: main guest thread is not initialized";
    return result;
  }
  GuestThreadResult run =
      threads_->Run(main_thread_, address, arguments);
  result.ok = run.ok;
  result.value = run.value;
  result.steps = run.steps;
  result.first_pc = run.first_pc;
  result.last_pc = run.last_pc;
  result.error = std::move(run.error);
  result.termination = run.termination;
  if (!result.ok) {
    uint32_t instruction = 0;
    const bool read = address_space_.ReadU32(run.last_pc, &instruction);
#if defined(__ANDROID__)
    __android_log_print(
        ANDROID_LOG_INFO, "DexVmNative",
        "guest call failed pc=%llx insn=%08x read=%d steps=%llu: %s",
        static_cast<unsigned long long>(run.last_pc), instruction, read ? 1 : 0,
        static_cast<unsigned long long>(run.steps), run.error.c_str());
#else
    (void)read;
#endif
  }
  return result;
}

}  // namespace dexvm::nativevm
