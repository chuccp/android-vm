#pragma once

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <dirent.h>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>

#include "nativevm/fork_mutex_reset.h"
#include "nativevm/vm_thread.h"

namespace nestvm::nativevm {

class GuestSignalDispatcher;

namespace syscall_numbers {
inline constexpr uint64_t kGetcwd = 17;
inline constexpr uint64_t kPoll = 7;
inline constexpr uint64_t kPpoll = 73;
inline constexpr uint64_t kEventFd2 = 19;
inline constexpr uint64_t kEpollCreate1 = 20;
inline constexpr uint64_t kEpollCtl = 21;
inline constexpr uint64_t kEpollPwait = 22;
inline constexpr uint64_t kPselect6 = 72;
inline constexpr uint64_t kSignalFd4 = 74;
inline constexpr uint64_t kRtSigaction = 134;
inline constexpr uint64_t kRtSigprocmask = 135;
inline constexpr uint64_t kTimerFdCreate = 85;
inline constexpr uint64_t kTimerFdSettime = 86;
inline constexpr uint64_t kTimerFdGettime = 87;
inline constexpr uint64_t kInotifyInit = 26;
inline constexpr uint64_t kInotifyAddWatch = 27;
inline constexpr uint64_t kInotifyRmWatch = 28;
inline constexpr uint64_t kIoctl = 29;
inline constexpr uint64_t kDup = 23;
inline constexpr uint64_t kDup3 = 24;
inline constexpr uint64_t kFcntl = 25;
inline constexpr uint64_t kMknodAt = 33;
inline constexpr uint64_t kMkdirAt = 34;
inline constexpr uint64_t kUnlinkAt = 35;
inline constexpr uint64_t kSymlinkAt = 36;
inline constexpr uint64_t kLinkAt = 37;
inline constexpr uint64_t kRenameAt = 38;
inline constexpr uint64_t kStatfs = 43;
inline constexpr uint64_t kFstatfs = 44;
inline constexpr uint64_t kFtruncate = 46;
inline constexpr uint64_t kFaccessAt = 48;
inline constexpr uint64_t kFchmodAt = 53;
inline constexpr uint64_t kFchownAt = 54;
inline constexpr uint64_t kOpenAt = 56;
inline constexpr uint64_t kClose = 57;
inline constexpr uint64_t kPipe2 = 59;
inline constexpr uint64_t kGetdents64 = 61;
inline constexpr uint64_t kLseek = 62;
inline constexpr uint64_t kRead = 63;
inline constexpr uint64_t kWrite = 64;
inline constexpr uint64_t kReadv = 65;
inline constexpr uint64_t kWritev = 66;
inline constexpr uint64_t kPread = 67;
inline constexpr uint64_t kPwrite = 68;
inline constexpr uint64_t kPreadv = 69;
inline constexpr uint64_t kPwritev = 70;
inline constexpr uint64_t kSendfile = 71;
inline constexpr uint64_t kReadlinkAt = 78;
inline constexpr uint64_t kNewfstatat = 79;
inline constexpr uint64_t kFstat = 80;
inline constexpr uint64_t kFallocate = 47;
inline constexpr uint64_t kNanosleep = 101;
inline constexpr uint64_t kClockGettime = 113;
inline constexpr uint64_t kClockGetres = 114;
inline constexpr uint64_t kClockNanosleep = 115;
inline constexpr uint64_t kPtrace = 117;
inline constexpr uint64_t kSchedSetAffinity = 122;
inline constexpr uint64_t kSchedGetAffinity = 123;
inline constexpr uint64_t kSchedYield = 124;
inline constexpr uint64_t kSetregid = 143;
inline constexpr uint64_t kSetgid = 144;
inline constexpr uint64_t kSetreuid = 145;
inline constexpr uint64_t kSetuid = 146;
inline constexpr uint64_t kSetresuid = 147;
inline constexpr uint64_t kGetresuid = 148;
inline constexpr uint64_t kSetresgid = 149;
inline constexpr uint64_t kGetresgid = 150;
inline constexpr uint64_t kSetfsuid = 151;
inline constexpr uint64_t kSetfsgid = 152;
inline constexpr uint64_t kGetgroups = 153;
inline constexpr uint64_t kSetgroups = 159;
inline constexpr uint64_t kUname = 160;
inline constexpr uint64_t kUmask = 166;
inline constexpr uint64_t kPrctl = 167;
inline constexpr uint64_t kGetcpu = 168;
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
inline constexpr uint64_t kBind = 200;
inline constexpr uint64_t kListen = 201;
inline constexpr uint64_t kAccept = 202;
inline constexpr uint64_t kConnect = 203;
inline constexpr uint64_t kGetsockname = 204;
inline constexpr uint64_t kGetpeername = 205;
inline constexpr uint64_t kSendto = 206;
inline constexpr uint64_t kRecvfrom = 207;
inline constexpr uint64_t kSetsockopt = 208;
inline constexpr uint64_t kGetsockopt = 209;
inline constexpr uint64_t kShutdown = 210;
inline constexpr uint64_t kSendmsg = 211;
inline constexpr uint64_t kRecvmsg = 212;
inline constexpr uint64_t kAccept4 = 242;
inline constexpr uint64_t kRecvmmsg = 243;
inline constexpr uint64_t kMunmap = 215;
inline constexpr uint64_t kMremap = 216;
inline constexpr uint64_t kMmap = 222;
inline constexpr uint64_t kMprotect = 226;
inline constexpr uint64_t kMsync = 227;
inline constexpr uint64_t kMadvise = 233;
inline constexpr uint64_t kFadvise64 = 223;
inline constexpr uint64_t kReadahead = 213;
inline constexpr uint64_t kGetrandom = 278;
inline constexpr uint64_t kMemfdCreate = 279;
inline constexpr uint64_t kSendmmsg = 269;
inline constexpr uint64_t kRenameAt2 = 276;
inline constexpr uint64_t kPreadv2 = 286;
inline constexpr uint64_t kPwritev2 = 287;
inline constexpr uint64_t kStatx = 291;
inline constexpr uint64_t kFchmodAt2 = 452;
inline constexpr uint64_t kCloseRange = 436;
inline constexpr uint64_t kOpenAt2 = 437;
inline constexpr uint64_t kFaccessAt2 = 439;
inline constexpr uint64_t kEpollPwait2 = 441;
inline constexpr uint64_t kSync = 81;
inline constexpr uint64_t kFsync = 82;
inline constexpr uint64_t kFdatasync = 83;
inline constexpr uint64_t kUtimensat = 88;
inline constexpr uint64_t kCopyFileRange = 285;
} // namespace syscall_numbers

inline std::string GuestProcessStat(uint32_t pid, uint32_t parent_pid,
                                    uint32_t group_id, uint32_t session_id,
                                    const std::string &name) {
  std::string comm = name;
  for (char &ch : comm) {
    if (ch == ')' || ch == '\n') ch = '_';
  }
  // Values after `sid` are stable placeholders because no host scheduler state
  // is exposed to the Guest.
  return std::to_string(pid) + " (" + comm + ") S " +
         std::to_string(parent_pid) + " " + std::to_string(group_id) + " " +
         std::to_string(session_id) +
         " 0 -1 0 0 0 0 0 0 0 0 20 0 1 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 "
         "0 0 0 0 0 0 0 0 0 0\n";
}

inline std::string GuestNamespaceIdentity(uint32_t tgid, uint32_t pid,
                                          uint32_t group_id,
                                          uint32_t session_id) {
  return "NStgid:\t" + std::to_string(tgid) +
         "\nNSpid:\t" + std::to_string(pid) +
         "\nNSpgid:\t" + std::to_string(group_id) +
         "\nNSsid:\t" + std::to_string(session_id) + "\n";
}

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

