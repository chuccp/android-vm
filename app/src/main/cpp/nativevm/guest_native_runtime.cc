#include "nativevm/guest_native_runtime.h"

#include <sys/mman.h>
#if defined(__ANDROID__)
#include <sys/sendfile.h>
#endif
#include <sys/stat.h>
#include <sys/statvfs.h>
#if defined(__ANDROID__)
#include <sys/sysinfo.h>
#endif
#include <sys/wait.h>
#if defined(__ANDROID__)
#include <ctype.h>
#include <zlib.h>
#endif
#include <dirent.h>
#include <fcntl.h>
#include <locale.h>
#include <signal.h>
#include <wchar.h>
#include <unistd.h>

#if defined(__ANDROID__)
#include <android/fdsan.h>
#include <android/log.h>
#include <android/looper.h>
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <limits>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include <utility>

#include "nativevm/guest_format.h"
#include "nativevm/guest_math.h"
#include "nativevm/guest_string.h"
#include "nativevm/syscall_internal.h"

namespace dexvm::nativevm {
namespace {

constexpr uint64_t kGuestAtFdcwd = static_cast<uint64_t>(-100);

#if defined(__LP64__)
struct GuestStatFs {
  uint64_t type;
  uint64_t block_size;
  uint64_t blocks;
  uint64_t blocks_free;
  uint64_t blocks_available;
  uint64_t files;
  uint64_t files_free;
  int32_t fsid[2];
  uint64_t name_length;
  uint64_t fragment_size;
  uint64_t flags;
  uint64_t spare[4];
};

struct GuestStatVfs {
  uint64_t block_size;
  uint64_t fragment_size;
  uint64_t blocks;
  uint64_t blocks_free;
  uint64_t blocks_available;
  uint64_t files;
  uint64_t files_free;
  uint64_t files_available;
  uint64_t fsid;
  uint64_t flags;
  uint64_t name_max;
  uint32_t reserved[6];
};

static_assert(sizeof(GuestStatFs) == 120,
              "Android arm64 struct statfs size changed");
static_assert(sizeof(GuestStatVfs) == 112,
              "Android arm64 struct statvfs size changed");
#endif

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

std::string ReplaceStatusIdentity(const std::string &input,
                                  const std::string &package_name,
                                  uint32_t tgid, uint32_t pid,
                                  uint32_t parent_pid, uint32_t uid,
                                  uint32_t group_id, uint32_t session_id,
                                  const std::string &thread_name = {}) {
  if (pid == 0) pid = static_cast<uint32_t>(::getpid());
  if (tgid == 0) tgid = pid;
  if (parent_pid == 0)
    parent_pid = static_cast<uint32_t>(::getppid());
  if (uid == 0) uid = static_cast<uint32_t>(::getuid());
  const uint32_t gid = uid;
  std::istringstream lines(input);
  std::ostringstream output;
  std::string line;
  while (std::getline(lines, line)) {
    if (line.rfind("Name:", 0) == 0) {
      output << "Name:\t"
             << (thread_name.empty() ? package_name : thread_name) << '\n';
    } else if (line.rfind("Tgid:", 0) == 0) {
      output << "Tgid:\t" << tgid << '\n';
    } else if (line.rfind("Pid:", 0) == 0) {
      output << "Pid:\t" << pid << '\n';
    } else if (line.rfind("PPid:", 0) == 0) {
      output << "PPid:\t" << parent_pid << '\n';
      output << "NStgid:\t" << tgid << "\nNSpid:\t" << pid
             << "\nNSpgid:\t" << group_id << "\nNSsid:\t" << session_id
             << '\n';
    } else if (line.rfind("TracerPid:", 0) == 0) {
      output << "TracerPid:\t0\n";
    } else if (line.rfind("Uid:", 0) == 0) {
      output << "Uid:\t" << uid << '\t' << uid << '\t' << uid << '\t' << uid
             << '\n';
    } else if (line.rfind("Gid:", 0) == 0) {
      output << "Gid:\t" << gid << '\t' << gid << '\t' << gid << '\t' << gid
             << '\n';
    } else if (line.rfind("NStgid:", 0) == 0 ||
               line.rfind("NSpid:", 0) == 0 ||
               line.rfind("NSpgid:", 0) == 0 ||
               line.rfind("NSsid:", 0) == 0) {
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
    fallback << "Name:\t" << (thread_name.empty() ? package_name : thread_name)
             << "\nState:\tS (sleeping)\nTgid:\t" << tgid
             << "\nPid:\t" << pid << "\nPPid:\t" << parent_pid
             << "\nTracerPid:\t0\nUid:\t" << uid << '\t' << uid << '\t' << uid
             << '\t' << uid << "\nGid:\t" << gid << '\t' << gid << '\t' << gid
             << '\t' << gid << '\n';
    status = fallback.str();
  }
  return ReplaceStatusIdentity(status, package_name, tgid, pid, parent_pid,
                               uid, group_id != 0 ? group_id : pid,
                               session_id != 0 ? session_id : pid,
                               thread_name);
}

bool IsPlatformLibraryDependency(const std::string &name) {
  static const std::set<std::string> kPlatformLibraries = {
      "libandroid.so",   "libc.so",       "libdl.so",
      "libEGL.so",       "libGLESv2.so",  "libGLESv3.so",
      "libjnigraphics.so", "liblog.so",   "libm.so",
      "libnativehelper.so", "libstdc++.so", "libz.so", "ld-android.so",
  };
  return kPlatformLibraries.find(name) != kPlatformLibraries.end();
}

bool GuestPathMatches(const std::string &candidate, const std::string &name) {
  if (candidate == name) return true;
  if (candidate.size() <= name.size() ||
      candidate.compare(candidate.size() - name.size(), name.size(), name) !=
          0) {
    return false;
  }
  return candidate[candidate.size() - name.size() - 1] == '/';
}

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

} // namespace

struct GuestNativeRuntime::GuestDirectoryState {
  DIR *stream = nullptr;
  uint64_t entry_buffer = 0;
  std::vector<std::string> virtual_names;
  size_t virtual_index = 0;

  ~GuestDirectoryState() {
    if (stream != nullptr)
      ::closedir(stream);
  }
};

struct GuestNativeRuntime::GuestFileState {
  int fd = -1;
  FILE *stream = nullptr;
  bool close_with_pclose = false;
  bool owned = true;
  bool virtual_file = false;
  bool error = false;
  size_t offset = 0;
  std::string bytes;
};

struct GuestNativeRuntime::ExternalCallContext {
  GuestNativeRuntime &owner;
  A64Cpu &cpu;
  std::string *error;
  const std::string &name;
  GuestThread *current_thread;
  GuestAddressSpace &address_space_;
  std::unique_ptr<GuestThreadManager> &threads_;
  std::unique_ptr<GuestSignalDispatcher> &signals_;
  std::unique_ptr<GuestSyscallDispatcher> &syscalls_;
  std::mutex &environment_mutex_;
  std::map<std::string, std::string> &environment_;
  std::map<std::string, uint64_t> &environment_strings_;
  std::map<uint64_t, std::vector<std::pair<uint64_t, uint64_t>>> &cxa_finalizers_;
  uint64_t &guest_jni_env_;
  std::mutex &allocation_mutex_;
  std::map<uint64_t, size_t> &allocations_;
  std::mutex &file_mutex_;
  std::map<uint64_t, std::unique_ptr<GuestFileState>> &guest_files_;
  std::map<uint64_t, std::unique_ptr<GuestDirectoryState>> &guest_directories_;
  std::map<uint64_t, uint64_t> &path_strings_;
  uint64_t &next_file_handle_;
  std::mutex &pthread_key_mutex_;
  std::map<uint32_t, uint64_t> &pthread_key_destructors_;
  uint32_t &next_pthread_key_;
  std::vector<std::unique_ptr<ElfImage>> &modules_;
  std::map<std::string, uint64_t> &dl_handles_;
  std::map<uint64_t, uint64_t> &dl_handle_modules_;
  std::map<uint64_t, size_t> &dl_handle_refs_;
  std::set<uint64_t> &dl_owned_modules_;
  std::map<uint64_t, uint64_t> &dl_phdr_infos_;
  std::map<uint64_t, GuestTlsdescRelocation> &tlsdesc_entries_;
  uint64_t &next_dl_handle_;
  uint64_t &dl_error_;
  std::string &process_package_name_;
  std::string &process_data_root_;
  uint32_t &process_virtual_pid_;
  uint32_t &process_virtual_parent_pid_;
  uint32_t &process_virtual_uid_;
  uint32_t &process_virtual_group_id_;
  uint32_t &process_virtual_session_id_;
  GuestNativeRuntime::GuestChildPidAllocator &child_pid_allocator_;
  void *&child_pid_allocator_ctx_;
  uint32_t &next_fork_pid_;
  std::mutex &process_children_mutex_;
  std::map<uint32_t, pid_t> &guest_to_host_child_pid_;
  std::map<pid_t, uint32_t> &host_to_guest_child_pid_;
  std::map<uint32_t, uint32_t> &guest_child_process_group_;
  std::map<uint32_t, uint32_t> &guest_child_session_id_;
  bool &forked_child_process_;
#if defined(__ANDROID__)
  uint64_t &crc_table_guest_;
#endif
  std::function<bool(uint64_t)> set_result;
  std::function<bool(int)> set_cancelable_result;
  std::function<bool(int)> set_negative_result;
  std::function<bool(int)> set_syscall_error;
  std::function<bool()> raise_guest_abort;
  std::function<bool(uint64_t, const GuestSyscallDispatcher::Arguments &, bool)>
      dispatch_syscall;
  std::function<std::string(uint64_t)> read_string;
  std::function<GuestFileState *(uint64_t)> guest_file;
  std::function<GuestDirectoryState *(uint64_t)> guest_directory;
  std::function<bool(uint64_t, unsigned, std::string *)> format_from_registers;
  std::function<bool(uint64_t, uint64_t, std::string *)> format_from_va_list;
  std::function<bool(uint64_t, uint64_t, bool, const std::string &, uint64_t *)>
      store_formatted;
  std::function<std::chrono::system_clock::time_point(uint64_t)> read_deadline;
  std::function<std::chrono::system_clock::time_point(uint64_t, int)>
      read_deadline_for_clock;
  std::function<bool(uint64_t, GuestThreadAttributes *)> read_thread_attributes;

  uint64_t AllocateGuestString(const std::string &value, std::string *err) {
    return owner.AllocateGuestString(value, err);
  }
  bool RebuildGuestEnvironment(std::string *err) {
    return owner.RebuildGuestEnvironment(err);
  }
  uint64_t AllocateGuest(size_t size, size_t alignment, std::string *err) {
    return owner.AllocateGuest(size, alignment, err);
  }
  void ReleaseGuestAllocation(uint64_t address) {
    owner.ReleaseGuestAllocation(address);
  }
  bool ProjectVirtualFile(const std::string &path, std::string *bytes) const {
    return owner.ProjectVirtualFile(path, bytes);
  }
  int ResolveHostPath(uint64_t dirfd, const std::string &path,
                      bool follow_final, bool write_access,
                      std::string *host_path,
                      std::string *resolved_guest_path = nullptr) const {
    return syscalls_->ResolveHostPath(dirfd, path, follow_final, write_access,
                                      host_path, resolved_guest_path);
  }
  uint64_t GuestCStringLength(uint64_t address) const {
    return owner.GuestCStringLength(address);
  }
  bool RunThreadKeyDestructors(GuestThread &thread) {
    return owner.RunThreadKeyDestructors(thread, cpu, error);
  }
  uint64_t ResolveDlopen(uint64_t path, int flags) {
    return owner.ResolveDlopen(path, flags);
  }
  uint64_t ResolveDlsym(uint64_t handle, uint64_t name_address) {
    return owner.ResolveDlsym(handle, name_address);
  }
  int ResolveDlclose(uint64_t handle, A64Cpu &c, std::string *err) {
    return owner.ResolveDlclose(handle, c, err);
  }
  int64_t ResolveDlIterate(uint64_t callback, uint64_t data, A64Cpu &c,
                           std::string *err) {
    return owner.ResolveDlIterate(callback, data, c, err);
  }
  bool UnloadGuestLibrary(uint64_t module_base) {
    return owner.UnloadGuestLibrary(module_base, error);
  }
  bool ResolveGuestRam(uint64_t address, uint64_t *begin, uint64_t *end) const {
    return owner.ResolveGuestRam(address, begin, end);
  }

  bool DispatchSystemAndLogging(bool *handled) {
    *handled = false;
    auto finish = [&](bool value) { *handled = true; return value; };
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
    const uint32_t parent_pid =
        process_virtual_parent_pid_ != 0
            ? process_virtual_parent_pid_
            : static_cast<uint32_t>(::getppid());
    return finish(set_result(static_cast<uint64_t>(parent_pid)));
  }
  if (name == "getresuid") {
    const uint32_t id =
        process_virtual_uid_ != 0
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
    const uint32_t id =
        process_virtual_uid_ != 0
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
    const uint32_t count = static_cast<uint32_t>(cpu.ReadX(0));
    if (count != 0 &&
        !address_space_.IsWritable(cpu.ReadX(1), count * sizeof(uint32_t))) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(0));
  }
  if (name == "getsid") {
    const int32_t requested = static_cast<int32_t>(cpu.ReadX(0));
    const uint32_t self_pid =
        process_virtual_pid_ != 0 ? process_virtual_pid_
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
    const uint32_t self_pid =
        process_virtual_pid_ != 0 ? process_virtual_pid_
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
    const uint32_t self_pid =
        process_virtual_pid_ != 0 ? process_virtual_pid_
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
    return finish(dispatch_syscall(syscall_numbers::kSchedGetAffinity,
                                  arguments, true));
  }
  if (name == "sched_setaffinity") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kSchedSetAffinity,
                                  arguments, true));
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
    return finish(set_result(result.error == 0
                                 ? 0
                                 : static_cast<uint64_t>(result.error)));
  }
  if (name == "clock_getres") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kClockGetres, arguments,
                                  true));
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
    return finish(dispatch_syscall(syscall_numbers::kReadlinkAt, arguments,
                                  true));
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
  bool DispatchMemoryAndStdio(bool *handled) {
    *handled = false;
    auto finish = [&](bool value) { *handled = true; return value; };
  if (name == "strlen")
    return finish(set_result(GuestCStringLength(cpu.ReadX(0))));
  if (name == "memset" || name == "__memset_chk") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t count = cpu.ReadX(2);
    if (!address_space_.IsWritable(destination, count)) {
      if (error != nullptr)
        *error = "nativevm: memset memory fault";
      return finish(false);
    }
    std::memset(reinterpret_cast<void *>(destination),
                static_cast<int>(cpu.ReadX(1)), count);
    return finish(set_result(destination));
  }
  if (name == "memcpy" || name == "__memcpy_chk") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (count == 0) {
      return finish(set_result(destination));
    }
    if (!address_space_.IsReadable(source, count) ||
        !address_space_.IsWritable(destination, count)) {
      if (error != nullptr)
        *error = "nativevm: memcpy memory fault";
      return finish(false);
    }
    std::memmove(reinterpret_cast<void *>(destination),
                 reinterpret_cast<const void *>(source), count);
    return finish(set_result(destination));
  }
  if (name == "wmemcpy" || name == "wmemmove" || name == "wmemset") {
    const uint64_t destination = cpu.ReadX(0);
    const size_t count = static_cast<size_t>(cpu.ReadX(2));
    if (count > std::numeric_limits<size_t>::max() / sizeof(wchar_t)) {
      return finish(set_syscall_error(ENOMEM));
    }
    const size_t bytes = count * sizeof(wchar_t);
    if (!address_space_.IsWritable(destination, bytes)) {
      return finish(set_syscall_error(EFAULT));
    }
    if (name == "wmemset") {
      std::fill_n(reinterpret_cast<wchar_t *>(destination), count,
                  static_cast<wchar_t>(cpu.ReadX(1)));
    } else {
      const uint64_t source = cpu.ReadX(1);
      if (!address_space_.IsReadable(source, bytes)) {
        return finish(set_syscall_error(EFAULT));
      }
      if (name == "wmemcpy") {
        std::memcpy(reinterpret_cast<void *>(destination),
                    reinterpret_cast<const void *>(source), bytes);
      } else {
        std::memmove(reinterpret_cast<void *>(destination),
                     reinterpret_cast<const void *>(source), bytes);
      }
    }
    return finish(set_result(destination));
  }
  if (name == "memmove") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (count == 0) {
      return finish(set_result(destination));
    }
    if (!address_space_.IsReadable(source, count) ||
        !address_space_.IsWritable(destination, count)) {
      if (error != nullptr) {
        const uint64_t return_address = cpu.ReadX(30);
        uint64_t return_offset = return_address;
        for (const auto &module : modules_) {
          if (return_address >= module->base() &&
              return_address < module->base() + module->mapped_size()) {
            return_offset = return_address - module->base();
            break;
          }
        }
        char detail[192];
        std::snprintf(
            detail, sizeof(detail),
            "nativevm: memmove memory fault dst=0x%llx src=0x%llx size=%llu "
            "lr=0x%llx off=0x%llx sp=0x%llx x19=0x%llx",
            static_cast<unsigned long long>(destination),
            static_cast<unsigned long long>(source),
            static_cast<unsigned long long>(count),
            static_cast<unsigned long long>(return_address),
            static_cast<unsigned long long>(return_offset),
            static_cast<unsigned long long>(cpu.context().sp),
            static_cast<unsigned long long>(cpu.ReadX(19)));
        *error = detail;
      }
      return finish(false);
    }
    std::memmove(reinterpret_cast<void *>(destination),
                 reinterpret_cast<const void *>(source), count);
    return finish(set_result(destination));
  }
  if (name == "memcmp" || name == "strcmp" || name == "strncmp") {
    const uint64_t left = cpu.ReadX(0);
    const uint64_t right = cpu.ReadX(1);
    int result = 0;
    if (name == "memcmp") {
      const uint64_t count = cpu.ReadX(2);
      if (!address_space_.IsReadable(left, count) ||
          !address_space_.IsReadable(right, count)) {
        if (error != nullptr)
          *error = "nativevm: memcmp memory fault";
        return finish(false);
      }
      result = std::memcmp(reinterpret_cast<const void *>(left),
                           reinterpret_cast<const void *>(right), count);
    } else {
      const uint64_t limit = name == "strncmp" ? cpu.ReadX(2) : (1u << 20);
      uint64_t index = 0;
      for (; index < limit; ++index) {
        uint8_t a = 0;
        uint8_t b = 0;
        if (!address_space_.ReadU8(left + index, &a) ||
            !address_space_.ReadU8(right + index, &b)) {
          if (error != nullptr)
            *error = "nativevm: strcmp memory fault";
          return finish(false);
        }
        if (a != b) {
          result = static_cast<int>(a) - static_cast<int>(b);
          break;
        }
        if (a == 0)
          break;
      }
    }
    return finish(set_result(static_cast<uint64_t>(static_cast<int64_t>(result))));
  }
  if (name == "memchr") {
    const uint64_t address = cpu.ReadX(0);
    const uint8_t needle = static_cast<uint8_t>(cpu.ReadX(1));
    const uint64_t count = cpu.ReadX(2);
    for (uint64_t i = 0; i < count; ++i) {
      uint8_t value = 0;
      if (!address_space_.ReadU8(address + i, &value))
        break;
      if (value == needle)
        return finish(set_result(address + i));
    }
    return finish(set_result(0));
  }
  if (name == "malloc") {
    const uint64_t size = cpu.ReadX(0);
    const uint64_t address = AllocateGuest(size, 16, error);
    return finish(set_result(address));
  }
  if (name == "calloc") {
    const uint64_t count = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(1);
    if (count != 0 && size > std::numeric_limits<uint64_t>::max() / count) {
      if (error != nullptr)
        *error = "nativevm: calloc overflow";
      return finish(false);
    }
    return finish(set_result(
        AllocateGuest(static_cast<size_t>(count * size), 16, error)));
  }
  if (name == "realloc") {
    const uint64_t old_address = cpu.ReadX(0);
    const uint64_t new_size = cpu.ReadX(1);
    size_t old_size = 0;
    {
      std::lock_guard<std::mutex> lock(allocation_mutex_);
      auto old = allocations_.find(old_address);
      if (old != allocations_.end())
        old_size = old->second;
    }
    uint64_t new_address = AllocateGuest(new_size, 16, error);
    if (new_address == 0)
      return finish(set_result(0));
    if (old_size != 0) {
      const uint64_t copy_size = std::min<uint64_t>(old_size, new_size);
      if (copy_size != 0 &&
          !address_space_.Read(old_address,
                               reinterpret_cast<void *>(new_address),
                               static_cast<size_t>(copy_size))) {
        ReleaseGuestAllocation(new_address);
        if (error != nullptr)
          *error = "nativevm: realloc copy fault";
        return finish(false);
      }
      std::string ignored;
      address_space_.Unmap(old_address, old_size, &ignored);
      std::lock_guard<std::mutex> lock(allocation_mutex_);
      allocations_.erase(old_address);
    }
    return finish(set_result(new_address));
  }
  if (name == "free") {
    ReleaseGuestAllocation(cpu.ReadX(0));
    return finish(set_result(0));
  }
  if (name == "posix_memalign") {
    const uint64_t out = cpu.ReadX(0);
    const uint64_t address =
        AllocateGuest(cpu.ReadX(2), static_cast<size_t>(cpu.ReadX(1)), error);
    if (address == 0) {
      return finish(set_result(static_cast<uint64_t>(ENOMEM)));
    }
    if (out == 0 || !address_space_.WriteU64(out, address)) {
      ReleaseGuestAllocation(address);
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(0));
  }
  if (name == "memalign") {
    return finish(set_result(AllocateGuest(cpu.ReadX(1),
                                           static_cast<size_t>(cpu.ReadX(0)),
                                           error)));
  }
  if (name == "fopen") {
    const std::string path = read_string(cpu.ReadX(0));
    const std::string mode = read_string(cpu.ReadX(1));
    int flags = O_RDONLY;
    const bool plus = mode.find('+') != std::string::npos;
    if (mode.rfind("r", 0) == 0) {
      flags = plus ? O_RDWR : O_RDONLY;
    } else if (mode.rfind("w", 0) == 0) {
      flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
    } else if (mode.rfind("a", 0) == 0) {
      flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;
    } else {
      errno = EINVAL;
      set_syscall_error(EINVAL);
      return finish(set_result(0));
    }
    uint64_t virtual_handle = 0;
    if (!plus && mode.rfind("r", 0) == 0 &&
        owner.OpenVirtualFile(path, flags, &virtual_handle)) {
      return finish(set_result(virtual_handle));
    }
    std::string host_path;
    const bool write_access =
        (flags & O_ACCMODE) != O_RDONLY ||
        (flags & (O_CREAT | O_TRUNC | O_APPEND)) != 0;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, path, true, write_access, &host_path);
    if (path_error != 0) {
      errno = path_error;
      set_syscall_error(path_error);
      return finish(set_result(0));
    }
    bool creating_new_file = false;
    if ((flags & O_CREAT) != 0) {
      struct stat existing {};
      if (::stat(host_path.c_str(), &existing) != 0 && errno == ENOENT) {
        creating_new_file = true;
      }
    }
    errno = 0;
    const int fd = ::open(host_path.c_str(), flags | O_CLOEXEC, 0666);
    if (fd >= 0) {
      if (creating_new_file) {
        const mode_t guest_mode = static_cast<mode_t>(
            syscalls_->GuestCreationMode(0666));
        if (::fchmod(fd, guest_mode) != 0) {
          const int status = errno;
          ::close(fd);
          set_syscall_error(status);
          return finish(set_result(0));
        }
      }
      auto file = std::make_unique<GuestFileState>();
      file->fd = fd;
      std::lock_guard<std::mutex> lock(file_mutex_);
      const uint64_t handle = next_file_handle_++;
      guest_files_[handle] = std::move(file);
      return finish(set_result(handle));
    } else {
      const int saved_errno = errno == 0 ? EIO : errno;
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_ERROR, "DexVmNative",
                          "fopen failed path=%s mode=%s errno=%d", path.c_str(),
                          mode.c_str(), saved_errno);
