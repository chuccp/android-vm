#pragma once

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
#include <unistd.h>
#include <wchar.h>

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
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "nativevm/guest_format.h"
#include "nativevm/guest_math.h"
#include "nativevm/guest_string.h"
#include "nativevm/native_runtime.h"
#include "nativevm/syscall_internal.h"

namespace dexvm::nativevm {

inline constexpr uint64_t kGuestAtFdcwd = static_cast<uint64_t>(-100);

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

int EmitGuestLog(int priority, const std::string &tag,
                 const std::string &message);

struct NativeRuntime::GuestDirectoryState {
  DIR *stream = nullptr;
  uint64_t entry_buffer = 0;
  std::vector<std::string> virtual_names;
  size_t virtual_index = 0;

  ~GuestDirectoryState() {
    if (stream != nullptr)
      ::closedir(stream);
  }
};

struct NativeRuntime::GuestFileState {
  int fd = -1;
  FILE *stream = nullptr;
  bool close_with_pclose = false;
  bool owned = true;
  bool virtual_file = false;
  bool error = false;
  size_t offset = 0;
  std::string bytes;
};

struct NativeRuntime::ExternalCallContext {
  NativeRuntime &owner;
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
  std::map<uint64_t, std::vector<std::pair<uint64_t, uint64_t>>>
      &cxa_finalizers_;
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
  NativeRuntime::GuestChildPidAllocator &child_pid_allocator_;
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
  bool DispatchSystemAndLogging(bool *handled);
  bool DispatchMemoryAndStdio(bool *handled);
  bool DispatchPthread(bool *handled);
  bool DispatchPlatformRuntime(bool *handled);
  bool DispatchTimeRuntime(bool *handled);
  bool DispatchFileThreadDl(bool *handled);
  bool DispatchProcessFilesystem(bool *handled);
};

} // namespace dexvm::nativevm