  GuestSyscallDispatcher(GuestAddressSpace &address_space,
                         GuestThreadManager &threads,
                         uint32_t guest_page_size = 4096);
  GuestSyscallDispatcher(const GuestSyscallDispatcher &) = delete;
  GuestSyscallDispatcher &operator=(const GuestSyscallDispatcher &) = delete;

  GuestSyscallResult Dispatch(uint64_t number, const Arguments &arguments,
                              A64Cpu &cpu, GuestThread *thread);
  std::vector<uint64_t> GuestFdNumbers() const;
  void SetPathMapping(std::string package_name, std::string data_root,
                      std::string host_apk_path = {}) {
    path_package_name_ = std::move(package_name);
    path_data_root_ = std::move(data_root);
    path_host_apk_path_ = std::move(host_apk_path);
    path_guest_cwd_ = "/tmp";
  }
  void SetProcessIdentity(uint32_t process_pid, uint32_t parent_process_pid,
                          uint32_t process_uid, uint32_t process_group_id = 0,
                          uint32_t process_session_id = 0) {
    process_virtual_pid_ = process_pid;
    process_virtual_parent_pid_ = parent_process_pid;
    process_virtual_uid_ = process_uid;
    process_virtual_group_id_ =
        process_group_id != 0 ? process_group_id : process_pid;
    process_virtual_session_id_ =
        process_session_id != 0 ? process_session_id : process_pid;
  }
  void SetForkedChild(bool forked) { path_forked_child_ = forked; }
  uint32_t guest_page_size() const { return guest_page_size_; }
  void SetGuestPageSize(uint32_t page_size);
  void SetSignalDispatcher(GuestSignalDispatcher *signals) {
    signals_ = signals;
  }
  GuestSyscallResult RtSigaction(uint64_t signal_number, uint64_t act_address,
                                 uint64_t old_address, uint64_t sigset_size);
  GuestSyscallResult RtSigprocmask(uint64_t how, uint64_t set_address,
                                   uint64_t old_address, uint64_t sigset_size);
  GuestSyscallResult PSelect(uint64_t nfds, uint64_t read_set,
                             uint64_t write_set, uint64_t except_set,
                             uint64_t timeout, bool timeout_is_timespec,
                             uint64_t sigmask);
  int ResolveHostPath(uint64_t dirfd, const std::string &guest_path,
                      bool follow_final, bool write_access,
                      std::string *host_path,
                      std::string *resolved_guest_path = nullptr) const;
  int ChangeDirectory(const std::string &guest_path);
  GuestSyscallResult IsTerminal(uint64_t guest_fd) const;
  GuestSyscallResult FchmodFd(uint64_t guest_fd, uint32_t mode) const;
  GuestSyscallResult Fstatfs(uint64_t guest_fd, uint64_t output) const;
  GuestSyscallResult Fsync(uint64_t guest_fd, bool data_only) const;
  GuestSyscallResult Fallocate(uint64_t guest_fd, int mode, uint64_t offset,
                               uint64_t length);
  GuestSyscallResult Fadvise(uint64_t guest_fd, uint64_t offset,
                             uint64_t length, int advice) const;
  GuestSyscallResult Readahead(uint64_t guest_fd, uint64_t offset,
                               uint64_t length) const;
  GuestSyscallResult ValidateFd(uint64_t guest_fd) const;
  GuestSyscallResult DuplicateHostFd(uint64_t guest_fd) const;
  int HostFd(uint64_t guest_fd) const;
  uint64_t GuestFdForHostFd(int host_fd) const;
  GuestSyscallResult Sendfile(uint64_t out_fd, uint64_t in_fd,
                              uint64_t offset_address, uint64_t count);
  GuestSyscallResult CopyFileRange(uint64_t in_fd, uint64_t in_offset_address,
                                   uint64_t out_fd,
                                   uint64_t out_offset_address, uint64_t count,
                                   uint64_t flags);
  GuestSyscallResult CreateAshmem(uint64_t name_address, uint64_t size);
  GuestSyscallResult AshmemGetSize(uint64_t guest_fd);
  GuestSyscallResult AshmemSetProt(uint64_t guest_fd, uint64_t protection);
  uint32_t Umask(uint32_t mask);
  uint32_t GuestCreationMode(uint32_t mode) const {
    return mode & ~process_umask_;
  }
  uint64_t RegisterGuestFd(int host_fd, bool owned, std::string guest_path,
                           int flags) {
    return AddGuestFd(host_fd, owned, std::move(guest_path), flags);
  }

private:
  struct TimerState;
  struct ResolvedPath {
    std::string guest_path;
    std::string host_path;
    int error = 0;
  };
  GuestSyscallResult DispatchFutex(const Arguments &arguments, A64Cpu &cpu,
                                   GuestThread *thread);
  GuestSyscallResult OpenAt(const Arguments &arguments);
  GuestSyscallResult OpenAt2(const Arguments &arguments);
  GuestSyscallResult MknodAt(const Arguments &arguments);
  GuestSyscallResult Read(uint64_t fd, uint64_t address, uint64_t count);
  GuestSyscallResult Write(uint64_t fd, uint64_t address, uint64_t count);
  GuestSyscallResult Pread(uint64_t fd, uint64_t address, uint64_t count,
                           uint64_t offset);
  GuestSyscallResult Pwrite(uint64_t fd, uint64_t address, uint64_t count,
                            uint64_t offset);
  GuestSyscallResult Readv(uint64_t fd, uint64_t vectors, uint64_t count,
                           uint64_t offset, bool positioned);
  GuestSyscallResult Writev(uint64_t fd, uint64_t vectors, uint64_t count,
                            uint64_t offset, bool positioned);
  GuestSyscallResult Getdents64(uint64_t fd, uint64_t output, uint64_t count);
  GuestSyscallResult Close(uint64_t fd);
  GuestSyscallResult CloseRange(uint64_t first, uint64_t last,
                                uint32_t flags);
  GuestSyscallResult Lseek(uint64_t fd, int64_t offset, int whence);
  GuestSyscallResult Fstat(uint64_t fd, uint64_t output);
  GuestSyscallResult StatAt(const Arguments &arguments);
  GuestSyscallResult Statx(const Arguments &arguments);
  GuestSyscallResult OpenAshmem(int flags);
  GuestSyscallResult Mmap(const Arguments &arguments);
  GuestSyscallResult Munmap(uint64_t address, uint64_t length);
  GuestSyscallResult Mremap(const Arguments &arguments);
  GuestSyscallResult Mprotect(uint64_t address, uint64_t length,
                              int protection);
  GuestSyscallResult Msync(uint64_t address, uint64_t length, int flags);
  GuestSyscallResult Fcntl(uint64_t fd, int command, uint64_t argument);
  GuestSyscallResult Dup(uint64_t fd);
  GuestSyscallResult Dup3(uint64_t old_fd, uint64_t new_fd, int flags);
  GuestSyscallResult Pipe2(uint64_t output, int flags);
  GuestSyscallResult Socket(int domain, int type, int protocol);
  GuestSyscallResult SocketPair(uint64_t output, int domain, int type,
                                int protocol);
  GuestSyscallResult Bind(uint64_t guest_fd, uint64_t address,
                          uint64_t address_length);
  GuestSyscallResult Listen(uint64_t guest_fd, int backlog);
  GuestSyscallResult Accept(uint64_t guest_fd, uint64_t address,
                            uint64_t address_length, bool peer = false,
                            int flags = 0);
  GuestSyscallResult SocketName(uint64_t guest_fd, uint64_t address,
                                uint64_t address_length, bool peer);
  GuestSyscallResult Connect(uint64_t guest_fd, uint64_t address,
                             uint64_t address_length);
  GuestSyscallResult SendTo(uint64_t guest_fd, uint64_t buffer, uint64_t length,
                            int flags, uint64_t address,
                            uint64_t address_length, bool receive);
  GuestSyscallResult Poll(uint64_t fds, uint64_t count, int timeout);
  GuestSyscallResult PPoll(uint64_t fds, uint64_t count, uint64_t timeout,
                           uint64_t sigmask);
  GuestSyscallResult EpollCreate(int flags);
  GuestSyscallResult EpollCtl(uint64_t epoll_fd, int operation,
                              uint64_t target_fd, uint64_t event);
  // 非阻塞 fd 读到/写到 EAGAIN 时调用：清除该 fd 在 ET epoll 中的“已上报”
  // 边沿标记，下一次可读/可写才会再次上报（否则后续数据到达会被误吞）。
  void NotifyFdWouldBlock(uint64_t guest_fd, uint32_t clear_events);
  GuestSyscallResult EpollWait(uint64_t epoll_fd, uint64_t events,
                               int max_events, int timeout);
  GuestSyscallResult EpollPwait2(uint64_t epoll_fd, uint64_t events,
                                 int max_events, uint64_t timeout,
                                 uint64_t sigmask);
  GuestSyscallResult EventFd(uint64_t initial_value, int flags);
  GuestSyscallResult TimerFdCreate(int clock_id, int flags);
  GuestSyscallResult TimerFdSetTime(uint64_t timer_fd, int flags,
                                    uint64_t new_value,
                                    uint64_t old_value);
  GuestSyscallResult TimerFdGetTime(uint64_t timer_fd, uint64_t output);
  GuestSyscallResult SignalFd(int fd, uint64_t mask_address, int flags);
  GuestSyscallResult SendMsg(uint64_t guest_fd, uint64_t message,
                             int flags);
  GuestSyscallResult RecvMsg(uint64_t guest_fd, uint64_t message,
                             int flags);
  GuestSyscallResult SendMmsg(uint64_t guest_fd, uint64_t messages,
                              uint64_t count, int flags);
  GuestSyscallResult RecvMmsg(uint64_t guest_fd, uint64_t messages,
                              uint64_t count, int flags, uint64_t timeout);
  GuestSyscallResult SetSockOpt(uint64_t guest_fd, int level, int option,
                                uint64_t value, uint64_t length, bool get);
  GuestSyscallResult Shutdown(uint64_t guest_fd, int how);
  GuestSyscallResult ClockGettime(int clock_id, uint64_t output);
  GuestSyscallResult ClockGetres(int clock_id, uint64_t output);
  GuestSyscallResult ClockNanosleep(int clock_id, int flags,
                                    uint64_t request, uint64_t remain,
                                    GuestThread *thread);
  GuestSyscallResult SchedSetAffinity(uint64_t pid, uint64_t size,
                                      uint64_t mask);
  GuestSyscallResult SchedGetAffinity(uint64_t pid, uint64_t size,
                                      uint64_t mask);
  GuestSyscallResult Getcpu(uint64_t cpu_address, uint64_t node_address);
  GuestSyscallResult Getrandom(uint64_t output, uint64_t length);
  GuestSyscallResult MemfdCreate(uint64_t name_address, int flags);
  GuestSyscallResult FaccessAt(const Arguments &arguments);
  GuestSyscallResult ReadlinkAt(const Arguments &arguments);
  GuestSyscallResult SymlinkAt(const Arguments &arguments);
  GuestSyscallResult LinkAt(const Arguments &arguments);
  GuestSyscallResult FchmodAt(const Arguments &arguments, bool flags_supported);
  GuestSyscallResult FchownAt(const Arguments &arguments);
  GuestSyscallResult Statfs(const Arguments &arguments);
  GuestSyscallResult Utimensat(const Arguments &arguments);
  GuestSyscallResult RenameAt(const Arguments &arguments, bool rename_at_2);
  GuestSyscallResult Ftruncate(uint64_t fd, uint64_t length);
  GuestSyscallResult Ioctl(uint64_t guest_fd, uint64_t request,
                           uint64_t argument);
  GuestSyscallResult InotifyInit(int flags);
  GuestSyscallResult InotifyAddWatch(uint64_t guest_fd, uint64_t path_address,
                                     uint32_t mask);
  GuestSyscallResult InotifyRmWatch(uint64_t guest_fd, int watch);
  void RefreshTimer(TimerState &timer,
                    std::chrono::steady_clock::time_point now);
  int TimerPollTimeout(const std::shared_ptr<TimerState> &timer,
                       std::chrono::steady_clock::time_point now,
                       int requested_timeout);
  bool TimerReadable(const std::shared_ptr<TimerState> &timer,
                     std::chrono::steady_clock::time_point now);