#endif
      set_syscall_error(saved_errno);
      return finish(set_result(0));
    }
  }
  if (name == "fdopen") {
    const int fd = static_cast<int>(cpu.ReadX(0));
    const std::string mode = read_string(cpu.ReadX(1));
    errno = 0;
    FILE *stream = ::fdopen(fd, mode.c_str());
    if (stream == nullptr) {
      const int saved_errno = errno == 0 ? EIO : errno;
      set_syscall_error(saved_errno);
      return finish(true);
    }
    std::lock_guard<std::mutex> lock(file_mutex_);
    uint64_t handle = 0;
    for (auto &entry : guest_files_) {
      if (entry.second->fd == fd && entry.second->stream == nullptr) {
        handle = entry.first;
        entry.second->stream = stream;
        break;
      }
    }
    if (handle == 0) {
      auto file = std::make_unique<GuestFileState>();
      file->fd = fd;
      file->stream = stream;
      handle = next_file_handle_++;
      guest_files_[handle] = std::move(file);
    }
    return finish(set_result(handle));
  }
  if (name == "fgets") {
    const uint64_t buffer = cpu.ReadX(0);
    const int count = static_cast<int>(cpu.ReadX(1));
    GuestFileState *file = guest_file(cpu.ReadX(2));
    if (file == nullptr)
      return finish(set_result(0));
    if (!address_space_.IsWritable(buffer, count)) {
      if (error != nullptr)
        *error = "nativevm: fgets memory fault";
      return finish(false);
    }
    if (count <= 0)
      return finish(set_result(0));
    size_t written = 0;
    while (written + 1 < static_cast<size_t>(count)) {
      char byte = 0;
      if (file->virtual_file) {
        if (file->offset >= file->bytes.size())
          break;
        byte = file->bytes[file->offset++];
      } else if (file->stream != nullptr) {
        const int value = std::fgetc(file->stream);
        if (value == EOF) {
          if (std::ferror(file->stream) != 0)
            file->error = true;
          break;
        }
        byte = static_cast<char>(value);
      } else {
        const ssize_t read = ::read(file->fd, &byte, 1);
        if (read < 0) {
          file->error = true;
          errno = errno;
          break;
        }
        if (read == 0)
          break;
      }
      if (!address_space_.WriteU8(buffer + written,
                                  static_cast<uint8_t>(byte))) {
        if (error != nullptr)
          *error = "nativevm: fgets output fault";
        return finish(false);
      }
      ++written;
      if (byte == '\n')
        break;
    }
    if (written == 0) {
      return finish(set_result(0));
    }
    if (!address_space_.WriteU8(buffer + written, 0)) {
      if (error != nullptr)
        *error = "nativevm: fgets terminator fault";
      return finish(false);
    }
    return finish(set_result(buffer));
  }
  if (name == "fclose") {
    const uint64_t handle = cpu.ReadX(0);
    GuestFileState *file = guest_file(handle);
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    int status = 0;
    if (!file->virtual_file && file->owned) {
      status =
          file->close_with_pclose ? ::pclose(file->stream) : ::close(file->fd);
    }
    std::lock_guard<std::mutex> lock(file_mutex_);
    guest_files_.erase(handle);
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "ferror") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    return finish(set_result(file->error || (file->stream != nullptr &&
                                      std::ferror(file->stream) != 0)
                          ? 1
                          : 0));
  }
  if (name == "fseek" || name == "rewind") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    const int64_t offset =
        name == "rewind" ? 0 : static_cast<int64_t>(cpu.ReadX(1));
    const int origin =
        name == "rewind" ? SEEK_SET : static_cast<int>(cpu.ReadX(2));
    int status = -1;
    if (file->virtual_file) {
      int64_t position = 0;
      if (origin == SEEK_SET) {
        position = offset;
      } else if (origin == SEEK_CUR) {
        position = static_cast<int64_t>(file->offset) + offset;
      } else if (origin == SEEK_END) {
        position = static_cast<int64_t>(file->bytes.size()) + offset;
      }
      if (position >= 0 &&
          static_cast<uint64_t>(position) <= file->bytes.size()) {
        file->offset = static_cast<size_t>(position);
        status = 0;
      }
    } else if (file->stream != nullptr) {
      status = name == "rewind" ? (::rewind(file->stream), 0)
                                : std::fseek(file->stream,
                                             static_cast<long>(offset), origin);
    } else if (file->fd >= 0) {
      status =
          ::lseek(file->fd, static_cast<off_t>(offset), origin) < 0 ? -1 : 0;
    }
    if (status == 0)
      file->error = false;
    return finish(set_result(
        name == "rewind" ? 0
                         : static_cast<uint64_t>(static_cast<int64_t>(status))));
  }
  if (name == "ftell") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file)
      return finish(set_result(file->offset));
    if (file->stream != nullptr) {
      return finish(set_result(static_cast<uint64_t>(
          static_cast<int64_t>(std::ftell(file->stream)))));
    }
    const off_t position =
        file->fd >= 0 ? ::lseek(file->fd, 0, SEEK_CUR) : static_cast<off_t>(-1);
    return finish(set_result(static_cast<uint64_t>(position)));
  }
  if (name == "fscanf") {
    return finish(set_result(static_cast<uint64_t>(-1LL)));
  }
  if (name == "strtol") {
    const std::string text = read_string(cpu.ReadX(0));
    return finish(set_result(static_cast<uint64_t>(
        std::strtol(text.c_str(), nullptr, static_cast<int>(cpu.ReadX(2))))));
  }
  if (name == "strdup") {
    const std::string text = read_string(cpu.ReadX(0));
    return finish(set_result(AllocateGuestString(text, error)));
  }
  if (name == "strerror") {
    return finish(set_result(AllocateGuestString(
        std::strerror(static_cast<int>(cpu.ReadX(0))), error)));
  }
  if (name == "strcasestr") {
    const std::string haystack = read_string(cpu.ReadX(0));
    const std::string needle = read_string(cpu.ReadX(1));
    auto lower = [&](unsigned char value) {
      return finish(static_cast<char>(
          value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value));
    };
    std::string folded_haystack = haystack;
    std::string folded_needle = needle;
    for (char &value : folded_haystack) {
      value = lower(static_cast<unsigned char>(value));
    }
    for (char &value : folded_needle) {
      value = lower(static_cast<unsigned char>(value));
    }
    const size_t found = folded_haystack.find(folded_needle);
    return finish(set_result(found == std::string::npos
                          ? 0
                          : cpu.ReadX(0) + static_cast<uint64_t>(found)));
  }
  if (name == "strtok") {
    static thread_local uint64_t next_address = 0;
    if (cpu.ReadX(0) != 0)
      next_address = cpu.ReadX(0);
    if (next_address == 0)
      return finish(set_result(0));
    const std::string delimiters = read_string(cpu.ReadX(1));
    uint64_t start = next_address;
    uint8_t byte = 0;
    while (address_space_.ReadU8(start, &byte) && byte != 0 &&
           delimiters.find(static_cast<char>(byte)) != std::string::npos) {
      ++start;
    }
    if (byte == 0) {
      next_address = 0;
      return finish(set_result(0));
    }
    uint64_t end = start;
    while (address_space_.ReadU8(end, &byte) && byte != 0 &&
           delimiters.find(static_cast<char>(byte)) == std::string::npos) {
      ++end;
    }
    if (byte == 0) {
      next_address = 0;
    } else {
      address_space_.WriteU8(end, 0);
      next_address = end + 1;
    }
    return finish(set_result(start));
  }
  if (name == "crc32" || name == "get_crc_table" || name == "inflate" ||
      name == "inflateEnd" || name == "inflateInit2_") {
#if defined(__ANDROID__)
    if (name == "crc32") {
      return finish(set_result(::crc32(static_cast<uLong>(cpu.ReadX(2)),
                                reinterpret_cast<const Bytef *>(cpu.ReadX(0)),
                                static_cast<uInt>(cpu.ReadX(1)))));
    }
    if (name == "get_crc_table") {
      if (crc_table_guest_ == 0) {
        const z_crc_t *table = ::get_crc_table();
        crc_table_guest_ = AllocateGuest(256 * sizeof(z_crc_t), 8, error);
        if (crc_table_guest_ == 0 ||
            !address_space_.Write(crc_table_guest_, table,
                                  256 * sizeof(z_crc_t))) {
          return finish(false);
        }
      }
      return finish(set_result(crc_table_guest_));
    }
    if (name == "inflateInit2_") {
      return finish(set_result(static_cast<uint64_t>(
          ::inflateInit2_(reinterpret_cast<z_streamp>(cpu.ReadX(0)),
                          static_cast<int>(cpu.ReadX(1)), ZLIB_VERSION,
                          static_cast<int>(sizeof(z_stream))))));
    }
    if (name == "inflateEnd") {
      return finish(set_result(static_cast<uint64_t>(
          ::inflateEnd(reinterpret_cast<z_streamp>(cpu.ReadX(0))))));
    }
    return finish(set_result(static_cast<uint64_t>(
        ::inflate(reinterpret_cast<z_streamp>(cpu.ReadX(0)),
                  static_cast<int>(cpu.ReadX(1))))));
#else
    return finish(set_syscall_error(ENOSYS));
#endif
  }
  if (name == "fwrite") {
    GuestFileState *file = guest_file(cpu.ReadX(3));
    if (file == nullptr)
      return finish(set_result(0));
    if (file->virtual_file || cpu.ReadX(1) == 0) {
      file->error = true;
      return finish(set_result(0));
    }
    const size_t bytes = cpu.ReadX(1) * cpu.ReadX(2);
    if (file->stream != nullptr) {
      const size_t written =
          std::fwrite(reinterpret_cast<const void *>(cpu.ReadX(0)),
                      cpu.ReadX(1), cpu.ReadX(2), file->stream);
      return finish(set_result(written));
    }
    const ssize_t written =
        file->fd < 0
            ? -1
            : ::write(file->fd, reinterpret_cast<const void *>(cpu.ReadX(0)),
                      bytes);
    return finish(set_result(
        written < 0 ? 0 : static_cast<uint64_t>(written) / cpu.ReadX(1)));
  }
  if (name == "fread" || name == "__fread_chk") {
    const uint64_t buffer = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    GuestFileState *file = guest_file(cpu.ReadX(3));
    const uint64_t buffer_capacity =
        name == "__fread_chk" ? cpu.ReadX(4) : UINT64_MAX;
    if (file == nullptr || (size != 0 && count > (1u << 20) / size) ||
        size * count > buffer_capacity ||
        !address_space_.IsWritable(
            buffer, std::min<uint64_t>(size * count, buffer_capacity))) {
      return finish(set_result(0));
    }
    if (size == 0 || count == 0)
      return finish(set_result(0));
    const size_t requested = std::min<uint64_t>(size * count, buffer_capacity);
    size_t read = 0;
    if (file->virtual_file) {
      const size_t available =
          file->bytes.size() - std::min(file->offset, file->bytes.size());
      read = std::min(requested, available);
      if (read != 0 && !address_space_.Write(
                           buffer, file->bytes.data() + file->offset, read)) {
        return finish(set_result(0));
      }
      file->offset += read;
    } else if (file->stream != nullptr) {
      const size_t elements = std::fread(reinterpret_cast<void *>(buffer), size,
                                         count, file->stream);
      read = elements * size;
      file->error = std::ferror(file->stream) != 0;
    } else {
      errno = 0;
      const ssize_t result =
          ::read(file->fd, reinterpret_cast<void *>(buffer), requested);
      if (result < 0) {
        file->error = true;
      } else {
        read = static_cast<size_t>(result);
      }
    }
#if defined(__ANDROID__)
    if (read == 0 && count != 0 && file->error) {
      __android_log_print(ANDROID_LOG_ERROR, "DexVmNative",
                          "fread returned zero size=%llu count=%llu errno=%d",
                          static_cast<unsigned long long>(size),
                          static_cast<unsigned long long>(count), errno);
    }
#endif
    return finish(set_result(read / size));
  }
  if (name == "fputc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file) {
      file->error = true;
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const unsigned char byte = static_cast<unsigned char>(cpu.ReadX(0));
    const int result = file->stream != nullptr ? std::fputc(byte, file->stream)
                                               : ::write(file->fd, &byte, 1);
    return finish(set_result(result < 0 ? static_cast<uint64_t>(-1LL)
                                 : static_cast<uint64_t>(byte)));
  }
  if (name == "fputs") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    const std::string value = read_string(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file) {
      file->error = true;
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const ssize_t written =
        file->stream != nullptr
            ? static_cast<ssize_t>(std::fputs(value.c_str(), file->stream)) < 0
                  ? -1
                  : static_cast<ssize_t>(value.size())
            : ::write(file->fd, value.data(), value.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                  : static_cast<uint64_t>(written)));
  }
  if (name == "puts") {
    std::string output = read_string(cpu.ReadX(0));
    output.push_back('\n');
    const ssize_t written = ::write(STDOUT_FILENO, output.data(), output.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                  : 0));
  }
  if (name == "fflush") {
    const uint64_t address = cpu.ReadX(0);
    if (address != 0 && guest_file(address) == nullptr) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    GuestFileState *file = address == 0 ? nullptr : guest_file(address);
    return finish(set_result(file != nullptr && file->stream != nullptr
                          ? static_cast<uint64_t>(std::fflush(file->stream))
                          : 0));
  }
  if (name == "popen") {
    const std::string command = read_string(cpu.ReadX(0));
    const std::string mode = read_string(cpu.ReadX(1));
    FILE *stream = ::popen(command.c_str(), mode.c_str());
    if (stream == nullptr) {
      set_syscall_error(errno == 0 ? EIO : errno);
      return finish(true);
    }
    auto file = std::make_unique<GuestFileState>();
    file->fd = ::fileno(stream);
    file->stream = stream;
    file->close_with_pclose = true;
    std::lock_guard<std::mutex> lock(file_mutex_);
    const uint64_t handle = next_file_handle_++;
    guest_files_[handle] = std::move(file);
    return finish(set_result(handle));
  }
  if (name == "pclose") {
    const uint64_t handle = cpu.ReadX(0);
    GuestFileState *file = guest_file(handle);
    if (file == nullptr || file->stream == nullptr) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const int status = ::pclose(file->stream);
    std::lock_guard<std::mutex> lock(file_mutex_);
    guest_files_.erase(handle);
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "snprintf" || name == "__snprintf_chk") {
    const uint64_t format_address =
        name == "snprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    const unsigned first_gp = name == "snprintf" ? 3 : 5;
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_registers(format_address, first_gp, &formatted) ||
        !store_formatted(cpu.ReadX(0), cpu.ReadX(1), true, formatted,
                         &result)) {
      return finish(false);
    }
    return finish(set_result(result));
  }
  if (name == "fileno") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr) return finish(set_result(static_cast<uint64_t>(-1LL)));
    int descriptor = file->fd;
    if (file->stream != nullptr) descriptor = ::fileno(file->stream);
    return finish(set_result(static_cast<uint64_t>(descriptor)));
  }
  if (name == "vsnprintf" || name == "__vsnprintf_chk") {
    const uint64_t format_address =
        name == "vsnprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    const uint64_t va_list_address =
        name == "vsnprintf" ? cpu.ReadX(3) : cpu.ReadX(5);
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_va_list(format_address, va_list_address, &formatted) ||
        !store_formatted(cpu.ReadX(0), cpu.ReadX(1), true, formatted,
                         &result)) {
      return finish(false);
    }
    return finish(set_result(result));
  }
  if (name == "sprintf" || name == "__sprintf_chk") {
    const uint64_t format_address =
        name == "sprintf" ? cpu.ReadX(1) : cpu.ReadX(3);
    const unsigned first_gp = name == "sprintf" ? 2 : 4;
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_registers(format_address, first_gp, &formatted) ||
        !store_formatted(cpu.ReadX(0), 0, false, formatted, &result)) {
      return finish(false);
    }
    return finish(set_result(result));
  }
  if (name == "vsprintf" || name == "__vsprintf_chk") {
    const uint64_t format_address =
        name == "vsprintf" ? cpu.ReadX(1) : cpu.ReadX(3);
    const uint64_t va_list_address =
        name == "vsprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_va_list(format_address, va_list_address, &formatted) ||
        !store_formatted(cpu.ReadX(0), 0, false, formatted, &result)) {
      return finish(false);
    }
    return finish(set_result(result));
  }
  if (name == "fprintf") {
    std::string formatted;
    if (!format_from_registers(cpu.ReadX(1), 2, &formatted))
      return finish(false);
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file || file->fd < 0) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const ssize_t written =
        ::write(file->fd, formatted.data(), formatted.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                  : static_cast<uint64_t>(written)));
  }
  if (name == "dprintf") {
    std::string formatted;
    if (!format_from_registers(cpu.ReadX(1), 2, &formatted))
      return finish(false);
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), 0, formatted.size(), 0, 0, 0};
    const uint64_t scratch = AllocateGuest(formatted.size() + 1, 16, error);
    if (scratch == 0)
      return finish(false);
    address_space_.Write(scratch, formatted.c_str(), formatted.size() + 1);
    arguments[1] = scratch;
    return finish(dispatch_syscall(syscall_numbers::kWrite, arguments,
                                  true));
  }
  if (name == "vfprintf") {
    std::string formatted;
    if (!format_from_va_list(cpu.ReadX(1), cpu.ReadX(2), &formatted)) {
      return finish(false);
    }
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file || file->fd < 0) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const ssize_t written =
        ::write(file->fd, formatted.data(), formatted.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                  : static_cast<uint64_t>(written)));
  }
  if (name == "asprintf" || name == "vasprintf") {
    std::string formatted;
    const bool formatted_ok =
        name == "asprintf"
            ? format_from_registers(cpu.ReadX(1), 2, &formatted)
            : format_from_va_list(cpu.ReadX(1), cpu.ReadX(2), &formatted);
    if (!formatted_ok) {
      return finish(false);
    }
    const uint64_t output_address = cpu.ReadX(0);
    if (output_address == 0)
      return finish(set_syscall_error(EFAULT));
    const uint64_t output = AllocateGuest(formatted.size() + 1, 16, error);
    if (output == 0) {
      return finish(set_syscall_error(ENOMEM));
    }
    if (!address_space_.Write(output, formatted.c_str(),
                              formatted.size() + 1)) {
      ReleaseGuestAllocation(output);
      return finish(set_syscall_error(EFAULT));
    }
    if (!address_space_.WriteU64(output_address, output)) {
      ReleaseGuestAllocation(output);
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(static_cast<uint64_t>(
        std::min<size_t>(formatted.size(), static_cast<size_t>(INT_MAX)))));
  }

    return true;
  }
  bool DispatchPthread(bool *handled) {
    *handled = false;
    auto finish = [&](bool value) { *handled = true; return value; };
  if (name == "pthread_key_create") {
    const uint64_t key_out = cpu.ReadX(0);
    const uint64_t destructor = cpu.ReadX(1);
    uint32_t key = 0;
    {
      std::lock_guard<std::mutex> lock(pthread_key_mutex_);
      key = next_pthread_key_++;
      if (destructor != 0)
        pthread_key_destructors_[key] = destructor;
    }
    if (!address_space_.WriteU32(key_out, key)) {
      if (error != nullptr)
        *error = "nativevm: pthread key output fault";
      return finish(false);
    }
    return finish(set_result(0));
  }
  if (name == "pthread_key_delete") {
    std::lock_guard<std::mutex> lock(pthread_key_mutex_);
    pthread_key_destructors_.erase(static_cast<uint32_t>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "pthread_setspecific") {
    threads_->SetSpecific(current_thread, static_cast<uint32_t>(cpu.ReadX(0)),
                          cpu.ReadX(1));
    return finish(set_result(0));
  }
  if (name == "pthread_getspecific") {
    return finish(set_result(threads_->GetSpecific(
        current_thread, static_cast<uint32_t>(cpu.ReadX(0)))));
  }
  if (name == "pthread_once") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->Once(cpu.ReadX(0), cpu.ReadX(1), current_thread, error))));
  }
  if (name == "pthread_attr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->ThreadAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_attr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->ThreadAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_attr_getdetachstate") {
    int state = 0;
    const int status = threads_->ThreadAttrGetDetachState(cpu.ReadX(0), &state);
    return finish(status == 0
               ? set_result(
                     address_space_.WriteU32(cpu.ReadX(1), state) ? 0 : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setdetachstate") {
    return finish(set_result(static_cast<uint64_t>(threads_->ThreadAttrSetDetachState(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_attr_getstacksize") {
    uint64_t size = 0;
    const int status = threads_->ThreadAttrGetStackSize(cpu.ReadX(0), &size);
    return finish(status == 0
               ? set_result(
                     address_space_.WriteU64(cpu.ReadX(1), size) ? 0 : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setstacksize") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->ThreadAttrSetStackSize(cpu.ReadX(0), cpu.ReadX(1)))));
  }
  if (name == "pthread_attr_getstack") {
    uint64_t base = 0;
    uint64_t size = 0;
    const int status = threads_->ThreadAttrGetStack(cpu.ReadX(0), &base, &size);
    if (status != 0)
      return finish(set_result(static_cast<uint64_t>(status)));
    if (!address_space_.WriteU64(cpu.ReadX(1), base) ||
        !address_space_.WriteU64(cpu.ReadX(2), size)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(0));
  }
  if (name == "pthread_attr_setstack") {
    return finish(set_result(static_cast<uint64_t>(threads_->ThreadAttrSetStack(
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2)))));
  }
  if (name == "pthread_attr_getguardsize") {
    uint64_t size = 0;
    const int status = threads_->ThreadAttrGetGuardSize(cpu.ReadX(0), &size);
    return finish(status == 0
               ? set_result(
                     address_space_.WriteU64(cpu.ReadX(1), size) ? 0 : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setguardsize") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->ThreadAttrSetGuardSize(cpu.ReadX(0), cpu.ReadX(1)))));
  }
  if (name == "pthread_attr_getschedpolicy") {
    int policy = 0;
    const int status =
        threads_->ThreadAttrGetSchedPolicy(cpu.ReadX(0), &policy);
    return finish(status == 0
               ? set_result(
                     address_space_.WriteU32(cpu.ReadX(1), policy) ? 0 : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setschedpolicy") {
    return finish(set_result(static_cast<uint64_t>(threads_->ThreadAttrSetSchedPolicy(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_attr_getschedparam") {
    int priority = 0;
    const int status =
        threads_->ThreadAttrGetSchedPriority(cpu.ReadX(0), &priority);
    return finish(status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), priority)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setschedparam") {
    uint32_t priority = 0;
    if (!address_space_.ReadU32(cpu.ReadX(1), &priority)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(
        static_cast<uint64_t>(threads_->ThreadAttrSetSchedPriority(
            cpu.ReadX(0), static_cast<int>(priority)))));
  }
  if (name == "pthread_attr_getinheritsched") {
    int inherit = 0;
    const int status =
        threads_->ThreadAttrGetInheritSched(cpu.ReadX(0), &inherit);
    return finish(status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), inherit)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setinheritsched") {
    return finish(set_result(static_cast<uint64_t>(threads_->ThreadAttrSetInheritSched(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_attr_getscope") {
    int scope = 0;
    const int status = threads_->ThreadAttrGetScope(cpu.ReadX(0), &scope);
    return finish(status == 0
               ? set_result(
                     address_space_.WriteU32(cpu.ReadX(1), scope) ? 0 : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_attr_setscope") {
    return finish(set_result(static_cast<uint64_t>(threads_->ThreadAttrSetScope(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutexattr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->MutexAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_mutexattr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->MutexAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_mutexattr_gettype") {
    int type = 0;
    const int status = threads_->MutexAttrGetType(cpu.ReadX(0), &type);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), type)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_mutexattr_settype") {
    return finish(set_result(static_cast<uint64_t>(threads_->MutexAttrSetType(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutexattr_getpshared") {
    int pshared = 0;
    const int status = threads_->MutexAttrGetPshared(cpu.ReadX(0), &pshared);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), pshared)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_mutexattr_setpshared") {
    return finish(set_result(static_cast<uint64_t>(threads_->MutexAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutexattr_getprotocol") {
    int protocol = 0;
    const int status = threads_->MutexAttrGetProtocol(cpu.ReadX(0), &protocol);
    if (status == 0 && !address_space_.WriteU32(cpu.ReadX(1), protocol)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_mutexattr_setprotocol") {
    return finish(set_result(static_cast<uint64_t>(threads_->MutexAttrSetProtocol(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutex_init") {
    int type = 0;
    int protocol = 0;
    if (cpu.ReadX(1) != 0) {
      if (threads_->MutexAttrGetType(cpu.ReadX(1), &type) != 0) {
        uint32_t guest_type = 0;
        if (address_space_.ReadU32(cpu.ReadX(1), &guest_type)) {
          type = static_cast<int>(guest_type);
        }
      }
      threads_->MutexAttrGetProtocol(cpu.ReadX(1), &protocol);
    }
    return finish(set_result(static_cast<uint64_t>(
        threads_->MutexInit(cpu.ReadX(0), type, false, protocol))));
  }
  if (name == "pthread_mutex_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->MutexDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_mutex_lock") {
    return finish(set_cancelable_result(
        threads_->MutexLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_mutex_trylock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->MutexTryLock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_mutex_timedlock") {
    return finish(set_cancelable_result(threads_->MutexTimedLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1)))));
  }
  if (name == "pthread_mutex_timedlock_monotonic_np") {
    return finish(set_cancelable_result(
        threads_->MutexTimedLock(cpu.ReadX(0), current_thread,
                                 read_deadline_for_clock(cpu.ReadX(1), 1))));
  }
  if (name == "pthread_mutex_clocklock") {
    return finish(set_cancelable_result(threads_->MutexTimedLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(2), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_mutex_unlock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->MutexUnlock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_cond_init") {
    int clock_id = 0;
    if (cpu.ReadX(1) != 0) {
      threads_->CondAttrGetClock(cpu.ReadX(1), &clock_id);
    }
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondInit(cpu.ReadX(0), clock_id))));
  }
  if (name == "pthread_cond_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_condattr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_condattr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_condattr_getclock") {
    int clock_id = 0;
    const int status = threads_->CondAttrGetClock(cpu.ReadX(0), &clock_id);
    return finish(status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), clock_id)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_condattr_setclock") {
    return finish(set_result(static_cast<uint64_t>(threads_->CondAttrSetClock(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_condattr_getpshared") {
    int pshared = 0;
    const int status = threads_->CondAttrGetPshared(cpu.ReadX(0), &pshared);
    return finish(status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), pshared)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_condattr_setpshared") {
    return finish(set_result(static_cast<uint64_t>(threads_->CondAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_cond_wait") {
    return finish(set_cancelable_result(
        threads_->CondWait(cpu.ReadX(0), cpu.ReadX(1), current_thread)));
  }
  if (name == "pthread_cond_timedwait") {
    int clock_id = 0;
    threads_->CondGetClock(cpu.ReadX(0), &clock_id);
    return finish(set_cancelable_result(threads_->CondTimedWait(
        cpu.ReadX(0), cpu.ReadX(1), current_thread,
        read_deadline_for_clock(cpu.ReadX(2), clock_id))));
  }
  if (name == "pthread_cond_timedwait_monotonic_np") {
    return finish(set_cancelable_result(
        threads_->CondTimedWait(cpu.ReadX(0), cpu.ReadX(1), current_thread,
                                read_deadline_for_clock(cpu.ReadX(2), 1))));
  }
  if (name == "pthread_cond_clockwait") {
    return finish(set_cancelable_result(threads_->CondTimedWait(
        cpu.ReadX(0), cpu.ReadX(1), current_thread,
        read_deadline_for_clock(cpu.ReadX(3), static_cast<int>(cpu.ReadX(2))))));
  }
  if (name == "pthread_cond_signal") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondSignal(cpu.ReadX(0)))));
  }
  if (name == "pthread_cond_broadcast") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->CondBroadcast(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlock_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->RwLockInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlock_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->RwLockDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlock_rdlock") {
    return finish(set_cancelable_result(
        threads_->RwLockReadLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_rwlock_timedrdlock") {
    return finish(set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1)))));
  }
  if (name == "pthread_rwlock_timedrdlock_monotonic_np") {
    return finish(set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(1), 1))));
  }
  if (name == "pthread_rwlock_clockrdlock") {
    return finish(set_cancelable_result(threads_->RwLockTimedReadLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(2), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_rwlock_tryrdlock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->RwLockTryReadLock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_rwlock_wrlock") {
    return finish(set_cancelable_result(
        threads_->RwLockWriteLock(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_rwlock_timedwrlock") {
    return finish(set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread, read_deadline(cpu.ReadX(1)))));
  }
  if (name == "pthread_rwlock_timedwrlock_monotonic_np") {
    return finish(set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(1), 1))));
  }
  if (name == "pthread_rwlock_clockwrlock") {
    return finish(set_cancelable_result(threads_->RwLockTimedWriteLock(
        cpu.ReadX(0), current_thread,
        read_deadline_for_clock(cpu.ReadX(2), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_rwlock_trywrlock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->RwLockTryWriteLock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_rwlock_unlock") {
    return finish(set_result(static_cast<uint64_t>(
        threads_->RwLockUnlock(cpu.ReadX(0), current_thread))));
  }
  if (name == "pthread_rwlockattr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->RwLockAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlockattr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->RwLockAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_rwlockattr_getpshared") {
    int pshared = 0;
    const int status = threads_->RwLockAttrGetPshared(cpu.ReadX(0), &pshared);
    return finish(status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), pshared)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_rwlockattr_setpshared") {
    return finish(set_result(static_cast<uint64_t>(threads_->RwLockAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_rwlockattr_getkind_np") {
    int kind = 0;
    const int status = threads_->RwLockAttrGetKind(cpu.ReadX(0), &kind);
    return finish(status == 0
               ? set_result(
                     address_space_.WriteU32(cpu.ReadX(1), kind) ? 0 : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_rwlockattr_setkind_np") {
    return finish(set_result(static_cast<uint64_t>(threads_->RwLockAttrSetKind(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_barrier_init") {
    return finish(set_result(static_cast<uint64_t>(threads_->BarrierInit(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(2))))));
  }
  if (name == "pthread_barrier_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->BarrierDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_barrier_wait") {
    return finish(set_cancelable_result(
        threads_->BarrierWait(cpu.ReadX(0), current_thread)));
  }
  if (name == "pthread_barrierattr_init") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->BarrierAttrInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_barrierattr_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->BarrierAttrDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_barrierattr_getpshared") {
    int pshared = 0;
    const int status = threads_->BarrierAttrGetPshared(cpu.ReadX(0), &pshared);
    return finish(status == 0
               ? set_result(address_space_.WriteU32(cpu.ReadX(1), pshared)
                                ? 0
                                : EFAULT)
               : set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_barrierattr_setpshared") {
    return finish(set_result(static_cast<uint64_t>(threads_->BarrierAttrSetPshared(
        cpu.ReadX(0), static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_spin_init") {
    return finish(set_result(static_cast<uint64_t>(threads_->SpinInit(cpu.ReadX(0)))));
  }
  if (name == "pthread_spin_destroy") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->SpinDestroy(cpu.ReadX(0)))));
  }
  if (name == "pthread_spin_lock") {
    return finish(set_result(static_cast<uint64_t>(threads_->SpinLock(cpu.ReadX(0)))));
  }
  if (name == "pthread_spin_trylock") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->SpinTryLock(cpu.ReadX(0)))));
  }
  if (name == "pthread_spin_unlock") {
    return finish(set_result(
        static_cast<uint64_t>(threads_->SpinUnlock(cpu.ReadX(0)))));
  }
  if (name == "__futex_wait") {
    const uint64_t timeout = cpu.ReadX(2);
    return finish(set_negative_result(threads_->FutexWait(
        cpu.ReadX(0), static_cast<uint32_t>(cpu.ReadX(1)), current_thread,
        timeout == 0 ? std::chrono::system_clock::time_point::max()
                     : read_deadline(timeout),
        timeout != 0)));
  }
  if (name == "__futex_wait_ex") {
    const uint64_t timeout = cpu.ReadX(4);
    return finish(set_negative_result(threads_->FutexWait(
        cpu.ReadX(0), static_cast<uint32_t>(cpu.ReadX(2)), current_thread,
        timeout == 0 ? std::chrono::system_clock::time_point::max()
                     : read_deadline(timeout),
        timeout != 0)));
  }
  if (name == "__futex_wake") {
    if (cpu.ReadX(0) == 0)
      return finish(set_negative_result(EINVAL));
    return finish(set_result(static_cast<uint64_t>(threads_->FutexWake(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(1))))));
  }
  if (name == "__futex_wake_ex") {
    if (cpu.ReadX(0) == 0)
      return finish(set_negative_result(EINVAL));
    return finish(set_result(static_cast<uint64_t>(threads_->FutexWake(
        cpu.ReadX(0), static_cast<unsigned>(cpu.ReadX(2))))));
  }
  if (name == "__futex_requeue") {
    if (cpu.ReadX(0) == 0 || cpu.ReadX(1) == 0) {
      return finish(set_negative_result(EINVAL));
    }
    return finish(set_result(static_cast<uint64_t>(threads_->FutexRequeue(
        cpu.ReadX(0), cpu.ReadX(1), static_cast<unsigned>(cpu.ReadX(2)),
        static_cast<unsigned>(cpu.ReadX(3))))));
  }

    return true;
  }

  bool DispatchPlatformRuntime(bool *handled) {
    *handled = false;
    auto finish = [&](bool value) { *handled = true; return value; };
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
    return finish(set_result(value <= 0x7f ? value : static_cast<uint64_t>(EOF)));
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
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, true,
                        &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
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
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), name == "chown", true,
        &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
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
    if (fd.error != 0) return finish(set_syscall_error(fd.error));
    return finish(set_result(0));
  }
  if (name == "fchmodat" || name == "fchmodat2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kFchmodAt2, arguments,
                                  true));
  }
  if (name == "fchownat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(dispatch_syscall(syscall_numbers::kFchownAt, arguments,
                                  true));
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
    GuestSyscallDispatcher::Arguments close_arguments{cpu.ReadX(0), 0, 0, 0,
                                                      0, 0};
    dispatch_syscall(syscall_numbers::kClose, close_arguments, true);
    const uint64_t handle = AllocateGuest(1, 8, error);
    const uint64_t entry_buffer = AllocateGuest(280, 8, error);
    if (handle == 0 || entry_buffer == 0) {
      if (handle != 0) ReleaseGuestAllocation(handle);
      if (entry_buffer != 0) ReleaseGuestAllocation(entry_buffer);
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
    if (file == nullptr) return finish(set_syscall_error(EBADF));
    const off_t result = ::lseek(file->fd, static_cast<off_t>(cpu.ReadX(1)),
                                 static_cast<int>(cpu.ReadX(2)));
    return finish(result < 0 ? set_syscall_error(errno) : set_result(0));
  }
  if (name == "ftello") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr) return finish(set_syscall_error(EBADF));
    const off_t result = ::lseek(file->fd, 0, SEEK_CUR);
    return finish(result < 0 ? set_syscall_error(errno)
                            : set_result(static_cast<uint64_t>(result)));
  }
  if (name == "fputwc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    if (file == nullptr || file->stream == nullptr) {
      return finish(set_result(WEOF));
    }
    return finish(set_result(::fputwc(static_cast<wchar_t>(cpu.ReadX(0)), file->stream)));
  }
  if (name == "getwc") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    return finish(set_result(file == nullptr || file->stream == nullptr
                                 ? WEOF
                                 : ::getwc(file->stream)));
  }
  if (name == "ungetwc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    return finish(set_result(file == nullptr || file->stream == nullptr
                                 ? WEOF
                                 : ::ungetwc(static_cast<wint_t>(cpu.ReadX(0)),
                                             file->stream)));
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
    return finish(dispatch_syscall(syscall_numbers::kSymlinkAt, arguments,
                                  true));
  }
  if (name == "symlinkat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(dispatch_syscall(syscall_numbers::kSymlinkAt, arguments,
                                  true));
  }
  if (name == "rename") {
    std::string source;
    std::string destination;
    int path_error = ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)),
                                     false, true, &source);
    if (path_error == 0) {
      path_error = ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(1)),
                                   false,
                                   true, &destination);
    }
    if (path_error != 0) return finish(set_syscall_error(path_error));
    return finish(
        set_negative_result(::rename(source.c_str(), destination.c_str())));
  }
  if (name == "truncate") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, true, &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
    return finish(set_negative_result(
        ::truncate(host_path.c_str(), static_cast<off_t>(cpu.ReadX(1)))));
  }
  if (name == "pathconf") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, false, &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
    errno = 0;
    const long result =
        ::pathconf(host_path.c_str(), static_cast<int>(cpu.ReadX(1)));
    return finish(result < 0 && errno != 0 ? set_syscall_error(errno)
                                          : set_result(result));
  }
  if (name == "sendfile") {
    const GuestSyscallResult result =
        syscalls_->Sendfile(cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2),
                            cpu.ReadX(3));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "fallocate") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kFallocate, arguments,
                                  true));
  }
  if (name == "posix_fallocate") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), 0, cpu.ReadX(1), cpu.ReadX(2), 0, 0};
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
    return finish(dispatch_syscall(syscall_numbers::kReadahead, arguments,
                                  true));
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
    if (cpu.ReadX(1) != 0 && end != nullptr) address_space_.WriteU64(cpu.ReadX(1), reinterpret_cast<uint64_t>(end));
    return finish(set_result(value));
  }
  if (name == "iswalpha_l" || name == "iswblank_l" || name == "iswcntrl_l" ||
      name == "iswdigit_l" || name == "iswprint_l" || name == "iswpunct_l" ||
      name == "iswspace_l" || name == "iswupper_l" || name == "iswxdigit_l") {
    const wint_t value = static_cast<wint_t>(cpu.ReadX(0));
    int result = 0;
    if (name == "iswalpha_l") result = ::iswalpha(value);
    else if (name == "iswblank_l") result = ::iswblank(value);
    else if (name == "iswcntrl_l") result = ::iswcntrl(value);
    else if (name == "iswdigit_l") result = ::iswdigit(value);
    else if (name == "iswprint_l") result = ::iswprint(value);
    else if (name == "iswpunct_l") result = ::iswpunct(value);
    else if (name == "iswspace_l") result = ::iswspace(value);
    else if (name == "iswupper_l") result = ::iswupper(value);
    else result = ::iswxdigit(value);
    return finish(set_result(result != 0));
  }
  if (name == "towlower_l") {
    return finish(set_result(static_cast<uint64_t>(
        ::towlower(static_cast<wint_t>(cpu.ReadX(0))))));
  }
  if (name == "towupper_l") {
    return finish(set_result(static_cast<uint64_t>(
        ::towupper(static_cast<wint_t>(cpu.ReadX(0))))));
  }
  if (name == "strcoll_l") {
    return finish(set_result(static_cast<uint64_t>(::strcoll(
        read_string(cpu.ReadX(0)).c_str(), read_string(cpu.ReadX(1)).c_str()))));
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
    return finish(set_result(static_cast<uint64_t>(::strxfrm(
        reinterpret_cast<char *>(cpu.ReadX(0)), read_string(cpu.ReadX(1)).c_str(),
        static_cast<size_t>(cpu.ReadX(3))))));
  }
  if (name == "utimensat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(dispatch_syscall(syscall_numbers::kUtimensat, arguments,
                                  true));
  }
  if (name == "futimens") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), 0, cpu.ReadX(1), 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kUtimensat, arguments,
                                  true));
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
      if (times == 0) return finish(set_syscall_error(ENOMEM));
      for (size_t index = 0; index < 2; ++index) {
        uint64_t seconds = 0;
        uint64_t microseconds = 0;
        address_space_.ReadU64(timeval_address + index * 16, &seconds);
        address_space_.ReadU64(timeval_address + index * 16 + 8,
                               &microseconds);
        if (static_cast<int64_t>(microseconds) < 0 ||
            microseconds >= 1000000) {
          ReleaseGuestAllocation(times);
          return finish(set_syscall_error(EINVAL));
        }
        address_space_.WriteU64(times + index * 16, seconds);
        address_space_.WriteU64(times + index * 16 + 8,
                                microseconds * 1000);
      }
    }
    GuestSyscallDispatcher::Arguments arguments{fd, path, times, 0, 0, 0};
    const bool result =
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true);
    if (times != 0) ReleaseGuestAllocation(times);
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
    return finish(address_space_.WriteU8(set + static_cast<size_t>(fd) / 8, value)
               ? set_result(0)
               : set_syscall_error(EFAULT));
  }
