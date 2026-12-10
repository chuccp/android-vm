// External ABI dispatch: DispatchPlatformRuntime.
#include "nativevm/external_call.h"

namespace dexvm::nativevm {

bool NativeRuntime::ExternalCallContext::DispatchPlatformRuntime(
    bool *handled) {
  *handled = false;
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
  if (name == "getpagesize") {
    return finish(set_result(syscalls_->guest_page_size()));
  }
  if (name == "__cxa_thread_atexit_impl") {
    return finish(set_result(0));
  }
  if (name == "btowc") {
    const int value = static_cast<unsigned char>(cpu.ReadX(0));
    return finish(set_result(value == 0 ? WEOF : static_cast<uint64_t>(value)));
  }
  if (name == "wctob") {
    const wint_t value = static_cast<wint_t>(cpu.ReadX(0));
    return finish(
        set_result(value <= 0x7f ? value : static_cast<uint64_t>(EOF)));
  }
  if (name == "isatty") {
    const GuestSyscallResult result = syscalls_->IsTerminal(cpu.ReadX(0));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "chdir") {
    const int status = syscalls_->ChangeDirectory(read_string(cpu.ReadX(0)));
    return finish(status == 0 ? set_result(0) : set_syscall_error(status));
  }
  if (name == "fchmod") {
    const GuestSyscallResult result =
        syscalls_->FchmodFd(cpu.ReadX(0), static_cast<uint32_t>(cpu.ReadX(1)));
    return finish(result.error == 0 ? set_result(0)
                                    : set_syscall_error(result.error));
  }
  if (name == "chmod") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(set_negative_result(
        ::chmod(host_path.c_str(), static_cast<mode_t>(cpu.ReadX(1)))));
  }
  if (name == "chown" || name == "lchown") {
    const uint32_t uid = static_cast<uint32_t>(cpu.ReadX(1));
    const uint32_t gid = static_cast<uint32_t>(cpu.ReadX(2));
    const uint32_t current = process_virtual_uid_ != 0
                                 ? process_virtual_uid_
                                 : static_cast<uint32_t>(::getuid());
    if ((uid != UINT32_MAX && uid != current) ||
        (gid != UINT32_MAX && gid != current)) {
      return finish(set_syscall_error(EPERM));
    }
    std::string host_path;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)),
                        name == "chown", true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(set_result(0));
  }
  if (name == "fchown") {
    const uint32_t uid = static_cast<uint32_t>(cpu.ReadX(1));
    const uint32_t gid = static_cast<uint32_t>(cpu.ReadX(2));
    const uint32_t current = process_virtual_uid_ != 0
                                 ? process_virtual_uid_
                                 : static_cast<uint32_t>(::getuid());
    if ((uid != UINT32_MAX && uid != current) ||
        (gid != UINT32_MAX && gid != current)) {
      return finish(set_syscall_error(EPERM));
    }
    const GuestSyscallResult fd = syscalls_->ValidateFd(cpu.ReadX(0));
    if (fd.error != 0)
      return finish(set_syscall_error(fd.error));
    return finish(set_result(0));
  }
  if (name == "fchmodat" || name == "fchmodat2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kFchmodAt2, arguments, true));
  }
  if (name == "fchownat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kFchownAt, arguments, true));
  }
  if (name == "fstatfs" || name == "fstatfs64") {
    const GuestSyscallResult result =
        syscalls_->Fstatfs(cpu.ReadX(0), cpu.ReadX(1));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "fdopendir") {
    const GuestSyscallResult duplicate =
        syscalls_->DuplicateHostFd(cpu.ReadX(0));
    if (duplicate.error != 0) {
      return finish(set_syscall_error(duplicate.error));
    }
    errno = 0;
    DIR *stream = ::fdopendir(static_cast<int>(duplicate.value));
    if (stream == nullptr) {
      const int status = errno == 0 ? EIO : errno;
      ::close(static_cast<int>(duplicate.value));
      return finish(set_syscall_error(status));
    }
    GuestSyscallDispatcher::Arguments close_arguments{
        cpu.ReadX(0), 0, 0, 0, 0, 0};
    dispatch_syscall(syscall_numbers::kClose, close_arguments, true);
    const uint64_t handle = AllocateGuest(1, 8, error);
    const uint64_t entry_buffer = AllocateGuest(280, 8, error);
    if (handle == 0 || entry_buffer == 0) {
      if (handle != 0)
        ReleaseGuestAllocation(handle);
      if (entry_buffer != 0)
        ReleaseGuestAllocation(entry_buffer);
      ::closedir(stream);
      return finish(set_syscall_error(ENOMEM));
    }
    auto state = std::make_unique<GuestDirectoryState>();
    state->stream = stream;
    state->entry_buffer = entry_buffer;
    {
      std::lock_guard<std::mutex> lock(file_mutex_);
      guest_directories_[handle] = std::move(state);
    }
    return finish(set_result(handle));
  }
  if (name == "fseeko") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    const off_t result = ::lseek(file->fd, static_cast<off_t>(cpu.ReadX(1)),
                                 static_cast<int>(cpu.ReadX(2)));
    return finish(result < 0 ? set_syscall_error(errno) : set_result(0));
  }
  if (name == "ftello") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    const off_t result = ::lseek(file->fd, 0, SEEK_CUR);
    return finish(result < 0 ? set_syscall_error(errno)
                             : set_result(static_cast<uint64_t>(result)));
  }
  if (name == "fputwc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    if (file == nullptr || file->stream == nullptr) {
      return finish(set_result(WEOF));
    }
    return finish(
        set_result(::fputwc(static_cast<wchar_t>(cpu.ReadX(0)), file->stream)));
  }
  if (name == "getwc") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    return finish(set_result(file == nullptr || file->stream == nullptr
                                 ? WEOF
                                 : ::getwc(file->stream)));
  }
  if (name == "ungetwc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    return finish(set_result(
        file == nullptr || file->stream == nullptr
            ? WEOF
            : ::ungetwc(static_cast<wint_t>(cpu.ReadX(0)), file->stream)));
  }
  if (name == "link") {
    GuestSyscallDispatcher::Arguments arguments{
        kGuestAtFdcwd, cpu.ReadX(0), kGuestAtFdcwd, cpu.ReadX(1), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kLinkAt, arguments, true));
  }
  if (name == "linkat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(dispatch_syscall(syscall_numbers::kLinkAt, arguments, true));
  }
  if (name == "symlink") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), kGuestAtFdcwd, cpu.ReadX(1), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kSymlinkAt, arguments, true));
  }
  if (name == "symlinkat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kSymlinkAt, arguments, true));
  }
  if (name == "rename") {
    std::string source;
    std::string destination;
    int path_error = ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)),
                                     false, true, &source);
    if (path_error == 0) {
      path_error = ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(1)),
                                   false, true, &destination);
    }
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(
        set_negative_result(::rename(source.c_str(), destination.c_str())));
  }
  if (name == "truncate") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(set_negative_result(
        ::truncate(host_path.c_str(), static_cast<off_t>(cpu.ReadX(1)))));
  }
  if (name == "pathconf") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, false, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    errno = 0;
    const long result =
        ::pathconf(host_path.c_str(), static_cast<int>(cpu.ReadX(1)));
    return finish(result < 0 && errno != 0 ? set_syscall_error(errno)
                                           : set_result(result));
  }
  if (name == "sendfile") {
    const GuestSyscallResult result = syscalls_->Sendfile(
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "fallocate") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kFallocate, arguments, true));
  }
  if (name == "posix_fallocate") {
    GuestSyscallDispatcher::Arguments arguments{cpu.ReadX(0), 0, cpu.ReadX(1),
                                                cpu.ReadX(2), 0, 0};
    const GuestSyscallResult result = syscalls_->Dispatch(
        syscall_numbers::kFallocate, arguments, cpu, threads_->Current());
    return finish(set_result(result.error));
  }
  if (name == "posix_fadvise") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    const GuestSyscallResult result = syscalls_->Dispatch(
        syscall_numbers::kFadvise64, arguments, cpu, threads_->Current());
    return finish(set_result(result.error));
  }
  if (name == "readahead") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kReadahead, arguments, true));
  }
  if (name == "setlocale") {
    return finish(set_result(reinterpret_cast<uint64_t>(::setlocale(
        static_cast<int>(cpu.ReadX(0)), read_string(cpu.ReadX(1)).c_str()))));
  }
  if (name == "localeconv") {
    return finish(set_result(reinterpret_cast<uint64_t>(::localeconv())));
  }
  if (name == "newlocale") {
    return finish(set_result(reinterpret_cast<uint64_t>(::newlocale(
        static_cast<int>(cpu.ReadX(0)), read_string(cpu.ReadX(1)).c_str(),
        reinterpret_cast<locale_t>(cpu.ReadX(2))))));
  }
  if (name == "uselocale") {
    return finish(set_result(reinterpret_cast<uint64_t>(
        ::uselocale(reinterpret_cast<locale_t>(cpu.ReadX(0))))));
  }
  if (name == "freelocale") {
    ::freelocale(reinterpret_cast<locale_t>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "strtoll" || name == "strtoul" || name == "strtoull") {
    const std::string text_string = read_string(cpu.ReadX(0));
    const char *text = text_string.c_str();
    char *end = nullptr;
    const int base = static_cast<int>(cpu.ReadX(2));
    const uint64_t value =
        name == "strtoll"
            ? static_cast<uint64_t>(::strtoll(text, &end, base))
            : (name == "strtoul"
                   ? static_cast<uint64_t>(::strtoul(text, &end, base))
                   : static_cast<uint64_t>(::strtoull(text, &end, base)));
    if (cpu.ReadX(1) != 0 && end != nullptr)
      address_space_.WriteU64(cpu.ReadX(1), reinterpret_cast<uint64_t>(end));
    return finish(set_result(value));
  }
  if (name == "iswalpha_l" || name == "iswblank_l" || name == "iswcntrl_l" ||
      name == "iswdigit_l" || name == "iswprint_l" || name == "iswpunct_l" ||
      name == "iswspace_l" || name == "iswupper_l" || name == "iswxdigit_l") {
    const wint_t value = static_cast<wint_t>(cpu.ReadX(0));
    int result = 0;
    if (name == "iswalpha_l")
      result = ::iswalpha(value);
    else if (name == "iswblank_l")
      result = ::iswblank(value);
    else if (name == "iswcntrl_l")
      result = ::iswcntrl(value);
    else if (name == "iswdigit_l")
      result = ::iswdigit(value);
    else if (name == "iswprint_l")
      result = ::iswprint(value);
    else if (name == "iswpunct_l")
      result = ::iswpunct(value);
    else if (name == "iswspace_l")
      result = ::iswspace(value);
    else if (name == "iswupper_l")
      result = ::iswupper(value);
    else
      result = ::iswxdigit(value);
    return finish(set_result(result != 0));
  }
  if (name == "towlower_l") {
    return finish(set_result(
        static_cast<uint64_t>(::towlower(static_cast<wint_t>(cpu.ReadX(0))))));
  }
  if (name == "towupper_l") {
    return finish(set_result(
        static_cast<uint64_t>(::towupper(static_cast<wint_t>(cpu.ReadX(0))))));
  }
  if (name == "strcoll_l") {
    return finish(set_result(
        static_cast<uint64_t>(::strcoll(read_string(cpu.ReadX(0)).c_str(),
                                        read_string(cpu.ReadX(1)).c_str()))));
  }
  if (name == "wcscoll_l" || name == "wcsxfrm_l") {
    const wchar_t *left = reinterpret_cast<const wchar_t *>(cpu.ReadX(0));
    if (name == "wcscoll_l") {
      const wchar_t *right = reinterpret_cast<const wchar_t *>(cpu.ReadX(1));
      return finish(set_result(static_cast<uint64_t>(::wcscoll(left, right))));
    }
    return finish(set_result(static_cast<uint64_t>(
        ::wcsxfrm(reinterpret_cast<wchar_t *>(cpu.ReadX(1)), left,
                  static_cast<size_t>(cpu.ReadX(2))))));
  }
  if (name == "strxfrm_l") {
    return finish(set_result(
        static_cast<uint64_t>(::strxfrm(reinterpret_cast<char *>(cpu.ReadX(0)),
                                        read_string(cpu.ReadX(1)).c_str(),
                                        static_cast<size_t>(cpu.ReadX(3))))));
  }
  if (name == "utimensat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true));
  }
  if (name == "futimens") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), 0, cpu.ReadX(1), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true));
  }
  if (name == "futimes" || name == "futimesat") {
    const uint64_t fd = cpu.ReadX(0);
    const uint64_t path = name == "futimes" ? 0 : cpu.ReadX(1);
    const uint64_t timeval_address =
        name == "futimes" ? cpu.ReadX(1) : cpu.ReadX(2);
    uint64_t times = 0;
    if (timeval_address != 0) {
      if (!address_space_.IsReadable(timeval_address, 32)) {
        return finish(set_syscall_error(EFAULT));
      }
      times = AllocateGuest(32, 8, error);
      if (times == 0)
        return finish(set_syscall_error(ENOMEM));
      for (size_t index = 0; index < 2; ++index) {
        uint64_t seconds = 0;
        uint64_t microseconds = 0;
        address_space_.ReadU64(timeval_address + index * 16, &seconds);
        address_space_.ReadU64(timeval_address + index * 16 + 8, &microseconds);
        if (static_cast<int64_t>(microseconds) < 0 || microseconds >= 1000000) {
          ReleaseGuestAllocation(times);
          return finish(set_syscall_error(EINVAL));
        }
        address_space_.WriteU64(times + index * 16, seconds);
        address_space_.WriteU64(times + index * 16 + 8, microseconds * 1000);
      }
    }
    GuestSyscallDispatcher::Arguments arguments{fd, path, times, 0, 0, 0};
    const bool result =
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true);
    if (times != 0)
      ReleaseGuestAllocation(times);
    return finish(result);
  }
