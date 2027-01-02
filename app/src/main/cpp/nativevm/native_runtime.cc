#include "runtime_lib/diag_log.h"
#include "nativevm/native_runtime.h"
#include "diagnostics/device_exam/device_exam_api.h"
#include "nativevm/direct_guest_auto.h"
#include "nativevm/fork_mutex_reset.h"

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
#include "nativevm/vm_math.h"
#include "nativevm/vm_string.h"
#include "nativevm/library_paths.h"
#include "nativevm/syscall_internal.h"

extern "C" __attribute__((weak)) void NestVmGuestSafepointPollIfNeeded();

namespace nestvm::nativevm {
extern "C" void NestVmSetDirectStubOwner(NativeRuntime* owner);

bool NativeRuntime::CheckPendingBoundaryThunk(void* ctx, A64Cpu& cpu,
                                              std::string* error) {
  auto* self = static_cast<NativeRuntime*>(ctx);
  const bool ok =
      self->signals_ == nullptr || self->signals_->CheckPending(cpu, error);
  if (ok && NestVmGuestSafepointPollIfNeeded != nullptr) {
    // 对齐 ART 的 suspend check：guest 原生 JIT 块边界响应 GC STW 请求，
    // 避免 GC 线程固定等满 5s 兜底超时（表现为整机间歇性卡顿）。
    NestVmGuestSafepointPollIfNeeded();
  }
  return ok;
}

void NativeRuntime::ResetMutexesAfterForkChild() {
  // 递归锁在 fork 子进程里按 pthread_self() 保留当前线程持有状态；
  // 普通锁与子对象锁继续按原逻辑重置。
  native_call_mutex_.ResetAfterForkChild();
  module_mutex_.ResetAfterForkChild();
  if (direct_auto_optimizer_) direct_auto_optimizer_->ResetMutexesAfterForkChild();
  nestvm::diagnostics::ResetDeviceLibraryLoaderMutexAfterForkChild();
  ResetMutexAfterForkChild(environment_mutex_);
  ResetMutexAfterForkChild(allocation_mutex_);
  ResetMutexAfterForkChild(file_mutex_);
  ResetMutexAfterForkChild(pthread_key_mutex_);
  ResetMutexAfterForkChild(process_children_mutex_);
  address_space_.ResetMutexesAfterForkChild();
  if (guest_heap_) guest_heap_->ResetMutexesAfterForkChild();
  if (threads_) threads_->ResetMutexesAfterForkChild();
  if (signals_) signals_->ResetMutexesAfterForkChild();
  if (syscalls_) syscalls_->ResetMutexesAfterForkChild();
}

NativeRuntime::NativeRuntime()
    : guest_heap_(std::make_unique<GuestHeapAllocator>(address_space_)),
      threads_(std::make_unique<GuestThreadManager>(
          address_space_,
          [this](uint64_t token, A64Cpu &cpu, std::string *error) {
            const bool ok = HandleExternal(token, cpu, error);
            if (!ok) {
              std::string nm;
              ExternalNameForToken(token, &nm);
              __android_log_print(
                  ANDROID_LOG_ERROR, "NestVmExtFail",
                  "name=%s token=0x%llx x0=0x%llx x1=0x%llx x2=0x%llx x3=0x%llx err=%s",
                  nm.c_str(), (unsigned long long)token,
                  (unsigned long long)cpu.ReadX(0),
                  (unsigned long long)cpu.ReadX(1),
                  (unsigned long long)cpu.ReadX(2),
                  (unsigned long long)cpu.ReadX(3),
                  error != nullptr ? error->c_str() : "");
            }
            return ok;
          },
          [this](A64Cpu &cpu, std::string *error) {
            return HandleGuestSyscall(cpu, error);
          })) {
  NestVmSetDirectStubOwner(this);
  direct_auto_optimizer_ = std::make_unique<DirectGuestAutoOptimizer>(this);
  if (threads_ != nullptr) {
    threads_->SetDirectHotCallback(&DirectGuestAutoOptimizer::HotPcThunk,
                                   direct_auto_optimizer_.get());
  }
#if defined(__aarch64__)
  SetA64BlockCacheEnabled(true);
#endif
  signals_ = std::make_unique<GuestSignalDispatcher>(address_space_, *threads_);
  signals_->SetProcessIdentity(process_virtual_pid_);
  threads_->SetBoundaryCheck(&NativeRuntime::CheckPendingBoundaryThunk, this);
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
  // 诊断用：guest 地址 → 「模块+偏移」，供 gdump 打印可读回溯。
  threads_->SetModuleDescriber([this](uint64_t address) {
    const uint64_t base = FindModuleBaseAt(address);
    if (base == 0) return std::string();
    std::string path = FindModulePathAt(address);
    const size_t slash = path.find_last_of('/');
    if (slash != std::string::npos) path = path.substr(slash + 1);
    char text[128];
    std::snprintf(text, sizeof(text), "%s+0x%llx", path.c_str(),
                  static_cast<unsigned long long>(address - base));
    return std::string(text);
  });
  {
    // 先把平台 libc 按真实 ELF 段投影进 guest 地址空间，再把外部兼容符号
    // 地址放进 libc 的代码段里：dlsym 得到的函数指针、dladdr 基址、
    // /proc/self/maps 与可读代码页随后全部自洽，而不是裸露在映射外的伪地址。
    uint64_t libc_exec_base = 0;
    ProjectPlatformLibrary("/apex/com.android.runtime/lib64/bionic/libc.so",
                           &libc_exec_base);
    if (libc_exec_base != 0) {
      g_external_thunk_base = libc_exec_base;
    }
    next_external_token_ = g_external_thunk_base + 0x10001;
  }
  const char *symbols[] = {
      "__cxa_finalize",
      "__cxa_atexit",
      "__cxa_pure_virtual",
      "__cxa_guard_acquire",
      "__cxa_guard_release",
      "__cxa_guard_abort",
      "_Znwm",
      "_Znam",
      "_ZnwmRKSt9nothrow_t",
      "_ZnamRKSt9nothrow_t",
      "_ZnwmSt11align_val_t",
      "_ZnamSt11align_val_t",
      "_ZnwmSt11align_val_tRKSt9nothrow_t",
      "_ZnamSt11align_val_tRKSt9nothrow_t",
      "_ZdlPv",
      "_ZdaPv",
      "_ZdlPvm",
      "_ZdaPvm",
      "_ZdlPvSt11align_val_t",
      "_ZdaPvSt11align_val_t",
      "_ZdlPvmSt11align_val_t",
      "_ZdaPvmSt11align_val_t",
      "__gxx_personality_v0",
      "__register_atfork",
      "pthread_atfork",
      "pthread_getcpuclockid",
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
      "__android_log_buf_write",
      "__stack_chk_fail",
      "__libc_current_sigrtmax",
      "__libc_current_sigrtmin",
           "fesetenv",
      "fegetenv",
      "feclearexcept",
      "feraiseexcept",
      "fetestexcept",
      "fopen",
      "funopen",
      "fgets",
      "feof",
      "strtol",
      "ffs",
      "fclose",
      "getpid",
      "fread",
      "__fread_chk",
      "__fgets_chk",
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
      "vsyslog",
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
      "openat64",
      "close",
      "lseek",
      "__clear_cache",
      "pread",
      "pread64",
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
      "fts_open",
      "fts_read",
      "fts_close",
      "fts_set",
      "fts_children",
      "mkfifo",
      "mkfifoat",
      "mknod",
      "mknodat",
      "remove",
      "ferror",
      "clearerr",
      "fseek",
      "ftell",
      "rewind",
      "fscanf",
      "freopen",
      "vfscanf",
      "__isoc99_vfscanf",
      "mmap",
      "mmap64",
      "munmap",
      "mremap",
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
      "OPENSSL_memory_alloc",
      "OPENSSL_memory_free",
      "OPENSSL_memory_get_size",
      "sdallocx",
      "ZSTD_trace_compress_begin",
      "ZSTD_trace_compress_end",
      "ZSTD_trace_decompress_begin",
      "ZSTD_trace_decompress_end",
      "adler32",
      "get_crc_table",
      "inflate",
      "inflateEnd",
      "inflateInit2_",
      "inflateReset",
      "inflateReset2",
      "gzopen",
      "gzclose",
      "gzread",
      "gzgets",
      "gzputs",
      "gzeof",
      "gzrewind",
      "ASensorManager_getInstance",
      "ASensorManager_getInstanceForPackage",
      "ASensorManager_getDefaultSensor",
      "ASensorManager_getSensorList",
      "ASensorManager_createEventQueue",
      "ASensorManager_destroyEventQueue",
      "ASensorEventQueue_enableSensor",
      "ASensorEventQueue_disableSensor",
      "ASensorEventQueue_setEventRate",
      "ASensorEventQueue_getEvents",
      "ASensor_getName",
      "ASensor_getVendor",
      "ASensor_getType",
      "deflateReset",
      "deflateReset2",
      "deflateSetHeader",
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
      "ALooper_forThread",
      "ALooper_wake",
      "AChoreographer_getInstance",
      "AChoreographer_postFrameCallback",
      "ALooper_prepare",
      "ALooper_release",
      "ALooper_removeFd",
      "ALooper_pollOnce",
      "android_fdsan_exchange_owner_tag",
      "getpagesize",
      "freeifaddrs",
      "splice",
      "mincore",
      "munlock",
      "mlock",
      "div",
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
      "setpgrp",
      "setpgid",
      "execvp",
      "mallinfo",
      "setvbuf",
      "wctype",
      "iswctype",
      "wcsftime",
      "wait",
      "sched_getaffinity",
      "sched_getcpu",
      "sched_setaffinity",
      "getcpu",
      "__sched_cpucount",
      "__readlink_chk",
      "sysinfo",
      "time",
      "clock",
      "tzset",
      "localtime",
      "strftime",
      "strptime",
      "strtok",
      "strdup",
      "strerror",
      "strcasestr",
      "setjmp",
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
      "__system_property_set",
      "__system_property_foreach",
      "__system_property_find",
      "__system_property_read",
      "__system_property_read_callback",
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
      "setbuf",
      "setlinebuf",
      "setvbuf",
      "getentropy",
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
  uint64_t token = g_external_thunk_base + 1;
  for (const char *symbol : symbols) {
    external_symbols_[symbol] = token;
    SetExternalName(token, symbol);
    ++token;
  }
  VisitGuestMathSymbols([&](const std::string &symbol) {
    external_symbols_[symbol] = token;
    SetExternalName(token, symbol);
    ++token;
  });
  VisitGuestStringSymbols([&](const std::string &symbol) {
    external_symbols_[symbol] = token;
    SetExternalName(token, symbol);
    ++token;
  });
  const char *compatibility_symbols[] = {
      "_Exit",
      "ASharedMemory_create",
      "ASharedMemory_getSize",
      "ASharedMemory_setProt",
      "__assert2",
      "aligned_alloc",
      "_Unwind_Resume",
      "_Unwind_RaiseException",
      "_Unwind_DeleteException",
      "_Unwind_GetIP",
      "_Unwind_GetLanguageSpecificData",
      "_Unwind_GetRegionStart",
      "_Unwind_SetGR",
      "_Unwind_SetIP",
      "_Unwind_Backtrace",
      "_Unwind_GetCFA",
      "__memcpy_chk",
      "__memmove_chk",
      "alphasort",
      "atof",
      "getrusage",
      "sendmsg",
      "sincosl",
      "creat",
      "dirname",
      "flock",
      "siglongjmp",
      "pause",
      "towlower",
      "towupper",
      "clone",
      "mkstemp",
      "mktemp",
      "fgetpos",
      "fsetpos",
      "sem_init",
      "sem_destroy",
      "sem_wait",
      "sem_trywait",
      "sem_timedwait",
      "sem_post",
      "sem_getvalue",
      "gethostbyname",
      "gethostbyname_r",
      "gethostname",
      "asctime_r",
      "getpwuid_r",
      "inet_addr",
      "inet_ntoa",
      "if_indextoname",
      "if_nametoindex",
      "iswalnum",
      "iswalpha",
      "iswblank",
      "iswcntrl",
      "iswdigit",
      "iswgraph",
      "iswlower",
      "iswprint",
      "iswpunct",
      "iswspace",
      "iswupper",
      "iswxdigit",
      "tolower_l",
      "toupper_l",
      "fnmatch",
      "scandir",
      "execl",
      "execlp",
      "readdir_r",
      "__cmsg_nxthdr",
      "getchar",
      "sched_get_priority_max",
      "sched_get_priority_min",
      "fstat64",
      "ftruncate64",
      "lseek64",
      "pwrite64",
      "regcomp",
      "regexec",
      "regfree",
      "compress",
      "compress2",
      "compressBound",
      "uncompress",
      "deflateBound",
      "inflateInit_",
      "inflateInit2_",
      "inflate",
      "inflateEnd",
      "inflateReset2",
      "gzopen",
      "gzclose",
      "gzread",
      "gzgets",
      "gzputs",
      "gzeof",
      "gzrewind",
      "ASensorManager_getInstance",
      "ASensorManager_getInstanceForPackage",
      "ASensorManager_getDefaultSensor",
      "ASensorManager_getSensorList",
      "ASensorManager_createEventQueue",
      "ASensorManager_destroyEventQueue",
      "ASensorEventQueue_enableSensor",
      "ASensorEventQueue_disableSensor",
      "ASensorEventQueue_setEventRate",
      "ASensorEventQueue_getEvents",
      "ASensor_getName",
      "ASensor_getVendor",
      "ASensor_getType",
      "inflateSetDictionary",
      "deflateSetDictionary",
      "deflateReset2",
      "deflateInit_",
      "deflateInit2_",
      "deflate",
      "deflateEnd",
      "zlibCompileFlags",
      "slCreateEngine",
      "gmtime",
      "sigsetjmp",
      "stat64",
      "strxfrm",
      "strcoll",
      "rmdir",
      "wcscoll",
      "wcsxfrm",
      "lldiv",
      "ldiv",
      "__memset_chk",
      "__readlinkat_chk",
      "__strcat_chk",
      "__strcpy_chk",
      "__strncat_chk",
      "__strncpy_chk",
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
      "eventfd_read",
      "eventfd_write",
      "pselect",
      "timer_create",
      "timer_settime",
      "timer_delete",
      "timerfd_create",
      "timerfd_settime",
      "timerfd_gettime",
      "signalfd",
      "signalfd4",
      "execv",
      "execve",
      "exp",
      "fork",
      "fputs",
      "lrand48",
      "srand48",
      "__google_potentially_blocking_region_begin",
      "__google_potentially_blocking_region_end",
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
      "getifaddrs",
      "getaddrinfo",
      "gai_strerror",
      "getnameinfo",
      "basename",
      "getc",
      "getpeername",
      "getprotobyname",
      "getprotobynumber",
      "getrlimit",
      "setrlimit",
      "getpriority",
      "nice",
      "getsockname",
      "getsockopt",
      "gettid",
      "getxattr",
      "gmtime_r",
      "inet_aton",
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
      "dirfd",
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
      "rewinddir",
      "readdir64",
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
      "__gnu_strerror_r",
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
      "fallocate64",
      "posix_fallocate",
      "posix_fadvise",
      "readahead",
      "close_range",
      "getwc",
      "isatty",
      "tcgetattr",
      "tcsetattr",
      "times",
      "tmpnam",
      "tmpfile",
      "difftime",
      "system",
      "putwc",
      "vfork",
      "getservbyname",
      "__fwrite_chk",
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
      "renameat",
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
      "__umask_chk",
      "ungetwc",
      "utime",
      "utimensat",
      "utimes",
      "wcscoll_l",
      "wcsxfrm_l",
      "wctob",
  };
  for (const char *symbol : compatibility_symbols) {
    external_symbols_[symbol] = token;
    SetExternalName(token, symbol);
    ++token;
  }
  // 平台图形/资产/Windowing ABI 符号：guest 原生库（如 libpag）链接期需要
  // 这些名字存在。图形调用在无 GPU 桥接时返回 0，由调用方走降级路径；
  // 不能让动态链接阶段因缺符号直接判定整库加载失败。
  const char *platform_graphics_symbols[] = {
      "AAssetManager_fromJava",
      "AAssetManager_open",
      "AAsset_openFileDescriptor",
      "AAssetManager_openDir",
      "AAssetDir_close",
      "AAssetDir_getNextFileName",
      "AAsset_seek64",
      "AAsset_getRemainingLength",
      "AAsset_getRemainingLength64",
      "AAsset_close",
      "AAsset_getBuffer",
      "AAsset_getLength",
      "AAsset_getLength64",
      "AAsset_seek",
      "AAsset_read",
      "ANativeWindow_acquire",
      "ANativeWindow_fromSurface",
      "ANativeWindow_getFormat",
      "ANativeWindow_getUsage",
      "ANativeWindow_getHeight",
      "ANativeWindow_getWidth",
      "ANativeWindow_lock",
      "ANativeWindow_release",
      "ANativeWindow_setBuffersGeometry",
      "ANativeWindow_setUsage",
      "ANativeWindow_unlockAndPost",
      "eglBindAPI",
      "eglChooseConfig",
      "eglCreateContext",
      "eglCreatePbufferSurface",
      "eglCreateWindowSurface",
      "eglDestroyContext",
      "eglDestroySurface",
      "eglTerminate",
      "eglGetCurrentContext",
      "eglGetCurrentDisplay",
      "eglGetCurrentSurface",
      "eglGetDisplay",
      "eglGetConfigAttrib",
      "eglGetConfigs",
      "eglGetError",
      "eglGetProcAddress",
      "eglInitialize",
      "eglMakeCurrent",
      "eglQueryString",
      "eglQuerySurface",
      "eglSwapBuffers",
      "eglSurfaceAttrib",
      "glActiveTexture",
      "glAttachShader",
      "glBindAttribLocation",
      "glBindBuffer",
      "glBindFramebuffer",
      "glBindRenderbuffer",
      "glBindTexture",
      "glBlendColor",
      "glBlendEquation",
      "glBlendFunc",
      "glBufferData",
      "glBufferSubData",
      "glCheckFramebufferStatus",
      "glClear",
      "glClearColor",
      "glClearStencil",
      "glColorMask",
      "glCompileShader",
      "glCompressedTexImage2D",
      "glCompressedTexSubImage2D",
      "glCopyTexSubImage2D",
      "glCreateProgram",
      "glCreateShader",
      "glCullFace",
      "glDeleteBuffers",
      "glDeleteFramebuffers",
      "glDeleteProgram",
      "glDeleteRenderbuffers",
      "glDeleteShader",
      "glDeleteTextures",
      "glDepthMask",
      "glDisable",
      "glDisableVertexAttribArray",
      "glDrawArrays",
      "glDrawElements",
      "glEnable",
      "glEnableVertexAttribArray",
      "glFinish",
      "glFlush",
      "glFramebufferRenderbuffer",
      "glFramebufferTexture2D",
      "glFrontFace",
      "glGenBuffers",
      "glGenFramebuffers",
      "glGenRenderbuffers",
      "glGenTextures",
      "glGenerateMipmap",
      "glGetBufferParameteriv",
      "glGetError",
      "glGetFloatv",
      "glGetFramebufferAttachmentParameteriv",
      "glGetIntegerv",
      "glGetProgramInfoLog",
      "glGetProgramiv",
      "glGetRenderbufferParameteriv",
      "glGetShaderInfoLog",
      "glGetShaderPrecisionFormat",
      "glGetShaderiv",
      "glGetString",
      "glGetUniformLocation",
      "glDetachShader",
      "glIsTexture",
      "glLineWidth",
      "glLinkProgram",
      "glPixelStorei",
      "glPolygonOffset",
      "glReadPixels",
      "glRenderbufferStorage",
      "glScissor",
      "glShaderSource",
      "glStencilFunc",
      "glStencilFuncSeparate",
      "glStencilMask",
      "glStencilMaskSeparate",
      "glStencilOp",
      "glStencilOpSeparate",
      "glTexImage2D",
      "glTexParameterf",
      "glTexParameterfv",
      "glTexParameteri",
      "glTexParameteriv",
      "glTexSubImage2D",
      "glUniform1f",
      "glUniform1fv",
      "glUniform1i",
      "glUniform1iv",
      "glUniform2f",
      "glUniform2fv",
      "glUniform2i",
      "glUniform2iv",
      "glUniform3f",
      "glUniform3fv",
      "glUniform3i",
      "glUniform3iv",
      "glUniform4f",
      "glUniform4fv",
      "glUniform4i",
      "glUniform4iv",
      "glUniformMatrix2fv",
      "glUniformMatrix3fv",
      "glUniformMatrix4fv",
      "glUseProgram",
      "glVertexAttrib1f",
      "glVertexAttrib2fv",
      "glVertexAttrib3fv",
      "glVertexAttrib4fv",
      "glVertexAttribPointer",
      "glBindBufferBase",
      "glBlendEquationSeparate",
      "glBlendFuncSeparate",
      "glClearDepthf",
      "glDepthFunc",
      "glGetAttribLocation",
      "glGetBooleanv",
      "glGetUniformBlockIndex",
      "glGetVertexAttribPointerv",
      "glGetVertexAttribiv",
      "glIsEnabled",
      "glUniformBlockBinding",
      "glViewport",
      "longjmp",
      "srand",
  };
  for (const char *symbol : platform_graphics_symbols) {
    external_symbols_[symbol] = token;
    SetExternalName(token, symbol);
    ++token;
  }
  // Android NDK libmediandk（AMediaFormat / AMediaCodec）ABI 符号：libpag 等
  // 媒体原生库链接期依赖这些平台符号，宿主端通过 libmediandk 桥接实现语义。
  const char *platform_media_symbols[] = {
      "AMediaFormat_new",
      "AMediaFormat_delete",
      "AMediaFormat_setString",
      "AMediaFormat_setInt32",
      "AMediaFormat_setInt64",
      "AMediaFormat_setFloat",
      "AMediaFormat_setBuffer",
      "AMediaCodec_createDecoderByType",
      "AMediaCodec_createEncoderByType",
      "AMediaCodec_configure",
      "AMediaCodec_start",
      "AMediaCodec_stop",
      "AMediaCodec_flush",
      "AMediaCodec_delete",
      "AMediaCodec_getInputBuffer",
      "AMediaCodec_queueInputBuffer",
      "AMediaCodec_dequeueInputBuffer",
      "AMediaCodec_dequeueOutputBuffer",
      "AMediaCodec_releaseOutputBuffer",
      "AMediaCodec_getOutputBuffer",
      "AMediaCodec_getOutputFormat",
      "AMediaFormat_getInt32",
      "AMediaFormat_getString",
      "AMediaExtractor_new",
      "AMediaExtractor_delete",
      "AMediaExtractor_setDataSourceFd",
      "AMediaExtractor_getTrackCount",
      "AMediaExtractor_getTrackFormat",
      "AMediaExtractor_selectTrack",
      "AMediaExtractor_readSampleData",
      "AMediaExtractor_getSampleTime",
      "AMediaExtractor_advance",
  };
  const char *platform_vulkan_symbols[] = {
      "vkCreateInstance",
      "vkEnumerateInstanceExtensionProperties",
      "vkEnumeratePhysicalDevices",
      "vkGetPhysicalDeviceProperties",
      "vkGetPhysicalDeviceFeatures",
      "vkGetPhysicalDeviceQueueFamilyProperties",
      "vkCreateDevice",
      "vkDestroyInstance",
      "vkEnumerateDeviceExtensionProperties",
      "vkGetDeviceQueue",
      "vkQueueSubmit",
      "vkQueueWaitIdle",
      "vkDeviceWaitIdle",
      "vkDestroyDevice",
      "vkGetInstanceProcAddr",
      "vkGetDeviceProcAddr",
  };
  for (const char *symbol : platform_vulkan_symbols) {
    external_symbols_[symbol] = token;
    SetExternalName(token, symbol);
    ++token;
  }
  for (const char *symbol : platform_media_symbols) {
    external_symbols_[symbol] = token;
    SetExternalName(token, symbol);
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
  // 不清理 guest_to_host_child_pid_：运行期进程身份可能被刷新，已 fork 的
  // 子进程仍需保留跟踪，否则会话收尾时无法回收它们而留下僵尸进程。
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
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "native_runtime_dtor_enter host_tid=%d", (int)::gettid());
  // 会话退出时回收 guest fork 出来的宿主子进程：它们继承整套 guest 堆，
  // 不清理会随每次会话重开持续残留。先杀子进程也会关闭其持有的管道写端，
  // 让仍阻塞在管道读上的 guest 线程收到 EOF 退出。
  {
    std::vector<pid_t> children;
    {
      std::lock_guard<std::mutex> lock(process_children_mutex_);
      children.reserve(guest_to_host_child_pid_.size());
      for (const auto &entry : guest_to_host_child_pid_) {
        if (entry.second > 0) children.push_back(entry.second);
      }
      guest_to_host_child_pid_.clear();
      host_to_guest_child_pid_.clear();
      guest_child_process_group_.clear();
      guest_child_session_id_.clear();
    }
    for (pid_t pid : children) {
      int status = 0;
      if (::waitpid(pid, &status, WNOHANG) == pid) continue;
      ::kill(pid, SIGKILL);
    }
    for (pid_t pid : children) {
      for (int attempt = 0; attempt < 50; ++attempt) {
        int status = 0;
        const pid_t result = ::waitpid(pid, &status, WNOHANG);
        if (result == pid || (result < 0 && errno == ECHILD)) break;
        ::usleep(2000);
      }
    }
    if (!children.empty()) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                          "native_runtime_fork_children_cleaned count=%zu",
                          children.size());
    }
  }
  // Workers capture signal/syscall seams owned by this runtime. Join them while
  // every dependency is still alive; reverse member destruction would otherwise
  // tear down those seams before the worker carriers stop.
  // Keep the GuestThreadManager pointer valid while active guest threads are
  // being cancelled; clearing the unique_ptr first makes concurrent
  // ExternalCallContext::threads_ users dereference a null reference during
  // shutdown.
  if (threads_ != nullptr) {
    threads_->SetDirectHotCallback(nullptr, nullptr);
    threads_->StopAll();
  }
  threads_.reset();
  direct_auto_optimizer_.reset();
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "native_runtime_dtor_exit host_tid=%d", (int)::gettid());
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
  return guest_heap_->Allocate(size, alignment, error);
}