#endif

    return true;
  }

  bool DispatchTimeRuntime(bool *handled) {
    *handled = false;
    auto finish = [&](bool value) { *handled = true; return value; };
  if (name == "sleep") {
    return finish(set_result(::sleep(static_cast<unsigned int>(cpu.ReadX(0)))));
  }
  if (name == "srandom") {
    ::srandom(static_cast<unsigned int>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "random") {
    return finish(set_result(static_cast<uint32_t>(::random())));
  }
  if (name == "rand") {
    return finish(set_result(static_cast<uint32_t>(::rand())));
  }
  if (name == "arc4random") {
    std::random_device entropy;
    return finish(set_result(static_cast<uint32_t>(entropy())));
  }
  if (name == "arc4random_uniform") {
    const uint32_t upper = static_cast<uint32_t>(cpu.ReadX(0));
    if (upper < 2) return finish(set_result(0));
    const uint32_t threshold = -upper % upper;
    std::random_device entropy;
    uint32_t value = 0;
    do {
      value = static_cast<uint32_t>(entropy());
    } while (value < threshold);
    return finish(set_result(value % upper));
  }
  if (name == "arc4random_buf") {
    const uint64_t buffer = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(1);
    if (size > (1u << 20) || !address_space_.IsWritable(buffer, size)) {
      return finish(set_syscall_error(EFAULT));
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    std::random_device entropy;
    for (size_t offset = 0; offset < bytes.size(); offset += sizeof(uint32_t)) {
      const uint32_t value = static_cast<uint32_t>(entropy());
      std::memcpy(bytes.data() + offset, &value,
                  std::min(sizeof(value), bytes.size() - offset));
    }
    if (!bytes.empty()) address_space_.Write(buffer, bytes.data(), bytes.size());
    return finish(set_result(0));
  }
  if (name == "time") {
    const time_t value = ::time(nullptr);
    if (cpu.ReadX(0) != 0) {
      address_space_.WriteU64(cpu.ReadX(0), static_cast<uint64_t>(value));
    }
    return finish(set_result(static_cast<uint64_t>(value)));
  }
  if (name == "gettid") {
    return finish(set_result(current_thread != nullptr
                                 ? current_thread->tid()
                                 : 0));
  }
  if (name == "usleep") {
    const uint64_t microseconds = cpu.ReadX(0);
    if (microseconds > 3600ull * 1000ull * 1000ull) {
      return finish(set_syscall_error(EINVAL));
    }
    const struct timespec delay{
        static_cast<time_t>(microseconds / 1000000ull),
        static_cast<long>((microseconds % 1000000ull) * 1000ull)};
    if (::nanosleep(&delay, nullptr) != 0) {
      return finish(set_syscall_error(errno));
    }
    return finish(set_result(0));
  }
  if (name == "sincos" || name == "sincosf") {
    const uint64_t sine_out = cpu.ReadX(0);
    const uint64_t cosine_out = cpu.ReadX(1);
    if (!address_space_.IsWritable(sine_out, sizeof(double)) ||
        !address_space_.IsWritable(cosine_out, sizeof(double))) {
      return finish(set_syscall_error(EFAULT));
    }
    if (name == "sincos") {
      const double value = cpu.ReadDouble(0);
      const double sine = std::sin(value);
      address_space_.Write(sine_out, &sine, sizeof(sine));
      const double cosine = std::cos(value);
      address_space_.Write(cosine_out, &cosine, sizeof(cosine));
    } else {
      const float value = cpu.ReadFloat(0);
      const float sine = std::sin(value);
      address_space_.Write(sine_out, &sine, sizeof(sine));
      const float cosine = std::cos(value);
      address_space_.Write(cosine_out, &cosine, sizeof(cosine));
    }
    return finish(set_result(0));
  }
  if (name == "localtime") {
    const time_t value = static_cast<time_t>(cpu.ReadX(0));
    struct tm host {};
    if (::localtime_r(&value, &host) == nullptr)
      return finish(set_result(0));
    const uint64_t output = AllocateGuest(56, 8, error);
    if (output == 0)
      return finish(false);
    address_space_.WriteU32(output, static_cast<uint32_t>(host.tm_sec));
    address_space_.WriteU32(output + 4, static_cast<uint32_t>(host.tm_min));
    address_space_.WriteU32(output + 8, static_cast<uint32_t>(host.tm_hour));
    address_space_.WriteU32(output + 12, static_cast<uint32_t>(host.tm_mday));
    address_space_.WriteU32(output + 16, static_cast<uint32_t>(host.tm_mon));
    address_space_.WriteU32(output + 20, static_cast<uint32_t>(host.tm_year));
    address_space_.WriteU32(output + 24, static_cast<uint32_t>(host.tm_wday));
    address_space_.WriteU32(output + 28, static_cast<uint32_t>(host.tm_yday));
    address_space_.WriteU32(output + 32, static_cast<uint32_t>(host.tm_isdst));
    address_space_.WriteU64(output + 40, 0);
    address_space_.WriteU64(output + 48, 0);
    return finish(set_result(output));
  }
  if (name == "strftime") {
    const uint64_t output = cpu.ReadX(0);
    const size_t capacity = static_cast<size_t>(cpu.ReadX(1));
    const std::string format = read_string(cpu.ReadX(2));
    struct tm guest_tm {};
    uint32_t field = 0;
    address_space_.ReadU32(cpu.ReadX(3), &field);
    guest_tm.tm_sec = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 4, &field);
    guest_tm.tm_min = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 8, &field);
    guest_tm.tm_hour = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 12, &field);
    guest_tm.tm_mday = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 16, &field);
    guest_tm.tm_mon = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 20, &field);
    guest_tm.tm_year = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 24, &field);
    guest_tm.tm_wday = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 28, &field);
    guest_tm.tm_yday = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 32, &field);
    guest_tm.tm_isdst = static_cast<int>(field);
    std::vector<char> buffer(capacity + 1, '\0');
    const size_t result =
        capacity == 0
            ? 0
            : std::strftime(buffer.data(), capacity, format.c_str(), &guest_tm);
    if (result != 0 &&
        !address_space_.Write(output, buffer.data(), result + 1)) {
      return finish(set_result(0));
    }
    return finish(set_result(result));
  }
  if (name == "setjmp") {
    return finish(set_result(0));
  }
  if (name == "sysconf") {
    constexpr uint64_t kScProcessorsConf = 96;
    constexpr uint64_t kScProcessorsOnline = 97;
    constexpr uint64_t kScPageSize = 39;
    constexpr uint64_t kScPhysicalPages = 98;
    constexpr uint64_t kScAvailablePages = 99;
    const uint64_t key = cpu.ReadX(0);
    if (key == kScPageSize)
      return finish(set_result(syscalls_->guest_page_size()));
    if (key == kScProcessorsConf || key == kScProcessorsOnline) {
      return finish(set_result(std::max(1u, std::thread::hardware_concurrency())));
    }
    if (key == kScPhysicalPages || key == kScAvailablePages) {
#if defined(_SC_AVPHYS_PAGES)
      const long pages = ::sysconf(key == kScPhysicalPages ? _SC_PHYS_PAGES
                                                           : _SC_AVPHYS_PAGES);
#else
      const long pages =
          key == kScPhysicalPages ? ::sysconf(_SC_PHYS_PAGES) : -1;
#endif
      return finish(pages < 0 ? set_syscall_error(errno) : set_result(pages));
    }
    return finish(set_syscall_error(EINVAL));
  }

    return true;
  }

  bool DispatchFileThreadDl(bool *handled) {
    *handled = false;
    auto finish = [&](bool value) { *handled = true; return value; };
  if (name == "read" || name == "__read_chk" || name == "write" ||
      name == "__write_chk" || name == "close" || name == "lseek" ||
      name == "readv" || name == "writev" || name == "preadv" ||
      name == "pwritev" || name == "preadv2" || name == "pwritev2" ||
      name == "copy_file_range" ||
      name == "pread" || name == "pwrite" || name == "fstat" ||
      name == "mmap" || name == "mmap64" || name == "munmap" ||
      name == "mprotect" || name == "msync" || name == "fcntl" ||
      name == "ioctl" || name == "dup" || name == "pipe" || name == "pipe2" ||
      name == "socket" || name == "socketpair" || name == "shutdown" ||
      name == "clock_gettime" || name == "getrandom" ||
      name == "gettimeofday" || name == "nanosleep" || name == "memfd_create" ||
      name == "ftruncate" || name == "sched_yield" || name == "uname" ||
      name == "umask" ||
      name == "getppid" || name == "getuid" || name == "geteuid" ||
      name == "getgid" || name == "getegid" || name == "prctl" ||
      name == "ptrace" || name == "setregid" || name == "setgid" ||
      name == "setreuid" || name == "setuid" || name == "setresuid" ||
      name == "setresgid" || name == "setfsuid" || name == "setfsgid" ||
      name == "setgroups" || name == "fsync" || name == "fdatasync" ||
      name == "sync") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    uint64_t number = 0;
    if (name == "read" || name == "__read_chk") {
      number = syscall_numbers::kRead;
    }
    if (name == "write" || name == "__write_chk") {
      number = syscall_numbers::kWrite;
    }
    if (name == "readv")
      number = syscall_numbers::kReadv;
    if (name == "writev")
      number = syscall_numbers::kWritev;
    if (name == "close")
      number = syscall_numbers::kClose;
    if (name == "lseek")
      number = syscall_numbers::kLseek;
    if (name == "pread")
      number = syscall_numbers::kPread;
    if (name == "pwrite")
      number = syscall_numbers::kPwrite;
    if (name == "preadv")
      number = syscall_numbers::kPreadv;
    if (name == "pwritev")
      number = syscall_numbers::kPwritev;
    if (name == "preadv2")
      number = syscall_numbers::kPreadv2;
    if (name == "pwritev2")
      number = syscall_numbers::kPwritev2;
    if (name == "copy_file_range")
      number = syscall_numbers::kCopyFileRange;
    if (name == "fstat")
      number = syscall_numbers::kFstat;
    if (name == "mmap" || name == "mmap64") {
      number = syscall_numbers::kMmap;
    }
    if (name == "munmap")
      number = syscall_numbers::kMunmap;
    if (name == "mprotect")
      number = syscall_numbers::kMprotect;
    if (name == "msync")
      number = syscall_numbers::kMsync;
    if (name == "fcntl")
      number = syscall_numbers::kFcntl;
    if (name == "ioctl")
      number = syscall_numbers::kIoctl;
    if (name == "dup")
      number = syscall_numbers::kDup;
    if (name == "pipe" || name == "pipe2") {
      number = syscall_numbers::kPipe2;
      if (name == "pipe")
        arguments[1] = 0;
    }
    if (name == "socket")
      number = syscall_numbers::kSocket;
    if (name == "socketpair") {
      number = syscall_numbers::kSocketPair;
    }
    if (name == "shutdown")
      number = syscall_numbers::kShutdown;
    if (name == "clock_gettime") {
      number = syscall_numbers::kClockGettime;
    }
    if (name == "gettimeofday") {
      number = syscall_numbers::kGettimeofday;
    }
    if (name == "nanosleep")
      number = syscall_numbers::kNanosleep;
    if (name == "getrandom")
      number = syscall_numbers::kGetrandom;
    if (name == "memfd_create") {
      number = syscall_numbers::kMemfdCreate;
    }
    if (name == "ftruncate")
      number = syscall_numbers::kFtruncate;
    if (name == "fsync")
      number = syscall_numbers::kFsync;
    if (name == "fdatasync")
      number = syscall_numbers::kFdatasync;
    if (name == "sync")
      number = syscall_numbers::kSync;
    if (name == "sched_yield")
      number = syscall_numbers::kSchedYield;
    if (name == "uname")
      number = syscall_numbers::kUname;
    if (name == "umask")
      number = syscall_numbers::kUmask;
    if (name == "getppid")
      number = syscall_numbers::kGetppid;
    if (name == "getuid")
      number = syscall_numbers::kGetuid;
    if (name == "geteuid")
      number = syscall_numbers::kGeteuid;
    if (name == "getgid")
      number = syscall_numbers::kGetgid;
    if (name == "getegid")
      number = syscall_numbers::kGetegid;
    if (name == "prctl")
      number = syscall_numbers::kPrctl;
    if (name == "ptrace")
      number = syscall_numbers::kPtrace;
    if (name == "setregid")
      number = syscall_numbers::kSetregid;
    if (name == "setgid")
      number = syscall_numbers::kSetgid;
    if (name == "setreuid")
      number = syscall_numbers::kSetreuid;
    if (name == "setuid")
      number = syscall_numbers::kSetuid;
    if (name == "setresuid")
      number = syscall_numbers::kSetresuid;
    if (name == "setresgid")
      number = syscall_numbers::kSetresgid;
    if (name == "setfsuid")
      number = syscall_numbers::kSetfsuid;
    if (name == "setfsgid")
      number = syscall_numbers::kSetfsgid;
    if (name == "setgroups")
      number = syscall_numbers::kSetgroups;
    return finish(dispatch_syscall(number, arguments, true));
  }
  if (name == "inotify_init" || name == "inotify_init1" ||
      name == "inotify_add_watch" || name == "inotify_rm_watch") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    if (name == "inotify_init" || name == "inotify_init1") {
      return finish(dispatch_syscall(syscall_numbers::kInotifyInit,
                                    arguments, true));
    }
    if (name == "inotify_add_watch") {
      return finish(dispatch_syscall(syscall_numbers::kInotifyAddWatch,
                                    arguments, true));
    }
    return finish(dispatch_syscall(syscall_numbers::kInotifyRmWatch,
                                  arguments, true));
  }
  if (name == "open" || name == "__open_2") {
    uint64_t virtual_handle = 0;
    if (owner.OpenVirtualFile(read_string(cpu.ReadX(0)),
                              static_cast<int>(cpu.ReadX(1)),
                              &virtual_handle)) {
      return finish(set_result(virtual_handle));
    }
    GuestSyscallDispatcher::Arguments arguments{static_cast<uint64_t>(-100),
                                                cpu.ReadX(0),
                                                cpu.ReadX(1),
                                                cpu.ReadX(2),
                                                0,
                                                0};
    return finish(dispatch_syscall(syscall_numbers::kOpenAt, arguments,
                                  true));
  }
  if (name == "openat2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kOpenAt2, arguments,
                                  true));
  }
  if (name == "openat" || name == "fstatat" || name == "faccessat" ||
      name == "readlinkat" || name == "mkdirat" || name == "unlinkat" ||
      name == "__getcwd_chk" || name == "__readlinkat_chk") {
    if (name == "openat") {
      const std::string path = read_string(cpu.ReadX(1));
      const int dirfd = static_cast<int32_t>(cpu.ReadX(0));
      uint64_t virtual_handle = 0;
      if ((!path.empty() && path[0] == '/') || dirfd == AT_FDCWD) {
        if (owner.OpenVirtualFile(path, static_cast<int>(cpu.ReadX(2)),
                                  &virtual_handle)) {
          return finish(set_result(virtual_handle));
        }
      }
    }
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    uint64_t number = syscall_numbers::kOpenAt;
    if (name == "fstatat")
      number = syscall_numbers::kNewfstatat;
    if (name == "faccessat")
      number = syscall_numbers::kFaccessAt;
    if (name == "readlinkat" || name == "__readlinkat_chk") {
      number = syscall_numbers::kReadlinkAt;
    }
    if (name == "mkdirat")
      number = syscall_numbers::kMkdirAt;
    if (name == "unlinkat")
      number = syscall_numbers::kUnlinkAt;
    if (name == "__getcwd_chk") {
      number = syscall_numbers::kGetcwd;
    }
    return finish(dispatch_syscall(number, arguments, true));
  }
  if (name == "stat" || name == "lstat" || name == "lstat64") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100),
        cpu.ReadX(0),
        cpu.ReadX(1),
        name == "lstat" || name == "lstat64" ? 0x100u : 0u,
        0,
        0};
    return finish(dispatch_syscall(syscall_numbers::kNewfstatat, arguments,
                                  true));
  }
  if (name == "mkdir") {
    std::string host_path;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)), false, true,
                        &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
    return finish(::mkdir(host_path.c_str(), static_cast<mode_t>(cpu.ReadX(1))) ==
                          0
                      ? set_result(0)
                      : set_syscall_error(errno));
  }
  if (name == "mknod" || name == "mknodat") {
    GuestSyscallDispatcher::Arguments arguments{
        name == "mknod" ? kGuestAtFdcwd : cpu.ReadX(0),
        name == "mknod" ? cpu.ReadX(0) : cpu.ReadX(1),
        name == "mknod" ? cpu.ReadX(1) : cpu.ReadX(2),
        name == "mknod" ? cpu.ReadX(2) : cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kMknodAt, arguments,
                                  true));
  }
  if (name == "remove") {
    std::string host_path;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)), false, true,
                        &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
    return finish(::remove(host_path.c_str()) == 0 ? set_result(0)
                                                   : set_syscall_error(errno));
  }
  if (name == "readlink") {
    std::string host_path;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)), false, false,
                        &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
    const uint64_t output = cpu.ReadX(1);
    const size_t capacity = static_cast<size_t>(cpu.ReadX(2));
    if (!address_space_.IsWritable(output, capacity)) {
      return finish(set_syscall_error(EFAULT));
    }
    const ssize_t result =
        ::readlink(host_path.c_str(), reinterpret_cast<char *>(output),
                   capacity);
    return finish(result < 0 ? set_syscall_error(errno)
                      : set_result(static_cast<uint64_t>(result)));
  }
  if (name == "dup2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kDup3, arguments,
                                  true));
  }
  if (name == "access") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kFaccessAt, arguments,
                                  true));
  }
  if (name == "faccessat2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kFaccessAt2, arguments,
                                  true));
  }
  if (name == "unlink") {
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(-100), cpu.ReadX(0), 0, 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kUnlinkAt, arguments,
                                  true));
  }
  if (name == "syscall") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index + 1));
    }
    return finish(dispatch_syscall(cpu.ReadX(0), arguments, true));
  }
  if (name == "close_range") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kCloseRange, arguments,
                                  true));
  }
  if (name == "pthread_create") {
    const uint64_t thread_out = cpu.ReadX(0);
    const uint64_t attr_address = cpu.ReadX(1);
    const uint64_t start_routine = cpu.ReadX(2);
    const uint64_t start_arg = cpu.ReadX(3);
    GuestThreadAttributes attributes;
    if (!read_thread_attributes(attr_address, &attributes)) {
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    }
    std::string create_error;
    GuestThread *thread = threads_->Create(attributes, &create_error);
    if (thread == nullptr ||
        !threads_->Start(thread, start_routine, {start_arg}, &create_error) ||
        !address_space_.WriteU64(thread_out, thread->pthread_identity())) {
      return finish(set_result(static_cast<uint64_t>(EAGAIN)));
    }
    if (attributes.detach_state != 0 &&
        threads_->Detach(thread->tid(), &create_error) != 0) {
      return finish(set_result(static_cast<uint64_t>(EAGAIN)));
    }
    return finish(set_result(0));
  }
  if (name == "pthread_join") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    uint64_t joined_value = 0;
    std::string join_error;
    const int result =
        threads_->Join(target->tid(), &joined_value, &join_error);
    const uint64_t result_out = cpu.ReadX(1);
    if (result == 0 && result_out != 0 &&
        !address_space_.WriteU64(result_out, joined_value)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_cancelable_result(result));
  }
  if (name == "pthread_detach") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    std::string detach_error;
    return finish(set_result(
        static_cast<uint64_t>(threads_->Detach(target->tid(), &detach_error))));
  }
  if (name == "pthread_self") {
    return finish(set_result(
        current_thread == nullptr ? 0 : current_thread->pthread_identity()));
  }
  if (name == "pthread_equal") {
    return finish(set_result(cpu.ReadX(0) == cpu.ReadX(1) ? 1 : 0));
  }
  if (name == "pthread_getattr_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    GuestThreadAttributes attributes;
    const int read_status = threads_->GetThreadAttributes(target, &attributes);
    if (read_status != 0)
      return finish(set_result(static_cast<uint64_t>(read_status)));
    const uint64_t attr_out = cpu.ReadX(1);
    int status = threads_->ThreadAttrInit(attr_out);
    if (status == 0) {
      status =
          threads_->ThreadAttrSetDetachState(attr_out, attributes.detach_state);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetStack(attr_out, attributes.stack_base,
                                            attributes.stack_size);
    }
    if (status == 0) {
      status =
          threads_->ThreadAttrSetGuardSize(attr_out, attributes.guard_size);
    }
    if (status == 0) {
      status =
          threads_->ThreadAttrSetSchedPolicy(attr_out, attributes.sched_policy);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetSchedPriority(attr_out,
                                                    attributes.sched_priority);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetInheritSched(attr_out,
                                                   attributes.inherit_sched);
    }
    if (status == 0) {
      status = threads_->ThreadAttrSetScope(attr_out, attributes.scope);
    }
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "pthread_gettid_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    return finish(set_result(target == nullptr ? ESRCH : target->tid()));
  }
  if (name == "pthread_setname_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    const std::string thread_name = read_string(cpu.ReadX(1));
    return finish(set_result(
        static_cast<uint64_t>(threads_->SetThreadName(target, thread_name))));
  }
  if (name == "pthread_getname_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    const uint64_t capacity = cpu.ReadX(2);
    if (capacity == 0)
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    std::string thread_name;
    const int status = threads_->GetThreadName(target, &thread_name);
    if (status != 0)
      return finish(set_result(static_cast<uint64_t>(status)));
    if (capacity < thread_name.size() + 1) {
      return finish(set_result(static_cast<uint64_t>(ERANGE)));
    }
    if (!address_space_.Write(cpu.ReadX(1), thread_name.c_str(),
                              thread_name.size() + 1)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(0));
  }
  if (name == "pthread_setschedparam") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    uint32_t priority = 0;
    if (!address_space_.ReadU32(cpu.ReadX(2), &priority)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(static_cast<uint64_t>(threads_->SetThreadSchedParam(
        target, static_cast<int>(cpu.ReadX(1)), static_cast<int>(priority)))));
  }
  if (name == "pthread_getschedparam") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    int policy = 0;
    int priority = 0;
    const int status =
        threads_->GetThreadSchedParam(target, &policy, &priority);
    if (status != 0)
      return finish(set_result(static_cast<uint64_t>(status)));
    if (!address_space_.WriteU32(cpu.ReadX(1), policy) ||
        !address_space_.WriteU32(cpu.ReadX(2), priority)) {
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(0));
  }
  if (name == "pthread_setschedprio") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    int policy = 0;
    int priority = 0;
    threads_->GetThreadSchedParam(target, &policy, &priority);
    return finish(set_result(static_cast<uint64_t>(threads_->SetThreadSchedParam(
        target, policy, static_cast<int>(cpu.ReadX(1))))));
  }
  if (name == "pthread_setaffinity_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    const size_t size = static_cast<size_t>(cpu.ReadX(1));
    const uint64_t mask = cpu.ReadX(2);
    if (size < kGuestCpuSetSize || !address_space_.IsReadable(mask, size)) {
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    }
    return finish(set_result(static_cast<uint64_t>(threads_->SetThreadAffinity(
        target, reinterpret_cast<const void *>(mask), size))));
  }
  if (name == "pthread_getaffinity_np") {
    GuestThread *target = threads_->FindByPthread(cpu.ReadX(0));
    if (target == nullptr)
      return finish(set_result(static_cast<uint64_t>(ESRCH)));
    const size_t size = static_cast<size_t>(cpu.ReadX(1));
    const uint64_t mask = cpu.ReadX(2);
    if (size < kGuestCpuSetSize || !address_space_.IsWritable(mask, size)) {
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    }
    return finish(set_result(static_cast<uint64_t>(threads_->GetThreadAffinity(
        target, reinterpret_cast<void *>(mask), size))));
  }
  if (name == "pthread_exit") {
    cpu.RequestThreadExit(cpu.ReadX(0));
    return finish(true);
  }
  if (name == "__pthread_cleanup_push") {
    return finish(set_result(static_cast<uint64_t>(threads_->PushCleanup(
        current_thread, cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2)))));
  }
  if (name == "__pthread_cleanup_pop") {
    return finish(set_result(static_cast<uint64_t>(threads_->PopCleanup(
        current_thread, cpu.ReadX(0), cpu.ReadX(1) != 0, cpu, error))));
  }
  if (name == "__errno") {
    return finish(set_result(threads_->ErrnoAddress(current_thread)));
  }
  if (name == "__clear_cache") {
    if (!address_space_.InvalidateCode(cpu.ReadX(0), cpu.ReadX(1), error)) {
      return finish(false);
    }
    return finish(set_result(0));
  }
  if (name == "__tls_get_addr") {
    uint64_t module_id = 0;
    uint64_t offset = 0;
    if (!address_space_.ReadU64(cpu.ReadX(0), &module_id) ||
        !address_space_.ReadU64(cpu.ReadX(0) + 8, &offset) ||
        module_id > UINT32_MAX) {
      return finish(set_result(0));
    }
    return finish(set_result(threads_->TlsGetAddr(
        current_thread, static_cast<uint32_t>(module_id), offset)));
  }
  if (name == "__tlsdesc_resolve") {
    auto descriptor = tlsdesc_entries_.find(cpu.ReadX(0));
    if (descriptor == tlsdesc_entries_.end() || current_thread == nullptr) {
      return finish(set_result(0));
    }
    const uint64_t address =
        threads_->TlsGetAddr(current_thread, descriptor->second.module_id,
                             descriptor->second.offset);
    return finish(set_result(address == 0 ? 0 : address - current_thread->tls().block));
  }
  if (name == "getauxval") {
    constexpr uint64_t kAtPagesz = 6;
    constexpr uint64_t kAtExecfn = 2;
    constexpr uint64_t kAtUid = 11;
    constexpr uint64_t kAtEuid = 12;
    constexpr uint64_t kAtGid = 13;
    constexpr uint64_t kAtEgid = 14;
    constexpr uint64_t kAtSecure = 23;
    const uint64_t key = cpu.ReadX(0);
    if (key == kAtPagesz) {
      return finish(set_result(syscalls_->guest_page_size()));
    }
    const uint32_t virtual_uid =
        process_virtual_uid_ != 0
            ? process_virtual_uid_
            : static_cast<uint32_t>(::getuid());
    const uint32_t virtual_gid =
        process_virtual_uid_ != 0
            ? process_virtual_uid_
            : static_cast<uint32_t>(::getgid());
    if (key == kAtUid || key == kAtEuid)
      return finish(set_result(virtual_uid));
    if (key == kAtGid || key == kAtEgid)
      return finish(set_result(virtual_gid));
    if (key == kAtSecure)
      return finish(set_result(0));
    if (key == kAtExecfn && !process_package_name_.empty()) {
      return finish(set_result(AllocateGuestString(process_package_name_, error)));
    }
    return finish(set_result(0));
  }
  if (name == "__system_property_get") {
    const std::string key = read_string(cpu.ReadX(0));
    uint64_t out = cpu.ReadX(1);
    const char *value = "";
    if (key == "ro.build.version.sdk")
      value = "37";
    if (key == "ro.build.version.release")
      value = "16";
    if (key == "ro.product.model")
      value = "sdk_gphone64_arm64";
    if (key == "ro.product.manufacturer")
      value = "Google";
    if (key == "ro.product.brand")
      value = "google";
    if (key == "ro.product.device")
      value = "emu64a";
#if defined(__x86_64__)
    if (key == "ro.product.cpu.abi")
      value = "x86_64";
#elif defined(__aarch64__)
    if (key == "ro.product.cpu.abi")
      value = "arm64-v8a";
#endif
    const size_t length = std::strlen(value);
    if (out != 0 && !address_space_.Write(out, value, length + 1)) {
      if (error != nullptr)
        *error = "nativevm: property output fault";
      return finish(false);
    }
    return finish(set_result(length));
  }
  if (name == "dlopen") {
    return finish(set_result(
        ResolveDlopen(cpu.ReadX(0), static_cast<int>(cpu.ReadX(1)))));
  }
  if (name == "dlsym") {
    return finish(set_result(ResolveDlsym(cpu.ReadX(0), cpu.ReadX(1))));
  }
  if (name == "dlclose") {
    return finish(set_result(
        static_cast<uint64_t>(ResolveDlclose(cpu.ReadX(0), cpu, error))));
  }
  if (name == "dl_iterate_phdr") {
    return finish(set_result(static_cast<uint64_t>(
        ResolveDlIterate(cpu.ReadX(0), cpu.ReadX(1), cpu, error))));
  }
  if (name == "dlerror") {
    const uint64_t error = dl_error_;
    dl_error_ = 0;
    return finish(set_result(error));
  }
  if (name == "dladdr") {
    const uint64_t address = cpu.ReadX(0);
    const uint64_t info = cpu.ReadX(1);
    uint64_t begin = 0;
    uint64_t end = 0;
    if (!ResolveGuestRam(address, &begin, &end))
      return finish(set_result(0));
    const ElfImage *owner = nullptr;
    for (const auto &module : modules_) {
      if (module->base() == begin) {
        owner = module.get();
        break;
      }
    }
    if (owner == nullptr)
      return finish(set_result(0));
    auto existing = path_strings_.find(begin);
    uint64_t path = existing == path_strings_.end() ? 0 : existing->second;
    if (path == 0) {
      path = AllocateGuestString(owner->guest_path(), error);
      if (path == 0)
        return finish(false);
      path_strings_[begin] = path;
    }
    if (!address_space_.WriteU64(info, path) ||
        !address_space_.WriteU64(info + 8, begin) ||
        !address_space_.WriteU64(info + 16, 0) ||
        !address_space_.WriteU64(info + 24, address)) {
      if (error != nullptr)
        *error = "nativevm: dladdr output fault";
      return finish(false);
    }
    return finish(set_result(1));
  }

    return true;
  }

  bool DispatchProcessFilesystem(bool *handled) {
    *handled = false;
    auto finish = [&](bool value) { *handled = true; return value; };
  auto wait_guest_child = [&](pid_t requested, int options, int *status,
                              uint32_t *guest_pid) {
    const bool group_wait = requested == 0 || requested < -1;
    const uint32_t requested_group =
        requested == 0 ? process_virtual_group_id_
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
      if (targets.empty()) return ECHILD;
      for (const auto &target : targets) {
        errno = 0;
        const pid_t result =
            ::waitpid(target.first, status, options | WNOHANG);
        if (result > 0) {
          const bool terminated =
              WIFEXITED(*status) || WIFSIGNALED(*status);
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
        if (result < 0 && errno != 0) return errno;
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
    const std::string path = read_string(cpu.ReadX(0));
    std::string host_path;
    bool virtual_directory = false;
    std::vector<std::string> virtual_names;
    if (path == "/proc/self/fd") {
      virtual_directory = true;
      virtual_names = {".", ".."};
      for (uint64_t fd : syscalls_->GuestFdNumbers()) {
        virtual_names.push_back(std::to_string(fd));
      }
    } else {
      const uint32_t virtual_pid =
          process_virtual_pid_ != 0
              ? process_virtual_pid_
              : static_cast<uint32_t>(::getpid());
      const std::vector<std::string> task_roots = {
          "/proc/self/task", "/proc/thread-self/task",
          "/proc/" + std::to_string(virtual_pid) + "/task"};
      for (const std::string& task_root : task_roots) {
        if (path == task_root) {
          virtual_directory = true;
          virtual_names = {".", ".."};
          std::vector<uint32_t> tids;
          for (GuestThread *task : threads_->SnapshotThreads()) {
            if (task != nullptr) tids.push_back(task->tid());
          }
          std::sort(tids.begin(), tids.end());
          for (uint32_t tid : tids) {
            virtual_names.push_back(std::to_string(tid));
          }
          break;
        }
        const std::string prefix = task_root + "/";
        if (path.rfind(prefix, 0) != 0) continue;
        char *end = nullptr;
        const unsigned long tid =
            std::strtoul(path.c_str() + prefix.size(), &end, 10);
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
    DIR *stream =
        virtual_directory ? nullptr : ::opendir(host_path.c_str());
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
    if (virtual_directory) state->virtual_names = std::move(virtual_names);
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
    return finish(dispatch_syscall(
        syscall_numbers::kPoll, arguments, true));
  }
  if (name == "ppoll") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kPpoll, arguments, true));
  }
  if (name == "select" || name == "pselect") {
    GuestSyscallResult selected = syscalls_->PSelect(
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), cpu.ReadX(4),
        name == "pselect", 0);
    return finish(selected.error != 0 ? set_syscall_error(selected.error)
                                      : set_result(selected.value));
  }
  if (name == "epoll_create" || name == "epoll_create1") {
    const int flags = name == "epoll_create1"
                          ? static_cast<int>(cpu.ReadX(0))
                          : 0;
    GuestSyscallDispatcher::Arguments arguments{
        static_cast<uint64_t>(flags), 0, 0, 0, 0, 0};
    return finish(dispatch_syscall(
        syscall_numbers::kEpollCreate1, arguments, true));
  }
  if (name == "eventfd" || name == "eventfd2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(dispatch_syscall(
        syscall_numbers::kEventFd2, arguments, true));
  }
  if (name == "timerfd_create") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(dispatch_syscall(
        syscall_numbers::kTimerFdCreate, arguments, true));
  }
  if (name == "timerfd_settime") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(
        syscall_numbers::kTimerFdSettime, arguments, true));
  }
  if (name == "timerfd_gettime") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), 0, 0, 0, 0};
    return finish(dispatch_syscall(
        syscall_numbers::kTimerFdGettime, arguments, true));
  }
  if (name == "signalfd" || name == "signalfd4") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(dispatch_syscall(
        syscall_numbers::kSignalFd4, arguments, true));
  }
  if (name == "epoll_ctl") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < 4; ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(dispatch_syscall(
        syscall_numbers::kEpollCtl, arguments, true));
  }
  if (name == "epoll_wait" || name == "epoll_pwait") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(dispatch_syscall(
        syscall_numbers::kEpollPwait, arguments, true));
  }
  if (name == "epoll_pwait2") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(dispatch_syscall(syscall_numbers::kEpollPwait2, arguments,
                                  true));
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
    const bool receive =
        name == "recv" || name == "recvfrom" || name == "recvmsg" ||
        name == "recvmmsg";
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
                 : message ? (receive ? syscall_numbers::kRecvmsg
                                      : syscall_numbers::kSendmsg)
                : (receive ? syscall_numbers::kRecvfrom
                           : syscall_numbers::kSendto);
    return finish(dispatch_syscall(number, arguments, true));
  }
  if (name == "accept" || name == "accept4" || name == "bind" ||
      name == "connect" ||
      name == "getsockname" || name == "listen") {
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
      process_virtual_parent_pid_ =
          process_virtual_pid_ != 0
              ? process_virtual_pid_
              : static_cast<uint32_t>(::getppid());
      process_virtual_pid_ = child_pid;
      syscalls_->SetProcessIdentity(process_virtual_pid_,
                                    process_virtual_parent_pid_,
                                    process_virtual_uid_,
                                    process_virtual_group_id_,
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
    const int wait_error =
        wait_guest_child(requested, static_cast<int>(cpu.ReadX(2)), &status,
                         &guest_result);
    if (wait_error != 0) return finish(set_syscall_error(wait_error));
    if (cpu.ReadX(1) != 0)
      address_space_.WriteU32(cpu.ReadX(1), status);
    return finish(set_result(static_cast<uint64_t>(guest_result)));
  }
  if (name == "wait") {
    int status = 0;
    uint32_t guest_result = 0;
    const int wait_error = wait_guest_child(-1, 0, &status, &guest_result);
    if (wait_error != 0) return finish(set_syscall_error(wait_error));
    if (cpu.ReadX(0) != 0)
      address_space_.WriteU32(cpu.ReadX(0), status);
    return finish(set_result(static_cast<uint64_t>(guest_result)));
  }
  if (name == "execv") {
    return finish(set_negative_result(ENOSYS));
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
    const uint32_t uid =
        process_virtual_uid_ != 0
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
      return finish(set_result(static_cast<uint64_t>(static_cast<int64_t>(result))));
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

};

GuestNativeRuntime::GuestNativeRuntime()
    : threads_(std::make_unique<GuestThreadManager>(
          address_space_,
          [this](uint64_t token, A64Cpu &cpu, std::string *error) {
            return HandleExternal(token, cpu, error);
          },
          [this](A64Cpu &cpu, std::string *error) {
            return HandleGuestSyscall(cpu, error);
          })) {
#if defined(__aarch64__)
  SetA64BlockCacheEnabled(true);
#endif
  signals_ = std::make_unique<GuestSignalDispatcher>(address_space_, *threads_);
  signals_->SetProcessIdentity(process_virtual_pid_);
  threads_->SetBoundaryCheck([this](A64Cpu &cpu, std::string *error) {
    return signals_->CheckPending(cpu, error);
  });
  threads_->SetFaultHandler(
      [this](A64FaultKind kind, A64Cpu &cpu, std::string *error) {
        return signals_->HandleFault(kind, cpu, error);
      });
  syscalls_ =
      std::make_unique<GuestSyscallDispatcher>(address_space_, *threads_, 4096);
  syscalls_->SetSignalDispatcher(signals_.get());
  environment_ = {
      {"PATH", "/system/bin"},
      {"ANDROID_ROOT", "/system"},
      {"ANDROID_DATA", "/data"},
  };
  threads_->SetExitCallback(
      [this](GuestThread &thread, A64Cpu &cpu, std::string *error) {
        return RunThreadKeyDestructors(thread, cpu, error);
      });
  const char *symbols[] = {
      "__cxa_finalize",
      "__cxa_atexit",
      "__register_atfork",
      "dlopen",
      "dlsym",
      "dlclose",
      "dlerror",
      "dladdr",
      "dl_iterate_phdr",
      "__android_log_print",
      "__android_log_write",
      "__android_log_vprint",
      "__android_log_assert",
      "__android_log_buf_print",
      "__stack_chk_fail",
      "fopen",
      "fgets",
      "strtol",
      "fclose",
      "getpid",
      "fread",
      "__fread_chk",
      "__sF",
      "memset",
      "strlen",
      "memcpy",
      "strcmp",
      "fwrite",
      "vfprintf",
      "fputc",
      "fileno",
      "asprintf",
      "vasprintf",
      "android_set_abort_message",
      "openlog",
      "syslog",
      "closelog",
      "abort",
      "malloc",
      "free",
      "posix_memalign",
      "realloc",
      "memcmp",
      "memmove",
      "memchr",
      "snprintf",
      "vsnprintf",
      "sprintf",
      "vsprintf",
      "__snprintf_chk",
      "__vsnprintf_chk",
      "__sprintf_chk",
      "__vsprintf_chk",
      "read",
      "write",
      "readv",
      "writev",
      "open",
      "__read_chk",
      "__open_2",
      "openat2",
      "openat",
      "close",
      "lseek",
      "__clear_cache",
      "pread",
      "pwrite",
      "preadv",
      "pwritev",
      "preadv2",
      "pwritev2",
      "fstat",
      "stat",
      "lstat",
      "lstat64",
      "fstatat",
      "mkdir",
      "mknod",
      "mknodat",
      "remove",
      "ferror",
      "fseek",
      "ftell",
      "rewind",
      "fscanf",
      "mmap",
      "mmap64",
      "munmap",
      "mprotect",
      "msync",
      "fcntl",
      "dup",
      "dup2",
      "ioctl",
      "select",
      "pipe",
      "pipe2",
      "socket",
      "socketpair",
      "shutdown",
      "clock_gettime",
      "clock_getres",
      "clock_nanosleep",
      "gettimeofday",
      "nanosleep",
      "sleep",
      "getrandom",
      "crc32",
      "get_crc_table",
      "inflate",
      "inflateEnd",
      "inflateInit2_",
      "ftruncate",
      "access",
      "faccessat",
      "faccessat2",
      "readlinkat",
      "mkdirat",
      "unlinkat",
      "unlink",
      "getcwd",
      "__getcwd_chk",
      "__FD_CLR_chk",
      "__FD_ISSET_chk",
      "__FD_SET_chk",
      "__ctype_get_mb_cur_max",
      "ALooper_acquire",
      "ALooper_addFd",
      "ALooper_prepare",
      "ALooper_release",
      "ALooper_removeFd",
      "android_fdsan_exchange_owner_tag",
      "getpagesize",
      "uname",
      "getppid",
      "getuid",
      "geteuid",
      "getgid",
      "getegid",
      "prctl",
      "ptrace",
      "getresuid",
      "getresgid",
      "getgroups",
      "getsid",
      "getpgid",
      "getpgrp",
      "setpgid",
      "wait",
      "sched_getaffinity",
      "sched_setaffinity",
      "getcpu",
      "__sched_cpucount",
      "__readlink_chk",
      "sysinfo",
      "time",
      "localtime",
      "strftime",
      "strtok",
      "strdup",
      "strerror",
      "strcasestr",
      "setjmp",
      "_ctype_",
      "inotify_init",
      "inotify_add_watch",
      "inotify_rm_watch",
      "random",
      "rand",
      "arc4random",
      "arc4random_uniform",
      "arc4random_buf",
      "srandom",
      "usleep",
      "sincos",
      "sincosf",
      "sysconf",
      "sched_yield",
      "pthread_mutex_init",
      "pthread_mutex_destroy",
      "pthread_mutex_lock",
      "pthread_mutex_trylock",
      "pthread_mutex_timedlock",
      "pthread_mutex_timedlock_monotonic_np",
      "pthread_mutex_clocklock",
      "pthread_mutex_unlock",
      "pthread_mutexattr_init",
      "pthread_mutexattr_destroy",
      "pthread_mutexattr_gettype",
      "pthread_mutexattr_settype",
      "pthread_mutexattr_getpshared",
      "pthread_mutexattr_setpshared",
      "pthread_mutexattr_getprotocol",
      "pthread_mutexattr_setprotocol",
      "pthread_attr_init",
      "pthread_attr_destroy",
      "pthread_attr_getdetachstate",
      "pthread_attr_setdetachstate",
      "pthread_attr_getstacksize",
      "pthread_attr_setstacksize",
      "pthread_attr_getstack",
      "pthread_attr_setstack",
      "pthread_attr_getguardsize",
      "pthread_attr_setguardsize",
      "pthread_attr_getschedpolicy",
      "pthread_attr_setschedpolicy",
      "pthread_attr_getschedparam",
      "pthread_attr_setschedparam",
      "pthread_attr_getinheritsched",
      "pthread_attr_setinheritsched",
      "pthread_attr_getscope",
      "pthread_attr_setscope",
      "pthread_cond_init",
      "pthread_cond_destroy",
      "pthread_condattr_init",
      "pthread_condattr_destroy",
      "pthread_condattr_getclock",
      "pthread_condattr_setclock",
      "pthread_condattr_getpshared",
      "pthread_condattr_setpshared",
      "pthread_cond_wait",
      "pthread_cond_timedwait",
      "pthread_cond_timedwait_monotonic_np",
      "pthread_cond_clockwait",
      "pthread_cond_signal",
      "pthread_cond_broadcast",
      "pthread_rwlock_init",
      "pthread_rwlock_destroy",
      "pthread_rwlock_rdlock",
      "pthread_rwlock_tryrdlock",
      "pthread_rwlock_timedrdlock",
      "pthread_rwlock_timedrdlock_monotonic_np",
      "pthread_rwlock_clockrdlock",
      "pthread_rwlock_wrlock",
      "pthread_rwlock_trywrlock",
      "pthread_rwlock_timedwrlock",
      "pthread_rwlock_timedwrlock_monotonic_np",
      "pthread_rwlock_clockwrlock",
      "pthread_rwlock_unlock",
      "pthread_barrier_init",
      "pthread_rwlockattr_init",
      "pthread_rwlockattr_destroy",
      "pthread_rwlockattr_getpshared",
      "pthread_rwlockattr_setpshared",
      "pthread_rwlockattr_getkind_np",
      "pthread_rwlockattr_setkind_np",
      "pthread_barrier_destroy",
      "pthread_barrier_wait",
      "pthread_barrierattr_init",
      "pthread_barrierattr_destroy",
      "pthread_barrierattr_getpshared",
      "pthread_barrierattr_setpshared",
      "pthread_spin_init",
      "pthread_spin_destroy",
      "pthread_spin_lock",
      "pthread_spin_trylock",
      "pthread_spin_unlock",
      "calloc",
      "pthread_getspecific",
      "pthread_once",
      "pthread_setspecific",
      "pthread_key_delete",
      "pthread_key_create",
      "getauxval",
      "__system_property_get",
      "AndroidBitmap_getInfo",
      "AndroidBitmap_lockPixels",
      "AndroidBitmap_unlockPixels",
      "strncmp",
      "getenv",
      "setenv",
      "unsetenv",
      "clearenv",
      "memfd_create",
      "fprintf",
      "fflush",
      "pthread_create",
      "pthread_join",
      "pthread_detach",
      "pthread_self",
      "pthread_equal",
      "pthread_exit",
      "__errno",
      "syscall",
      "signal",
      "sigaction",
      "sigprocmask",
      "pthread_sigmask",
      "raise",
      "kill",
      "tgkill",
      "pthread_kill",
      "sigpending",
      "sigsuspend",
      "sigwait",
      "sigwaitinfo",
      "sigtimedwait",
      "sigaltstack",
      "sigemptyset",
      "sigfillset",
      "sigaddset",
      "sigdelset",
      "sigismember",
      "sigreturn",
      "__restore_rt",
      "alarm",
      "setitimer",
      "getitimer",
      "__tls_get_addr",
      "__tlsdesc_resolve",
      "pthread_getattr_np",
      "pthread_gettid_np",
      "pthread_setname_np",
      "pthread_getname_np",
      "pthread_setschedparam",
      "pthread_getschedparam",
      "pthread_setschedprio",
      "pthread_setaffinity_np",
      "pthread_getaffinity_np",
      "__pthread_cleanup_push",
      "__pthread_cleanup_pop",
      "__futex_wait",
      "__futex_wait_ex",
      "__futex_wake",
      "__futex_wake_ex",
      "__futex_requeue",
  };
  uint64_t token = kExternalThunkBase + 1;
  for (const char *symbol : symbols) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  }
  VisitGuestMathSymbols([&](const std::string &symbol) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  });
  VisitGuestStringSymbols([&](const std::string &symbol) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  });
  const char *compatibility_symbols[] = {
      "ASharedMemory_create", "ASharedMemory_getSize",
      "ASharedMemory_setProt",
      "__assert2",    "__memcpy_chk",
      "__memset_chk", "__readlinkat_chk",
      "__strcat_chk", "__strcpy_chk",
      "__strncat_chk",
      "__strncpy_chk2",
      "__write_chk",  "_exit",
      "exit",         "accept",       "accept4",
      "bind",         "bsearch",
      "cbrt",         "closedir",
      "connect",      "dprintf",
      "epoll_create", "epoll_create1",
      "epoll_ctl",    "epoll_wait",
      "epoll_pwait",  "epoll_pwait2", "eventfd",      "eventfd2",
      "pselect",      "timerfd_create",
      "timerfd_settime", "timerfd_gettime",
      "signalfd",     "signalfd4",
      "execv",        "exp",
      "fork",         "fputs",
      "fdopen",       "fchown",
      "puts",
      "freelocale",   "frexp",
      "getaddrinfo",  "getc",
      "getpeername",  "getrlimit",
      "getsockname",  "getsockopt",
      "gettid",       "getxattr",
      "gmtime_r",     "inet_ntop",
      "inet_pton",    "isdigit_l",
      "islower_l",    "isupper_l",
      "iswlower_l",   "isxdigit_l",
      "ldexp",        "listen",
      "localtime_r",  "log",
      "madvise",      "mbrlen",
      "mbrtowc",      "mbsnrtowcs",
      "mbsrtowcs",    "mbtowc",
      "memalign",     "mktime",
      "newlocale",    "opendir",
      "pclose",       "perror",
      "poll",         "ppoll",        "popen",
      "qsort",        "chmod",        "chown",
      "lchown",       "readdir",
      "realpath",     "recv",
      "recvfrom",     "recvmsg",      "recvmmsg",
      "send",         "sendmmsg",
      "sendto",       "readlink",
      "setfsgid",     "setfsuid",     "setgid",
      "setgroups",    "setpriority",  "setregid",
      "setresgid",    "setresuid",    "setreuid",
      "setsockopt",   "setuid",
      "sscanf",       "statfs",
      "statvfs",      "strerror_r",
      "strftime_l",   "strtod",
      "strtof",       "strtold",
      "strtold_l",    "strtoll_l",
      "strtoull_l",   "swprintf",
      "timegm",       "ungetc",
      "uselocale",    "vsscanf",
      "waitpid",      "wcrtomb",
      "wcslen",       "wcsnrtombs",
      "wcstod",       "wcstof",
      "wcstol",       "wcstold",
      "wcstoll",      "wcstoul",
      "wcstoull",     "wmemchr",
      "wmemcmp",      "wmemcpy",
      "wmemmove",     "wmemset",
      "__cxa_thread_atexit_impl", "btowc", "chdir", "fchmod",
      "copy_file_range",
      "fchmodat", "fchmodat2", "fchownat", "fdopendir", "fputwc", "fseeko",
      "ftello",
      "fstatfs", "fstatfs64",
      "fsync", "fdatasync", "futimens", "futimes", "futimesat", "sync",
      "fallocate", "posix_fallocate", "posix_fadvise", "readahead",
      "close_range",
      "getwc", "isatty", "iswalpha_l", "iswblank_l", "iswcntrl_l",
      "iswdigit_l", "iswprint_l", "iswpunct_l", "iswspace_l",
      "iswupper_l", "iswxdigit_l", "link", "linkat", "localeconv", "pathconf",
      "rename", "sendfile", "setlocale", "strcoll_l", "strtoll",
      "strtoul", "strtoull", "strxfrm_l", "symlink", "symlinkat", "towlower_l",
      "towupper_l", "truncate", "umask", "ungetwc", "utimensat", "wcscoll_l",
      "wcsxfrm_l", "wctob",
  };
  for (const char *symbol : compatibility_symbols) {
    external_symbols_[symbol] = token;
    external_names_[token] = symbol;
    ++token;
  }
  std::string environment_error;
  if (!RebuildGuestEnvironment(&environment_error)) {
    std::fprintf(stderr, "nativevm: %s\n", environment_error.c_str());
  }
}

