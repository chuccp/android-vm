#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>

#include "nativevm/guest_thread.h"

namespace dexvm::nativevm {

namespace guest_syscall_numbers {
inline constexpr uint64_t kGetcwd = 17;
inline constexpr uint64_t kDup = 23;
inline constexpr uint64_t kDup3 = 24;
inline constexpr uint64_t kFcntl = 25;
inline constexpr uint64_t kMkdirAt = 34;
inline constexpr uint64_t kUnlinkAt = 35;
inline constexpr uint64_t kFtruncate = 46;
inline constexpr uint64_t kFaccessAt = 48;
inline constexpr uint64_t kOpenAt = 56;
inline constexpr uint64_t kClose = 57;
inline constexpr uint64_t kPipe2 = 59;
inline constexpr uint64_t kLseek = 62;
inline constexpr uint64_t kRead = 63;
inline constexpr uint64_t kWrite = 64;
inline constexpr uint64_t kPread = 67;
inline constexpr uint64_t kPwrite = 68;
inline constexpr uint64_t kReadlinkAt = 78;
inline constexpr uint64_t kNewfstatat = 79;
inline constexpr uint64_t kFstat = 80;
inline constexpr uint64_t kNanosleep = 101;
inline constexpr uint64_t kClockGettime = 113;
inline constexpr uint64_t kPtrace = 117;
inline constexpr uint64_t kSchedYield = 124;
inline constexpr uint64_t kUname = 160;
inline constexpr uint64_t kPrctl = 167;
inline constexpr uint64_t kGettimeofday = 169;
inline constexpr uint64_t kGetpid = 172;
inline constexpr uint64_t kGetppid = 173;
inline constexpr uint64_t kGetuid = 174;
inline constexpr uint64_t kGeteuid = 175;
inline constexpr uint64_t kGetgid = 176;
inline constexpr uint64_t kGetegid = 177;
inline constexpr uint64_t kGettid = 178;
inline constexpr uint64_t kExit = 93;
inline constexpr uint64_t kExitGroup = 94;
inline constexpr uint64_t kFutex = 98;
inline constexpr uint64_t kSocket = 198;
inline constexpr uint64_t kSocketPair = 199;
inline constexpr uint64_t kShutdown = 210;
inline constexpr uint64_t kMunmap = 215;
inline constexpr uint64_t kMmap = 222;
inline constexpr uint64_t kMprotect = 226;
inline constexpr uint64_t kMsync = 227;
inline constexpr uint64_t kMadvise = 233;
inline constexpr uint64_t kGetrandom = 278;
inline constexpr uint64_t kMemfdCreate = 279;
}  // namespace guest_syscall_numbers

struct GuestSyscallResult {
  uint64_t value = 0;
  int error = 0;
  bool terminate_thread = false;

  static GuestSyscallResult Ok(uint64_t value = 0) {
    return GuestSyscallResult{value, 0, false};
  }
  static GuestSyscallResult Error(int error) {
    return GuestSyscallResult{0, error, false};
  }
};

class GuestSyscallDispatcher {
 public:
  using Arguments = std::array<uint64_t, 6>;

  GuestSyscallDispatcher(GuestAddressSpace& address_space,
                         GuestThreadManager& threads,
                         uint32_t guest_page_size = 4096);
  GuestSyscallDispatcher(const GuestSyscallDispatcher&) = delete;
  GuestSyscallDispatcher& operator=(const GuestSyscallDispatcher&) = delete;

  GuestSyscallResult Dispatch(uint64_t number, const Arguments& arguments,
                              A64Cpu& cpu, GuestThread* thread);
  uint32_t guest_page_size() const { return guest_page_size_; }
  void SetGuestPageSize(uint32_t page_size);

 private:
  GuestSyscallResult DispatchFutex(const Arguments& arguments, A64Cpu& cpu,
                                   GuestThread* thread);
  GuestSyscallResult OpenAt(const Arguments& arguments);
  GuestSyscallResult Read(uint64_t fd, uint64_t address, uint64_t count);
  GuestSyscallResult Write(uint64_t fd, uint64_t address, uint64_t count);
  GuestSyscallResult Pread(uint64_t fd, uint64_t address, uint64_t count,
                           uint64_t offset);
  GuestSyscallResult Pwrite(uint64_t fd, uint64_t address, uint64_t count,
                            uint64_t offset);
  GuestSyscallResult Close(uint64_t fd);
  GuestSyscallResult Lseek(uint64_t fd, int64_t offset, int whence);
  GuestSyscallResult Fstat(uint64_t fd, uint64_t output);
  GuestSyscallResult StatAt(const Arguments& arguments);
  GuestSyscallResult Mmap(const Arguments& arguments);
  GuestSyscallResult Munmap(uint64_t address, uint64_t length);
  GuestSyscallResult Mprotect(uint64_t address, uint64_t length,
                              int protection);
  GuestSyscallResult Msync(uint64_t address, uint64_t length, int flags);
  GuestSyscallResult Fcntl(uint64_t fd, int command, uint64_t argument);
  GuestSyscallResult Dup(uint64_t fd);
  GuestSyscallResult Dup3(uint64_t old_fd, uint64_t new_fd);
  GuestSyscallResult Pipe2(uint64_t output, int flags);
  GuestSyscallResult Socket(int domain, int type, int protocol);
  GuestSyscallResult SocketPair(uint64_t output, int domain, int type,
                                int protocol);
  GuestSyscallResult Shutdown(uint64_t guest_fd, int how);
  GuestSyscallResult ClockGettime(int clock_id, uint64_t output);
  GuestSyscallResult Getrandom(uint64_t output, uint64_t length);
  GuestSyscallResult MemfdCreate(uint64_t name_address);
  GuestSyscallResult FaccessAt(const Arguments& arguments);
  GuestSyscallResult ReadlinkAt(const Arguments& arguments);
  GuestSyscallResult Ftruncate(uint64_t fd, uint64_t length);

  int HostFd(uint64_t guest_fd) const;
  uint64_t AddGuestFd(int host_fd, bool owned);
  std::string ReadString(uint64_t address, uint64_t limit = 1u << 20) const;

  struct FdEntry {
    int host_fd = -1;
    bool owned = false;
  };

  GuestAddressSpace& address_space_;
  GuestThreadManager& threads_;
  uint32_t guest_page_size_ = 4096;
  mutable std::mutex fd_mutex_;
  std::map<uint64_t, FdEntry> files_;
};

}  // namespace dexvm::nativevm
