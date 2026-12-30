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

#include "runtime_lib/diag_log.h"
#include "nativevm/vm_format.h"
#include "nativevm/vm_math.h"
#include "nativevm/vm_string.h"
#include "nativevm/native_runtime.h"
#include "nativevm/syscall_internal.h"

namespace nestvm::nativevm {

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
  int guest_fd = -1;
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
  bool funopen_file = false;
  bool error = false;
  bool eof = false;
  size_t offset = 0;
  std::string bytes;
  uint64_t funopen_cookie = 0;
  uint64_t funopen_read = 0;
  uint64_t funopen_write = 0;
  uint64_t funopen_seek = 0;
  uint64_t funopen_close = 0;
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
  std::map<std::string, uint64_t, std::less<>> &environment_strings_;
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
  std::map<std::string, uint64_t, std::less<>> &dl_handles_;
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
  uint64_t guest_auxv_random_ = 0;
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
  bool set_result(uint64_t value) {
    cpu.SetReturnValue(value);
    return true;
  }
  bool set_cancelable_result(int status) {
    if (status == ECANCELED && current_thread != nullptr &&
        current_thread->should_cancel_at_point()) {
      cpu.RequestCancellation();
      return true;
    }
    return set_result(static_cast<uint64_t>(status));
  }
  bool set_negative_result(int status) {
    if (status == ECANCELED && current_thread != nullptr &&
        current_thread->should_cancel_at_point()) {
      cpu.RequestCancellation();
      return true;
    }
    return set_result(
        static_cast<uint64_t>(static_cast<int64_t>(status == 0 ? 0 : -status)));
  }
  bool set_syscall_error(int status) {
    if (current_thread != nullptr) {
      address_space_.WriteU32(threads_->ErrnoAddress(current_thread),
                              static_cast<uint32_t>(status));
    }
    return set_result(UINT64_MAX);
  }
  bool raise_guest_abort() {
    // abort() 语义：投递 SIGABRT；即使 guest 处理器返回或自身再次崩溃，
    // abort 也不能返回调用方，直接终止当前 guest 线程而不是把错误冒泡成
    // 宿主侧的 external call 失败。
    if (signals_ != nullptr && current_thread != nullptr) {
      std::string ignored;
      signals_->Deliver(6, current_thread, cpu, &ignored);
    }
    cpu.RequestThreadExit(128 + 6);
    return true;
  }
  bool dispatch_syscall(uint64_t number,
                        const GuestSyscallDispatcher::Arguments &arguments,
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
      if (nestvm::runtime::VerboseDiagnosticsEnabled() && number == syscall_numbers::kMmap) {
        __android_log_print(ANDROID_LOG_ERROR, "NestVmNative",
                            "mmap failed errno=%d length=%llu flags=0x%llx",
                            result.error,
                            static_cast<unsigned long long>(arguments[1]),
                            static_cast<unsigned long long>(arguments[3]));
      }
      if (nestvm::runtime::VerboseDiagnosticsEnabled() && number == syscall_numbers::kOpenAt) {
        std::string diag_path = read_string(arguments[1]);
        __android_log_print(
            ANDROID_LOG_ERROR, "NestVmNative",
            "openat failed errno=%d dirfd=%lld flags=0x%llx path=%s", result.error,
            static_cast<long long>(arguments[0]),
            static_cast<unsigned long long>(arguments[2]), diag_path.c_str());
      }
      if (nestvm::runtime::VerboseDiagnosticsEnabled() &&
          (number == syscall_numbers::kNewfstatat || number == syscall_numbers::kFaccessAt ||
           number == syscall_numbers::kUnlinkAt || number == syscall_numbers::kMkdirAt ||
           number == syscall_numbers::kReadlinkAt) &&
          1) {
        std::string diag_path = read_string(arguments[1]);
        __android_log_print(ANDROID_LOG_ERROR, "NestVmNative",
                            "fs syscall=%llu failed errno=%d dirfd=%lld path=%s",
                            static_cast<unsigned long long>(number), result.error,
                            static_cast<long long>(arguments[0]), diag_path.c_str());
      }
#endif
      return libc_abi ? set_syscall_error(result.error)
                      : set_negative_result(result.error);
    }
    return set_result(result.value);
  }
  std::string read_string(uint64_t address) {
    std::string value;
    if (address_space_.ReadCString(static_cast<uintptr_t>(address), 1u << 20,
                                   &value) !=
        GuestAddressSpace::CStringReadResult::kOk) {
      value.clear();
    }
    return value;
  }
  GuestFileState *guest_file(uint64_t handle) {
    std::lock_guard<std::mutex> lock(file_mutex_);
    auto entry = guest_files_.find(handle);
    return entry == guest_files_.end() ? nullptr : entry->second.get();
  }
  GuestDirectoryState *guest_directory(uint64_t handle) {
    std::lock_guard<std::mutex> lock(file_mutex_);
    auto entry = guest_directories_.find(handle);
    return entry == guest_directories_.end() ? nullptr : entry->second.get();
  }
  bool format_from_registers(uint64_t format_address, unsigned first_gp_register,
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
      if (error != nullptr) *error = std::move(formatted.error);
      return false;
    }
    *output = std::move(formatted.text);
    return true;
  }
  bool format_from_va_list(uint64_t format_address, uint64_t va_list_address,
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
      if (error != nullptr) *error = std::move(formatted.error);
      return false;
    }
    *output = std::move(formatted.text);
    return true;
  }
  bool store_formatted(uint64_t destination, uint64_t capacity, bool bounded,
                       const std::string &text, uint64_t *result) {
    if (bounded && capacity == 0) {
      *result = static_cast<uint64_t>(
          std::min<size_t>(text.size(), static_cast<size_t>(INT_MAX)));
      return true;
    }
    size_t writable = address_space_.WritableBytesFrom(destination);
    if (bounded && capacity - 1 < writable)
      writable = capacity - 1;
    if (writable > text.size()) writable = text.size();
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
  }
  std::chrono::system_clock::time_point read_deadline(
      uint64_t timespec_address) {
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
  }
  std::chrono::system_clock::time_point read_relative_deadline(
      uint64_t timespec_address) {
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(timespec_address, &seconds) ||
        !address_space_.ReadU64(timespec_address + 8, &nanoseconds)) {
      return std::chrono::system_clock::time_point::max();
    }
    const auto duration =
        std::chrono::seconds(static_cast<int64_t>(seconds)) +
        std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds));
    return std::chrono::system_clock::now() +
           std::chrono::duration_cast<std::chrono::system_clock::duration>(
               duration);
  }
  std::chrono::system_clock::time_point read_deadline_for_clock(
      uint64_t timespec_address, int clock_id) {
    if (clock_id == 0) return read_deadline(timespec_address);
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
  }
  bool read_thread_attributes(uint64_t address,
                              GuestThreadAttributes *attributes) {
    if (address == 0) return true;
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
  }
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

} // namespace nestvm::nativevm