  uint64_t AddGuestFd(int host_fd, bool owned,
                      std::string guest_path = {}, int flags = 0);
  uint32_t GuestUid() const;
  uint32_t GuestGid() const;
  std::string ReadString(uint64_t address, uint64_t limit = 1u << 20) const;
  ResolvedPath ResolvePath(uint64_t dirfd, const std::string &path,
                           bool follow_final, bool write_access) const;
  bool ProjectProcessFile(const std::string &path, std::string *bytes);

  struct EventState {
    std::mutex mutex;
    std::condition_variable changed;
    uint64_t counter = 0;
    bool semaphore = false;
  };

  struct TimerState {
    std::mutex mutex;
    std::condition_variable changed;
    bool armed = false;
    bool interval_timer = false;
    uint64_t expirations = 0;
    int clock_id = 1;
    std::chrono::steady_clock::time_point next{};
    std::chrono::nanoseconds interval{0};
  };

  struct SignalFdState {
    uint64_t mask = 0;
  };

  struct AshmemState {
    std::mutex mutex;
    std::string name = "dev/ashmem";
    size_t size = 0;
    uint64_t protection = 0x3;
  };

  struct MemfdState {
    std::mutex mutex;
    uint32_t seals = 0;
    bool allow_sealing = false;
  };

  enum class VirtualDevice {
    kNone,
    kFull,
  };

