// External ABI dispatch: DispatchProcessFilesystem.
#include "nativevm/external_call.h"

namespace dexvm::nativevm {

bool NativeRuntime::ExternalCallContext::DispatchProcessFilesystem(
    bool *handled) {
  *handled = false;
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
  auto wait_guest_child = [&](pid_t requested, int options, int *status,
                              uint32_t *guest_pid) {
    const bool group_wait = requested == 0 || requested < -1;
    const uint32_t requested_group =
        requested == 0
            ? process_virtual_group_id_
            : static_cast<uint32_t>(-static_cast<int64_t>(requested));
    const bool nonblocking = (options & WNOHANG) != 0;
    for (;;) {
      std::vector<std::pair<pid_t, uint32_t>> targets;
      {
        std::lock_guard<std::mutex> lock(process_children_mutex_);
        if (requested > 0) {
          auto mapped =
              guest_to_host_child_pid_.find(static_cast<uint32_t>(requested));
          if (mapped != guest_to_host_child_pid_.end()) {
            targets.emplace_back(mapped->second, mapped->first);
          }
        } else if (requested == -1) {
          targets.reserve(host_to_guest_child_pid_.size());
          for (const auto &entry : host_to_guest_child_pid_) {
            targets.emplace_back(entry.first, entry.second);
          }
        } else if (group_wait) {
          for (const auto &entry : host_to_guest_child_pid_) {
            auto group = guest_child_process_group_.find(entry.second);
            if (group != guest_child_process_group_.end() &&
                group->second == requested_group) {
              targets.emplace_back(entry.first, entry.second);
            }
          }
        }
      }
      if (targets.empty())
        return ECHILD;
      for (const auto &target : targets) {
        errno = 0;
        const pid_t result = ::waitpid(target.first, status, options | WNOHANG);
        if (result > 0) {
          const bool terminated = WIFEXITED(*status) || WIFSIGNALED(*status);
          {
            std::lock_guard<std::mutex> lock(process_children_mutex_);
            auto mapped = host_to_guest_child_pid_.find(result);
            if (mapped != host_to_guest_child_pid_.end()) {
              *guest_pid = mapped->second;
              if (terminated) {
                guest_to_host_child_pid_.erase(*guest_pid);
                host_to_guest_child_pid_.erase(mapped);
                guest_child_process_group_.erase(*guest_pid);
                guest_child_session_id_.erase(*guest_pid);
              }
            } else {
              *guest_pid = target.second;
            }
          }
          return 0;
        }
        if (result < 0 && errno == ECHILD) {
          std::lock_guard<std::mutex> lock(process_children_mutex_);
          guest_to_host_child_pid_.erase(target.second);
          host_to_guest_child_pid_.erase(target.first);
          guest_child_process_group_.erase(target.second);
          guest_child_session_id_.erase(target.second);
          continue;
        }
        if (result < 0 && errno != 0)
          return errno;
      }
      if (nonblocking) {
        *guest_pid = 0;
        return 0;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  };
  if (name == "_exit" || name == "exit") {
    if (forked_child_process_) {
      ::_exit(static_cast<int>(cpu.ReadX(0)));
    }
    cpu.RequestThreadExit(static_cast<uint32_t>(cpu.ReadX(0)));
    return finish(true);
  }
  if (name == "__assert2") {
    EmitGuestLog(7, "GuestAssert", read_string(cpu.ReadX(0)));
    return finish(raise_guest_abort());
  }
  if (name == "opendir") {
    std::string path = read_string(cpu.ReadX(0));
    // POSIX 目录尾斜杠等价：/proc/self/task/ 与 /proc/self/task 同义。
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    std::string host_path;
    bool virtual_directory = false;
    std::vector<std::string> virtual_names;
    if (path == "/proc/self/fd" || path == "/proc/thread-self/fd") {
      virtual_directory = true;
      virtual_names = {".", ".."};
      for (uint64_t fd : syscalls_->GuestFdNumbers()) {
        virtual_names.push_back(std::to_string(fd));
      }
    } else if (path.size() >= 5 && path.compare(0, 5, "/proc") == 0) {
      const uint32_t virtual_pid = process_virtual_pid_ != 0
                                       ? process_virtual_pid_
                                       : static_cast<uint32_t>(::getpid());
      char pid_buf[32];
      std::snprintf(pid_buf, sizeof(pid_buf), "/proc/%u/task", virtual_pid);
      const char *task_roots[3] = {"/proc/self/task", "/proc/thread-self/task", pid_buf};
      for (const char *task_root : task_roots) {
        const size_t root_len = std::strlen(task_root);
        const bool exact = path.size() == root_len &&
                           std::memcmp(path.data(), task_root, root_len) == 0;
        const bool child = !exact && path.size() > root_len + 1 &&
                           path[root_len] == '/' &&
                           std::memcmp(path.data(), task_root, root_len) == 0;
        if (!exact && !child) continue;
        if (exact) {
          virtual_directory = true;
          virtual_names = {".", ".."};
          std::vector<uint32_t> tids;
          for (GuestThread *task : threads_->SnapshotThreads()) {
            if (task != nullptr)
              tids.push_back(task->tid());
          }
          std::sort(tids.begin(), tids.end());
          for (uint32_t tid : tids) {
            virtual_names.push_back(std::to_string(tid));
          }
          break;
        }
        char *end = nullptr;
        const unsigned long tid =
            std::strtoul(path.c_str() + root_len + 1, &end, 10);
        if (end == nullptr || *end != '\0' || tid > UINT32_MAX ||
            threads_->Find(static_cast<uint32_t>(tid)) == nullptr) {
          set_syscall_error(ENOENT);
          return finish(set_result(0));
        }
        virtual_directory = true;
        virtual_names = {".", "..", "comm", "stat", "status"};
        break;
      }
    }
    if (!virtual_directory) {
      const int path_error =
          ResolveHostPath(kGuestAtFdcwd, path, true, false, &host_path);
      if (path_error != 0) {
        set_syscall_error(path_error);
        return finish(set_result(0));
      }
    }
    errno = 0;
    DIR *stream = virtual_directory ? nullptr : ::opendir(host_path.c_str());
    if (stream == nullptr && !virtual_directory) {
      set_syscall_error(errno == 0 ? EIO : errno);
      return finish(set_result(0));
    }
    const uint64_t handle = AllocateGuest(1, 8, error);
    const uint64_t entry_buffer = AllocateGuest(280, 8, error);
    if (handle == 0 || entry_buffer == 0) {
      if (handle != 0)
        ReleaseGuestAllocation(handle);
      if (entry_buffer != 0)
        ReleaseGuestAllocation(entry_buffer);
      ::closedir(stream);
      set_syscall_error(ENOMEM);
      return finish(set_result(0));
    }
    auto state = std::make_unique<GuestDirectoryState>();
    state->stream = stream;
    state->entry_buffer = entry_buffer;
    if (virtual_directory)
      state->virtual_names = std::move(virtual_names);
    {
      std::lock_guard<std::mutex> lock(file_mutex_);
      guest_directories_[handle] = std::move(state);
    }
    return finish(set_result(handle));
  }
  if (name == "readdir") {
    GuestDirectoryState *directory = guest_directory(cpu.ReadX(0));
    if (directory == nullptr) {
      set_syscall_error(EBADF);
      return finish(set_result(0));
    }
    dirent *value = nullptr;
    std::string virtual_name;
    uint64_t inode = 0;
    int64_t offset = 0;
    uint8_t type = 0;
    if (directory->stream == nullptr) {
      if (directory->virtual_index >= directory->virtual_names.size()) {
        return finish(set_result(0));
      }
      virtual_name = directory->virtual_names[directory->virtual_index++];
    } else {
      errno = 0;
      value = ::readdir(directory->stream);
      if (value == nullptr) {
        if (errno != 0)
          set_syscall_error(errno);
        return finish(set_result(0));
      }
      virtual_name = value->d_name;
      inode = static_cast<uint64_t>(value->d_ino);
#if defined(__ANDROID__) || defined(__linux__)
      offset = static_cast<int64_t>(value->d_off);
#endif
#if defined(DT_UNKNOWN)
      type = value->d_type;
#endif
    }
    const size_t name_length = std::min<size_t>(virtual_name.size(), 255);
    constexpr uint64_t kGuestDirentSize = 280;
    if (!address_space_.WriteU64(directory->entry_buffer, inode) ||
        !address_space_.WriteU64(directory->entry_buffer + 8,
                                 static_cast<uint64_t>(offset)) ||
        !address_space_.WriteU16(directory->entry_buffer + 16,
                                 static_cast<uint16_t>(kGuestDirentSize)) ||
        !address_space_.WriteU8(directory->entry_buffer + 18, type) ||
        !address_space_.Write(directory->entry_buffer + 19,
                              virtual_name.c_str(), name_length + 1)) {
      set_syscall_error(EFAULT);
      return finish(set_result(0));
    }
    return finish(set_result(directory->entry_buffer));
  }
  if (name == "closedir") {
    const uint64_t handle = cpu.ReadX(0);
    std::unique_ptr<GuestDirectoryState> directory;
    {
      std::lock_guard<std::mutex> lock(file_mutex_);
      auto entry = guest_directories_.find(handle);
      if (entry == guest_directories_.end()) {
        set_syscall_error(EBADF);
        return finish(set_result(UINT64_MAX));
      }
      directory = std::move(entry->second);
      guest_directories_.erase(entry);
    }
    const uint64_t entry_buffer = directory->entry_buffer;
    directory.reset();
    ReleaseGuestAllocation(entry_buffer);
    ReleaseGuestAllocation(handle);
    return finish(set_result(0));
  }
  if (name == "poll") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kPoll, arguments, true));
  }
  if (name == "ppoll") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kPpoll, arguments, true));
  }
  if (name == "select" || name == "pselect") {
    GuestSyscallResult selected =
        syscalls_->PSelect(cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2),
                           cpu.ReadX(3), cpu.ReadX(4), name == "pselect", 0);
    return finish(selected.error != 0 ? set_syscall_error(selected.error)
                                      : set_result(selected.value));
  }
  if (name == "epoll_create" || name == "epoll_create1") {
    const int flags =
        name == "epoll_create1" ? static_cast<int>(cpu.ReadX(0)) : 0;
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(flags), 0, 0, 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kEpollCreate1, arguments, true));
  }
  if (name == "eventfd" || name == "eventfd2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kEventFd2, arguments, true));
  }
  if (name == "timerfd_create") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kTimerFdCreate, arguments, true));
  }
  if (name == "timerfd_settime") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kTimerFdSettime, arguments, true));
  }
  if (name == "timerfd_gettime") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kTimerFdGettime, arguments, true));
  }
  if (name == "signalfd" || name == "signalfd4") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kSignalFd4, arguments, true));
  }
  if (name == "epoll_ctl") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < 4; ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kEpollCtl, arguments, true));
  }
  if (name == "epoll_wait" || name == "epoll_pwait") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kEpollPwait, arguments, true));
  }
  if (name == "epoll_pwait2") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kEpollPwait2, arguments, true));
  }
  if (name == "send" || name == "recv" || name == "sendto" ||
      name == "recvfrom" || name == "sendmsg" || name == "recvmsg" ||
      name == "sendmmsg" || name == "recvmmsg") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    const bool message = name == "sendmsg" || name == "recvmsg";
    const bool messages = name == "sendmmsg" || name == "recvmmsg";
    const bool receive = name == "recv" || name == "recvfrom" ||
                         name == "recvmsg" || name == "recvmmsg";
    if (name == "send" || name == "recv") {
      arguments[4] = 0;
      arguments[5] = 0;
    }
    if (message) {
      arguments[3] = 0;
      arguments[4] = 0;
      arguments[5] = 0;
    }
    const uint64_t number =
        messages ? (receive ? syscall_numbers::kRecvmmsg
                            : syscall_numbers::kSendmmsg)
        : message
            ? (receive ? syscall_numbers::kRecvmsg : syscall_numbers::kSendmsg)
            : (receive ? syscall_numbers::kRecvfrom : syscall_numbers::kSendto);
    return finish(dispatch_syscall(number, arguments, true));
  }
  if (name == "accept" || name == "accept4" || name == "bind" ||
      name == "connect" || name == "getsockname" || name == "listen") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    uint64_t number = 0;
    if (name == "bind")
      number = syscall_numbers::kBind;
    if (name == "listen")
      number = syscall_numbers::kListen;
    if (name == "accept")
      number = syscall_numbers::kAccept;
    if (name == "accept4")
      number = syscall_numbers::kAccept4;
    if (name == "connect")
      number = syscall_numbers::kConnect;
    if (name == "getsockname")
      number = syscall_numbers::kGetsockname;
    return finish(dispatch_syscall(number, arguments, true));
  }
  if (name == "fork") {
    const uint32_t child_pid =
        child_pid_allocator_ != nullptr
            ? child_pid_allocator_(child_pid_allocator_ctx_)
            : ++next_fork_pid_;
    errno = 0;
    const pid_t pid = ::fork();
    if (pid == 0) {
      forked_child_process_ = true;
      process_virtual_parent_pid_ = process_virtual_pid_ != 0
                                        ? process_virtual_pid_
                                        : static_cast<uint32_t>(::getppid());
      process_virtual_pid_ = child_pid;
      syscalls_->SetProcessIdentity(
          process_virtual_pid_, process_virtual_parent_pid_,
          process_virtual_uid_, process_virtual_group_id_,
          process_virtual_session_id_);
      signals_->SetProcessIdentity(process_virtual_pid_);
      syscalls_->SetForkedChild(true);
      return finish(set_result(0));
    } else if (pid > 0) {
      std::lock_guard<std::mutex> lock(process_children_mutex_);
      guest_to_host_child_pid_[child_pid] = pid;
      host_to_guest_child_pid_[pid] = child_pid;
      guest_child_process_group_[child_pid] = process_virtual_group_id_;
      guest_child_session_id_[child_pid] = process_virtual_session_id_;
    }
    return finish(pid < 0 ? set_syscall_error(errno == 0 ? EAGAIN : errno)
                          : set_result(static_cast<uint64_t>(child_pid)));
  }
  if (name == "waitpid") {
    const pid_t requested = static_cast<pid_t>(cpu.ReadX(0));
    int status = 0;
    uint32_t guest_result = 0;
    const int wait_error = wait_guest_child(
        requested, static_cast<int>(cpu.ReadX(2)), &status, &guest_result);
    if (wait_error != 0)
      return finish(set_syscall_error(wait_error));
    if (cpu.ReadX(1) != 0)
      address_space_.WriteU32(cpu.ReadX(1), status);
    return finish(set_result(static_cast<uint64_t>(guest_result)));
  }
  if (name == "wait") {
    int status = 0;
    uint32_t guest_result = 0;
    const int wait_error = wait_guest_child(-1, 0, &status, &guest_result);
    if (wait_error != 0)
      return finish(set_syscall_error(wait_error));
    if (cpu.ReadX(0) != 0)
      address_space_.WriteU32(cpu.ReadX(0), status);
    return finish(set_result(static_cast<uint64_t>(guest_result)));
  }
  if (name == "execv") {
    if (!forked_child_process_)
      return finish(set_negative_result(ENOSYS));
    const std::string executable = read_string(cpu.ReadX(0));
    std::vector<std::string> argv;
    const uint64_t argv_ptr = cpu.ReadX(1);
    if (argv_ptr != 0) {
      for (size_t i = 0; i < 64; ++i) {
        uint64_t string_ptr = 0;
        if (!address_space_.ReadU64(argv_ptr + i * 8, &string_ptr) ||
            string_ptr == 0) {
          break;
        }
        argv.push_back(read_string(string_ptr));
      }
    }
    const uint32_t uid = process_virtual_uid_ != 0
                             ? process_virtual_uid_
                             : static_cast<uint32_t>(::getuid());
    const uint32_t pid = process_virtual_pid_ != 0
                             ? process_virtual_pid_
                             : static_cast<uint32_t>(::getpid());
    std::string output;
    if (executable == "/system/bin/sh" || executable == "sh") {
      std::string command;
      for (size_t i = 0; i < argv.size(); ++i) {
        if (i == 3 && argv.size() >= 3) command = argv[3];
      }
      if (command.empty() && argv.size() >= 3) command = argv[2];
      output = "uid=" + std::to_string(uid) + "\n";
      output += "pid=" + std::to_string(pid) + "\n";
      output += "exe=/system/bin/sh\n";
      output += "cmdline=sh|-c|" + command + "\n";
      output += "Name:\tsh\n";
      output += "Tgid:\t" + std::to_string(pid) + "\n";
      output += "Pid:\t" + std::to_string(pid) + "\n";
      output += "PPid:\t0\n";
      output += "TracerPid:\t0\n";
      output += "Uid:\t" + std::to_string(uid) + "\t" +
                std::to_string(uid) + "\t" + std::to_string(uid) + "\t" +
                std::to_string(uid) + "\n";
      output += "Gid:\t" + std::to_string(uid) + "\t" +
                std::to_string(uid) + "\t" + std::to_string(uid) + "\t" +
                std::to_string(uid) + "\n";
      output += "Seccomp:\t2\nSeccomp_filters:\t1\n";
    } else if (executable == "/system/bin/getprop" ||
               executable == "getprop") {
      const std::string key = argv.size() >= 2 ? argv[1] : "";
      if (key == "ro.build.version.sdk" || key.empty())
        output = "35\n";
      else if (key == "ro.build.version.release")
        output = "15\n";
      else if (key == "ro.build.fingerprint")
        output = "google/sdk_gphone64_arm64/emu64a:15/AE3A.240806.043/12960925:userdebug/dev-keys\n";
      else
        output = "\n";
    } else if (executable == "/system/bin/logcat" || executable == "logcat") {
      const std::string package = process_package_name_.empty()
                                      ? std::string("com.coke.testapp")
                                      : process_package_name_;
      output = "I/ActivityTaskManager(  " + std::to_string(pid) +
               "): Displayed " + package + "/.MainActivity: +1ms\n";
    } else {
      output = "\n";
    }
    std::string alloc_error;
    const uint64_t buffer =
        AllocateGuest(output.size() + 1, 8, &alloc_error);
    if (buffer != 0 && address_space_.Write(buffer, output.data(),
                                            output.size())) {
      GuestSyscallDispatcher::Arguments args{
          static_cast<uint64_t>(STDOUT_FILENO), buffer, output.size(), 0, 0, 0};
      dispatch_syscall(syscall_numbers::kWrite, args, true);
      ReleaseGuestAllocation(buffer);
    }
    ::_exit(0);
  }
  if (name == "getrlimit") {
    constexpr uint64_t kRlimitNofile = 7;
    if (!address_space_.IsWritable(cpu.ReadX(1), 16)) {
      return finish(set_negative_result(EFAULT));
    }
    const uint64_t limit = cpu.ReadX(0) == kRlimitNofile ? 1024 : 0;
    address_space_.WriteU64(cpu.ReadX(1), limit);
    address_space_.WriteU64(cpu.ReadX(1) + 8, limit);
    return finish(set_result(0));
  }
  if (name == "getxattr") {
    const uint32_t uid = process_virtual_uid_ != 0
                             ? process_virtual_uid_
                             : static_cast<uint32_t>(::getuid());
    const std::string label = syscall_internal::GuestSelinuxLabel(uid);
    const size_t required = label.size() + 1;
    const uint64_t output = cpu.ReadX(2);
    const uint64_t capacity = cpu.ReadX(3);
    if (output == 0)
      return finish(set_result(required));
    if (capacity < required)
      return finish(set_syscall_error(ERANGE));
    if (!address_space_.IsWritable(output, required) ||
        !address_space_.Write(output, label.c_str(), required)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(required));
  }
  if (name == "ASharedMemory_create") {
    const GuestSyscallResult result =
        syscalls_->CreateAshmem(cpu.ReadX(0), cpu.ReadX(1));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "ASharedMemory_getSize") {
    const GuestSyscallResult result = syscalls_->AshmemGetSize(cpu.ReadX(0));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "ASharedMemory_setProt") {
    const GuestSyscallResult result =
        syscalls_->AshmemSetProt(cpu.ReadX(0), cpu.ReadX(1));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "realpath") {
    std::string host_path;
    std::string path;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, false,
                        &host_path, &path);
    if (path_error != 0 && path.rfind("/proc/", 0) != 0) {
      return finish(set_syscall_error(path_error));
    }
    if (cpu.ReadX(1) == 0) {
      return finish(set_result(AllocateGuestString(path, error)));
    }
    if (!address_space_.IsWritable(cpu.ReadX(1), path.size() + 1)) {
      return finish(set_syscall_error(EFAULT));
    }
    if (!address_space_.Write(cpu.ReadX(1), path.c_str(), path.size() + 1)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(cpu.ReadX(1)));
  }
  if (name == "statfs" || name == "statvfs") {
#if defined(__LP64__)
    const uint64_t output = cpu.ReadX(1);
    const size_t output_size =
        name == "statfs" ? sizeof(GuestStatFs) : sizeof(GuestStatVfs);
    if (!address_space_.IsWritable(output, output_size)) {
      return finish(set_syscall_error(EFAULT));
    }
    struct ::statvfs host {};
    const std::string guest_path = read_string(cpu.ReadX(0));
    std::string path;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, guest_path, true, false, &path);
    if (path_error != 0) {
      return finish(set_syscall_error(path_error));
    }
    errno = 0;
    if (::statvfs(path.c_str(), &host) != 0) {
      return finish(set_syscall_error(errno == 0 ? EIO : errno));
    }
    if (name == "statfs") {
      GuestStatFs info{};
      info.block_size = host.f_bsize;
      info.blocks = host.f_blocks;
      info.blocks_free = host.f_bfree;
      info.blocks_available = host.f_bavail;
      info.files = host.f_files;
      info.files_free = host.f_ffree;
      info.name_length = host.f_namemax;
      info.fragment_size = host.f_frsize;
      info.flags = host.f_flag;
      const uint64_t fsid = static_cast<uint64_t>(host.f_fsid);
      info.fsid[0] = static_cast<int32_t>(fsid);
      info.fsid[1] = static_cast<int32_t>(fsid >> 32);
      if (!address_space_.Write(output, &info, sizeof(info))) {
        return finish(set_syscall_error(EFAULT));
      }
    } else {
      GuestStatVfs info{};
      info.block_size = host.f_bsize;
      info.fragment_size = host.f_frsize;
      info.blocks = host.f_blocks;
      info.blocks_free = host.f_bfree;
      info.blocks_available = host.f_bavail;
      info.files = host.f_files;
      info.files_free = host.f_ffree;
      info.files_available = host.f_favail;
      info.fsid = static_cast<uint64_t>(host.f_fsid);
      info.flags = host.f_flag;
      info.name_max = host.f_namemax;
      if (!address_space_.Write(output, &info, sizeof(info))) {
        return finish(set_syscall_error(EFAULT));
      }
    }
    return finish(set_result(0));