void NativeRuntime::ReleaseGuestAllocation(uint64_t address) {
  guest_heap_->Free(address);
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
  return address_space_.CStringLength(static_cast<uintptr_t>(address),
                                      1u << 20);
}

bool NativeRuntime::PrepareJniShell(std::string *error) {
  if (guest_java_vm_ != 0)
    return true;
  if (!EnsureMainThread(error))
    return false;
  if (!InitializeGuestStdio(error))
    return false;
  if (!InitializeGuestTimeGlobals(error))
    return false;
  if (!InitializeGuestMediaFormatGlobals(error))
    return false;
  const uint64_t java_vm_table = AllocateGuest(64, 8, error);
  const uint64_t java_vm = AllocateGuest(8, 8, error);
  const uint64_t jni_env = main_thread_->jni_env();
  if (java_vm_table == 0 || java_vm == 0 || jni_env == 0)
    return false;
  constexpr uint64_t kGetEnvOffset = 0x30;
  const uint64_t get_env_token = g_external_thunk_base + 0x10000;
  SetExternalName(get_env_token, "jni:GetEnv");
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

bool NativeRuntime::InitializeGuestTimeGlobals(std::string *error) {
  if (guest_time_globals_ != 0) return true;
  const uint64_t slots = AllocateGuest(24, 8, error);
  if (slots == 0) return false;
  time_t now = ::time(nullptr);
  struct tm local_tm {};
  ::localtime_r(&now, &local_tm);
  const char *standard_name = local_tm.tm_zone != nullptr && local_tm.tm_zone[0] != '\0'
                                  ? local_tm.tm_zone
                                  : "UTC";
  const char *daylight_name = local_tm.tm_isdst > 0 ? standard_name : "UTC";
  const uint64_t standard_address = AllocateGuestString(standard_name, error);
  const uint64_t daylight_address = AllocateGuestString(daylight_name, error);
  if (standard_address == 0 || daylight_address == 0) {
    if (standard_address != 0) ReleaseGuestAllocation(standard_address);
    if (daylight_address != 0) ReleaseGuestAllocation(daylight_address);
    ReleaseGuestAllocation(slots);
    return false;
  }
  const int64_t west_seconds =
      local_tm.tm_gmtoff != 0 ? -static_cast<int64_t>(local_tm.tm_gmtoff) : 0;
  if (!address_space_.WriteU64(slots, static_cast<uint64_t>(west_seconds)) ||
      !address_space_.WriteU64(slots + 8, standard_address) ||
      !address_space_.WriteU64(slots + 16, daylight_address)) {
    ReleaseGuestAllocation(standard_address);
    ReleaseGuestAllocation(daylight_address);
    ReleaseGuestAllocation(slots);
    if (error != nullptr) *error = "nativevm: cannot initialize guest time globals";
    return false;
  }
  external_symbols_["timezone"] = slots;
  external_symbols_["tzname"] = slots + 8;
  guest_time_globals_ = slots;
  return true;
}

bool NativeRuntime::InitializeGuestMediaFormatGlobals(std::string *error) {
  if (guest_mediaformat_globals_ != 0) return true;
  struct MediaFormatKey {
    const char *symbol;
    const char *value;
  };
  static const MediaFormatKey kKeys[] = {
      {"AMEDIAFORMAT_KEY_MIME", "mime"},
      {"AMEDIAFORMAT_KEY_WIDTH", "width"},
      {"AMEDIAFORMAT_KEY_HEIGHT", "height"},
      {"AMEDIAFORMAT_KEY_FRAME_RATE", "frame-rate"},
      {"AMEDIAFORMAT_KEY_MAX_INPUT_SIZE", "max-input-size"},
      {"AMEDIAFORMAT_KEY_SAMPLE_RATE", "sample-rate"},
      {"AMEDIAFORMAT_KEY_COLOR_FORMAT", "color-format"},
      {"AMEDIAFORMAT_KEY_BIT_RATE", "bitrate"},
      {"AMEDIAFORMAT_KEY_CHANNEL_COUNT", "channel-count"},
      {"AMEDIAFORMAT_KEY_CHANNEL_MASK", "channel-mask"},
      {"AMEDIAFORMAT_KEY_I_FRAME_INTERVAL", "i-frame-interval"},
      {"AMEDIAFORMAT_KEY_DURATION", "duration"},
      {"AMEDIAFORMAT_KEY_FLAC_COMPRESSION_LEVEL", "flac-compression-level"},
      {"AMEDIAFORMAT_KEY_AAC_PROFILE", "aac-profile"},
      {"AMEDIAFORMAT_KEY_LANGUAGE", "language"},
      {"AMEDIAFORMAT_KEY_MAX_WIDTH", "max-width"},
      {"AMEDIAFORMAT_KEY_MAX_HEIGHT", "max-height"},
      {"AMEDIAFORMAT_KEY_REPEAT_PREVIOUS_FRAME_AFTER",
       "repeat-previous-frame-after"},
      {"AMEDIAFORMAT_KEY_PUSH_BLANK_BUFFERS_ON_STOP",
       "push-blank-buffers-on-stop"},
      {"AMEDIAFORMAT_KEY_IS_ADTS", "is-adts"},
      {"AMEDIAFORMAT_KEY_IS_AUTOSELECT", "is-autoselect"},
      {"AMEDIAFORMAT_KEY_IS_DEFAULT", "is-default"},
      {"AMEDIAFORMAT_KEY_IS_FORCED_SUBTITLE", "is-forced-subtitle"},
      {"AMEDIAFORMAT_KEY_SEI_CAPTURE_ENABLED", "sei-capture-enabled"},
      {"AMEDIAFORMAT_KEY_COLOR_RANGE", "color-range"},
      {"AMEDIAFORMAT_KEY_COLOR_STANDARD", "color-standard"},
      {"AMEDIAFORMAT_KEY_COLOR_TRANSFER", "color-transfer"},
      {"AMEDIAFORMAT_KEY_HDR_STATIC_INFO", "hdr-static-info"},
      {"AMEDIAFORMAT_KEY_STRIDE", "stride"},
      {"AMEDIAFORMAT_KEY_SLICE_HEIGHT", "slice-height"},
      {"AMEDIAFORMAT_KEY_CSD", "csd"},
      {"AMEDIAFORMAT_KEY_CSD_0", "csd-0"},
      {"AMEDIAFORMAT_KEY_CSD_1", "csd-1"},
      {"AMEDIAFORMAT_KEY_CSD_2", "csd-2"},
      {"AMEDIAFORMAT_KEY_CROP_LEFT", "crop-left"},
      {"AMEDIAFORMAT_KEY_CROP_RIGHT", "crop-right"},
      {"AMEDIAFORMAT_KEY_CROP_TOP", "crop-top"},
      {"AMEDIAFORMAT_KEY_CROP_BOTTOM", "crop-bottom"},
  };
  const size_t count = sizeof(kKeys) / sizeof(kKeys[0]);
  const uint64_t slots = AllocateGuest(count * sizeof(uint64_t), 8, error);
  if (slots == 0) return false;
  for (size_t index = 0; index < count; ++index) {
    const uint64_t text = AllocateGuestString(kKeys[index].value, error);
    if (text == 0 ||
        !address_space_.WriteU64(slots + index * sizeof(uint64_t), text)) {
      if (text != 0) ReleaseGuestAllocation(text);
      ReleaseGuestAllocation(slots);
      if (error != nullptr)
        *error = "nativevm: cannot initialize guest media format globals";
      return false;
    }
    external_symbols_[kKeys[index].symbol] = slots + index * sizeof(uint64_t);
  }
  guest_mediaformat_globals_ = slots;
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
  NativeCallResult result_call = CallExport("JNI_OnLoad", {guest_java_vm_, 0});
#if defined(__ANDROID__)
#endif
  return result_call;
}

NativeCallResult NativeRuntime::CallJniOnLoadForModule(
    uint32_t module_generation) {
  NativeCallResult result;
  if (guest_java_vm_ == 0) {
    result.error = "nativevm: guest JavaVM shell not prepared";
    return result;
  }
  GuestSymbol symbol;
  if (!FindExportInModule("JNI_OnLoad", module_generation, &symbol)) {
    // AOSP: only the library being loaded may provide JNI_OnLoad. Symbols
    // exported by earlier libraries must not leak into this load.
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniOnLoad",
                        "gen=%u missing JNI_OnLoad", module_generation);
    result.ok = true;
    result.value = 0;
    return result;
  }
  // AOSP: JNI_OnLoad runs on the thread that called System.loadLibrary, not a
  // shared main guest thread under a global loader lock. CallInternal uses the
  // current guest thread's CPU (falling back to CallAddress only when no guest
  // thread is attached), so independent libraries can load concurrently.
  NativeCallResult call = CallInternal(symbol.address, {guest_java_vm_, 0});
  __android_log_print(ANDROID_LOG_INFO, "NestVmJniOnLoad",
                      "gen=%u addr=0x%llx ok=%d value=0x%x steps=%llu term=%d err=%s",
                      module_generation, (unsigned long long)symbol.address,
                      call.ok ? 1 : 0, (unsigned)call.value,
                      (unsigned long long)call.steps, (int)call.termination,
                      call.error.c_str());
  return call;
}