  struct FdEntry {
    int host_fd = -1;
    bool owned = false;
    DIR *directory = nullptr;
    std::string virtual_data;
    size_t virtual_offset = 0;
    std::string guest_path;
    std::vector<std::string> virtual_names;
    size_t virtual_index = 0;
    bool virtual_directory = false;
    int flags = 0;
    bool close_on_exec = false;
    bool epoll = false;
    std::shared_ptr<EventState> event;
    std::shared_ptr<TimerState> timer;
    std::shared_ptr<SignalFdState> signal_fd;
    std::shared_ptr<AshmemState> ashmem;
    std::shared_ptr<MemfdState> memfd;
    VirtualDevice device = VirtualDevice::kNone;
  };

  struct EpollInterest {
    uint32_t events = 0;
    uint64_t data = 0;
    uint32_t edge_reported = 0;
  };

  GuestAddressSpace &address_space_;
  GuestThreadManager &threads_;
  uint32_t guest_page_size_ = 4096;
  uint32_t process_umask_ = 0022;
  mutable std::mutex fd_mutex_;
  std::map<uint64_t, FdEntry> files_;
  std::map<uint64_t, std::map<uint64_t, EpollInterest>> epoll_sets_;
  GuestSignalDispatcher *signals_ = nullptr;
  std::string path_package_name_;
  std::string path_data_root_;
  std::string path_host_apk_path_;
  std::string path_guest_cwd_ = "/tmp";
  uint32_t process_virtual_pid_ = 0;
  uint32_t process_virtual_parent_pid_ = 0;
  // PTRACE_TRACEME state: an untraced guest process may hand itself to its
  // parent once; a second TRACEME reports EPERM like Linux.
  bool ptrace_self_traced_ = false;
  // Guest children currently attached through ptrace (SEIZE/ATTACH until
  // DETACH). Guest pids are virtualized, so the VM models the attach state
  // instead of handing host processes to the host tracer.
  std::set<uint32_t> ptrace_attached_children_;
  uint32_t process_virtual_uid_ = 0;
  uint32_t process_virtual_group_id_ = 0;
  uint32_t process_virtual_session_id_ = 0;
  bool path_forked_child_ = false;

 public:
  void ResetMutexesAfterForkChild() {
    ResetMutexAfterForkChild(fd_mutex_);
    for (auto &entry : files_) {
      if (entry.second.event) ResetMutexAfterForkChild(entry.second.event->mutex);
      if (entry.second.timer) ResetMutexAfterForkChild(entry.second.timer->mutex);
      if (entry.second.ashmem) ResetMutexAfterForkChild(entry.second.ashmem->mutex);
      if (entry.second.memfd) ResetMutexAfterForkChild(entry.second.memfd->mutex);
    }
  }
};

} // namespace nestvm::nativevm
