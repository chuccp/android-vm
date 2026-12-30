#include "runtime_lib/diag_log.h"
#include "nativevm/syscall_runtime.h"

#include <atomic>
#include <cstdint>
#if defined(__ANDROID__)
namespace nestvm::jni { const std::string& NativeCurrentGuestMethod(); }
namespace nestvm::jni { uint32_t NativeCurrentGuestMethodFlags(); }
#endif
#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif
#include "nativevm/vm_signal.h"
#include "nativevm/syscall_internal.h"

namespace nestvm::nativevm {
using namespace syscall_internal;

namespace {
// 可取消睡眠：以 <=100ms 片轮询线程取消唤醒 fd，会话停止时立即返回 EINTR。
// 之前 nanosleep/clock_nanosleep 直接 sleep_for/sleep_until，残留 native 线程
// 会永远卡在睡眠里，RunGuestMain 收尾等不到线程退出 → 整份 RuntimeContext 泄漏。
int GuestSleepInterruptible(GuestThread* thread,
                            std::chrono::steady_clock::time_point deadline) {
  const int wake_fd =
      thread != nullptr ? thread->cancellation_wake_fd() : -1;
  for (;;) {
    if (thread != nullptr && thread->should_cancel_at_point()) return EINTR;
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) return 0;
    const long long left_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now)
            .count();
    int timeout_ms = left_ms > 100 ? 100 : static_cast<int>(left_ms);
    if (timeout_ms < 1) timeout_ms = 1;
    if (wake_fd >= 0) {
      pollfd pfd{wake_fd, POLLIN, 0};
      const int r = ::poll(&pfd, 1, timeout_ms);
      if (r > 0) {
        char buf[64];
        while (::read(wake_fd, buf, sizeof(buf)) > 0) {
        }
        continue;
      }
      if (r < 0 && errno != EINTR) {
        std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
      }
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
    }
  }
}
}  // namespace

GuestSyscallDispatcher::GuestSyscallDispatcher(GuestAddressSpace &address_space,
                                               GuestThreadManager &threads,
                                               uint32_t guest_page_size)
    : address_space_(address_space), threads_(threads) {
  SetGuestPageSize(guest_page_size);
  files_[0].host_fd = STDIN_FILENO;
  files_[1].host_fd = STDOUT_FILENO;
  files_[2].host_fd = STDERR_FILENO;
}

void GuestSyscallDispatcher::SetGuestPageSize(uint32_t page_size) {
  if (page_size == 4096 || page_size == 16384 || page_size == 65536) {
    guest_page_size_ = page_size;
  }
}

GuestSyscallResult GuestSyscallDispatcher::RtSigaction(
    uint64_t signal_number, uint64_t act_address, uint64_t old_address,
    uint64_t sigset_size) {
  if (signals_ == nullptr) return GuestSyscallResult::Error(ENOSYS);
  int err = 0;
  if (!signals_->SyscallRtSigaction(signal_number, act_address, old_address,
                                    sigset_size, &err)) {
    return GuestSyscallResult::Error(err != 0 ? err : EINVAL);
  }
  return GuestSyscallResult::Ok(0);
}

GuestSyscallResult GuestSyscallDispatcher::RtSigprocmask(
    uint64_t how, uint64_t set_address, uint64_t old_address,
    uint64_t sigset_size) {
  if (signals_ == nullptr) return GuestSyscallResult::Error(ENOSYS);
  int err = 0;
  if (!signals_->SyscallRtSigprocmask(how, set_address, old_address,
                                      sigset_size, threads_.Current(), &err)) {
    return GuestSyscallResult::Error(err != 0 ? err : EINVAL);
  }
  return GuestSyscallResult::Ok(0);
}

GuestSyscallResult GuestSyscallDispatcher::Dispatch(uint64_t number,
                                                    const Arguments &arguments,
                                                    A64Cpu &cpu,
                                                    GuestThread *thread) {
#if defined(__ANDROID__)
  {
    static const bool sys_trace_enabled = [] {
      char value[PROP_VALUE_MAX] = {0};
      return __system_property_get("debug.nestvm.systrace", value) > 0 &&
             value[0] == '1';
    }();
    if (sys_trace_enabled &&
        (number == 56 || number == 48 || number == 78 || number == 79 ||
         number == 61 || number == 222 || number == 215 ||
         number == 226 || number == 167 || number == 160 ||
         number == 129 || number == 131 || number == 94 || number == 117 ||
         number == 134 || number == 135 || number == 172 || number == 178)) {
      static std::atomic<int> sys_trace_budget{4000};
      if (sys_trace_budget.fetch_sub(1, std::memory_order_relaxed) > 0) {
        std::string extra;
        if (number == 56 || number == 48 || number == 78 || number == 79) {
          extra = " path=" + ReadString(arguments[1], 256);
        }
        __android_log_print(ANDROID_LOG_INFO, "NestVmSysTrace",
                            "tid=%u host=%d nr=%llu a0=%llx a1=%llx a2=%llx a3=%llx%s",
                            thread != nullptr ? thread->tid() : 0u,
                            static_cast<int>(::gettid()),
                            static_cast<unsigned long long>(number),
                            static_cast<unsigned long long>(arguments[0]),
                            static_cast<unsigned long long>(arguments[1]),
                            static_cast<unsigned long long>(arguments[2]),
                            static_cast<unsigned long long>(arguments[3]),
                            extra.c_str());
      }
    }
  }
  if (nestvm::runtime::VerboseDiagnosticsEnabled() &&
      (nestvm::jni::NativeCurrentGuestMethodFlags() & 1u) != 0) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmSecSys",
                        "nr=%llu a0=%llx a1=%llx a2=%llx a3=%llx a4=%llx",
                        static_cast<unsigned long long>(number),
                        static_cast<unsigned long long>(arguments[0]),
                        static_cast<unsigned long long>(arguments[1]),
                        static_cast<unsigned long long>(arguments[2]),
                        static_cast<unsigned long long>(arguments[3]),
                        static_cast<unsigned long long>(arguments[4]));
  }