uint64_t NativeRuntime::RegisterExternalThunk(const std::string &logical_name) {
  const uint64_t token = next_external_token_++;
  SetExternalName(token, logical_name);
  return token;
}

bool NativeRuntime::FindExternalSymbol(const std::string &name,
                                       uint64_t *token) const {
  if (token == nullptr) return false;
  auto entry = external_symbols_.find(name);
  if (entry != external_symbols_.end()) {
    *token = entry->second;
    return true;
  }
  for (const auto &candidate : external_names_) {
    if (candidate.second.name == name) {
      *token = candidate.first;
      return true;
    }
  }
  return false;
}

bool NativeRuntime::RegisterExternalSymbolIfMissing(const std::string &name,
                                                    uint64_t *token) {
  if (token == nullptr) return false;
  auto entry = external_symbols_.find(name);
  if (entry != external_symbols_.end()) {
    *token = entry->second;
    return true;
  }
  const uint64_t new_token = next_external_token_++;
  SetExternalName(new_token, name);
  external_symbols_.emplace(name, new_token);
  *token = new_token;
  return true;
}

bool NativeRuntime::ExternalNameForToken(uint64_t token,
                                         std::string *name) const {
  auto found = external_names_.find(token);
  if (found == external_names_.end() || name == nullptr)
    return false;
  *name = found->second.name;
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
  if (!thread->jni_attached()) return 0;
  // Guest 线程的 jni_env 槽位只是占位（未写入函数表指针），统一返回已发布
  // 函数表的主线程 JNIEnv 槽位，与 Java->native 调用的 env 参数保持一致。
  return guest_jni_env_ != 0 ? guest_jni_env_ : thread->jni_env();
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

void NativeRuntime::SetExternalName(uint64_t token, const std::string& name) {
  ExternalNameEntry& entry = external_names_[token];
  entry.name = name;
  entry.stack_chk = name.find("stack_chk") != std::string::npos;
  if (name == "free") {
    entry.fast_op = 1;
  } else if (name == "malloc") {
    entry.fast_op = 2;
  } else if (name == "malloc_usable_size") {
    entry.fast_op = 3;
  } else if (name == "calloc") {
    entry.fast_op = 4;
  } else if (name == "realloc") {
    entry.fast_op = 5;
  } else {
    entry.fast_op = 0;
  }
  // 高频 C/C++ 运行时与线程运行时符号：按名字一次性分类，之后每跳直接执行。
  if (name == "_Znwm" || name == "_Znam") {
    entry.fast_dispatch = 1;
  } else if (name == "_ZdlPv" || name == "_ZdaPv") {
    entry.fast_dispatch = 2;
  } else if (name == "pthread_mutex_lock") {
    entry.fast_dispatch = 3;
  } else if (name == "pthread_mutex_unlock") {
    entry.fast_dispatch = 4;
  } else if (name == "pthread_getspecific") {
    entry.fast_dispatch = 5;
  } else if (name == "pthread_self") {
    entry.fast_dispatch = 6;
  } else if (name == "pthread_setspecific") {
    entry.fast_dispatch = 7;
  } else {
    entry.fast_dispatch = 0;
  }
  const uint64_t offset = token - g_external_thunk_base;
  if (offset < kExternalFastLow) {
    external_fast_low_[offset] = &entry;
  } else if (offset >= 0x10000 && offset - 0x10000 < kExternalFastHigh) {
    external_fast_high_[offset - 0x10000] = &entry;
  }
}

namespace {
// 只保存符号名指针，不复制 std::string：外部调用热路径每次调用都要记录，
// 复制字符串会造成大量分配/拷贝；符号名由 external_names_ 节点稳定持有。
thread_local const std::string* g_native_external_trace[128];
thread_local size_t g_native_external_trace_next = 0;
thread_local size_t g_native_external_trace_count = 0;
bool NativeExternalTraceEnabled() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.exttrace", value) > 0 &&
        value[0] == '1') {
      return true;
    }
    char verbose[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.verbose", verbose) > 0 &&
           verbose[0] == '1';
  }();
  return enabled;
#else
  return false;
#endif
}
}  // namespace
void NativeExternalTraceRecord(const std::string& name) {
  // 外部调用热路径：未开启 exttrace/verbose 时直接返回，不触碰任何 TLS。
  if (!NativeExternalTraceEnabled()) return;
  g_native_external_trace[g_native_external_trace_next] = &name;
  g_native_external_trace_next =
      (g_native_external_trace_next + 1) % 128;
  if (g_native_external_trace_count < 128) ++g_native_external_trace_count;
}
std::string NativeExternalTraceDump() {
  std::string out;
  const size_t count = g_native_external_trace_count;
  const size_t start = count < 128 ? 0 : g_native_external_trace_next;
  for (size_t i = 0; i < count; ++i) {
    const std::string* n =
        g_native_external_trace[(start + i) % 128];
    if (n == nullptr) continue;
    if (!out.empty()) out += ",";
    out += *n;
  }
  return out;
}

