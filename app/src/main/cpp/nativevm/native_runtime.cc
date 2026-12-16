#include "nativevm/native_runtime.h"

#include <sys/mman.h>
#if defined(__ANDROID__)
#include <sys/sendfile.h>
#endif
#include <sys/stat.h>
#include <sys/statvfs.h>
#if defined(__ANDROID__)
#include <sys/sysinfo.h>
#endif
#include <sys/wait.h>
#if defined(__ANDROID__)
#include <ctype.h>
#include <zlib.h>
#endif
#include <dirent.h>
#include <fcntl.h>
#include <locale.h>
#include <signal.h>
#include <unistd.h>
#include <wchar.h>

#if defined(__ANDROID__)
#include <android/fdsan.h>
#include <android/log.h>
#include <android/looper.h>
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <limits>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include <utility>

#include "nativevm/external_call.h"
#include "nativevm/guest_math.h"
#include "nativevm/guest_string.h"
#include "nativevm/library_paths.h"
#include "nativevm/syscall_internal.h"

namespace dexvm::nativevm {

NativeRuntime::NativeRuntime()
    : threads_(std::make_unique<GuestThreadManager>(
          address_space_,
          [this](uint64_t token, A64Cpu &cpu, std::string *error) {
            return HandleExternal(token, cpu, error);
          },
          [this](A64Cpu &cpu, std::string *error) {
            return HandleGuestSyscall(cpu, error);
          })) {
#if defined(__aarch64__)
  SetA64BlockCacheEnabled(true);
#endif
  signals_ = std::make_unique<GuestSignalDispatcher>(address_space_, *threads_);
  signals_->SetProcessIdentity(process_virtual_pid_);
  threads_->SetBoundaryCheck([this](A64Cpu &cpu, std::string *error) {
    return signals_->CheckPending(cpu, error);
  });
  threads_->SetFaultHandler(
      [this](A64FaultKind kind, A64Cpu &cpu, std::string *error) {
        return signals_->HandleFault(kind, cpu, error);
      });
  syscalls_ =
      std::make_unique<GuestSyscallDispatcher>(address_space_, *threads_, 4096);
  syscalls_->SetSignalDispatcher(signals_.get());
  environment_ = {
      {"PATH", "/system/bin"},
      {"ANDROID_ROOT", "/system"},
      {"ANDROID_DATA", "/data"},
  };
  threads_->SetExitCallback(
      [this](GuestThread &thread, A64Cpu &cpu, std::string *error) {
        return RunThreadKeyDestructors(thread, cpu, error);
      });
  const char *symbols[] = {
      "__cxa_finalize",
      "__cxa_atexit",
      "__register_atfork",
      "dlopen",
      "dlsym",
      "dlclose",
      "dlerror",
      "dladdr",
      "dl_iterate_phdr",
      "__android_log_print",
      "__android_log_write",
      "__android_log_vprint",
      "__android_log_assert",
      "__android_log_buf_print",
      "__stack_chk_fail",
      "fopen",
      "fgets",
      "strtol",
      "fclose",
      "getpid",
      "fread",
      "__fread_chk",
      "__sF",
      "memset",
      "strlen",
      "memcpy",
      "strcmp",
      "fwrite",
      "vfprintf",
      "fputc",
      "fileno",
      "asprintf",
      "vasprintf",
      "android_set_abort_message",
      "openlog",
      "syslog",
      "closelog",
      "abort",
      "malloc",
      "free",
      "posix_memalign",
      "realloc",
      "memcmp",
      "memmove",
      "memchr",
      "snprintf",
      "vsnprintf",
      "sprintf",
      "vsprintf",
      "__snprintf_chk",
      "__vsnprintf_chk",
      "__sprintf_chk",
      "__vsprintf_chk",
      "read",
      "write",
      "readv",
      "writev",
      "open",
      "__read_chk",
      "__open_2",
      "openat2",
      "openat",
      "close",
      "lseek",
      "__clear_cache",
      "pread",
      "pwrite",
      "preadv",
      "pwritev",
      "preadv2",
      "pwritev2",
      "fstat",
      "stat",
      "lstat",
      "lstat64",
      "fstatat",
      "mkdir",
      "mknod",
      "mknodat",
      "remove",
      "ferror",
      "fseek",
      "ftell",
      "rewind",
      "fscanf",
      "mmap",
      "mmap64",
      "munmap",
      "mprotect",
      "msync",
      "fcntl",
      "dup",
      "dup2",
      "ioctl",
      "select",
      "pipe",
      "pipe2",
      "socket",
      "socketpair",
      "shutdown",
      "clock_gettime",
      "clock_getres",
      "clock_nanosleep",
      "gettimeofday",
      "nanosleep",
      "sleep",
      "getrandom",
      "crc32",
      "get_crc_table",
      "inflate",
      "inflateEnd",
      "inflateInit2_",
      "ftruncate",
      "access",
      "faccessat",
      "faccessat2",
      "readlinkat",
      "mkdirat",
      "unlinkat",
      "unlink",
      "getcwd",
      "__getcwd_chk",
      "__FD_CLR_chk",
      "__FD_ISSET_chk",
      "__FD_SET_chk",
      "__ctype_get_mb_cur_max",
      "ALooper_acquire",
      "ALooper_addFd",
      "ALooper_prepare",
      "ALooper_release",
      "ALooper_removeFd",
      "android_fdsan_exchange_owner_tag",
      "getpagesize",
      "uname",
      "getppid",
      "getuid",
      "geteuid",
      "getgid",
      "getegid",
      "prctl",
      "ptrace",
      "getresuid",
      "getresgid",
      "getgroups",
      "getsid",
      "getpgid",
      "getpgrp",
      "setpgid",
      "wait",
      "sched_getaffinity",
      "sched_setaffinity",
      "getcpu",
      "__sched_cpucount",
      "__readlink_chk",
      "sysinfo",
      "time",
      "localtime",
      "strftime",
      "strtok",
      "strdup",
      "strerror",
      "strcasestr",
      "setjmp",
      "_ctype_",
      "inotify_init",
      "inotify_add_watch",
      "inotify_rm_watch",
      "random",
      "rand",
      "arc4random",
      "arc4random_uniform",
      "arc4random_buf",
      "srandom",
      "usleep",
      "sincos",
      "sincosf",
      "sysconf",
      "sched_yield",
      "pthread_mutex_init",
      "pthread_mutex_destroy",
      "pthread_mutex_lock",
      "pthread_mutex_trylock",
      "pthread_mutex_timedlock",
      "pthread_mutex_timedlock_monotonic_np",
      "pthread_mutex_clocklock",
      "pthread_mutex_unlock",
      "pthread_mutexattr_init",
      "pthread_mutexattr_destroy",
      "pthread_mutexattr_gettype",
      "pthread_mutexattr_settype",
      "pthread_mutexattr_getpshared",
      "pthread_mutexattr_setpshared",
      "pthread_mutexattr_getprotocol",
      "pthread_mutexattr_setprotocol",
      "pthread_attr_init",
      "pthread_attr_destroy",
      "pthread_attr_getdetachstate",
      "pthread_attr_setdetachstate",
      "pthread_attr_getstacksize",
      "pthread_attr_setstacksize",
      "pthread_attr_getstack",
      "pthread_attr_setstack",
      "pthread_attr_getguardsize",
      "pthread_attr_setguardsize",
      "pthread_attr_getschedpolicy",
      "pthread_attr_setschedpolicy",
      "pthread_attr_getschedparam",
      "pthread_attr_setschedparam",
      "pthread_attr_getinheritsched",
      "pthread_attr_setinheritsched",
      "pthread_attr_getscope",
      "pthread_attr_setscope",
      "pthread_cond_init",
      "pthread_cond_destroy",
      "pthread_condattr_init",
      "pthread_condattr_destroy",
      "pthread_condattr_getclock",
      "pthread_condattr_setclock",
      "pthread_condattr_getpshared",
      "pthread_condattr_setpshared",
      "pthread_cond_wait",
      "pthread_cond_timedwait",
      "pthread_cond_timedwait_monotonic_np",
      "pthread_cond_clockwait",
      "pthread_cond_signal",
      "pthread_cond_broadcast",
      "pthread_rwlock_init",
      "pthread_rwlock_destroy",
      "pthread_rwlock_rdlock",
      "pthread_rwlock_tryrdlock",
      "pthread_rwlock_timedrdlock",
      "pthread_rwlock_timedrdlock_monotonic_np",
      "pthread_rwlock_clockrdlock",
      "pthread_rwlock_wrlock",
      "pthread_rwlock_trywrlock",
      "pthread_rwlock_timedwrlock",
      "pthread_rwlock_timedwrlock_monotonic_np",
      "pthread_rwlock_clockwrlock",
      "pthread_rwlock_unlock",
      "pthread_barrier_init",
      "pthread_rwlockattr_init",
      "pthread_rwlockattr_destroy",
      "pthread_rwlockattr_getpshared",
      "pthread_rwlockattr_setpshared",
      "pthread_rwlockattr_getkind_np",
      "pthread_rwlockattr_setkind_np",
      "pthread_barrier_destroy",
      "pthread_barrier_wait",
      "pthread_barrierattr_init",
      "pthread_barrierattr_destroy",
      "pthread_barrierattr_getpshared",
      "pthread_barrierattr_setpshared",
      "pthread_spin_init",
      "pthread_spin_destroy",
      "pthread_spin_lock",
      "pthread_spin_trylock",
      "pthread_spin_unlock",
      "calloc",
      "pthread_getspecific",
      "pthread_once",
      "pthread_setspecific",
      "pthread_key_delete",
      "pthread_key_create",
      "getauxval",
      "__system_property_get",
      "AndroidBitmap_getInfo",
      "AndroidBitmap_lockPixels",
      "AndroidBitmap_unlockPixels",
      "strncmp",
      "getenv",
      "setenv",
      "unsetenv",
      "clearenv",
      "memfd_create",
      "fprintf",
      "fflush",
      "pthread_create",
      "pthread_join",
      "pthread_detach",
      "pthread_self",
      "pthread_equal",
      "pthread_exit",
      "__errno",
      "syscall",
      "signal",
      "sigaction",
      "sigprocmask",
      "pthread_sigmask",
      "raise",
      "kill",
      "tgkill",
      "pthread_kill",
      "sigpending",
      "sigsuspend",
      "sigwait",
      "sigwaitinfo",
      "sigtimedwait",
      "sigaltstack",
      "sigemptyset",
      "sigfillset",
      "sigaddset",
      "sigdelset",
      "sigismember",
      "sigreturn",
      "__restore_rt",
      "alarm",
      "setitimer",
      "getitimer",
      "__tls_get_addr",
      "__tlsdesc_resolve",
      "pthread_getattr_np",
      "pthread_gettid_np",
      "pthread_setname_np",
      "pthread_getname_np",
      "pthread_setschedparam",
      "pthread_getschedparam",
      "pthread_setschedprio",
      "pthread_setaffinity_np",
      "pthread_getaffinity_np",
      "__pthread_cleanup_push",
      "__pthread_cleanup_pop",
      "__futex_wait",
      "__futex_wait_ex",
      "__futex_wake",
      "__futex_wake_ex",
      "__futex_requeue",
  };
  uint64_t token = kExternalThunkBase + 1;
  for (const char *symbol : symbols) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  }
  VisitGuestMathSymbols([&](const std::string &symbol) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  });
  VisitGuestStringSymbols([&](const std::string &symbol) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  });
  const char *compatibility_symbols[] = {
      "ASharedMemory_create",
      "ASharedMemory_getSize",
      "ASharedMemory_setProt",
      "__assert2",
      "__memcpy_chk",
      "__memset_chk",
      "__readlinkat_chk",
      "__strcat_chk",
      "__strcpy_chk",
      "__strncat_chk",
      "__strncpy_chk2",
      "__write_chk",
      "_exit",
      "exit",
      "accept",
      "accept4",
      "bind",
      "bsearch",
      "cbrt",
      "closedir",
      "connect",
      "dprintf",
      "epoll_create",
      "epoll_create1",
      "epoll_ctl",
      "epoll_wait",
      "epoll_pwait",
      "epoll_pwait2",
      "eventfd",
      "eventfd2",
      "pselect",
      "timerfd_create",
      "timerfd_settime",
      "timerfd_gettime",
      "signalfd",
      "signalfd4",
      "execv",
      "exp",
      "fork",
      "fputs",
      "printf",
      "vprintf",
      "putchar",
      "fgetc",
      "putc",
      "strndup",
      "malloc_usable_size",
      "fdopen",
      "fchown",
      "puts",
      "freelocale",
      "frexp",
      "freeaddrinfo",
      "getaddrinfo",
      "getc",
      "getpeername",
      "getrlimit",
      "getsockname",
      "getsockopt",
      "gettid",
      "getxattr",
      "gmtime_r",
      "inet_ntop",
      "inet_pton",
      "isdigit_l",
      "islower_l",
      "isupper_l",
      "iswlower_l",
      "isxdigit_l",
      "ldexp",
      "listen",
      "localtime_r",
      "log",
      "madvise",
      "mbrlen",
      "mbrtowc",
      "mbsnrtowcs",
      "mbsrtowcs",
      "mbtowc",
      "memalign",
      "mktime",
      "newlocale",
      "opendir",
      "pclose",
      "perror",
      "poll",
      "ppoll",
      "popen",
      "qsort",
      "chmod",
      "chown",
      "lchown",
      "readdir",
      "realpath",
      "recv",
      "recvfrom",
      "recvmsg",
      "recvmmsg",
      "send",
      "sendmmsg",
      "sendto",
      "readlink",
      "setfsgid",
      "setfsuid",
      "setgid",
      "setgroups",
      "setpriority",
      "setregid",
      "setresgid",
      "setresuid",
      "setreuid",
      "setsockopt",
      "setuid",
      "sscanf",
      "statfs",
      "statvfs",
      "strerror_r",
      "strftime_l",
      "strtod",
      "strtof",
      "strtold",
      "strtold_l",
      "strtoll_l",
      "strtoull_l",
      "swprintf",
      "timegm",
      "ungetc",
      "uselocale",
      "vsscanf",
      "waitpid",
      "wcrtomb",
      "wcslen",
      "wcsnrtombs",
      "wcstod",
      "wcstof",
      "wcstol",
      "wcstold",
      "wcstoll",
      "wcstoul",
      "wcstoull",
      "wmemchr",
      "wmemcmp",
      "wmemcpy",
      "wmemmove",
      "wmemset",
      "__cxa_thread_atexit_impl",
      "btowc",
      "chdir",
      "fchmod",
      "copy_file_range",
      "fchmodat",
      "fchmodat2",
      "fchownat",
      "fdopendir",
      "fputwc",
      "fseeko",
      "ftello",
      "fstatfs",
      "fstatfs64",
      "fsync",
      "fdatasync",
      "futimens",
      "futimes",
      "futimesat",
      "sync",
      "fallocate",
      "posix_fallocate",
      "posix_fadvise",
      "readahead",
      "close_range",
      "getwc",
      "isatty",
      "iswalpha_l",
      "iswblank_l",
      "iswcntrl_l",
      "iswdigit_l",
      "iswprint_l",
      "iswpunct_l",
      "iswspace_l",
      "iswupper_l",
      "iswxdigit_l",
      "link",
      "linkat",
      "localeconv",
      "pathconf",
      "rename",
      "sendfile",
      "setlocale",
      "strcoll_l",
      "strtoll",
      "strtoul",
      "strtoull",
      "strxfrm_l",
      "symlink",
      "symlinkat",
      "towlower_l",
      "towupper_l",
      "truncate",
      "umask",
      "ungetwc",
      "utimensat",
      "wcscoll_l",
      "wcsxfrm_l",
      "wctob",
  };
  for (const char *symbol : compatibility_symbols) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  }
  std::string environment_error;
  if (!RebuildGuestEnvironment(&environment_error)) {
    std::fprintf(stderr, "nativevm: %s\n", environment_error.c_str());
  }
}