#endif
  switch (number) {
  case kPoll:
    return Poll(arguments[0], arguments[1], static_cast<int>(arguments[2]));
  case kPpoll:
    return PPoll(arguments[0], arguments[1], arguments[2], arguments[3]);
  case kEventFd2:
    return EventFd(arguments[0], static_cast<int>(arguments[1]));
  case kTimerFdCreate:
    return TimerFdCreate(static_cast<int>(arguments[0]),
                         static_cast<int>(arguments[1]));
  case kTimerFdSettime:
    return TimerFdSetTime(arguments[0], static_cast<int>(arguments[1]),
                          arguments[2], arguments[3]);
  case kTimerFdGettime:
    return TimerFdGetTime(arguments[0], arguments[1]);
  case kEpollCreate1:
    return EpollCreate(static_cast<int>(arguments[0]));
  case kEpollCtl:
    return EpollCtl(arguments[0], static_cast<int>(arguments[1]),
                    arguments[2], arguments[3]);
  case kEpollPwait:
    return EpollWait(arguments[0], arguments[1],
                     static_cast<int>(arguments[2]),
                     static_cast<int>(arguments[3]));
  case kEpollPwait2:
    return EpollPwait2(arguments[0], arguments[1],
                       static_cast<int>(arguments[2]), arguments[3],
                       arguments[4]);
  case kPselect6:
    return PSelect(arguments[0], arguments[1], arguments[2], arguments[3],
                   arguments[4], true, arguments[5]);
  case kSignalFd4:
    return SignalFd(static_cast<int>(arguments[0]), arguments[1],
                    static_cast<int>(arguments[2]));
  case kRtSigaction:
    return RtSigaction(arguments[0], arguments[1], arguments[2], arguments[3]);
  case kRtSigprocmask:
    return RtSigprocmask(arguments[0], arguments[1], arguments[2], arguments[3]);
  case kInotifyInit:
    return InotifyInit(static_cast<int>(arguments[0]));
  case kInotifyAddWatch:
    return InotifyAddWatch(arguments[0], arguments[1],
                           static_cast<uint32_t>(arguments[2]));
  case kInotifyRmWatch:
    return InotifyRmWatch(arguments[0], static_cast<int>(arguments[1]));
  case kIoctl:
    return Ioctl(arguments[0], arguments[1], arguments[2]);
  case kRead:
    return Read(arguments[0], arguments[1], arguments[2]);
  case kWrite:
    return Write(arguments[0], arguments[1], arguments[2]);
  case kReadv:
    return Readv(arguments[0], arguments[1], arguments[2], 0, false);
  case kWritev:
    return Writev(arguments[0], arguments[1], arguments[2], 0, false);
  case kPread:
    return Pread(arguments[0], arguments[1], arguments[2], arguments[3]);
  case kPwrite:
    return Pwrite(arguments[0], arguments[1], arguments[2], arguments[3]);
  case kPreadv:
  case kPreadv2:
    if (number == kPreadv2 && arguments[4] != 0) {
      return GuestSyscallResult::Error(EINVAL);
    }
    return Readv(arguments[0], arguments[1], arguments[2], arguments[3], true);
  case kPwritev:
  case kPwritev2:
    if (number == kPwritev2 && arguments[4] != 0) {
      return GuestSyscallResult::Error(EINVAL);
    }
    return Writev(arguments[0], arguments[1], arguments[2], arguments[3], true);
  case kSendfile:
    return Sendfile(arguments[0], arguments[1], arguments[2], arguments[3]);
  case kGetdents64:
    return Getdents64(arguments[0], arguments[1], arguments[2]);
  case kOpenAt:
    return OpenAt(arguments);
  case kOpenAt2:
    return OpenAt2(arguments);
  case kMknodAt:
    return MknodAt(arguments);
  case kClose:
    return Close(arguments[0]);
  case kLseek:
    return Lseek(arguments[0], static_cast<int64_t>(arguments[1]),
                 static_cast<int>(arguments[2]));
  case kFstat:
    return Fstat(arguments[0], arguments[1]);
  case kUname: {
    constexpr size_t kUtsFieldSize = 65;
    constexpr size_t kUtsSize = kUtsFieldSize * 6;
    if (!address_space_.IsWritable(arguments[0], kUtsSize)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    std::array<char, kUtsSize> uts{};
    const auto write_field = [&](size_t index, const char *value) {
      std::strncpy(uts.data() + index * kUtsFieldSize, value,
                   kUtsFieldSize - 1);
    };
    write_field(0, "Linux");
    write_field(1, "localhost");
    write_field(2, "6.6.30-android15-8-gdd9c02ccfe27-ab11987101-4k");
    write_field(3, "#1 SMP PREEMPT");
    write_field(4, "aarch64");
    address_space_.Write(arguments[0], uts.data(), uts.size());
    return GuestSyscallResult::Ok();
  }
  case kUmask:
    return GuestSyscallResult::Ok(Umask(static_cast<uint32_t>(arguments[0])));
  case kGettimeofday: {
    if (arguments[0] != 0 && !address_space_.IsWritable(arguments[0], 16)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    if (arguments[1] != 0 && !address_space_.IsWritable(arguments[1], 8)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const int64_t seconds =
        std::chrono::duration_cast<std::chrono::seconds>(now).count();
    const int64_t microseconds =
        std::chrono::duration_cast<std::chrono::microseconds>(now).count() -
        seconds * 1000000;
    if (arguments[0] != 0) {
      address_space_.WriteU64(arguments[0], static_cast<uint64_t>(seconds));
      address_space_.WriteU64(arguments[0] + 8,
                              static_cast<uint64_t>(microseconds));
    }
    if (arguments[1] != 0) {
      address_space_.WriteU32(arguments[1], 0);
      address_space_.WriteU32(arguments[1] + 4, 0);
    }
    return GuestSyscallResult::Ok();
  }
  case kNanosleep: {
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(arguments[0], &seconds) ||
        !address_space_.ReadU64(arguments[0] + 8, &nanoseconds)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    if (nanoseconds >= 1000000000ULL ||
        seconds > static_cast<uint64_t>(INT64_MAX / 1000000000LL)) {
      return GuestSyscallResult::Error(EINVAL);
    }
    if (arguments[1] != 0 && !address_space_.IsWritable(arguments[1], 16)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::seconds(static_cast<int64_t>(seconds)) +
        std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds));
    if (GuestSleepInterruptible(thread, deadline) != 0) {
      // 会话停止/取消：按 Linux 语义写剩余时间并返回 EINTR，让残留 native
      // 线程回到解释器安全点后自行退出（否则 RunGuestMain 收尾永久阻塞）。
      if (arguments[1] != 0) {
        auto rem = deadline - std::chrono::steady_clock::now();
        if (rem < std::chrono::steady_clock::duration::zero()) rem = {};
        const auto rem_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(rem).count();
        address_space_.WriteU64(arguments[1],
                                static_cast<uint64_t>(rem_ns / 1000000000LL));
        address_space_.WriteU64(arguments[1] + 8,
                                static_cast<uint64_t>(rem_ns % 1000000000LL));
      }
      return GuestSyscallResult::Error(EINTR);
    }
    if (arguments[1] != 0) {
      address_space_.WriteU64(arguments[1], 0);
      address_space_.WriteU64(arguments[1] + 8, 0);
    }
    return GuestSyscallResult::Ok();
  }
  case kGetuid:
  case kGeteuid:
    return GuestSyscallResult::Ok(
        process_virtual_uid_ != 0 ? process_virtual_uid_
                                  : static_cast<uint32_t>(::getuid()));
  case kGetgid:
  case kGetegid:
    return GuestSyscallResult::Ok(GuestGid());
  case kGetresuid: {
    if (!address_space_.IsWritable(arguments[0], 12)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    const uint32_t uid = GuestUid();
    address_space_.WriteU32(arguments[0], uid);
    address_space_.WriteU32(arguments[0] + 4, uid);
    address_space_.WriteU32(arguments[0] + 8, uid);
    return GuestSyscallResult::Ok();
  }
  case kGetresgid: {
    if (!address_space_.IsWritable(arguments[0], 12)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    const uint32_t gid = GuestGid();
    address_space_.WriteU32(arguments[0], gid);
    address_space_.WriteU32(arguments[0] + 4, gid);
    address_space_.WriteU32(arguments[0] + 8, gid);
    return GuestSyscallResult::Ok();
  }
  case kGetgroups: {
    const uint32_t count = static_cast<uint32_t>(arguments[0]);
    if (count != 0 && !address_space_.IsWritable(arguments[1], count * 4ULL)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    return GuestSyscallResult::Ok();
  }
  case kSetuid:
  case kSetgid:
    return arguments[0] == GuestUid() ? GuestSyscallResult::Ok()
                                      : GuestSyscallResult::Error(EPERM);
  case kSetreuid:
  case kSetregid: {
    const uint32_t current = GuestUid();
    const auto allowed = [&](uint64_t value) {
      const uint32_t id = static_cast<uint32_t>(value);
      return id == UINT32_MAX || id == current;
    };
    return allowed(arguments[0]) && allowed(arguments[1])
               ? GuestSyscallResult::Ok()
               : GuestSyscallResult::Error(EPERM);
  }
  case kSetresuid:
  case kSetresgid: {
    const uint32_t current = GuestUid();
    const auto allowed = [&](uint64_t value) {
      const uint32_t id = static_cast<uint32_t>(value);
      return id == UINT32_MAX || id == current;
    };
    return allowed(arguments[0]) && allowed(arguments[1]) &&
                   allowed(arguments[2])
               ? GuestSyscallResult::Ok()
               : GuestSyscallResult::Error(EPERM);
  }
  case kSetfsuid:
  case kSetfsgid:
    return GuestSyscallResult::Ok(GuestUid());
  case kSetgroups:
    return GuestSyscallResult::Error(EPERM);
  case kPrctl: {
    constexpr int kPrGetDumpable = 3;
    constexpr int kPrSetDumpable = 4;
    constexpr int kPrSetName = 15;
    constexpr int kPrGetName = 16;
    const int option = static_cast<int>(arguments[0]);
    if (option == kPrGetDumpable)
      return GuestSyscallResult::Ok(1);
    if (option == kPrSetDumpable)
      return GuestSyscallResult::Ok();
    if (option == kPrSetName) {
      const std::string name = ReadString(arguments[1], 16);
      return threads_.SetThreadName(thread, name) == 0
                 ? GuestSyscallResult::Ok()
                 : GuestSyscallResult::Error(ERANGE);
    }
    if (option == kPrGetName) {
      if (!address_space_.IsWritable(arguments[1], 16)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      std::array<char, 16> name{};
      std::strncpy(name.data(), thread == nullptr ? "" : thread->name().c_str(),
                   name.size() - 1);
      address_space_.Write(arguments[1], name.data(), name.size());
      return GuestSyscallResult::Ok();
    }
    return GuestSyscallResult::Error(EINVAL);
  }
  case kPtrace: {
    const int64_t request = static_cast<int64_t>(arguments[0]);
    const int64_t target_pid = static_cast<int64_t>(arguments[1]);
    const uint32_t self_pid =
        process_virtual_pid_ != 0 ? process_virtual_pid_
                                  : static_cast<uint32_t>(::getpid());
#if defined(__ANDROID__)
    static std::atomic<int> ptrace_logs{0};
    if (ptrace_logs.fetch_add(1) < 24) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmPtrace",
                          "tid=%u host=%d self_pid=%u req=%lld pid=%lld addr=%llx data=%llx traced=%d",
                          thread != nullptr ? thread->tid() : 0u,
                          static_cast<int>(::getpid()), self_pid,
                          (long long)request, (long long)target_pid,
                          (unsigned long long)arguments[2],
                          (unsigned long long)arguments[3],
                          ptrace_self_traced_ ? 1 : 0);
    }
#endif
    constexpr int64_t kPtraceTraceme = 0;
    constexpr int64_t kPtracePeekText = 2;
    constexpr int64_t kPtraceCont = 7;
    constexpr int64_t kPtraceDetach = 17;
    constexpr int64_t kPtraceAttach = 16;
    constexpr int64_t kPtraceInterrupt = 0x4207;
    constexpr int64_t kPtraceSetOptions = 0x4200;
    constexpr int64_t kPtraceSeize = 0x4206;
    if (request == kPtraceTraceme) {
      // 普通应用域在 SELinux 下无法让 zygote 父进程跟踪自己，真实设备返回 EPERM。
      if (ptrace_self_traced_) return GuestSyscallResult::Error(EPERM);
      return GuestSyscallResult::Error(EPERM);
    }
    if (request == kPtraceDetach) {
      if (ptrace_self_traced_) {
        ptrace_self_traced_ = false;
        return GuestSyscallResult::Ok(0);
      }
      const uint32_t child = static_cast<uint32_t>(target_pid);
      if (ptrace_attached_children_.erase(child) != 0) {
        return GuestSyscallResult::Ok(0);
      }
      return GuestSyscallResult::Error(ESRCH);
    }
    if (request == kPtraceAttach || request == kPtraceSeize) {
      if (target_pid == static_cast<int64_t>(self_pid) ||
          target_pid == static_cast<int64_t>(::getpid()) ||
          target_pid <= 0) {
        return GuestSyscallResult::Error(EPERM);
      }
      // 与真实 Android 上普通应用域的行为保持一致：SELinux 禁止应用域
      // ptrace 其它进程（即使是自己 fork 的子进程），内核返回 EPERM。
      // 若伪造成成功，探测逻辑会进入“已被跟踪”分支并稍后终止自身。
      return GuestSyscallResult::Error(EPERM);
    }
    if (request == kPtraceCont || request == kPtraceInterrupt ||
        request == kPtraceSetOptions) {
      if (ptrace_attached_children_.count(static_cast<uint32_t>(target_pid)) != 0) {
        return GuestSyscallResult::Ok(0);
      }
      return GuestSyscallResult::Error(ESRCH);
    }
    if (request == kPtracePeekText &&
        ptrace_attached_children_.count(static_cast<uint32_t>(target_pid)) != 0) {
      return GuestSyscallResult::Ok(0);
    }
    // Other requests operate on a tracee owned by the caller. Attached guest
    // children have no inspectable host memory window; report no such tracee.
    return GuestSyscallResult::Error(ESRCH);
  }
  case kNewfstatat:
    return StatAt(arguments);
  case kStatx:
    return Statx(arguments);
  case kMmap:
    return Mmap(arguments);
  case kMunmap:
    return Munmap(arguments[0], arguments[1]);
  case kMremap:
    return Mremap(arguments);
  case kMprotect: {
    return Mprotect(arguments[0], arguments[1], static_cast<int>(arguments[2]));
  }
  case kMsync:
    return Msync(arguments[0], arguments[1], static_cast<int>(arguments[2]));
  case kFcntl:
    return Fcntl(arguments[0], static_cast<int>(arguments[1]), arguments[2]);
  case kDup:
    return Dup(arguments[0]);
  case kDup3:
    return Dup3(arguments[0], arguments[1], static_cast<int>(arguments[2]));
  case kPipe2:
    return Pipe2(arguments[0], static_cast<int>(arguments[1]));
  case kSocket:
    return Socket(static_cast<int>(arguments[0]),
                  static_cast<int>(arguments[1]),
                  static_cast<int>(arguments[2]));
  case kSocketPair:
    return SocketPair(arguments[3], static_cast<int>(arguments[0]),
                      static_cast<int>(arguments[1]),
                      static_cast<int>(arguments[2]));
  case kBind:
    return Bind(arguments[0], arguments[1], arguments[2]);
  case kListen:
    return Listen(arguments[0], static_cast<int>(arguments[1]));
  case kAccept:
    return Accept(arguments[0], arguments[1], arguments[2], false);
  case kAccept4:
    return Accept(arguments[0], arguments[1], arguments[2], false,
                  static_cast<int>(arguments[3]));
  case kSendmsg:
    return SendMsg(arguments[0], arguments[1],
                   static_cast<int>(arguments[2]));
  case kRecvmsg:
    return RecvMsg(arguments[0], arguments[1],
                   static_cast<int>(arguments[2]));
  case kSendmmsg:
    return SendMmsg(arguments[0], arguments[1], arguments[2],
                    static_cast<int>(arguments[3]));
  case kRecvmmsg:
    return RecvMmsg(arguments[0], arguments[1], arguments[2],
                    static_cast<int>(arguments[3]), arguments[4]);
  case kConnect:
    return Connect(arguments[0], arguments[1], arguments[2]);
  case kGetsockname:
    return SocketName(arguments[0], arguments[1], arguments[2], false);
  case kGetpeername:
    return SocketName(arguments[0], arguments[1], arguments[2], true);
  case kSendto:
    return SendTo(arguments[0], arguments[1], arguments[2],
                  static_cast<int>(arguments[3]), arguments[4], arguments[5],
                  false);
  case kRecvfrom:
    return SendTo(arguments[0], arguments[1], arguments[2],
                  static_cast<int>(arguments[3]), arguments[4], arguments[5],
                  true);
  case kSetsockopt:
    return SetSockOpt(arguments[0], static_cast<int>(arguments[1]),
                      static_cast<int>(arguments[2]), arguments[3],
                      arguments[4], false);
  case kGetsockopt:
    return SetSockOpt(arguments[0], static_cast<int>(arguments[1]),
                      static_cast<int>(arguments[2]), arguments[3],
                      arguments[4], true);
  case kShutdown:
    return Shutdown(arguments[0], static_cast<int>(arguments[1]));
  case kClockGettime:
    return ClockGettime(static_cast<int>(arguments[0]), arguments[1]);
  case kGetrandom:
    return Getrandom(arguments[0], arguments[1]);
  case kClockGetres:
    return ClockGetres(static_cast<int>(arguments[0]), arguments[1]);
  case kClockNanosleep:
    return ClockNanosleep(static_cast<int>(arguments[0]),
                          static_cast<int>(arguments[1]), arguments[2],
                          arguments[3], thread);
  case kSchedSetAffinity:
    return SchedSetAffinity(arguments[0], arguments[1], arguments[2]);
  case kSchedGetAffinity:
    return SchedGetAffinity(arguments[0], arguments[1], arguments[2]);
  case kGetcpu:
    return Getcpu(arguments[0], arguments[1]);
  case kMemfdCreate:
    return MemfdCreate(arguments[0], static_cast<int>(arguments[1]));
  case kFaccessAt:
    return FaccessAt(arguments);
  case kFaccessAt2:
    return FaccessAt(arguments);
  case kCloseRange:
    return CloseRange(arguments[0], arguments[1],
                      static_cast<uint32_t>(arguments[2]));
  case kReadlinkAt:
    return ReadlinkAt(arguments);
  case kFtruncate:
    return Ftruncate(arguments[0], arguments[1]);
  case kFallocate:
    return Fallocate(arguments[0], static_cast<int>(arguments[1]),
                     arguments[2], arguments[3]);
  case kFadvise64:
    return Fadvise(arguments[0], arguments[1], arguments[2],
                   static_cast<int>(arguments[3]));
  case kReadahead:
    return Readahead(arguments[0], arguments[1], arguments[2]);
  case kMkdirAt: {
    const ResolvedPath resolved =
        ResolvePath(arguments[0], ReadString(arguments[1]), false, true);
    if (resolved.error != 0) {
      return GuestSyscallResult::Error(resolved.error);
    }
    if (::mkdirat(AT_FDCWD, resolved.host_path.c_str(),
                  static_cast<mode_t>(arguments[2])) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    const mode_t guest_mode =
        static_cast<mode_t>(arguments[2] & ~process_umask_);
    if (::chmod(resolved.host_path.c_str(), guest_mode) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    return GuestSyscallResult::Ok();
  }
  case kUnlinkAt: {
    const ResolvedPath resolved =
        ResolvePath(arguments[0], ReadString(arguments[1]), false, true);
    if (resolved.error != 0) {
      return GuestSyscallResult::Error(resolved.error);
    }
    const bool directory = (arguments[2] & kLinuxAtRemoveDir) != 0;
    return ::unlinkat(AT_FDCWD, resolved.host_path.c_str(),
                      directory ? AT_REMOVEDIR : 0) == 0
               ? GuestSyscallResult::Ok()
               : GuestSyscallResult::Error(errno);
  }
  case kSymlinkAt:
    return SymlinkAt(arguments);
  case kLinkAt:
    return LinkAt(arguments);
  case kFchmodAt:
    return FchmodAt(arguments, false);
  case kFchmodAt2:
    return FchmodAt(arguments, true);
  case kFchownAt:
    return FchownAt(arguments);
  case kRenameAt:
    return RenameAt(arguments, false);
  case kRenameAt2:
    return RenameAt(arguments, true);
  case kGetcwd: {
    const uint64_t capacity = arguments[1];
    if (path_guest_cwd_.size() + 1 > capacity || capacity > (1u << 20) ||
        !address_space_.IsWritable(arguments[0], path_guest_cwd_.size() + 1)) {
      return GuestSyscallResult::Error(ERANGE);
    }
    if (!address_space_.Write(arguments[0], path_guest_cwd_.c_str(),
                              path_guest_cwd_.size() + 1)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    return GuestSyscallResult::Ok(arguments[0]);
  }
  case kFstatfs:
    return Fstatfs(arguments[0], arguments[1]);
  case kStatfs:
    return Statfs(arguments);
  case kUtimensat:
    return Utimensat(arguments);
  case kFsync:
    return Fsync(arguments[0], false);
  case kFdatasync:
    return Fsync(arguments[0], true);
  case kSync:
    ::sync();
    return GuestSyscallResult::Ok();
  case kCopyFileRange:
    return CopyFileRange(arguments[0], arguments[1], arguments[2],
                         arguments[3], arguments[4], arguments[5]);
  case kFutex:
    return DispatchFutex(arguments, cpu, thread);
  case kGetpid:
    return GuestSyscallResult::Ok(
        process_virtual_pid_ != 0 ? process_virtual_pid_
                                  : static_cast<uint32_t>(::getpid()));
  case kGetppid:
    return GuestSyscallResult::Ok(
        process_virtual_parent_pid_ != 0
            ? process_virtual_parent_pid_
            : static_cast<uint32_t>(::getppid()));
  case kGettid:
    return GuestSyscallResult::Ok(thread == nullptr ? 0 : thread->tid());
  case kSchedYield:
    ::sched_yield();
    return GuestSyscallResult::Ok();
  case kMadvise:
    return address_space_.Contains(arguments[0], arguments[1])
               ? GuestSyscallResult::Ok()
               : GuestSyscallResult::Error(EINVAL);
  case kExit:
  case kExitGroup: {
    GuestSyscallResult result = GuestSyscallResult::Ok(arguments[0]);
    result.terminate_thread = true;
    return result;
  }
  default:
#if defined(__ANDROID__)
    if (number < 200 && number != 0) {
      static std::atomic<uint64_t> seen{0};
      const uint64_t bit = number < 64 ? (uint64_t{1} << number) : 0;
      const uint64_t prev = bit ? seen.fetch_or(bit) : 0;
      if ((bit == 0 || (prev & bit) == 0) &&
          ::nestvm::runtime::VerboseDiagnosticsEnabled()) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmSem",
            "syscall ENOSYS num=%llu args=%llx,%llx,%llx,%llx,%llx,%llx",
            (unsigned long long)number,
            (unsigned long long)arguments[0], (unsigned long long)arguments[1],
            (unsigned long long)arguments[2], (unsigned long long)arguments[3],
            (unsigned long long)arguments[4], (unsigned long long)arguments[5]);
      }
    }
#endif
    return GuestSyscallResult::Error(ENOSYS);
  }
}

GuestSyscallResult
GuestSyscallDispatcher::DispatchFutex(const Arguments &arguments, A64Cpu &cpu,
                                      GuestThread *thread) {
  constexpr uint64_t kFutexPrivate = 128;
  constexpr uint64_t kFutexClockRealtime = 256;
  constexpr unsigned kFutexWait = 0;
  constexpr unsigned kFutexWake = 1;
  constexpr unsigned kFutexRequeue = 3;
  constexpr unsigned kFutexWakeOp = 5;
  constexpr unsigned kFutexWaitBitset = 9;
  constexpr unsigned kFutexWakeBitset = 10;
  const bool clock_realtime =
      (arguments[1] & kFutexClockRealtime) != 0;
  const unsigned operation = static_cast<unsigned>(
      arguments[1] & ~(kFutexPrivate | kFutexClockRealtime));
  if (operation == kFutexWait || operation == kFutexWaitBitset) {
    const uint32_t bitset = operation == kFutexWaitBitset
                                ? static_cast<uint32_t>(arguments[5])
                                : UINT32_MAX;
    if (bitset == 0) return GuestSyscallResult::Error(EINVAL);
    const uint64_t timeout = arguments[3];
    std::chrono::system_clock::time_point deadline =
        std::chrono::system_clock::time_point::max();
    if (timeout != 0) {
      uint64_t seconds_bits = 0;
      uint64_t nanoseconds_bits = 0;
      if (!address_space_.ReadU64(timeout, &seconds_bits) ||
          !address_space_.ReadU64(timeout + 8, &nanoseconds_bits)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      const int64_t seconds = static_cast<int64_t>(seconds_bits);
      const int64_t nanoseconds = static_cast<int64_t>(nanoseconds_bits);
      if (seconds < 0 || nanoseconds < 0 || nanoseconds >= 1000000000LL) {
        return GuestSyscallResult::Error(EINVAL);
      }
      const auto duration = std::chrono::seconds(seconds) +
                            std::chrono::nanoseconds(nanoseconds);
      if (operation == kFutexWait) {
        // Linux ABI：FUTEX_WAIT 的 timeout 是相对时间（默认单调时钟）。
        deadline = std::chrono::system_clock::now() +
                   std::chrono::duration_cast<std::chrono::system_clock::duration>(
                       duration);
      } else if (clock_realtime) {
        // FUTEX_WAIT_BITSET 是绝对时间；带 FUTEX_CLOCK_REALTIME 用实时钟。
        deadline = std::chrono::system_clock::time_point(
            std::chrono::duration_cast<std::chrono::system_clock::duration>(
                duration));
      } else {
        // 默认 CLOCK_MONOTONIC 绝对时间，换算成宿主 steady_clock 间隔。
        const auto target = std::chrono::steady_clock::time_point(
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                duration));
        const auto now = std::chrono::steady_clock::now();
        if (target <= now) {
          deadline = std::chrono::system_clock::now() -
                     std::chrono::seconds(1);
        } else {
          deadline =
              std::chrono::system_clock::now() +
              std::chrono::duration_cast<std::chrono::system_clock::duration>(
                  target - now);
        }
      }
    }
    const int status = threads_.FutexWait(
        arguments[0], static_cast<uint32_t>(arguments[2]), thread, deadline,
        timeout != 0, bitset);
    return status == 0 ? GuestSyscallResult::Ok()
                       : GuestSyscallResult::Error(status);
  }
  if (operation == kFutexWake || operation == kFutexWakeBitset) {
    const uint32_t bitset = operation == kFutexWakeBitset
                                ? static_cast<uint32_t>(arguments[5])
                                : UINT32_MAX;
    if (bitset == 0) return GuestSyscallResult::Error(EINVAL);
    return GuestSyscallResult::Ok(
        threads_.FutexWake(arguments[0], static_cast<unsigned>(arguments[2]),
                           bitset));
  }
  if (operation == kFutexRequeue) {
    return GuestSyscallResult::Ok(threads_.FutexRequeue(
        arguments[0], arguments[4], static_cast<unsigned>(arguments[2]),
        static_cast<unsigned>(arguments[3])));
  }
  if (operation == kFutexWakeOp) {
    return GuestSyscallResult::Ok(
        threads_.FutexWakeOp(arguments[0], static_cast<unsigned>(arguments[2]),
                             arguments[4], static_cast<unsigned>(arguments[3]),
                             static_cast<uint32_t>(arguments[5])));
  }
  return GuestSyscallResult::Error(ENOSYS);
}

GuestSyscallResult GuestSyscallDispatcher::ClockGettime(int clock_id,
                                                        uint64_t output) {
  if (!address_space_.IsWritable(output, 16)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  int64_t seconds = 0;
  int64_t nanoseconds = 0;
#if defined(__ANDROID__)
  {
    char pag_prop[8] = {0};
    static int dbg_n = 0;
    if (__system_property_get("debug.nestvm.paglog", pag_prop) > 0 && pag_prop[0] == '1' &&
        dbg_n++ < 200) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmClockDbg", "clock_gettime id=%d", clock_id);
    }
  }
#endif
  if (clock_id == 0) {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    seconds = std::chrono::duration_cast<std::chrono::seconds>(now).count();
    nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(
                      now - std::chrono::seconds(seconds))
                      .count();
  } else if (clock_id == 1 || clock_id == 4) {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    seconds = std::chrono::duration_cast<std::chrono::seconds>(now).count();
    nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(
                      now - std::chrono::seconds(seconds))
                      .count();
  } else if (clock_id == 2 || clock_id == 3) {
    // Linux CLOCK_PROCESS_CPUTIME_ID / CLOCK_THREAD_CPUTIME_ID：应用会拿它
    // 做运行耗时/反调试计时，缺失会直接触发异常分支。映射到宿主对应时钟。
    clockid_t host_id = clock_id == 2 ? CLOCK_PROCESS_CPUTIME_ID
                                      : CLOCK_THREAD_CPUTIME_ID;
    struct timespec ts {};
    if (::clock_gettime(host_id, &ts) != 0) {
      return GuestSyscallResult::Error(errno != 0 ? errno : EINVAL);
    }
    seconds = static_cast<int64_t>(ts.tv_sec);
    nanoseconds = static_cast<int64_t>(ts.tv_nsec);
  } else if (clock_id == 5 || clock_id == 6 || clock_id == 7) {
    const bool realtime = clock_id == 5;
    struct timespec ts {};
    if (::clock_gettime(realtime ? CLOCK_REALTIME : CLOCK_MONOTONIC, &ts) !=
        0) {
      return GuestSyscallResult::Error(errno != 0 ? errno : EINVAL);
    }
    seconds = static_cast<int64_t>(ts.tv_sec);
    nanoseconds = static_cast<int64_t>(ts.tv_nsec);
  } else {
    return GuestSyscallResult::Error(EINVAL);
  }
  address_space_.WriteU64(output, static_cast<uint64_t>(seconds));
  address_space_.WriteU64(output + 8, static_cast<uint64_t>(nanoseconds));
#if defined(__ANDROID__)
  {
    char pag_prop[8] = {0};
    if (__system_property_get("debug.nestvm.paglog", pag_prop) > 0 && pag_prop[0] == '1') {
      __android_log_print(ANDROID_LOG_INFO, "NestVmClockDbg", "clock_gettime ret id=%d sec=%lld ns=%lld",
                          clock_id, (long long)seconds, (long long)nanoseconds);
    }
  }
#endif
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::ClockGetres(int clock_id,
                                                       uint64_t output) {
  if (clock_id != 0 && clock_id != 1 && clock_id != 2 && clock_id != 3 &&
      clock_id != 4 && clock_id != 5 && clock_id != 6 && clock_id != 7) {
    return GuestSyscallResult::Error(EINVAL);
  }
  if (output != 0 && !address_space_.IsWritable(output, 16)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (output != 0) {
    int64_t seconds = 0;
    int64_t nanoseconds = 1;
    if (clock_id == 2 || clock_id == 3) {
      clockid_t host_id = clock_id == 2 ? CLOCK_PROCESS_CPUTIME_ID
                                        : CLOCK_THREAD_CPUTIME_ID;
      struct timespec ts {};
      if (::clock_gettime(host_id, &ts) == 0) {
        seconds = 0;
        nanoseconds = 1;
      }
    }
    address_space_.WriteU64(output, static_cast<uint64_t>(seconds));
    address_space_.WriteU64(output + 8, static_cast<uint64_t>(nanoseconds));
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::ClockNanosleep(
    int clock_id, int flags, uint64_t request, uint64_t remain,
    GuestThread *thread) {
  if (clock_id != 0 && clock_id != 1 && clock_id != 4) {
    return GuestSyscallResult::Error(EINVAL);
  }
  if ((flags & ~1) != 0) return GuestSyscallResult::Error(EINVAL);
  uint64_t seconds = 0;
  uint64_t nanoseconds = 0;
  if (!address_space_.ReadU64(request, &seconds) ||
      !address_space_.ReadU64(request + 8, &nanoseconds) ||
      nanoseconds >= 1000000000ULL ||
      seconds > static_cast<uint64_t>(INT64_MAX / 1000000000LL)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  if (remain != 0 && !address_space_.IsWritable(remain, 16)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const auto duration = std::chrono::seconds(static_cast<int64_t>(seconds)) +
                        std::chrono::nanoseconds(
                            static_cast<int64_t>(nanoseconds));
  auto deadline = std::chrono::steady_clock::now();
  if ((flags & 1) != 0) {
    // 绝对时间：换算成距当前时刻的相对量，再做可取消等待（不再直接睡死）。
    struct timespec now_ts {};
    if (::clock_gettime(clock_id, &now_ts) != 0) {
      return GuestSyscallResult::Error(EINVAL);
    }
    const int64_t req_ns = static_cast<int64_t>(seconds) * 1000000000LL +
                           static_cast<int64_t>(nanoseconds);
    const int64_t now_ns =
        static_cast<int64_t>(now_ts.tv_sec) * 1000000000LL + now_ts.tv_nsec;
    if (req_ns > now_ns) {
      deadline += std::chrono::nanoseconds(req_ns - now_ns);
    }
  } else {
    deadline += duration;
  }
  if (GuestSleepInterruptible(thread, deadline) != 0) {
    if (remain != 0) {
      auto rem = deadline - std::chrono::steady_clock::now();
      if (rem < std::chrono::steady_clock::duration::zero()) rem = {};
      const auto rem_ns =
          std::chrono::duration_cast<std::chrono::nanoseconds>(rem).count();
      address_space_.WriteU64(remain,
                              static_cast<uint64_t>(rem_ns / 1000000000LL));
      address_space_.WriteU64(remain + 8,
                              static_cast<uint64_t>(rem_ns % 1000000000LL));
    }
    return GuestSyscallResult::Error(EINTR);
  }
  if (remain != 0) {
    address_space_.WriteU64(remain, 0);
    address_space_.WriteU64(remain + 8, 0);
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::SchedSetAffinity(
    uint64_t pid, uint64_t size, uint64_t mask_address) {
  if (pid > static_cast<uint64_t>(INT32_MAX)) {
    return GuestSyscallResult::Error(ESRCH);
  }
  const uint32_t self =
      process_virtual_pid_ != 0 ? process_virtual_pid_
                                : static_cast<uint32_t>(::getpid());
  const uint32_t target =
      pid == 0 ? self : static_cast<uint32_t>(pid);
  if (target != self) return GuestSyscallResult::Error(ESRCH);
  if (size < sizeof(uint64_t) || size > 1024 ||
      !address_space_.IsReadable(mask_address, size)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  uint64_t bits = 0;
  address_space_.ReadU64(mask_address, &bits);
  if (bits == 0 || (bits & ~uint64_t{0xff}) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  for (uint64_t offset = sizeof(uint64_t); offset < size; ++offset) {
    uint8_t extra = 0;
    address_space_.ReadU8(mask_address + offset, &extra);
    if (extra != 0) return GuestSyscallResult::Error(EINVAL);
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::SchedGetAffinity(
    uint64_t pid, uint64_t size, uint64_t mask_address) {
  if (pid > static_cast<uint64_t>(INT32_MAX)) {
    return GuestSyscallResult::Error(ESRCH);
  }
  const uint32_t self =
      process_virtual_pid_ != 0 ? process_virtual_pid_
                                : static_cast<uint32_t>(::getpid());
  const uint32_t target =
      pid == 0 ? self : static_cast<uint32_t>(pid);
  if (target != self) return GuestSyscallResult::Error(ESRCH);
  if (size < sizeof(uint64_t) || size > 1024 ||
      !address_space_.IsWritable(mask_address, size)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  std::vector<uint8_t> mask(static_cast<size_t>(size), 0);
  mask[0] = 0xff;
  return address_space_.Write(mask_address, mask.data(), mask.size())
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(EFAULT);
}

GuestSyscallResult GuestSyscallDispatcher::Getcpu(uint64_t cpu_address,
                                                  uint64_t node_address) {
  if ((cpu_address != 0 &&
       !address_space_.IsWritable(cpu_address, sizeof(uint32_t))) ||
      (node_address != 0 &&
       !address_space_.IsWritable(node_address, sizeof(uint32_t)))) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (cpu_address != 0) address_space_.WriteU32(cpu_address, 0);
  if (node_address != 0) address_space_.WriteU32(node_address, 0);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Getrandom(uint64_t output,
                                                     uint64_t length) {
  if (length > SIZE_MAX || !address_space_.IsWritable(output, length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  std::vector<uint8_t> bytes(static_cast<size_t>(length));
  const int random_fd = ::open("/dev/urandom", O_RDONLY);
  if (random_fd < 0)
    return GuestSyscallResult::Error(errno);
  size_t consumed = 0;
  while (consumed < bytes.size()) {
    const ssize_t read_size =
        ::read(random_fd, bytes.data() + consumed, bytes.size() - consumed);
    if (read_size <= 0) {
      const int status = read_size == 0 ? EIO : errno;
      ::close(random_fd);
      return GuestSyscallResult::Error(status);
    }
    consumed += static_cast<size_t>(read_size);
  }
  ::close(random_fd);
  address_space_.Write(output, bytes.data(), bytes.size());
  return GuestSyscallResult::Ok(bytes.size());
}

} // namespace nestvm::nativevm