bool NativeRuntime::HandleExternal(uint64_t token, A64Cpu &cpu,
                                   std::string *error) {
  enum Route : uint8_t {
    kRouteSystem = 1,
    kRouteMemory = 2,
    kRoutePthread = 3,
    kRoutePlatform = 4,
    kRouteTime = 5,
    kRouteFileThreadDl = 6,
    kRouteProcessFs = 7,
    kRouteString = 8,
    kRouteMath = 9,
    kRouteSignal = 10,
    kRouteKill = 11,
    kRouteFallback = 12,
  };
  ExternalNameEntry* entry = nullptr;
  const uint64_t token_offset = token - g_external_thunk_base;
  if (token_offset < kExternalFastLow) {
    entry = external_fast_low_[token_offset];
  } else if (token_offset >= 0x10000 &&
             token_offset - 0x10000 < kExternalFastHigh) {
    entry = external_fast_high_[token_offset - 0x10000];
  }
  if (entry == nullptr) {
    auto it = external_names_.find(token);
    if (it == external_names_.end()) {
      if (error != nullptr) {
        *error = "nativevm: unknown external thunk 0x" + std::to_string(token);
      }
      return false;
    }
    entry = &it->second;
  }
  const std::string& name = entry->name;
  // 高频运行时符号直通：不构造 ExternalCallContext、不做逐符号比较，
  // 直接执行语义等价的运行时/线程操作。启用追踪或堆调试时保持原路径。
  if (entry->fast_dispatch != 0 && !NativeExternalTraceEnabled() &&
      !guest_heap_->DebugTrackingEnabled()) {
    switch (entry->fast_dispatch) {
      case 1: {  // operator new / new[]
        const uint64_t address = guest_heap_->Allocate(
            static_cast<size_t>(cpu.ReadX(0)), 16, error);
        cpu.SetReturnValue(address);
        return true;
      }
      case 2: {  // operator delete / delete[]
        guest_heap_->Free(cpu.ReadX(0));
        cpu.SetReturnValue(0);
        return true;
      }
      case 3: {  // pthread_mutex_lock
        GuestThread *thread = threads_->Current();
        const int status =
            threads_->MutexLock(static_cast<uint64_t>(cpu.ReadX(0)), thread);
        if (status == ECANCELED && thread != nullptr &&
            thread->should_cancel_at_point()) {
          cpu.RequestCancellation();
          return true;
        }
        cpu.SetReturnValue(static_cast<uint64_t>(status));
        return true;
      }
      case 4: {  // pthread_mutex_unlock
        GuestThread *thread = threads_->Current();
        cpu.SetReturnValue(static_cast<uint64_t>(
            threads_->MutexUnlock(static_cast<uint64_t>(cpu.ReadX(0)), thread)));
        return true;
      }
      case 5: {  // pthread_getspecific
        GuestThread *thread = threads_->Current();
        cpu.SetReturnValue(threads_->GetSpecific(
            thread, static_cast<uint32_t>(cpu.ReadX(0))));
        return true;
      }
      case 6: {  // pthread_self
        GuestThread *thread = threads_->Current();
        cpu.SetReturnValue(thread == nullptr ? 0 : thread->pthread_identity());
        return true;
      }
      case 7: {  // pthread_setspecific
        GuestThread *thread = threads_->Current();
        threads_->SetSpecific(thread, static_cast<uint32_t>(cpu.ReadX(0)),
                              cpu.ReadX(1));
        cpu.SetReturnValue(0);
        return true;
      }
      default:
        break;
    }
  }
  if (entry->stack_chk) {
    __android_log_print(ANDROID_LOG_ERROR, "NestVmChkTrace",
                        "external name=%s token=0x%llx", name.c_str(),
                        (unsigned long long)token);
  }
  NativeExternalTraceRecord(name);
  // 高频 guest 原生代码（libzstd 解压等）的 malloc/free 直执行 compat 调用
  // 每秒可达数百万次。常规分派要先构造 60+ 引用的 ExternalCallContext 并在
  // DispatchMemoryAndStdio 里线性比较几十个符号名；这里在解析到 entry 后
  // 直接按预计算的 fast_op 操作 guest_heap_（仅在未开 heap 调试时走快速路径，
  // 保证调试追踪语义完全一致）。
  if (entry->fast_op != 0 && !guest_heap_->DebugTrackingEnabled()) {
    switch (entry->fast_op) {
      case 1: {  // free
        guest_heap_->Free(cpu.ReadX(0));
        cpu.SetReturnValue(0);
        return true;
      }
      case 2: {  // malloc
        const uint64_t address = guest_heap_->Allocate(
            static_cast<size_t>(cpu.ReadX(0)), 16, error);
        cpu.SetReturnValue(address);
        return true;
      }
      case 3: {  // malloc_usable_size
        cpu.SetReturnValue(
            static_cast<uint64_t>(guest_heap_->UsableSize(cpu.ReadX(0))));
        return true;
      }
      case 4: {  // calloc
        const uint64_t count = cpu.ReadX(0);
        const uint64_t size = cpu.ReadX(1);
        if (count != 0 &&
            size > std::numeric_limits<uint64_t>::max() / count) {
          if (error != nullptr) *error = "nativevm: calloc overflow";
          return false;
        }
        const uint64_t result = guest_heap_->Calloc(
            static_cast<size_t>(count), static_cast<size_t>(size), error);
        cpu.SetReturnValue(result);
        return true;
      }
      case 5: {  // realloc
        const uint64_t result = guest_heap_->Realloc(
            cpu.ReadX(0), static_cast<size_t>(cpu.ReadX(1)), error);
        cpu.SetReturnValue(result);
        return true;
      }
      default:
        break;
    }
  }
  GuestThread *current_thread = threads_->Current();
  // 每个 thunk 的符号类型固定：首次调用路由并记住，后续直接走对应分派，
  // 避免逐次线性扫描全部 string/math 符号和七个分派函数。
  uint8_t route = entry->route.load(std::memory_order_relaxed);
  auto remember_route = [&](uint8_t value) {
    entry->route.store(value, std::memory_order_relaxed);
  };
  // 高频纯内存/字符串函数直通快路径：不构造 std::string、不做字符串名比较，
  // 单次 span 校验后直接操作 guest 内存（多区间/异常输入走原慢路径兜底）。
  enum { kRouteStrchr = 13, kRouteMemcpy = 14, kRouteMemset = 15, kRouteStrlen = 16 };
  if (route == kRouteStrchr || (route == 0 && name == "strchr")) {
    if (route == 0) remember_route(kRouteStrchr);
    const uint64_t address = cpu.ReadX(0);
    const uint8_t needle = static_cast<uint8_t>(cpu.ReadX(1));
    if (address == 0) {
      if (error != nullptr) *error = "nativevm: strchr input fault";
      return false;
    }
    constexpr size_t kLimit = 1u << 20;
    size_t total = 0;
    while (total < kLimit) {
      const size_t span = address_space_.ReadableBytesFrom(address + total, kLimit - total);
      if (span == 0) {
        if (error != nullptr) *error = "nativevm: strchr input fault";
        return false;
      }
      const uint8_t* data = reinterpret_cast<const uint8_t*>(address + total);
      for (size_t i = 0; i < span; ++i) {
        if (data[i] == needle) {
          cpu.SetReturnValue(address + total + i);
          return true;
        }
        if (data[i] == 0) {
          cpu.SetReturnValue(0);
          return true;
        }
      }
      total += span;
    }
    cpu.SetReturnValue(0);
    return true;
  }
  if (route == kRouteMemcpy ||
      (route == 0 && (name == "memcpy" || name == "__memcpy_chk"))) {
    if (route == 0) remember_route(kRouteMemcpy);
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (count == 0) { cpu.SetReturnValue(destination); return true; }
    const bool fast = address_space_.ReadableBytesFrom(source, count) >= count &&
                      address_space_.WritableBytesFrom(destination) >= count &&
                      !address_space_.IsExecutable(destination);
    if (!fast && (!address_space_.IsReadable(source, count) ||
                  !address_space_.IsWritable(destination, count))) {
#if defined(__ANDROID__)
      static std::atomic<int> memcpy_fault_logs{0};
      if (memcpy_fault_logs.fetch_add(1) < 12) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmMemcpyFault",
                            "dst=0x%llx src=0x%llx count=%llu dst_ok=%d src_ok=%d dst_avail=%zu src_avail=%zu sp=0x%llx lr=0x%llx",
                            static_cast<unsigned long long>(destination),
                            static_cast<unsigned long long>(source),
                            static_cast<unsigned long long>(count),
                            address_space_.IsWritable(destination, count) ? 1 : 0,
                            address_space_.IsReadable(source, count) ? 1 : 0,
                            address_space_.WritableBytesFrom(destination),
                            address_space_.ReadableBytesFrom(source, count),
                            static_cast<unsigned long long>(cpu.ReadX(31 & 31)),
                            static_cast<unsigned long long>(cpu.ReadX(30)));
        __android_log_print(ANDROID_LOG_INFO, "NestVmMemcpyFault",
                            "x0=0x%llx x1=0x%llx x2=0x%llx x8=0x%llx x19=0x%llx x20=0x%llx x21=0x%llx x22=0x%llx x23=0x%llx x24=0x%llx",
                            (unsigned long long)cpu.ReadX(0), (unsigned long long)cpu.ReadX(1),
                            (unsigned long long)cpu.ReadX(2), (unsigned long long)cpu.ReadX(8),
                            (unsigned long long)cpu.ReadX(19), (unsigned long long)cpu.ReadX(20),
                            (unsigned long long)cpu.ReadX(21), (unsigned long long)cpu.ReadX(22),
                            (unsigned long long)cpu.ReadX(23), (unsigned long long)cpu.ReadX(24));
      }
#endif
      if (error != nullptr) *error = "nativevm: memcpy memory fault";
      return false;
    }
    if (!fast) {
      if (!address_space_.MoveMemory(destination, source, count)) {
        if (error != nullptr) *error = "nativevm: memcpy memory fault";
        return false;
      }
    } else {
      std::memmove(reinterpret_cast<void*>(destination),
                   reinterpret_cast<const void*>(source), count);
    }
    cpu.SetReturnValue(destination);
    return true;
  }
  if (route == kRouteMemset ||
      (route == 0 && (name == "memset" || name == "__memset_chk"))) {
    if (route == 0) remember_route(kRouteMemset);
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t count = cpu.ReadX(2);
    if (count == 0) { cpu.SetReturnValue(destination); return true; }
    const bool fast = address_space_.WritableBytesFrom(destination) >= count &&
                      !address_space_.IsExecutable(destination);
    if (!fast && !address_space_.IsWritable(destination, count)) {
      if (error != nullptr) *error = "nativevm: memset memory fault";
      return false;
    }
    const uint8_t fill_value = static_cast<uint8_t>(cpu.ReadX(1));
    if (!fast) {
      if (!address_space_.FillMemory(destination, fill_value, count)) {
        if (error != nullptr) *error = "nativevm: memset memory fault";
        return false;
      }
    } else {
      std::memset(reinterpret_cast<void*>(destination),
                  static_cast<int>(fill_value), count);
    }
    cpu.SetReturnValue(destination);
    return true;
  }
  if (route == kRouteStrlen || (route == 0 && name == "strlen")) {
    if (route == 0) remember_route(kRouteStrlen);
    const uint64_t addr = cpu.ReadX(0);
    const uint64_t len = GuestCStringLength(addr);
    cpu.SetReturnValue(len);
    return true;
  }
  if (route == kRouteString) {
    const bool ok = HandleGuestStringSymbol(name, cpu, address_space_,
                                            *threads_, current_thread, error);
    if (!ok && error != nullptr && error->empty()) {
      *error = "nativevm: string external failed: " + name;
    }
    return ok;
  }
  if (route == 0 && (name == "modf" || name == "modff")) {
    // AAPCS64：浮点实参走 v 寄存器、整数/指针实参走 x 寄存器，两套序列独立计数。
    // modf(double x, double *iptr) 的 iptr 是第 1 个整数实参 → x0（不是 x1）。
    const uint64_t out = cpu.ReadX(0);
    if (name == "modf") {
      double integral = 0;
      const double fraction = std::modf(cpu.ReadDouble(0), &integral);
      uint64_t bits = 0;
      std::memcpy(&bits, &integral, sizeof(bits));
      if (out == 0 || !address_space_.IsWritable(out, 8) ||
          !address_space_.WriteU64(out, bits)) {
        if (error != nullptr) *error = "nativevm: modf output fault";
        return false;
      }
      cpu.SetDoubleReturn(fraction);
      return true;
    }
    float integral = 0;
    const float fraction = std::modff(cpu.ReadFloat(0), &integral);
    uint32_t bits = 0;
    std::memcpy(&bits, &integral, sizeof(bits));
    if (out == 0 || !address_space_.IsWritable(out, 4) ||
        !address_space_.WriteU32(out, bits)) {
      if (error != nullptr) *error = "nativevm: modff output fault";
      return false;
    }
    cpu.SetFloatReturn(fraction);
    return true;
  }
  if (route == 0 && (name == "frexp" || name == "frexpf")) {
    // frexp(double x, int *exp)：exp 指针同样是第 1 个整数实参 → x0。
    const uint64_t out = cpu.ReadX(0);
    if (out == 0 || !address_space_.IsWritable(out, 4)) {
      if (error != nullptr) *error = "nativevm: frexp output fault";
      return false;
    }
    if (name == "frexp") {
      int exponent = 0;
      const double fraction = std::frexp(cpu.ReadDouble(0), &exponent);
      address_space_.WriteU32(out, static_cast<uint32_t>(exponent));
      cpu.SetDoubleReturn(fraction);
      return true;
    }
    int exponent = 0;
    const float fraction = std::frexpf(cpu.ReadFloat(0), &exponent);
    address_space_.WriteU32(out, static_cast<uint32_t>(exponent));
    cpu.SetFloatReturn(fraction);
    return true;
  }
  if (route == 0 && name == "frexpl") {
    // long double（AArch64 bionic 为 IEEE binary128，经 q0 传入/返回）：
    // 按 binary128 位域拆分，输出 [0.5,1) 小数部分与指数到 int *exp（x0）。
    const uint64_t out = cpu.ReadX(0);
    if (out == 0 || !address_space_.IsWritable(out, 4)) {
      if (error != nullptr) *error = "nativevm: frexpl output fault";
      return false;
    }
    uint64_t lo = 0, hi = 0;
    std::memcpy(&lo, cpu.context().vector[0], sizeof(lo));
    std::memcpy(&hi, cpu.context().vector[0] + 8, sizeof(hi));
    const uint64_t sign = hi & 0x8000000000000000ULL;
    const uint32_t biased = static_cast<uint32_t>((hi >> 48) & 0x7FFF);
    const uint64_t mant_hi = hi & 0x0000FFFFFFFFFFFFULL;
    int exponent = 0;
    if (biased == 0x7FFF) {
      // Inf/NaN：原样返回，exp=0
    } else if (biased == 0 && mant_hi == 0 && lo == 0) {
      // 零：原样返回，exp=0
    } else if (biased == 0) {
      // 次正规数：规格化到 fraction ∈ [0.5,1)
      unsigned __int128 mant =
          (static_cast<unsigned __int128>(mant_hi) << 64) | lo;
      const uint64_t upper = static_cast<uint64_t>(mant >> 64);
      const uint64_t lower = static_cast<uint64_t>(mant);
      int hb = -1;
      if (upper != 0) {
        hb = 64 + (63 - __builtin_clzll(upper));
      } else if (lower != 0) {
        hb = 63 - __builtin_clzll(lower);
      }
      mant <<= static_cast<unsigned>(111 - hb);
      const uint64_t norm_hi = static_cast<uint64_t>(mant >> 64) &
                               0x0000FFFFFFFFFFFFULL;
      lo = static_cast<uint64_t>(mant);
      hi = sign | (0x3FFEULL << 48) | norm_hi;
      exponent = hb - 16382 - 111;
    } else {
      // 正规数：指数改为无偏 -1（fraction ∈ [0.5,1)）
      exponent = static_cast<int>(biased) - 16382;
      hi = sign | (0x3FFEULL << 48) | mant_hi;
    }
    std::memcpy(cpu.context().vector[0], &lo, sizeof(lo));
    std::memcpy(cpu.context().vector[0] + 8, &hi, sizeof(hi));
    address_space_.WriteU32(out, static_cast<uint32_t>(exponent));
    return true;
  }
  if (route == kRouteMath) {
    const bool ok = HandleGuestMathSymbol(name, cpu, error);
    if (!ok && error != nullptr && error->empty()) {
      *error = "nativevm: math external failed: " + name;
    }
    return ok;
  }
  if (route == 0 && IsGuestStringSymbol(name)) {
    remember_route(kRouteString);
    const bool ok = HandleGuestStringSymbol(name, cpu, address_space_,
                                            *threads_, current_thread, error);
    if (!ok && error != nullptr && error->empty()) {
      *error = "nativevm: string external failed: " + name;
    }
    return ok;
  }
  if (route == 0 && IsGuestMathSymbol(name)) {
    remember_route(kRouteMath);
    const bool ok = HandleGuestMathSymbol(name, cpu, error);
    if (!ok && error != nullptr && error->empty()) {
      *error = "nativevm: math external failed: " + name;
    }
    return ok;
  }
  if (name == "kill" && signals_ != nullptr) {
    if (route == 0) remember_route(kRouteKill);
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
  if (route == kRouteSignal) {
    return signals_->HandleExternal(name, cpu, error);
  }
  if (route == 0 && signals_ != nullptr &&
      GuestSignalDispatcher::IsSignalSymbol(name)) {
    remember_route(kRouteSignal);
    return signals_->HandleExternal(name, cpu, error);
  }
  if (route == kRouteFallback) {
    if (external_fallback_) return external_fallback_(token, cpu, error);
  }
  if (route == kRouteKill) {
    if (signals_ != nullptr) return signals_->HandleExternal(name, cpu, error);
  }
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
      0,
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
  };
  bool handled = false;
  auto dispatch_route = [&](uint8_t value) -> bool {
    switch (value) {
      case kRouteSystem:
        return context.DispatchSystemAndLogging(&handled);
      case kRouteMemory:
        return context.DispatchMemoryAndStdio(&handled);
      case kRoutePthread:
        return context.DispatchPthread(&handled);
      case kRoutePlatform:
        return context.DispatchPlatformRuntime(&handled);
      case kRouteTime:
        return context.DispatchTimeRuntime(&handled);
      case kRouteFileThreadDl:
        return context.DispatchFileThreadDl(&handled);
      case kRouteProcessFs:
        return context.DispatchProcessFilesystem(&handled);
      default:
        return false;
    }
  };
  if (route >= kRouteSystem && route <= kRouteProcessFs) {
    if (!dispatch_route(route)) {
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_ERROR, "NestVmExtFail",
                          "symbol=%s route=%u token=0x%llx",
                          name.c_str(), static_cast<unsigned>(route),
                          static_cast<unsigned long long>(token));
#endif
      return false;
    }
    if (handled) return true;
    handled = false;
    route = 0;
  }
  if (route == 0) {
    const uint8_t order[] = {kRouteSystem,       kRouteMemory,
                             kRoutePthread,      kRoutePlatform,
                             kRouteTime,         kRouteFileThreadDl,
                             kRouteProcessFs};
    for (uint8_t candidate : order) {
      handled = false;
      if (!dispatch_route(candidate)) {
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_ERROR, "NestVmExtFail",
                            "symbol=%s route=%u token=0x%llx",
                            name.c_str(), static_cast<unsigned>(candidate),
                            static_cast<unsigned long long>(token));
#endif
        return false;
      }
      if (handled) {
        remember_route(candidate);
        return true;
      }
    }
  }
  if (external_fallback_) {
    if (external_fallback_(token, cpu, error)) {
      remember_route(kRouteFallback);
      return true;
    }
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_ERROR, "NestVmExtFail",
                        "symbol=%s fallback token=0x%llx err=%s",
                        name.c_str(),
                        static_cast<unsigned long long>(token),
                        error != nullptr ? error->c_str() : "");
