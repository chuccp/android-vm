#include "nativevm/guest_syscall.h"

#include <fcntl.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <climits>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

namespace dexvm::nativevm {
namespace {

using namespace guest_syscall_numbers;

constexpr int kLinuxOAccMode = 0x3;
constexpr int kLinuxOCreat = 0100;
constexpr int kLinuxOExcl = 0200;
constexpr int kLinuxOTrunc = 01000;
constexpr int kLinuxOAppend = 02000;
constexpr int kLinuxONonblock = 04000;
constexpr int kLinuxODirectory = 040000;
constexpr int kLinuxONofollow = 0400000;
constexpr int kLinuxOCloexec = 02000000;
constexpr int kLinuxAtRemoveDir = 0x200;
constexpr int kLinuxMapShared = 0x01;
constexpr int kLinuxMapFixed = 0x10;
constexpr int kLinuxMapAnonymous = 0x20;
constexpr int kLinuxProtRead = 0x1;
constexpr int kLinuxProtWrite = 0x2;
constexpr int kLinuxProtExec = 0x4;

int HostOpenFlags(int guest_flags) {
  int flags = guest_flags & kLinuxOAccMode;
  if ((guest_flags & kLinuxOCreat) != 0) flags |= O_CREAT;
  if ((guest_flags & kLinuxOExcl) != 0) flags |= O_EXCL;
  if ((guest_flags & kLinuxOTrunc) != 0) flags |= O_TRUNC;
  if ((guest_flags & kLinuxOAppend) != 0) flags |= O_APPEND;
  if ((guest_flags & kLinuxONonblock) != 0) flags |= O_NONBLOCK;
  if ((guest_flags & kLinuxODirectory) != 0) flags |= O_DIRECTORY;
  if ((guest_flags & kLinuxONofollow) != 0) flags |= O_NOFOLLOW;
  if ((guest_flags & kLinuxOCloexec) != 0) flags |= O_CLOEXEC;
  return flags;
}

int HostProtection(int guest_protection) {
  int protection = PROT_NONE;
  if ((guest_protection & kLinuxProtRead) != 0) protection |= PROT_READ;
  if ((guest_protection & kLinuxProtWrite) != 0) protection |= PROT_WRITE;
  // Guest executable pages are interpreted; never grant host execute.
  if ((guest_protection & kLinuxProtExec) != 0) protection |= PROT_READ;
  return protection;
}

uint64_t AlignUp(uint64_t value, uint64_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

void WriteGuestStat(GuestAddressSpace& space, uint64_t output,
                    const struct stat& status) {
  std::array<uint8_t, 128> bytes{};
  auto put32 = [&](size_t offset, uint32_t value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
  };
  auto put64 = [&](size_t offset, uint64_t value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
  };
  put64(0, static_cast<uint64_t>(status.st_dev));
  put64(8, static_cast<uint64_t>(status.st_ino));
  put32(16, static_cast<uint32_t>(status.st_mode));
  put32(20, static_cast<uint32_t>(status.st_nlink));
  put32(24, static_cast<uint32_t>(status.st_uid));
  put32(28, static_cast<uint32_t>(status.st_gid));
  put64(32, static_cast<uint64_t>(status.st_rdev));
  put64(48, static_cast<uint64_t>(status.st_size));
  put32(56, static_cast<uint32_t>(status.st_blksize));
  put64(64, static_cast<uint64_t>(status.st_blocks));
#if defined(__APPLE__)
  put64(72, static_cast<uint64_t>(status.st_atimespec.tv_sec));
  put64(80, static_cast<uint64_t>(status.st_atimespec.tv_nsec));
  put64(88, static_cast<uint64_t>(status.st_mtimespec.tv_sec));
  put64(96, static_cast<uint64_t>(status.st_mtimespec.tv_nsec));
  put64(104, static_cast<uint64_t>(status.st_ctimespec.tv_sec));
  put64(112, static_cast<uint64_t>(status.st_ctimespec.tv_nsec));
#else
  put64(72, static_cast<uint64_t>(status.st_atim.tv_sec));
  put64(80, static_cast<uint64_t>(status.st_atim.tv_nsec));
  put64(88, static_cast<uint64_t>(status.st_mtim.tv_sec));
  put64(96, static_cast<uint64_t>(status.st_mtim.tv_nsec));
  put64(104, static_cast<uint64_t>(status.st_ctim.tv_sec));
  put64(112, static_cast<uint64_t>(status.st_ctim.tv_nsec));
#endif
  space.Write(output, bytes.data(), bytes.size());
}

}  // namespace

GuestSyscallDispatcher::GuestSyscallDispatcher(GuestAddressSpace& address_space,
                                               GuestThreadManager& threads,
                                               uint32_t guest_page_size)
    : address_space_(address_space), threads_(threads) {
  SetGuestPageSize(guest_page_size);
  files_[0] = {STDIN_FILENO, false};
  files_[1] = {STDOUT_FILENO, false};
  files_[2] = {STDERR_FILENO, false};
}

void GuestSyscallDispatcher::SetGuestPageSize(uint32_t page_size) {
  if (page_size == 4096 || page_size == 16384 || page_size == 65536) {
    guest_page_size_ = page_size;
  }
}

GuestSyscallResult GuestSyscallDispatcher::Dispatch(
    uint64_t number, const Arguments& arguments, A64Cpu& cpu,
    GuestThread* thread) {
  switch (number) {
    case kRead:
      return Read(arguments[0], arguments[1], arguments[2]);
    case kWrite:
      return Write(arguments[0], arguments[1], arguments[2]);
    case kPread:
      return Pread(arguments[0], arguments[1], arguments[2], arguments[3]);
    case kPwrite:
      return Pwrite(arguments[0], arguments[1], arguments[2], arguments[3]);
    case kOpenAt:
      return OpenAt(arguments);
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
      const auto write_field = [&](size_t index, const char* value) {
        std::strncpy(uts.data() + index * kUtsFieldSize, value,
                     kUtsFieldSize - 1);
      };
      write_field(0, "Linux");
      write_field(1, "localhost");
      write_field(2, "6.1.0-android");
      write_field(3, "#1 SMP PREEMPT");
      write_field(4, "aarch64");
      address_space_.Write(arguments[0], uts.data(), uts.size());
      return GuestSyscallResult::Ok();
    }
    case kGettimeofday: {
      if (arguments[0] != 0 &&
          !address_space_.IsWritable(arguments[0], 16)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      if (arguments[1] != 0 &&
          !address_space_.IsWritable(arguments[1], 8)) {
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
      if (arguments[1] != 0 &&
          !address_space_.IsWritable(arguments[1], 16)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      std::this_thread::sleep_for(std::chrono::seconds(seconds) +
                                  std::chrono::nanoseconds(nanoseconds));
      if (arguments[1] != 0) {
        address_space_.WriteU64(arguments[1], 0);
        address_space_.WriteU64(arguments[1] + 8, 0);
      }
      return GuestSyscallResult::Ok();
    }
    case kGetppid:
      return GuestSyscallResult::Ok(static_cast<uint64_t>(::getppid()));
    case kGetuid:
      return GuestSyscallResult::Ok(static_cast<uint64_t>(::getuid()));
    case kGeteuid:
      return GuestSyscallResult::Ok(static_cast<uint64_t>(::geteuid()));
    case kGetgid:
      return GuestSyscallResult::Ok(static_cast<uint64_t>(::getgid()));
    case kGetegid:
      return GuestSyscallResult::Ok(static_cast<uint64_t>(::getegid()));
    case kPrctl: {
      constexpr int kPrGetDumpable = 3;
      constexpr int kPrSetDumpable = 4;
      constexpr int kPrSetName = 15;
      constexpr int kPrGetName = 16;
      const int option = static_cast<int>(arguments[0]);
      if (option == kPrGetDumpable) return GuestSyscallResult::Ok(1);
      if (option == kPrSetDumpable) return GuestSyscallResult::Ok();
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
    case kPtrace:
      return GuestSyscallResult::Error(EPERM);
    case kNewfstatat:
      return StatAt(arguments);
    case kMmap:
      return Mmap(arguments);
    case kMunmap:
      return Munmap(arguments[0], arguments[1]);
    case kMprotect:
      return Mprotect(arguments[0], arguments[1],
                      static_cast<int>(arguments[2]));
    case kMsync:
      return Msync(arguments[0], arguments[1],
                   static_cast<int>(arguments[2]));
    case kFcntl:
      return Fcntl(arguments[0], static_cast<int>(arguments[1]), arguments[2]);
    case kDup:
      return Dup(arguments[0]);
    case kDup3:
      return Dup3(arguments[0], arguments[1]);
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
    case kShutdown:
      return Shutdown(arguments[0], static_cast<int>(arguments[1]));
    case kClockGettime:
      return ClockGettime(static_cast<int>(arguments[0]), arguments[1]);
    case kGetrandom:
      return Getrandom(arguments[0], arguments[1]);
    case kMemfdCreate:
      return MemfdCreate(arguments[0]);
    case kFaccessAt:
      return FaccessAt(arguments);
    case kReadlinkAt:
      return ReadlinkAt(arguments);
    case kFtruncate:
      return Ftruncate(arguments[0], arguments[1]);
    case kMkdirAt: {
      const bool cwd = arguments[0] == static_cast<uint64_t>(-100);
      const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
      if (!cwd && dirfd < 0) return GuestSyscallResult::Error(EBADF);
      const std::string path = ReadString(arguments[1]);
      return ::mkdirat(dirfd, path.c_str(), static_cast<mode_t>(arguments[2])) == 0
                 ? GuestSyscallResult::Ok()
                 : GuestSyscallResult::Error(errno);
    }
    case kUnlinkAt: {
      const bool cwd = arguments[0] == static_cast<uint64_t>(-100);
      const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
      if (!cwd && dirfd < 0) return GuestSyscallResult::Error(EBADF);
      const std::string path = ReadString(arguments[1]);
      const bool directory = (arguments[2] & kLinuxAtRemoveDir) != 0;
      return ::unlinkat(dirfd, path.c_str(), directory ? AT_REMOVEDIR : 0) == 0
                 ? GuestSyscallResult::Ok()
                 : GuestSyscallResult::Error(errno);
    }
    case kGetcwd: {
      const uint64_t capacity = arguments[1];
      if (capacity == 0 || capacity > (1u << 20) ||
          !address_space_.IsWritable(arguments[0], capacity)) {
        return GuestSyscallResult::Error(ERANGE);
      }
      std::vector<char> buffer(capacity);
      if (::getcwd(buffer.data(), capacity) == nullptr) {
        return GuestSyscallResult::Error(errno);
      }
      address_space_.Write(arguments[0], buffer.data(), buffer.size());
      return GuestSyscallResult::Ok(arguments[0]);
    }
    case kFutex:
      return DispatchFutex(arguments, cpu, thread);
    case kGetpid:
      return GuestSyscallResult::Ok(static_cast<uint64_t>(::getpid()));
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
      return GuestSyscallResult::Error(ENOSYS);
  }
}

GuestSyscallResult GuestSyscallDispatcher::DispatchFutex(
    const Arguments& arguments, A64Cpu& cpu, GuestThread* thread) {
  constexpr uint64_t kFutexPrivate = 128;
  constexpr uint64_t kFutexClockRealtime = 256;
  constexpr unsigned kFutexWait = 0;
  constexpr unsigned kFutexWake = 1;
  constexpr unsigned kFutexRequeue = 3;
  constexpr unsigned kFutexWakeOp = 5;
  constexpr unsigned kFutexWaitBitset = 9;
  constexpr unsigned kFutexWakeBitset = 10;
  const unsigned operation = static_cast<unsigned>(
      arguments[1] & ~(kFutexPrivate | kFutexClockRealtime));
  auto read_deadline = [&](uint64_t address) {
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(address, &seconds) ||
        !address_space_.ReadU64(address + 8, &nanoseconds)) {
      return std::chrono::system_clock::time_point::max();
    }
    return std::chrono::system_clock::time_point(
        std::chrono::duration_cast<std::chrono::system_clock::duration>(
            std::chrono::seconds(static_cast<int64_t>(seconds)) +
            std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds))));
  };
  if (operation == kFutexWait || operation == kFutexWaitBitset) {
    if (operation == kFutexWaitBitset && arguments[5] != UINT32_MAX) {
      return GuestSyscallResult::Error(ENOSYS);
    }
    const uint64_t timeout = arguments[3];
    const int status = threads_.FutexWait(
        arguments[0], static_cast<uint32_t>(arguments[2]), thread,
        timeout == 0 ? std::chrono::system_clock::time_point::max()
                     : read_deadline(timeout),
        timeout != 0);
    return status == 0 ? GuestSyscallResult::Ok()
                       : GuestSyscallResult::Error(status);
  }
  if (operation == kFutexWake || operation == kFutexWakeBitset) {
    if (operation == kFutexWakeBitset && arguments[5] != UINT32_MAX) {
      return GuestSyscallResult::Error(ENOSYS);
    }
    return GuestSyscallResult::Ok(
        threads_.FutexWake(arguments[0], static_cast<unsigned>(arguments[2])));
  }
  if (operation == kFutexRequeue) {
    return GuestSyscallResult::Ok(threads_.FutexRequeue(
        arguments[0], arguments[4], static_cast<unsigned>(arguments[2]),
        static_cast<unsigned>(arguments[3])));
  }
  if (operation == kFutexWakeOp) {
    return GuestSyscallResult::Ok(threads_.FutexWakeOp(
        arguments[0], static_cast<unsigned>(arguments[2]), arguments[4],
        static_cast<unsigned>(arguments[3]),
        static_cast<uint32_t>(arguments[5])));
  }
  return GuestSyscallResult::Error(ENOSYS);
}

std::string GuestSyscallDispatcher::ReadString(uint64_t address,
                                               uint64_t limit) const {
  std::string value;
  while (value.size() < limit) {
    uint8_t byte = 0;
    if (!address_space_.ReadU8(address + value.size(), &byte)) return {};
    if (byte == 0) break;
    value.push_back(static_cast<char>(byte));
  }
  return value;
}

int GuestSyscallDispatcher::HostFd(uint64_t guest_fd) const {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  auto found = files_.find(guest_fd);
  return found == files_.end() ? -1 : found->second.host_fd;
}

uint64_t GuestSyscallDispatcher::AddGuestFd(int host_fd, bool owned) {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  uint64_t guest_fd = 0;
  while (files_.find(guest_fd) != files_.end()) ++guest_fd;
  files_[guest_fd] = {host_fd, owned};
  return guest_fd;
}

GuestSyscallResult GuestSyscallDispatcher::OpenAt(
    const Arguments& arguments) {
  const uint64_t raw_dirfd = arguments[0];
  const bool cwd = raw_dirfd == static_cast<uint64_t>(-100);
  const int dirfd = cwd ? AT_FDCWD : HostFd(raw_dirfd);
  if (!cwd && dirfd < 0) return GuestSyscallResult::Error(EBADF);
  const std::string path = ReadString(arguments[1]);
  if (path.empty()) return GuestSyscallResult::Error(ENOENT);
  const int host_fd = ::openat(dirfd, path.c_str(),
                              HostOpenFlags(static_cast<int>(arguments[2])),
                              static_cast<mode_t>(arguments[3]));
  return host_fd < 0
             ? GuestSyscallResult::Error(errno)
             : GuestSyscallResult::Ok(AddGuestFd(host_fd, true));
}

GuestSyscallResult GuestSyscallDispatcher::Read(uint64_t fd, uint64_t address,
                                                uint64_t count) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  if (count == 0) return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsWritable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const ssize_t result =
      ::read(host_fd, reinterpret_cast<void*>(address), count);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Write(uint64_t fd, uint64_t address,
                                                 uint64_t count) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  if (count == 0) return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsReadable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const ssize_t result =
      ::write(host_fd, reinterpret_cast<const void*>(address), count);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Pread(uint64_t fd, uint64_t address,
                                                 uint64_t count,
                                                 uint64_t offset) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  if (count == 0) return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsWritable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const ssize_t result =
      ::pread(host_fd, reinterpret_cast<void*>(address), count, offset);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Pwrite(uint64_t fd,
                                                  uint64_t address,
                                                  uint64_t count,
                                                  uint64_t offset) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  if (count == 0) return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsReadable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const ssize_t result =
      ::pwrite(host_fd, reinterpret_cast<const void*>(address), count, offset);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Close(uint64_t fd) {
  FdEntry entry;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    entry = found->second;
    files_.erase(found);
  }
  if (entry.owned && ::close(entry.host_fd) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Lseek(uint64_t fd, int64_t offset,
                                                 int whence) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  const off_t result = ::lseek(host_fd, static_cast<off_t>(offset), whence);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Fstat(uint64_t fd,
                                                 uint64_t output) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  if (!address_space_.IsWritable(output, 128)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  struct stat status;
  if (::fstat(host_fd, &status) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  WriteGuestStat(address_space_, output, status);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::StatAt(
    const Arguments& arguments) {
  const bool cwd = arguments[0] == static_cast<uint64_t>(-100);
  const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
  if (!cwd && dirfd < 0) return GuestSyscallResult::Error(EBADF);
  const std::string path = ReadString(arguments[1]);
  if (!address_space_.IsWritable(arguments[2], 128)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  struct stat status;
  if (::fstatat(dirfd, path.c_str(), &status,
                static_cast<int>(arguments[3])) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  WriteGuestStat(address_space_, arguments[2], status);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Mmap(const Arguments& arguments) {
  const int flags = static_cast<int>(arguments[3]);
  if ((flags & kLinuxMapFixed) != 0) {
    return GuestSyscallResult::Error(ENOTSUP);
  }
  const bool anonymous = (flags & kLinuxMapAnonymous) != 0;
  if (arguments[1] == 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const size_t size =
      static_cast<size_t>(AlignUp(arguments[1], guest_page_size_));
  const int requested_protection = HostProtection(static_cast<int>(arguments[2]));
  if (!anonymous && (flags & kLinuxMapShared) != 0) {
    const long host_page_size = ::sysconf(_SC_PAGESIZE);
    if (host_page_size <= 0 ||
        (arguments[5] % static_cast<uint64_t>(host_page_size)) != 0) {
      return GuestSyscallResult::Error(EINVAL);
    }
    const int host_fd = HostFd(arguments[4]);
    if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
    void* memory = ::mmap(nullptr, size, requested_protection, MAP_SHARED,
                          host_fd, static_cast<off_t>(arguments[5]));
    if (memory == MAP_FAILED) return GuestSyscallResult::Error(errno);
    if ((reinterpret_cast<uintptr_t>(memory) &
         (guest_page_size_ - 1)) != 0) {
      ::munmap(memory, size);
      return GuestSyscallResult::Error(ENOTSUP);
    }
    if (!address_space_.Adopt(memory, size, requested_protection, "guest-mmap",
                              nullptr, GuestMemoryKind::kGeneric, 0,
                              guest_page_size_)) {
      ::munmap(memory, size);
      return GuestSyscallResult::Error(ENOMEM);
    }
    return GuestSyscallResult::Ok(reinterpret_cast<uint64_t>(memory));
  }
  std::string error;
  void* memory = address_space_.Reserve(
      size, anonymous ? requested_protection : (PROT_READ | PROT_WRITE),
      "guest-mmap",
      &error, GuestMemoryKind::kGeneric, 0, guest_page_size_);
  if (memory == nullptr) return GuestSyscallResult::Error(ENOMEM);
  if (!anonymous) {
    const int host_fd = HostFd(arguments[4]);
    if (host_fd < 0) {
      address_space_.Unmap(reinterpret_cast<uint64_t>(memory), size, nullptr);
      return GuestSyscallResult::Error(EBADF);
    }
    size_t consumed = 0;
    while (consumed < size) {
      const ssize_t read_size =
          ::pread(host_fd, static_cast<uint8_t*>(memory) + consumed,
                  size - consumed, static_cast<off_t>(arguments[5] + consumed));
      if (read_size < 0) {
        const int status = errno;
        address_space_.Unmap(reinterpret_cast<uint64_t>(memory), size, nullptr);
        return GuestSyscallResult::Error(status);
      }
      if (read_size == 0) break;
      consumed += static_cast<size_t>(read_size);
    }
    if (!address_space_.Protect(reinterpret_cast<uint64_t>(memory), size,
                                requested_protection, nullptr)) {
      address_space_.Unmap(reinterpret_cast<uint64_t>(memory), size, nullptr);
      return GuestSyscallResult::Error(EINVAL);
    }
  }
  return GuestSyscallResult::Ok(reinterpret_cast<uint64_t>(memory));
}

GuestSyscallResult GuestSyscallDispatcher::Munmap(uint64_t address,
                                                  uint64_t length) {
  const size_t size =
      static_cast<size_t>(AlignUp(length, guest_page_size_));
  return address_space_.Unmap(address, size, nullptr)
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(EINVAL);
}

GuestSyscallResult GuestSyscallDispatcher::Mprotect(uint64_t address,
                                                    uint64_t length,
                                                    int protection) {
  const size_t size =
      static_cast<size_t>(AlignUp(length, guest_page_size_));
  return address_space_.Protect(address, size, HostProtection(protection),
                                nullptr)
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(EINVAL);
}

GuestSyscallResult GuestSyscallDispatcher::Msync(uint64_t address,
                                                  uint64_t length,
                                                  int flags) {
  if (!address_space_.Contains(address, length)) {
    return GuestSyscallResult::Error(ENOMEM);
  }
  return ::msync(reinterpret_cast<void*>(address),
                 static_cast<size_t>(length), flags) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Fcntl(uint64_t fd, int command,
                                                 uint64_t argument) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  if (command == F_DUPFD || command == F_DUPFD_CLOEXEC) {
    const int duplicate = ::fcntl(host_fd, command, argument);
    return duplicate < 0
               ? GuestSyscallResult::Error(errno)
               : GuestSyscallResult::Ok(AddGuestFd(duplicate, true));
  }
  const int result = ::fcntl(host_fd, command, argument);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Dup(uint64_t fd) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  const int duplicate = ::dup(host_fd);
  return duplicate < 0
             ? GuestSyscallResult::Error(errno)
             : GuestSyscallResult::Ok(AddGuestFd(duplicate, true));
}

GuestSyscallResult GuestSyscallDispatcher::Dup3(uint64_t old_fd,
                                                uint64_t new_fd) {
  if (old_fd == new_fd) return GuestSyscallResult::Error(EINVAL);
  const int host_old = HostFd(old_fd);
  if (host_old < 0) return GuestSyscallResult::Error(EBADF);
  Close(new_fd);
  const int host_new = ::dup(host_old);
  if (host_new < 0) return GuestSyscallResult::Error(errno);
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    files_[new_fd] = {host_new, true};
  }
  return GuestSyscallResult::Ok(new_fd);
}

GuestSyscallResult GuestSyscallDispatcher::Pipe2(uint64_t output, int flags) {
  int host_pipe[2] = {-1, -1};
  if (::pipe(host_pipe) != 0) return GuestSyscallResult::Error(errno);
  if ((flags & kLinuxOCloexec) != 0) {
    ::fcntl(host_pipe[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(host_pipe[1], F_SETFD, FD_CLOEXEC);
  }
  if ((flags & kLinuxONonblock) != 0) {
    ::fcntl(host_pipe[0], F_SETFL, ::fcntl(host_pipe[0], F_GETFL) | O_NONBLOCK);
    ::fcntl(host_pipe[1], F_SETFL, ::fcntl(host_pipe[1], F_GETFL) | O_NONBLOCK);
  }
  const uint64_t read_fd = AddGuestFd(host_pipe[0], true);
  const uint64_t write_fd = AddGuestFd(host_pipe[1], true);
  if (!address_space_.IsWritable(output, 8)) {
    Close(read_fd);
    Close(write_fd);
    return GuestSyscallResult::Error(EFAULT);
  }
  address_space_.WriteU32(output, static_cast<uint32_t>(read_fd));
  address_space_.WriteU32(output + 4, static_cast<uint32_t>(write_fd));
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Socket(int domain, int type,
                                                  int protocol) {
  const int host_fd = ::socket(domain, type & 0xF, protocol);
  return host_fd < 0
             ? GuestSyscallResult::Error(errno)
             : GuestSyscallResult::Ok(AddGuestFd(host_fd, true));
}

GuestSyscallResult GuestSyscallDispatcher::SocketPair(
    uint64_t output, int domain, int type, int protocol) {
  int host_pair[2] = {-1, -1};
  if (::socketpair(domain, type & 0xF, protocol, host_pair) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  const uint64_t first = AddGuestFd(host_pair[0], true);
  const uint64_t second = AddGuestFd(host_pair[1], true);
  if (!address_space_.IsWritable(output, 8)) {
    Close(first);
    Close(second);
    return GuestSyscallResult::Error(EFAULT);
  }
  address_space_.WriteU32(output, static_cast<uint32_t>(first));
  address_space_.WriteU32(output + 4, static_cast<uint32_t>(second));
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Shutdown(uint64_t guest_fd,
                                                    int how) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  return ::shutdown(host_fd, how) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::ClockGettime(int clock_id,
                                                       uint64_t output) {
  if (!address_space_.IsWritable(output, 16)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  int64_t seconds = 0;
  int64_t nanoseconds = 0;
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
  } else {
    return GuestSyscallResult::Error(ENOTSUP);
  }
  address_space_.WriteU64(output, static_cast<uint64_t>(seconds));
  address_space_.WriteU64(output + 8, static_cast<uint64_t>(nanoseconds));
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Getrandom(uint64_t output,
                                                     uint64_t length) {
  if (length > SIZE_MAX || !address_space_.IsWritable(output, length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  std::vector<uint8_t> bytes(static_cast<size_t>(length));
  const int random_fd = ::open("/dev/urandom", O_RDONLY);
  if (random_fd < 0) return GuestSyscallResult::Error(errno);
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

GuestSyscallResult GuestSyscallDispatcher::MemfdCreate(
    uint64_t name_address) {
  (void)name_address;
  char path[] = "/tmp/dexvm-memfd-XXXXXX";
  const int host_fd = ::mkstemp(path);
  if (host_fd < 0) return GuestSyscallResult::Error(errno);
  ::unlink(path);
  return GuestSyscallResult::Ok(AddGuestFd(host_fd, true));
}

GuestSyscallResult GuestSyscallDispatcher::FaccessAt(
    const Arguments& arguments) {
  const bool cwd = arguments[0] == static_cast<uint64_t>(-100);
  const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
  if (!cwd && dirfd < 0) return GuestSyscallResult::Error(EBADF);
  const std::string path = ReadString(arguments[1]);
  return ::faccessat(dirfd, path.c_str(), static_cast<int>(arguments[2]),
                     static_cast<int>(arguments[3])) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::ReadlinkAt(
    const Arguments& arguments) {
  const bool cwd = arguments[0] == static_cast<uint64_t>(-100);
  const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
  if (!cwd && dirfd < 0) return GuestSyscallResult::Error(EBADF);
  if (arguments[3] > SIZE_MAX || !address_space_.IsWritable(arguments[2],
                                                            arguments[3])) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const std::string path = ReadString(arguments[1]);
  const ssize_t result =
      ::readlinkat(dirfd, path.c_str(), reinterpret_cast<char*>(arguments[2]),
                   static_cast<size_t>(arguments[3]));
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Ftruncate(uint64_t fd,
                                                     uint64_t length) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  return ::ftruncate(host_fd, static_cast<off_t>(length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

}  // namespace dexvm::nativevm
