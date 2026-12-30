#include "nativevm/native_runtime.h"

#include <unistd.h>

#include <array>
#include <cstdlib>
#include <sstream>
#include <string>

#include "nativevm/syscall_internal.h"

namespace nestvm::nativevm {
namespace {

bool ReadHostFile(const std::string &path, std::string *bytes) {
  bytes->clear();
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return false;
  std::array<char, 4096> buffer{};
  ssize_t count = 0;
  while ((count = ::read(fd, buffer.data(), buffer.size())) > 0) {
    bytes->append(buffer.data(), static_cast<size_t>(count));
  }
  const bool ok = count == 0;
  ::close(fd);
  return ok;
}

std::string GuestCommName(const std::string &package_name) {
  // Android 进程 comm 上限 15 字节，包名超长时内核/框架保留尾部。
  constexpr size_t kMaxComm = 15;
  if (package_name.size() <= kMaxComm) return package_name;
  return package_name.substr(package_name.size() - kMaxComm);
}

std::string ReplaceStatusIdentity(const std::string &input,
                                  const std::string &package_name,
                                  uint32_t tgid, uint32_t pid,
                                  uint32_t parent_pid, uint32_t uid,
                                  uint32_t group_id, uint32_t session_id,
                                  const std::string &thread_name = {}) {
  if (pid == 0)
    pid = static_cast<uint32_t>(::getpid());
  if (tgid == 0)
    tgid = pid;
  if (parent_pid == 0)
    parent_pid = static_cast<uint32_t>(::getppid());
  if (uid == 0)
    uid = static_cast<uint32_t>(::getuid());
  const uint32_t gid = uid;
  std::istringstream lines(input);
  std::ostringstream output;
  std::string line;
  while (std::getline(lines, line)) {
    if (line.rfind("Name:", 0) == 0) {
      output << "Name:\t"
             << (thread_name.empty() ? GuestCommName(package_name)
                                     : thread_name)
             << '\n';
    } else if (line.rfind("Tgid:", 0) == 0) {
      output << "Tgid:\t" << tgid << '\n';
    } else if (line.rfind("Pid:", 0) == 0) {
      output << "Pid:\t" << pid << '\n';
    } else if (line.rfind("PPid:", 0) == 0) {
      output << "PPid:\t" << parent_pid << '\n';
      output << "NStgid:\t" << tgid << "\nNSpid:\t" << pid << "\nNSpgid:\t"
             << group_id << "\nNSsid:\t" << session_id << '\n';
    } else if (line.rfind("TracerPid:", 0) == 0) {
      output << "TracerPid:\t0\n";
    } else if (line.rfind("Uid:", 0) == 0) {
      output << "Uid:\t" << uid << '\t' << uid << '\t' << uid << '\t' << uid
             << '\n';
    } else if (line.rfind("Gid:", 0) == 0) {
      output << "Gid:\t" << gid << '\t' << gid << '\t' << gid << '\t' << gid
             << '\n';
    } else if (line.rfind("NStgid:", 0) == 0 || line.rfind("NSpid:", 0) == 0 ||
               line.rfind("NSpgid:", 0) == 0 || line.rfind("NSsid:", 0) == 0) {
      continue;
    } else {
      output << line << '\n';
    }
  }
  return output.str();
}

std::string GuestStatusDocument(const std::string &package_name, uint32_t tgid,
                                uint32_t pid, uint32_t parent_pid, uint32_t uid,
                                uint32_t group_id, uint32_t session_id,
                                const std::string &thread_name = {}) {
  std::string status;
  if (!ReadHostFile("/proc/self/status", &status)) {
    const uint32_t gid = uid;
    std::ostringstream fallback;
    fallback << "Name:\t"
             << (thread_name.empty() ? GuestCommName(package_name)
                                     : thread_name)
             << "\nState:\tS (sleeping)\nTgid:\t" << tgid << "\nPid:\t" << pid
             << "\nPPid:\t" << parent_pid << "\nTracerPid:\t0\nUid:\t" << uid
             << '\t' << uid << '\t' << uid << '\t' << uid << "\nGid:\t" << gid
             << '\t' << gid << '\t' << gid << '\t' << gid << '\n';
    status = fallback.str();
  }
  return ReplaceStatusIdentity(status, package_name, tgid, pid, parent_pid, uid,
                               group_id != 0 ? group_id : pid,
                               session_id != 0 ? session_id : pid, thread_name);
}

} // namespace

bool NativeRuntime::ProjectVirtualFile(const std::string &path,
                                       std::string *bytes) const {
  if (bytes == nullptr || process_package_name_.empty())
    return false;
  bytes->clear();
  const uint32_t current_pid = static_cast<uint32_t>(::getpid());
  const uint32_t current_parent_pid = static_cast<uint32_t>(::getppid());
  const uint32_t virtual_pid =
      process_virtual_pid_ != 0 ? process_virtual_pid_ : current_pid;
  const uint32_t virtual_parent_pid = process_virtual_parent_pid_ != 0
                                          ? process_virtual_parent_pid_
                                          : current_parent_pid;
  const uint32_t virtual_group_id =
      process_virtual_group_id_ != 0 ? process_virtual_group_id_ : virtual_pid;
  const uint32_t virtual_session_id = process_virtual_session_id_ != 0
                                          ? process_virtual_session_id_
                                          : virtual_pid;
  std::string process_suffix;
  bool current_process_path = false;
  if (path.rfind("/proc/self/", 0) == 0) {
    process_suffix = path.substr(std::string("/proc/self").size());
    current_process_path = true;
  } else if (path.rfind("/proc/thread-self/", 0) == 0) {
    process_suffix = path.substr(std::string("/proc/thread-self").size());
    current_process_path = true;
  } else if (path.rfind("/proc/", 0) == 0) {
    const size_t pid_end = path.find('/', 6);
    if (pid_end != std::string::npos) {
      char *end = nullptr;
      const long pid = std::strtol(path.c_str() + 6, &end, 10);
      if (end == path.c_str() + pid_end &&
          (pid == static_cast<long>(current_pid) ||
           pid == static_cast<long>(virtual_pid) ||
           (forked_child_process_ &&
            (pid == static_cast<long>(current_parent_pid) ||
             pid == static_cast<long>(virtual_parent_pid))))) {
        process_suffix = path.substr(pid_end);
        current_process_path = pid == static_cast<long>(current_pid) ||
                               pid == static_cast<long>(virtual_pid);
      }
    }
  }
  if (!process_suffix.empty()) {
    if (process_suffix == "/cmdline") {
      bytes->assign(process_package_name_);
      bytes->push_back('\0');
      return true;
    }
    if (process_suffix == "/comm") {
      *bytes = GuestCommName(process_package_name_) + "\n";
      return true;
    }
    if (process_suffix == "/status") {
      *bytes = GuestStatusDocument(
          process_package_name_, virtual_pid, virtual_pid, virtual_parent_pid,
          process_virtual_uid_, virtual_group_id, virtual_session_id);
      return true;
    }
    if (process_suffix == "/stat") {
      *bytes =
          GuestProcessStat(virtual_pid, virtual_parent_pid, virtual_group_id,
                           virtual_session_id, process_package_name_);
      return true;
    }
    if (process_suffix == "/attr/current") {
      return ReadHostFile("/proc/self/attr/current", bytes);
    }
    if (process_suffix == "/wchan") {
      *bytes = "0\n";
      return true;
    }
    if (process_suffix.rfind("/task/", 0) == 0) {
      const size_t tid_start = std::string("/task/").size();
      const size_t tid_end = process_suffix.find('/', tid_start);
      if (tid_end != std::string::npos) {
        char *tid_last = nullptr;
        const long tid =
            std::strtol(process_suffix.c_str() + tid_start, &tid_last, 10);
        if (tid_last == process_suffix.c_str() + tid_end) {
          GuestThread *thread = current_process_path && threads_
                                    ? threads_->Find(static_cast<uint32_t>(tid))
                                    : nullptr;
          if (current_process_path && thread == nullptr)
            return false;
          const std::string task_suffix = process_suffix.substr(tid_end);
          if (task_suffix == "/status") {
            *bytes = GuestStatusDocument(
                process_package_name_, virtual_pid, static_cast<uint32_t>(tid),
                virtual_parent_pid, process_virtual_uid_, virtual_group_id,
                virtual_session_id, thread != nullptr ? thread->name() : "");
            return true;
          }
          if (task_suffix == "/stat") {
            *bytes = GuestProcessStat(
                static_cast<uint32_t>(tid), virtual_parent_pid,
                virtual_group_id, virtual_session_id,
                thread != nullptr ? thread->name() : process_package_name_);
            return true;
          }
          if (task_suffix == "/comm") {
            *bytes =
                (thread != nullptr ? thread->name() : process_package_name_) +
                "\n";
            return true;
          }
          if (task_suffix == "/attr/current") {
            return ReadHostFile("/proc/self/attr/current", bytes);
          }
        }
      }
    }
  }
  const std::string effective_path =
      process_suffix.empty() ? path : "/proc/self" + process_suffix;
  if (effective_path == "/proc/self/cmdline" || effective_path == "/proc/thread-self/cmdline") {
    bytes->assign(process_package_name_);
    bytes->push_back('\0');
    return true;
  }
  const bool status_effective_path =
      effective_path == "/proc/self/status" || effective_path == "/proc/thread-self/status" ||
      (effective_path.rfind("/proc/self/task/", 0) == 0 && effective_path.size() >= 7 &&
       effective_path.compare(effective_path.size() - 7, 7, "/status") == 0);
  if (status_effective_path) {
    *bytes = GuestStatusDocument(
        process_package_name_, virtual_pid, virtual_pid, virtual_parent_pid,
        process_virtual_uid_, virtual_group_id, virtual_session_id);
    return true;
  }
  const bool comm_effective_path =
      effective_path == "/proc/thread-self/comm" ||
      (effective_path.rfind("/proc/self/task/", 0) == 0 && effective_path.size() >= 5 &&
       effective_path.compare(effective_path.size() - 5, 5, "/comm") == 0);
  if (comm_effective_path) {
    *bytes = GuestCommName(process_package_name_) + "\n";
    return true;
  }
  const bool attr_effective_path =
      effective_path == "/proc/self/attr/current" ||
      effective_path == "/proc/thread-self/attr/current" ||
      (effective_path.rfind("/proc/self/task/", 0) == 0 && effective_path.size() >= 13 &&
       effective_path.compare(effective_path.size() - 13, 13, "/attr/current") == 0);
  if (attr_effective_path) {
    const uint32_t uid = process_virtual_uid_ != 0
                             ? process_virtual_uid_
                             : static_cast<uint32_t>(::getuid());
    *bytes = syscall_internal::GuestSelinuxLabel(uid) + "\n";
    return true;
  }
  if (effective_path == "/proc/self/cgroup") {
    *bytes = "0::/\n";
    return true;
  }
  if (effective_path == "/proc/self/loginuid") {
    *bytes = "4294967295\n";
    return true;
  }
  if (effective_path == "/proc/self/oom_score") {
    *bytes = "0\n";
    return true;
  }
  if (effective_path == "/proc/self/oom_score_adj") {
    *bytes = "0\n";
    return true;
  }
  if (effective_path == "/proc/self/mountinfo") {
    *bytes = syscall_internal::GuestMountInfoDocument(process_package_name_);
    return true;
  }
  const bool maps_effective_path =
      effective_path == "/proc/self/maps" || effective_path == "/proc/thread-self/maps";
  const bool smaps_effective_path =
      effective_path == "/proc/self/smaps" || effective_path == "/proc/thread-self/smaps";
  if (maps_effective_path || smaps_effective_path) {
    *bytes = syscall_internal::GuestMapsDocument(address_space_, smaps_effective_path);
    return true;
  }
  if (effective_path == "/proc/self/smaps_rollup" ||
      effective_path == "/proc/thread-self/smaps_rollup") {
    *bytes = "Rss:               0 kB\n"
             "Pss:               0 kB\n"
             "Pss_Anon:          0 kB\n"
             "Pss_File:          0 kB\n";
    return true;
  }
  if (effective_path == "/proc/cpuinfo") {
    *bytes = syscall_internal::GuestCpuInfoDocument();
    return true;
  }
  if (effective_path == "/proc/meminfo") {
    *bytes = "MemTotal:       2531992 kB\n"
             "MemFree:         215132 kB\n"
             "MemAvailable:    918756 kB\n"
             "Buffers:              0 kB\n"
             "Cached:               0 kB\n"
             "SwapCached:           0 kB\n"
             "Active:               0 kB\n"
             "Inactive:             0 kB\n"
             "SwapTotal:            0 kB\n"
             "SwapFree:             0 kB\n";
    return true;
  }
  if (effective_path == "/proc/self/pagemap" || effective_path == "/proc/thread-self/pagemap") {
    bytes->assign(8, '\0');
    return true;
  }
  return false;
}

} // namespace nestvm::nativevm