#endif
    return false;
  }
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_ERROR, "NestVmExtFail",
                      "symbol=%s unhandled token=0x%llx",
                      name.c_str(), static_cast<unsigned long long>(token));
#endif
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
  if (threads_->Current() == nullptr) EnsureCurrentJavaThreadAttached();
  if (threads_->Current() != nullptr) {
    return CallInternal(symbol.address, arguments);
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
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  auto it = exports_.find(name);
  if (it == exports_.end() || it->second == nullptr || symbol == nullptr)
    return false;
  *symbol = *it->second;
  return true;
}

bool NativeRuntime::FindExportInModule(const std::string &name,
                                       uint32_t module_generation,
                                       GuestSymbol *symbol) const {
  std::lock_guard<ForkSafeRecursiveMutex> module_lock(module_mutex_);
  if (symbol == nullptr) return false;
  // dlsym(handle, name) 语义：只在指定模块自身的导出表里查找，不受全局
  // 符号组中同名符号（例如多个库都导出的 JNI_OnLoad）影响。
  for (const auto &module : modules_) {
    if (module == nullptr || module->generation() != module_generation)
      continue;
    auto it = module->symbols().find(name);
    if (it == module->symbols().end()) return false;
    *symbol = it->second;
    return true;
  }
  return false;
}

