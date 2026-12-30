#pragma once

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <unistd.h>
#if __has_include(<sys/inotify.h>)
#include <sys/inotify.h>
#define NESTVM_HAS_INOTIFY 1
#else
#define NESTVM_HAS_INOTIFY 0
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>
#include <thread>
#include <vector>

#include "nativevm/syscall_runtime.h"

namespace nestvm::nativevm::syscall_internal {

using namespace syscall_numbers;

constexpr int kLinuxOAccMode = 0x3;
constexpr int kLinuxOCreat = 0100;
constexpr int kLinuxOExcl = 0200;
constexpr int kLinuxOTrunc = 01000;
constexpr int kLinuxOAppend = 02000;
constexpr int kLinuxONonblock = 04000;
constexpr int kLinuxODirectory = 040000;
constexpr int kLinuxOTmpfileBit = 020000000;  // __O_TMPFILE（arm64 asm-generic）
constexpr int kLinuxONofollow = 0400000;
constexpr int kLinuxOCloexec = 02000000;
constexpr int kGuestSockNonblock = 00004000;
constexpr int kGuestSockCloexec = 02000000;
constexpr uint32_t kGuestEpollIn = 0x001;
constexpr uint32_t kGuestEpollOut = 0x004;
constexpr uint32_t kGuestEpollErr = 0x008;
constexpr uint32_t kGuestEpollHup = 0x010;
constexpr int kGuestFDupFd = 0;
constexpr int kGuestFGetFd = 1;
constexpr int kGuestFSetFd = 2;
constexpr int kGuestFGetFl = 3;
constexpr int kGuestFSetFl = 4;
constexpr int kGuestFGetLk = 5;
constexpr int kGuestFSetLk = 6;
constexpr int kGuestFSetLkW = 7;
constexpr int kGuestFGetLk64 = 12;
constexpr int kGuestFSetLk64 = 13;
constexpr int kGuestFSetLkW64 = 14;
constexpr int kGuestFDupFdCloexec = 1030;
constexpr int kGuestFAddSeals = 1033;
constexpr int kGuestFGetSeals = 1034;
constexpr int kGuestFdCloexec = 1;
constexpr uint32_t kMemfdSealSeal = 0x0001;
constexpr uint32_t kMemfdSealShrink = 0x0002;
constexpr uint32_t kMemfdSealGrow = 0x0004;
constexpr uint32_t kMemfdSealWrite = 0x0008;
constexpr uint32_t kMemfdSealFutureWrite = 0x0010;
constexpr int kLinuxAtRemoveDir = 0x200;
constexpr int kLinuxAtEaccess = 0x200;
constexpr int kLinuxAtSymlinkNofollow = 0x100;
constexpr int kLinuxAtSymlinkFollow = 0x400;
constexpr int kLinuxAtEmptyPath = 0x1000;
constexpr int kLinuxMapShared = 0x01;
constexpr int kLinuxMapPrivate = 0x02;
constexpr int kLinuxMapFixed = 0x10;
constexpr int kLinuxMapAnonymous = 0x20;
constexpr int kLinuxProtRead = 0x1;
constexpr int kLinuxProtWrite = 0x2;
constexpr int kLinuxProtExec = 0x4;
constexpr size_t kAshMemNameLength = 256;
constexpr unsigned long kAshMemSetName = 0x40107701;
constexpr unsigned long kAshMemGetName = 0x80107702;
constexpr unsigned long kAshMemSetSize = 0x40087703;
constexpr unsigned long kAshMemGetSize = 0x7704;
constexpr unsigned long kAshMemSetProtMask = 0x40087705;
constexpr unsigned long kAshMemGetProtMask = 0x7706;
constexpr unsigned long kAshMemPin = 0x40087707;
constexpr unsigned long kAshMemUnpin = 0x40087708;
constexpr unsigned long kAshMemGetPinStatus = 0x7709;
constexpr unsigned long kAshMemPurgeAllCaches = 0x770a;
constexpr unsigned long kAshMemGetFileId = 0x8008770b;

struct GuestIoVec {
  uint64_t base;
  uint64_t length;
};

struct GuestMsgHdr {
  uint64_t name;
  uint32_t name_length;
  uint32_t name_padding;
  uint64_t iov;
  uint64_t iov_length;
  uint64_t control;
  uint64_t control_length;
  uint32_t flags;
  uint32_t flags_padding;
};

struct GuestMmsgHdr {
  GuestMsgHdr message;
  uint32_t message_length;
  uint32_t padding;
};

struct GuestControlHeader {
  uint64_t length;
  int32_t level;
  int32_t type;
};

// arm64 bionic 的 struct epoll_event 与内核 UAPI 一致：4 字节 events
// 后跟 4 字节对齐填充，data 位于偏移 8，总大小 16 字节（只有 x86_64
// 才使用 packed 的 12 字节布局）。Guest 是 aarch64，之前误用 packed
// 12 字节会把 data 指针/文件描述符读错，导致 epoll 事件分发拿到垃圾值。
struct GuestEpollEvent {
  uint32_t events;
  uint32_t padding;
  uint64_t data;
};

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

static_assert(sizeof(GuestIoVec) == 16, "Guest iovec ABI changed");
static_assert(sizeof(GuestMsgHdr) == 56, "Guest msghdr ABI changed");
static_assert(sizeof(GuestMmsgHdr) == 64, "Guest mmsghdr ABI changed");
static_assert(sizeof(GuestControlHeader) == 16,
              "Guest cmsghdr ABI changed");
static_assert(sizeof(GuestEpollEvent) == 16,
              "Guest epoll_event ABI changed");
static_assert(offsetof(GuestEpollEvent, data) == 8,
              "Guest epoll_event data offset ABI changed");
static_assert(sizeof(GuestStatFs) == 120, "Guest statfs ABI changed");

constexpr size_t GuestControlAlign(size_t length) {
  return (length + sizeof(uint64_t) - 1) & ~(sizeof(uint64_t) - 1);
}

inline int HostOpenFlags(int guest_flags) {
  int flags = guest_flags & kLinuxOAccMode;
  if ((guest_flags & kLinuxOCreat) != 0) flags |= O_CREAT;
  if ((guest_flags & kLinuxOExcl) != 0) flags |= O_EXCL;
  if ((guest_flags & kLinuxOTrunc) != 0) flags |= O_TRUNC;
  if ((guest_flags & kLinuxOAppend) != 0) flags |= O_APPEND;
  if ((guest_flags & kLinuxONonblock) != 0) flags |= O_NONBLOCK;
  if ((guest_flags & kLinuxODirectory) != 0) flags |= O_DIRECTORY;
  // Linux O_TMPFILE = __O_TMPFILE | O_DIRECTORY（arm64 数值与 host 不同，逐位
  // 翻译时容易丢失 __O_TMPFILE 位，导致 guest 打开匿名临时文件变成打开目录
  // 而 EISDIR，随后 linkat(AT_EMPTY_PATH) 落盘全部失败）。
  if ((guest_flags & kLinuxOTmpfileBit) != 0 &&
      (guest_flags & kLinuxODirectory) != 0) {
    flags |= O_TMPFILE;
  }
  if ((guest_flags & kLinuxONofollow) != 0) flags |= O_NOFOLLOW;
  if ((guest_flags & kLinuxOCloexec) != 0) flags |= O_CLOEXEC;
  return flags;
}

inline int HostProtection(int guest_protection) {
  int protection = PROT_NONE;
  if ((guest_protection & kLinuxProtRead) != 0) protection |= PROT_READ;
  if ((guest_protection & kLinuxProtWrite) != 0) {
    protection |= PROT_WRITE;
    // Linux/arm64 的页表不存在只写权限：mmap/mprotect 请求 PROT_WRITE 时
    // 映射实际可读可写（bionic 原生库常以 PROT_WRITE|MAP_SHARED 建共享缓存
    // 后直接读取）。guest 地址空间权限判定需同口径，否则 memcpy 等会误判
    // 为不可读（实证：libAliHALogEngine cache mmap 614400 后 memcpy fault）。
    protection |= PROT_READ;
  }
  if ((guest_protection & kLinuxProtExec) != 0) {
    // guest 也可能请求可执行映射（例如 native 库自己的 JIT/自修改代码）：
    // 直执行模块会真的跳进这块内存，必须保留 PROT_EXEC，否则库写入合法代码后
    // 跳转会以 SEGV_ACCERR 崩溃（实测）。
    protection |= PROT_READ | PROT_EXEC;
  }
  return protection;
}

inline uint64_t AlignUp(uint64_t value, uint64_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

inline bool IsAtFdcwd(uint64_t value) {
  return value == static_cast<uint64_t>(-100) ||
         value == static_cast<uint32_t>(-100);
}

inline void WriteGuestStat(GuestAddressSpace &space, uint64_t output,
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

inline std::string ReadHostText(const std::string &path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return {};
  std::string result;
  std::array<char, 4096> buffer{};
  ssize_t count = 0;
  while ((count = ::read(fd, buffer.data(), buffer.size())) > 0) {
    result.append(buffer.data(), static_cast<size_t>(count));
  }
  ::close(fd);
  return result;
}

inline std::string GuestMappingLabel(const GuestRange &range) {
  auto visible_label = [](const std::string &name) -> std::string {
    if (name.empty()) return "";
    if (name.find("@classes.dex") != std::string::npos) {
      return "[anon:dalvik-classes.dex extracted in memory from base.apk]";
    }
    if (name.rfind("guest-", 0) == 0 || name.find("nestvm") != std::string::npos) {
      return "[anon:libc_malloc]";
    }
    return name;
  };
  switch (range.kind) {
  case GuestMemoryKind::kModuleImage:
    return range.name.empty() ? "" : visible_label(range.name);
  case GuestMemoryKind::kStack:
    return "[anon:stack_and_tls]";
  case GuestMemoryKind::kHeap:
    return "[heap]";
  case GuestMemoryKind::kTls:
    return "[anon:stack_and_tls]";
  case GuestMemoryKind::kJitMetadata:
    return "[anon:dalvik-jit-code-cache]";
  case GuestMemoryKind::kGuard:
  case GuestMemoryKind::kIo:
    return "[anon:libc_malloc]";
  case GuestMemoryKind::kGeneric:
    return visible_label(range.name);
  }
  return "[anon:libc_malloc]";
}

inline std::string GuestMapsDocument(const GuestAddressSpace &space,
                                     bool smaps = false) {
  std::ostringstream output;
  const std::vector<GuestRange> ranges = space.SnapshotRanges();
  for (const GuestRange &range : ranges) {
    if (range.begin >= range.end) continue;
    const bool module_hole =
        range.kind == GuestMemoryKind::kModuleImage && range.protection == 0;
    char permissions[5] = {(range.protection & PROT_READ) != 0 ? 'r' : '-',
                           (range.protection & PROT_WRITE) != 0 ? 'w' : '-',
                           (range.protection & PROT_EXEC) != 0 ? 'x' : '-',
                           'p', '\0'};
    char prefix[160];
    if (module_hole || !range.has_file_identity) {
      std::snprintf(prefix, sizeof(prefix),
                    "%012llx-%012llx %s %08llx 00:00 0 ",
                    static_cast<unsigned long long>(range.begin),
                    static_cast<unsigned long long>(range.end), permissions,
                    module_hole
                        ? 0ULL
                        : static_cast<unsigned long long>(range.file_offset));
    } else {
      std::snprintf(prefix, sizeof(prefix),
                    "%012llx-%012llx %s %08llx %02x:%02x %llu ",
                    static_cast<unsigned long long>(range.begin),
                    static_cast<unsigned long long>(range.end), permissions,
                    static_cast<unsigned long long>(range.file_offset),
                    range.dev_major, range.dev_minor,
                    static_cast<unsigned long long>(range.inode));
    }
    // 真实内核保留的 PT_LOAD 保护空洞显示为独立的 ---p 匿名 VMA（无路径），
    // 与文件映射段之间的地址间隙一致。
    output << prefix << (module_hole ? std::string() : GuestMappingLabel(range))
           << '\n';
    if (smaps) {
      output << "Size:              " << ((range.end - range.begin) / 1024)
             << " kB\n"
             << "Rss:               0 kB\n"
             << "Pss:               0 kB\n";
    }
  }
  return output.str();
}

inline std::string GuestCpuInfoDocument() {
  // AOSP arm64 进程看到的 /proc/cpuinfo：按 AArch64 指令集特性投影。
  std::string output;
  long online = ::sysconf(_SC_NPROCESSORS_ONLN);
  const int cpu_count = static_cast<int>(online > 0 && online <= 64 ? online : 8);
  for (int cpu = 0; cpu < cpu_count; ++cpu) {
    output += "processor\t: " + std::to_string(cpu) + "\n";
    output += "BogoMIPS\t: 38.40\n";
    output +=
        "Features\t: fp asimd evtstrm aes pmull sha1 sha2 crc32 atomics "
        "fphp asimdhp cpuid asimdrdm lrcpc dcpop asimddp\n";
    output += "CPU implementer\t: 0x41\n";
    output += "CPU architecture: 8\n";
    output += "CPU variant\t: 0x1\n";
    output += "CPU part\t: 0xd05\n";
    output += "CPU revision\t: 0\n\n";
  }
  return output;
}

inline std::string GuestMountInfoDocument(const std::string &package_name) {
  const std::string data = "/data/user/0/" + package_name;
  const std::string external =
      "/storage/emulated/0/Android/data/" + package_name;
  return "1 0 0:1 / / rw,relatime shared:1 - rootfs rootfs rw\n"
         "2 1 0:2 / " +
         data +
         " rw,nosuid,nodev,noexec,relatime shared:2 - ext4 "
         "/dev/block/data rw\n"
         "3 1 0:3 / " +
         external +
         " rw,nosuid,nodev,noexec,relatime shared:3 - tmpfs tmpfs rw\n"
         "4 1 0:4 / /dev rw,nosuid,relatime shared:4 - devtmpfs "
         "devtmpfs rw\n"
         "5 1 0:5 / /proc rw,nosuid,nodev,noexec,relatime shared:5 - "
         "proc proc rw\n";
}

inline std::string GuestSelinuxLabel(uint32_t uid) {
  const uint32_t app_id = uid >= 10000 ? uid - 10000 : uid;
  const uint32_t low = app_id & 0xff;
  const uint32_t high = 256 + ((app_id >> 8) & 0xff);
  return "u:r:untrusted_app:s0:c" + std::to_string(low) + ",c" +
         std::to_string(high) + ",c512,c768";
}

} // namespace nestvm::nativevm::syscall_internal