void GuestNativeRuntime::SetProcessIdentity(
    std::string package_name, std::string data_root, uint32_t process_pid,
    uint32_t parent_process_pid, uint32_t process_uid,
    GuestChildPidAllocator child_pid_allocator,
    void* child_pid_allocator_ctx) {
  process_package_name_ = std::move(package_name);
  process_data_root_ = std::move(data_root);
  process_virtual_pid_ = process_pid;
  process_virtual_parent_pid_ = parent_process_pid;
  process_virtual_uid_ = process_uid;
  process_virtual_group_id_ =
      process_virtual_pid_ != 0 ? process_virtual_pid_
                                : static_cast<uint32_t>(::getpgrp());
  process_virtual_session_id_ =
      process_virtual_pid_ != 0 ? process_virtual_pid_
                                : static_cast<uint32_t>(::getsid(0));
  {
    std::lock_guard<std::mutex> lock(process_children_mutex_);
    guest_to_host_child_pid_.clear();
    host_to_guest_child_pid_.clear();
    guest_child_process_group_.clear();
    guest_child_session_id_.clear();
  }
  child_pid_allocator_ = child_pid_allocator;
  child_pid_allocator_ctx_ = child_pid_allocator_ctx;
  if (syscalls_ != nullptr) {
    syscalls_->SetPathMapping(process_package_name_, process_data_root_);
    syscalls_->SetProcessIdentity(process_virtual_pid_,
                                  process_virtual_parent_pid_,
                                  process_virtual_uid_,
                                  process_virtual_group_id_,
                                  process_virtual_session_id_);
    if (signals_ != nullptr) {
      signals_->SetProcessIdentity(process_virtual_pid_);
    }
  }
}