void NativeRuntime::SetProcessIdentity(
    std::string package_name, std::string data_root, uint32_t process_pid,
    uint32_t parent_process_pid, uint32_t process_uid,
    GuestChildPidAllocator child_pid_allocator, void *child_pid_allocator_ctx,
    std::string host_apk_path) {
  process_package_name_ = std::move(package_name);
  process_data_root_ = std::move(data_root);
  process_host_apk_path_ = std::move(host_apk_path);
  process_virtual_pid_ = process_pid;
  process_virtual_parent_pid_ = parent_process_pid;
  process_virtual_uid_ = process_uid;
  process_virtual_group_id_ = process_virtual_pid_ != 0
                                  ? process_virtual_pid_
                                  : static_cast<uint32_t>(::getpgrp());
  process_virtual_session_id_ = process_virtual_pid_ != 0
                                    ? process_virtual_pid_
                                    : static_cast<uint32_t>(::getsid(0));
  {
    std::lock_guard<std::mutex> lock(process_children_mutex_);
    guest_to_host_child_pid_.clear();
    host_to_guest_child_pid_.clear();
    guest_child_process_group_.clear();
    guest_child_session_id_.clear();
  }
  child_pid_allocator_ = child_pid_allocator;
  child_pid_allocator_ctx_ = child_pid_allocator_ctx;
  if (syscalls_ != nullptr) {
    syscalls_->SetPathMapping(process_package_name_, process_data_root_,
                              process_host_apk_path_);
    syscalls_->SetProcessIdentity(
        process_virtual_pid_, process_virtual_parent_pid_, process_virtual_uid_,
        process_virtual_group_id_, process_virtual_session_id_);
    if (signals_ != nullptr) {
      signals_->SetProcessIdentity(process_virtual_pid_);
    }
  }
}

