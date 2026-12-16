// External ABI dispatch: DispatchSystemAndLogging.
#include "nativevm/external_call.h"

namespace dexvm::nativevm {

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
    std::vector<uint8_t> info(kSysinfoSize, 0);
    const long page_size = ::sysconf(_SC_PAGESIZE);
    const long physical_pages = ::sysconf(_SC_PHYS_PAGES);
    long available_pages = -1;
#if defined(_SC_AVPHYS_PAGES)
    available_pages = ::sysconf(_SC_AVPHYS_PAGES);
#endif
    const uint64_t unit = page_size > 0 ? static_cast<uint64_t>(page_size) : 1;
    struct timespec uptime {};
    ::clock_gettime(CLOCK_MONOTONIC, &uptime);
    uint64_t total =
        physical_pages > 0 ? static_cast<uint64_t>(physical_pages) * unit : 0;
    uint64_t available = available_pages > 0
                             ? static_cast<uint64_t>(available_pages) * unit
                             : total;
    uint16_t process_count = 1;
#if defined(__ANDROID__)
    struct ::sysinfo native_info {};
    if (::sysinfo(&native_info) == 0) {
      const uint64_t native_unit =
          native_info.mem_unit == 0 ? 1 : native_info.mem_unit;
      total = static_cast<uint64_t>(native_info.totalram) * native_unit;
      available = static_cast<uint64_t>(native_info.freeram) * native_unit;
      process_count = native_info.procs;
    }
#endif
    std::string meminfo;
    {
      const int fd = ::open("/proc/meminfo", O_RDONLY | O_CLOEXEC);
      if (fd >= 0) {
        std::array<char, 4096> buffer{};
        ssize_t count = 0;
        while ((count = ::read(fd, buffer.data(), buffer.size())) > 0) {
          meminfo.append(buffer.data(), static_cast<size_t>(count));
        }
        ::close(fd);
      }
    }
    std::istringstream lines(meminfo);
    std::string line;
    while (std::getline(lines, line)) {
      auto read_kib = [&](const char *key, uint64_t *output) {
        const std::string prefix = std::string(key) + ":";
        if (line.rfind(prefix, 0) != 0)
          return;
        std::istringstream input(line.substr(prefix.size()));
        uint64_t kib = 0;
        if (input >> kib)
          *output = kib * 1024;
      };
      read_kib("MemTotal", &total);
      read_kib("MemAvailable", &available);
    }
    const uint64_t uptime_seconds = static_cast<uint64_t>(uptime.tv_sec);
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
  if (name == "__android_log_write") {
    const std::string tag = read_string(cpu.ReadX(1));
    const std::string message = read_string(cpu.ReadX(2));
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
  if (name == "abort")
    return finish(raise_guest_abort());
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

} // namespace dexvm::nativevm