GuestNativeRuntime::~GuestNativeRuntime() {
  // Workers capture signal/syscall seams owned by this runtime. Join them while
  // every dependency is still alive; reverse member destruction would otherwise
  // tear down those seams before the worker carriers stop.
  threads_.reset();
}

bool GuestNativeRuntime::RebuildGuestEnvironment(std::string *error) {
  std::vector<std::pair<std::string, std::string>> entries;
  {
    std::lock_guard<std::mutex> lock(environment_mutex_);
    for (const auto &entry : environment_) {
      entries.push_back(entry);
    }
  }
  constexpr uint64_t kStorageSize = 0x4000;
  constexpr uint64_t kVectorOffset = 0x2000;
  if (guest_environ_storage_ == 0) {
    void *storage = address_space_.Reserve(kStorageSize, PROT_READ | PROT_WRITE,
                                           "guest-environ", error);
    if (storage == nullptr)
      return false;
    guest_environ_storage_ = reinterpret_cast<uint64_t>(storage);
  }
  std::vector<uint64_t> pointers;
  pointers.reserve(entries.size());
  for (const auto &entry : entries) {
    const uint64_t string_address =
        AllocateGuestString(entry.first + "=" + entry.second, error);
    if (string_address == 0)
      return false;
    pointers.push_back(string_address);
  }
  if (pointers.size() >= kVectorOffset / sizeof(uint64_t)) {
    if (error != nullptr)
      *error = "nativevm: Guest environment overflow";
    return false;
  }
  const uint64_t vector_address = guest_environ_storage_ + kVectorOffset;
  for (size_t index = 0; index < pointers.size(); ++index) {
    address_space_.WriteU64(vector_address + index * sizeof(uint64_t),
                            pointers[index]);
  }
  address_space_.WriteU64(vector_address + pointers.size() * sizeof(uint64_t),
                          0);
  address_space_.WriteU64(guest_environ_storage_, vector_address);
  external_symbols_["environ"] = guest_environ_storage_;
  external_symbols_["__environ"] = guest_environ_storage_;
  return true;
}