#if defined(__ANDROID__)
  if (name == "ALooper_prepare") {
    return finish(set_result(reinterpret_cast<uint64_t>(
        ALooper_prepare(static_cast<int>(cpu.ReadX(0))))));
  }
  if (name == "ALooper_acquire") {
    ALooper_acquire(reinterpret_cast<ALooper *>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "ALooper_release") {
    ALooper_release(reinterpret_cast<ALooper *>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "ALooper_addFd") {
    return finish(set_result(static_cast<uint64_t>(ALooper_addFd(
        reinterpret_cast<ALooper *>(cpu.ReadX(0)),
        static_cast<int>(cpu.ReadX(1)), static_cast<int>(cpu.ReadX(2)),
        static_cast<int>(cpu.ReadX(3)),
        reinterpret_cast<ALooper_callbackFunc>(cpu.ReadX(4)),
        reinterpret_cast<void *>(cpu.ReadX(5))))));
  }
  if (name == "ALooper_removeFd") {
    return finish(set_result(static_cast<uint64_t>(
        ALooper_removeFd(reinterpret_cast<ALooper *>(cpu.ReadX(0)),
                         static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "android_fdsan_exchange_owner_tag") {
    if (android_fdsan_exchange_owner_tag != nullptr) {
      android_fdsan_exchange_owner_tag(static_cast<int>(cpu.ReadX(0)),
                                       cpu.ReadX(1), cpu.ReadX(2));
    }
    return finish(set_result(0));
  }
  if (name == "__ctype_get_mb_cur_max") {
    return finish(set_result(__ctype_get_mb_cur_max()));
  }
  if (name == "__FD_SET_chk" || name == "__FD_CLR_chk" ||
      name == "__FD_ISSET_chk") {
    const int fd = static_cast<int>(cpu.ReadX(0));
    const uint64_t set = cpu.ReadX(1);
    const size_t set_size = static_cast<size_t>(cpu.ReadX(2));
    if (fd < 0 || static_cast<size_t>(fd) >= set_size * 8 ||
        (name == "__FD_ISSET_chk"
             ? !address_space_.IsReadable(set, set_size)
             : !address_space_.IsWritable(set, set_size))) {
      return finish(set_syscall_error(EINVAL));
    }
    uint8_t byte = 0;
    if (!address_space_.ReadU8(set + static_cast<size_t>(fd) / 8, &byte)) {
      return finish(set_syscall_error(EFAULT));
    }
    const uint8_t mask = static_cast<uint8_t>(1u << (fd & 7));
    if (name == "__FD_ISSET_chk")
      return finish(set_result((byte & mask) != 0));
    const uint8_t value = name == "__FD_SET_chk"
                              ? static_cast<uint8_t>(byte | mask)
                              : static_cast<uint8_t>(byte & ~mask);
    return finish(
        address_space_.WriteU8(set + static_cast<size_t>(fd) / 8, value)
            ? set_result(0)
            : set_syscall_error(EFAULT));
  }
#endif

  return true;
}

} // namespace dexvm::nativevm