NativeRuntime::~NativeRuntime() {
  // Workers capture signal/syscall seams owned by this runtime. Join them while
  // every dependency is still alive; reverse member destruction would otherwise
  // tear down those seams before the worker carriers stop.
  // Keep the GuestThreadManager pointer valid while active guest threads are
  // being cancelled; clearing the unique_ptr first makes concurrent
  // ExternalCallContext::threads_ users dereference a null reference during
  // shutdown.
  if (threads_ != nullptr) threads_->StopAll();
  threads_.reset();
}

bool NativeRuntime::RebuildGuestEnvironment(std::string *error) {
  std::vector<std::pair<std::string, std::string>> entries;
  {
    std::lock_guard<std::mutex> lock(environment_mutex_);
    for (const auto &entry : environment_) {
      entries.push_back(entry);
    }
  }
  constexpr uint64_t kStorageSize = 0x4000;
  constexpr uint64_t kVectorOffset = 0x2000;
  if (guest_environ_storage_ == 0) {
    void *storage = address_space_.Reserve(kStorageSize, PROT_READ | PROT_WRITE,
                                           "guest-environ", error);
    if (storage == nullptr)
      return false;
    guest_environ_storage_ = reinterpret_cast<uint64_t>(storage);
  }
  std::vector<uint64_t> pointers;
  pointers.reserve(entries.size());
  for (const auto &entry : entries) {
    const uint64_t string_address =
        AllocateGuestString(entry.first + "=" + entry.second, error);
    if (string_address == 0)
      return false;
    pointers.push_back(string_address);
  }
  if (pointers.size() >= kVectorOffset / sizeof(uint64_t)) {
    if (error != nullptr)
      *error = "nativevm: Guest environment overflow";
    return false;
  }
  const uint64_t vector_address = guest_environ_storage_ + kVectorOffset;
  for (size_t index = 0; index < pointers.size(); ++index) {
    address_space_.WriteU64(vector_address + index * sizeof(uint64_t),
                            pointers[index]);
  }
  address_space_.WriteU64(vector_address + pointers.size() * sizeof(uint64_t),
                          0);
  address_space_.WriteU64(guest_environ_storage_, vector_address);
  external_symbols_["environ"] = guest_environ_storage_;
  external_symbols_["__environ"] = guest_environ_storage_;
  return true;
}

