// External ABI dispatch: DispatchFileThreadDl.
#include "nativevm/external_call.h"
#include <dlfcn.h>
#include <sys/random.h>
#include <chrono>
#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

extern "C" void NestVmGuestNativeBlockBegin();
extern "C" void NestVmGuestNativeBlockEnd();
namespace {
struct GuestBlockSafeScope {
  GuestBlockSafeScope() { NestVmGuestNativeBlockBegin(); }
  ~GuestBlockSafeScope() { NestVmGuestNativeBlockEnd(); }
};
}

namespace nestvm::nativevm {

bool NativeRuntime::ExternalCallContext::DispatchFileThreadDl(bool *handled) {
  *handled = false;
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
if (name == "read" || name == "__read_chk" || name == "write" ||
      name == "__write_chk" || name == "close" || name == "lseek" ||
      name == "lseek64" ||
      name == "readv" || name == "writev" || name == "preadv" ||
      name == "pwritev" || name == "preadv2" || name == "pwritev2" ||
      name == "copy_file_range" || name == "pread" || name == "pread64" ||
      name == "pwrite" || name == "pwrite64" ||
      name == "fstat" || name == "fstat64" || name == "mmap" ||
      name == "mmap64" ||
      name == "munmap" || name == "mremap" || name == "mprotect" ||
      name == "msync" || name == "madvise" || name == "getpeername" || name == "getsockopt" ||
      name == "setsockopt" ||
      name == "fcntl" || name == "ioctl" || name == "dup" || name == "pipe" ||
      name == "pipe2" || name == "socket" || name == "socketpair" ||
      name == "shutdown" || name == "clock_gettime" || name == "getrandom" ||
      name == "gettimeofday" || name == "nanosleep" || name == "memfd_create" ||
      name == "ftruncate" || name == "ftruncate64" ||
      name == "sched_yield" || name == "uname" ||
      name == "umask" || name == "__umask_chk" || name == "getppid" || name == "getuid" ||
      name == "geteuid" || name == "getgid" || name == "getegid" ||
      name == "prctl" || name == "ptrace" || name == "setregid" ||
      name == "setgid" || name == "setreuid" || name == "setuid" ||
      name == "setresuid" || name == "setresgid" || name == "setfsuid" ||
      name == "setfsgid" || name == "setgroups" || name == "fsync" ||
      name == "fdatasync" || name == "sync") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    uint64_t number = 0;
    if (name == "read" || name == "__read_chk") {
      number = syscall_numbers::kRead;
    }
    if (name == "write" || name == "__write_chk") {
      number = syscall_numbers::kWrite;
    }
    if (name == "readv")
      number = syscall_numbers::kReadv;
    if (name == "writev")
      number = syscall_numbers::kWritev;
    if (name == "close")
      number = syscall_numbers::kClose;
    if (name == "lseek" || name == "lseek64")
      number = syscall_numbers::kLseek;
    if (name == "pread" || name == "pread64")
      number = syscall_numbers::kPread;
    if (name == "pwrite" || name == "pwrite64")
      number = syscall_numbers::kPwrite;
    if (name == "preadv")
      number = syscall_numbers::kPreadv;
    if (name == "pwritev")
      number = syscall_numbers::kPwritev;
    if (name == "preadv2")
      number = syscall_numbers::kPreadv2;
    if (name == "pwritev2")
      number = syscall_numbers::kPwritev2;
    if (name == "copy_file_range")
      number = syscall_numbers::kCopyFileRange;
    if (name == "fstat" || name == "fstat64")
      number = syscall_numbers::kFstat;
    if (name == "madvise")
      number = syscall_numbers::kMadvise;
    if (name == "getpeername")
      number = syscall_numbers::kGetpeername;
    if (name == "getsockopt")
      number = syscall_numbers::kGetsockopt;
    if (name == "setsockopt")
      number = syscall_numbers::kSetsockopt;
    if (name == "mmap" || name == "mmap64") {
      number = syscall_numbers::kMmap;
    }
    if (name == "munmap")
      number = syscall_numbers::kMunmap;
    if (name == "mremap")
      number = syscall_numbers::kMremap;
    if (name == "mprotect")
      number = syscall_numbers::kMprotect;
    if (name == "msync")
      number = syscall_numbers::kMsync;
    if (name == "fcntl")
      number = syscall_numbers::kFcntl;
    if (name == "ioctl")
      number = syscall_numbers::kIoctl;
    if (name == "dup")
      number = syscall_numbers::kDup;
    if (name == "pipe" || name == "pipe2") {
      number = syscall_numbers::kPipe2;
      if (name == "pipe")
        arguments[1] = 0;
    }
    if (name == "socket")
      number = syscall_numbers::kSocket;
    if (name == "socketpair") {
      number = syscall_numbers::kSocketPair;
    }
    if (name == "shutdown")
      number = syscall_numbers::kShutdown;
    if (name == "clock_gettime") {
      number = syscall_numbers::kClockGettime;
    }
    if (name == "gettimeofday") {
      number = syscall_numbers::kGettimeofday;
    }
    if (name == "nanosleep")
      number = syscall_numbers::kNanosleep;
    if (name == "getrandom")
      number = syscall_numbers::kGetrandom;
    if (name == "memfd_create") {
      number = syscall_numbers::kMemfdCreate;
    }
    if (name == "ftruncate" || name == "ftruncate64")
      number = syscall_numbers::kFtruncate;
    if (name == "fsync")
      number = syscall_numbers::kFsync;
    if (name == "fdatasync")
      number = syscall_numbers::kFdatasync;
    if (name == "sync")
      number = syscall_numbers::kSync;
    if (name == "sched_yield")
      number = syscall_numbers::kSchedYield;
    if (name == "uname")
      number = syscall_numbers::kUname;
    if (name == "umask" || name == "__umask_chk")
      number = syscall_numbers::kUmask;
    if (name == "getppid")
      number = syscall_numbers::kGetppid;
    if (name == "getuid")
      number = syscall_numbers::kGetuid;
    if (name == "geteuid")
      number = syscall_numbers::kGeteuid;
    if (name == "getgid")
      number = syscall_numbers::kGetgid;
    if (name == "getegid")
      number = syscall_numbers::kGetegid;
    if (name == "prctl")
      number = syscall_numbers::kPrctl;
    if (name == "ptrace")
      number = syscall_numbers::kPtrace;
    if (name == "setregid")
      number = syscall_numbers::kSetregid;
    if (name == "setgid")
      number = syscall_numbers::kSetgid;
    if (name == "setreuid")
      number = syscall_numbers::kSetreuid;
    if (name == "setuid")
      number = syscall_numbers::kSetuid;
    if (name == "setresuid")
      number = syscall_numbers::kSetresuid;
    if (name == "setresgid")
      number = syscall_numbers::kSetresgid;
    if (name == "setfsuid")
      number = syscall_numbers::kSetfsuid;
    if (name == "setfsgid")
      number = syscall_numbers::kSetfsgid;
    if (name == "setgroups")
      number = syscall_numbers::kSetgroups;
    return finish(dispatch_syscall(number, arguments, true));
  }
  if (name == "inotify_init" || name == "inotify_init1" ||
      name == "inotify_add_watch" || name == "inotify_rm_watch") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    if (name == "inotify_init" || name == "inotify_init1") {
      return finish(
          dispatch_syscall(syscall_numbers::kInotifyInit, arguments, true));
    }
    if (name == "inotify_add_watch") {
      return finish(
          dispatch_syscall(syscall_numbers::kInotifyAddWatch, arguments, true));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kInotifyRmWatch, arguments, true));
  }
  if (name == "creat") {
    GuestSyscallDispatcher::Arguments arguments{static_cast<uint64_t>(-100),
                                                cpu.ReadX(0),
                                                1u | 64u | 512u,
                                                cpu.ReadX(1),
                                                0,
                                                0};
    return finish(dispatch_syscall(syscall_numbers::kOpenAt, arguments, true));
  }
  if (name == "open" || name == "__open_2") {
    GuestSyscallDispatcher::Arguments arguments{static_cast<uint64_t>(-100),
                                                cpu.ReadX(0),
                                                cpu.ReadX(1),
                                                cpu.ReadX(2),
                                                0,
                                                0};
    return finish(dispatch_syscall(syscall_numbers::kOpenAt, arguments, true));
  }
  if (name == "openat2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kOpenAt2, arguments, true));
  }
  if (name == "openat" || name == "openat64" || name == "fstatat" ||
      name == "faccessat" || name == "readlinkat" || name == "mkdirat" ||
      name == "unlinkat" || name == "getcwd" || name == "__getcwd_chk" ||
      name == "__readlinkat_chk") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    uint64_t number = syscall_numbers::kOpenAt;
    if (name == "fstatat")
      number = syscall_numbers::kNewfstatat;
    if (name == "faccessat")
      number = syscall_numbers::kFaccessAt;
    if (name == "readlinkat" || name == "__readlinkat_chk") {
      number = syscall_numbers::kReadlinkAt;
    }
    if (name == "mkdirat")
      number = syscall_numbers::kMkdirAt;
    if (name == "unlinkat")
      number = syscall_numbers::kUnlinkAt;
    if (name == "getcwd" || name == "__getcwd_chk") {
      number = syscall_numbers::kGetcwd;
    }
    return finish(dispatch_syscall(number, arguments, true));
  }
  if (name == "stat" || name == "stat64" || name == "lstat" ||
      name == "lstat64") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100),
        cpu.ReadX(0),
        cpu.ReadX(1),
        name == "lstat" || name == "lstat64" ? 0x100u : 0u,
        0,
        0};
    return finish(
        dispatch_syscall(syscall_numbers::kNewfstatat, arguments, true));
  }
  if (name == "mkdir") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), false, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(
        ::mkdir(host_path.c_str(), static_cast<mode_t>(cpu.ReadX(1))) == 0
            ? set_result(0)
            : set_syscall_error(errno));
  }
  if (name == "mkfifo" || name == "mkfifoat") {
    const uint64_t path_arg = cpu.ReadX(name == "mkfifo" ? 0 : 1);
    const uint64_t mode_arg = cpu.ReadX(name == "mkfifo" ? 1 : 2);
    std::string host_path;
    const int path_error = ResolveHostPath(
        name == "mkfifo" ? kGuestAtFdcwd : cpu.ReadX(0),
        read_string(path_arg), false, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(::mkfifo(host_path.c_str(), static_cast<mode_t>(mode_arg)) == 0
                      ? set_result(0)
                      : set_syscall_error(errno));
  }
  if (name == "mknod" || name == "mknodat") {
    GuestSyscallDispatcher::Arguments arguments{
        name == "mknod" ? kGuestAtFdcwd : cpu.ReadX(0),
        name == "mknod" ? cpu.ReadX(0) : cpu.ReadX(1),
        name == "mknod" ? cpu.ReadX(1) : cpu.ReadX(2),
        name == "mknod" ? cpu.ReadX(2) : cpu.ReadX(3),
        0,
        0};
    return finish(dispatch_syscall(syscall_numbers::kMknodAt, arguments, true));
  }
  if (name == "remove") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), false, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(::remove(host_path.c_str()) == 0 ? set_result(0)
                                                   : set_syscall_error(errno));
  }
  if (name == "readlink") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), false, false, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    const uint64_t output = cpu.ReadX(1);
    const size_t capacity = static_cast<size_t>(cpu.ReadX(2));
    if (!address_space_.IsWritable(output, capacity)) {
      return finish(set_syscall_error(EFAULT));
    }
    const ssize_t result = ::readlink(
        host_path.c_str(), reinterpret_cast<char *>(output), capacity);
    return finish(result < 0 ? set_syscall_error(errno)
                             : set_result(static_cast<uint64_t>(result)));
  }
  if (name == "dup2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kDup3, arguments, true));
  }
  if (name == "access") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kFaccessAt, arguments, true));
  }
  if (name == "faccessat2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kFaccessAt2, arguments, true));
  }
  if (name == "unlink" || name == "rmdir") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0),
        name == "rmdir" ? 0x200ull : 0ull, 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kUnlinkAt, arguments, true));
  }
  if (name == "syscall") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index + 1));
    }
    return finish(dispatch_syscall(cpu.ReadX(0), arguments, true));
  }
  if (name == "close_range") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kCloseRange, arguments, true));
  }
  if (name == "pthread_create") {
    const uint64_t thread_out = cpu.ReadX(0);
    const uint64_t attr_address = cpu.ReadX(1);
    uint64_t start_routine = cpu.ReadX(2);
    const uint64_t start_arg = cpu.ReadX(3);
    // 直执行入口前会把指向 JIT-only 模块的函数指针参数改写成 guest-call
    // stub；新线程入口需要的是原始 guest 地址，交由 JIT 路径从那里开始执行。
    if (const uint64_t resolved = owner.ResolveDirectGuestCallStub(start_routine)) {
      start_routine = resolved;
    }
    GuestThreadAttributes attributes;
    if (!read_thread_attributes(attr_address, &attributes)) {
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    }
    std::string create_error;
    GuestThread *thread = threads_->Create(attributes, &create_error);
    if (thread == nullptr ||
        !threads_->Start(thread, start_routine, {start_arg}, &create_error) ||
        !address_space_.WriteU64(thread_out, thread->pthread_identity())) {
#if defined(__ANDROID__)
      NESTVM_VERBOSE_LOGI("NestVmSem",
                          "pthread_create FAILED routine=0x%llx err=%s",
                          static_cast<unsigned long long>(start_routine),
                          create_error.c_str());
#endif
      return finish(set_result(static_cast<uint64_t>(EAGAIN)));
    }
#if defined(__ANDROID__)
    {
      std::string words;
      char item[24];
      for (int i = 0; i < 8; ++i) {
        uint32_t word = 0;
        if (!address_space_.ReadU32(start_routine + static_cast<uint64_t>(i) * 4,
                                    &word)) {
          word = 0;
        }
        std::snprintf(item, sizeof(item), " %08x", word);
        words += item;
      }
      NESTVM_VERBOSE_LOGI("NestVmSem",
                          "pthread_create ok tid=%u routine=0x%llx arg=0x%llx module=%s code:%s",
                          thread->tid(),
                          static_cast<unsigned long long>(start_routine),
                          static_cast<unsigned long long>(start_arg),
                          owner.FindModulePathAt(start_routine).c_str(),
                          words.c_str());
    }
#endif
    {
      char pthread_log[8] = {0};
      __system_property_get("debug.nestvm.pthreadlog", pthread_log);
      if (pthread_log[0] == '1') {
        __android_log_print(ANDROID_LOG_INFO, "NestVmPthreadCreate",
                            "tid=%u routine=0x%llx arg=0x%llx module=%s",
                            thread->tid(),
                            static_cast<unsigned long long>(start_routine),
                            static_cast<unsigned long long>(start_arg),
                            owner.FindModulePathAt(start_routine).c_str());
      }
    }
    if (attributes.detach_state != 0 &&
        threads_->Detach(thread->tid(), &create_error) != 0) {
      return finish(set_result(static_cast<uint64_t>(EAGAIN)));
    }
    return finish(set_result(0));
  }
  if (name == "pthread_join") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    uint64_t joined_value = 0;
    std::string join_error;
    GuestBlockSafeScope block_scope;
    const int result =
        threads_->Join(target->tid(), &joined_value, &join_error);
    const uint64_t result_out = cpu.ReadX(1);
    if (result == 0 && result_out != 0 &&
        !address_space_.WriteU64(result_out, joined_value)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_cancelable_result(result));
  }
  if (name == "pthread_detach") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    std::string detach_error;
    return finish(set_result(
        static_cast<uint64_t>(threads_->Detach(target->tid(), &detach_error))));
  }
  if (name == "pthread_self") {
    return finish(set_result(
        current_thread == nullptr ? 0 : current_thread->pthread_identity()));
  }
  if (name == "pthread_equal") {
    return finish(set_result(cpu.ReadX(0) == cpu.ReadX(1) ? 1 : 0));
  }
  if (name == "pthread_getattr_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    GuestThreadAttributes attributes;
    const int read_status = threads_->GetThreadAttributes(target, &attributes);
    if (read_status != 0)
      return finish(set_result(static_cast<uint64_t>(read_status)));
    const uint64_t attr_out = cpu.ReadX(1);
    int status = threads_->ThreadAttrInit(attr_out);
    if (status == 0) {
      status =
          threads_->ThreadAttrSetDetachState(attr_out, attributes.detach_state);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetStack(attr_out, attributes.stack_base,
                                            attributes.stack_size);
    }
    if (status == 0) {
      status =
          threads_->ThreadAttrSetGuardSize(attr_out, attributes.guard_size);
    }
    if (status == 0) {
      status =
          threads_->ThreadAttrSetSchedPolicy(attr_out, attributes.sched_policy);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetSchedPriority(attr_out,
                                                    attributes.sched_priority);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetInheritSched(attr_out,
                                                   attributes.inherit_sched);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetScope(attr_out, attributes.scope);
    }
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_gettid_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    return finish(set_result(target == nullptr ? ESRCH : target->tid()));
  }
  if (name == "pthread_setname_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    const std::string thread_name = read_string(cpu.ReadX(1));
    return finish(set_result(
        static_cast<uint64_t>(threads_->SetThreadName(target, thread_name))));
  }
  if (name == "pthread_getname_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    const uint64_t capacity = cpu.ReadX(2);
    if (capacity == 0)
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    std::string thread_name;
    const int status = threads_->GetThreadName(target, &thread_name);
    if (status != 0)
      return finish(set_result(static_cast<uint64_t>(status)));
    if (capacity < thread_name.size() + 1) {
      return finish(set_result(static_cast<uint64_t>(ERANGE)));
    }
    if (!address_space_.Write(cpu.ReadX(1), thread_name.c_str(),
                              thread_name.size() + 1)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(0));
  }
  if (name == "pthread_setschedparam") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    uint32_t priority = 0;
    if (!address_space_.ReadU32(cpu.ReadX(2), &priority)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(static_cast<uint64_t>(
        threads_->SetThreadSchedParam(target, static_cast<int>(cpu.ReadX(1)),
                                      static_cast<int>(priority)))));
  }
  if (name == "pthread_getschedparam") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    int policy = 0;
    int priority = 0;
    const int status =
        threads_->GetThreadSchedParam(target, &policy, &priority);
    if (status != 0)
      return finish(set_result(static_cast<uint64_t>(status)));
    if (!address_space_.WriteU32(cpu.ReadX(1), policy) ||
        !address_space_.WriteU32(cpu.ReadX(2), priority)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(0));
  }
  if (name == "pthread_setschedprio") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    int policy = 0;
    int priority = 0;
    threads_->GetThreadSchedParam(target, &policy, &priority);
    return finish(
        set_result(static_cast<uint64_t>(threads_->SetThreadSchedParam(
            target, policy, static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_setaffinity_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    const size_t size = static_cast<size_t>(cpu.ReadX(1));
    const uint64_t mask = cpu.ReadX(2);
    if (size < kGuestCpuSetSize || !address_space_.IsReadable(mask, size)) {
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    }
    return finish(set_result(static_cast<uint64_t>(threads_->SetThreadAffinity(
        target, reinterpret_cast<const void *>(mask), size))));
  }
  if (name == "pthread_getaffinity_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    const size_t size = static_cast<size_t>(cpu.ReadX(1));
    const uint64_t mask = cpu.ReadX(2);
    if (size < kGuestCpuSetSize || !address_space_.IsWritable(mask, size)) {
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    }
    return finish(set_result(static_cast<uint64_t>(threads_->GetThreadAffinity(
        target, reinterpret_cast<void *>(mask), size))));
  }
  if (name == "pthread_exit") {
    cpu.RequestThreadExit(cpu.ReadX(0));
    return finish(true);
  }
  if (name == "__pthread_cleanup_push") {
    return finish(set_result(static_cast<uint64_t>(threads_->PushCleanup(
        current_thread, cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2)))));
  }
  if (name == "__pthread_cleanup_pop") {
    return finish(set_result(static_cast<uint64_t>(threads_->PopCleanup(
        current_thread, cpu.ReadX(0), cpu.ReadX(1) != 0, cpu, error))));
  }
  if (name == "__errno") {
    return finish(set_result(threads_->ErrnoAddress(current_thread)));
  }
  if (name == "__clear_cache") {
    if (!address_space_.InvalidateCode(cpu.ReadX(0), cpu.ReadX(1), error)) {
      return finish(false);
    }
    return finish(set_result(0));
  }
  if (name == "__tls_get_addr") {
    uint64_t module_id = 0;
    uint64_t offset = 0;
    if (!address_space_.ReadU64(cpu.ReadX(0), &module_id) ||
        !address_space_.ReadU64(cpu.ReadX(0) + 8, &offset) ||
        module_id > UINT32_MAX) {
      return finish(set_result(0));
    }
    return finish(set_result(threads_->TlsGetAddr(
        current_thread, static_cast<uint32_t>(module_id), offset)));
  }
  if (name == "__tlsdesc_resolve") {
    auto descriptor = tlsdesc_entries_.find(cpu.ReadX(0));
    if (descriptor == tlsdesc_entries_.end() || current_thread == nullptr) {
      return finish(set_result(0));
    }
    const uint64_t address =
        threads_->TlsGetAddr(current_thread, descriptor->second.module_id,
                             descriptor->second.offset);
    return finish(
        set_result(address == 0 ? 0 : address - current_thread->tls().block));
  }
  if (name == "getauxval") {
    constexpr uint64_t kAtPagesz = 6;
    constexpr uint64_t kAtExecfn = 31;
    constexpr uint64_t kAtUid = 11;
    constexpr uint64_t kAtEuid = 12;
    constexpr uint64_t kAtGid = 13;
    constexpr uint64_t kAtEgid = 14;
    constexpr uint64_t kAtPlatform = 15;
    constexpr uint64_t kAtHwcap = 16;
    constexpr uint64_t kAtClktck = 17;
    constexpr uint64_t kAtSecure = 23;
    constexpr uint64_t kAtRandom = 25;
    constexpr uint64_t kAtHwcap2 = 26;
    const uint64_t key = cpu.ReadX(0);
    if (key == kAtPagesz) {
      return finish(set_result(syscalls_->guest_page_size()));
    }
    if (key == kAtHwcap) {
      // 与现代 arm64 Android 一致的稳定特性集：FP/ASIMD/事件流、AES/PMULL、
      // SHA1/SHA2、CRC32、LSE 原子、FP16。宿主/模拟器额外暴露的 SVE/SME/
      // PAC/MTE 等特性我们的 JIT 不完整支持，不能对外宣称，避免库切到未
      // 被模拟的指令路径触发非法指令。旧实现直接返回 0 会让 bionic 及其
      // 调用方认为 CPU 连 ASIMD 都没有，安全/媒体/渲染库会落入极慢的软件
      // 分支（实测某安全组件的字节码 VM 在无 HWCAP 下长时间空转）。
      constexpr uint64_t kSafeHwcap =
          (1ull << 0) | (1ull << 1) | (1ull << 2) | (1ull << 3) |
          (1ull << 4) | (1ull << 5) | (1ull << 6) | (1ull << 7) |
          (1ull << 8) | (1ull << 9) | (1ull << 10);
      return finish(set_result(kSafeHwcap));
    }
    if (key == kAtHwcap2) {
      return finish(set_result(0));
    }
    if (key == kAtClktck) {
      return finish(set_result(100));
    }
    if (key == kAtPlatform) {
      return finish(set_result(AllocateGuestString("aarch64", error)));
    }
    if (key == kAtRandom) {
      if (guest_auxv_random_ == 0) {
        const uint64_t address = AllocateGuest(16, 8, error);
        if (address == 0) return finish(false);
        uint8_t bytes[16] = {0};
        if (::getrandom(bytes, sizeof(bytes), 0) !=
            static_cast<ssize_t>(sizeof(bytes))) {
          uint64_t seed = static_cast<uint64_t>(::getpid()) * 0x9e3779b97f4a7c15ull ^
                          static_cast<uint64_t>(
                              std::chrono::steady_clock::now()
                                  .time_since_epoch()
                                  .count());
          for (size_t i = 0; i < sizeof(bytes); ++i) {
            seed ^= seed << 7;
            seed ^= seed >> 9;
            bytes[i] = static_cast<uint8_t>(seed);
          }
        }
        if (!address_space_.Write(address, bytes, sizeof(bytes))) {
          if (error != nullptr) *error = "nativevm: auxv random fault";
          return finish(false);
        }
        guest_auxv_random_ = address;
      }
      return finish(set_result(guest_auxv_random_));
    }
    const uint32_t virtual_uid = process_virtual_uid_ != 0
                                     ? process_virtual_uid_
                                     : static_cast<uint32_t>(::getuid());
    const uint32_t virtual_gid = process_virtual_uid_ != 0
                                     ? process_virtual_uid_
                                     : static_cast<uint32_t>(::getgid());
    if (key == kAtUid || key == kAtEuid)
      return finish(set_result(virtual_uid));
    if (key == kAtGid || key == kAtEgid)
      return finish(set_result(virtual_gid));
    if (key == kAtSecure)
      return finish(set_result(0));
    if (key == kAtExecfn) {
      return finish(
          set_result(AllocateGuestString("/system/bin/app_process64", error)));
    }
    return finish(set_result(0));
  }
  if (name == "__system_property_get") {
    const std::string key = read_string(cpu.ReadX(0));
    uint64_t out = cpu.ReadX(1);
    const char *value = "";
    if (key == "ro.build.version.sdk")
      value = "35";
    if (key == "ro.build.version.release")
      value = "15";
    if (key == "ro.build.fingerprint")
      value = "google/sdk_gphone64_arm64/emu64a:15/AE3A.240806.043/12960925:userdebug/dev-keys";
    if (key == "ro.build.type")
      value = "userdebug";
    if (key == "ro.build.tags")
      value = "dev-keys";
    if (key == "ro.build.id")
      value = "AE3A.240806.043";
    if (key == "ro.build.display.id")
      value = "AE3A.240806.043";
    if (key == "ro.build.version.incremental")
      value = "12960925";
    if (key == "ro.build.version.security_patch")
      value = "2024-09-05";
    if (key == "ro.product.cpu.abilist")
      value = "arm64-v8a";
    if (key == "ro.product.cpu.abilist64")
      value = "arm64-v8a";
    if (key == "ro.product.model")
      value = "sdk_gphone64_arm64";
    if (key == "ro.product.manufacturer")
      value = "Google";
    if (key == "ro.product.brand")
      value = "google";
    if (key == "ro.product.device")
      value = "emu64a";
#if defined(__x86_64__)
    if (key == "ro.product.cpu.abi")
      value = "x86_64";
#elif defined(__aarch64__)
    if (key == "ro.product.cpu.abi")
      value = "arm64-v8a";
#endif
    const size_t length = std::strlen(value);
    if (out != 0 && !address_space_.Write(out, value, length + 1)) {
      if (error != nullptr)
        *error = "nativevm: property output fault";
      return finish(false);
    }
    return finish(set_result(length));
  }
  if (name == "dlopen") {
    return finish(set_result(
        ResolveDlopen(cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "dlsym") {
    const uint64_t dlsym_ret = ResolveDlsym(cpu.ReadX(0), cpu.ReadX(1));
    return finish(set_result(dlsym_ret));
  }
  if (name == "dlclose") {
    return finish(set_result(
        static_cast<uint64_t>(ResolveDlclose(cpu.ReadX(0), cpu, error))));
  }
  if (name == "dl_iterate_phdr") {
    return finish(set_result(static_cast<uint64_t>(
        ResolveDlIterate(cpu.ReadX(0), cpu.ReadX(1), cpu, error))));
  }
  if (name == "dlerror") {
    const uint64_t error = dl_error_;
    dl_error_ = 0;
    return finish(set_result(error));
  }
  if (name == "dladdr") {
    const uint64_t address = cpu.ReadX(0);
    const uint64_t info = cpu.ReadX(1);
    uint64_t begin = 0;
    uint64_t end = 0;
    if (IsExternalThunkAddress(address) ||
        !ResolveGuestRam(address, &begin, &end)) {
      // 外部 thunk / 平台符号：必须完全停留在 guest 地址域，绝不能把宿主
      // libc/libart 的 dladdr 结果（宿主 fbase/saddr）回传给 guest，否则
      // 壳会把它当作可调用宿主函数指针并跳进宿主 libc 触发崩溃。
      // 这里汇报 guest 侧平台投影库路径，saddr 保持为 guest 可调用的外部
      // thunk 地址；fbase 取 guest 投影库基址（未投影时退回 thunk 所在页）。
      std::string thunk_name;
      if (!owner.ExternalNameForToken(address, &thunk_name)) {
        return finish(set_result(0));
      }
      const bool is_jni = thunk_name.find(':') != std::string::npos;
      const std::string fname =
          is_jni ? "/apex/com.android.art/lib64/libart.so"
                 : "/apex/com.android.runtime/lib64/bionic/libc.so";
      const std::string sname =
          is_jni && thunk_name.size() > 4 ? thunk_name.substr(4) : thunk_name;
      uint64_t fbase = 0;
      if (!is_jni) {
        for (const GuestMapping &mapping : address_space_.mappings()) {
          if (mapping.name == fname) {
            fbase = reinterpret_cast<uint64_t>(mapping.base);
            break;
          }
        }
      }
      const uint64_t saddr = address;
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmDladdr",
                          "thunk=%s addr=0x%llx fbase=0x%llx saddr=0x%llx",
                          thunk_name.c_str(),
                          static_cast<unsigned long long>(address),
                          static_cast<unsigned long long>(fbase),
                          static_cast<unsigned long long>(saddr));
#endif
      const uint64_t fname_guest = AllocateGuestString(fname, error);
      if (fname_guest == 0) return finish(false);
      const uint64_t sname_guest =
          sname.empty() ? 0 : AllocateGuestString(sname, error);
      if (!address_space_.WriteU64(info, fname_guest) ||
          !address_space_.WriteU64(info + 8, fbase) ||
          !address_space_.WriteU64(info + 16, sname_guest) ||
          !address_space_.WriteU64(info + 24, saddr)) {
        if (error != nullptr) *error = "nativevm: dladdr output fault";
        return finish(false);
      }
      return finish(set_result(1));
    }
    const ElfImage *owner = nullptr;
    for (const auto &module : modules_) {
      if (module->base() == begin) {
        owner = module.get();
        break;
      }
    }
    if (owner == nullptr) {
      return finish(set_result(0));
    }
    auto existing = path_strings_.find(begin);
    uint64_t path = existing == path_strings_.end() ? 0 : existing->second;
    if (path == 0) {
      path = AllocateGuestString(owner->guest_path(), error);
      if (path == 0)
        return finish(false);
      path_strings_[begin] = path;
    }
    if (!address_space_.WriteU64(info, path) ||
        !address_space_.WriteU64(info + 8, begin) ||
        !address_space_.WriteU64(info + 16, 0) ||
        !address_space_.WriteU64(info + 24, address)) {
      if (error != nullptr)
        *error = "nativevm: dladdr output fault";
      return finish(false);
    }
    return finish(set_result(1));
  }

  return true;
}

} // namespace nestvm::nativevm
