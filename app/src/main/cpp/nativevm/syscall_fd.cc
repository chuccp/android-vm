#include "nativevm/syscall_runtime.h"
#include "nativevm/syscall_internal.h"

namespace nestvm::nativevm {
using namespace syscall_internal;

std::vector<uint64_t> GuestSyscallDispatcher::GuestFdNumbers() const {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  std::vector<uint64_t> result;
  result.reserve(files_.size());
  for (const auto &entry : files_)
    result.push_back(entry.first);
  return result;
}

int GuestSyscallDispatcher::HostFd(uint64_t guest_fd) const {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  auto found = files_.find(guest_fd);
  return found == files_.end() ? -1 : found->second.host_fd;
}

uint64_t GuestSyscallDispatcher::AddGuestFd(int host_fd, bool owned,
                                            std::string guest_path,
                                            int flags) {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  uint64_t guest_fd = 0;
  while (files_.find(guest_fd) != files_.end())
    ++guest_fd;
  files_[guest_fd].host_fd = host_fd;
  files_[guest_fd].owned = owned;
  files_[guest_fd].guest_path = std::move(guest_path);
  files_[guest_fd].flags = flags;
  files_[guest_fd].close_on_exec = (flags & kLinuxOCloexec) != 0;
  return guest_fd;
}

GuestSyscallResult
GuestSyscallDispatcher::Fsync(uint64_t guest_fd, bool data_only) const {
  int host_fd = -1;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
  }
  if (host_fd < 0) return GuestSyscallResult::Error(EINVAL);
#if defined(__APPLE__)
  const int result = ::fsync(host_fd);
#else
  const int result = data_only ? ::fdatasync(host_fd) : ::fsync(host_fd);
#endif
  return result == 0 ? GuestSyscallResult::Ok()
                     : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::Fallocate(uint64_t guest_fd, int mode,
                                  uint64_t offset, uint64_t length) {
  if ((mode & ~1) != 0) return GuestSyscallResult::Error(ENOTSUP);
  if (length == 0 ||
      offset > static_cast<uint64_t>(INT64_MAX) ||
      length > static_cast<uint64_t>(INT64_MAX) - offset) {
    return GuestSyscallResult::Error(EINVAL);
  }
  int host_fd = -1;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
    if (host_fd >= 0 && found->second.memfd != nullptr) {
      std::lock_guard<std::mutex> memfd_lock(found->second.memfd->mutex);
      if (found->second.memfd->seals != 0) {
        return GuestSyscallResult::Error(EPERM);
      }
    }
  }
  if (host_fd < 0) return GuestSyscallResult::Error(EINVAL);
#if defined(__APPLE__)
  struct stat status {};
  if (::fstat(host_fd, &status) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  const uint64_t end = offset + length;
  if (end > static_cast<uint64_t>(status.st_size) &&
      ::ftruncate(host_fd, static_cast<off_t>(end)) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  if ((mode & 1) != 0 && end > static_cast<uint64_t>(status.st_size) &&
      ::ftruncate(host_fd, status.st_size) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  return GuestSyscallResult::Ok();
#else
  return ::fallocate(host_fd, mode, static_cast<off_t>(offset),
                     static_cast<off_t>(length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
#endif
}

GuestSyscallResult GuestSyscallDispatcher::Fadvise(
    uint64_t guest_fd, uint64_t offset, uint64_t length, int advice) const {
  if (advice < 0 || advice > 6) return GuestSyscallResult::Error(EINVAL);
  if (offset > static_cast<uint64_t>(INT64_MAX) ||
      length > static_cast<uint64_t>(INT64_MAX)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  int host_fd = -1;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
  }
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Readahead(
    uint64_t guest_fd, uint64_t offset, uint64_t length) const {
  if (offset > static_cast<uint64_t>(INT64_MAX) ||
      length > static_cast<uint64_t>(INT64_MAX)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  int host_fd = -1;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
  }
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Fcntl(uint64_t fd, int command,
                                                 uint64_t argument) {
  FdEntry source;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    source = found->second;
  }
  if (command == kGuestFDupFd || command == kGuestFDupFdCloexec) {
    const bool cloexec = command == kGuestFDupFdCloexec;
    int duplicate_host = -1;
    if (source.host_fd >= 0) {
      duplicate_host = ::dup(source.host_fd);
      if (duplicate_host < 0) return GuestSyscallResult::Error(errno);
      if (cloexec &&
          ::fcntl(duplicate_host, F_SETFD, FD_CLOEXEC) != 0) {
        const int status = errno;
        ::close(duplicate_host);
        return GuestSyscallResult::Error(status);
      }
    } else {
      source.virtual_offset = 0;
      source.directory = nullptr;
    }
    uint64_t duplicate_fd =
        argument > std::numeric_limits<uint32_t>::max() ? 0 : argument;
    std::lock_guard<std::mutex> lock(fd_mutex_);
    while (files_.find(duplicate_fd) != files_.end()) ++duplicate_fd;
    source.host_fd = duplicate_host;
    source.owned = duplicate_host >= 0;
    source.close_on_exec = cloexec;
    if (cloexec) {
      source.flags |= kLinuxOCloexec;
    } else {
      source.flags &= ~kLinuxOCloexec;
    }
    files_[duplicate_fd] = std::move(source);
    return GuestSyscallResult::Ok(duplicate_fd);
  }
  if (command == kGuestFGetFd) {
    const int host_fd = source.host_fd;
    if (host_fd >= 0) {
      const int status = ::fcntl(host_fd, F_GETFD);
      if (status < 0) return GuestSyscallResult::Error(errno);
      return GuestSyscallResult::Ok(
          static_cast<uint64_t>((status & FD_CLOEXEC) != 0
                                    ? kGuestFdCloexec
                                    : 0));
    }
    return GuestSyscallResult::Ok(
        source.close_on_exec ? kGuestFdCloexec : 0);
  }
  if (command == kGuestFSetFd) {
    const bool cloexec = (argument & kGuestFdCloexec) != 0;
    if (source.host_fd >= 0 &&
        ::fcntl(source.host_fd, F_SETFD, cloexec ? FD_CLOEXEC : 0) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    found->second.close_on_exec = cloexec;
    if (cloexec) {
      found->second.flags |= kLinuxOCloexec;
    } else {
      found->second.flags &= ~kLinuxOCloexec;
    }
    return GuestSyscallResult::Ok();
  }
  if (command == kGuestFGetFl) {
    int flags = source.flags & (kLinuxONonblock | kLinuxOAppend);
    if (source.host_fd >= 0) {
      const int host_flags = ::fcntl(source.host_fd, F_GETFL);
      if (host_flags < 0) return GuestSyscallResult::Error(errno);
      flags = host_flags & kLinuxOAccMode;
      if ((host_flags & O_NONBLOCK) != 0) flags |= kLinuxONonblock;
      if ((host_flags & O_APPEND) != 0) flags |= kLinuxOAppend;
    } else {
      flags |= source.flags & kLinuxOAccMode;
    }
    return GuestSyscallResult::Ok(static_cast<uint64_t>(flags));
  }
  if (command == kGuestFSetFl) {
    constexpr int kStatusMask = kLinuxONonblock | kLinuxOAppend;
    const int guest_status = static_cast<int>(argument) & kStatusMask;
    if (source.host_fd >= 0) {
      const int host_flags = ::fcntl(source.host_fd, F_GETFL);
      if (host_flags < 0) return GuestSyscallResult::Error(errno);
      int updated =
          host_flags & ~(O_NONBLOCK | O_APPEND | kLinuxOCloexec);
      if ((guest_status & kLinuxONonblock) != 0) updated |= O_NONBLOCK;
      if ((guest_status & kLinuxOAppend) != 0) updated |= O_APPEND;
      if (::fcntl(source.host_fd, F_SETFL, updated) != 0) {
        return GuestSyscallResult::Error(errno);
      }
    }
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    found->second.flags =
        (found->second.flags & ~kStatusMask) | guest_status;
    return GuestSyscallResult::Ok();
  }
  if (command == kGuestFAddSeals || command == kGuestFGetSeals) {
    if (source.memfd == nullptr) {
      return GuestSyscallResult::Error(EINVAL);
    }
    std::lock_guard<std::mutex> lock(source.memfd->mutex);
    if (command == kGuestFGetSeals) {
      return GuestSyscallResult::Ok(source.memfd->seals);
    }
    constexpr uint32_t kValidSeals =
        kMemfdSealSeal | kMemfdSealShrink | kMemfdSealGrow |
        kMemfdSealWrite | kMemfdSealFutureWrite;
    const uint32_t requested = static_cast<uint32_t>(argument);
    if (!source.memfd->allow_sealing ||
        (source.memfd->seals & kMemfdSealSeal) != 0 ||
        (requested & ~kValidSeals) != 0) {
      return GuestSyscallResult::Error(EPERM);
    }
    source.memfd->seals |= requested;
    return GuestSyscallResult::Ok();
  }
  return GuestSyscallResult::Error(EINVAL);
}

GuestSyscallResult GuestSyscallDispatcher::Dup(uint64_t fd) {
  FdEntry source;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    source = found->second;
  }
  if (source.host_fd >= 0) {
    const int duplicate = ::dup(source.host_fd);
    return duplicate < 0
               ? GuestSyscallResult::Error(errno)
               : GuestSyscallResult::Ok(AddGuestFd(
                     duplicate, true, source.guest_path,
                     source.flags & ~kLinuxOCloexec));
  }
  source.virtual_offset = 0;
  source.directory = nullptr;
  source.close_on_exec = false;
  source.flags &= ~kLinuxOCloexec;
  std::lock_guard<std::mutex> lock(fd_mutex_);
  uint64_t duplicate_fd = 0;
  while (files_.find(duplicate_fd) != files_.end()) ++duplicate_fd;
  files_[duplicate_fd] = std::move(source);
  return GuestSyscallResult::Ok(duplicate_fd);
}

GuestSyscallResult GuestSyscallDispatcher::Dup3(uint64_t old_fd,
                                                uint64_t new_fd, int flags) {
  if (old_fd == new_fd)
    return GuestSyscallResult::Error(EINVAL);
  if ((flags & ~kLinuxOCloexec) != 0)
    return GuestSyscallResult::Error(EINVAL);
  FdEntry source;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(old_fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    source = found->second;
  }
  Close(new_fd);
  int host_new = -1;
  if (source.host_fd >= 0) {
    host_new = ::dup(source.host_fd);
    if (host_new < 0) return GuestSyscallResult::Error(errno);
    if ((flags & kLinuxOCloexec) != 0 &&
        ::fcntl(host_new, F_SETFD, FD_CLOEXEC) != 0) {
      const int status = errno;
      ::close(host_new);
      return GuestSyscallResult::Error(status);
    }
  } else {
    source.virtual_offset = 0;
    source.directory = nullptr;
  }
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    files_[new_fd].host_fd = host_new;
    files_[new_fd].owned = source.host_fd >= 0;
    files_[new_fd].guest_path = source.guest_path;
    files_[new_fd].flags =
        (source.flags & ~kLinuxOCloexec) |
        ((flags & kLinuxOCloexec) != 0 ? kLinuxOCloexec : 0);
    files_[new_fd].close_on_exec = (flags & kLinuxOCloexec) != 0;
    files_[new_fd].virtual_data = source.virtual_data;
    files_[new_fd].virtual_offset = source.virtual_offset;
    files_[new_fd].virtual_names = source.virtual_names;
    files_[new_fd].virtual_index = 0;
    files_[new_fd].virtual_directory = source.virtual_directory;
  }
  return GuestSyscallResult::Ok(new_fd);
}

GuestSyscallResult GuestSyscallDispatcher::Pipe2(uint64_t output, int flags) {
  int host_pipe[2] = {-1, -1};
  if (::pipe(host_pipe) != 0)
    return GuestSyscallResult::Error(errno);
  if ((flags & kLinuxOCloexec) != 0) {
    ::fcntl(host_pipe[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(host_pipe[1], F_SETFD, FD_CLOEXEC);
  }
  if ((flags & kLinuxONonblock) != 0) {
    ::fcntl(host_pipe[0], F_SETFL, ::fcntl(host_pipe[0], F_GETFL) | O_NONBLOCK);
    ::fcntl(host_pipe[1], F_SETFL, ::fcntl(host_pipe[1], F_GETFL) | O_NONBLOCK);
  }
  const uint64_t read_fd = AddGuestFd(host_pipe[0], true, {}, flags);
  const uint64_t write_fd = AddGuestFd(host_pipe[1], true, {}, flags);
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    files_[read_fd].guest_path =
        "pipe:[" + std::to_string(read_fd) + "]";
    files_[write_fd].guest_path =
        "pipe:[" + std::to_string(write_fd) + "]";
  }
  if (!address_space_.IsWritable(output, 8)) {
    Close(read_fd);
    Close(write_fd);
    return GuestSyscallResult::Error(EFAULT);
  }
  address_space_.WriteU32(output, static_cast<uint32_t>(read_fd));
  address_space_.WriteU32(output + 4, static_cast<uint32_t>(write_fd));
  return GuestSyscallResult::Ok();
}
} // namespace nestvm::nativevm