uint64_t NativeRuntime::AllocateGuest(size_t size, size_t alignment,
                                      std::string *error) {
  if (size == 0)
    size = 1;
  if (alignment < 16)
    alignment = 16;
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (alignment > page_size || (alignment & (alignment - 1)) != 0) {
    alignment = page_size;
  }
  const size_t mapped_size =
      static_cast<size_t>((size + page_size - 1) & ~(page_size - 1));
  void *allocation =
      address_space_.Reserve(mapped_size, PROT_READ | PROT_WRITE, "guest-heap",
                             error, GuestMemoryKind::kHeap);
  if (allocation == nullptr)
    return 0;
  const uint64_t address = reinterpret_cast<uint64_t>(allocation);
  {
    std::lock_guard<std::mutex> lock(allocation_mutex_);
    allocations_[address] = mapped_size;
  }
  return address;
}

void NativeRuntime::ReleaseGuestAllocation(uint64_t address) {
  size_t size = 0;
  {
    std::lock_guard<std::mutex> lock(allocation_mutex_);
    auto allocation = allocations_.find(address);
    if (allocation == allocations_.end())
      return;
    size = allocation->second;
    allocations_.erase(allocation);
  }
  std::string ignored;
  address_space_.Unmap(address, size, &ignored);
}

uint64_t NativeRuntime::AllocateGuestString(const std::string &value,
                                            std::string *error) {
  uint64_t address = AllocateGuest(value.size() + 1, 8, error);
  if (address == 0)
    return 0;
  if (!address_space_.Write(address, value.c_str(), value.size() + 1)) {
    if (error != nullptr)
      *error = "nativevm: failed to write guest string";
    return 0;
  }
  return address;
}

