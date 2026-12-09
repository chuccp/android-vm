#include "nativevm/guest_syscall.h"

#include <dirent.h>
#include <fcntl.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if __has_include(<sys/inotify.h>)
#include <sys/inotify.h>
#define DEXVM_HAS_INOTIFY 1
#else
#define DEXVM_HAS_INOTIFY 0
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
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
  if ((guest_flags & kLinuxOCreat) != 0)
    flags |= O_CREAT;
  if ((guest_flags & kLinuxOExcl) != 0)
    flags |= O_EXCL;
  if ((guest_flags & kLinuxOTrunc) != 0)
    flags |= O_TRUNC;
  if ((guest_flags & kLinuxOAppend) != 0)
    flags |= O_APPEND;
  if ((guest_flags & kLinuxONonblock) != 0)
    flags |= O_NONBLOCK;
  if ((guest_flags & kLinuxODirectory) != 0)
    flags |= O_DIRECTORY;
  if ((guest_flags & kLinuxONofollow) != 0)
    flags |= O_NOFOLLOW;
  if ((guest_flags & kLinuxOCloexec) != 0)
    flags |= O_CLOEXEC;
  return flags;
}

int HostProtection(int guest_protection) {
  int protection = PROT_NONE;
  if ((guest_protection & kLinuxProtRead) != 0)
    protection |= PROT_READ;
  if ((guest_protection & kLinuxProtWrite) != 0)
    protection |= PROT_WRITE;
  // Guest executable pages are interpreted; never grant host execute.
  if ((guest_protection & kLinuxProtExec) != 0)
    protection |= PROT_READ;
  return protection;
}