uint64_t GuestNativeRuntime::AllocateGuest(size_t size, size_t alignment,
                                           std::string *error) {
  if (size == 0)
    size = 1;
  if (alignment < 16)
    alignment = 16;
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (alignment > page_size || (alignment & (alignment - 1)) != 0) {
    alignment = page_size;
  }
  const size_t mapped_size =
      static_cast<size_t>((size + page_size - 1) & ~(page_size - 1));
  void *allocation =
      address_space_.Reserve(mapped_size, PROT_READ | PROT_WRITE, "guest-heap",
                             error, GuestMemoryKind::kHeap);
  if (allocation == nullptr)
    return 0;
  const uint64_t address = reinterpret_cast<uint64_t>(allocation);
  {
    std::lock_guard<std::mutex> lock(allocation_mutex_);
    allocations_[address] = mapped_size;
  }
  return address;
}

void GuestNativeRuntime::ReleaseGuestAllocation(uint64_t address) {
  size_t size = 0;
  {
    std::lock_guard<std::mutex> lock(allocation_mutex_);
    auto allocation = allocations_.find(address);
    if (allocation == allocations_.end())
      return;
    size = allocation->second;
    allocations_.erase(allocation);
  }
  std::string ignored;
  address_space_.Unmap(address, size, &ignored);
}

uint64_t GuestNativeRuntime::AllocateGuestString(const std::string &value,
                                                 std::string *error) {
  uint64_t address = AllocateGuest(value.size() + 1, 8, error);
  if (address == 0)
    return 0;
  if (!address_space_.Write(address, value.c_str(), value.size() + 1)) {
    if (error != nullptr)
      *error = "nativevm: failed to write guest string";
    return 0;
  }
  return address;
}

bool GuestNativeRuntime::ResolveGuestRam(uint64_t address, uint64_t *begin,
                                         uint64_t *end) const {
  for (const auto &module : modules_) {
    const uint64_t module_begin = module->base();
    const uint64_t module_end = module_begin + module->mapped_size();
    if (address >= module_begin && address < module_end) {
      if (begin != nullptr)
        *begin = module_begin;
      if (end != nullptr)
        *end = module_end;
      return true;
    }
  }
  return false;
}

uint64_t GuestNativeRuntime::GuestCStringLength(uint64_t address) const {
  uint64_t length = 0;
  uint8_t value = 0;
  while (length < (1u << 20) &&
         address_space_.ReadU8(address + length, &value) && value != 0) {
    ++length;
  }
  return length;
}

NativeLoadResult GuestNativeRuntime::Load(const std::vector<uint8_t> &elf,
                                          const std::string &guest_path,
                                          bool run_initializers,
                                          bool exported_initializers_only,
                                          bool allow_unresolved_symbols) {
  NativeLoadResult result;
  std::string error;
  if (next_module_generation_ == 0) {
    result.error = "nativevm: module generation exhausted";
    return result;
  }
  const uint32_t generation = next_module_generation_;
#if defined(__ANDROID__)
  if (external_symbols_.find("_ctype_") == external_symbols_.end()) {
    constexpr size_t kCTypeTableSize = 384;
    const uint64_t table = AllocateGuest(kCTypeTableSize + 8, 8, &error);
    if (table == 0 ||
        !address_space_.Write(table, _ctype_ - 128, kCTypeTableSize)) {
      if (table != 0)
        ReleaseGuestAllocation(table);
      result.error = "nativevm: cannot initialize Guest _ctype_";
      return result;
    }
    const uint64_t pointer = table + kCTypeTableSize;
    if (!address_space_.WriteU64(pointer, table + 128)) {
      ReleaseGuestAllocation(table);
      result.error = "nativevm: cannot publish Guest _ctype_";
      return result;
    }
    external_symbols_["_ctype_"] = pointer;
  }
#endif
  if (external_symbols_.find("__stack_chk_guard") == external_symbols_.end()) {
    const uint64_t guard_address = AllocateGuest(8, 8, &error);
    if (guard_address == 0) {
      result.error = "nativevm: cannot allocate __stack_chk_guard: " + error;
      return result;
    }
    std::random_device entropy;
    const uint64_t guard = (static_cast<uint64_t>(entropy()) << 32) ^ entropy();
    if (guard == 0 || !address_space_.WriteU64(guard_address, guard)) {
      ReleaseGuestAllocation(guard_address);
      result.error = "nativevm: cannot initialize __stack_chk_guard";
      return result;
    }
    external_symbols_["__stack_chk_guard"] = guard_address;
  }
  std::map<std::string, uint64_t> external = external_symbols_;
  std::set<std::string> external_ifuncs;
  for (const auto &entry : exports_) {
    external[entry.first] = entry.second.address;
    if (entry.second.is_ifunc)
      external_ifuncs.insert(entry.first);
  }
  std::unique_ptr<ElfImage> image = ElfImage::Load(
      address_space_, elf, guest_path, external, generation, &error,
      external_ifuncs, [this](uint64_t size, uint64_t alignment) {
        return threads_->ReserveTlsOffset(size, alignment);
      },
      allow_unresolved_symbols);
  if (image == nullptr) {
    result.error = std::move(error);
    return result;
  }
  if (!EnsureMainThread(&error)) {
    result.error = std::move(error);
    return result;
  }
  if (image->tls_segment().memsz != 0 &&
      !threads_->RegisterTlsModule(
          image->generation(), image->tls_offset(),
          image->load_bias() + image->tls_segment().vaddr,
          image->tls_segment().filesz, image->tls_segment().memsz, &error)) {
    result.error = std::move(error);
    return result;
  }
  if (!ResolveIfuncs(*image, &error)) {
    result.error = std::move(error);
    return result;
  }
  if (!ResolveTlsdesc(*image, &error)) {
    result.error = std::move(error);
    return result;
  }
  result.module_base = image->base();
  result.module_generation = image->generation();
  if (run_initializers) {
    std::vector<uint64_t> exported_addresses;
    if (exported_initializers_only) {
      for (const auto &symbol : image->symbols()) {
        exported_addresses.push_back(symbol.second.address);
      }
    }
    for (uint64_t initializer : image->initializers()) {
      if (exported_initializers_only &&
          std::find(exported_addresses.begin(), exported_addresses.end(),
                    initializer) == exported_addresses.end()) {
        continue;
      }
      NativeCallResult init = CallInternal(initializer, {});
      result.initializer_steps += init.steps;
      if (!init.ok) {
        result.error = "nativevm: initializer failed: " + init.error;
        return result;
      }
    }
  }
  for (const auto &symbol : image->symbols()) {
    exports_[symbol.first] = symbol.second;
  }
  dl_global_modules_.insert(image->base());
  modules_.push_back(std::move(image));
  next_module_generation_ =
      generation == std::numeric_limits<uint32_t>::max() ? 0 : generation + 1;
  result.ok = true;
  return result;
}

NativeLoadResult GuestNativeRuntime::LoadWithDependencies(
    const std::vector<uint8_t> &elf, const std::string &guest_path,
    GuestLibraryResolver resolver, bool run_initializers) {
  NativeLoadResult result;
  if (!resolver) {
    result.error = "nativevm: null Guest dependency resolver";
    return result;
  }
  std::map<std::string, int> discovery_states;
  std::map<std::string, std::vector<uint8_t>> graph;
  std::vector<std::string> load_order;
  std::set<std::string> dependencies;
  std::vector<std::string> chain;
  auto find_loaded = [&](const std::string &name) {
    return std::find_if(modules_.begin(), modules_.end(),
                        [&](const auto &module) {
                          return GuestPathMatches(module->guest_path(), name) ||
                                 module->soname() == name;
                        });
  };
  std::function<bool(const std::string &, const std::vector<uint8_t> &,
                     std::string *)>
      discover_node;
  discover_node = [&](const std::string &path,
                      const std::vector<uint8_t> &bytes, std::string *error) {
    if (chain.size() >= 64) {
      *error = "nativevm: Guest dependency depth exceeds 64 at " + path;
      return false;
    }
    const auto state = discovery_states.find(path);
    if (state != discovery_states.end() && state->second >= 1) return true;
    discovery_states[path] = 1;
    chain.push_back(path);
    std::vector<std::string> needed;
    std::string dependency_error;
    if (!ElfImage::ReadDependencies(bytes, &needed, &dependency_error)) {
      chain.pop_back();
      *error = "nativevm: cannot inspect dependencies for " + path + ": " +
               dependency_error;
      return false;
    }
    for (const std::string &dependency : needed) {
      dependencies.insert(dependency);
      if (IsPlatformLibraryDependency(dependency) ||
          find_loaded(dependency) != modules_.end()) {
        continue;
      }
      const auto dependency_state = discovery_states.find(dependency);
      if (dependency_state != discovery_states.end() &&
          dependency_state->second >= 1) {
        continue;
      }
      std::vector<uint8_t> dependency_bytes;
      if (!resolver(dependency, &dependency_bytes, &dependency_error) ||
          dependency_bytes.empty()) {
        chain.pop_back();
        *error = "nativevm: missing DT_NEEDED " + dependency +
                 " required by " + path +
                 (dependency_error.empty() ? std::string()
                                           : ": " + dependency_error);
        return false;
      }
      if (!discover_node(dependency, dependency_bytes, error)) {
        chain.pop_back();
        *error = "nativevm: dependency chain " + path + " -> " + dependency +
                 ": " + *error;
        return false;
      }
    }
    chain.pop_back();
    discovery_states[path] = 2;
    if (graph.find(path) == graph.end()) {
      graph.emplace(path, bytes);
      load_order.push_back(path);
    }
    return true;
  };
  std::string graph_error;
  if (!discover_node(guest_path, elf, &graph_error)) {
    result.error = std::move(graph_error);
    return result;
  }

  std::vector<ElfImage *> loaded_images;
  for (const std::string &path : load_order) {
    const auto existing = find_loaded(path);
    if (existing != modules_.end()) {
      loaded_images.push_back(existing->get());
      continue;
    }
    NativeLoadResult image_result =
        Load(graph[path], path, false, false, true);
    if (!image_result.ok) {
      result.error =
          "nativevm: load of " + path + " failed: " + image_result.error;
      return result;
    }
    const auto loaded = find_loaded(path);
    if (loaded == modules_.end()) {
      result.error =
          "nativevm: loaded image missing from module graph: " + path;
      return result;
    }
    loaded_images.push_back(loaded->get());
  }

  std::map<std::string, uint64_t> relocation_symbols = external_symbols_;
  for (const auto &entry : exports_) {
    relocation_symbols[entry.first] = entry.second.address;
  }
  for (ElfImage *image : loaded_images) {
    std::string relocation_error;
    if (!image->ResolvePendingRelocations(address_space_,
                                          relocation_symbols,
                                          &relocation_error)) {
      result.error = "nativevm: cyclic relocation failed for " +
                     image->guest_path() + ": " + relocation_error;
      return result;
    }
  }

  if (run_initializers) {
    for (ElfImage *image : loaded_images) {
      for (uint64_t initializer : image->initializers()) {
        NativeCallResult init = CallInternal(initializer, {});
        result.initializer_steps += init.steps;
        if (!init.ok) {
          result.error = "nativevm: initializer failed in " +
                         image->guest_path() + ": " + init.error;
          return result;
        }
      }
    }
  }

  const auto root = find_loaded(guest_path);
  if (root == modules_.end()) {
    result.error =
        "nativevm: root module missing after dependency load: " + guest_path;
    return result;
  }
  result.module_base = (*root)->base();
  result.module_generation = (*root)->generation();
  result.dependencies.assign(dependencies.begin(), dependencies.end());
  result.ok = true;
  return result;
}

bool GuestNativeRuntime::PrepareJniShell(std::string *error) {
  if (guest_java_vm_ != 0)
    return true;
  if (!EnsureMainThread(error))
    return false;
  const uint64_t java_vm_table = AllocateGuest(64, 8, error);
  const uint64_t java_vm = AllocateGuest(8, 8, error);
  const uint64_t jni_env = main_thread_->jni_env();
  if (java_vm_table == 0 || java_vm == 0 || jni_env == 0)
    return false;
  constexpr uint64_t kGetEnvOffset = 0x30;
  const uint64_t get_env_token = kExternalThunkBase + 0x10000;
  external_names_[get_env_token] = "jni:GetEnv";
  if (!address_space_.WriteU64(java_vm, java_vm_table) ||
      !address_space_.WriteU64(java_vm_table + kGetEnvOffset, get_env_token)) {
    if (error != nullptr)
      *error = "nativevm: failed to build guest JavaVM table";
    return false;
  }
  guest_java_vm_ = java_vm;
  guest_jni_env_ = jni_env;
  return true;
}

NativeCallResult GuestNativeRuntime::CallJniOnLoad() {
  NativeCallResult result;
  if (guest_java_vm_ == 0) {
    result.error = "nativevm: guest JavaVM shell not prepared";
    return result;
  }
  return CallExport("JNI_OnLoad", {guest_java_vm_, 0});
}

uint64_t
GuestNativeRuntime::RegisterExternalThunk(const std::string &logical_name) {
  const uint64_t token = next_external_token_++;
  external_names_[token] = logical_name;
  return token;
}