bool NativeRuntime::ResolveGuestRam(uint64_t address, uint64_t *begin,
                                    uint64_t *end) const {
  for (const auto &module : modules_) {
    const uint64_t module_begin = module->base();
    const uint64_t module_end = module_begin + module->mapped_size();
    if (address >= module_begin && address < module_end) {
      if (begin != nullptr)
        *begin = module_begin;
      if (end != nullptr)
        *end = module_end;
      return true;
    }
  }
  return false;
}

uint64_t NativeRuntime::GuestCStringLength(uint64_t address) const {
  uint64_t length = 0;
  uint8_t value = 0;
  while (length < (1u << 20) &&
         address_space_.ReadU8(address + length, &value) && value != 0) {
    ++length;
  }
  return length;
}

bool NativeRuntime::PrepareJniShell(std::string *error) {
  if (guest_java_vm_ != 0)
    return true;
  if (!EnsureMainThread(error))
    return false;
  if (!InitializeGuestStdio(error))
    return false;
  const uint64_t java_vm_table = AllocateGuest(64, 8, error);
  const uint64_t java_vm = AllocateGuest(8, 8, error);
  const uint64_t jni_env = main_thread_->jni_env();
  if (java_vm_table == 0 || java_vm == 0 || jni_env == 0)
    return false;
  constexpr uint64_t kGetEnvOffset = 0x30;
  const uint64_t get_env_token = kExternalThunkBase + 0x10000;
  external_names_[get_env_token] = "jni:GetEnv";
  if (!address_space_.WriteU64(java_vm, java_vm_table) ||
      !address_space_.WriteU64(java_vm_table + kGetEnvOffset, get_env_token)) {
    if (error != nullptr)
      *error = "nativevm: failed to build guest JavaVM table";
    return false;
  }
  guest_java_vm_ = java_vm;
  guest_jni_env_ = jni_env;
  return true;
}

bool NativeRuntime::InitializeGuestStdio(std::string *error) {
  if (guest_stdio_globals_ != 0) return true;
  const uint64_t handles[3] = {next_file_handle_, next_file_handle_ + 1,
                               next_file_handle_ + 2};
  const uint64_t slots = AllocateGuest(3 * sizeof(uint64_t), 8, error);
  if (slots == 0) return false;
  if (!address_space_.Write(slots, handles, sizeof(handles))) {
    ReleaseGuestAllocation(slots);
    if (error != nullptr) *error = "nativevm: cannot initialize Guest stdio";
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(file_mutex_);
    for (size_t index = 0; index < 3; ++index) {
      auto file = std::make_unique<GuestFileState>();
      file->fd = static_cast<int>(index);
      file->owned = false;
      guest_files_[handles[index]] = std::move(file);
    }
  }
  next_file_handle_ += 3;
  external_symbols_["stdin"] = slots;
  external_symbols_["stdout"] = slots + sizeof(uint64_t);
  external_symbols_["stderr"] = slots + 2 * sizeof(uint64_t);
  guest_stdio_globals_ = slots;
  return true;
}

NativeCallResult NativeRuntime::CallJniOnLoad() {
  NativeCallResult result;
  if (guest_java_vm_ == 0) {
    result.error = "nativevm: guest JavaVM shell not prepared";
    return result;
  }
  return CallExport("JNI_OnLoad", {guest_java_vm_, 0});
}

uint64_t NativeRuntime::RegisterExternalThunk(const std::string &logical_name) {
  const uint64_t token = next_external_token_++;
  external_names_[token] = logical_name;
  return token;
}

bool NativeRuntime::FindExternalSymbol(const std::string &name,
                                       uint64_t *token) const {
  if (token == nullptr)
    return false;
  for (const auto &entry : external_symbols_) {
    if (entry.first == name) {
      *token = entry.second;
      return true;
    }
  }
  for (const auto &entry : external_names_) {
    if (entry.second == name) {
      *token = entry.first;
      return true;
    }
  }
  return false;
}

bool NativeRuntime::ExternalNameForToken(uint64_t token,
                                         std::string *name) const {
  auto found = external_names_.find(token);
  if (found == external_names_.end() || name == nullptr)
    return false;
  *name = found->second;
  return true;
}

bool NativeRuntime::BindJavaThreadPeer(uint64_t pthread_identity, uint64_t peer,
                                       std::string *error) {
  GuestThread *thread = threads_->FindByPthread(pthread_identity);
  if (thread == nullptr) {
    if (error != nullptr)
      *error = "nativevm: unknown Guest pthread identity";
    return false;
  }
  thread->SetJavaThreadPeer(peer);
  return true;
}

uint64_t NativeRuntime::FindJavaThreadPeer(uint64_t pthread_identity) const {
  GuestThread *thread = threads_->FindByPthread(pthread_identity);
  return thread == nullptr ? 0 : thread->java_thread_peer();
}

uint64_t NativeRuntime::CurrentGuestJniEnv() const {
  const GuestThread *thread = threads_->Current();
  if (thread == nullptr)
    return guest_jni_env_;
  return thread->jni_attached() ? thread->jni_env() : 0;
}

