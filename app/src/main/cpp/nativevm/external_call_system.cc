// External ABI dispatch: DispatchSystemAndLogging.
#include "nativevm/external_call.h"

#include <condition_variable>
#include <mutex>
#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

namespace nestvm::nativevm {

int EmitGuestLog(int priority, const std::string &tag,
                 const std::string &message) {
#if defined(__ANDROID__)
  return __android_log_write(priority, tag.c_str(), message.c_str());
#else
  std::fprintf(stderr, "[guest:%d:%s] %s\n", priority, tag.c_str(),
               message.c_str());
  return static_cast<int>(
      std::min<size_t>(message.size(), static_cast<size_t>(INT_MAX)));
#endif
}

bool NativeRuntime::ExternalCallContext::DispatchSystemAndLogging(
    bool *handled) {
  *handled = false;
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
  if (name == "__cxa_pure_virtual") {
    EmitGuestLog(6, "libc++abi", "Pure virtual function called!");
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_ERROR, "NestVmAbortDiag",
                        "pure_virtual tid=%u pc=0x%llx[%s] lr=0x%llx[%s] sp=0x%llx",
                        static_cast<unsigned>(::gettid()),
                        (unsigned long long)cpu.context().pc,
                        owner.FindModulePathAt(cpu.context().pc).c_str(),
                        (unsigned long long)cpu.ReadX(30),
                        owner.FindModulePathAt(cpu.ReadX(30)).c_str(),
                        (unsigned long long)cpu.ReadX(31));
#endif
    return finish(raise_guest_abort());
  }
  if (name == "__cxa_guard_acquire" || name == "__cxa_guard_release" ||
      name == "__cxa_guard_abort") {
    // Itanium C++ ABI static-local guard：首字节 0=未初始化、1=已完成。
    // acquire 对未初始化守卫返回 1 并标记初始化中，其他线程等待
    // release/abort 后再决定是否初始化。
    static std::mutex guard_mutex;
    static std::condition_variable guard_condition;
    static std::set<uint64_t> guard_in_progress;
    const uint64_t guard = cpu.ReadX(0);
    if (name == "__cxa_guard_acquire") {
      std::unique_lock<std::mutex> lock(guard_mutex);
      guard_condition.wait(lock, [&] {
        return guard_in_progress.find(guard) == guard_in_progress.end();
      });
      uint8_t initialized = 0;
#if defined(__ANDROID__)
      {
        char pag_prop[8] = {0};
        if (__system_property_get("debug.nestvm.paglog", pag_prop) > 0 && pag_prop[0] == '1') {
          uint8_t dbg_byte = 0;
          address_space_.ReadU8(guard, &dbg_byte);
          static int dbg_ga = 0;
          if (dbg_ga++ < 200)
            __android_log_print(ANDROID_LOG_INFO, "NestVmGuardDbg", "acquire guard=0x%llx byte=%u",
                                (unsigned long long)guard, (unsigned)dbg_byte);
        }
      }
#endif
      if (!address_space_.ReadU8(guard, &initialized)) {
        if (error != nullptr) *error = "nativevm: __cxa_guard memory fault";
        return finish(false);
      }
      if (initialized != 0) return finish(set_result(0));
      guard_in_progress.insert(guard);
      return finish(set_result(1));
    }
    if (name == "__cxa_guard_release") {
#if defined(__ANDROID__)
      {
        char pag_prop[8] = {0};
        if (__system_property_get("debug.nestvm.paglog", pag_prop) > 0 && pag_prop[0] == '1') {
          static int dbg_gr = 0;
          if (dbg_gr++ < 200)
            __android_log_print(ANDROID_LOG_INFO, "NestVmGuardDbg", "release guard=0x%llx",
                                (unsigned long long)guard);
        }
      }
#endif
      if (!address_space_.WriteU8(guard, 1)) {
        if (error != nullptr) *error = "nativevm: __cxa_guard memory fault";
        return finish(false);
      }
      std::lock_guard<std::mutex> lock(guard_mutex);
      guard_in_progress.erase(guard);
      guard_condition.notify_all();
      return finish(set_result(0));
    }
    {
      std::lock_guard<std::mutex> lock(guard_mutex);
      guard_in_progress.erase(guard);
      guard_condition.notify_all();
    }
    return finish(set_result(0));
  }
  if (name == "_Znwm" || name == "_Znam" || name == "_ZnwmRKSt9nothrow_t" ||
      name == "_ZnamRKSt9nothrow_t") {
    const bool nothrow = name == "_ZnwmRKSt9nothrow_t" ||
                         name == "_ZnamRKSt9nothrow_t";
    const uint64_t address = owner.guest_heap_->Allocate(
        static_cast<size_t>(cpu.ReadX(0)), 16, nothrow ? nullptr : error);
    return finish(set_result(address));
  }
  if (name == "_ZnwmSt11align_val_t" || name == "_ZnamSt11align_val_t" ||
      name == "_ZnwmSt11align_val_tRKSt9nothrow_t" ||
      name == "_ZnamSt11align_val_tRKSt9nothrow_t") {
    const bool nothrow = name == "_ZnwmSt11align_val_tRKSt9nothrow_t" ||
                         name == "_ZnamSt11align_val_tRKSt9nothrow_t";
    size_t alignment = static_cast<size_t>(cpu.ReadX(1));
    if (alignment < 16) alignment = 16;
    const uint64_t address = owner.guest_heap_->Allocate(
        static_cast<size_t>(cpu.ReadX(0)), alignment,
        nothrow ? nullptr : error);
    return finish(set_result(address));
  }
  if (name == "_ZdlPv" || name == "_ZdaPv" || name == "_ZdlPvm" ||
      name == "_ZdaPvm" || name == "_ZdlPvSt11align_val_t" ||
      name == "_ZdaPvSt11align_val_t" || name == "_ZdlPvmSt11align_val_t" ||
      name == "_ZdaPvmSt11align_val_t") {
    owner.guest_heap_->Free(cpu.ReadX(0));
    return finish(set_result(0));
  }
  if (name == "__gxx_personality_v0") {
    return finish(set_result(0));
  }
  if (name == "__cxa_atexit") {
    const uint64_t routine = cpu.ReadX(0);
    if (routine == 0)
      return finish(set_result(0));
    cxa_finalizers_[cpu.ReadX(2)].emplace_back(routine, cpu.ReadX(1));
    return finish(set_result(0));
  }
  if (name == "__cxa_finalize") {
    const uint64_t module_handle = cpu.ReadX(0);
    std::vector<std::pair<uint64_t, uint64_t>> finalizers;
    if (module_handle == 0) {
      for (auto &entry : cxa_finalizers_) {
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
        return finish(false);
      }
    }
    return finish(set_result(0));
  }
  if (name == "__register_atfork" || name == "openlog" || name == "closelog") {
    return finish(set_result(0));
  }
  if (name == "getpid") {
    const uint32_t pid = process_virtual_pid_ != 0
                             ? process_virtual_pid_
                             : static_cast<uint32_t>(::getpid());
    return finish(set_result(static_cast<uint64_t>(pid)));
  }
  if (name == "getppid") {
    const uint32_t parent_pid = process_virtual_parent_pid_ != 0
                                    ? process_virtual_parent_pid_
                                    : static_cast<uint32_t>(::getppid());
    return finish(set_result(static_cast<uint64_t>(parent_pid)));
  }
  if (name == "getresuid") {
    const uint32_t id = process_virtual_uid_ != 0
                            ? process_virtual_uid_
                            : static_cast<uint32_t>(::getuid());
    if (!address_space_.WriteU32(cpu.ReadX(0), id) ||
        !address_space_.WriteU32(cpu.ReadX(1), id) ||
        !address_space_.WriteU32(cpu.ReadX(2), id)) {
      return finish(set_negative_result(EFAULT));
    }
    return finish(set_result(0));
  }
  if (name == "getresgid") {
    const uint32_t id = process_virtual_uid_ != 0
                            ? process_virtual_uid_
                            : static_cast<uint32_t>(::getgid());
    if (!address_space_.WriteU32(cpu.ReadX(0), id) ||
        !address_space_.WriteU32(cpu.ReadX(1), id) ||
        !address_space_.WriteU32(cpu.ReadX(2), id)) {
      return finish(set_negative_result(EFAULT));
    }
    return finish(set_result(0));
  }
  if (name == "getgroups") {
    const int32_t size = static_cast<int32_t>(cpu.ReadX(0));
    const uint32_t uid = process_virtual_uid_ != 0
                             ? process_virtual_uid_
                             : static_cast<uint32_t>(::getuid());
    const uint32_t virtual_groups[4] = {
        3003u, 9997u, uid + 10000u, uid + 40000u};
    if (size == 0) {
      return finish(set_result(4));
    }
    if (size < 0 || size < 4) {
      return finish(set_syscall_error(EINVAL));
    }
    const uint64_t address = cpu.ReadX(1);
    if (!address_space_.IsWritable(address, sizeof(virtual_groups))) {
      return finish(set_syscall_error(EFAULT));
    }
    for (size_t i = 0; i < 4; ++i) {
      if (!address_space_.WriteU32(
              address + static_cast<uint64_t>(i) * sizeof(uint32_t),
              virtual_groups[i])) {
        return finish(set_syscall_error(EFAULT));
      }
    }
    return finish(set_result(4));
  }
  if (name == "getsid") {
    const int32_t requested = static_cast<int32_t>(cpu.ReadX(0));
    const uint32_t self_pid = process_virtual_pid_ != 0
                                  ? process_virtual_pid_
                                  : static_cast<uint32_t>(::getpid());
    if (requested == 0 || static_cast<uint32_t>(requested) == self_pid) {
      return finish(set_result(process_virtual_session_id_));
    }
    if (requested > 0) {
      std::lock_guard<std::mutex> lock(process_children_mutex_);
      auto session =
          guest_child_session_id_.find(static_cast<uint32_t>(requested));
      if (session != guest_child_session_id_.end()) {
        return finish(set_result(session->second));
      }
    }
    return finish(set_syscall_error(ESRCH));
  }
  if (name == "getpgid") {
    const int32_t requested = static_cast<int32_t>(cpu.ReadX(0));
    const uint32_t self_pid = process_virtual_pid_ != 0
                                  ? process_virtual_pid_
                                  : static_cast<uint32_t>(::getpid());
    if (requested == 0 || static_cast<uint32_t>(requested) == self_pid) {
      return finish(set_result(process_virtual_group_id_));
    }
    if (requested > 0) {
      std::lock_guard<std::mutex> lock(process_children_mutex_);
      auto group =
          guest_child_process_group_.find(static_cast<uint32_t>(requested));
      if (group != guest_child_process_group_.end()) {
        return finish(set_result(group->second));
      }
    }
    return finish(set_syscall_error(ESRCH));
  }
  if (name == "getpgrp") {
    return finish(set_result(process_virtual_group_id_));
  }
  if (name == "setpgrp") {
    // bionic: int setpgrp(void) { return setpgid(0, 0); } —— 将进程组设为自身 pid。
    const uint32_t self_pid = process_virtual_pid_ != 0
                                  ? process_virtual_pid_
                                  : static_cast<uint32_t>(::getpid());
    process_virtual_group_id_ = self_pid;
    if (syscalls_ != nullptr) {
      syscalls_->SetProcessIdentity(
          process_virtual_pid_, process_virtual_parent_pid_,
          process_virtual_uid_, process_virtual_group_id_,
          process_virtual_session_id_);
    }
    return finish(set_result(0));
  }
  if (name == "setpgid") {
    const int32_t pid_arg = static_cast<int32_t>(cpu.ReadX(0));
    const int32_t group_arg = static_cast<int32_t>(cpu.ReadX(1));
    const uint32_t self_pid = process_virtual_pid_ != 0
                                  ? process_virtual_pid_
                                  : static_cast<uint32_t>(::getpid());
    const uint32_t target =
        pid_arg == 0 ? self_pid : static_cast<uint32_t>(pid_arg);
    const uint32_t group =
        group_arg == 0 ? target : static_cast<uint32_t>(group_arg);
    if (pid_arg < 0 || group_arg < 0 || target == 0 || group == 0 ||
        (group != target && group != process_virtual_group_id_)) {
      return finish(set_syscall_error(EINVAL));
    }
    if (target == self_pid) {
      process_virtual_group_id_ = group;
      syscalls_->SetProcessIdentity(
          process_virtual_pid_, process_virtual_parent_pid_,
          process_virtual_uid_, process_virtual_group_id_,
          process_virtual_session_id_);
      return finish(set_result(0));
    }
    std::lock_guard<std::mutex> lock(process_children_mutex_);
    auto child = guest_to_host_child_pid_.find(target);
    if (child == guest_to_host_child_pid_.end()) {
      return finish(set_syscall_error(ESRCH));
    }
    guest_child_process_group_[target] = group;
    return finish(set_result(0));
  }
  if (name == "sched_getaffinity") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kSchedGetAffinity, arguments, true));
  }
  if (name == "sched_getcpu") {
    return finish(set_result(0));
  }
  if (name == "sched_setaffinity") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kSchedSetAffinity, arguments, true));
  }
  if (name == "getcpu") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kGetcpu, arguments, true));
  }
  if (name == "clock_nanosleep") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    const GuestSyscallResult result = syscalls_->Dispatch(
        syscall_numbers::kClockNanosleep, arguments, cpu, threads_->Current());
    return finish(set_result(
        result.error == 0 ? 0 : static_cast<uint64_t>(result.error)));
  }
  if (name == "clock_getres") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kClockGetres, arguments, true));
  }
  if (name == "__sched_cpucount") {
    const uint64_t size = cpu.ReadX(0);
    if (size == 0 || size > 1024 ||
        !address_space_.IsReadable(cpu.ReadX(1), size)) {
      return finish(set_negative_result(EINVAL));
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
    return finish(set_result(count));
  }
  if (name == "__readlink_chk") {
    GuestSyscallDispatcher::Arguments arguments{static_cast<uint64_t>(-100),
                                                cpu.ReadX(0),
                                                cpu.ReadX(1),
                                                cpu.ReadX(2),
                                                0,
                                                0};
    return finish(
        dispatch_syscall(syscall_numbers::kReadlinkAt, arguments, true));
  }
  if (name == "sysinfo") {
    constexpr size_t kSysinfoSize = 112;
    if (!address_space_.IsWritable(cpu.ReadX(0), kSysinfoSize)) {
      return finish(set_negative_result(EFAULT));
    }
    struct timespec uptime {};
    ::clock_gettime(CLOCK_MONOTONIC, &uptime);
    const uint64_t uptime_seconds = static_cast<uint64_t>(uptime.tv_sec);
    const uint64_t total = 2531992ull * 1024ull;
    const uint64_t available = 215132ull * 1024ull;
    const uint16_t process_count = 1;
    if (!address_space_.WriteU64(cpu.ReadX(0), uptime_seconds) ||
        !address_space_.WriteU64(cpu.ReadX(0) + 32, total) ||
        !address_space_.WriteU64(cpu.ReadX(0) + 40, available) ||
        !address_space_.WriteU16(cpu.ReadX(0) + 80, process_count) ||
        !address_space_.WriteU32(cpu.ReadX(0) + 104, 1)) {
      return finish(set_negative_result(EFAULT));
    }
    return finish(set_result(0));
  }
  if (name == "getenv") {
    const std::string key = read_string(cpu.ReadX(0));
    uint64_t value_address = 0;
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      auto value = environment_.find(key);
      if (value == environment_.end())
        return finish(set_result(0));
      auto cached = environment_strings_.find(key);
      if (cached != environment_strings_.end()) {
        return finish(set_result(cached->second));
      }
    }
    std::string value;
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      value = environment_[key];
    }
    value_address = AllocateGuestString(value, error);
    if (value_address == 0)
      return finish(false);
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      environment_strings_[key] = value_address;
    }
    return finish(set_result(value_address));
  }
  if (name == "setenv") {
    const std::string key = read_string(cpu.ReadX(0));
    const std::string value = read_string(cpu.ReadX(1));
    if (key.empty() || key.find('=') != std::string::npos) {
      return finish(set_negative_result(EINVAL));
    }
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      if (cpu.ReadX(2) != 0 || environment_.find(key) == environment_.end()) {
        environment_[key] = value;
        environment_strings_.erase(key);
      }
    }
    if (!RebuildGuestEnvironment(error))
      return finish(false);
    return finish(set_result(0));
  }
  if (name == "unsetenv") {
    const std::string key = read_string(cpu.ReadX(0));
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      environment_.erase(key);
      environment_strings_.erase(key);
    }
    if (!RebuildGuestEnvironment(error))
      return finish(false);
    return finish(set_result(0));
  }
  if (name == "clearenv") {
    {
      std::lock_guard<std::mutex> lock(environment_mutex_);
      environment_.clear();
      environment_strings_.clear();
    }
    if (!RebuildGuestEnvironment(error))
      return finish(false);
    return finish(set_result(0));
  }
  if (name == "__android_log_print") {
    const std::string tag = read_string(cpu.ReadX(1));
    std::string message;
    if (!format_from_registers(cpu.ReadX(2), 3, &message))
      return finish(false);
    return finish(set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(0)), tag, message))));
  }
  if (name == "__libc_current_sigrtmax") {
    return finish(set_result(64));
  }
  if (name == "__libc_current_sigrtmin") {
    // Bionic reserves the lowest three RT signals for its own runtime, so
    // applications observe SIGRTMIN == 35 on arm64.
    return finish(set_result(35));
  }
  if (name == "pthread_atfork") {
    return finish(set_result(0));
  }
  if (name == "pthread_getcpuclockid") {
    if (cpu.ReadX(1) != 0) {
      if (!address_space_.IsWritable(cpu.ReadX(1), 4))
        return finish(set_negative_result(EFAULT));
      address_space_.WriteU32(cpu.ReadX(1), 3);  // CLOCK_THREAD_CPUTIME_ID
    }
    return finish(set_result(0));
  }
  if (name == "__android_log_write") {
    const std::string tag = read_string(cpu.ReadX(1));
    const uint64_t msg_ptr = cpu.ReadX(2);
    const std::string message = read_string(msg_ptr);
    return finish(set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(0)), tag, message))));
  }
  if (name == "__android_log_vprint") {
    const std::string tag = read_string(cpu.ReadX(1));
    std::string message;
    if (!format_from_va_list(cpu.ReadX(2), cpu.ReadX(3), &message)) {
      return finish(false);
    }
    return finish(set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(0)), tag, message))));
  }
  if (name == "__android_log_buf_print") {
    const std::string tag = read_string(cpu.ReadX(2));
    std::string message;
    if (!format_from_registers(cpu.ReadX(3), 4, &message))
      return finish(false);
    return finish(set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(1)), tag, message))));
  }
  if (name == "__android_log_buf_write") {
    const std::string tag = read_string(cpu.ReadX(2));
    const std::string message = read_string(cpu.ReadX(3));
    return finish(set_result(static_cast<uint64_t>(
        EmitGuestLog(static_cast<int>(cpu.ReadX(1)), tag, message))));
  }
  if (name == "__android_log_assert") {
    const std::string tag = read_string(cpu.ReadX(1));
    std::string message;
    if (!format_from_registers(cpu.ReadX(2), 3, &message))
      return finish(false);
    EmitGuestLog(7, tag, message);
    return finish(raise_guest_abort());
  }
  if (name == "android_set_abort_message") {
    EmitGuestLog(7, "GuestAbort", read_string(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "vsyslog") {
    const std::string format = read_string(cpu.ReadX(1));
    const int severity = static_cast<int>(cpu.ReadX(0)) & 0x7;
    const int android_priority = severity <= 3   ? 6
                                 : severity == 4 ? 5
                                 : severity < 7  ? 4
                                                 : 3;
    return finish(set_result(static_cast<uint64_t>(
        EmitGuestLog(android_priority, "GuestSyslog", format))));
  }
  if (name == "syslog") {
    std::string message;
    if (!format_from_registers(cpu.ReadX(1), 2, &message))
      return finish(false);
    const int severity = static_cast<int>(cpu.ReadX(0)) & 0x7;
    const int android_priority = severity <= 3   ? 6
                                 : severity == 4 ? 5
                                 : severity < 7  ? 4
                                                 : 3;
    return finish(set_result(static_cast<uint64_t>(
        EmitGuestLog(android_priority, "GuestSyslog", message))));
  }
  if (name == "abort") {
#if defined(__ANDROID__)
    const uint64_t apc = cpu.context().pc;
    const uint64_t alr = cpu.ReadX(30);
    const uint64_t dlr = cpu.context().direct_call_lr;
    const uint64_t dsp = cpu.context().direct_call_sp;
    __android_log_print(ANDROID_LOG_ERROR, "NestVmAbortDiag",
                        "abort tid=%u pc=0x%llx[%s] lr=0x%llx[%s] sp=0x%llx x0=0x%llx x1=0x%llx x2=0x%llx direct_lr=0x%llx[%s] direct_sp=0x%llx",
                        static_cast<unsigned>(::gettid()),
                        (unsigned long long)apc,
                        owner.FindModulePathAt(apc).c_str(),
                        (unsigned long long)alr,
                        owner.FindModulePathAt(alr).c_str(),
                        (unsigned long long)cpu.ReadX(31),
                        (unsigned long long)cpu.ReadX(0),
                        (unsigned long long)cpu.ReadX(1),
                        (unsigned long long)cpu.ReadX(2),
                        (unsigned long long)dlr,
                        owner.FindModulePathAt(dlr).c_str(),
                        (unsigned long long)dsp);
#endif
    return finish(raise_guest_abort());
  }
  if (name == "jni:GetEnv") {
    const uint64_t out = cpu.ReadX(1);
    const uint64_t env =
        current_thread == nullptr ? guest_jni_env_ : current_thread->jni_env();
    if (out == 0 || !address_space_.WriteU64(out, env)) {
      if (error != nullptr)
        *error = "nativevm: JNI GetEnv output fault";
      return finish(false);
    }
    return finish(set_result(0));
  }

  return true;
}

} // namespace nestvm::nativevm
