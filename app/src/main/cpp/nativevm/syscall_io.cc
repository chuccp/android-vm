#include <atomic>
#include "memory/clean_page_reclaimer.h"
#include <android/log.h>
#include <poll.h>
#include <sys/stat.h>
#include "runtime_lib/diag_log.h"
#include "nativevm/syscall_runtime.h"
#include "nativevm/vm_signal.h"
#include "nativevm/syscall_internal.h"

#include <sys/mman.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/prctl.h>
#ifndef PR_SET_VMA
#define PR_SET_VMA 0x53564d41
#endif
#ifndef PR_SET_VMA_ANON_NAME
#define PR_SET_VMA_ANON_NAME 0
#endif
#endif

#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

namespace nestvm::nativevm {
static bool DbLogMatch(const std::string& p) {
  return p.find("gb_v6.ans") != std::string::npos;
}
static void DbLog(const char* op, const std::string& path, long long a, long long b, long long rc) {
  static std::mutex mu;
  static std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
  static long long reads = 0, writes = 0, rbytes = 0, wbytes = 0;
  static std::atomic<int> n{0};
  std::lock_guard<std::mutex> lock(mu);
  if (strcmp(op, "read") == 0) { ++reads; if (rc > 0) rbytes += rc; }
  if (strcmp(op, "write") == 0) { ++writes; if (rc > 0) wbytes += rc; }
  const auto now = std::chrono::steady_clock::now();
  if (now - last >= std::chrono::seconds(1)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmDbgIO", "sum read=%lld rbytes=%lld write=%lld wbytes=%lld ms=%lld",
        reads, rbytes, writes, wbytes, (long long)std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count());
    reads = writes = rbytes = wbytes = 0; last = now;
  }
  if ((strcmp(op, "read") != 0 && strcmp(op, "write") != 0) && n.fetch_add(1) < 100)
    __android_log_print(ANDROID_LOG_INFO, "NestVmDbgIO", "%s %s a=%lld b=%lld rc=%lld", op, path.c_str(), a, b, rc);
}

using namespace syscall_internal;

namespace {

// 诊断：给匿名映射打内核 VMA 名（内核 5.17+ PR_SET_VMA_ANON_NAME），smaps 里会显示
// 为 [anon:名字]。否则 guest 预留/堆区在 smaps 里全是无名 [anon]，无法归因。失败无
// 副作用。debug.nestvm.vmaname=1 开启。
void NameAnonVma(void* base, size_t size, const char* name) {
#if defined(__linux__)
  static const bool enabled = []() {
#if defined(__ANDROID__)
    char prop[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.vmaname", prop) > 0 && prop[0] == '1';
#else
    return false;
#endif
  }();
  // prctl(PR_SET_VMA_ANON_NAME) 要拿进程级 mmap 写锁。实测放在每条 guest mmap 的
  // 热路径上会把 176 个线程的缺页全部串行化：compiles 从约 8 万/秒掉到约 300/秒，
  // VMA 数从约 7000 涨到 9083（命名后相邻匿名 VMA 不再合并）。只给 >=1MB 的映射
  // 命名，调用次数从「每条 mmap」降到几百次量级。
  constexpr size_t kNameMinBytes = size_t{1} << 20;
  if (!enabled || base == nullptr || size < kNameMinBytes || name == nullptr ||
      name[0] == '\0') {
    return;
  }
  ::prctl(PR_SET_VMA, PR_SET_VMA_ANON_NAME,
          reinterpret_cast<unsigned long>(base), static_cast<unsigned long>(size),
          reinterpret_cast<unsigned long>(name));
#else
  (void)base;
  (void)size;
  (void)name;
#endif
}

bool ProcPathIsLiveMaps(const std::string& path) {
  if (path.rfind("/proc/", 0) != 0) return false;
  // Linux 的 /proc/<pid>/maps 与 smaps 在 read() 时由 seq_file 即时生成，不能
  // 在 open() 时快照：加固库会先 mmap 临时页、再读 /proc/self/maps，中间可能
  // munmap；open 时快照会让它拿到已失效的 VMA 并解引用（某加固壳实测就死在读取已 munmap 的匿名 RWX 页）。改成首次 read() 时生成快照。
  const size_t n = path.size();
  if (n >= 5 && path.compare(n - 5, 5, "/maps") == 0) return true;
  if (n >= 6 && path.compare(n - 6, 6, "/smaps") == 0) return true;
  return false;
}

bool SyscallCancelled(GuestThreadManager& threads) {
  GuestThread* thread = threads.Current();
  return thread != nullptr && thread->should_cancel_at_point();
}
bool WaitHostFdReady(int host_fd, short events, GuestThreadManager& threads) {
  for (;;) {
    if (SyscallCancelled(threads)) return false;
    pollfd p{};
    p.fd = host_fd;
    p.events = events;
    const int pr = ::poll(&p, 1, 20);
    if (pr < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (pr > 0) return !SyscallCancelled(threads);
  }
}
}  // namespace

GuestSyscallResult GuestSyscallDispatcher::OpenAt(const Arguments &arguments) {
  const uint64_t raw_dirfd = arguments[0];
  const std::string guest_path = ReadString(arguments[1]);
  if (guest_path.empty()) return GuestSyscallResult::Error(ENOENT);
  if (guest_path == "/dev/ashmem") {
    return OpenAshmem(static_cast<int>(arguments[2]));
  }
  if (guest_path == "/dev/full") {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    uint64_t guest_fd = 0;
    while (files_.find(guest_fd) != files_.end()) ++guest_fd;
    FdEntry entry;
    entry.guest_path = guest_path;
    entry.flags = static_cast<int>(arguments[2]);
    entry.device = VirtualDevice::kFull;
    files_[guest_fd] = std::move(entry);
    return GuestSyscallResult::Ok(guest_fd);
  }
  if (guest_path == "/dev/tty") {
    return GuestSyscallResult::Error(ENXIO);
  }
  const auto add_virtual_directory =
      [&](std::vector<std::string> names) -> GuestSyscallResult {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    uint64_t guest_fd = 0;
    while (files_.find(guest_fd) != files_.end()) ++guest_fd;
    FdEntry entry;
    entry.guest_path = guest_path;
    entry.virtual_directory = true;
    entry.virtual_names = std::move(names);
    files_[guest_fd] = std::move(entry);
    return GuestSyscallResult::Ok(guest_fd);
  };
  const uint32_t virtual_pid =
      process_virtual_pid_ != 0 ? process_virtual_pid_
                                : static_cast<uint32_t>(::getpid());
  const std::vector<std::string> task_roots = {
      "/proc/self/task", "/proc/thread-self/task",
      "/proc/" + std::to_string(virtual_pid) + "/task"};
  for (const std::string &task_root : task_roots) {
    if (guest_path == task_root) {
      std::vector<uint32_t> tids;
      for (GuestThread *task : threads_.SnapshotThreads()) {
        if (task != nullptr) tids.push_back(task->tid());
      }
      std::sort(tids.begin(), tids.end());
      std::vector<std::string> names = {".", ".."};
      for (uint32_t tid : tids) names.push_back(std::to_string(tid));
      return add_virtual_directory(std::move(names));
    }
    const std::string prefix = task_root + "/";
    if (guest_path.rfind(prefix, 0) != 0) continue;
    char *end = nullptr;
    const unsigned long tid =
        std::strtoul(guest_path.c_str() + prefix.size(), &end, 10);
    if (end == nullptr || tid > UINT32_MAX ||
        threads_.Find(static_cast<uint32_t>(tid)) == nullptr) {
      return GuestSyscallResult::Error(ENOENT);
    }
    if (*end == '\0') {
      return add_virtual_directory({".", "..", "comm", "stat", "status"});
    }
    if (*end == '/') break;
    return GuestSyscallResult::Error(ENOENT);
  }
  if (guest_path == "/proc/self/fd" ||
      guest_path == "/proc/thread-self/fd" ||
      guest_path == "/proc/self/fdinfo" ||
      guest_path == "/proc/thread-self/fdinfo") {
    const std::vector<uint64_t> guest_fds = GuestFdNumbers();
    std::lock_guard<std::mutex> lock(fd_mutex_);
    uint64_t guest_fd = 0;
    while (files_.find(guest_fd) != files_.end()) ++guest_fd;
    FdEntry entry;
    entry.guest_path = guest_path;
    entry.virtual_directory = true;
    entry.virtual_names = {".", ".."};
    for (uint64_t listed_fd : guest_fds) {
      entry.virtual_names.push_back(std::to_string(listed_fd));
    }
    entry.virtual_names.push_back(std::to_string(guest_fd));
    files_[guest_fd] = std::move(entry);
    return GuestSyscallResult::Ok(guest_fd);
  }
  constexpr const char *kFdPrefix = "/proc/self/fd/";
  if (guest_path.rfind(kFdPrefix, 0) == 0) {
    char *end = nullptr;
    const unsigned long guest_fd =
        std::strtoul(guest_path.c_str() + std::strlen(kFdPrefix), &end, 10);
    if (end == nullptr || *end != '\0') {
      return GuestSyscallResult::Error(ENOENT);
    }
    FdEntry entry;
    {
      std::lock_guard<std::mutex> lock(fd_mutex_);
      auto found = files_.find(guest_fd);
      if (found == files_.end()) return GuestSyscallResult::Error(ENOENT);
      entry = found->second;
    }
    if (entry.host_fd >= 0) {
      const int duplicate = ::dup(entry.host_fd);
      return duplicate < 0
                 ? GuestSyscallResult::Error(errno)
                 : GuestSyscallResult::Ok(
                       AddGuestFd(duplicate, true, entry.guest_path,
                                  static_cast<int>(arguments[2])));
    }
    std::lock_guard<std::mutex> lock(fd_mutex_);
    uint64_t duplicated_fd = 0;
    while (files_.find(duplicated_fd) != files_.end()) ++duplicated_fd;
    entry.virtual_offset = 0;
    entry.flags = static_cast<int>(arguments[2]);
    files_[duplicated_fd] = std::move(entry);
    return GuestSyscallResult::Ok(duplicated_fd);
  }
  std::string projected;
  if ((static_cast<int>(arguments[2]) & kLinuxOAccMode) == O_RDONLY &&
      ProjectProcessFile(guest_path, &projected)) {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    uint64_t guest_fd = 0;
    while (files_.find(guest_fd) != files_.end())
      ++guest_fd;
    FdEntry entry;
    entry.host_fd = -1;
    // /proc/self/maps 等延迟到首次 read() 再生成，避免 open 时快照过期。
    if (!ProcPathIsLiveMaps(guest_path)) {
      entry.virtual_data = std::move(projected);
    } else {
      __android_log_print(ANDROID_LOG_INFO, "NestVmMapsIO",
                          "open maps path=%s tid=%d",
                          guest_path.c_str(), (int)::gettid());
    }
    entry.guest_path = guest_path;
#if defined(__ANDROID__)
    if (nestvm::runtime::VerboseDiagnosticsEnabled() && guest_path == "/proc/self/status") {
      static std::atomic<int> status_open_logs{0};
      if (status_open_logs.fetch_add(1) < 6) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmStatLog",
                            "openat status fd=%llu len=%zu tid=%d",
                            (unsigned long long)guest_fd,
                            entry.virtual_data.size(), (int)::gettid());
      }
    }
#endif
    files_[guest_fd] = std::move(entry);
    return GuestSyscallResult::Ok(guest_fd);
  }
  const ResolvedPath resolved =
      ResolvePath(raw_dirfd, guest_path,
                  (arguments[2] & kLinuxONofollow) == 0,
                  (arguments[2] & kLinuxOAccMode) != O_RDONLY ||
                      (arguments[2] &
                       (kLinuxOCreat | kLinuxOTrunc)) != 0);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
  bool creating_new_file = false;
  if ((arguments[2] & kLinuxOCreat) != 0) {
    struct stat existing {};
    if (::stat(resolved.host_path.c_str(), &existing) != 0 && errno == ENOENT) {
      creating_new_file = true;
    }
  }
  const bool odbg = DbLogMatch(guest_path);
  const int host_fd = ::openat(AT_FDCWD, resolved.host_path.c_str(),
                               HostOpenFlags(static_cast<int>(arguments[2])),
                               static_cast<mode_t>(arguments[3]));
  if (odbg) DbLog("openat", guest_path, (long long)arguments[2], host_fd, host_fd < 0 ? -errno : host_fd);
#if defined(__ANDROID__)
  if (nestvm::runtime::VerboseDiagnosticsEnabled() &&
      (guest_path.find("/fonts/") != std::string::npos ||
       guest_path.find(".ttf") != std::string::npos ||
       guest_path.find(".ttc") != std::string::npos ||
       guest_path.find(".otf") != std::string::npos ||
       guest_path.find(".font") != std::string::npos)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmFontFile",
                        "open guest='%s' host='%s' fd=%d",
                        guest_path.c_str(), resolved.host_path.c_str(), host_fd);
  }
  if (guest_path.find(".apk") != std::string::npos)
    __android_log_print(ANDROID_LOG_INFO, "NestVmOpenT", "guest=%s host=%s fd=%d",
                        guest_path.c_str(), resolved.host_path.c_str(), host_fd);