uint64_t NativeRuntime::AttachCurrentGuestThread() {
  GuestThread *thread = threads_->Current();
  if (thread == nullptr)
    return guest_jni_env_;
  thread->SetJniEnv(guest_jni_env_);
  thread->SetJniAttached(true);
  return guest_jni_env_;
}

int NativeRuntime::DetachCurrentGuestThread() {
  GuestThread *thread = threads_->Current();
  if (thread == nullptr)
    return -2;
  thread->SetJniAttached(false);
  return 0;
}

bool NativeRuntime::CurrentGuestThreadAttached() const {
  const GuestThread *thread = threads_->Current();
  return thread == nullptr || thread->jni_attached();
}

bool NativeRuntime::SetGuestPageSize(uint32_t page_size, std::string *error) {
  if (page_size != 4096 && page_size != 16384 && page_size != 65536) {
    if (error != nullptr) {
      *error = "nativevm: unsupported Guest page size";
    }
    return false;
  }
  syscalls_->SetGuestPageSize(page_size);
  return true;
}

bool NativeRuntime::SendProcessSignal(int signal_number) {
  return signals_ != nullptr && signals_->SendProcessSignal(signal_number);
}

bool NativeRuntime::HandleGuestSyscall(A64Cpu &cpu, std::string *error) {
  GuestSyscallDispatcher::Arguments arguments{};
  for (size_t index = 0; index < arguments.size(); ++index) {
    arguments[index] = cpu.ReadX(static_cast<int>(index));
  }
  GuestSyscallResult result =
      syscalls_->Dispatch(cpu.ReadX(8), arguments, cpu, threads_->Current());
  if (result.terminate_thread) {
    cpu.RequestThreadExit(result.value);
    return true;
  }
  if (result.error != 0) {
    cpu.SetReturnValue(
        static_cast<uint64_t>(-static_cast<int64_t>(result.error)));
    return true;
  }
  cpu.SetReturnValue(result.value);
  return true;
}

bool NativeRuntime::RunThreadKeyDestructors(GuestThread &thread, A64Cpu &cpu,
                                            std::string *error) {
  for (int iteration = 0; iteration < 4; ++iteration) {
    std::vector<std::pair<uint64_t, uint64_t>> pending;
    {
      std::lock_guard<std::mutex> lock(pthread_key_mutex_);
      for (const auto &destructor : pthread_key_destructors_) {
        auto value = thread.tls().pthread_specific.find(destructor.first);
        if (value != thread.tls().pthread_specific.end() &&
            value->second != 0) {
          pending.emplace_back(destructor.second, value->second);
          value->second = 0;
        }
      }
    }
    if (pending.empty())
      return true;
    for (const auto &entry : pending) {
      A64CallResult result = cpu.CallNested(entry.first, {entry.second});
      if (!result.ok) {
        if (error != nullptr)
          *error = result.error;
        return false;
      }
    }
  }
  return true;
}