bool GuestNativeRuntime::FindExternalSymbol(const std::string &name,
                                            uint64_t *token) const {
  if (token == nullptr)
    return false;
  for (const auto &entry : external_symbols_) {
    if (entry.first == name) {
      *token = entry.second;
      return true;
    }
  }
  for (const auto &entry : external_names_) {
    if (entry.second == name) {
      *token = entry.first;
      return true;
    }
  }
  return false;
}

bool GuestNativeRuntime::ExternalNameForToken(uint64_t token,
                                              std::string *name) const {
  auto found = external_names_.find(token);
  if (found == external_names_.end() || name == nullptr) return false;
  *name = found->second;
  return true;
}

bool GuestNativeRuntime::BindJavaThreadPeer(uint64_t pthread_identity,
                                            uint64_t peer, std::string *error) {
  GuestThread *thread = threads_->FindByPthread(pthread_identity);
  if (thread == nullptr) {
    if (error != nullptr)
      *error = "nativevm: unknown Guest pthread identity";
    return false;
  }
  thread->SetJavaThreadPeer(peer);
  return true;
}

uint64_t
GuestNativeRuntime::FindJavaThreadPeer(uint64_t pthread_identity) const {
  GuestThread *thread = threads_->FindByPthread(pthread_identity);
  return thread == nullptr ? 0 : thread->java_thread_peer();
}

uint64_t GuestNativeRuntime::CurrentGuestJniEnv() const {
  const GuestThread *thread = threads_->Current();
  if (thread == nullptr) return guest_jni_env_;
  return thread->jni_attached() ? thread->jni_env() : 0;
}

uint64_t GuestNativeRuntime::AttachCurrentGuestThread() {
  GuestThread *thread = threads_->Current();
  if (thread == nullptr) return guest_jni_env_;
  thread->SetJniEnv(guest_jni_env_);
  thread->SetJniAttached(true);
  return guest_jni_env_;
}

int GuestNativeRuntime::DetachCurrentGuestThread() {
  GuestThread *thread = threads_->Current();
  if (thread == nullptr) return -2;
  thread->SetJniAttached(false);
  return 0;
}

bool GuestNativeRuntime::CurrentGuestThreadAttached() const {
  const GuestThread *thread = threads_->Current();
  return thread == nullptr || thread->jni_attached();
}

std::vector<uint64_t> GuestNativeRuntime::DlopenModuleScope(
    uint64_t root_base) const {
  std::vector<uint64_t> scope;
  std::set<uint64_t> visited;
  std::deque<uint64_t> pending;
  if (root_base != 0) pending.push_back(root_base);
  while (!pending.empty()) {
    const uint64_t base = pending.front();
    pending.pop_front();
    if (!visited.insert(base).second) continue;
    const auto module = std::find_if(
        modules_.begin(), modules_.end(),
        [&](const auto &candidate) { return candidate->base() == base; });
    if (module == modules_.end()) continue;
    scope.push_back(base);
    for (const std::string &needed : (*module)->needed()) {
      if (IsPlatformLibraryDependency(needed)) continue;
      const auto dependency =
          std::find_if(modules_.begin(), modules_.end(),
                       [&](const auto &candidate) {
                         return candidate->soname() == needed ||
                                GuestPathMatches(candidate->guest_path(), needed);
                       });
      if (dependency != modules_.end()) {
        pending.push_back((*dependency)->base());
      }
    }
  }
  return scope;
}

uint64_t GuestNativeRuntime::ResolveDlopen(uint64_t path_address, int flags) {
  constexpr int kRtldGlobal = 0x100;
  dl_error_ = 0;
  const std::string path = path_address == 0 ? std::string() : [&] {
    const uint64_t length = GuestCStringLength(path_address);
    std::string value(length, '\0');
    if (length != 0) {
      address_space_.Read(path_address, value.data(), length);
    }
    return value;
  }();
  if (path.empty())
    return 1;
  auto existing_handle = dl_handles_.find(path);
  if (existing_handle != dl_handles_.end()) {
    dl_handle_refs_[existing_handle->second]++;
    if ((flags & kRtldGlobal) != 0) {
      auto module = dl_handle_modules_.find(existing_handle->second);
      if (module != dl_handle_modules_.end()) {
        for (uint64_t base : DlopenModuleScope(module->second)) {
          dl_global_modules_.insert(base);
        }
      }
    }
    return existing_handle->second;
  }
  if (IsPlatformLibraryDependency(path)) {
    const uint64_t handle = next_dl_handle_++;
    dl_handles_[path] = handle;
    dl_handle_refs_[handle] = 1;
    dl_platform_handles_.insert(handle);
    return handle;
  }
  std::set<uint64_t> bases_before_load;
  for (const auto &module : modules_) bases_before_load.insert(module->base());
  bool loaded_by_dlopen = false;
  auto loaded =
      std::find_if(modules_.begin(), modules_.end(), [&](const auto &module) {
        const std::string &candidate = module->guest_path();
        return module->soname() == path || candidate == path ||
               (candidate.size() > path.size() &&
                candidate.compare(candidate.size() - path.size(), path.size(),
                                  path) == 0 &&
                candidate[candidate.size() - path.size() - 1] == '/');
      });
  if (loaded == modules_.end()) {
    if (guest_library_resolver_) {
      std::vector<uint8_t> elf;
      std::string resolver_error;
      if (!guest_library_resolver_(path, &elf, &resolver_error) ||
          elf.empty()) {
        dl_error_ = AllocateGuestString(
            "nativevm: Guest library is not loaded: " + path +
                (resolver_error.empty() ? std::string()
                                        : ": " + resolver_error),
            nullptr);
        return 0;
      }
      NativeLoadResult result =
          LoadWithDependencies(elf, path, guest_library_resolver_, true);
      if (!result.ok) {
        dl_error_ = AllocateGuestString(
            result.error.empty() ? "nativevm: Guest dlopen failed"
                                 : result.error,
            nullptr);
        return 0;
      }
      loaded_by_dlopen = true;
    } else if (!guest_library_loader_) {
      dl_error_ = AllocateGuestString(
          "nativevm: Guest library is not loaded: " + path, nullptr);
      return 0;
    } else {
      NativeLoadResult result = guest_library_loader_(path);
      if (!result.ok) {
        dl_error_ = AllocateGuestString(
            result.error.empty() ? "nativevm: Guest dlopen failed"
                                 : result.error,
            nullptr);
        return 0;
      }
      loaded_by_dlopen = true;
    }
    loaded =
        std::find_if(modules_.begin(), modules_.end(), [&](const auto &module) {
          const std::string &candidate = module->guest_path();
          return module->soname() == path || candidate == path ||
                 (candidate.size() > path.size() &&
                  candidate.compare(candidate.size() - path.size(), path.size(),
                                    path) == 0 &&
                  candidate[candidate.size() - path.size() - 1] == '/');
        });
  }
  if (loaded == modules_.end()) {
    dl_error_ = AllocateGuestString(
        "nativevm: Guest dlopen did not register a module: " + path, nullptr);
    return 0;
  }
  uint64_t handle = next_dl_handle_++;
  dl_handles_[path] = handle;
  dl_handle_modules_[handle] = (*loaded)->base();
  dl_handle_refs_[handle] = 1;
  const std::vector<uint64_t> scope = DlopenModuleScope((*loaded)->base());
  for (uint64_t base : scope) {
    if ((flags & kRtldGlobal) != 0) {
      dl_global_modules_.insert(base);
    } else if (bases_before_load.find(base) == bases_before_load.end()) {
      dl_global_modules_.erase(base);
    }
  }
  if (loaded_by_dlopen)
    dl_owned_modules_.insert((*loaded)->base());
  return handle;
}

uint64_t GuestNativeRuntime::ResolveDlsym(uint64_t handle,
                                          uint64_t name_address) {
  dl_error_ = 0;
  if (name_address == 0) {
    dl_error_ = AllocateGuestString("nativevm: dlsym null symbol", nullptr);
    return 0;
  }
  const uint64_t length = GuestCStringLength(name_address);
  std::string name(length, '\0');
  if (length != 0)
    address_space_.Read(name_address, name.data(), length);
  if (handle != 0 && handle != 1) {
    if (dl_platform_handles_.find(handle) != dl_platform_handles_.end()) {
      uint64_t external = 0;
      if (FindExternalSymbol(name, &external)) return external;
      dl_error_ =
          AllocateGuestString("nativevm: Guest symbol not found: " + name, nullptr);
      return 0;
    }
    auto module_entry = dl_handle_modules_.find(handle);
    const uint64_t module_base =
        module_entry == dl_handle_modules_.end() ? 0 : module_entry->second;
    if (module_base == 0) {
      dl_error_ =
          AllocateGuestString("nativevm: invalid Guest dlopen handle", nullptr);
      return 0;
    }
    for (uint64_t base : DlopenModuleScope(module_base)) {
      for (const auto &module : modules_) {
        if (module->base() != base) continue;
        GuestSymbol symbol = module->FindSymbol(name);
        if (symbol.address != 0) return symbol.address;
        break;
      }
    }
  } else {
    for (const auto &module : modules_) {
      if (dl_global_modules_.find(module->base()) == dl_global_modules_.end()) {
        continue;
      }
      GuestSymbol symbol = module->FindSymbol(name);
      if (symbol.address != 0) return symbol.address;
    }
  }
  uint64_t external = 0;
  if (FindExternalSymbol(name, &external))
    return external;
  dl_error_ =
      AllocateGuestString("nativevm: Guest symbol not found: " + name, nullptr);
  return 0;
}

int GuestNativeRuntime::ResolveDlclose(uint64_t handle, A64Cpu &cpu,
                                       std::string *error) {
  dl_error_ = 0;
  if (handle == 0 || handle == 1)
    return 0;
  auto reference = dl_handle_refs_.find(handle);
  if (dl_platform_handles_.find(handle) != dl_platform_handles_.end()) {
    if (reference == dl_handle_refs_.end()) return 0;
    if (--reference->second != 0) return 0;
    dl_handle_refs_.erase(reference);
    dl_platform_handles_.erase(handle);
    for (auto it = dl_handles_.begin(); it != dl_handles_.end();) {
      it = it->second == handle ? dl_handles_.erase(it) : std::next(it);
    }
    return 0;
  }
  auto module = dl_handle_modules_.find(handle);
  if (reference == dl_handle_refs_.end() ||
      module == dl_handle_modules_.end()) {
    if (error != nullptr)
      *error = "nativevm: invalid Guest dlopen handle";
    return 0;
  }
  if (--reference->second != 0)
    return 0;
  const uint64_t module_base = module->second;
  const bool owned = dl_owned_modules_.erase(module_base) != 0;
  dl_global_modules_.erase(module_base);
  dl_handle_modules_.erase(module);
  dl_handle_refs_.erase(reference);
  for (auto it = dl_handles_.begin(); it != dl_handles_.end();) {
    if (it->second == handle) {
      it = dl_handles_.erase(it);
    } else {
      ++it;
    }
  }
  if (!owned)
    return 0;
  auto module_image = std::find_if(
      modules_.begin(), modules_.end(),
      [&](const auto &candidate) { return candidate->base() == module_base; });
  if (module_image == modules_.end())
    return EBUSY;
  for (uint64_t finalizer : (*module_image)->finalizers()) {
    A64CallResult result = cpu.CallNested(finalizer, {});
    if (!result.ok) {
      if (error != nullptr) {
        *error = "nativevm: Guest module finalizer failed: " + result.error;
      }
      return EBUSY;
    }
  }
  const uint32_t generation = (*module_image)->generation();
  if (!UnloadGuestLibrary(module_base, error))
    return EBUSY;
  threads_->UnregisterTlsModule(generation);
  for (auto entry = tlsdesc_entries_.begin();
       entry != tlsdesc_entries_.end();) {
    if (entry->second.module_id == generation) {
      entry = tlsdesc_entries_.erase(entry);
    } else {
      ++entry;
    }
  }
  return 0;
}

bool GuestNativeRuntime::UnloadGuestLibrary(uint64_t module_base,
                                            std::string *error) {
  auto module = std::find_if(
      modules_.begin(), modules_.end(),
      [&](const auto &candidate) { return candidate->base() == module_base; });
  if (module == modules_.end()) {
    if (error != nullptr)
      *error = "nativevm: unload module not found";
    return false;
  }
  GuestSymbol on_unload = (*module)->FindSymbol("JNI_OnUnload");
  if (on_unload.address != 0) {
    NativeCallResult callback =
        CallInternal(on_unload.address, {guest_java_vm_, 0});
    if (!callback.ok) {
      if (error != nullptr) {
        *error = "nativevm: JNI_OnUnload failed: " + callback.error;
      }
      return false;
    }
  }
  const std::string &path = (*module)->guest_path();
  const std::string &soname = (*module)->soname();
  for (const auto &candidate : modules_) {
    if (candidate.get() == module->get())
      continue;
    for (const std::string &needed : candidate->needed()) {
      if (needed == path || (!soname.empty() && needed == soname) ||
          GuestPathMatches(path, needed)) {
        if (error != nullptr) {
          *error = "nativevm: Guest module is still referenced by " +
                   candidate->guest_path();
        }
        return false;
      }
    }
  }
  const uint32_t generation = (*module)->generation();
  const size_t mapped_size = (*module)->mapped_size();
  if (!address_space_.Unmap(module_base, mapped_size, error))
    return false;
  for (auto it = exports_.begin(); it != exports_.end();) {
    if (it->second.module.value == generation) {
      it = exports_.erase(it);
    } else {
      ++it;
    }
  }
  path_strings_.erase(module_base);
  dl_phdr_infos_.erase(module_base);
  modules_.erase(module);
  return true;
}

int64_t GuestNativeRuntime::ResolveDlIterate(uint64_t callback, uint64_t data,
                                             A64Cpu &cpu, std::string *error) {
  if (callback == 0) {
    if (error != nullptr)
      *error = "nativevm: dl_iterate_phdr null callback";
    return -1;
  }
  for (const auto &module : modules_) {
    uint64_t info_address = dl_phdr_infos_[module->base()];
    if (info_address == 0) {
      const uint64_t phdr_size =
          module->program_headers().size() * sizeof(GuestProgramHeader);
      info_address = AllocateGuest(64 + phdr_size, 8, error);
      if (info_address == 0)
        return -1;
      const uint64_t phdr_address = info_address + 64;
      for (size_t index = 0; index < module->program_headers().size();
           ++index) {
        const GuestProgramHeader &source = module->program_headers()[index];
        const uint64_t target =
            phdr_address + index * sizeof(GuestProgramHeader);
        if (!address_space_.WriteU32(target, source.type) ||
            !address_space_.WriteU32(target + 4, source.flags) ||
            !address_space_.WriteU64(target + 8, source.offset) ||
            !address_space_.WriteU64(target + 16, source.vaddr) ||
            !address_space_.WriteU64(target + 24, source.paddr) ||
            !address_space_.WriteU64(target + 32, source.filesz) ||
            !address_space_.WriteU64(target + 40, source.memsz) ||
            !address_space_.WriteU64(target + 48, source.align)) {
          if (error != nullptr) {
            *error = "nativevm: dl_iterate_phdr program-header fault";
          }
          return -1;
        }
      }
      uint64_t path = path_strings_[module->base()];
      if (path == 0) {
        path = AllocateGuestString(module->guest_path(), error);
        if (path == 0)
          return -1;
        path_strings_[module->base()] = path;
      }
      if (!address_space_.WriteU64(info_address, module->base()) ||
          !address_space_.WriteU64(info_address + 8, path) ||
          !address_space_.WriteU64(info_address + 16, phdr_address) ||
          !address_space_.WriteU16(
              info_address + 24,
              static_cast<uint16_t>(module->program_headers().size())) ||
          !address_space_.WriteU64(info_address + 32, modules_.size()) ||
          !address_space_.WriteU64(info_address + 40, 0) ||
          !address_space_.WriteU64(info_address + 48, 0) ||
          !address_space_.WriteU64(info_address + 56, 0)) {
        if (error != nullptr) {
          *error = "nativevm: dl_iterate_phdr info fault";
        }
        return -1;
      }
      dl_phdr_infos_[module->base()] = info_address;
    }
    A64CallResult called = cpu.CallNested(callback, {info_address, 64, data});
    if (!called.ok) {
      if (error != nullptr)
        *error = called.error;
      return -1;
    }
    if (called.value != 0) {
      return static_cast<int64_t>(called.value);
    }
  }
  return static_cast<int64_t>(modules_.size());
}

bool GuestNativeRuntime::SetGuestPageSize(uint32_t page_size,
                                          std::string *error) {
  if (page_size != 4096 && page_size != 16384 && page_size != 65536) {
    if (error != nullptr) {
      *error = "nativevm: unsupported Guest page size";
    }
    return false;
  }
  syscalls_->SetGuestPageSize(page_size);
  return true;
}

bool GuestNativeRuntime::SendProcessSignal(int signal_number) {
  return signals_ != nullptr && signals_->SendProcessSignal(signal_number);
}

bool GuestNativeRuntime::HandleGuestSyscall(A64Cpu &cpu, std::string *error) {
  GuestSyscallDispatcher::Arguments arguments{};
  for (size_t index = 0; index < arguments.size(); ++index) {
    arguments[index] = cpu.ReadX(static_cast<int>(index));
  }
  GuestSyscallResult result =
      syscalls_->Dispatch(cpu.ReadX(8), arguments, cpu, threads_->Current());
  if (result.terminate_thread) {
    cpu.RequestThreadExit(result.value);
    return true;
  }
  if (result.error != 0) {
    cpu.SetReturnValue(
        static_cast<uint64_t>(-static_cast<int64_t>(result.error)));
    return true;
  }
  cpu.SetReturnValue(result.value);
  return true;
}

bool GuestNativeRuntime::RunThreadKeyDestructors(GuestThread &thread,
                                                 A64Cpu &cpu,
                                                 std::string *error) {
  for (int iteration = 0; iteration < 4; ++iteration) {
    std::vector<std::pair<uint64_t, uint64_t>> pending;
    {
      std::lock_guard<std::mutex> lock(pthread_key_mutex_);
      for (const auto &destructor : pthread_key_destructors_) {
        auto value = thread.tls().pthread_specific.find(destructor.first);
        if (value != thread.tls().pthread_specific.end() &&
            value->second != 0) {
          pending.emplace_back(destructor.second, value->second);
          value->second = 0;
        }
      }
    }
    if (pending.empty())
      return true;
    for (const auto &entry : pending) {
      A64CallResult result = cpu.CallNested(entry.first, {entry.second});
      if (!result.ok) {
        if (error != nullptr)
          *error = result.error;
        return false;
      }
    }
  }
  return true;
}

bool GuestNativeRuntime::EnsureMainThread(std::string *error) {
  if (main_thread_ != nullptr)
    return true;
  main_thread_ = threads_->CreateMain(error);
  return main_thread_ != nullptr;
}

NativeCallResult
GuestNativeRuntime::CallInternal(uint64_t address,
                                 const std::vector<uint64_t> &arguments) {
  GuestThread *current = threads_->Current();
  if (current == nullptr)
    return CallAddress(address, arguments);
  A64CallResult run = current->cpu().CallNested(address, arguments);
  NativeCallResult result;
  result.ok = run.ok;
  result.value = run.value;
  result.steps = run.steps;
  result.first_pc = run.first_pc;
  result.last_pc = run.last_pc;
  result.error = std::move(run.error);
  result.termination = run.termination;
  return result;
}

bool GuestNativeRuntime::ResolveTlsdesc(ElfImage &image, std::string *error) {
  if (image.tlsdesc_relocations().empty())
    return true;
  auto resolver = external_symbols_.find("__tlsdesc_resolve");
  if (resolver == external_symbols_.end()) {
    if (error != nullptr)
      *error = "nativevm: TLSDESC resolver unavailable";
    return false;
  }
  for (const GuestTlsdescRelocation &relocation : image.tlsdesc_relocations()) {
    if (!address_space_.WriteU64(relocation.target, resolver->second) ||
        !address_space_.WriteU64(relocation.target + 8, 0)) {
      if (error != nullptr)
        *error = "nativevm: invalid TLSDESC target";
      return false;
    }
    tlsdesc_entries_[relocation.target] = relocation;
  }
  return true;
}

bool GuestNativeRuntime::ResolveIfuncs(ElfImage &image, std::string *error) {
  for (const GuestIfuncRelocation &relocation : image.ifunc_relocations()) {
    NativeCallResult resolver = CallInternal(relocation.resolver, {});
    if (!resolver.ok) {
      if (error != nullptr) {
        *error = "nativevm: IFUNC resolver failed: " + resolver.error;
      }
      return false;
    }
    if (!address_space_.WriteU64(relocation.target, resolver.value)) {
      if (error != nullptr) {
        *error = "nativevm: IFUNC target outside image";
      }
      return false;
    }
  }
  return true;
}