#endif
  if (host_fd < 0) return GuestSyscallResult::Error(errno);
  if (creating_new_file) {
    const mode_t guest_mode =
        static_cast<mode_t>(arguments[3] & ~process_umask_);
    if (::fchmod(host_fd, guest_mode) != 0) {
      const int status = errno;
      ::close(host_fd);
      return GuestSyscallResult::Error(status);
    }
  }
  return GuestSyscallResult::Ok(
      AddGuestFd(host_fd, true, guest_path, static_cast<int>(arguments[2])));
}

GuestSyscallResult
GuestSyscallDispatcher::OpenAt2(const Arguments &arguments) {
  struct GuestOpenHow {
    uint64_t flags;
    uint64_t mode;
    uint64_t resolve;
  };
  static_assert(sizeof(GuestOpenHow) == 24, "Guest open_how ABI changed");
  constexpr uint64_t kResolveNoXdev = 0x01;
  constexpr uint64_t kResolveNoMagiclinks = 0x02;
  constexpr uint64_t kResolveNoSymlinks = 0x04;
  constexpr uint64_t kResolveBeneath = 0x08;
  constexpr uint64_t kResolveInRoot = 0x10;
  constexpr uint64_t kResolveCached = 0x20;
  constexpr uint64_t kResolveKnown =
      kResolveNoXdev | kResolveNoMagiclinks | kResolveNoSymlinks |
      kResolveBeneath | kResolveInRoot | kResolveCached;
  constexpr uint64_t kGuestOTmpfile = 020000000;

  const uint64_t size = arguments[3];
  if (size < sizeof(GuestOpenHow) || size > 4096 ||
      !address_space_.IsReadable(arguments[2], size)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  GuestOpenHow how{};
  if (!address_space_.Read(arguments[2], &how, sizeof(how))) {
    return GuestSyscallResult::Error(EFAULT);
  }
  for (uint64_t offset = sizeof(how); offset < size; ++offset) {
    uint8_t extra = 0;
    if (!address_space_.ReadU8(arguments[2] + offset, &extra)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    if (extra != 0) return GuestSyscallResult::Error(E2BIG);
  }
  if ((how.resolve & ~kResolveKnown) != 0 ||
      (how.resolve & kResolveNoSymlinks) != 0) {
    return GuestSyscallResult::Error(ENOTSUP);
  }
  if (how.flags > UINT32_MAX || how.mode > UINT32_MAX ||
      (how.flags & kGuestOTmpfile) != 0) {
    return GuestSyscallResult::Error(ENOTSUP);
  }
  const Arguments open_arguments{
      arguments[0], arguments[1], how.flags, how.mode, UINT64_MAX, 0};
  return OpenAt(open_arguments);
}

GuestSyscallResult
GuestSyscallDispatcher::MknodAt(const Arguments &arguments) {
  const mode_t mode = static_cast<mode_t>(arguments[2]);
  const mode_t type = mode & S_IFMT;
  if (type != 0 && type != S_IFREG && type != S_IFIFO) {
    return GuestSyscallResult::Error(EPERM);
  }
  if (arguments[3] != 0) return GuestSyscallResult::Error(EINVAL);
  const ResolvedPath resolved =
      ResolvePath(arguments[0], ReadString(arguments[1]), false, true);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
  const mode_t guest_mode =
      static_cast<mode_t>((mode & 0777) & ~process_umask_);
  if (type == S_IFIFO) {
    if (::mkfifo(resolved.host_path.c_str(), guest_mode) != 0) {
      return GuestSyscallResult::Error(errno);
    }
  } else {
    const int host_fd =
        ::open(resolved.host_path.c_str(), O_WRONLY | O_CREAT | O_EXCL,
               guest_mode);
    if (host_fd < 0) return GuestSyscallResult::Error(errno);
    ::close(host_fd);
  }
  if (::chmod(resolved.host_path.c_str(), guest_mode) != 0) {
    const int status = errno;
    ::unlink(resolved.host_path.c_str());
    return GuestSyscallResult::Error(status);
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Read(uint64_t fd, uint64_t address,
                                                uint64_t count) {
  int host_fd = -1;
  size_t virtual_offset = 0;
  std::string virtual_data;
  std::string virtual_guest_path;
  std::string read_path;
  int flags = 0;
  std::shared_ptr<EventState> event;
  std::shared_ptr<TimerState> timer;
  std::shared_ptr<SignalFdState> signal_fd;
  VirtualDevice device = VirtualDevice::kNone;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
    flags = found->second.flags;
    read_path = found->second.guest_path;
    event = found->second.event;
    timer = found->second.timer;
    signal_fd = found->second.signal_fd;
    device = found->second.device;
    if (host_fd < 0) {
      virtual_offset = found->second.virtual_offset;
      virtual_data = found->second.virtual_data;
      virtual_guest_path = found->second.guest_path;
    }
  }
  if (count == 0)
    return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsWritable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (SyscallCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
  if (device == VirtualDevice::kFull) {
    static const std::array<uint8_t, 64 * 1024> zeros{};
    uint64_t offset = 0;
    while (offset < count) {
      const size_t chunk = static_cast<size_t>(
          std::min<uint64_t>(zeros.size(), count - offset));
      if (!address_space_.Write(address + offset, zeros.data(), chunk)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      offset += chunk;
    }
    return GuestSyscallResult::Ok(count);
  }
  if (event != nullptr) {
    if (count < sizeof(uint64_t)) return GuestSyscallResult::Error(EINVAL);
    std::unique_lock<std::mutex> lock(event->mutex);
    while (event->counter == 0) {
      if ((flags & kLinuxONonblock) != 0) {
        return GuestSyscallResult::Error(EAGAIN);
      }
      if (SyscallCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
      event->changed.wait_for(lock, std::chrono::milliseconds(20));
    }
    const uint64_t value = event->semaphore ? 1 : event->counter;
    event->counter -= value;
    lock.unlock();
    address_space_.WriteU64(address, value);
    return GuestSyscallResult::Ok(sizeof(uint64_t));
  }
  if (timer != nullptr) {
    if (count < sizeof(uint64_t)) return GuestSyscallResult::Error(EINVAL);
    std::unique_lock<std::mutex> lock(timer->mutex);
    auto now = std::chrono::steady_clock::now();
    RefreshTimer(*timer, now);
    while (timer->expirations == 0) {
      if ((flags & kLinuxONonblock) != 0) {
        return GuestSyscallResult::Error(EAGAIN);
      }
      if (!timer->armed) return GuestSyscallResult::Error(EAGAIN);
      if (SyscallCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
      const auto slice = now + std::chrono::milliseconds(20);
      timer->changed.wait_until(lock, timer->next < slice ? timer->next : slice);
      now = std::chrono::steady_clock::now();
      RefreshTimer(*timer, now);
    }
    const uint64_t value = timer->expirations;
    timer->expirations = 0;
    if (!timer->interval_timer) timer->armed = false;
    lock.unlock();
    address_space_.WriteU64(address, value);
    return GuestSyscallResult::Ok(sizeof(uint64_t));
  }
  if (signal_fd != nullptr) {
    constexpr size_t kSignalFdInfoSize = 128;
    if (count < kSignalFdInfoSize ||
        !address_space_.IsWritable(address, kSignalFdInfoSize)) {
      return GuestSyscallResult::Error(EINVAL);
    }
    if (signals_ == nullptr) return GuestSyscallResult::Error(EBADF);
    uint32_t signal_number = 0;
    if (!signals_->WaitForPendingSignal(
            signal_fd->mask, (flags & kLinuxONonblock) != 0,
            &signal_number)) {
      return GuestSyscallResult::Error(EAGAIN);
    }
    std::array<uint8_t, kSignalFdInfoSize> info{};
    auto put32 = [&](size_t offset, uint32_t value) {
      std::memcpy(info.data() + offset, &value, sizeof(value));
    };
    put32(0, signal_number);
    put32(4, 0);
    put32(8, 0);
    put32(16, process_virtual_pid_);
    put32(20, process_virtual_uid_);
    address_space_.Write(address, info.data(), info.size());
    return GuestSyscallResult::Ok(info.size());
  }
  if (host_fd < 0) {
    if (ProcPathIsLiveMaps(virtual_guest_path) &&
        (virtual_offset == 0 || virtual_data.empty())) {
      const bool smaps = virtual_guest_path.size() >= 6 &&
                         virtual_guest_path.compare(
                             virtual_guest_path.size() - 6, 6, "/smaps") == 0;
      virtual_data =
          syscall_internal::GuestMapsDocument(address_space_, smaps);
      __android_log_print(ANDROID_LOG_INFO, "NestVmMapsIO",
                          "read maps fd=%llu path=%s len=%zu tid=%d",
                          (unsigned long long)fd, virtual_guest_path.c_str(),
                          virtual_data.size(), (int)::gettid());
#if defined(__ANDROID__)
      if (virtual_data.size() < 6000) {
        static std::atomic<int> map_dumps{0};
        if (map_dumps.fetch_add(1) < 4) {
          std::string flat;
          flat.reserve(virtual_data.size());
          for (char c : virtual_data) flat.push_back(c == '\n' ? '|' : c);
          for (size_t off = 0; off < flat.size(); off += 700) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmMapsDump", "part=%zu %s",
                                off, flat.substr(off, 700).c_str());
          }
        }
      }
#endif
      std::lock_guard<std::mutex> lock(fd_mutex_);
      auto found = files_.find(fd);
      if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
      found->second.virtual_data = virtual_data;
    }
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
  if ((flags & kLinuxONonblock) == 0) {
    struct stat st{};
    const bool regular = ::fstat(host_fd, &st) == 0 && S_ISREG(st.st_mode);
    if (!regular && !WaitHostFdReady(host_fd, POLLIN, threads_)) {
      return GuestSyscallResult::Error(SyscallCancelled(threads_) ? EINTR : errno);
    }
  }
  const ssize_t result =
      ::read(host_fd, reinterpret_cast<void *>(address), count);
  if (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
    NotifyFdWouldBlock(fd, kGuestEpollIn);
  }
  if (DbLogMatch(read_path)) DbLog("read", read_path, (long long)count, (long long)fd, result < 0 ? -errno : result);
#if defined(__ANDROID__)
  if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
    struct stat st{};
    if (::fstat(host_fd, &st) == 0 && S_ISSOCK(st.st_mode)) {
      static std::atomic<uint64_t> rd_logs{0};
      if (rd_logs.fetch_add(1) < 600) {
        const unsigned char* p = reinterpret_cast<const unsigned char*>(address);
        __android_log_print(ANDROID_LOG_INFO, "NestVmNetIO",
                            "read gfd=%llu hfd=%d len=%llu flags=0x%x rc=%zd err=%d buf=%02x%02x%02x%02x%02x%02x%02x%02x",
                            static_cast<unsigned long long>(fd), host_fd,
                            static_cast<unsigned long long>(count), flags,
                            result, result < 0 ? errno : 0,
                            result > 0 ? p[0] : 0, result > 1 ? p[1] : 0,
                            result > 2 ? p[2] : 0, result > 3 ? p[3] : 0,
                            result > 4 ? p[4] : 0, result > 5 ? p[5] : 0,
                            result > 6 ? p[6] : 0, result > 7 ? p[7] : 0);
      }
    }
  }
#endif
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Write(uint64_t fd, uint64_t address,
                                                 uint64_t count) {
std::shared_ptr<EventState> event;
  bool timer = false;
  bool signal_fd = false;
  int flags = 0;
  std::shared_ptr<MemfdState> memfd;
  VirtualDevice device = VirtualDevice::kNone;
  std::string wr_path;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found != files_.end()) {
      event = found->second.event;
      timer = found->second.timer != nullptr;
      signal_fd = found->second.signal_fd != nullptr;
      flags = found->second.flags;
      memfd = found->second.memfd;
      device = found->second.device;
      wr_path = found->second.guest_path;
    }
  }
  if (timer || signal_fd) return GuestSyscallResult::Error(EINVAL);
  if (event != nullptr) {
    if (count < sizeof(uint64_t) ||
        !address_space_.IsReadable(address, sizeof(uint64_t))) {
      return GuestSyscallResult::Error(EINVAL);
    }
    uint64_t value = 0;
    address_space_.ReadU64(address, &value);
    constexpr uint64_t kMaximum = 0xfffffffffffffffeull;
    if (value > kMaximum) return GuestSyscallResult::Error(EINVAL);
    std::unique_lock<std::mutex> lock(event->mutex);
    const auto can_add = [&] { return value <= kMaximum - event->counter; };
    while (!can_add()) {
      if ((flags & kLinuxONonblock) != 0) {
        return GuestSyscallResult::Error(EAGAIN);
      }
      if (SyscallCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
      event->changed.wait_for(lock, std::chrono::milliseconds(20));
    }
    event->counter += value;
    event->changed.notify_all();
    return GuestSyscallResult::Ok(sizeof(uint64_t));
  }
  if (device == VirtualDevice::kFull) {
    if (count == 0) return GuestSyscallResult::Ok();
    if (count > SIZE_MAX || !address_space_.IsReadable(address, count)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    return GuestSyscallResult::Error(ENOSPC);
  }
  if (memfd != nullptr) {
    std::lock_guard<std::mutex> lock(memfd->mutex);
    if ((memfd->seals & (kMemfdSealWrite | kMemfdSealFutureWrite)) != 0) {
      return GuestSyscallResult::Error(EPERM);
    }
  }
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (count == 0)
    return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsReadable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (SyscallCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
  struct stat st{};
  const bool regular = ::fstat(host_fd, &st) == 0 && S_ISREG(st.st_mode);
#if defined(__ANDROID__)
  if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
    static std::atomic<uint64_t> wr_logs{0};
    if ((wr_logs.fetch_add(1, std::memory_order_relaxed) & 0x3ff) == 0) {
      const size_t sample_len = std::min<size_t>(static_cast<size_t>(count),
                                                 regular ? 0 : 48);
      std::string sample;
      if (sample_len > 0)
        sample.assign(static_cast<const char*>(reinterpret_cast<const void*>(address)),
                      sample_len);
      for (char& ch : sample) if (static_cast<unsigned char>(ch) < 0x20) ch = '.';
      __android_log_print(ANDROID_LOG_INFO, "NestVmSysWr",
                          "fd=%llu host_fd=%d count=%llu regular=%d mode=%o sample=%s",
                          static_cast<unsigned long long>(fd), host_fd,
                          static_cast<unsigned long long>(count), regular ? 1 : 0,
                          static_cast<unsigned>(st.st_mode), sample.c_str());
    }
  }
#endif
  if (!regular && (flags & kLinuxONonblock) == 0 &&
      !WaitHostFdReady(host_fd, POLLOUT, threads_)) {
    return GuestSyscallResult::Error(SyscallCancelled(threads_) ? EINTR : errno);
  }
  const ssize_t result =
      ::write(host_fd, reinterpret_cast<const void *>(address), count);
  if (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
    NotifyFdWouldBlock(fd, kGuestEpollOut);
  }
  if (DbLogMatch(wr_path)) DbLog("write", wr_path, (long long)count, (long long)fd, result < 0 ? -errno : result);
#if defined(__ANDROID__)
  if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
    struct stat st{};
    if (::fstat(host_fd, &st) == 0 && S_ISSOCK(st.st_mode)) {
      static std::atomic<uint64_t> wr_logs2{0};
      if (wr_logs2.fetch_add(1) < 600) {
        const unsigned char* p = reinterpret_cast<const unsigned char*>(address);
        __android_log_print(ANDROID_LOG_INFO, "NestVmNetIO",
                            "write gfd=%llu hfd=%d len=%llu flags=0x%x rc=%zd err=%d buf=%02x%02x%02x%02x%02x%02x%02x%02x",
                            static_cast<unsigned long long>(fd), host_fd,
                            static_cast<unsigned long long>(count), flags,
                            result, result < 0 ? errno : 0,
                            count > 0 ? p[0] : 0, count > 1 ? p[1] : 0,
                            count > 2 ? p[2] : 0, count > 3 ? p[3] : 0,
                            count > 4 ? p[4] : 0, count > 5 ? p[5] : 0,
                            count > 6 ? p[6] : 0, count > 7 ? p[7] : 0);
      }
    }
  }
#endif
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Pread(uint64_t fd, uint64_t address,
                                                 uint64_t count,
                                                 uint64_t offset) {
  int host_fd = -1;
  std::string virtual_data;
  std::string virtual_guest_path;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
    virtual_data = found->second.virtual_data;
    virtual_guest_path = found->second.guest_path;
  }
  const bool dbg_match = DbLogMatch(virtual_guest_path);
  if (count == 0)
    return GuestSyscallResult::Ok();
  if (count > SIZE_MAX || !address_space_.IsWritable(address, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (host_fd < 0) {
    if (ProcPathIsLiveMaps(virtual_guest_path)) {
      const bool smaps = virtual_guest_path.size() >= 6 &&
                         virtual_guest_path.compare(
                             virtual_guest_path.size() - 6, 6, "/smaps") == 0;
      virtual_data =
          syscall_internal::GuestMapsDocument(address_space_, smaps);
    }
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
  if (dbg_match) DbLog("pread", virtual_guest_path, (long long)count, (long long)offset, result < 0 ? -errno : result);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Pwrite(uint64_t fd, uint64_t address,
                                                  uint64_t count,
                                                  uint64_t offset) {
  std::shared_ptr<MemfdState> memfd;
  std::string pw_path;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    memfd = found->second.memfd;
    pw_path = found->second.guest_path;
  }
  if (memfd != nullptr) {
    std::lock_guard<std::mutex> lock(memfd->mutex);
    if ((memfd->seals & (kMemfdSealWrite | kMemfdSealFutureWrite)) != 0) {
      return GuestSyscallResult::Error(EPERM);
    }
  }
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
  if (DbLogMatch(pw_path)) DbLog("pwrite", pw_path, (long long)count, (long long)offset, result < 0 ? -errno : result);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Readv(uint64_t fd, uint64_t vectors,
                                                 uint64_t count,
                                                 uint64_t offset,
                                                 bool positioned) {
  constexpr uint64_t kMaximumIoVectors = 1024;
  if (count > kMaximumIoVectors) return GuestSyscallResult::Error(EINVAL);
  if (positioned && static_cast<int64_t>(offset) < 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  if (count == 0) return ValidateFd(fd);
  if (count > SIZE_MAX / sizeof(GuestIoVec) ||
      !address_space_.IsReadable(
          vectors, count * static_cast<uint64_t>(sizeof(GuestIoVec)))) {
    return GuestSyscallResult::Error(EFAULT);
  }

  uint64_t total = 0;
  const uint64_t maximum = static_cast<uint64_t>(
      std::numeric_limits<ssize_t>::max());
  for (uint64_t index = 0; index < count; ++index) {
    GuestIoVec vector{};
    if (!address_space_.Read(vectors + index * sizeof(GuestIoVec), &vector,
                             sizeof(vector))) {
      return GuestSyscallResult::Error(EFAULT);
    }
    if (vector.length > maximum - total) {
      return GuestSyscallResult::Error(EINVAL);
    }
    total += vector.length;
    if (vector.length != 0 &&
        !address_space_.IsWritable(vector.base, vector.length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
  }

  uint64_t copied = 0;
  for (uint64_t index = 0; index < count && copied < total; ++index) {
    GuestIoVec vector{};
    address_space_.Read(vectors + index * sizeof(GuestIoVec), &vector,
                        sizeof(vector));
    if (vector.length == 0) continue;
    const GuestSyscallResult read =
        positioned ? Pread(fd, vector.base, vector.length, offset + copied)
                   : Read(fd, vector.base, vector.length);
    if (read.error != 0) {
      return copied == 0 ? read : GuestSyscallResult::Ok(copied);
    }
    copied += read.value;
    if (read.value < vector.length) break;
  }
  return GuestSyscallResult::Ok(copied);
}

GuestSyscallResult GuestSyscallDispatcher::Writev(uint64_t fd, uint64_t vectors,
                                                  uint64_t count,
                                                  uint64_t offset,
                                                  bool positioned) {
  constexpr uint64_t kMaximumIoVectors = 1024;
  if (count > kMaximumIoVectors) return GuestSyscallResult::Error(EINVAL);
  if (positioned && static_cast<int64_t>(offset) < 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  if (count == 0) return ValidateFd(fd);
  if (count > SIZE_MAX / sizeof(GuestIoVec) ||
      !address_space_.IsReadable(
          vectors, count * static_cast<uint64_t>(sizeof(GuestIoVec)))) {
    return GuestSyscallResult::Error(EFAULT);
  }

  uint64_t total = 0;
  const uint64_t maximum = static_cast<uint64_t>(
      std::numeric_limits<ssize_t>::max());
  for (uint64_t index = 0; index < count; ++index) {
    GuestIoVec vector{};
    if (!address_space_.Read(vectors + index * sizeof(GuestIoVec), &vector,
                             sizeof(vector))) {
      return GuestSyscallResult::Error(EFAULT);
    }
    if (vector.length > maximum - total) {
      return GuestSyscallResult::Error(EINVAL);
    }
    total += vector.length;
    if (vector.length != 0 &&
        !address_space_.IsReadable(vector.base, vector.length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
  }

  uint64_t written = 0;
  for (uint64_t index = 0; index < count && written < total; ++index) {
    GuestIoVec vector{};
    address_space_.Read(vectors + index * sizeof(GuestIoVec), &vector,
                        sizeof(vector));
    if (vector.length == 0) continue;
    const GuestSyscallResult result =
        positioned ? Pwrite(fd, vector.base, vector.length, offset + written)
                   : Write(fd, vector.base, vector.length);
    if (result.error != 0) {
      return written == 0 ? result : GuestSyscallResult::Ok(written);
    }
    written += result.value;
    if (result.value < vector.length) break;
  }
  return GuestSyscallResult::Ok(written);
}

GuestSyscallResult GuestSyscallDispatcher::Sendfile(
    uint64_t out_fd, uint64_t in_fd, uint64_t offset_address, uint64_t count) {
  if (out_fd == in_fd) return GuestSyscallResult::Error(EINVAL);
  if (count == 0) return GuestSyscallResult::Ok();
  if (count > SIZE_MAX) return GuestSyscallResult::Error(EINVAL);
  const int host_out = HostFd(out_fd);
  const int host_in = HostFd(in_fd);
  if (host_out < 0 || host_in < 0) return GuestSyscallResult::Error(EBADF);

  uint64_t guest_offset = 0;
  const bool use_offset = offset_address != 0;
  if (use_offset) {
    if (!address_space_.IsWritable(offset_address, sizeof(uint64_t)) ||
        !address_space_.ReadU64(offset_address, &guest_offset)) {
      return GuestSyscallResult::Error(EFAULT);
    }
  }
  const off_t initial_position = ::lseek(host_in, 0, SEEK_CUR);
  const bool use_position = !use_offset && initial_position >= 0;
  std::array<uint8_t, 64 * 1024> buffer{};
  uint64_t transferred = 0;
  while (transferred < count) {
    const size_t request = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), count - transferred));
    const off_t read_at =
        use_offset
            ? static_cast<off_t>(guest_offset + transferred)
            : static_cast<off_t>(initial_position +
                                 static_cast<off_t>(transferred));
    const ssize_t read_count =
        use_offset || use_position
            ? ::pread(host_in, buffer.data(), request, read_at)
            : ::read(host_in, buffer.data(), request);
    if (read_count < 0) {
      const int status = errno;
      return transferred == 0
                 ? GuestSyscallResult::Error(status)
                 : GuestSyscallResult::Ok(transferred);
    }
    if (read_count == 0) break;

    size_t written_total = 0;
    while (written_total < static_cast<size_t>(read_count)) {
      const ssize_t written =
          ::write(host_out, buffer.data() + written_total,
                  static_cast<size_t>(read_count) - written_total);
      if (written < 0) {
        const int status = errno;
        if (written_total != 0 && use_position) {
          ::lseek(host_in, initial_position +
                              static_cast<off_t>(transferred + written_total),
                  SEEK_SET);
        }
        return transferred + written_total == 0
                   ? GuestSyscallResult::Error(status)
                   : GuestSyscallResult::Ok(transferred + written_total);
      }
      if (written == 0) break;
      written_total += static_cast<size_t>(written);
    }
    transferred += written_total;
    if (use_position) {
      ::lseek(host_in, initial_position + static_cast<off_t>(transferred),
              SEEK_SET);
    }
    if (written_total != static_cast<size_t>(read_count)) break;
  }
  if (use_offset &&
      !address_space_.WriteU64(offset_address, guest_offset + transferred)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  return GuestSyscallResult::Ok(transferred);
}

GuestSyscallResult GuestSyscallDispatcher::CopyFileRange(
    uint64_t in_fd, uint64_t in_offset_address, uint64_t out_fd,
    uint64_t out_offset_address, uint64_t count, uint64_t flags) {
  if (flags != 0) return GuestSyscallResult::Error(EINVAL);
  if (count > static_cast<uint64_t>(std::numeric_limits<ssize_t>::max())) {
    return GuestSyscallResult::Error(EINVAL);
  }

  int host_in = -1;
  int host_out = -1;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto input = files_.find(in_fd);
    if (input == files_.end()) return GuestSyscallResult::Error(EBADF);
    auto output = files_.find(out_fd);
    if (output == files_.end()) return GuestSyscallResult::Error(EBADF);
    host_in = input->second.host_fd;
    host_out = output->second.host_fd;
  }
  if (host_in < 0 || host_out < 0) return GuestSyscallResult::Error(EINVAL);
  if (count == 0) return GuestSyscallResult::Ok();

  const bool use_input_offset = in_offset_address != 0;
  const bool use_output_offset = out_offset_address != 0;
  uint64_t input_offset = 0;
  uint64_t output_offset = 0;
  if (use_input_offset &&
      (!address_space_.IsReadable(in_offset_address, sizeof(uint64_t)) ||
       !address_space_.ReadU64(in_offset_address, &input_offset))) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (use_output_offset &&
      (!address_space_.IsReadable(out_offset_address, sizeof(uint64_t)) ||
       !address_space_.ReadU64(out_offset_address, &output_offset))) {
    return GuestSyscallResult::Error(EFAULT);
  }

  if (!use_input_offset) {
    const off_t position = ::lseek(host_in, 0, SEEK_CUR);
    if (position < 0) return GuestSyscallResult::Error(errno);
    input_offset = static_cast<uint64_t>(position);
  }
  if (!use_output_offset) {
    const off_t position = ::lseek(host_out, 0, SEEK_CUR);
    if (position < 0) return GuestSyscallResult::Error(errno);
    output_offset = static_cast<uint64_t>(position);
  }
  if (input_offset > static_cast<uint64_t>(INT64_MAX) ||
      output_offset > static_cast<uint64_t>(INT64_MAX) ||
      count > static_cast<uint64_t>(INT64_MAX) - input_offset ||
      count > static_cast<uint64_t>(INT64_MAX) - output_offset) {
    return GuestSyscallResult::Error(EOVERFLOW);
  }
  if (host_in == host_out) {
    const uint64_t input_end = input_offset + count;
    const uint64_t output_end = output_offset + count;
    if (input_offset < output_end && output_offset < input_end) {
      return GuestSyscallResult::Error(EINVAL);
    }
  }

  std::array<uint8_t, 64 * 1024> buffer{};
  uint64_t transferred = 0;
  while (transferred < count) {
    const size_t request = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), count - transferred));
    const ssize_t read_count =
        ::pread(host_in, buffer.data(), request,
                static_cast<off_t>(input_offset + transferred));
    if (read_count < 0) {
      return transferred == 0 ? GuestSyscallResult::Error(errno)
                              : GuestSyscallResult::Ok(transferred);
    }
    if (read_count == 0) break;
    size_t written_total = 0;
    while (written_total < static_cast<size_t>(read_count)) {
      const ssize_t written =
          ::pwrite(host_out, buffer.data() + written_total,
                   static_cast<size_t>(read_count) - written_total,
                   static_cast<off_t>(output_offset + transferred +
                                      written_total));
      if (written < 0) {
        return transferred + written_total == 0
                   ? GuestSyscallResult::Error(errno)
                   : GuestSyscallResult::Ok(transferred + written_total);
      }
      if (written == 0) break;
      written_total += static_cast<size_t>(written);
    }
    transferred += written_total;
    if (written_total != static_cast<size_t>(read_count)) break;
  }

  if (use_input_offset &&
      !address_space_.WriteU64(in_offset_address, input_offset + transferred)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (use_output_offset &&
      !address_space_.WriteU64(out_offset_address,
                               output_offset + transferred)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  return GuestSyscallResult::Ok(transferred);
}

GuestSyscallResult GuestSyscallDispatcher::Getdents64(uint64_t fd,
                                                      uint64_t output,
                                                      uint64_t count) {
  if (count == 0 || count > SIZE_MAX ||
      !address_space_.IsWritable(output, count)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  std::vector<std::string> virtual_names;
  size_t virtual_index = 0;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    if (found->second.virtual_directory) {
      virtual_names = found->second.virtual_names;
      virtual_index = found->second.virtual_index;
    }
  }
  if (!virtual_names.empty()) {
    std::vector<uint8_t> bytes;
    while (virtual_index < virtual_names.size()) {
      const std::string &name = virtual_names[virtual_index];
      const size_t name_length = name.size();
      const size_t record_length = AlignUp(19 + name_length + 1, 8);
      if (bytes.size() + record_length > count) break;
      const size_t offset = bytes.size();
      const uint64_t inode =
          name != "." && name != ".." ? std::strtoull(name.c_str(), nullptr, 10)
                                     : 0;
      const int64_t next_offset = static_cast<int64_t>(bytes.size() +
                                                       record_length);
      const uint16_t length = static_cast<uint16_t>(record_length);
      const uint8_t type = name == "." || name == ".." ? 4 : 10;
      bytes.resize(offset + record_length, 0);
      std::memcpy(bytes.data() + offset, &inode, sizeof(inode));
      std::memcpy(bytes.data() + offset + 8, &next_offset, sizeof(next_offset));
      std::memcpy(bytes.data() + offset + 16, &length, sizeof(length));
      bytes[offset + 18] = type;
      std::memcpy(bytes.data() + offset + 19, name.c_str(), name_length);
      ++virtual_index;
    }
    if (!bytes.empty() &&
        !address_space_.Write(output, bytes.data(), bytes.size())) {
      return GuestSyscallResult::Error(EFAULT);
    }
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end())
      return GuestSyscallResult::Error(EBADF);
    found->second.virtual_index = virtual_index;
    return GuestSyscallResult::Ok(bytes.size());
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
    epoll_sets_.erase(fd);
    // 与 Linux/AOSP 一致：close(fd) 会从所有 epoll 实例中自动摘除该 fd。
    // 否则 guest fd 复用后，新 socket(同号 fd) epoll_ctl(ADD) 会误报 EEXIST，
    // Cronet 等 native 网络栈把该错误映射为 ERR_FILE_EXISTS 导致连接失败。
    for (auto &set : epoll_sets_) {
      set.second.erase(fd);
    }
  }
  if (entry.directory != nullptr)
    ::closedir(entry.directory);
  if (entry.owned && ::close(entry.host_fd) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::CloseRange(
    uint64_t first, uint64_t last, uint32_t flags) {
  constexpr uint32_t kCloseRangeCloexec = 1;
  constexpr uint32_t kCloseRangeUnshare = 2;
  if (first > last) return GuestSyscallResult::Error(EINVAL);
  if ((flags & ~(kCloseRangeCloexec | kCloseRangeUnshare)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  if ((flags & kCloseRangeUnshare) != 0) {
    return GuestSyscallResult::Error(ENOTSUP);
  }

  std::vector<FdEntry> closing;
  int status = 0;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto entry = files_.lower_bound(first);
    while (entry != files_.end() && entry->first <= last) {
      if ((flags & kCloseRangeCloexec) != 0) {
        FdEntry &fd = entry->second;
        if (fd.host_fd >= 0 &&
            ::fcntl(fd.host_fd, F_SETFD, FD_CLOEXEC) != 0 &&
            status == 0) {
          status = errno;
        }
        fd.close_on_exec = true;
        fd.flags |= kLinuxOCloexec;
        ++entry;
      } else {
        const uint64_t closing_fd = entry->first;
        closing.push_back(std::move(entry->second));
        epoll_sets_.erase(closing_fd);
        for (auto &set : epoll_sets_) {
          set.second.erase(closing_fd);
        }
        entry = files_.erase(entry);
      }
    }
  }
  for (FdEntry &entry : closing) {
    if (entry.directory != nullptr) ::closedir(entry.directory);
    if (entry.owned && entry.host_fd >= 0 && ::close(entry.host_fd) != 0 &&
        status == 0) {
      status = errno;
    }
  }
  return status == 0 ? GuestSyscallResult::Ok()
                     : GuestSyscallResult::Error(status);
}

GuestSyscallResult GuestSyscallDispatcher::Lseek(uint64_t fd, int64_t offset,
                                                 int whence) {
  std::string ls_path;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    ls_path = found->second.guest_path;
    if (found->second.device == VirtualDevice::kFull) {
      return GuestSyscallResult::Ok();
    }
  }
  const int host_fd = HostFd(fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  const off_t result = ::lseek(host_fd, static_cast<off_t>(offset), whence);
  if (DbLogMatch(ls_path)) DbLog("lseek", ls_path, offset, whence, result < 0 ? -errno : result);
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::Fstat(uint64_t fd, uint64_t output) {
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found != files_.end() &&
        (found->second.virtual_directory ||
         found->second.device == VirtualDevice::kFull)) {
      if (!address_space_.IsWritable(output, 128)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      struct stat status {};
      status.st_mode = found->second.device == VirtualDevice::kFull
                           ? (S_IFCHR | 0666)
                           : (S_IFDIR | 0555);
      status.st_nlink = found->second.device == VirtualDevice::kFull ? 1 : 2;
      status.st_uid = GuestUid();
      status.st_gid = GuestGid();
      status.st_blksize = 4096;
      WriteGuestStat(address_space_, output, status);
      return GuestSyscallResult::Ok();
    }
  }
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
  status.st_uid = GuestUid();
  status.st_gid = GuestGid();
  WriteGuestStat(address_space_, output, status);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::StatAt(const Arguments &arguments) {
  const std::string guest_path = ReadString(arguments[1]);
  if (!address_space_.IsWritable(arguments[2], 128)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  constexpr const char *kFdPrefix = "/proc/self/fd/";
  if (guest_path.rfind(kFdPrefix, 0) == 0) {
    char *end = nullptr;
    const unsigned long guest_fd =
        std::strtoul(guest_path.c_str() + std::strlen(kFdPrefix), &end, 10);
    if (end != nullptr && *end == '\0') {
      std::string link;
      {
        std::lock_guard<std::mutex> lock(fd_mutex_);
        auto found = files_.find(guest_fd);
        if (found == files_.end()) return GuestSyscallResult::Error(ENOENT);
        link = found->second.guest_path;
        if (link.empty()) {
          link = "anon_inode:[" + std::to_string(guest_fd) + "]";
        }
      }
      struct stat status {};
      status.st_mode = S_IFLNK | 0777;
      status.st_nlink = 1;
      status.st_uid = GuestUid();
      status.st_gid = GuestGid();
      status.st_ino = guest_fd;
      status.st_size = static_cast<off_t>(link.size());
      WriteGuestStat(address_space_, arguments[2], status);
      return GuestSyscallResult::Ok();
    }
  }
  std::string projected;
  if (ProjectProcessFile(guest_path, &projected)) {
    struct stat status {};
    status.st_mode = S_IFREG | 0444;
    status.st_nlink = 1;
    status.st_uid = GuestUid();
    status.st_gid = GuestGid();
    status.st_blksize = 4096;
    status.st_size = static_cast<off_t>(projected.size());
    WriteGuestStat(address_space_, arguments[2], status);
    return GuestSyscallResult::Ok();
  }
  const std::string task_root =
      "/proc/" + std::to_string(process_virtual_pid_ != 0
                                     ? process_virtual_pid_
                                     : static_cast<uint32_t>(::getpid())) +
      "/task";
  if (guest_path == "/proc/self" || guest_path == "/proc/thread-self" ||
      guest_path == "/proc/self/task" ||
      guest_path == "/proc/thread-self/task" || guest_path == task_root ||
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
    status.st_uid = GuestUid();
    status.st_gid = GuestGid();
    WriteGuestStat(address_space_, arguments[2], status);
    return GuestSyscallResult::Ok();
  }
  if (guest_path.empty() &&
      (arguments[3] & kLinuxAtEmptyPath) != 0) {
    const int host_fd = IsAtFdcwd(arguments[0]) ? -1 : HostFd(arguments[0]);
    if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
    struct stat status;
    if (::fstat(host_fd, &status) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    status.st_uid = GuestUid();
    status.st_gid = GuestGid();
    WriteGuestStat(address_space_, arguments[2], status);
    return GuestSyscallResult::Ok();
  }
  const ResolvedPath resolved =
      ResolvePath(arguments[0], guest_path,
                  (arguments[3] & kLinuxAtSymlinkNofollow) == 0, false);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
  struct stat status;
  if (::fstatat(AT_FDCWD, resolved.host_path.c_str(), &status,
                static_cast<int>(arguments[3])) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  status.st_uid = GuestUid();
  status.st_gid = GuestGid();
  WriteGuestStat(address_space_, arguments[2], status);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Statx(const Arguments &arguments) {
  const std::string guest_path = ReadString(arguments[1]);
  if (!address_space_.IsWritable(arguments[4], 256)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  struct stat status {};
  constexpr const char *kFdPrefix = "/proc/self/fd/";
  bool projected_fd = false;
  if (guest_path.rfind(kFdPrefix, 0) == 0) {
    char *end = nullptr;
    const unsigned long guest_fd =
        std::strtoul(guest_path.c_str() + std::strlen(kFdPrefix), &end, 10);
    if (end != nullptr && *end == '\0') {
      std::string link;
      {
        std::lock_guard<std::mutex> lock(fd_mutex_);
        auto found = files_.find(guest_fd);
        if (found == files_.end()) return GuestSyscallResult::Error(ENOENT);
        link = found->second.guest_path;
        if (link.empty()) {
          link = "anon_inode:[" + std::to_string(guest_fd) + "]";
        }
      }
      status.st_mode = S_IFLNK | 0777;
      status.st_nlink = 1;
      status.st_uid = GuestUid();
      status.st_gid = GuestGid();
      status.st_ino = guest_fd;
      status.st_size = static_cast<off_t>(link.size());
      projected_fd = true;
    }
  }
  const std::string task_root =
      "/proc/" + std::to_string(process_virtual_pid_ != 0
                                     ? process_virtual_pid_
                                     : static_cast<uint32_t>(::getpid())) +
      "/task";
  if (projected_fd) {
    // The file-specific identity above is already complete.
  } else if (std::string projected;
             ProjectProcessFile(guest_path, &projected)) {
    status.st_mode = S_IFREG | 0444;
    status.st_nlink = 1;
    status.st_uid = GuestUid();
    status.st_gid = GuestGid();
    status.st_blksize = 4096;
    status.st_size = static_cast<off_t>(projected.size());
  } else if (guest_path == "/proc/self" ||
             guest_path == "/proc/thread-self" ||
             guest_path == "/proc/self/task" ||
             guest_path == "/proc/thread-self/task" ||
             guest_path == task_root ||
             guest_path.rfind("/proc/self/task/", 0) == 0) {
    status.st_mode = S_IFDIR | 0755;
    status.st_uid = GuestUid();
    status.st_gid = GuestGid();
  } else if (guest_path.empty() &&
             (arguments[2] & kLinuxAtEmptyPath) != 0) {
    const int host_fd = IsAtFdcwd(arguments[0]) ? -1 : HostFd(arguments[0]);
    if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
    if (::fstat(host_fd, &status) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    status.st_uid = GuestUid();
    status.st_gid = GuestGid();
  } else {
    const ResolvedPath resolved =
        ResolvePath(arguments[0], guest_path,
                    (arguments[2] & kLinuxAtSymlinkNofollow) == 0, false);
    if (resolved.error != 0) {
      return GuestSyscallResult::Error(resolved.error);
    }
    if (::fstatat(AT_FDCWD, resolved.host_path.c_str(), &status,
                  static_cast<int>(arguments[2])) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    status.st_uid = GuestUid();
    status.st_gid = GuestGid();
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
  put32(20, GuestUid());
  put32(24, GuestGid());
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
  if ((arguments[2] & kLinuxProtExec) != 0) {
    static std::atomic<uint32_t> exec_mmap_logs{0};
    if (exec_mmap_logs.fetch_add(1) < 16) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmExecMap",
                          "mmap addr=0x%llx len=%llu prot=0x%llx flags=0x%llx",
                          (unsigned long long)arguments[0],
                          (unsigned long long)arguments[1],
                          (unsigned long long)arguments[2],
                          (unsigned long long)arguments[3]);
    }
  }
  const int flags = static_cast<int>(arguments[3]);
  const bool fixed = (flags & kLinuxMapFixed) != 0;
  const bool anonymous = (flags & kLinuxMapAnonymous) != 0;
  if (arguments[1] == 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
#if defined(__ANDROID__)
  if (!anonymous) {
    static std::atomic<int> mmap_diag{0};
    if (mmap_diag.fetch_add(1) < 24) {
      std::string p;
      int hfd = -1;
      bool has_virtual = false;
      {
        std::lock_guard<std::mutex> lock(fd_mutex_);
        auto f = files_.find(arguments[4]);
        if (f != files_.end()) {
          p = f->second.guest_path;
          hfd = f->second.host_fd;
          has_virtual = !f->second.virtual_data.empty();
        }
      }
      NESTVM_VERBOSE_LOGI("NestVmMapDiag",
                          "fd=%llu host_fd=%d path=%s virtual=%d len=%llu prot=%d flags=0x%x off=%llu",
                          (unsigned long long)arguments[4], hfd, p.c_str(),
                          has_virtual ? 1 : 0,
                          (unsigned long long)arguments[1],
                          static_cast<int>(arguments[2]), flags,
                          (unsigned long long)arguments[5]);
    }
  }
#endif
  auto guest_mapping_name = [&](uint64_t guest_fd,
                                const char *fallback) -> std::string {
    std::shared_ptr<AshmemState> ashmem;
    {
      std::lock_guard<std::mutex> lock(fd_mutex_);
      auto found = files_.find(guest_fd);
      if (found != files_.end()) ashmem = found->second.ashmem;
    }
    if (ashmem != nullptr) {
      std::lock_guard<std::mutex> lock(ashmem->mutex);
      if (!ashmem->name.empty()) {
        if (ashmem->name[0] == '/') return ashmem->name;
        return "/dev/ashmem/" + ashmem->name;
      }
      return "/dev/ashmem";
    }
    // 普通文件映射在真实 /proc/self/maps 中显示 guest 路径（例如 base.apk、
    // 字体或 .so），而不是匿名标记；否则依赖 maps 路径的完整性检查会失败。
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found != files_.end() && !found->second.guest_path.empty() &&
        found->second.guest_path[0] == '/') {
      return found->second.guest_path;
    }
    return fallback;
  };
  const std::string mmap_label =
      anonymous ? std::string() : guest_mapping_name(arguments[4], "guest-mmap");
  const bool mdbg = !anonymous && DbLogMatch(mmap_label);
  if (mdbg) DbLog("mmap-entry", mmap_label, (long long)arguments[1], (long long)arguments[3], (long long)arguments[5]);
  const std::string mmap_file_label =
      anonymous ? std::string() : guest_mapping_name(arguments[4], "guest-mmap-file");
  if (fixed && (arguments[0] == 0 ||
                (arguments[0] & (guest_page_size_ - 1)) != 0)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const size_t size =
      static_cast<size_t>(AlignUp(arguments[1], guest_page_size_));
  const int requested_protection =
      HostProtection(static_cast<int>(arguments[2]));
  if (!anonymous && (arguments[2] & kLinuxProtWrite) != 0) {
    std::shared_ptr<MemfdState> memfd;
    {
      std::lock_guard<std::mutex> lock(fd_mutex_);
      auto found = files_.find(arguments[4]);
      if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
      memfd = found->second.memfd;
    }
    if (memfd != nullptr) {
      std::lock_guard<std::mutex> lock(memfd->mutex);
      if ((memfd->seals & (kMemfdSealWrite | kMemfdSealFutureWrite)) != 0) {
        return GuestSyscallResult::Error(EPERM);
      }
    }
  }
  if (fixed) {
    const int fixed_host_fd = anonymous ? -1 : HostFd(arguments[4]);
    if (!anonymous && fixed_host_fd < 0) {
      return GuestSyscallResult::Error(EBADF);
    }
    if (!anonymous && (flags & kLinuxMapShared) != 0) {
      const long host_page_size = ::sysconf(_SC_PAGESIZE);
      if (host_page_size <= 0 ||
          (arguments[5] % static_cast<uint64_t>(host_page_size)) != 0) {
        return GuestSyscallResult::Error(EINVAL);
      }
    }
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmMmapFixed",
                        "addr=0x%llx size=%zu prot=%d flags=0x%x",
                        static_cast<unsigned long long>(arguments[0]), size,
                        static_cast<int>(arguments[2]), flags);
#endif
    std::string unmap_error;
    if (!address_space_.Unmap(arguments[0], size, &unmap_error)) {
      return GuestSyscallResult::Error(ENOTSUP);
    }
    if (!anonymous && (flags & kLinuxMapShared) != 0) {
      void *memory = ::mmap(reinterpret_cast<void *>(arguments[0]), size,
                            requested_protection, MAP_FIXED | MAP_SHARED,
                            fixed_host_fd, static_cast<off_t>(arguments[5]));
      if (memory == MAP_FAILED) {
        return GuestSyscallResult::Error(errno);
      }
      if (!address_space_.Adopt(memory, size, requested_protection,
                                mmap_label.empty() ? "guest-mmap-fixed"
                                                   : mmap_label.c_str(),
                                nullptr, GuestMemoryKind::kGeneric, 0,
                                guest_page_size_)) {
        ::munmap(memory, size);
        return GuestSyscallResult::Error(ENOMEM);
      }
      return GuestSyscallResult::Ok(arguments[0]);
    }

    void *memory = ::mmap(
        reinterpret_cast<void *>(arguments[0]), size,
        anonymous ? requested_protection : (PROT_READ | PROT_WRITE),
        MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) {
      return GuestSyscallResult::Error(errno);
    }
    NameAnonVma(memory, size,
                mmap_label.empty() ? "guest-mmap" : mmap_label.c_str());
    if (!anonymous) {
      size_t consumed = 0;
      while (consumed < size) {
        const ssize_t read_size =
            ::pread(fixed_host_fd, static_cast<uint8_t *>(memory) + consumed,
                    size - consumed,
                    static_cast<off_t>(arguments[5] + consumed));
        if (read_size < 0) {
          const int status = errno;
          ::munmap(memory, size);
          return GuestSyscallResult::Error(status);
        }
        if (read_size == 0) break;
        consumed += static_cast<size_t>(read_size);
      }
      if (::mprotect(memory, size, requested_protection) != 0) {
        const int status = errno;
        ::munmap(memory, size);
        return GuestSyscallResult::Error(status);
      }
    }
    if (!address_space_.Adopt(memory, size, requested_protection,
                              mmap_label.empty() ? "guest-mmap-fixed" : mmap_label.c_str(), nullptr,
                              GuestMemoryKind::kGeneric, 0,
                              guest_page_size_)) {
      ::munmap(memory, size);
      return GuestSyscallResult::Error(ENOMEM);
    }
    return GuestSyscallResult::Ok(arguments[0]);
  }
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
    if (mdbg) DbLog("mmap-shared", mmap_label, memory == MAP_FAILED ? -1 : (long long)size, memory == MAP_FAILED ? -(long long)errno : 0, (long long)arguments[5]);
    if (memory == MAP_FAILED)
      return GuestSyscallResult::Error(errno);
    if ((reinterpret_cast<uintptr_t>(memory) & (guest_page_size_ - 1)) != 0) {
      ::munmap(memory, size);
      return GuestSyscallResult::Error(ENOTSUP);
    }
    if (!address_space_.Adopt(memory, size, requested_protection,
                              mmap_label.empty() ? "guest-mmap" : mmap_label.c_str(),
                              nullptr, GuestMemoryKind::kGeneric, 0,
                              guest_page_size_)) {
      ::munmap(memory, size);
      return GuestSyscallResult::Error(ENOMEM);
    }
    return GuestSyscallResult::Ok(reinterpret_cast<uint64_t>(memory));
  }
  // 私有文件映射快路径：直接让宿主建立 MAP_PRIVATE 文件映射，而不是在匿名页上
  // 里整段 pread 一份。旧行为只覆盖 PROT_READ，其它保护（常见的是 ashmem 里
  // 整份 .so 的 PROT_READ|PROT_WRITE 自查/重定位映射）会落到下面「Reserve 匿名
  // 区 + pread 整段 + mprotect」的慢路径：把几十 MB 文件内容提前拷成匿名脏页，
  // 宿主不访问的页也全部常驻（实测多个大型原生库合计约 100MB 的 Pss_Dirty 匿名副本）。改成真正的文件映射后：
  //   - 未触碰页不常驻，触碰后是可回收的干净文件页（只读）；
  //   - 可写映射由内核按页 COW，只有真正写过的页才变脏，语义与 Linux 一致。
  if (!anonymous && (flags & kLinuxMapShared) == 0 && size != 0) {
    const long host_page_size = ::sysconf(_SC_PAGESIZE);
    const int host_fd = HostFd(arguments[4]);
    if (host_page_size > 0 && host_fd >= 0 &&
        (arguments[5] % static_cast<uint64_t>(host_page_size)) == 0) {
      struct stat file_stat {};
      // Linux permits a file mapping whose page-rounded length runs past
      // EOF (touching pages beyond EOF faults with SIGBUS). Requiring
      // offset + size <= st_size breaks legitimate whole-file mappings
      // whose end is not page aligned and forces eager copies. 只读映射沿用
      // 这个宽松条件；可写映射要求整个 [offset, offset+size) 都有文件内容
      // 后备，避免 guest 写无后备页触发宿主 SIGBUS 直接杀进程。
      if (::fstat(host_fd, &file_stat) == 0 &&
          file_stat.st_size >= 0 &&
          arguments[5] <= static_cast<uint64_t>(file_stat.st_size)) {
        const uint64_t file_size = static_cast<uint64_t>(file_stat.st_size);
        const bool read_only = requested_protection == PROT_READ;
        const bool fully_backed = file_size - arguments[5] >= size;
        if (read_only || fully_backed) {
          void *memory = ::mmap(nullptr, size, requested_protection,
                                MAP_PRIVATE, host_fd,
                                static_cast<off_t>(arguments[5]));
          if (mdbg) DbLog("mmap-private", mmap_label, memory == MAP_FAILED ? -1 : (long long)size, memory == MAP_FAILED ? -(long long)errno : 0, (long long)arguments[5]);
          if (memory != MAP_FAILED) {
            if ((reinterpret_cast<uintptr_t>(memory) &
                 (guest_page_size_ - 1)) != 0) {
              ::munmap(memory, size);
            } else if (!address_space_.Adopt(
                           memory, size, requested_protection,
                           mmap_file_label.empty() ? "guest-mmap-file"
                                                   : mmap_file_label.c_str(),
                           nullptr, GuestMemoryKind::kGeneric, 0,
                           guest_page_size_, arguments[5])) {
              ::munmap(memory, size);
              return GuestSyscallResult::Error(ENOMEM);
            } else {
              // 只读文件 mmap（系统字体/framework.jar 等）：登记干净页回收。
              // 可写映射不登记：回收器的 MADV_DONTNEED 会丢弃私有 COW 修改。
              if (read_only) {
                nestvm::memory::RegisterCleanFileRange(memory, size);
              }
#if defined(__ANDROID__)
              if (size >= (1u << 20)) {
                __android_log_print(
                    ANDROID_LOG_INFO, "NestVmMmapFile",
                    "fast %s size=%zu prot=0x%x fd=%llu label=%s",
                    read_only ? "ro" : "rw", size,
                    static_cast<unsigned>(requested_protection),
                    static_cast<unsigned long long>(arguments[4]),
                    mmap_file_label.empty() ? "guest-mmap-file"
                                            : mmap_file_label.c_str());
              }
#endif
              return GuestSyscallResult::Ok(
                  reinterpret_cast<uint64_t>(memory));
            }
          }
        }
      }
    }
  }
  std::string error;
  void *memory = address_space_.Reserve(
      size, anonymous ? requested_protection : (PROT_READ | PROT_WRITE),
      mmap_label.empty() ? "guest-mmap" : mmap_label.c_str(), &error,
      GuestMemoryKind::kGeneric, 0, guest_page_size_);
  if ((arguments[2] & kLinuxProtExec) != 0) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmExecMap",
                        "mmap result addr=%p size=%zu prot=%d err=%s",
                        memory, size, static_cast<int>(arguments[2]),
                        memory == nullptr ? error.c_str() : "");
  }
  if (memory == nullptr)
    return GuestSyscallResult::Error(ENOMEM);
  if (!anonymous) {
    const int host_fd = HostFd(arguments[4]);
    if (host_fd < 0) {
      address_space_.Unmap(reinterpret_cast<uint64_t>(memory), size, nullptr);
      // procfs/sysfs files exposed through projected virtual fds are not
      // mappable on Linux; the kernel returns ENODEV rather than EBADF.
      bool non_mappable_virtual = false;
      {
        std::lock_guard<std::mutex> lock(fd_mutex_);
        auto found = files_.find(arguments[4]);
        if (found != files_.end() && found->second.host_fd < 0 &&
            (found->second.guest_path.rfind("/proc/", 0) == 0 ||
             found->second.guest_path.rfind("/sys/", 0) == 0)) {
          non_mappable_virtual = true;
        }
      }
      return GuestSyscallResult::Error(non_mappable_virtual ? ENODEV : EBADF);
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
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmMmapT",
                        "addr=%p size=%zu consumed=%zu fd=%llu", memory, size,
                        consumed, static_cast<unsigned long long>(arguments[4]));
#endif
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
  if (size <= 65536) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmExecMap",
                        "munmap addr=0x%llx len=%zu",
                        (unsigned long long)address, size);
  }
  return address_space_.Unmap(address, size, nullptr)
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(EINVAL);
}

GuestSyscallResult GuestSyscallDispatcher::Mremap(const Arguments &arguments) {
  const uint64_t old_address = arguments[0];
  const uint64_t old_length = arguments[1];
  const uint64_t new_length = arguments[2];
  const int flags = static_cast<int>(arguments[3]);
  if (old_address == 0 || old_length == 0 || new_length == 0 ||
      (old_address & (guest_page_size_ - 1)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const size_t old_size =
      static_cast<size_t>(AlignUp(old_length, guest_page_size_));
  const size_t new_size =
      static_cast<size_t>(AlignUp(new_length, guest_page_size_));
  if (new_size <= old_size) {
    if (new_size < old_size) {
      address_space_.Unmap(old_address + new_size, old_size - new_size,
                           nullptr);
    }
    return GuestSyscallResult::Ok(old_address);
  }
  Arguments mmap_args{};
  mmap_args[0] = 0;
  mmap_args[1] = new_size;
  mmap_args[2] = kLinuxProtRead | kLinuxProtWrite;
  mmap_args[3] = kLinuxMapPrivate | kLinuxMapAnonymous;
  mmap_args[4] = static_cast<uint64_t>(-1);
  mmap_args[5] = 0;
  GuestSyscallResult mapped = Mmap(mmap_args);
  if (mapped.error != 0) return mapped;
  const uint64_t new_address = mapped.value;
  std::vector<uint8_t> buffer(64 * 1024);
  size_t copied = 0;
  while (copied < old_size) {
    const size_t chunk = std::min(buffer.size(), old_size - copied);
    if (!address_space_.Read(old_address + copied, buffer.data(), chunk) ||
        !address_space_.Write(new_address + copied, buffer.data(), chunk)) {
      address_space_.Unmap(new_address, new_size, nullptr);
      return GuestSyscallResult::Error(EFAULT);
    }
    copied += chunk;
  }
  address_space_.Unmap(old_address, old_size, nullptr);
  (void)flags;
  return GuestSyscallResult::Ok(new_address);
}

GuestSyscallResult GuestSyscallDispatcher::Mprotect(uint64_t address,
                                                    uint64_t length,
                                                    int protection) {
  const size_t size = static_cast<size_t>(AlignUp(length, guest_page_size_));
  if (address_space_.IsVisibleOnlyRange(address, size)) {
    // 解释器/JIT-only 模块的宿主页始终可写，不参与宿主执行权限；
    // mprotect 只更新 guest 可见 VMA 语义（避免 execmod 失败或多余快照）。
    return address_space_.ProtectVisible(address, size,
                                         HostProtection(protection), nullptr)
               ? GuestSyscallResult::Ok()
               : GuestSyscallResult::Error(EINVAL);
  }
  if ((protection & kLinuxProtExec) != 0) {
    static std::atomic<uint32_t> exec_logs{0};
    if (exec_logs.fetch_add(1) < 16) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmExecMap",
                          "mprotect addr=0x%llx len=%llu prot=0x%x",
                          (unsigned long long)address,
                          (unsigned long long)length, protection);
    }
    // 优先尝试宿主直接 mprotect 成 guest 请求的权限：匿名 execmem 映射
    // （加固壳/运行时解密出的 RWX 代码页）在 Android 应用域是允许的，宿主
    // 页保持 RWX 后 JIT/宿主 memcpy 写入不再逐字节 SEGV，避免慢路径把
    // 加密库启动拖慢几个数量级。
    // 文件映射请求 PROT_EXEC 时 Android untrusted_app 会拒绝 execmod
    // （某加固壳实测 mprotect(RWX) 失败后 JNI_OnLoad
    // 返回 -1），此时再回退到 memfd 快照 RX + GuestAddressSpace::Write 临时
    // 切 RW 的兼容路径。
    if (address_space_.Protect(address, size, HostProtection(protection),
                               nullptr)) {
      return GuestSyscallResult::Ok();
    }
    const bool guest_writable = (protection & kLinuxProtWrite) != 0;
    if (guest_writable && !address_space_.IsExecutable(address)) {
      // 宿主拒绝 W+X 且原页不是可执行页：至少保留 RW，guest 取指走 JIT。
      return address_space_.Protect(address, size, PROT_READ | PROT_WRITE,
                                    nullptr)
                 ? GuestSyscallResult::Ok()
                 : GuestSyscallResult::Error(EINVAL);
    }
    std::string error;
    if (address_space_.SnapshotExecutableRange(
            address, size, &error, guest_writable)) {
      return GuestSyscallResult::Ok();
    }
    __android_log_print(ANDROID_LOG_WARN, "NestVmExecMap",
                        "mprotect exec snapshot failed addr=0x%llx size=%zu %s",
                        (unsigned long long)address, size, error.c_str());
    return GuestSyscallResult::Error(EINVAL);
  }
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
} // namespace nestvm::nativevm