NativeCallResult
NativeRuntime::CallAddress(uint64_t address,
                           const std::vector<uint64_t> &arguments) {
  NativeCallResult result;
  std::lock_guard<ForkSafeRecursiveMutex> call_lock(native_call_mutex_);
  if (main_thread_ == nullptr) {
    result.error = "nativevm: main guest thread is not initialized";
    return result;
  }
  GuestThreadResult run = threads_->Run(main_thread_, address, arguments);
  result.ok = run.ok;
  result.value = run.value;
  result.float_value = main_thread_->cpu().ReadFloat(0);
  result.double_value = main_thread_->cpu().ReadDouble(0);
  result.steps = run.steps;
  result.first_pc = run.first_pc;
  result.last_pc = run.last_pc;
  result.error = std::move(run.error);
  result.termination = run.termination;
  if (!result.ok && nestvm::runtime::VerboseDiagnosticsEnabled()) {
    uint32_t instruction = 0;
    const bool read = address_space_.ReadU32(run.last_pc, &instruction);
#if defined(__ANDROID__)
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmNative",
        "guest call failed pc=%llx insn=%08x read=%d steps=%llu: %s",
        static_cast<unsigned long long>(run.last_pc), instruction, read ? 1 : 0,
        static_cast<unsigned long long>(run.steps), run.error.c_str());
#else
    (void)read;
#endif
  }
  return result;
}

} // namespace nestvm::nativevm