bool GuestNativeRuntime::HandleExternal(uint64_t token, A64Cpu &cpu,
                                        std::string *error) {
  auto it = external_names_.find(token);
  if (it == external_names_.end()) {
    if (error != nullptr) {
      *error = "nativevm: unknown external thunk 0x" + std::to_string(token);
    }
    return false;
  }
  const std::string &name = it->second;
  GuestThread *current_thread = threads_->Current();
  if (IsGuestStringSymbol(name)) {
    const bool ok = HandleGuestStringSymbol(name, cpu, address_space_,
                                            *threads_, current_thread, error);
    if (!ok && error != nullptr && error->empty()) {
      *error = "nativevm: string external failed: " + name;
    }
    return ok;
  }
  if (IsGuestMathSymbol(name)) {
    const bool ok = HandleGuestMathSymbol(name, cpu, error);
    if (!ok && error != nullptr && error->empty()) {
      *error = "nativevm: math external failed: " + name;
    }
    return ok;
  }
  if (name == "kill" && signals_ != nullptr) {
    const int64_t requested = static_cast<int64_t>(cpu.ReadX(0));
    auto finish_error = [&](int status) {
      if (current_thread != nullptr) {
        address_space_.WriteU32(threads_->ErrnoAddress(current_thread),
                                static_cast<uint32_t>(status));
      }
      cpu.SetReturnValue(UINT64_MAX);
      return true;
    };
    if (requested > 0) {
      pid_t host_target = 0;
      {
        std::lock_guard<std::mutex> lock(process_children_mutex_);
        auto mapped =
            guest_to_host_child_pid_.find(static_cast<uint32_t>(requested));
        if (mapped != guest_to_host_child_pid_.end()) {
          host_target = mapped->second;
        }
      }
      if (host_target != 0) {
        errno = 0;
        if (::kill(host_target, static_cast<int>(cpu.ReadX(1))) == 0) {
          cpu.SetReturnValue(0);
          return true;
        }
        return finish_error(errno == 0 ? ESRCH : errno);
      }
      const uint32_t self_pid =
          process_virtual_pid_ != 0 ? process_virtual_pid_
                                    : static_cast<uint32_t>(::getpid());
      if (requested != static_cast<int64_t>(self_pid)) {
        return finish_error(ESRCH);
      }
    } else if (requested < 0) {
      const uint32_t requested_group =
          requested == -1
              ? process_virtual_group_id_
              : static_cast<uint32_t>(-static_cast<int64_t>(requested));
      std::vector<pid_t> host_targets;
      if (requested == -1) {
        std::lock_guard<std::mutex> lock(process_children_mutex_);
        host_targets.reserve(host_to_guest_child_pid_.size());
        for (const auto &entry : host_to_guest_child_pid_) {
          host_targets.push_back(entry.first);
        }
      } else {
        std::lock_guard<std::mutex> lock(process_children_mutex_);
        for (const auto &entry : guest_child_process_group_) {
          if (entry.second != requested_group) continue;
          auto host = guest_to_host_child_pid_.find(entry.first);
          if (host != guest_to_host_child_pid_.end()) {
            host_targets.push_back(host->second);
          }
        }
      }
      const bool includes_self =
          requested == -1 || process_virtual_group_id_ == requested_group;
      if (host_targets.empty() && !includes_self) {
        return finish_error(ESRCH);
      }
      const int signal_number = static_cast<int>(cpu.ReadX(1));
      if (signal_number < 0 || signal_number >= 64) {
        return finish_error(EINVAL);
      }
      if (signal_number != 0) {
        bool delivered = false;
        for (pid_t host_target : host_targets) {
          if (::kill(host_target, signal_number) == 0) delivered = true;
        }
        if (includes_self &&
            signals_->HandleExternal(name, cpu, error)) {
          delivered = true;
        }
        if (!delivered) return finish_error(ESRCH);
      }
      cpu.SetReturnValue(0);
      return true;
    }
    return signals_->HandleExternal(name, cpu, error);
  }
  if (signals_ != nullptr && GuestSignalDispatcher::IsSignalSymbol(name)) {
    return signals_->HandleExternal(name, cpu, error);
  }
  auto set_result = [&](uint64_t value) {
    cpu.SetReturnValue(value);
    return true;
  };
  auto set_cancelable_result = [&](int status) {
    if (status == ECANCELED && current_thread != nullptr &&
        current_thread->should_cancel_at_point()) {
      cpu.RequestCancellation();
      return true;
    }
    return set_result(static_cast<uint64_t>(status));
  };
  auto set_negative_result = [&](int status) {
    if (status == ECANCELED && current_thread != nullptr &&
        current_thread->should_cancel_at_point()) {
      cpu.RequestCancellation();
      return true;
    }
    return set_result(
        static_cast<uint64_t>(static_cast<int64_t>(status == 0 ? 0 : -status)));
  };
  auto set_syscall_error = [&](int status) {
    if (current_thread == nullptr ||
        !address_space_.WriteU32(threads_->ErrnoAddress(current_thread),
                                 static_cast<uint32_t>(status))) {
      return set_result(UINT64_MAX);
    }
    return set_result(UINT64_MAX);
  };
  auto raise_guest_abort = [&]() {
    if (signals_ != nullptr && current_thread != nullptr &&
        !signals_->Deliver(6, current_thread, cpu, error)) {
      return false;
    }
    cpu.RequestThreadExit(128 + 6);
    return true;
  };
  auto dispatch_syscall =
      [&](uint64_t number, const GuestSyscallDispatcher::Arguments &arguments,
          bool libc_abi) {
        GuestSyscallResult result =
            syscalls_->Dispatch(number, arguments, cpu, current_thread);
        if (result.error == ECANCELED && current_thread != nullptr &&
            current_thread->should_cancel_at_point()) {
          cpu.RequestCancellation();
          return true;
        }
        if (result.terminate_thread) {
          cpu.RequestThreadExit(result.value);
          return true;
        }
        if (result.error != 0) {
#if defined(__ANDROID__)
          if (number == syscall_numbers::kMmap) {
            __android_log_print(ANDROID_LOG_ERROR, "DexVmNative",
                                "mmap failed errno=%d length=%llu flags=0x%llx",
                                result.error,
                                static_cast<unsigned long long>(arguments[1]),
                                static_cast<unsigned long long>(arguments[3]));
          }
          if (number == syscall_numbers::kOpenAt) {
            __android_log_print(
                ANDROID_LOG_ERROR, "DexVmNative",
                "openat failed errno=%d dirfd=%lld flags=0x%llx", result.error,
                static_cast<long long>(arguments[0]),
                static_cast<unsigned long long>(arguments[2]));
          }
#endif
          return libc_abi ? set_syscall_error(result.error)
                          : set_negative_result(result.error);
        }
        return set_result(result.value);
      };
  auto read_string = [&](uint64_t address) {
    const uint64_t length = GuestCStringLength(address);
    std::string value(length, '\0');
    if (length != 0 && !address_space_.Read(address, value.data(), length)) {
      value.clear();
    }
    return value;
  };
  auto guest_file = [&](uint64_t handle) -> GuestFileState * {
    std::lock_guard<std::mutex> lock(file_mutex_);
    auto entry = guest_files_.find(handle);
    return entry == guest_files_.end() ? nullptr : entry->second.get();
  };
  auto guest_directory = [&](uint64_t handle) -> GuestDirectoryState * {
    std::lock_guard<std::mutex> lock(file_mutex_);
    auto entry = guest_directories_.find(handle);
    return entry == guest_directories_.end() ? nullptr : entry->second.get();
  };
  auto format_from_registers = [&](uint64_t format_address,
                                   unsigned first_gp_register,
                                   std::string *output) {
    std::string format;
    if (!ReadGuestCString(address_space_, format_address, 1u << 20, &format,
                          error)) {
      return false;
    }
    GuestVarargReader arguments = GuestVarargReader::FromRegisters(
        cpu, address_space_, first_gp_register);
    GuestFormatOutput formatted = FormatGuestString(arguments, format);
    if (!formatted.ok) {
      if (error != nullptr)
        *error = std::move(formatted.error);
      return false;
    }
    *output = std::move(formatted.text);
    return true;
  };
  auto format_from_va_list = [&](uint64_t format_address,
                                 uint64_t va_list_address,
                                 std::string *output) {
    std::string format;
    if (!ReadGuestCString(address_space_, format_address, 1u << 20, &format,
                          error)) {
      return false;
    }
    GuestVarargReader arguments =
        GuestVarargReader::FromVaList(cpu, address_space_, va_list_address);
    GuestFormatOutput formatted = FormatGuestString(arguments, format);
    if (!formatted.ok) {
      if (error != nullptr)
        *error = std::move(formatted.error);
      return false;
    }
    *output = std::move(formatted.text);
    return true;
  };
  auto store_formatted = [&](uint64_t destination, uint64_t capacity,
                             bool bounded, const std::string &text,
                             uint64_t *result) {
    if (bounded && capacity == 0) {
      *result = static_cast<uint64_t>(
          std::min<size_t>(text.size(), static_cast<size_t>(INT_MAX)));
      return true;
    }
    size_t writable = address_space_.WritableBytesFrom(destination);
    if (bounded && capacity - 1 < writable)
      writable = capacity - 1;
    if (writable > text.size())
      writable = text.size();
    if (writable != 0 &&
        !address_space_.Write(destination, text.data(), writable)) {
      if (error != nullptr)
        *error = "nativevm: formatted output fault";
      return false;
    }
    if (!address_space_.WriteU8(destination + writable, 0)) {
      if (error != nullptr)
        *error = "nativevm: formatted NUL terminator fault";
      return false;
    }
    *result = static_cast<uint64_t>(
        std::min<size_t>(text.size(), static_cast<size_t>(INT_MAX)));
    return true;
  };
  auto read_deadline = [&](uint64_t timespec_address) {
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(timespec_address, &seconds) ||
        !address_space_.ReadU64(timespec_address + 8, &nanoseconds)) {
      return std::chrono::system_clock::time_point::max();
    }
    const auto duration =
        std::chrono::seconds(static_cast<int64_t>(seconds)) +
        std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds));
    return std::chrono::system_clock::time_point(
        std::chrono::duration_cast<std::chrono::system_clock::duration>(
            duration));
  };
  auto read_deadline_for_clock = [&](uint64_t timespec_address, int clock_id) {
    if (clock_id == 0)
      return read_deadline(timespec_address);
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(timespec_address, &seconds) ||
        !address_space_.ReadU64(timespec_address + 8, &nanoseconds)) {
      return std::chrono::system_clock::time_point::max();
    }
    const auto target = std::chrono::steady_clock::time_point(
        std::chrono::seconds(static_cast<int64_t>(seconds)) +
        std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds)));
    const auto now = std::chrono::steady_clock::now();
    if (target <= now) {
      return std::chrono::system_clock::now() - std::chrono::seconds(1);
    }
    return std::chrono::system_clock::now() +
           std::chrono::duration_cast<std::chrono::system_clock::duration>(
               target - now);
  };
  auto read_thread_attributes = [&](uint64_t address,
                                    GuestThreadAttributes *attributes) {
    if (address == 0)
      return true;
    uint64_t stack_base = 0;
    if (threads_->ThreadAttrGetDetachState(address,
                                           &attributes->detach_state) != 0 ||
        threads_->ThreadAttrGetStack(address, &stack_base,
                                     &attributes->stack_size) != 0 ||
        threads_->ThreadAttrGetGuardSize(address, &attributes->guard_size) !=
            0 ||
        threads_->ThreadAttrGetSchedPolicy(address,
                                           &attributes->sched_policy) != 0 ||
        threads_->ThreadAttrGetSchedPriority(
            address, &attributes->sched_priority) != 0 ||
        threads_->ThreadAttrGetInheritSched(address,
                                            &attributes->inherit_sched) != 0 ||
        threads_->ThreadAttrGetScope(address, &attributes->scope) != 0) {
      uint32_t flags = 0;
      uint64_t stack_base = 0;
      uint32_t sched_policy = 0;
      uint32_t sched_priority = 0;
      uint32_t inherit_sched = 0;
      uint32_t scope = 0;
      if (!address_space_.ReadU32(address, &flags) ||
          !address_space_.ReadU64(address + 8, &stack_base) ||
          !address_space_.ReadU64(address + 16, &attributes->stack_size) ||
          !address_space_.ReadU64(address + 24, &attributes->guard_size) ||
          !address_space_.ReadU32(address + 32, &sched_policy) ||
          !address_space_.ReadU32(address + 36, &sched_priority) ||
          !address_space_.ReadU32(address + 40, &inherit_sched) ||
          !address_space_.ReadU32(address + 44, &scope)) {
        return false;
      }
      attributes->detach_state = (flags & 1u) != 0 ? 1 : 0;
      attributes->stack_base = stack_base;
      attributes->sched_policy = static_cast<int>(sched_policy);
      attributes->sched_priority = static_cast<int>(sched_priority);
      attributes->inherit_sched = static_cast<int>(inherit_sched);
      attributes->scope = static_cast<int>(scope);
      return true;
    }
    attributes->stack_base = stack_base;
    return true;
  };

  ExternalCallContext context{
      *this, cpu, error, name, current_thread,
      address_space_, threads_, signals_, syscalls_,
      environment_mutex_, environment_, environment_strings_,
      cxa_finalizers_, guest_jni_env_, allocation_mutex_, allocations_,
      file_mutex_, guest_files_, guest_directories_, path_strings_,
      next_file_handle_, pthread_key_mutex_, pthread_key_destructors_,
      next_pthread_key_, modules_, dl_handles_, dl_handle_modules_,
      dl_handle_refs_, dl_owned_modules_, dl_phdr_infos_, tlsdesc_entries_,
      next_dl_handle_, dl_error_,
      process_package_name_, process_data_root_, process_virtual_pid_,
      process_virtual_parent_pid_, process_virtual_uid_,
      process_virtual_group_id_, process_virtual_session_id_,
      child_pid_allocator_,
      child_pid_allocator_ctx_, next_fork_pid_, process_children_mutex_,
      guest_to_host_child_pid_, host_to_guest_child_pid_,
      guest_child_process_group_, guest_child_session_id_,
      forked_child_process_,
#if defined(__ANDROID__)
      crc_table_guest_,
#endif
      set_result, set_cancelable_result,
      set_negative_result, set_syscall_error, raise_guest_abort,
      dispatch_syscall, read_string, guest_file, guest_directory,
      format_from_registers, format_from_va_list, store_formatted,
      read_deadline, read_deadline_for_clock, read_thread_attributes,
  };
  bool handled = false;
  if (!context.DispatchSystemAndLogging(&handled)) return false;
  if (handled) return true;
  if (!context.DispatchMemoryAndStdio(&handled)) return false;
  if (handled) return true;
  handled = false;
  if (!context.DispatchPthread(&handled)) return false;
  if (handled) return true;
  handled = false;
  if (!context.DispatchPlatformRuntime(&handled)) return false;
  if (handled) return true;
  handled = false;
  if (!context.DispatchTimeRuntime(&handled)) return false;
  if (handled) return true;
  handled = false;
  if (!context.DispatchFileThreadDl(&handled)) return false;
  if (handled) return true;
  handled = false;
  if (!context.DispatchProcessFilesystem(&handled)) return false;
  if (handled) return true;
  if (external_fallback_) {
    return external_fallback_(token, cpu, error);
  }
  if (error != nullptr)
    *error = "nativevm: unsupported external " + name;
  return false;
}

NativeCallResult
GuestNativeRuntime::CallExport(const std::string &name,
                               const std::vector<uint64_t> &arguments) {
  NativeCallResult result;
  GuestSymbol symbol;
  if (!FindExport(name, &symbol)) {
    result.error = "nativevm: export not found: " + name;
    return result;
  }
  return CallAddress(symbol.address, arguments);
}

bool GuestNativeRuntime::ProjectVirtualFile(const std::string &path,
                                            std::string *bytes) const {
  if (bytes == nullptr || process_package_name_.empty())
    return false;
  bytes->clear();
  const uint32_t current_pid = static_cast<uint32_t>(::getpid());
  const uint32_t current_parent_pid = static_cast<uint32_t>(::getppid());
  const uint32_t virtual_pid =
      process_virtual_pid_ != 0 ? process_virtual_pid_ : current_pid;
  const uint32_t virtual_parent_pid =
      process_virtual_parent_pid_ != 0 ? process_virtual_parent_pid_
                                       : current_parent_pid;
  const uint32_t virtual_group_id =
      process_virtual_group_id_ != 0 ? process_virtual_group_id_ : virtual_pid;
  const uint32_t virtual_session_id =
      process_virtual_session_id_ != 0 ? process_virtual_session_id_
                                       : virtual_pid;
  std::string process_suffix;
  bool current_process_path = false;
  if (path.rfind("/proc/self/", 0) == 0) {
    process_suffix = path.substr(std::string("/proc/self/").size());
    current_process_path = true;
  } else if (path.rfind("/proc/thread-self/", 0) == 0) {
    process_suffix = path.substr(std::string("/proc/thread-self/").size());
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
        current_process_path =
            pid == static_cast<long>(current_pid) ||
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
      *bytes = process_package_name_ + "\n";
      return true;
    }
    if (process_suffix == "/status") {
      *bytes = GuestStatusDocument(process_package_name_, virtual_pid,
                                   virtual_pid, virtual_parent_pid,
                                   process_virtual_uid_, virtual_group_id,
                                   virtual_session_id);
      return true;
    }
    if (process_suffix == "/stat") {
      *bytes = GuestProcessStat(virtual_pid, virtual_parent_pid,
                                virtual_group_id, virtual_session_id,
                                process_package_name_);
      return true;
    }
    if (process_suffix == "/attr/current") {
      return ReadHostFile("/proc/self/attr/current", bytes);
    }
    if (process_suffix.rfind("/task/", 0) == 0) {
      const size_t tid_start = std::string("/task/").size();
      const size_t tid_end = process_suffix.find('/', tid_start);
      if (tid_end != std::string::npos) {
        char *tid_last = nullptr;
        const long tid =
            std::strtol(process_suffix.c_str() + tid_start, &tid_last, 10);
        if (tid_last == process_suffix.c_str() + tid_end) {
          GuestThread *thread =
              current_process_path && threads_
                  ? threads_->Find(static_cast<uint32_t>(tid))
                  : nullptr;
          if (current_process_path && thread == nullptr) return false;
          const std::string task_suffix = process_suffix.substr(tid_end);
          if (task_suffix == "/status") {
            *bytes = GuestStatusDocument(
                process_package_name_, virtual_pid, static_cast<uint32_t>(tid),
                virtual_parent_pid, process_virtual_uid_, virtual_group_id,
                virtual_session_id,
                thread != nullptr ? thread->name() : "");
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
  if (path == "/proc/self/cmdline" || path == "/proc/thread-self/cmdline") {
    bytes->assign(process_package_name_);
    bytes->push_back('\0');
    return true;
  }
  const bool status_path =
      path == "/proc/self/status" || path == "/proc/thread-self/status" ||
      (path.rfind("/proc/self/task/", 0) == 0 && path.size() >= 7 &&
       path.compare(path.size() - 7, 7, "/status") == 0);
  if (status_path) {
    *bytes = GuestStatusDocument(process_package_name_, virtual_pid,
                                 virtual_pid, virtual_parent_pid,
                                 process_virtual_uid_, virtual_group_id,
                                 virtual_session_id);
    return true;
  }
  const bool comm_path =
      path == "/proc/thread-self/comm" ||
      (path.rfind("/proc/self/task/", 0) == 0 && path.size() >= 5 &&
       path.compare(path.size() - 5, 5, "/comm") == 0);
  if (comm_path) {
    *bytes = process_package_name_ + "\n";
    return true;
  }
  const bool attr_path =
      path == "/proc/self/attr/current" ||
      path == "/proc/thread-self/attr/current" ||
      (path.rfind("/proc/self/task/", 0) == 0 && path.size() >= 13 &&
       path.compare(path.size() - 13, 13, "/attr/current") == 0);
  if (attr_path) {
    const uint32_t uid =
        process_virtual_uid_ != 0
            ? process_virtual_uid_
            : static_cast<uint32_t>(::getuid());
    *bytes = syscall_internal::GuestSelinuxLabel(uid) + "\n";
    return true;
  }
  if (path == "/proc/self/cgroup") {
    *bytes = "0::/\n";
    return true;
  }
  if (path == "/proc/self/loginuid") {
    *bytes = "4294967295\n";
    return true;
  }
  if (path == "/proc/self/oom_score") {
    *bytes = "0\n";
    return true;
  }
  if (path == "/proc/self/oom_score_adj") {
    *bytes = "0\n";
    return true;
  }
  if (path == "/proc/self/mountinfo") {
    *bytes = syscall_internal::GuestMountInfoDocument(process_package_name_);
    return true;
  }
  const bool maps_path =
      path == "/proc/self/maps" || path == "/proc/thread-self/maps";
  const bool smaps_path =
      path == "/proc/self/smaps" || path == "/proc/thread-self/smaps";
  if (maps_path || smaps_path) {
    *bytes = syscall_internal::GuestMapsDocument(address_space_, smaps_path);
    return true;
  }
  if (path == "/proc/self/smaps_rollup" ||
      path == "/proc/thread-self/smaps_rollup") {
    *bytes = "Rss:               0 kB\n"
             "Pss:               0 kB\n"
             "Pss_Anon:          0 kB\n"
             "Pss_File:          0 kB\n";
    return true;
  }
  return false;
}

bool GuestNativeRuntime::OpenVirtualFile(const std::string &path, int flags,
                                         uint64_t *handle) {
  if (handle == nullptr ||
      (flags & (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND)) != 0) {
    return false;
  }
  std::string bytes;
  if (!ProjectVirtualFile(path, &bytes)) return false;
  auto file = std::make_unique<GuestFileState>();
  file->virtual_file = true;
  file->bytes = std::move(bytes);
  std::lock_guard<std::mutex> lock(file_mutex_);
  *handle = next_file_handle_++;
  guest_files_[*handle] = std::move(file);
  return true;
}

bool GuestNativeRuntime::FindExport(const std::string &name,
                                    GuestSymbol *symbol) const {
  auto it = exports_.find(name);
  if (it == exports_.end() || symbol == nullptr)
    return false;
  *symbol = it->second;
  return true;
}

NativeCallResult
GuestNativeRuntime::CallAddress(uint64_t address,
                                const std::vector<uint64_t> &arguments) {
  NativeCallResult result;
  if (main_thread_ == nullptr) {
    result.error = "nativevm: main guest thread is not initialized";
    return result;
  }
  GuestThreadResult run = threads_->Run(main_thread_, address, arguments);
  result.ok = run.ok;
  result.value = run.value;
  result.steps = run.steps;
  result.first_pc = run.first_pc;
  result.last_pc = run.last_pc;
  result.error = std::move(run.error);
  result.termination = run.termination;
  if (!result.ok) {
    uint32_t instruction = 0;
    const bool read = address_space_.ReadU32(run.last_pc, &instruction);
#if defined(__ANDROID__)
    __android_log_print(
        ANDROID_LOG_INFO, "DexVmNative",
        "guest call failed pc=%llx insn=%08x read=%d steps=%llu: %s",
        static_cast<unsigned long long>(run.last_pc), instruction, read ? 1 : 0,
        static_cast<unsigned long long>(run.steps), run.error.c_str());
#else
    (void)read;
#endif
  }
  return result;
}

} // namespace dexvm::nativevm