bool NativeRuntime::HandleExternal(uint64_t token, A64Cpu &cpu,
                                   std::string *error) {
  auto it = external_names_.find(token);
  if (it == external_names_.end()) {
    if (error != nullptr) {
      *error = "nativevm: unknown external thunk 0x" + std::to_string(token);
    }
    return false;
  }
  const std::string &name = it->second;
  GuestThread *current_thread = threads_->Current();
  if (IsGuestStringSymbol(name)) {
    const bool ok = HandleGuestStringSymbol(name, cpu, address_space_,
                                            *threads_, current_thread, error);
    if (!ok && error != nullptr && error->empty()) {
      *error = "nativevm: string external failed: " + name;
    }
    return ok;
  }
  if (IsGuestMathSymbol(name)) {
    const bool ok = HandleGuestMathSymbol(name, cpu, error);
    if (!ok && error != nullptr && error->empty()) {
      *error = "nativevm: math external failed: " + name;
    }
    return ok;
  }
  if (name == "kill" && signals_ != nullptr) {
    const int64_t requested = static_cast<int64_t>(cpu.ReadX(0));
    auto finish_error = [&](int status) {
      if (current_thread != nullptr) {
        address_space_.WriteU32(threads_->ErrnoAddress(current_thread),
                                static_cast<uint32_t>(status));
      }
      cpu.SetReturnValue(UINT64_MAX);
      return true;
    };
    if (requested > 0) {
      pid_t host_target = 0;
      {
        std::lock_guard<std::mutex> lock(process_children_mutex_);
        auto mapped =
            guest_to_host_child_pid_.find(static_cast<uint32_t>(requested));
        if (mapped != guest_to_host_child_pid_.end()) {
          host_target = mapped->second;
        }
      }
      if (host_target != 0) {
        errno = 0;
        if (::kill(host_target, static_cast<int>(cpu.ReadX(1))) == 0) {
          cpu.SetReturnValue(0);
          return true;
        }
        return finish_error(errno == 0 ? ESRCH : errno);
      }
      const uint32_t self_pid = process_virtual_pid_ != 0
                                    ? process_virtual_pid_
                                    : static_cast<uint32_t>(::getpid());
      if (requested != static_cast<int64_t>(self_pid)) {
        return finish_error(ESRCH);
      }
    } else if (requested < 0) {
      const uint32_t requested_group =
          requested == -1
              ? process_virtual_group_id_
              : static_cast<uint32_t>(-static_cast<int64_t>(requested));
      std::vector<pid_t> host_targets;
      if (requested == -1) {
        std::lock_guard<std::mutex> lock(process_children_mutex_);
        host_targets.reserve(host_to_guest_child_pid_.size());
        for (const auto &entry : host_to_guest_child_pid_) {
          host_targets.push_back(entry.first);
        }
      } else {
        std::lock_guard<std::mutex> lock(process_children_mutex_);
        for (const auto &entry : guest_child_process_group_) {
          if (entry.second != requested_group)
            continue;
          auto host = guest_to_host_child_pid_.find(entry.first);
          if (host != guest_to_host_child_pid_.end()) {
            host_targets.push_back(host->second);
          }
        }
      }
      const bool includes_self =
          requested == -1 || process_virtual_group_id_ == requested_group;
      if (host_targets.empty() && !includes_self) {
        return finish_error(ESRCH);
      }
      const int signal_number = static_cast<int>(cpu.ReadX(1));
      if (signal_number < 0 || signal_number >= 64) {
        return finish_error(EINVAL);
      }
      if (signal_number != 0) {
        bool delivered = false;
        for (pid_t host_target : host_targets) {
          if (::kill(host_target, signal_number) == 0)
            delivered = true;
        }
        if (includes_self && signals_->HandleExternal(name, cpu, error)) {
          delivered = true;
        }
        if (!delivered)
          return finish_error(ESRCH);
      }
      cpu.SetReturnValue(0);
      return true;
    }
    return signals_->HandleExternal(name, cpu, error);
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
    return set_result(
        static_cast<uint64_t>(static_cast<int64_t>(status == 0 ? 0 : -status)));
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
  auto dispatch_syscall =
      [&](uint64_t number, const GuestSyscallDispatcher::Arguments &arguments,
          bool libc_abi) {
        GuestSyscallResult result =
            syscalls_->Dispatch(number, arguments, cpu, current_thread);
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
#if defined(__ANDROID__)
          if (number == syscall_numbers::kMmap) {
            __android_log_print(ANDROID_LOG_ERROR, "DexVmNative",
                                "mmap failed errno=%d length=%llu flags=0x%llx",
                                result.error,
                                static_cast<unsigned long long>(arguments[1]),
                                static_cast<unsigned long long>(arguments[3]));
          }
          if (number == syscall_numbers::kOpenAt) {
            __android_log_print(
                ANDROID_LOG_ERROR, "DexVmNative",
                "openat failed errno=%d dirfd=%lld flags=0x%llx", result.error,
                static_cast<long long>(arguments[0]),
                static_cast<unsigned long long>(arguments[2]));
          }
#endif
          return libc_abi ? set_syscall_error(result.error)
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
  auto guest_file = [&](uint64_t handle) -> GuestFileState * {
    std::lock_guard<std::mutex> lock(file_mutex_);
    auto entry = guest_files_.find(handle);
    return entry == guest_files_.end() ? nullptr : entry->second.get();
  };
  auto guest_directory = [&](uint64_t handle) -> GuestDirectoryState * {
    std::lock_guard<std::mutex> lock(file_mutex_);
    auto entry = guest_directories_.find(handle);
    return entry == guest_directories_.end() ? nullptr : entry->second.get();
  };
  auto format_from_registers = [&](uint64_t format_address,
                                   unsigned first_gp_register,
                                   std::string *output) {
    std::string format;
    if (!ReadGuestCString(address_space_, format_address, 1u << 20, &format,
                          error)) {
      return false;
    }
    GuestVarargReader arguments = GuestVarargReader::FromRegisters(
        cpu, address_space_, first_gp_register);
    GuestFormatOutput formatted = FormatGuestString(arguments, format);
    if (!formatted.ok) {
      if (error != nullptr)
        *error = std::move(formatted.error);
      return false;
    }
    *output = std::move(formatted.text);
    return true;
  };
  auto format_from_va_list = [&](uint64_t format_address,
                                 uint64_t va_list_address,
                                 std::string *output) {
    std::string format;
    if (!ReadGuestCString(address_space_, format_address, 1u << 20, &format,
                          error)) {
      return false;
    }
    GuestVarargReader arguments =
        GuestVarargReader::FromVaList(cpu, address_space_, va_list_address);
    GuestFormatOutput formatted = FormatGuestString(arguments, format);
    if (!formatted.ok) {
      if (error != nullptr)
        *error = std::move(formatted.error);
      return false;
    }
    *output = std::move(formatted.text);
    return true;
  };
  auto store_formatted = [&](uint64_t destination, uint64_t capacity,
                             bool bounded, const std::string &text,
                             uint64_t *result) {
    if (bounded && capacity == 0) {
      *result = static_cast<uint64_t>(
          std::min<size_t>(text.size(), static_cast<size_t>(INT_MAX)));
      return true;
    }
    size_t writable = address_space_.WritableBytesFrom(destination);
    if (bounded && capacity - 1 < writable)
      writable = capacity - 1;
    if (writable > text.size())
      writable = text.size();
    if (writable != 0 &&
        !address_space_.Write(destination, text.data(), writable)) {
      if (error != nullptr)
        *error = "nativevm: formatted output fault";
      return false;
    }
    if (!address_space_.WriteU8(destination + writable, 0)) {
      if (error != nullptr)
        *error = "nativevm: formatted NUL terminator fault";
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
  auto read_deadline_for_clock = [&](uint64_t timespec_address, int clock_id) {
    if (clock_id == 0)
      return read_deadline(timespec_address);
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(timespec_address, &seconds) ||
        !address_space_.ReadU64(timespec_address + 8, &nanoseconds)) {
      return std::chrono::system_clock::time_point::max();
    }
    const auto target = std::chrono::steady_clock::time_point(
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
  auto read_thread_attributes = [&](uint64_t address,
                                    GuestThreadAttributes *attributes) {
    if (address == 0)
      return true;
    uint64_t stack_base = 0;
    if (threads_->ThreadAttrGetDetachState(address,
                                           &attributes->detach_state) != 0 ||
        threads_->ThreadAttrGetStack(address, &stack_base,
                                     &attributes->stack_size) != 0 ||
        threads_->ThreadAttrGetGuardSize(address, &attributes->guard_size) !=
            0 ||
        threads_->ThreadAttrGetSchedPolicy(address,
                                           &attributes->sched_policy) != 0 ||
        threads_->ThreadAttrGetSchedPriority(
            address, &attributes->sched_priority) != 0 ||
        threads_->ThreadAttrGetInheritSched(address,
                                            &attributes->inherit_sched) != 0 ||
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

  ExternalCallContext context{
      *this,
      cpu,
      error,
      name,
      current_thread,
      address_space_,
      threads_,
      signals_,
      syscalls_,
      environment_mutex_,
      environment_,
      environment_strings_,
      cxa_finalizers_,
      guest_jni_env_,
      allocation_mutex_,
      allocations_,
      file_mutex_,
      guest_files_,
      guest_directories_,
      path_strings_,
      next_file_handle_,
      pthread_key_mutex_,
      pthread_key_destructors_,
      next_pthread_key_,
      modules_,
      dl_handles_,
      dl_handle_modules_,
      dl_handle_refs_,
      dl_owned_modules_,
      dl_phdr_infos_,
      tlsdesc_entries_,
      next_dl_handle_,
      dl_error_,
      process_package_name_,
      process_data_root_,
      process_virtual_pid_,
      process_virtual_parent_pid_,
      process_virtual_uid_,
      process_virtual_group_id_,
      process_virtual_session_id_,
      child_pid_allocator_,
      child_pid_allocator_ctx_,
      next_fork_pid_,
      process_children_mutex_,
      guest_to_host_child_pid_,
      host_to_guest_child_pid_,
      guest_child_process_group_,
      guest_child_session_id_,
      forked_child_process_,
#if defined(__ANDROID__)
      crc_table_guest_,
#endif
      set_result,
      set_cancelable_result,
      set_negative_result,
      set_syscall_error,
      raise_guest_abort,
      dispatch_syscall,
      read_string,
      guest_file,
      guest_directory,
      format_from_registers,
      format_from_va_list,
      store_formatted,
      read_deadline,
      read_deadline_for_clock,
      read_thread_attributes,
  };
  bool handled = false;
  if (!context.DispatchSystemAndLogging(&handled))
    return false;
  if (handled)
    return true;
  if (!context.DispatchMemoryAndStdio(&handled))
    return false;
  if (handled)
    return true;
  handled = false;
  if (!context.DispatchPthread(&handled))
    return false;
  if (handled)
    return true;
  handled = false;
  if (!context.DispatchPlatformRuntime(&handled))
    return false;
  if (handled)
    return true;
  handled = false;
  if (!context.DispatchTimeRuntime(&handled))
    return false;
  if (handled)
    return true;
  handled = false;
  if (!context.DispatchFileThreadDl(&handled))
    return false;
  if (handled)
    return true;
  handled = false;
  if (!context.DispatchProcessFilesystem(&handled))
    return false;
  if (handled)
    return true;
  if (external_fallback_) {
    return external_fallback_(token, cpu, error);
  }
  if (error != nullptr)
    *error = "nativevm: unsupported external " + name;
  return false;
}

NativeCallResult
NativeRuntime::CallExport(const std::string &name,
                          const std::vector<uint64_t> &arguments) {
  NativeCallResult result;
  GuestSymbol symbol;
  if (!FindExport(name, &symbol)) {
    result.error = "nativevm: export not found: " + name;
    return result;
  }
  return CallAddress(symbol.address, arguments);
}

bool NativeRuntime::OpenVirtualFile(const std::string &path, int flags,
                                    uint64_t *handle) {
  if (handle == nullptr ||
      (flags & (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND)) != 0) {
    return false;
  }
  std::string bytes;
  if (!ProjectVirtualFile(path, &bytes))
    return false;
  auto file = std::make_unique<GuestFileState>();
  file->virtual_file = true;
  file->bytes = std::move(bytes);
  std::lock_guard<std::mutex> lock(file_mutex_);
  *handle = next_file_handle_++;
  guest_files_[*handle] = std::move(file);
  return true;
}

bool NativeRuntime::FindExport(const std::string &name,
                               GuestSymbol *symbol) const {
  auto it = exports_.find(name);
  if (it == exports_.end() || symbol == nullptr)
    return false;
  *symbol = it->second;
  return true;
}

NativeCallResult
NativeRuntime::CallAddress(uint64_t address,
                           const std::vector<uint64_t> &arguments) {
  NativeCallResult result;
  std::lock_guard<std::recursive_mutex> call_lock(native_call_mutex_);
  if (main_thread_ == nullptr) {
    result.error = "nativevm: main guest thread is not initialized";
    return result;
  }
  GuestThreadResult run = threads_->Run(main_thread_, address, arguments);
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

} // namespace dexvm::nativevm
