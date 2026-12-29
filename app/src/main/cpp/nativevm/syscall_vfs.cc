#include "nativevm/syscall_runtime.h"
#include "nativevm/syscall_internal.h"
#include "runtime_lib/diag_log.h"

#include <cstdio>
#include <cstring>
#if defined(__ANDROID__)
#include <android/log.h>
#endif
#if defined(__linux__)
#include <sys/syscall.h>
#endif

namespace nestvm::nativevm {
using namespace syscall_internal;

namespace {

std::string NormalizeVmPath(const std::string &path) {
  std::vector<std::string> components;
  size_t start = 0;
  while (start <= path.size()) {
    const size_t end = path.find('/', start);
    const std::string component =
        path.substr(start, end == std::string::npos ? std::string::npos
                                                   : end - start);
    if (component.empty() || component == ".") {
    } else if (component == "..") {
      if (!components.empty()) components.pop_back();
    } else {
      components.push_back(component);
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  std::string normalized = "/";
  for (size_t index = 0; index < components.size(); ++index) {
    if (index != 0) normalized.push_back('/');
    normalized += components[index];
  }
  return normalized;
}

bool IsPathWithin(const std::string &path, const std::string &root) {
  return path == root ||
         (path.size() > root.size() && path.compare(0, root.size(), root) == 0 &&
          path[root.size()] == '/');
}

int CreateHostAnonymousFd(const std::string &data_root,
                          const char *prefix) {
  std::string dir = "/tmp";
  if (!data_root.empty()) {
    const std::string cache = data_root + "/cache";
    const std::string tmp = cache + "/tmp";
    if ((::mkdir(cache.c_str(), 0700) != 0 && errno != EEXIST) ||
        (::mkdir(tmp.c_str(), 0700) != 0 && errno != EEXIST)) {
      return -1;
    }
    dir = tmp;
  }
  std::string pattern = dir + "/" + prefix + "-XXXXXX";
  std::vector<char> buffer(pattern.begin(), pattern.end());
  buffer.push_back('\0');
  const int fd = ::mkstemp(buffer.data());
  if (fd < 0) return -1;
  ::unlink(buffer.data());
  ::fcntl(fd, F_SETFD, FD_CLOEXEC);
  return fd;
}

bool CanonicalizeHostPath(const std::string &path, bool follow_final,
                          std::string *canonical, int *error) {
  std::array<char, PATH_MAX> resolved{};
  if (follow_final && ::realpath(path.c_str(), resolved.data()) != nullptr) {
    *canonical = resolved.data();
    return true;
  }
  if (follow_final && errno != ENOENT) {
    *error = errno == 0 ? EIO : errno;
    return false;
  }
  const size_t slash = path.rfind('/');
  if (slash == std::string::npos) {
    *error = EINVAL;
    return false;
  }
  const std::string parent = slash == 0 ? "/" : path.substr(0, slash);
  const std::string leaf = path.substr(slash + 1);
  if (::realpath(parent.c_str(), resolved.data()) == nullptr) {
    *error = errno == 0 ? EIO : errno;
    return false;
  }
  *canonical = std::string(resolved.data());
  if (*canonical != "/") canonical->push_back('/');
  canonical->append(leaf);
  return true;
}


#if defined(__ANDROID__)
template <typename ResolvedT>
void LogResolve(const ResolvedT &result,
                bool follow_final, bool write_access) {
  if (result.error != 0) {
    NESTVM_VERBOSE_LOGI("NestVmVfs",
                        "FAIL guest=%s host=%s errno=%d follow=%d write=%d",
                        result.guest_path.c_str(), result.host_path.c_str(),
                        result.error, follow_final ? 1 : 0, write_access ? 1 : 0);
  } else if (result.guest_path.find("SGLib") != std::string::npos ||
             result.guest_path.find("sgmain") != std::string::npos) {
    NESTVM_VERBOSE_LOGI("NestVmVfs", "OK guest=%s host=%s",
                        result.guest_path.c_str(), result.host_path.c_str());
  }
}
#endif

} // namespace

std::string GuestSyscallDispatcher::ReadString(uint64_t address,
                                               uint64_t limit) const {
  std::string value;
  auto result = address_space_.ReadCString(
      static_cast<uintptr_t>(address), static_cast<size_t>(limit), &value);
  if (result != GuestAddressSpace::CStringReadResult::kOk) {
    return {};
  }
  return value;
}

uint32_t GuestSyscallDispatcher::GuestUid() const {
  return process_virtual_uid_ != 0 ? process_virtual_uid_
                                    : static_cast<uint32_t>(::getuid());
}

uint32_t GuestSyscallDispatcher::GuestGid() const {
  return process_virtual_uid_ != 0 ? process_virtual_uid_
                                    : static_cast<uint32_t>(::getgid());
}

GuestSyscallDispatcher::ResolvedPath
GuestSyscallDispatcher::ResolvePath(uint64_t dirfd, const std::string &path,
                                    bool follow_final,
                                    bool write_access) const {
  ResolvedPath result;
  result.guest_path = path;
  if (result.guest_path.empty()) {
    result.error = ENOENT;
    #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
  }
  if (result.guest_path.size() >= PATH_MAX) {
    result.error = ENAMETOOLONG;
    #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
  }
  if (result.guest_path.front() != '/') {
    std::string base = path_guest_cwd_;
    if (!IsAtFdcwd(dirfd)) {
      std::lock_guard<std::mutex> lock(fd_mutex_);
      auto found = files_.find(dirfd);
      if (found == files_.end() || found->second.guest_path.empty() ||
          found->second.guest_path.front() != '/') {
        result.error = EBADF;
        #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
      }
      base = found->second.guest_path;
      if (base.back() != '/') base.push_back('/');
      base += result.guest_path;
      result.guest_path = std::move(base);
    } else {
      if (base.empty()) base = "/";
      if (base.back() != '/') base.push_back('/');
      result.guest_path = base + result.guest_path;
    }
  }
  result.guest_path = NormalizeVmPath(result.guest_path);

  std::string host_path;
  std::string confinement_root;
  bool read_only = false;
  if (!path_data_root_.empty() && !path_package_name_.empty()) {
    for (const std::string &alias : {"/data/data/" + path_package_name_,
                                     "/data/user/0/" + path_package_name_}) {
      if (IsPathWithin(result.guest_path, alias)) {
        host_path = path_data_root_ + result.guest_path.substr(alias.size());
        confinement_root = path_data_root_;
        break;
      }
      // 祖先目录 /data、/data/user、/data/user/0（以及 /data/data）在 Android 上
      // 对应用是可 stat/穿越的；映射到宿主同名系统目录，以便 mkPath 逐级探测。
      if (host_path.empty() && IsPathWithin(alias, result.guest_path)) {
        host_path = result.guest_path;
      }
    }
    if (host_path.empty() &&
        IsPathWithin(result.guest_path, "/tmp")) {
      const std::string cache = path_data_root_ + "/cache";
      const std::string tmp = cache + "/tmp";
      if ((::mkdir(cache.c_str(), 0700) != 0 && errno != EEXIST) ||
          (::mkdir(tmp.c_str(), 0700) != 0 && errno != EEXIST)) {
        result.error = errno == 0 ? EIO : errno;
        #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
      }
      host_path = tmp + result.guest_path.substr(4);
      confinement_root = tmp;
    }
    if (host_path.empty()) {
      for (const std::string &external_prefix :
           {"/storage/emulated/0/Android/data/" + path_package_name_,
            "/sdcard/Android/data/" + path_package_name_}) {
        if (IsPathWithin(result.guest_path, external_prefix)) {
          const std::string external_root = path_data_root_ + "/external";
          if (::mkdir(external_root.c_str(), 0700) != 0 && errno != EEXIST) {
            result.error = errno == 0 ? EIO : errno;
            #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
          }
          host_path = external_root +
                      result.guest_path.substr(external_prefix.size());
          confinement_root = external_root;
          break;
        }
      }
    }
  }

  if (host_path.empty() && !path_package_name_.empty() &&
      !path_host_apk_path_.empty() &&
      result.guest_path ==
          "/data/app/" + path_package_name_ + "/base.apk") {
    host_path = path_host_apk_path_;
    read_only = true;
  }
  if (host_path.empty()) {
    if (result.guest_path == "/dev/null" ||
        result.guest_path == "/dev/zero" ||
        result.guest_path == "/dev/random" ||
        result.guest_path == "/dev/urandom") {
      host_path = result.guest_path;
    } else if (result.guest_path == "/proc/self" ||
               result.guest_path == "/proc/thread-self" ||
               result.guest_path == "/proc/self/fd" ||
               result.guest_path == "/proc/thread-self/fd" ||
               result.guest_path == "/proc/self/task" ||
               result.guest_path == "/proc/thread-self/task") {
      // /proc/self* 的目录/静态节点投影到宿主同一路径，保证 stat/access
      // 对目录本身也成立（目录枚举由 opendir 虚拟目录另行处理）。
      host_path = result.guest_path == "/proc/thread-self"
                      ? "/proc/self"
                      : (result.guest_path.rfind("/proc/thread-self/", 0) == 0
                             ? "/proc/self" + result.guest_path.substr(
                                                   std::strlen("/proc/thread-self"))
                             : result.guest_path);
      read_only = true;
    } else if (result.guest_path.rfind("/proc/self/fd/", 0) == 0 ||
               result.guest_path.rfind("/proc/thread-self/fd/", 0) == 0) {
      // /proc/self/fd/<guest_fd> 是 guest fd 的符号链接；映射到宿主同号
      // /proc/self/fd/<host_fd>，让 readlink/stat/open 看到真实目标而不是 ENOENT。
      const size_t prefix_len = result.guest_path.rfind("/proc/self/fd/", 0) == 0
                                    ? std::strlen("/proc/self/fd/")
                                    : std::strlen("/proc/thread-self/fd/");
      const std::string fd_text = result.guest_path.substr(prefix_len);
      bool valid_fd = !fd_text.empty() && fd_text.size() <= 10;
      uint64_t guest_fd = 0;
      for (char c : fd_text) {
        if (c < '0' || c > '9') { valid_fd = false; break; }
        guest_fd = guest_fd * 10 + static_cast<uint64_t>(c - '0');
      }
      const int host_fd = valid_fd ? HostFd(guest_fd) : -1;
      if (host_fd >= 0) {
        host_path = "/proc/self/fd/" + std::to_string(host_fd);
        read_only = true;
      } else {
        result.error = ENOENT;
        #if defined(__ANDROID__)
        LogResolve(result, follow_final, write_access);
        #endif
        return result;
      }
    } else if (result.guest_path.rfind("/proc/", 0) == 0 ||
               result.guest_path == "/proc") {
      result.error = ENOENT;
      #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
    } else {
      for (const std::string &root :
           {"/system", "/vendor", "/product", "/odm", "/apex", "/data/app"}) {
        if (IsPathWithin(result.guest_path, root)) {
          host_path = result.guest_path;
          confinement_root = root;
          read_only = true;
          break;
        }
      }
    }
  }
  if (host_path.empty()) {
    result.error = EACCES;
    #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
  }
  if (read_only && write_access) {
    result.error = EROFS;
    #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
  }

  std::string canonical_root;
  if (!confinement_root.empty()) {
    std::array<char, PATH_MAX> resolved_root{};
    if (::realpath(confinement_root.c_str(), resolved_root.data()) == nullptr) {
      result.error = errno == 0 ? EIO : errno;
      #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
    }
    canonical_root = resolved_root.data();
  }
  if (!CanonicalizeHostPath(host_path, follow_final, &result.host_path,
                            &result.error)) {
    #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
  }
  if (!canonical_root.empty() &&
      !IsPathWithin(result.host_path, canonical_root)) {
    result.host_path.clear();
    result.error = EACCES;
  }
  #if defined(__ANDROID__)
    LogResolve(result, follow_final, write_access);
#endif
    return result;
}

int GuestSyscallDispatcher::ResolveHostPath(
    uint64_t dirfd, const std::string &guest_path, bool follow_final,
    bool write_access, std::string *host_path,
    std::string *resolved_guest_path) const {
  const ResolvedPath resolved =
      ResolvePath(dirfd, guest_path, follow_final, write_access);
  if (resolved_guest_path != nullptr) {
    *resolved_guest_path = resolved.guest_path;
  }
  if (resolved.error != 0) {
    return resolved.error;
  }
  if (host_path != nullptr) *host_path = resolved.host_path;
  return 0;
}

int GuestSyscallDispatcher::ChangeDirectory(const std::string &guest_path) {
  const ResolvedPath resolved =
      ResolvePath(static_cast<uint64_t>(AT_FDCWD), guest_path, true, false);
  if (resolved.error != 0) {
    return resolved.error;
  }
  struct stat status {};
  if (::stat(resolved.host_path.c_str(), &status) != 0) {
    return errno == 0 ? EIO : errno;
  }
  if (!S_ISDIR(status.st_mode)) {
    return ENOTDIR;
  }
  path_guest_cwd_ = resolved.guest_path;
  return 0;
}

GuestSyscallResult
GuestSyscallDispatcher::IsTerminal(uint64_t guest_fd) const {
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    if (found->second.device == VirtualDevice::kFull) {
      return GuestSyscallResult::Ok();
    }
  }
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  errno = 0;
  const int result = ::isatty(host_fd);
  return result < 0 ? GuestSyscallResult::Error(errno == 0 ? EIO : errno)
                    : GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult
GuestSyscallDispatcher::FchmodFd(uint64_t guest_fd, uint32_t mode) const {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  return ::fchmod(host_fd, static_cast<mode_t>(mode)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::Fstatfs(uint64_t guest_fd,
                                uint64_t output) const {
  constexpr uint64_t kGuestExt4Magic = 0xef53;
  constexpr uint64_t kGuestTmpfsMagic = 0x01021994;
  constexpr uint64_t kGuestProcMagic = 0x9fa0;
  if (!address_space_.IsWritable(output, sizeof(GuestStatFs))) {
    return GuestSyscallResult::Error(EFAULT);
  }

  FdEntry entry;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    entry = found->second;
  }

  GuestStatFs info{};
  info.type = kGuestExt4Magic;
  if (entry.host_fd >= 0) {
    struct statvfs host {};
    if (::fstatvfs(entry.host_fd, &host) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    info.block_size = host.f_bsize;
    info.fragment_size = host.f_frsize;
    info.blocks = host.f_blocks;
    info.blocks_free = host.f_bfree;
    info.blocks_available = host.f_bavail;
    info.files = host.f_files;
    info.files_free = host.f_ffree;
    info.name_length = host.f_namemax;
    info.flags = host.f_flag;
    const uint64_t fsid = static_cast<uint64_t>(host.f_fsid);
    info.fsid[0] = static_cast<int32_t>(fsid);
    info.fsid[1] = static_cast<int32_t>(fsid >> 32);
  } else {
    info.type = entry.guest_path.rfind("/proc/", 0) == 0 ||
                        entry.guest_path == "/proc"
                    ? kGuestProcMagic
                    : kGuestTmpfsMagic;
    info.block_size = guest_page_size_;
    info.fragment_size = guest_page_size_;
    info.name_length = 255;
  }
  return address_space_.Write(output, &info, sizeof(info))
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(EFAULT);
}

GuestSyscallResult
GuestSyscallDispatcher::ValidateFd(uint64_t guest_fd) const {
  std::lock_guard<std::mutex> lock(fd_mutex_);
  return files_.find(guest_fd) == files_.end()
             ? GuestSyscallResult::Error(EBADF)
             : GuestSyscallResult::Ok();
}

GuestSyscallResult
GuestSyscallDispatcher::DuplicateHostFd(uint64_t guest_fd) const {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  const int duplicate = ::dup(host_fd);
  return duplicate < 0 ? GuestSyscallResult::Error(errno)
                       : GuestSyscallResult::Ok(duplicate);
}

bool GuestSyscallDispatcher::ProjectProcessFile(const std::string &path,
                                                std::string *bytes) {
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
  if (path == "/proc/cpuinfo") {
    *bytes = GuestCpuInfoDocument();
    return true;
  }
  if (path == "/proc/meminfo") {
    *bytes = "MemTotal:       2531992 kB\n"
             "MemFree:         215132 kB\n"
             "MemAvailable:    918756 kB\n"
             "Buffers:              0 kB\n"
             "Cached:               0 kB\n"
             "SwapTotal:            0 kB\n"
             "SwapFree:             0 kB\n";
    return true;
  }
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
    const bool current_virtual =
        requested_pid == static_cast<long>(pid);
    const bool child_parent =
        path_forked_child_ &&
        requested_pid == static_cast<long>(host_parent_pid);
    if (end != path.c_str() + slash ||
        (!current_host && !current_virtual && !child_parent)) {
      return false;
    }
    suffix = path.substr(slash + 1);
  }
  const uint32_t uid = process_virtual_uid_ != 0
                           ? process_virtual_uid_
                           : static_cast<uint32_t>(::getuid());
  const uint32_t gid = uid;
  const uint32_t group_id =
      process_virtual_group_id_ != 0 ? process_virtual_group_id_ : pid;
  const uint32_t session_id =
      process_virtual_session_id_ != 0 ? process_virtual_session_id_ : pid;
  if (suffix == "mountinfo") {
    *bytes = GuestMountInfoDocument(path_package_name_);
    return true;
  }
  if (suffix == "maps" || suffix == "smaps") {
    *bytes = GuestMapsDocument(address_space_, suffix == "smaps");
    return true;
  }
  if (suffix == "smaps_rollup") {
    *bytes = "Rss:               0 kB\n"
             "Pss:               0 kB\n"
             "Pss_Anon:          0 kB\n"
             "Pss_File:          0 kB\n";
    return true;
  }
  if (suffix == "pagemap") {
    bytes->assign(8, '\0');
    return true;
  }
  if (suffix == "statm") {
    size_t total = 0;
    size_t resident = 0;
    const std::vector<GuestRange> ranges = address_space_.SnapshotRanges();
    for (const GuestRange &range : ranges) {
      if (range.begin >= range.end) continue;
      const size_t pages =
          (range.end - range.begin) / std::max<size_t>(1, guest_page_size_);
      total += pages;
      if (range.kind != GuestMemoryKind::kGuard) resident += pages;
    }
    *bytes = std::to_string(total) + " " + std::to_string(resident) +
             " 0 0 0 0 0\n";
    return true;
  }
  if (suffix == "limits") {
    *bytes =
        "Limit                     Soft Limit           Hard Limit           "
        "Units\n"
        "Max cpu time              unlimited            unlimited            "
        "seconds\n"
        "Max file size             unlimited            unlimited            "
        "bytes\n"
        "Max data size             unlimited            unlimited            "
        "bytes\n"
        "Max stack size            8388608              8388608              "
        "bytes\n"
        "Max resident set          unlimited            unlimited            "
        "bytes\n"
        "Max processes             4096                 4096                 "
        "processes\n"
        "Max open files            32768                32768                "
        "files\n"
        "Max address space         unlimited            unlimited            "
        "bytes\n"
        "Max locked memory         67108864             67108864             "
        "bytes\n";
    return true;
  }
  if (suffix == "mounts") {
    const std::string data = "/data/user/0/" + path_package_name_;
    *bytes = "rootfs / rootfs rw,relatime 0 0\n"
             "/dev/block/data " +
             data +
             " ext4 rw,nosuid,nodev,noexec,relatime 0 0\n"
             "tmpfs /storage/emulated/0/Android/data/" +
             path_package_name_ + " tmpfs rw,nosuid,nodev,noexec 0 0\n"
             "devtmpfs /dev devtmpfs rw,nosuid,relatime 0 0\n"
             "proc /proc proc rw,nosuid,nodev,noexec,relatime 0 0\n";
    return true;
  }
  constexpr const char *kFdInfoPrefix = "/proc/self/fdinfo/";
  constexpr const char *kThreadFdInfoPrefix = "/proc/thread-self/fdinfo/";
  const char *fd_info_prefix = nullptr;
  if (path.rfind(kFdInfoPrefix, 0) == 0) {
    fd_info_prefix = kFdInfoPrefix;
  } else if (path.rfind(kThreadFdInfoPrefix, 0) == 0) {
    fd_info_prefix = kThreadFdInfoPrefix;
  }
  if (fd_info_prefix != nullptr) {
    char *end = nullptr;
    const unsigned long guest_fd =
        std::strtoul(path.c_str() + std::strlen(fd_info_prefix), &end, 10);
    if (end == nullptr || *end != '\0') return false;
    FdEntry entry;
    {
      std::lock_guard<std::mutex> lock(fd_mutex_);
      auto found = files_.find(guest_fd);
      if (found == files_.end()) return false;
      entry = found->second;
    }
    off_t position = static_cast<off_t>(entry.virtual_offset);
    if (entry.host_fd >= 0) {
      const off_t host_position = ::lseek(entry.host_fd, 0, SEEK_CUR);
      if (host_position >= 0) position = host_position;
    }
    const int info_flags =
        entry.flags & (kLinuxOAccMode | kLinuxOAppend | kLinuxONonblock);
    *bytes = "pos:\t" + std::to_string(position) +
             "\nflags:\t" + std::to_string(info_flags) +
             "\nmnt_id:\t0\nino:\t" + std::to_string(guest_fd) + "\n";
    return true;
  }
  if (suffix == "cmdline") {
    bytes->assign(path_package_name_);
    bytes->push_back('\0');
    return true;
  }
  if (suffix == "comm") {
    *bytes = path_package_name_ + "\n";
    return true;
  }
  if (suffix == "stat") {
    *bytes = GuestProcessStat(pid, parent_pid, group_id, session_id,
                              path_package_name_);
    return true;
  }
  if (suffix == "status") {
    const size_t thread_count = std::max<size_t>(
        1, threads_.SnapshotThreads().size());
    *bytes = "Name:\t" + path_package_name_ + "\n" +
             "Umask:\t0077\n" +
             "State:\tR (running)\n" +
             "Tgid:\t" + std::to_string(pid) + "\n" +
             "Ngid:\t0\n" +
             "Pid:\t" + std::to_string(pid) + "\n" +
             "PPid:\t" + std::to_string(parent_pid) + "\n" +
             "TracerPid:\t0\n" +
             "Uid:\t" + std::to_string(uid) + "\t" + std::to_string(uid) +
             "\t" + std::to_string(uid) + "\t" + std::to_string(uid) + "\n" +
             "Gid:\t" + std::to_string(gid) + "\t" + std::to_string(gid) +
             "\t" + std::to_string(gid) + "\t" + std::to_string(gid) + "\n" +
             "FDSize:\t64\n" +
             "Groups:\t" + std::to_string(gid) + "\n" +
             GuestNamespaceIdentity(pid, pid, group_id, session_id) +
             "VmPeak:\t 4194304 kB\n"
             "VmSize:\t 2097152 kB\n"
             "VmLck:\t       0 kB\n"
             "VmPin:\t       0 kB\n"
             "VmHWM:\t  131072 kB\n"
             "VmRSS:\t  131072 kB\n"
             "RssAnon:\t   65536 kB\n"
             "RssFile:\t   65536 kB\n"
             "RssShmem:\t       0 kB\n"
             "VmData:\t  262144 kB\n"
             "VmStk:\t     132 kB\n"
             "VmExe:\t       4 kB\n"
             "VmLib:\t   65536 kB\n"
             "VmPTE:\t     512 kB\n"
             "VmSwap:\t       0 kB\n"
             "CoreDumping:\t0\n"
             "THP_enabled:\t0\n"
             "Threads:\t" + std::to_string(thread_count) + "\n" +
             "SigQ:\t0/12000\n"
             "SigPnd:\t0000000000000000\n"
             "ShdPnd:\t0000000000000000\n"
             "SigBlk:\t0000000000000000\n"
             "SigIgn:\t0000000000000000\n"
             "SigCgt:\t0000000000000000\n"
             "CapInh:\t0000000000000000\n"
             "CapPrm:\t0000000000000000\n"
             "CapEff:\t0000000000000000\n"
             "CapBnd:\t0000000000000000\n"
             "CapAmb:\t0000000000000000\n"
             "NoNewPrivs:\t0\n"
             "Seccomp:\t2\n"
             "Seccomp_filters:\t1\n"
             "Speculation_Store_Bypass:\tthread vulnerable\n"
             "SpeculationIndirectBranch:\talways enabled\n"
             "Cpus_allowed:\t00000000,000000ff\n"
             "Cpus_allowed_list:\t0-7\n"
             "Mems_allowed:\t00000000,00000001\n"
             "Mems_allowed_list:\t0\n"
             "voluntary_ctxt_switches:\t0\n"
             "nonvoluntary_ctxt_switches:\t0\n";
    return true;
  }
  if (suffix == "attr/current") {
    *bytes = GuestSelinuxLabel(uid) + "\n";
    return true;
  }
  if (suffix == "cgroup") {
    *bytes = "0::/\n";
    return true;
  }
  if (suffix == "loginuid") {
    *bytes = "4294967295\n";
    return true;
  }
  if (suffix == "oom_score") {
    *bytes = "0\n";
    return true;
  }
  if (suffix == "oom_score_adj") {
    *bytes = "0\n";
    return true;
  }
  if (suffix == "wchan") {
    *bytes = "0\n";
    return true;
  }
  if (suffix.rfind("task/", 0) == 0 && suffix.size() >= 5 &&
      suffix.compare(suffix.size() - 5, 5, "/comm") == 0) {
    const size_t tid_start = 5;
    const size_t tid_end = suffix.find('/', tid_start);
    if (tid_end != std::string::npos) {
      char *end = nullptr;
      const long tid = std::strtol(suffix.c_str() + tid_start, &end, 10);
      if (end == suffix.c_str() + tid_end && tid > 0 &&
          static_cast<uint64_t>(tid) <= UINT32_MAX) {
        GuestThread *thread = threads_.Find(static_cast<uint32_t>(tid));
        *bytes =
            (thread != nullptr ? thread->name() : path_package_name_) + "\n";
        return true;
      }
    }
  }
  if (suffix.rfind("task/", 0) == 0) {
    const size_t tid_start = 5;
    const size_t tid_end = suffix.find('/', tid_start);
    if (tid_end != std::string::npos) {
      char *end = nullptr;
      const long tid =
          std::strtol(suffix.c_str() + tid_start, &end, 10);
      if (end == suffix.c_str() + tid_end && tid > 0 &&
          static_cast<uint64_t>(tid) <= UINT32_MAX) {
        GuestThread *thread = threads_.Find(static_cast<uint32_t>(tid));
        const std::string thread_name =
            thread != nullptr ? thread->name() : path_package_name_;
        const std::string task_suffix = suffix.substr(tid_end);
        if (task_suffix == "/stat") {
          *bytes = GuestProcessStat(static_cast<uint32_t>(tid), parent_pid,
                                    group_id, session_id, thread_name);
          return true;
        }
        if (task_suffix == "/status") {
          *bytes = "Name:\t" + thread_name + "\nTgid:\t" +
                   std::to_string(pid) + "\nPid:\t" +
                   std::to_string(tid) + "\nPPid:\t" +
                   std::to_string(parent_pid) + "\nTracerPid:\t0\nUid:\t" +
                   std::to_string(uid) + "\t" + std::to_string(uid) + "\t" +
                   std::to_string(uid) + "\t" + std::to_string(uid) +
                   "\nGid:\t" + std::to_string(gid) + "\t" +
                   std::to_string(gid) + "\t" + std::to_string(gid) + "\t" +
                   std::to_string(gid) + "\n" +
                   GuestNamespaceIdentity(pid, static_cast<uint32_t>(tid),
                                          group_id, session_id);
          return true;
        }
      }
    }
  }
  return false;
}

GuestSyscallResult GuestSyscallDispatcher::MemfdCreate(uint64_t name_address,
                                                       int flags) {
  constexpr int kMfdCloexec = 0x1;
  constexpr int kMfdAllowSealing = 0x2;
  if ((flags & ~(kMfdCloexec | kMfdAllowSealing)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  std::string name =
      name_address != 0 ? ReadString(name_address, 249) : std::string();
  if (name.empty()) name = "nestvm-memfd";
  for (char &ch : name) {
    if (ch == '/' || ch == '\n' || ch == '\0') ch = '_';
  }
  const int host_fd = CreateHostAnonymousFd(path_data_root_, "nestvm-memfd");
  if (host_fd < 0)
    return GuestSyscallResult::Error(errno == 0 ? EIO : errno);
  if ((flags & kMfdCloexec) != 0) {
    ::fcntl(host_fd, F_SETFD, FD_CLOEXEC);
  }
  const uint64_t guest_fd = AddGuestFd(
      host_fd, true, "/memfd:" + name + " (deleted)",
      (flags & kMfdCloexec) != 0 ? kLinuxOCloexec : 0);
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) {
      ::close(host_fd);
      return GuestSyscallResult::Error(EMFILE);
    }
    found->second.memfd = std::make_shared<MemfdState>();
    found->second.memfd->allow_sealing = (flags & kMfdAllowSealing) != 0;
  }
  return GuestSyscallResult::Ok(guest_fd);
}

GuestSyscallResult
GuestSyscallDispatcher::OpenAshmem(int flags) {
  const int host_fd = CreateHostAnonymousFd(path_data_root_, "nestvm-ashmem");
  if (host_fd < 0)
    return GuestSyscallResult::Error(errno == 0 ? EIO : errno);
  const uint64_t guest_fd =
      AddGuestFd(host_fd, true, "/dev/ashmem", flags);
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) {
      ::close(host_fd);
      return GuestSyscallResult::Error(EMFILE);
    }
    found->second.ashmem = std::make_shared<AshmemState>();
  }
  return GuestSyscallResult::Ok(guest_fd);
}

GuestSyscallResult
GuestSyscallDispatcher::CreateAshmem(uint64_t name_address, uint64_t size) {
  GuestSyscallResult created = OpenAshmem(O_RDWR);
  if (created.error != 0) return created;
  const uint64_t guest_fd = created.value;
  GuestSyscallResult status = GuestSyscallResult::Ok();
  if (name_address != 0) {
    status = Ioctl(guest_fd, kAshMemSetName, name_address);
  }
  if (status.error == 0) {
    status = Ioctl(guest_fd, kAshMemSetSize, size);
  }
  if (status.error != 0) {
    Close(guest_fd);
    return status;
  }
  return GuestSyscallResult::Ok(guest_fd);
}

GuestSyscallResult
GuestSyscallDispatcher::AshmemGetSize(uint64_t guest_fd) {
  return Ioctl(guest_fd, kAshMemGetSize, 0);
}

GuestSyscallResult
GuestSyscallDispatcher::AshmemSetProt(uint64_t guest_fd,
                                      uint64_t protection) {
  return Ioctl(guest_fd, kAshMemSetProtMask, protection);
}

uint32_t GuestSyscallDispatcher::Umask(uint32_t mask) {
  const uint32_t previous = process_umask_;
  process_umask_ = mask & 0777;
  return previous;
}

GuestSyscallResult
GuestSyscallDispatcher::FaccessAt(const Arguments &arguments) {
  const bool cwd = IsAtFdcwd(arguments[0]);
  if (!cwd && HostFd(arguments[0]) < 0)
    return GuestSyscallResult::Error(EBADF);
  const int flags = static_cast<int>(arguments[3]);
  if ((flags & ~(kLinuxAtSymlinkNofollow | kLinuxAtEaccess)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const std::string access_path = ReadString(arguments[1]);
  std::string projected;
  if (ProjectProcessFile(access_path, &projected)) {
    if ((arguments[2] & (W_OK | X_OK)) != 0)
      return GuestSyscallResult::Error(EACCES);
    return GuestSyscallResult::Ok();
  }
  const ResolvedPath resolved =
      ResolvePath(arguments[0], access_path,
                  (flags & kLinuxAtSymlinkNofollow) == 0,
                  (arguments[2] & W_OK) != 0);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
  return ::faccessat(AT_FDCWD, resolved.host_path.c_str(),
                     static_cast<int>(arguments[2]),
                     static_cast<int>(arguments[3])) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::ReadlinkAt(const Arguments &arguments) {
  const bool cwd = IsAtFdcwd(arguments[0]);
  if (!cwd && HostFd(arguments[0]) < 0)
    return GuestSyscallResult::Error(EBADF);
  if (arguments[3] > SIZE_MAX ||
      !address_space_.IsWritable(arguments[2], arguments[3])) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const std::string guest_path = ReadString(arguments[1]);
  constexpr const char *kFdPrefix = "/proc/self/fd/";
  if (guest_path.rfind(kFdPrefix, 0) == 0) {
    char *end = nullptr;
    const unsigned long guest_fd =
        std::strtoul(guest_path.c_str() + std::strlen(kFdPrefix), &end, 10);
    if (end != nullptr && *end == '\0') {
      std::string link;
      {
        std::lock_guard<std::mutex> lock(fd_mutex_);
        auto entry = files_.find(guest_fd);
        if (entry == files_.end())
          return GuestSyscallResult::Error(EBADF);
        link = entry->second.guest_path;
        if (link.empty()) {
          link = "anon_inode:[" + std::to_string(guest_fd) + "]";
        }
      }
      if (link.size() > arguments[3]) {
        return GuestSyscallResult::Error(ERANGE);
      }
      if (!address_space_.Write(arguments[2], link.c_str(), link.size())) {
        return GuestSyscallResult::Error(EFAULT);
      }
      return GuestSyscallResult::Ok(link.size());
    }
  }
  const ResolvedPath resolved =
      ResolvePath(arguments[0], guest_path, false, false);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
  const ssize_t result =
      ::readlinkat(AT_FDCWD, resolved.host_path.c_str(),
                   reinterpret_cast<char *>(arguments[2]),
                   static_cast<size_t>(arguments[3]));
  if (result > 0 && guest_path.rfind(kFdPrefix, 0) == 0) {
    std::vector<char> value(static_cast<size_t>(result) + 1, '\0');
    address_space_.Read(arguments[2], value.data(),
                        static_cast<size_t>(result));
    constexpr const char *kHostAlias = "/data/data/com.nestvm.host";
    constexpr const char *kHostCanonical = "/data/user/0/com.nestvm.host";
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

GuestSyscallResult
GuestSyscallDispatcher::SymlinkAt(const Arguments &arguments) {
  const std::string target = ReadString(arguments[0]);
  if (target.empty()) return GuestSyscallResult::Error(ENOENT);
  const ResolvedPath link_path =
      ResolvePath(arguments[1], ReadString(arguments[2]), false, true);
  if (link_path.error != 0) {
    return GuestSyscallResult::Error(link_path.error);
  }
  return ::symlink(target.c_str(), link_path.host_path.c_str()) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::LinkAt(const Arguments &arguments) {
  const int flags = static_cast<int>(arguments[4]);
#if defined(__ANDROID__)
  const std::string link_trace_source = ReadString(arguments[1]);
  const std::string link_trace_dest = ReadString(arguments[3]);
  const bool link_trace = (flags & kLinuxAtEmptyPath) != 0 ||
                          link_trace_source.find("ajx-biz") != std::string::npos ||
                          link_trace_dest.find("ajx-biz") != std::string::npos ||
                          link_trace_source.find("xcdn") != std::string::npos ||
                          link_trace_dest.find("xcdn") != std::string::npos ||
                          link_trace_source.find(".tmp") != std::string::npos ||
                          link_trace_dest.find(".tmp") != std::string::npos ||
                          link_trace_source.find("A529") != std::string::npos ||
                          link_trace_dest.find("A529") != std::string::npos;
#endif
  if ((flags & ~(kLinuxAtSymlinkFollow | kLinuxAtEmptyPath)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const std::string source_guest_path = ReadString(arguments[1]);
  const ResolvedPath destination =
      ResolvePath(arguments[2], ReadString(arguments[3]), false, true);
  if (destination.error != 0) {
    return GuestSyscallResult::Error(destination.error);
  }
  // Android O_TMPFILE 落盘标准路径：linkat(tmp_fd, "", dirfd, name,
  // AT_EMPTY_PATH)。旧实现直接 EINVAL，高德 xcdn 下载几十 MB 的 AJX/地图
  // 资源包明明写成功却无法链接到最终文件名，最终包体/图片/样式全部缺失。
  if ((flags & kLinuxAtEmptyPath) != 0 && source_guest_path.empty()) {
    const int host_fd = IsAtFdcwd(arguments[0]) ? -1 : HostFd(arguments[0]);
    if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
    const int link_flags = (flags & kLinuxAtSymlinkFollow) != 0
                               ? AT_SYMLINK_FOLLOW
                               : 0;
    // bionic 的 linkat 包装对 AT_EMPTY_PATH 校验较严，直接走原始 syscall。
    const int result = static_cast<int>(::syscall(
        __NR_linkat, host_fd, "", AT_FDCWD, destination.host_path.c_str(),
        link_flags | AT_EMPTY_PATH));
#if defined(__ANDROID__)
    if (link_trace) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmAjxTrace",
                          "linkat-empty srcfd=%d dst=%s flags=0x%x rc=%d errno=%d",
                          host_fd, link_trace_dest.c_str(), link_flags, result,
                          result == 0 ? 0 : errno);
    }
#endif
    return result == 0 ? GuestSyscallResult::Ok()
                       : GuestSyscallResult::Error(errno);
  }
  const ResolvedPath source =
      ResolvePath(arguments[0], source_guest_path,
                  (flags & kLinuxAtSymlinkFollow) != 0, false);
  if (source.error != 0) {
    return GuestSyscallResult::Error(source.error);
  }
  const int link_result =
      ::linkat(AT_FDCWD, source.host_path.c_str(), AT_FDCWD,
               destination.host_path.c_str(),
               (flags & kLinuxAtSymlinkFollow) != 0 ? AT_SYMLINK_FOLLOW : 0);
#if defined(__ANDROID__)
  if (link_trace) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmAjxTrace",
                        "linkat src=%s dst=%s flags=0x%x rc=%d errno=%d",
                        link_trace_source.c_str(), link_trace_dest.c_str(),
                        flags, link_result, link_result == 0 ? 0 : errno);
  }
#endif
  return link_result == 0 ? GuestSyscallResult::Ok()
                          : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::FchmodAt(const Arguments &arguments,
                                 bool flags_supported) {
  const int flags =
      flags_supported ? static_cast<int>(arguments[3]) : 0;
  if ((flags & ~kLinuxAtSymlinkNofollow) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const bool nofollow = (flags & kLinuxAtSymlinkNofollow) != 0;
  const ResolvedPath resolved =
      ResolvePath(arguments[0], ReadString(arguments[1]), !nofollow, true);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
#if defined(__APPLE__)
  const int result = nofollow
                         ? ::lchmod(resolved.host_path.c_str(),
                                    static_cast<mode_t>(arguments[2]))
                         : ::chmod(resolved.host_path.c_str(),
                                   static_cast<mode_t>(arguments[2]));
#else
  const int result = ::fchmodat(
      AT_FDCWD, resolved.host_path.c_str(), static_cast<mode_t>(arguments[2]),
      nofollow ? AT_SYMLINK_NOFOLLOW : 0);
#endif
  return result == 0 ? GuestSyscallResult::Ok()
                     : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::FchownAt(const Arguments &arguments) {
  const int flags = static_cast<int>(arguments[4]);
  if ((flags & ~kLinuxAtSymlinkNofollow) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const uint32_t uid = static_cast<uint32_t>(arguments[2]);
  const uint32_t gid = static_cast<uint32_t>(arguments[3]);
  const uint32_t current_uid = GuestUid();
  const uint32_t current_gid = GuestGid();
  if ((uid != UINT32_MAX && uid != current_uid) ||
      (gid != UINT32_MAX && gid != current_gid)) {
    return GuestSyscallResult::Error(EPERM);
  }
  const bool nofollow = (flags & kLinuxAtSymlinkNofollow) != 0;
  const ResolvedPath resolved =
      ResolvePath(arguments[0], ReadString(arguments[1]), !nofollow, true);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult
GuestSyscallDispatcher::Utimensat(const Arguments &arguments) {
  const int flags = static_cast<int>(arguments[3]);
  if ((flags & ~(kLinuxAtSymlinkNofollow | kLinuxAtEmptyPath)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  if (arguments[2] != 0 &&
      !address_space_.IsReadable(arguments[2], sizeof(timespec) * 2)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const std::string guest_path =
      arguments[1] != 0 ? ReadString(arguments[1]) : std::string();
  const timespec *times =
      reinterpret_cast<const timespec *>(arguments[2]);
  if (guest_path.empty()) {
    if (IsAtFdcwd(arguments[0])) return GuestSyscallResult::Error(EBADF);
    int host_fd = -1;
    {
      std::lock_guard<std::mutex> lock(fd_mutex_);
      auto found = files_.find(arguments[0]);
      if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
      host_fd = found->second.host_fd;
    }
    if (host_fd < 0) return GuestSyscallResult::Error(EINVAL);
    return ::futimens(host_fd, times) == 0
               ? GuestSyscallResult::Ok()
               : GuestSyscallResult::Error(errno);
  }

  const ResolvedPath resolved =
      ResolvePath(arguments[0], guest_path,
                  (flags & kLinuxAtSymlinkNofollow) == 0, true);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
  const int host_flags =
      (flags & kLinuxAtSymlinkNofollow) != 0 ? AT_SYMLINK_NOFOLLOW : 0;
  return ::utimensat(AT_FDCWD, resolved.host_path.c_str(), times, host_flags) ==
                 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult
GuestSyscallDispatcher::Statfs(const Arguments &arguments) {
  constexpr uint64_t kGuestExt4Magic = 0xef53;
  constexpr uint64_t kGuestTmpfsMagic = 0x01021994;
  constexpr uint64_t kGuestProcMagic = 0x9fa0;
  if (!address_space_.IsWritable(arguments[1], sizeof(GuestStatFs))) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const std::string guest_path = ReadString(arguments[0]);
  if (guest_path.empty()) return GuestSyscallResult::Error(ENOENT);

  GuestStatFs info{};
  info.type = kGuestExt4Magic;
  if (guest_path == "/proc" || guest_path.rfind("/proc/", 0) == 0 ||
      guest_path == "/dev" || guest_path.rfind("/dev/", 0) == 0) {
    info.type = guest_path.rfind("/proc", 0) == 0 ? kGuestProcMagic
                                                  : kGuestTmpfsMagic;
    info.block_size = guest_page_size_;
    info.fragment_size = guest_page_size_;
    info.name_length = 255;
  } else {
    const ResolvedPath resolved =
        ResolvePath(arguments[0], guest_path, true, false);
    if (resolved.error != 0) {
      return GuestSyscallResult::Error(resolved.error);
    }
    struct statvfs host {};
    if (::statvfs(resolved.host_path.c_str(), &host) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    info.block_size = host.f_bsize;
    info.fragment_size = host.f_frsize;
    info.blocks = host.f_blocks;
    info.blocks_free = host.f_bfree;
    info.blocks_available = host.f_bavail;
    info.files = host.f_files;
    info.files_free = host.f_ffree;
    info.name_length = host.f_namemax;
    info.flags = host.f_flag;
    const uint64_t fsid = static_cast<uint64_t>(host.f_fsid);
    info.fsid[0] = static_cast<int32_t>(fsid);
    info.fsid[1] = static_cast<int32_t>(fsid >> 32);
  }
  return address_space_.Write(arguments[1], &info, sizeof(info))
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(EFAULT);
}

GuestSyscallResult
GuestSyscallDispatcher::RenameAt(const Arguments &arguments,
                                 bool rename_at_2) {
  const uint64_t old_dirfd = arguments[0];
  const uint64_t old_path_address = arguments[1];
  const uint64_t new_dirfd = arguments[2];
  const uint64_t new_path_address = arguments[3];
  constexpr uint64_t kRenameNoReplace = 0x1;
  constexpr uint64_t kRenameExchange = 0x2;
  const uint64_t rename_flags = rename_at_2 ? arguments[4] : 0;
  if ((rename_flags & ~(kRenameNoReplace | kRenameExchange)) != 0 ||
      ((rename_flags & kRenameNoReplace) != 0 &&
       (rename_flags & kRenameExchange) != 0)) {
    return GuestSyscallResult::Error(ENOTSUP);
  }
  const ResolvedPath old_path =
      ResolvePath(old_dirfd, ReadString(old_path_address), false, true);
  if (old_path.error != 0) {
    return GuestSyscallResult::Error(old_path.error);
  }
  const ResolvedPath new_path =
      ResolvePath(new_dirfd, ReadString(new_path_address), false, true);
  if (new_path.error != 0) {
    return GuestSyscallResult::Error(new_path.error);
  }
  int result = -1;
#if defined(__APPLE__)
  int host_flags = 0;
  if ((rename_flags & kRenameNoReplace) != 0) host_flags |= RENAME_EXCL;
  if ((rename_flags & kRenameExchange) != 0) host_flags |= RENAME_SWAP;
  result = host_flags == 0
               ? ::rename(old_path.host_path.c_str(),
                          new_path.host_path.c_str())
               : ::renamex_np(old_path.host_path.c_str(),
                              new_path.host_path.c_str(), host_flags);
#elif defined(__linux__) && defined(SYS_renameat2)
  result = static_cast<int>(::syscall(
      SYS_renameat2, AT_FDCWD, old_path.host_path.c_str(), AT_FDCWD,
      new_path.host_path.c_str(), static_cast<unsigned>(rename_flags)));
#else
  if (rename_flags != 0) return GuestSyscallResult::Error(ENOTSUP);
  result = ::rename(old_path.host_path.c_str(), new_path.host_path.c_str());
#endif
#if defined(__ANDROID__)
  if (old_path.host_path.find("ajx-biz") != std::string::npos ||
      new_path.host_path.find("ajx-biz") != std::string::npos ||
      old_path.host_path.find("xcdn") != std::string::npos ||
      new_path.host_path.find("xcdn") != std::string::npos ||
      old_path.host_path.find(".tmp") != std::string::npos ||
      new_path.host_path.find(".tmp") != std::string::npos ||
      old_path.host_path.find("A529") != std::string::npos ||
      new_path.host_path.find("A529") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmAjxTrace",
                        "rename %s -> %s flags=0x%llx rc=%d errno=%d",
                        old_path.host_path.c_str(), new_path.host_path.c_str(),
                        (unsigned long long)rename_flags, result,
                        result == 0 ? 0 : errno);
  }
#endif
  return result == 0 ? GuestSyscallResult::Ok()
                     : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Ftruncate(uint64_t fd,
                                                     uint64_t length) {
  int host_fd = -1;
  std::shared_ptr<MemfdState> memfd;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
    memfd = found->second.memfd;
  }
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (memfd != nullptr) {
    std::lock_guard<std::mutex> lock(memfd->mutex);
    if ((memfd->seals &
         (kMemfdSealWrite | kMemfdSealFutureWrite)) != 0) {
      return GuestSyscallResult::Error(EPERM);
    }
    struct stat status {};
    if (::fstat(host_fd, &status) != 0) {
      return GuestSyscallResult::Error(errno);
    }
    if ((memfd->seals & kMemfdSealShrink) != 0 &&
        length < static_cast<uint64_t>(status.st_size)) {
      return GuestSyscallResult::Error(EPERM);
    }
    if ((memfd->seals & kMemfdSealGrow) != 0 &&
        length > static_cast<uint64_t>(status.st_size)) {
      return GuestSyscallResult::Error(EPERM);
    }
  }
  return ::ftruncate(host_fd, static_cast<off_t>(length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Ioctl(uint64_t guest_fd,
                                                 uint64_t request,
                                                 uint64_t argument) {
  int host_fd = -1;
  std::shared_ptr<AshmemState> ashmem;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(guest_fd);
    if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
    host_fd = found->second.host_fd;
    ashmem = found->second.ashmem;
  }
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (ashmem != nullptr) {
    std::lock_guard<std::mutex> lock(ashmem->mutex);
    if (request == kAshMemSetName) {
      if (argument == 0 || !address_space_.IsReadable(argument, 1)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      ashmem->name = ReadString(argument, kAshMemNameLength);
      return GuestSyscallResult::Ok();
    }
    if (request == kAshMemGetName) {
      if (argument == 0 ||
          !address_space_.IsWritable(argument, kAshMemNameLength)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      std::array<char, kAshMemNameLength> name{};
      std::memcpy(name.data(), ashmem->name.c_str(),
                  std::min(ashmem->name.size(), name.size() - 1));
      return address_space_.Write(argument, name.data(), name.size())
                 ? GuestSyscallResult::Ok()
                 : GuestSyscallResult::Error(EFAULT);
    }
    if (request == kAshMemSetSize) {
      if (ashmem->size != 0 || argument == 0 ||
          argument > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) -
                         (guest_page_size_ - 1)) {
        return GuestSyscallResult::Error(EINVAL);
      }
      const size_t size = static_cast<size_t>(
          AlignUp(argument, guest_page_size_));
      if (::ftruncate(host_fd, static_cast<off_t>(size)) != 0) {
        return GuestSyscallResult::Error(errno);
      }
      ashmem->size = size;
      return GuestSyscallResult::Ok();
    }
    if (request == kAshMemGetSize) {
      return GuestSyscallResult::Ok(ashmem->size);
    }
    if (request == kAshMemSetProtMask) {
      ashmem->protection = argument;
      return GuestSyscallResult::Ok();
    }
    if (request == kAshMemGetProtMask) {
      return GuestSyscallResult::Ok(ashmem->protection);
    }
    if (request == kAshMemPin || request == kAshMemUnpin) {
      if (argument == 0 || !address_space_.IsReadable(argument, 8)) {
        return GuestSyscallResult::Error(EFAULT);
      }
      return GuestSyscallResult::Ok();
    }
    if (request == kAshMemGetPinStatus) {
      return GuestSyscallResult::Ok();
    }
    if (request == kAshMemPurgeAllCaches) {
      return GuestSyscallResult::Ok();
    }
    if (request == kAshMemGetFileId) {
      return GuestSyscallResult::Ok(guest_fd + 1);
    }
    return GuestSyscallResult::Error(ENOTTY);
  }
  const int result = ::ioctl(host_fd, static_cast<unsigned long>(request),
                             reinterpret_cast<void *>(argument));
  return result < 0 ? GuestSyscallResult::Error(errno)
                    : GuestSyscallResult::Ok(
                          static_cast<uint64_t>(static_cast<int64_t>(result)));
}

GuestSyscallResult GuestSyscallDispatcher::InotifyInit(int flags) {
#if NESTVM_HAS_INOTIFY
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
#if NESTVM_HAS_INOTIFY
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  const ResolvedPath resolved =
      ResolvePath(static_cast<uint64_t>(-100), ReadString(path_address),
                  (mask & IN_DONT_FOLLOW) == 0, false);
  if (resolved.error != 0) {
    return GuestSyscallResult::Error(resolved.error);
  }
  const int watch =
      ::inotify_add_watch(host_fd, resolved.host_path.c_str(), mask);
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
#if NESTVM_HAS_INOTIFY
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
} // namespace nestvm::nativevm