#else
    return finish(set_syscall_error(ENOTSUP));
#endif
  }
  if (name == "sscanf" || name == "swprintf")
    return finish(set_result(0));
  if (name == "strtod" || name == "strtof" || name == "strtold") {
    const std::string text = read_string(cpu.ReadX(0));
    char *end = nullptr;
    const long double value = std::strtold(text.c_str(), &end);
    if (cpu.ReadX(1) != 0) {
      address_space_.WriteU64(cpu.ReadX(1),
                              cpu.ReadX(0) +
                                  static_cast<uint64_t>(end - text.c_str()));
    }
    if (name == "strtof")
      cpu.SetFloatReturn(static_cast<float>(value));
    else if (name == "strtod")
      cpu.SetDoubleReturn(static_cast<double>(value));
    else {
      long double out = value;
      std::memcpy(cpu.context().vector[0], &out, sizeof(out));
    }
    return finish(true);
  }
  if (name == "wcslen") {
    uint64_t length = 0;
    uint32_t value = 1;
    while (length < (1u << 20) &&
           address_space_.ReadU32(cpu.ReadX(0) + length * 4, &value) &&
           value != 0) {
      ++length;
    }
    return finish(set_result(length));
  }
  if (name == "wmemcmp" || name == "wmemchr") {
    const uint64_t count = cpu.ReadX(2);
    if (count > (1u << 20) ||
        !address_space_.IsReadable(cpu.ReadX(0), count * 4) ||
        (name == "wmemcmp" &&
         !address_space_.IsReadable(cpu.ReadX(1), count * 4))) {
      return finish(set_negative_result(EFAULT));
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
      return finish(
          set_result(static_cast<uint64_t>(static_cast<int64_t>(result))));
    }
    const uint32_t needle = static_cast<uint32_t>(cpu.ReadX(1));
    for (uint64_t index = 0; index < count; ++index) {
      uint32_t value = 0;
      address_space_.ReadU32(cpu.ReadX(0) + index * 4, &value);
      if (value == needle)
        return finish(set_result(cpu.ReadX(0) + index * 4));
    }
    return finish(set_result(0));
  }
  if (name == "wcstod" || name == "wcstof" || name == "wcstol" ||
      name == "wcstold" || name == "wcstoll" || name == "wcstoul" ||
      name == "wcstoull") {
    return finish(set_result(0));
  }
  if (name == "__stack_chk_fail") {
    EmitGuestLog(7, "GuestAbort", "stack canary failure");
    return finish(raise_guest_abort());
  }

  return true;
}

} // namespace dexvm::nativevm
