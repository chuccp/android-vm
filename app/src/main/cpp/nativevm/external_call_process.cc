// External ABI dispatch: DispatchProcessFilesystem.
#include "nativevm/external_call.h"

#include <fts.h>
#if defined(__ANDROID__)
#include <android/log.h>
#endif


#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif
#include <cstring>

extern "C" void nestvm_mark_fork_child_logging_suppressed();

namespace {
// 内存优先：VM 进程本身就是宿主进程，guest fork() 若真 fork 会把整套 guest 堆、
// JIT 代码与 VM 结构带进子进程（实测 +1.3GB RSS / ~600MB PSS），且多线程 fork
// 只保留一个线程、继承的锁状态可能死锁。默认不 fork，返回 EAGAIN 让 guest 走
// 非 fork 分支；确需真 fork 的场景用 debug.nestvm.fork=1 打开。
bool RealForkEnabled() {
#if defined(__ANDROID__)
  char buf[PROP_VALUE_MAX] = {};
  return __system_property_get("debug.nestvm.fork", buf) > 0 &&
         std::strcmp(buf, "1") == 0;
#else
  return true;
#endif
}
}  // namespace

namespace nestvm::nativevm {
extern void NestVmDumpStepRingForDiag();
extern void NestVmDumpStepRingCodeForDiag(GuestAddressSpace* space);
extern void NestVmDumpStepInsnForDiag();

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
  if (name == "mktemp") {
    const uint64_t path_address = cpu.ReadX(0);
    const std::string guest_template = read_string(path_address);
    if (guest_template.size() < 6 ||
        guest_template.compare(guest_template.size() - 6, 6, "XXXXXX") !=
            0) {
      return finish(set_syscall_error(EINVAL));
    }
    std::string host_path;
    const int path_error = ResolveHostPath(kGuestAtFdcwd, guest_template,
                                           false, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    std::vector<char> buffer(host_path.begin(), host_path.end());
    buffer.push_back('\0');
    errno = 0;
    const int host_fd = ::mkstemp(buffer.data());
    if (host_fd < 0) {
      return finish(set_syscall_error(errno == 0 ? EIO : errno));
    }
    ::close(host_fd);
    ::unlink(buffer.data());
    const std::string generated_host(buffer.data());
    const std::string suffix =
        generated_host.substr(generated_host.size() - 6, 6);
    if (!address_space_.IsWritable(path_address + guest_template.size() - 6,
                                   6) ||
        !address_space_.Write(path_address + guest_template.size() - 6,
                              suffix.data(), 6)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(path_address));
  }
  if (name == "mkstemp") {
    const uint64_t path_address = cpu.ReadX(0);
    const std::string guest_template = read_string(path_address);
    if (guest_template.size() < 6 ||
        guest_template.compare(guest_template.size() - 6, 6, "XXXXXX") !=
            0) {
      return finish(set_syscall_error(EINVAL));
    }
    std::string host_path;
    const int path_error = ResolveHostPath(kGuestAtFdcwd, guest_template,
                                           false, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    std::vector<char> buffer(host_path.begin(), host_path.end());
    buffer.push_back('\0');
    errno = 0;
    const int host_fd = ::mkstemp(buffer.data());
    if (host_fd < 0) {
      return finish(set_syscall_error(errno == 0 ? EIO : errno));
    }
    const std::string generated_host(buffer.data());
    const std::string suffix =
        generated_host.substr(generated_host.size() - 6, 6);
    if (!address_space_.Write(
            path_address + guest_template.size() - 6, suffix.data(), 6)) {
      ::close(host_fd);
      return finish(set_syscall_error(EFAULT));
    }
    const std::string generated_guest =
        guest_template.substr(0, guest_template.size() - 6) + suffix;
    const uint64_t guest_fd =
        syscalls_->RegisterGuestFd(host_fd, true, generated_guest, 2);
    return finish(set_result(guest_fd));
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
  if (name == "rewinddir") {
    GuestDirectoryState *directory = guest_directory(cpu.ReadX(0));
    if (directory == nullptr) {
      set_syscall_error(EBADF);
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    if (directory->stream == nullptr) {
      directory->virtual_index = 0;
    } else {
      ::rewinddir(directory->stream);
    }
    return finish(set_result(0));
  }
  if (name == "readdir" || name == "readdir64") {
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
  if (name == "dirfd") {
    GuestDirectoryState *directory = guest_directory(cpu.ReadX(0));
    if (directory == nullptr) {
      set_syscall_error(EBADF);
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    if (directory->stream == nullptr) {
      set_syscall_error(ENOTSUP);
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    if (directory->guest_fd < 0) {
      const int host_fd = ::dirfd(directory->stream);
      const int duplicate = host_fd >= 0 ? ::dup(host_fd) : -1;
      if (duplicate < 0) {
        set_syscall_error(errno == 0 ? EBADF : errno);
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      }
      directory->guest_fd = static_cast<int>(
          syscalls_->RegisterGuestFd(duplicate, true, "", 0));
    }
    return finish(set_result(static_cast<uint64_t>(directory->guest_fd)));
  }
  if (name == "readdir_r") {
    GuestDirectoryState *directory = guest_directory(cpu.ReadX(0));
    const uint64_t entry = cpu.ReadX(1);
    const uint64_t result_address = cpu.ReadX(2);
    if (directory == nullptr) return finish(set_result(EBADF));
    if (entry == 0 || result_address == 0) return finish(set_result(EINVAL));
    dirent *value = nullptr;
    std::string virtual_name;
    uint64_t inode = 0;
    int64_t offset = 0;
    uint8_t type = 0;
    if (directory->stream == nullptr) {
      if (directory->virtual_index >= directory->virtual_names.size()) {
        address_space_.WriteU64(result_address, 0);
        return finish(set_result(0));
      }
      virtual_name = directory->virtual_names[directory->virtual_index++];
    } else {
      errno = 0;
      value = ::readdir(directory->stream);
      if (value == nullptr) {
        if (errno != 0) return finish(set_result(errno));
        address_space_.WriteU64(result_address, 0);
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
    constexpr uint64_t kGuestDirentSize = 280;
    const size_t name_length = std::min<size_t>(virtual_name.size(), 255);
    if (!address_space_.WriteU64(entry, inode) ||
        !address_space_.WriteU64(entry + 8, static_cast<uint64_t>(offset)) ||
        !address_space_.WriteU16(entry + 16,
                                 static_cast<uint16_t>(kGuestDirentSize)) ||
        !address_space_.WriteU8(entry + 18, type) ||
        !address_space_.Write(entry + 19, virtual_name.c_str(),
                              name_length + 1) ||
        !address_space_.WriteU64(result_address, entry)) {
      return finish(set_result(EFAULT));
    }
    return finish(set_result(0));
  }
  if (name == "scandir") {
    const std::string guest_path = read_string(cpu.ReadX(0));
    const uint64_t output_namelist = cpu.ReadX(1);
    const uint64_t filter = cpu.ReadX(2);
    const uint64_t comparator = cpu.ReadX(3);
    if (output_namelist == 0) return finish(set_syscall_error(EINVAL));
    std::string host_path;
    const int path_error = ResolveHostPath(kGuestAtFdcwd, guest_path, true,
                                           false, &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
    DIR *directory = ::opendir(host_path.c_str());
    if (directory == nullptr)
      return finish(set_syscall_error(errno == 0 ? ENOENT : errno));
    std::vector<uint64_t> entries;
    bool failed = false;
    for (;;) {
      errno = 0;
      ::dirent *value = ::readdir(directory);
      if (value == nullptr) {
        if (errno != 0) {
          failed = true;
        }
        break;
      }
      constexpr uint64_t kGuestDirentSize = 280;
      const uint64_t entry = AllocateGuest(kGuestDirentSize, 8, error);
      if (entry == 0) {
        failed = true;
        break;
      }
      const size_t name_length = std::min<size_t>(std::strlen(value->d_name), 255);
      const uint64_t inode = static_cast<uint64_t>(value->d_ino);
      const uint64_t offset = static_cast<uint64_t>(value->d_off);
      const uint8_t type =
#if defined(DT_UNKNOWN)
          value->d_type;
#else
          0;
#endif
      if (!address_space_.WriteU64(entry, inode) ||
          !address_space_.WriteU64(entry + 8, offset) ||
          !address_space_.WriteU16(entry + 16,
                                   static_cast<uint16_t>(kGuestDirentSize)) ||
          !address_space_.WriteU8(entry + 18, type) ||
          !address_space_.Write(entry + 19, value->d_name, name_length + 1)) {
        ReleaseGuestAllocation(entry);
        failed = true;
        break;
      }
      if (filter != 0) {
        A64CallResult filtered = cpu.CallNested(filter, {entry});
        if (!filtered.ok) {
          ReleaseGuestAllocation(entry);
          if (error != nullptr) {
            *error = "nativevm: scandir filter failed";
            if (!filtered.error.empty()) *error += ": " + filtered.error;
          }
          ::closedir(directory);
          for (uint64_t address : entries) ReleaseGuestAllocation(address);
          return finish(false);
        }
        if (filtered.value == 0) {
          ReleaseGuestAllocation(entry);
          continue;
        }
      }
      entries.push_back(entry);
    }
    ::closedir(directory);
    if (failed) {
      for (uint64_t address : entries) ReleaseGuestAllocation(address);
      return finish(set_syscall_error(EIO));
    }
    const uint64_t pointer_array =
        AllocateGuest((entries.size() + 1) * sizeof(uint64_t), 8, error);
    if (pointer_array == 0) {
      for (uint64_t address : entries) ReleaseGuestAllocation(address);
      return finish(set_syscall_error(ENOMEM));
    }
    for (size_t index = 0; index < entries.size(); ++index) {
      address_space_.WriteU64(pointer_array + index * 8, entries[index]);
    }
    address_space_.WriteU64(pointer_array + entries.size() * 8, 0);
    if (comparator != 0) {
      auto compare_entries = [&](uint64_t left_slot, uint64_t right_slot,
                                 int32_t *order) -> bool {
        A64CallResult compared =
            cpu.CallNested(comparator, {left_slot, right_slot});
        if (!compared.ok) {
          if (error != nullptr) {
            *error = "nativevm: scandir comparator failed";
            if (!compared.error.empty()) *error += ": " + compared.error;
          }
          return false;
        }
        *order = static_cast<int32_t>(static_cast<uint32_t>(compared.value));
        return true;
      };
      for (size_t end = entries.size(); end > 1; --end) {
        bool swapped = false;
        for (size_t index = 0; index + 1 < end; ++index) {
          const uint64_t left_slot = pointer_array + index * 8;
          const uint64_t right_slot = left_slot + 8;
          int32_t order = 0;
          if (!compare_entries(left_slot, right_slot, &order)) {
            for (uint64_t address : entries) ReleaseGuestAllocation(address);
            ReleaseGuestAllocation(pointer_array);
            return finish(false);
          }
          if (order > 0) {
            uint64_t left = 0;
            uint64_t right = 0;
            address_space_.ReadU64(left_slot, &left);
            address_space_.ReadU64(right_slot, &right);
            address_space_.WriteU64(left_slot, right);
            address_space_.WriteU64(right_slot, left);
            swapped = true;
          }
        }
        if (!swapped) break;
      }
    }
    if (!address_space_.WriteU64(output_namelist, pointer_array)) {
      ReleaseGuestAllocation(pointer_array);
      for (uint64_t address : entries) ReleaseGuestAllocation(address);
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(static_cast<uint64_t>(entries.size())));
  }
  if (name == "fts_open" || name == "fts_read" || name == "fts_close" ||
      name == "fts_set" || name == "fts_children") {
    struct GuestFtsState {
      FTS *host = nullptr;
      uint64_t handle = 0;
      uint64_t entry_buffer = 0;
      std::vector<std::pair<std::string, std::string>> roots;  // host -> guest
      FTSENT *last_host_entry = nullptr;
    };
    auto load_state = [&](uint64_t handle) -> GuestFtsState * {
      uint64_t raw = 0;
      if (handle == 0 || !address_space_.ReadU64(handle, &raw)) return nullptr;
      return reinterpret_cast<GuestFtsState *>(raw);
    };
    if (name == "fts_open") {
      const uint64_t argv_address = cpu.ReadX(0);
      const int options = static_cast<int>(cpu.ReadX(1));
      std::vector<std::string> guest_paths;
      std::vector<std::string> host_paths;
      for (uint64_t index = 0; index < 256; ++index) {
        uint64_t path_pointer = 0;
        if (!address_space_.ReadU64(argv_address + index * 8,
                                    &path_pointer) ||
            path_pointer == 0) {
          break;
        }
        std::string guest_path = read_string(path_pointer);
        std::string host_path;
        std::string resolved_guest;
        const int error_code = ResolveHostPath(kGuestAtFdcwd, guest_path,
                                               false, false, &host_path,
                                               &resolved_guest);
        if (error_code != 0) {
          // fts_open 对不存在路径通常仍成功，由 fts_read 报 FTS_NS；
          // 仅记录原始路径映射，交给宿主 fts 生成对应错误条目。
          host_path = guest_path;
          resolved_guest = guest_path;
        }
        guest_paths.push_back(resolved_guest.empty() ? guest_path
                                                      : resolved_guest);
        host_paths.push_back(host_path);
      }
      if (host_paths.empty()) {
        set_syscall_error(EINVAL);
        return finish(set_result(0));
      }
      std::vector<char *> host_argv;
      host_argv.reserve(host_paths.size() + 1);
      for (auto &value : host_paths) host_argv.push_back(value.data());
      host_argv.push_back(nullptr);
      errno = 0;
      FTS *host = ::fts_open(host_argv.data(), options | FTS_NOCHDIR, nullptr);
      if (host == nullptr) {
        set_syscall_error(errno == 0 ? EIO : errno);
        return finish(set_result(0));
      }
      const uint64_t handle = AllocateGuest(8, 8, error);
      const uint64_t entry_buffer = AllocateGuest(8192, 8, error);
      if (handle == 0 || entry_buffer == 0) {
        if (handle != 0) ReleaseGuestAllocation(handle);
        if (entry_buffer != 0) ReleaseGuestAllocation(entry_buffer);
        ::fts_close(host);
        set_syscall_error(ENOMEM);
        return finish(set_result(0));
      }
      auto *state = new GuestFtsState();
      state->host = host;
      state->handle = handle;
      state->entry_buffer = entry_buffer;
      for (size_t i = 0; i < host_paths.size() && i < guest_paths.size(); ++i) {
        state->roots.emplace_back(host_paths[i], guest_paths[i]);
      }
      if (!address_space_.WriteU64(handle,
                                   reinterpret_cast<uint64_t>(state))) {
        ReleaseGuestAllocation(handle);
        ReleaseGuestAllocation(entry_buffer);
        ::fts_close(host);
        delete state;
        set_syscall_error(EFAULT);
        return finish(set_result(0));
      }
      return finish(set_result(handle));
    }
    if (name == "fts_read") {
      GuestFtsState *state = load_state(cpu.ReadX(0));
      if (state == nullptr || state->host == nullptr) {
        set_syscall_error(EBADF);
        return finish(set_result(0));
      }
      errno = 0;
      FTSENT *entry = ::fts_read(state->host);
      if (entry == nullptr) {
        if (errno != 0) set_syscall_error(errno);
        return finish(set_result(0));
      }
      state->last_host_entry = entry;
      std::string host_path =
          entry->fts_path != nullptr ? std::string(entry->fts_path) : "";
      std::string guest_path = host_path;
      size_t best_match = 0;
      for (const auto &root : state->roots) {
        if (root.first.size() > best_match &&
            host_path.compare(0, root.first.size(), root.first) == 0) {
          best_match = root.first.size();
          guest_path = root.second + host_path.substr(root.first.size());
        }
      }
      std::string guest_name =
          entry->fts_name != nullptr ? std::string(entry->fts_name) : "";
      if (guest_name.empty() && !guest_path.empty()) {
        const size_t slash = guest_path.find_last_of('/');
        guest_name = slash == std::string::npos
                         ? guest_path
                         : guest_path.substr(slash + 1);
      }
      const size_t path_length = guest_path.size();
      const size_t name_length = guest_name.size();
      const size_t entry_size = 128 + path_length + 1 + name_length + 1 +
                                sizeof(struct stat);
      if (entry_size > 8192) {
        set_syscall_error(ENAMETOOLONG);
        return finish(set_result(0));
      }
      std::vector<uint8_t> raw(8192, 0);
      auto put64 = [&](size_t off, uint64_t value) {
        std::memcpy(raw.data() + off, &value, sizeof(value));
      };
      auto put32 = [&](size_t off, uint32_t value) {
        std::memcpy(raw.data() + off, &value, sizeof(value));
      };
      auto put16 = [&](size_t off, uint16_t value) {
        std::memcpy(raw.data() + off, &value, sizeof(value));
      };
      const uint64_t path_address = state->entry_buffer + 128;
      const uint64_t name_address = path_address + path_length + 1;
      const uint64_t stat_address = (name_address + name_length + 1 + 7) & ~7ULL;
      put64(24, static_cast<uint64_t>(static_cast<int64_t>(entry->fts_number)));
      put64(32, reinterpret_cast<uint64_t>(entry->fts_pointer));
      put64(40, path_address);
      put64(48, path_address);
      put32(56, static_cast<uint32_t>(entry->fts_errno));
      put32(60, static_cast<uint32_t>(entry->fts_symfd));
      put64(64, path_length);
      put64(72, name_length);
      put64(80, static_cast<uint64_t>(entry->fts_ino));
      put64(88, static_cast<uint64_t>(entry->fts_dev));
      put32(96, static_cast<uint32_t>(entry->fts_nlink));
      put16(100, static_cast<uint16_t>(entry->fts_level));
      put16(102, static_cast<uint16_t>(entry->fts_info));
      put16(104, static_cast<uint16_t>(entry->fts_flags));
      put16(106, static_cast<uint16_t>(entry->fts_instr));
      put64(112, entry->fts_statp != nullptr ? stat_address : 0);
      std::memcpy(raw.data() + (path_address - state->entry_buffer),
                  guest_path.c_str(), path_length + 1);
      std::memcpy(raw.data() + (name_address - state->entry_buffer),
                  guest_name.c_str(), name_length + 1);
      if (entry->fts_statp != nullptr) {
        std::memcpy(raw.data() + (stat_address - state->entry_buffer),
                    entry->fts_statp, sizeof(struct stat));
      }
      if (!address_space_.Write(state->entry_buffer, raw.data(), raw.size())) {
        set_syscall_error(EFAULT);
        return finish(set_result(0));
      }
      return finish(set_result(state->entry_buffer));
    }
    if (name == "fts_set") {
      GuestFtsState *state = load_state(cpu.ReadX(0));
      if (state == nullptr || state->host == nullptr) {
        set_syscall_error(EBADF);
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      }
      if (state->last_host_entry != nullptr) {
        ::fts_set(state->host, state->last_host_entry,
                  static_cast<int>(cpu.ReadX(2)));
      }
      return finish(set_result(0));
    }
    if (name == "fts_children") {
      GuestFtsState *state = load_state(cpu.ReadX(0));
      if (state == nullptr || state->host == nullptr) {
        set_syscall_error(EBADF);
        return finish(set_result(0));
      }
      return finish(set_result(0));
    }
    // fts_close
    GuestFtsState *state = load_state(cpu.ReadX(0));
    if (state == nullptr || state->host == nullptr) {
      set_syscall_error(EBADF);
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    errno = 0;
    const int closed = ::fts_close(state->host);
    const int saved_errno = errno;
    ReleaseGuestAllocation(state->entry_buffer);
    ReleaseGuestAllocation(state->handle);
    delete state;
    if (closed < 0) {
      set_syscall_error(saved_errno == 0 ? EIO : saved_errno);
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    return finish(set_result(0));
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
  if (name == "timer_create") {
    // POSIX 定时器仅用于 native 侧统计；分配单调句柄并回写 timer_t。
    static std::atomic<uint64_t> next_timer{1};
    const uint64_t timer_id = next_timer.fetch_add(1);
    const uint64_t out = cpu.ReadX(2);
    if (out != 0 && !address_space_.WriteU64(out, timer_id))
      return finish(set_negative_result(EFAULT));
    return finish(set_result(0));
  }
  if (name == "timer_settime") {
    const uint64_t old_value = cpu.ReadX(3);
    if (old_value != 0 && !address_space_.WriteU64(old_value, 0)) {
      return finish(set_negative_result(EFAULT));
    }
    return finish(set_result(0));
  }
  if (name == "timer_delete") {
    return finish(set_result(0));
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
    if (name == "connect") {
      number = syscall_numbers::kConnect;
    }
    if (name == "getsockname")
      number = syscall_numbers::kGetsockname;
    return finish(dispatch_syscall(number, arguments, true));
  }
  if (name == "clone") {
    const uint64_t callback = cpu.ReadX(0);
    const uint32_t flags = static_cast<uint32_t>(cpu.ReadX(2));
    const uint64_t callback_argument = cpu.ReadX(3);
    constexpr uint32_t kCloneVm = 0x00000100;
    constexpr uint32_t kCloneThread = 0x00010000;
    if (callback == 0 || (flags & (kCloneVm | kCloneThread)) != 0) {
      return finish(set_syscall_error(ENOSYS));
    }
    const uint32_t child_pid =
        child_pid_allocator_ != nullptr
            ? child_pid_allocator_(child_pid_allocator_ctx_)
            : ++next_fork_pid_;
    if (!RealForkEnabled()) {
      return finish(set_syscall_error(EAGAIN));
    }
    errno = 0;
    const pid_t pid = ::fork();
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmFork",
                        "fork child_guest=%u result=%d errno=%d parent_host=%d",
                        child_pid, static_cast<int>(pid), errno,
                        static_cast<int>(::getpid()));
#endif
    if (pid == 0) {
      nestvm_mark_fork_child_logging_suppressed();
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmFork",
                          "child enter guest_pid=%u host=%d", child_pid,
                          static_cast<int>(::getpid()));
#endif
      cpu.PrivatizeJitCodeAfterForkChild();
      owner.ResetMutexesAfterForkChild();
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
      signals_->SetForkedChild(true);
      syscalls_->SetForkedChild(true);
      A64CallResult called = cpu.CallNested(callback, {callback_argument});
      ::_exit(called.ok ? static_cast<int>(called.value & 0xff) : 127);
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
  if (name == "vfork") {
    // 不模拟共享地址空间的 vfork；libnesdk 等仅在极少数子进程路径使用。
    return finish(set_syscall_error(ENOSYS));
  }
  if (name == "fork") {
    const uint32_t child_pid =
        child_pid_allocator_ != nullptr
            ? child_pid_allocator_(child_pid_allocator_ctx_)
            : ++next_fork_pid_;
    if (!RealForkEnabled()) {
      return finish(set_syscall_error(EAGAIN));
    }
    errno = 0;
    const pid_t pid = ::fork();
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmFork",
                        "fork child_guest=%u result=%d errno=%d parent_host=%d",
                        child_pid, static_cast<int>(pid), errno,
                        static_cast<int>(::getpid()));
#endif
    if (pid == 0) {
      nestvm_mark_fork_child_logging_suppressed();
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmFork",
                          "child enter guest_pid=%u host=%d", child_pid,
                          static_cast<int>(::getpid()));
#endif
      cpu.PrivatizeJitCodeAfterForkChild();
      owner.ResetMutexesAfterForkChild();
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
      signals_->SetForkedChild(true);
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
  if (name == "execl" || name == "execlp") {
    // 仅崩溃转储子进程会走 exec 辅助路径；未处于 fork 子进程时无可用
    // guest 可执行映像，按 ENOSYS 失败。
    if (!forked_child_process_)
      return finish(set_negative_result(ENOSYS));
    return finish(set_negative_result(ENOSYS));
  }
  if (name == "execv" || name == "execve") {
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
  if (name == "sscanf" || name == "vsscanf") {
    std::string input;
    std::string format;
    std::string scan_error;
    if (!ReadGuestCString(address_space_, cpu.ReadX(0), 1u << 20, &input,
                          &scan_error) ||
        !ReadGuestCString(address_space_, cpu.ReadX(1), 1u << 20, &format,
                          &scan_error)) {
      if (error != nullptr) *error = scan_error;
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    GuestVarargReader arguments =
        name == "sscanf"
            ? GuestVarargReader::FromRegisters(cpu, address_space_, 2)
            : GuestVarargReader::FromVaList(cpu, address_space_, cpu.ReadX(2));
    if (!arguments.error().empty()) {
      if (error != nullptr) *error = arguments.error();
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    GuestScanOutput scanned = ScanGuestString(arguments, input, format);
    if (!scanned.ok) {
      if (error != nullptr && !scanned.error.empty()) *error = scanned.error;
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    return finish(set_result(static_cast<uint64_t>(scanned.result)));
  }
  if (name == "swprintf")
    return finish(set_result(0));
  if (name == "atof") {
    const std::string text = read_string(cpu.ReadX(0));
    cpu.SetDoubleReturn(std::strtod(text.c_str(), nullptr));
    return finish(true);
  }
  if (name == "alphasort") {
    uint64_t left_entry = 0;
    uint64_t right_entry = 0;
    if (!address_space_.ReadU64(cpu.ReadX(0), &left_entry) ||
        !address_space_.ReadU64(cpu.ReadX(1), &right_entry)) {
      return finish(set_syscall_error(EFAULT));
    }
    auto dirent_name = [&](uint64_t entry) {
      std::string value;
      for (size_t i = 0; i < 256; ++i) {
        uint8_t c = 0;
        if (!address_space_.Read(entry + 19 + i, &c, 1) || c == 0) break;
        value.push_back(static_cast<char>(c));
      }
      return value;
    };
    const int cmp = dirent_name(left_entry).compare(dirent_name(right_entry));
    return finish(set_result(static_cast<uint64_t>(static_cast<int64_t>(cmp))));
  }
  if (name == "getrusage") {
    struct rusage host {};
    if (::getrusage(static_cast<int>(cpu.ReadX(0)), &host) != 0) {
      return finish(set_syscall_error(errno));
    }
    const uint64_t output = cpu.ReadX(1);
    uint8_t usage[144] = {};
    auto put64 = [&](size_t offset, uint64_t value) {
      std::memcpy(usage + offset, &value, sizeof(value));
    };
    put64(0, static_cast<uint64_t>(host.ru_utime.tv_sec));
    put64(8, static_cast<uint64_t>(host.ru_utime.tv_usec));
    put64(16, static_cast<uint64_t>(host.ru_stime.tv_sec));
    put64(24, static_cast<uint64_t>(host.ru_stime.tv_usec));
#if defined(__APPLE__)
    put64(32, static_cast<uint64_t>(host.ru_maxrss) / 1024);
#else
    put64(32, static_cast<uint64_t>(host.ru_maxrss));
#endif
    put64(64, static_cast<uint64_t>(host.ru_minflt));
    put64(72, static_cast<uint64_t>(host.ru_majflt));
    put64(80, static_cast<uint64_t>(host.ru_nswap));
    put64(88, static_cast<uint64_t>(host.ru_inblock));
    put64(96, static_cast<uint64_t>(host.ru_oublock));
    put64(104, static_cast<uint64_t>(host.ru_msgsnd));
    put64(112, static_cast<uint64_t>(host.ru_msgrcv));
    put64(120, static_cast<uint64_t>(host.ru_nsignals));
    put64(128, static_cast<uint64_t>(host.ru_nvcsw));
    put64(136, static_cast<uint64_t>(host.ru_nivcsw));
    if (!address_space_.Write(output, usage, sizeof(usage))) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(0));
  }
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
  if (name == "ffs") {
    const uint32_t value = static_cast<uint32_t>(cpu.ReadX(0));
    const int index = value == 0 ? 0 : (__builtin_ctz(value) + 1);
    return finish(set_result(static_cast<uint64_t>(static_cast<int64_t>(index))));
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
    // C 标准：n == 0 时 wmemchr 直接返回空指针、wmemcmp 返回 0，且不要求
    // 起始指针可解引用（空 vector/空 wstring 的 data() 为 null 很常见）。
    if (count == 0) return finish(set_result(0));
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
    {
      const uint64_t cpc = cpu.context().pc;
      const uint64_t clr = cpu.ReadX(30);
      const uint64_t cx29 = cpu.ReadX(29);
      const uint64_t ctpidr = cpu.context().tpidr_el0;
      uint64_t cguard = 0, csaved = 0, cslot2 = 0;
      address_space_.ReadU64(ctpidr + 0x28, &cguard);
      address_space_.ReadU64(cx29 - 8, &csaved);
      address_space_.ReadU64(cx29 - 0x58, &cslot2);
      __android_log_print(ANDROID_LOG_ERROR, "NestVmCanary",
                          "tid=%u pc=0x%llx[%s] lr=0x%llx[%s] x29=0x%llx tpidr=0x%llx guard=0x%llx saved=0x%llx slot58=0x%llx",
                          static_cast<unsigned>(::gettid()),
                          (unsigned long long)cpc,
                          owner.FindModulePathAt(cpc).c_str(),
                          (unsigned long long)clr,
                          owner.FindModulePathAt(clr).c_str(),
                          (unsigned long long)cx29, (unsigned long long)ctpidr,
                          (unsigned long long)cguard, (unsigned long long)csaved,
                          (unsigned long long)cslot2);
    }
    // 诊断：区分「真实栈破坏」与「守卫值前后不一致」。
    // NDK/Bionic 代码的 canary 走 TPIDR_EL0+0x28（mrs + ldr），不是 __stack_chk_guard
    // 全局符号，所以两个来源都要打印：当前 TLS 守卫值、失败帧里保存的 canary 槽。
    auto hex = [](uint64_t value) {
      char text[24];
      std::snprintf(text, sizeof(text), "%llx",
                    static_cast<unsigned long long>(value));
      return std::string(text);
    };
    const uint64_t pc = cpu.context().pc;
    const uint64_t lr = cpu.ReadX(30);
    const uint64_t sp = cpu.context().sp;
    const uint64_t x29 = cpu.ReadX(29);
    const uint64_t tpidr = cpu.context().tpidr_el0;
    uint64_t tls_guard = 0;
    const bool has_tls_guard = address_space_.ReadU64(tpidr + 0x28, &tls_guard);
    uint64_t frame_canary = 0;
    const bool has_frame_canary =
        x29 >= 0x58 && address_space_.ReadU64(x29 - 0x58, &frame_canary);
    std::string detail = "stack canary failure pc=0x" + hex(pc) + " [" +
                         owner.FindModulePathAt(pc) + "] lr=0x" + hex(lr) +
                         " [" + owner.FindModulePathAt(lr) + "] sp=0x" +
                         hex(sp) + " x29=0x" + hex(x29) +
                         " stack_top=0x" + hex(cpu.context().stack_top);
    if (current_thread != nullptr) {
      const uint64_t base = current_thread->stack_base();
      detail += " stack_base=0x" + hex(base) + " stack_size=0x" +
                hex(current_thread->stack_size()) + " headroom=" +
                (sp >= base ? "0x" + hex(sp - base) : std::string("<underflow>"));
    }
    detail += " tpidr=0x" + hex(tpidr) + " tls_guard=" +
              (has_tls_guard ? "0x" + hex(tls_guard)
                             : std::string("<unreadable>")) +
              " frame_canary[x29-0x58]=" +
              (has_frame_canary ? "0x" + hex(frame_canary)
                                : std::string("<unreadable>"));
    // 失败帧里是否还留着当前守卫值：留着 = 守卫在函数进出之间变了（误报）；
    // 没有 = 帧里的 canary 槽真被写坏（真实栈破坏）。
    std::string hits;
    int hit_count = 0;
    for (int index = 0; index < 1024; ++index) {
      uint64_t word = 0;
      if (!address_space_.ReadU64(sp + static_cast<uint64_t>(index) * 8,
                                  &word)) {
        break;
      }
      if (has_tls_guard && word == tls_guard) {
        if (hit_count < 16) hits += " +" + std::to_string(index * 8);
        ++hit_count;
      }
    }
    detail += " tls_guard_hits=" + std::to_string(hit_count);
    if (!hits.empty()) detail += " at" + hits;
    for (int index = 0; index < 40; ++index) {
      uint64_t word = 0;
      if (!address_space_.ReadU64(sp + static_cast<uint64_t>(index) * 8,
                                  &word)) {
        break;
      }
      detail += "\n  [sp+" + std::to_string(index * 8) + "] 0x" + hex(word);
      const std::string module = owner.FindModulePathAt(word);
      if (!module.empty()) detail += " " + module;
    }
    EmitGuestLog(7, "GuestAbort", detail);
    {
      const A64ThreadContext& ctx = cpu.context();
      std::string regs;
      for (int i = 0; i < 31; ++i) {
        regs += " x" + std::to_string(i) + "=0x" + hex(cpu.ReadX(i));
      }
      regs += " sp=0x" + hex(ctx.sp) + " nzcv=0x" + hex(ctx.nzcv);
      EmitGuestLog(7, "GuestAbortRegs", regs);
      for (int k = -8; k < 8; ++k) {
        uint64_t word = 0;
        const uint64_t addr = x29 + static_cast<uint64_t>(k * 8);
        if (address_space_.ReadU64(addr, &word)) {
          std::string m = "[" + std::string(k < 0 ? "x29" : "x29+") +
                          std::to_string(k * 8) + "]=0x" + hex(word);
          const std::string module = owner.FindModulePathAt(word);
          if (!module.empty()) m += " " + module;
          EmitGuestLog(7, "GuestAbortFrame", m);
        }
      }
      NestVmDumpStepInsnForDiag();
    }
    return finish(raise_guest_abort());
  }

  return true;
}

} // namespace nestvm::nativevm