uint64_t AlignUp(uint64_t value, uint64_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

bool IsAtFdcwd(uint64_t value) {
  return value == static_cast<uint64_t>(-100) ||
         value == static_cast<uint32_t>(-100);
}

void WriteGuestStat(GuestAddressSpace &space, uint64_t output,
                    const struct stat &status) {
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

std::string ReadHostText(const std::string &path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return {};
  std::string result;
  std::array<char, 4096> buffer{};
  ssize_t count = 0;
  while ((count = ::read(fd, buffer.data(), buffer.size())) > 0) {
    result.append(buffer.data(), static_cast<size_t>(count));
  }
  ::close(fd);
  return result;
}

} // namespace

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

GuestSyscallResult GuestSyscallDispatcher::Dispatch(uint64_t number,
                                                    const Arguments &arguments,
                                                    A64Cpu &cpu,
                                                    GuestThread *thread) {
  switch (number) {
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
  case kPread:
    return Pread(arguments[0], arguments[1], arguments[2], arguments[3]);
  case kPwrite:
    return Pwrite(arguments[0], arguments[1], arguments[2], arguments[3]);
  case kGetdents64:
    return Getdents64(arguments[0], arguments[1], arguments[2]);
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
    const auto write_field = [&](size_t index, const char *value) {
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
    std::this_thread::sleep_for(std::chrono::seconds(seconds) +
                                std::chrono::nanoseconds(nanoseconds));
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
    return GuestSyscallResult::Ok(static_cast<uint64_t>(::getgid()));
  case kGetegid:
    return GuestSyscallResult::Ok(static_cast<uint64_t>(::getegid()));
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
  case kPtrace:
    return GuestSyscallResult::Error(EPERM);
  case kNewfstatat:
    return StatAt(arguments);
  case kStatx:
    return Statx(arguments);
  case kMmap:
    return Mmap(arguments);
  case kMunmap:
    return Munmap(arguments[0], arguments[1]);
  case kMprotect:
    return Mprotect(arguments[0], arguments[1], static_cast<int>(arguments[2]));
  case kMsync:
    return Msync(arguments[0], arguments[1], static_cast<int>(arguments[2]));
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
  case kBind:
    return Bind(arguments[0], arguments[1], arguments[2]);
  case kListen:
    return Listen(arguments[0], static_cast<int>(arguments[1]));
  case kAccept:
    return Accept(arguments[0], arguments[1], arguments[2], false);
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
  case kMemfdCreate:
    return MemfdCreate(arguments[0]);
  case kFaccessAt:
    return FaccessAt(arguments);
  case kReadlinkAt:
    return ReadlinkAt(arguments);
  case kFtruncate:
    return Ftruncate(arguments[0], arguments[1]);
  case kMkdirAt: {
    const bool cwd = IsAtFdcwd(arguments[0]);
    const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
    if (!cwd && dirfd < 0)
      return GuestSyscallResult::Error(EBADF);
    const std::string path = HostPath(ReadString(arguments[1]));
    return ::mkdirat(dirfd, path.c_str(), static_cast<mode_t>(arguments[2])) ==
                   0
               ? GuestSyscallResult::Ok()
               : GuestSyscallResult::Error(errno);
  }
  case kUnlinkAt: {
    const bool cwd = IsAtFdcwd(arguments[0]);
    const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
    if (!cwd && dirfd < 0)
      return GuestSyscallResult::Error(EBADF);
    const std::string path = HostPath(ReadString(arguments[1]));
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
    return GuestSyscallResult::Error(ENOSYS);
  }
}

std::vector<uint64_t> GuestSyscallDispatcher::GuestFdNumbers() const {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  std::vector<uint64_t> result;
  result.reserve(files_.size());
  for (const auto &entry : files_)
    result.push_back(entry.first);
  return result;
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
    return GuestSyscallResult::Ok(
        threads_.FutexWakeOp(arguments[0], static_cast<unsigned>(arguments[2]),
                             arguments[4], static_cast<unsigned>(arguments[3]),
                             static_cast<uint32_t>(arguments[5])));
  }
  return GuestSyscallResult::Error(ENOSYS);
}

std::string GuestSyscallDispatcher::ReadString(uint64_t address,
                                               uint64_t limit) const {
  std::string value;
  while (value.size() < limit) {
    uint8_t byte = 0;
    if (!address_space_.ReadU8(address + value.size(), &byte))
      return {};
    if (byte == 0)
      break;
    value.push_back(static_cast<char>(byte));
  }
  return value;
}

std::string
GuestSyscallDispatcher::HostPath(const std::string &guest_path) const {
  std::string path = guest_path;
  if (!path_data_root_.empty() && !path_package_name_.empty()) {
    if (path == "/tmp" || path.rfind("/tmp/", 0) == 0) {
      const std::string tmp = path_data_root_ + "/cache/tmp";
      ::mkdir((path_data_root_ + "/cache").c_str(), 0700);
      ::mkdir(tmp.c_str(), 0700);
      return path == "/tmp" ? tmp : tmp + path.substr(4);
    }
    for (const std::string &alias : {"/data/data/" + path_package_name_,
                                     "/data/user/0/" + path_package_name_}) {
      if (path == alias) {
        path = path_data_root_;
        break;
      }
      if (path.rfind(alias + "/", 0) == 0) {
        path = path_data_root_ + path.substr(alias.size());
        break;
      }
    }
    for (const std::string &external_prefix :
         {"/storage/emulated/0/Android/data/" + path_package_name_,
          "/sdcard/Android/data/" + path_package_name_}) {
      if (path == external_prefix) {
        return path_data_root_ + "/external";
      }
      if (path.rfind(external_prefix + "/", 0) == 0) {
        return path_data_root_ + "/external" +
               path.substr(external_prefix.size());
      }
    }
  }
  const size_t apps = path_data_root_.find("/files/apps/");
  if (apps != std::string::npos) {
    const std::string host_root = path_data_root_.substr(0, apps);
    if (path == host_root || path.rfind(host_root + "/", 0) == 0) {
      return "/.dexvm-denied-host-path";
    }
  }
  if (path.rfind("/sdcard/", 0) == 0) {
    path = "/storage/emulated/0/" + path.substr(8);
  }
  return path;
}

bool GuestSyscallDispatcher::ProjectProcessFile(const std::string &path,
                                                std::string *bytes) const {
  if (bytes == nullptr || path_package_name_.empty() ||
      path.rfind("/proc/", 0) != 0) {
    return false;
  }
  const uint32_t host_pid = static_cast<uint32_t>(::getpid());
  const uint32_t host_parent_pid = static_cast<uint32_t>(::getppid());
  const uint32_t pid = process_virtual_pid_ != 0 ? process_virtual_pid_
                                                  : host_pid;
  const uint32_t parent_pid =
      process_virtual_parent_pid_ != 0 ? process_virtual_parent_pid_
                                       : host_parent_pid;
  std::string suffix;
  if (path.rfind("/proc/self/", 0) == 0) {
    suffix = path.substr(11);
  } else if (path.rfind("/proc/thread-self/", 0) == 0) {
    suffix = path.substr(18);
  } else {
    const size_t slash = path.find('/', 6);
    if (slash == std::string::npos)
      return false;
    char *end = nullptr;
    const long requested_pid = std::strtol(path.c_str() + 6, &end, 10);
    const bool current_host =
        requested_pid == static_cast<long>(host_pid);
    const bool child_parent =
        path_forked_child_ &&
        requested_pid == static_cast<long>(host_parent_pid);
    if (end != path.c_str() + slash || (!current_host && !child_parent)) {
      return false;
    }
    suffix = path.substr(slash + 1);
  }
  const uint32_t uid = process_virtual_uid_ != 0
                           ? process_virtual_uid_
                           : static_cast<uint32_t>(::getuid());
  const uint32_t gid = uid;
  if (suffix == "cmdline") {
    bytes->assign(path_package_name_);
    bytes->push_back('\0');
    return true;
  }
  if (suffix == "comm") {
    *bytes = path_package_name_ + "\n";
    return true;
  }
  if (suffix == "status") {
    *bytes = "Name:\t" + path_package_name_ + "\nTgid:\t" +
             std::to_string(pid) + "\nPid:\t" + std::to_string(pid) +
             "\nPPid:\t" + std::to_string(parent_pid) + "\nTracerPid:\t0" +
             "\nUid:\t" + std::to_string(uid) + "\t" + std::to_string(uid) +
             "\t" + std::to_string(uid) + "\t" + std::to_string(uid) +
             "\nGid:\t" + std::to_string(gid) + "\t" + std::to_string(gid) +
             "\t" + std::to_string(gid) + "\t" + std::to_string(gid) + "\n";
    return true;
  }
  if (suffix == "attr/current") {
    *bytes = ReadHostText("/proc/self/attr/current");
    return true;
  }
  if (suffix.rfind("task/", 0) == 0 && suffix.size() >= 5 &&
      suffix.compare(suffix.size() - 5, 5, "/comm") == 0) {
    *bytes = path_package_name_ + "\n";
    return true;
  }
  if (suffix.rfind("task/", 0) == 0 && suffix.size() >= 7 &&
      suffix.compare(suffix.size() - 7, 7, "/status") == 0) {
    *bytes = "Name:\t" + path_package_name_ + "\nTgid:\t" +
             std::to_string(pid) + "\nPid:\t" + std::to_string(pid) +
             "\nUid:\t" + std::to_string(uid) + "\t" + std::to_string(uid) +
             "\t" + std::to_string(uid) + "\t" + std::to_string(uid) +
             "\nGid:\t" + std::to_string(gid) + "\t" + std::to_string(gid) +
             "\t" + std::to_string(gid) + "\t" + std::to_string(gid) + "\n";
    return true;
  }
  return false;
}

int GuestSyscallDispatcher::HostFd(uint64_t guest_fd) const {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  auto found = files_.find(guest_fd);
  return found == files_.end() ? -1 : found->second.host_fd;
}

uint64_t GuestSyscallDispatcher::AddGuestFd(int host_fd, bool owned) {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  uint64_t guest_fd = 0;
  while (files_.find(guest_fd) != files_.end())
    ++guest_fd;
  files_[guest_fd].host_fd = host_fd;
  files_[guest_fd].owned = owned;
  return guest_fd;
}

GuestSyscallResult GuestSyscallDispatcher::OpenAt(const Arguments &arguments) {
  const uint64_t raw_dirfd = arguments[0];
  const bool cwd = IsAtFdcwd(raw_dirfd);
  const int dirfd = cwd ? AT_FDCWD : HostFd(raw_dirfd);
  if (!cwd && dirfd < 0)
    return GuestSyscallResult::Error(EBADF);
  const std::string path = HostPath(ReadString(arguments[1]));
  if (path.empty())
    return GuestSyscallResult::Error(ENOENT);
  const std::string guest_path = ReadString(arguments[1]);
  std::string projected;
  if ((static_cast<int>(arguments[2]) & kLinuxOAccMode) == O_RDONLY &&
      ProjectProcessFile(guest_path, &projected)) {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    uint64_t guest_fd = 0;
    while (files_.find(guest_fd) != files_.end())
      ++guest_fd;
    FdEntry entry;
    entry.host_fd = -1;
    entry.virtual_data = std::move(projected);
    entry.guest_path = guest_path;
    files_[guest_fd] = std::move(entry);
    return GuestSyscallResult::Ok(guest_fd);
  }
  const int host_fd = ::openat(dirfd, path.c_str(),
                               HostOpenFlags(static_cast<int>(arguments[2])),
                               static_cast<mode_t>(arguments[3]));
  return host_fd < 0 ? GuestSyscallResult::Error(errno)
                     : GuestSyscallResult::Ok(AddGuestFd(host_fd, true));
}

GuestSyscallResult GuestSyscallDispatcher::Read(uint64_t fd, uint64_t address,
                                                uint64_t count) {
  int host_fd = -1;
  size_t virtual_offset = 0;
  std::string virtual_data;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
    if (host_fd < 0) {
      virtual_offset = found->second.virtual_offset;
      virtual_data = found->second.virtual_data;
    }
  }
  if (count == 0)
    return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsWritable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (host_fd < 0) {
    const size_t available =
        virtual_data.size() - std::min(virtual_offset, virtual_data.size());
    const size_t copied =
        std::min<size_t>(static_cast<size_t>(count), available);
    if (copied != 0 &&
        !address_space_.Write(address, virtual_data.data() + virtual_offset,
                              copied)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    found->second.virtual_offset += copied;
    return GuestSyscallResult::Ok(copied);
  }
  const ssize_t result =
      ::read(host_fd, reinterpret_cast<void *>(address), count);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Write(uint64_t fd, uint64_t address,
                                                 uint64_t count) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (count == 0)
    return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsReadable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const ssize_t result =
      ::write(host_fd, reinterpret_cast<const void *>(address), count);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Pread(uint64_t fd, uint64_t address,
                                                 uint64_t count,
                                                 uint64_t offset) {
  int host_fd = -1;
  std::string virtual_data;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
    virtual_data = found->second.virtual_data;
  }
  if (count == 0)
    return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsWritable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (host_fd < 0) {
    if (offset >= virtual_data.size())
      return GuestSyscallResult::Ok();
    const size_t copied =
        std::min<size_t>(static_cast<size_t>(count),
                         virtual_data.size() - static_cast<size_t>(offset));
    return address_space_.Write(address, virtual_data.data() + offset, copied)
               ? GuestSyscallResult::Ok(copied)
               : GuestSyscallResult::Error(EFAULT);
  }
  const ssize_t result =
      ::pread(host_fd, reinterpret_cast<void *>(address), count, offset);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Pwrite(uint64_t fd, uint64_t address,
                                                  uint64_t count,
                                                  uint64_t offset) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (count == 0)
    return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsReadable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const ssize_t result =
      ::pwrite(host_fd, reinterpret_cast<const void *>(address), count, offset);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Getdents64(uint64_t fd,
                                                      uint64_t output,
                                                      uint64_t count) {
  if (count == 0 || count > SIZE_MAX ||
      !address_space_.IsWritable(output, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  DIR *directory = nullptr;
  int host_fd = -1;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
    if (found->second.directory == nullptr) {
      const int duplicate = ::dup(host_fd);
      if (duplicate >= 0) {
        found->second.directory = ::fdopendir(duplicate);
        if (found->second.directory == nullptr)
          ::close(duplicate);
      }
    }
    directory = found->second.directory;
  }
  if (directory == nullptr)
    return GuestSyscallResult::Error(ENOTDIR);
  std::vector<uint8_t> bytes;
  bytes.reserve(static_cast<size_t>(count));
  errno = 0;
  while (dirent *entry = ::readdir(directory)) {
    const size_t name_length = std::strlen(entry->d_name);
    const size_t record_length = AlignUp(19 + name_length + 1, 8);
    if (bytes.size() + record_length > count)
      break;
    const size_t offset = bytes.size();
    bytes.resize(offset + record_length, 0);
    const uint64_t inode = static_cast<uint64_t>(entry->d_ino);
    const int64_t next_offset = static_cast<int64_t>(bytes.size());
    const uint16_t length = static_cast<uint16_t>(record_length);
    const uint8_t type =
#if defined(DT_UNKNOWN)
        static_cast<uint8_t>(entry->d_type);
#else
        0;
#endif
    std::memcpy(bytes.data() + offset, &inode, sizeof(inode));
    std::memcpy(bytes.data() + offset + 8, &next_offset, sizeof(next_offset));
    std::memcpy(bytes.data() + offset + 16, &length, sizeof(length));
    bytes[offset + 18] = type;
    std::memcpy(bytes.data() + offset + 19, entry->d_name, name_length);
  }
  if (bytes.empty() && errno != 0) {
    return GuestSyscallResult::Error(errno);
  }
  if (!bytes.empty() &&
      !address_space_.Write(output, bytes.data(), bytes.size())) {
    return GuestSyscallResult::Error(EFAULT);
  }
  return GuestSyscallResult::Ok(bytes.size());
}

GuestSyscallResult GuestSyscallDispatcher::Close(uint64_t fd) {
  FdEntry entry;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    entry = found->second;
    files_.erase(found);
  }
  if (entry.directory != nullptr)
    ::closedir(entry.directory);
  if (entry.owned && ::close(entry.host_fd) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Lseek(uint64_t fd, int64_t offset,
                                                 int whence) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  const off_t result = ::lseek(host_fd, static_cast<off_t>(offset), whence);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Fstat(uint64_t fd, uint64_t output) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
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

GuestSyscallResult GuestSyscallDispatcher::StatAt(const Arguments &arguments) {
  const bool cwd = IsAtFdcwd(arguments[0]);
  const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
  if (!cwd && dirfd < 0)
    return GuestSyscallResult::Error(EBADF);
  const std::string guest_path = ReadString(arguments[1]);
  const std::string path = HostPath(guest_path);
  if (!address_space_.IsWritable(arguments[2], 128)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (guest_path == "/proc/self" || guest_path == "/proc/thread-self" ||
      guest_path.rfind("/proc/self/task/", 0) == 0) {
    struct stat status {};
    const bool file =
        guest_path.size() >= 5 &&
        (guest_path.compare(guest_path.size() - 5, 5, "/comm") == 0 ||
         (guest_path.size() >= 7 &&
          guest_path.compare(guest_path.size() - 7, 7, "/status") == 0));
    status.st_mode =
        file ? (S_IFREG | 0444)
             : (guest_path == "/proc/self" || guest_path == "/proc/thread-self"
                    ? (S_IFLNK | 0777)
                    : (S_IFDIR | 0755));
    status.st_uid = ::getuid();
    status.st_gid = ::getgid();
    WriteGuestStat(address_space_, arguments[2], status);
    return GuestSyscallResult::Ok();
  }
  struct stat status;
  if (::fstatat(dirfd, path.c_str(), &status, static_cast<int>(arguments[3])) !=
      0) {
    return GuestSyscallResult::Error(errno);
  }
  WriteGuestStat(address_space_, arguments[2], status);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Statx(const Arguments &arguments) {
  const bool cwd = IsAtFdcwd(arguments[0]);
  const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
  if (!cwd && dirfd < 0)
    return GuestSyscallResult::Error(EBADF);
  const std::string guest_path = ReadString(arguments[1]);
  const std::string path = HostPath(guest_path);
  if (!address_space_.IsWritable(arguments[4], 256)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  struct stat status {};
  if (guest_path == "/proc/self" || guest_path == "/proc/thread-self" ||
      guest_path.rfind("/proc/self/task/", 0) == 0) {
    status.st_mode = S_IFDIR | 0755;
    status.st_uid = ::getuid();
    status.st_gid = ::getgid();
  } else if (::fstatat(dirfd, path.c_str(), &status,
                       static_cast<int>(arguments[2])) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  std::array<uint8_t, 256> output{};
  auto put32 = [&](size_t offset, uint32_t value) {
    std::memcpy(output.data() + offset, &value, sizeof(value));
  };
  auto put64 = [&](size_t offset, uint64_t value) {
    std::memcpy(output.data() + offset, &value, sizeof(value));
  };
  constexpr uint32_t kStatxBasicStats = 0x7ff;
  put32(0, kStatxBasicStats);
  put32(4, static_cast<uint32_t>(status.st_blksize));
  put32(16, static_cast<uint32_t>(status.st_nlink));
  put32(20, static_cast<uint32_t>(::getuid()));
  put32(24, static_cast<uint32_t>(::getgid()));
  std::memcpy(output.data() + 28, &status.st_mode, sizeof(status.st_mode));
  put64(32, static_cast<uint64_t>(status.st_ino));
  put64(40, static_cast<uint64_t>(status.st_size));
  put64(48, static_cast<uint64_t>(status.st_blocks));
#if defined(__APPLE__)
  put64(64, static_cast<uint64_t>(status.st_atimespec.tv_sec));
  put32(72, static_cast<uint32_t>(status.st_atimespec.tv_nsec));
  put64(80, static_cast<uint64_t>(status.st_birthtimespec.tv_sec));
  put32(88, static_cast<uint32_t>(status.st_birthtimespec.tv_nsec));
  put64(96, static_cast<uint64_t>(status.st_ctimespec.tv_sec));
  put32(104, static_cast<uint32_t>(status.st_ctimespec.tv_nsec));
  put64(112, static_cast<uint64_t>(status.st_mtimespec.tv_sec));
  put32(120, static_cast<uint32_t>(status.st_mtimespec.tv_nsec));
#else
  put64(64, static_cast<uint64_t>(status.st_atim.tv_sec));
  put32(72, static_cast<uint32_t>(status.st_atim.tv_nsec));
  put64(96, static_cast<uint64_t>(status.st_ctim.tv_sec));
  put32(104, static_cast<uint32_t>(status.st_ctim.tv_nsec));
  put64(112, static_cast<uint64_t>(status.st_mtim.tv_sec));
  put32(120, static_cast<uint32_t>(status.st_mtim.tv_nsec));
#endif
  put32(128, static_cast<uint32_t>(status.st_rdev >> 8));
  put32(132, static_cast<uint32_t>(status.st_rdev & 0xff));
  put32(136, static_cast<uint32_t>(status.st_dev >> 8));
  put32(140, static_cast<uint32_t>(status.st_dev & 0xff));
  address_space_.Write(arguments[4], output.data(), output.size());
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Mmap(const Arguments &arguments) {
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
  const int requested_protection =
      HostProtection(static_cast<int>(arguments[2]));
  if (!anonymous && (flags & kLinuxMapShared) != 0) {
    const long host_page_size = ::sysconf(_SC_PAGESIZE);
    if (host_page_size <= 0 ||
        (arguments[5] % static_cast<uint64_t>(host_page_size)) != 0) {
      return GuestSyscallResult::Error(EINVAL);
    }
    const int host_fd = HostFd(arguments[4]);
    if (host_fd < 0)
      return GuestSyscallResult::Error(EBADF);
    void *memory = ::mmap(nullptr, size, requested_protection, MAP_SHARED,
                          host_fd, static_cast<off_t>(arguments[5]));
    if (memory == MAP_FAILED)
      return GuestSyscallResult::Error(errno);
    if ((reinterpret_cast<uintptr_t>(memory) & (guest_page_size_ - 1)) != 0) {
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
  void *memory = address_space_.Reserve(
      size, anonymous ? requested_protection : (PROT_READ | PROT_WRITE),
      "guest-mmap", &error, GuestMemoryKind::kGeneric, 0, guest_page_size_);
  if (memory == nullptr)
    return GuestSyscallResult::Error(ENOMEM);
  if (!anonymous) {
    const int host_fd = HostFd(arguments[4]);
    if (host_fd < 0) {
      address_space_.Unmap(reinterpret_cast<uint64_t>(memory), size, nullptr);
      return GuestSyscallResult::Error(EBADF);
    }
    size_t consumed = 0;
    while (consumed < size) {
      const ssize_t read_size =
          ::pread(host_fd, static_cast<uint8_t *>(memory) + consumed,
                  size - consumed, static_cast<off_t>(arguments[5] + consumed));
      if (read_size < 0) {
        const int status = errno;
        address_space_.Unmap(reinterpret_cast<uint64_t>(memory), size, nullptr);
        return GuestSyscallResult::Error(status);
      }
      if (read_size == 0)
        break;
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
  const size_t size = static_cast<size_t>(AlignUp(length, guest_page_size_));
  return address_space_.Unmap(address, size, nullptr)
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(EINVAL);
}

GuestSyscallResult GuestSyscallDispatcher::Mprotect(uint64_t address,
                                                    uint64_t length,
                                                    int protection) {
  const size_t size = static_cast<size_t>(AlignUp(length, guest_page_size_));
  return address_space_.Protect(address, size, HostProtection(protection),
                                nullptr)
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(EINVAL);
}

GuestSyscallResult GuestSyscallDispatcher::Msync(uint64_t address,
                                                 uint64_t length, int flags) {
  if (!address_space_.Contains(address, length)) {
    return GuestSyscallResult::Error(ENOMEM);
  }
  return ::msync(reinterpret_cast<void *>(address), static_cast<size_t>(length),
                 flags) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Fcntl(uint64_t fd, int command,
                                                 uint64_t argument) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (command == F_DUPFD || command == F_DUPFD_CLOEXEC) {
    const int duplicate = ::fcntl(host_fd, command, argument);
    return duplicate < 0 ? GuestSyscallResult::Error(errno)
                         : GuestSyscallResult::Ok(AddGuestFd(duplicate, true));
  }
  const int result = ::fcntl(host_fd, command, argument);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Dup(uint64_t fd) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  const int duplicate = ::dup(host_fd);
  return duplicate < 0 ? GuestSyscallResult::Error(errno)
                       : GuestSyscallResult::Ok(AddGuestFd(duplicate, true));
}

GuestSyscallResult GuestSyscallDispatcher::Dup3(uint64_t old_fd,
                                                uint64_t new_fd) {
  if (old_fd == new_fd)
    return GuestSyscallResult::Error(EINVAL);
  const int host_old = HostFd(old_fd);
  if (host_old < 0)
    return GuestSyscallResult::Error(EBADF);
  Close(new_fd);
  const int host_new = ::dup(host_old);
  if (host_new < 0)
    return GuestSyscallResult::Error(errno);
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    files_[new_fd].host_fd = host_new;
    files_[new_fd].owned = true;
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
  return host_fd < 0 ? GuestSyscallResult::Error(errno)
                     : GuestSyscallResult::Ok(AddGuestFd(host_fd, true));
}

GuestSyscallResult GuestSyscallDispatcher::SocketPair(uint64_t output,
                                                      int domain, int type,
                                                      int protocol) {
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

GuestSyscallResult GuestSyscallDispatcher::Bind(uint64_t guest_fd,
                                                uint64_t address,
                                                uint64_t address_length) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (address_length > 4096 ||
      !address_space_.IsReadable(address, address_length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  return ::bind(host_fd, reinterpret_cast<const sockaddr *>(address),
                static_cast<socklen_t>(address_length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Listen(uint64_t guest_fd,
                                                  int backlog) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  return ::listen(host_fd, backlog) == 0 ? GuestSyscallResult::Ok()
                                         : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Accept(uint64_t guest_fd,
                                                  uint64_t address,
                                                  uint64_t address_length,
                                                  bool peer) {
  (void)peer;
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  socklen_t host_length = 0;
  sockaddr *host_address = nullptr;
  if (address_length != 0) {
    uint32_t guest_length = 0;
    if (!address_space_.ReadU32(address_length, &guest_length) ||
        guest_length > 4096 ||
        !address_space_.IsWritable(address, guest_length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    host_length = guest_length;
    host_address = reinterpret_cast<sockaddr *>(address);
  }
  const int accepted = ::accept(
      host_fd, host_address, host_address == nullptr ? nullptr : &host_length);
  if (accepted < 0)
    return GuestSyscallResult::Error(errno);
  if (host_address != nullptr) {
    address_space_.WriteU32(address_length, host_length);
  }
  return GuestSyscallResult::Ok(AddGuestFd(accepted, true));
}

GuestSyscallResult GuestSyscallDispatcher::SocketName(uint64_t guest_fd,
                                                      uint64_t address,
                                                      uint64_t address_length,
                                                      bool peer) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  uint32_t guest_length = 0;
  if (address_length == 0 ||
      !address_space_.ReadU32(address_length, &guest_length) ||
      guest_length > 4096 ||
      !address_space_.IsWritable(address, guest_length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  socklen_t host_length = guest_length;
  const int status =
      peer ? ::getpeername(host_fd, reinterpret_cast<sockaddr *>(address),
                           &host_length)
           : ::getsockname(host_fd, reinterpret_cast<sockaddr *>(address),
                           &host_length);
  if (status != 0)
    return GuestSyscallResult::Error(errno);
  address_space_.WriteU32(address_length, host_length);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Connect(uint64_t guest_fd,
                                                   uint64_t address,
                                                   uint64_t address_length) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (address_length > 4096 ||
      !address_space_.IsReadable(address, address_length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  return ::connect(host_fd, reinterpret_cast<const sockaddr *>(address),
                   static_cast<socklen_t>(address_length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::SendTo(uint64_t guest_fd, uint64_t buffer,
                               uint64_t length, int flags, uint64_t address,
                               uint64_t address_length, bool receive) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if ((receive ? !address_space_.IsWritable(buffer, length)
               : !address_space_.IsReadable(buffer, length)) ||
      (address != 0 && address_length > 4096)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const ssize_t result =
      receive
          ? ::recvfrom(
                host_fd, reinterpret_cast<void *>(buffer), length, flags,
                address == 0 ? nullptr : reinterpret_cast<sockaddr *>(address),
                address == 0 ? nullptr
                             : reinterpret_cast<socklen_t *>(address_length))
          : ::sendto(host_fd, reinterpret_cast<const void *>(buffer), length,
                     flags,
                     address == 0 ? nullptr
                                  : reinterpret_cast<const sockaddr *>(address),
                     static_cast<socklen_t>(address_length));
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult
GuestSyscallDispatcher::SetSockOpt(uint64_t guest_fd, int level, int option,
                                   uint64_t value, uint64_t length, bool get) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (get) {
    socklen_t host_length = static_cast<socklen_t>(length);
    return ::getsockopt(host_fd, level, option, reinterpret_cast<void *>(value),
                        &host_length) == 0
               ? GuestSyscallResult::Ok()
               : GuestSyscallResult::Error(errno);
  }
  return ::setsockopt(host_fd, level, option,
                      reinterpret_cast<const void *>(value),
                      static_cast<socklen_t>(length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Shutdown(uint64_t guest_fd,
                                                    int how) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  return ::shutdown(host_fd, how) == 0 ? GuestSyscallResult::Ok()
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

GuestSyscallResult GuestSyscallDispatcher::MemfdCreate(uint64_t name_address) {
  (void)name_address;
  char path[] = "/tmp/dexvm-memfd-XXXXXX";
  const int host_fd = ::mkstemp(path);
  if (host_fd < 0)
    return GuestSyscallResult::Error(errno);
  ::unlink(path);
  return GuestSyscallResult::Ok(AddGuestFd(host_fd, true));
}

GuestSyscallResult
GuestSyscallDispatcher::FaccessAt(const Arguments &arguments) {
  const bool cwd = IsAtFdcwd(arguments[0]);
  const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
  if (!cwd && dirfd < 0)
    return GuestSyscallResult::Error(EBADF);
  const std::string path = HostPath(ReadString(arguments[1]));
  return ::faccessat(dirfd, path.c_str(), static_cast<int>(arguments[2]),
                     static_cast<int>(arguments[3])) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::ReadlinkAt(const Arguments &arguments) {
  const bool cwd = IsAtFdcwd(arguments[0]);
  const int dirfd = cwd ? AT_FDCWD : HostFd(arguments[0]);
  if (!cwd && dirfd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (arguments[3] > SIZE_MAX ||
      !address_space_.IsWritable(arguments[2], arguments[3])) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const std::string guest_path = ReadString(arguments[1]);
  std::string path = HostPath(guest_path);
  constexpr const char *kFdPrefix = "/proc/self/fd/";
  if (guest_path.rfind(kFdPrefix, 0) == 0) {
    char *end = nullptr;
    const unsigned long guest_fd =
        std::strtoul(guest_path.c_str() + std::strlen(kFdPrefix), &end, 10);
    if (end != nullptr && *end == '\0') {
      const int host_fd = HostFd(guest_fd);
      if (host_fd < 0) {
        std::lock_guard<std::mutex> lock(fd_mutex_);
        auto entry = files_.find(guest_fd);
        if (entry == files_.end() || entry->second.virtual_data.empty()) {
          return GuestSyscallResult::Error(EBADF);
        }
        const std::string link = entry->second.guest_path;
        if (link.size() > arguments[3]) {
          return GuestSyscallResult::Error(ERANGE);
        }
        address_space_.Write(arguments[2], link.c_str(), link.size());
        return GuestSyscallResult::Ok(link.size());
      }
      path = std::string("/proc/self/fd/") + std::to_string(host_fd);
    }
  }
  const ssize_t result =
      ::readlinkat(dirfd, path.c_str(), reinterpret_cast<char *>(arguments[2]),
                   static_cast<size_t>(arguments[3]));
  if (result > 0 && guest_path.rfind(kFdPrefix, 0) == 0) {
    std::vector<char> value(static_cast<size_t>(result) + 1, '\0');
    address_space_.Read(arguments[2], value.data(),
                        static_cast<size_t>(result));
    constexpr const char *kHostAlias = "/data/data/com.dexvm.host";
    constexpr const char *kHostCanonical = "/data/user/0/com.dexvm.host";
    const std::string resolved(value.data());
    if (resolved.rfind(kHostAlias, 0) == 0) {
      const std::string rewritten = std::string(kHostCanonical) +
                                    resolved.substr(std::strlen(kHostAlias));
      if (rewritten.size() <= arguments[3]) {
        address_space_.Write(arguments[2], rewritten.c_str(), rewritten.size());
        return GuestSyscallResult::Ok(rewritten.size());
      }
    }
  }
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Ftruncate(uint64_t fd,
                                                     uint64_t length) {
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  return ::ftruncate(host_fd, static_cast<off_t>(length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Ioctl(uint64_t guest_fd,
                                                 uint64_t request,
                                                 uint64_t argument) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  const int result = ::ioctl(host_fd, static_cast<unsigned long>(request),
                             reinterpret_cast<void *>(argument));
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(
                          static_cast<uint64_t>(static_cast<int64_t>(result)));
}

GuestSyscallResult GuestSyscallDispatcher::InotifyInit(int flags) {
#if DEXVM_HAS_INOTIFY
  const int host_fd = ::inotify_init1(flags);
  return host_fd < 0 ? GuestSyscallResult::Error(errno)
                     : GuestSyscallResult::Ok(AddGuestFd(host_fd, true));
#else
  (void)flags;
  return GuestSyscallResult::Error(ENOSYS);
#endif
}

GuestSyscallResult
GuestSyscallDispatcher::InotifyAddWatch(uint64_t guest_fd,
                                        uint64_t path_address, uint32_t mask) {
#if DEXVM_HAS_INOTIFY
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  const std::string path = HostPath(ReadString(path_address));
  const int watch = ::inotify_add_watch(host_fd, path.c_str(), mask);
  return watch < 0 ? GuestSyscallResult::Error(errno)
                   : GuestSyscallResult::Ok(static_cast<uint64_t>(watch));
#else
  (void)guest_fd;
  (void)path_address;
  (void)mask;
  return GuestSyscallResult::Error(ENOSYS);
#endif
}

GuestSyscallResult GuestSyscallDispatcher::InotifyRmWatch(uint64_t guest_fd,
                                                          int watch) {
#if DEXVM_HAS_INOTIFY
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  return ::inotify_rm_watch(host_fd, watch) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
#else
  (void)guest_fd;
  (void)watch;
  return GuestSyscallResult::Error(ENOSYS);
#endif
}

} // namespace dexvm::nativevm
