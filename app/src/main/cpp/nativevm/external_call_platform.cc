// External ABI dispatch: DispatchPlatformRuntime.
#include "nativevm/external_call.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <net/if.h>
#include <netinet/in.h>
#include <fnmatch.h>
#include <regex.h>
#include <cstddef>
#include <map>
#include <mutex>
#include <sys/socket.h>

namespace dexvm::nativevm {
namespace {

// Bionic's guest ABI values.  In particular, AF_INET6 is 10 on Android while
// macOS uses 30, and the guest EAI_* values are the positive Bionic values.
constexpr int kGuestAfInet6 = 10;
constexpr uint32_t kGuestAiPassive = 0x00000001u;
constexpr uint32_t kGuestAiCanonname = 0x00000002u;
constexpr uint32_t kGuestAiNumerichost = 0x00000004u;
constexpr uint32_t kGuestAiNumericserv = 0x00000008u;
constexpr uint32_t kGuestAiAll = 0x00000100u;
constexpr uint32_t kGuestAiAddrconfig = 0x00000400u;
constexpr uint32_t kGuestAiV4mapped = 0x00000800u;
constexpr uint32_t kGuestAiMask = kGuestAiPassive | kGuestAiCanonname |
                                  kGuestAiNumerichost | kGuestAiNumericserv |
                                  kGuestAiAll | kGuestAiAddrconfig |
                                  kGuestAiV4mapped;

constexpr int kGuestEaiAddrfamily = 1;
constexpr int kGuestEaiAgain = 2;
constexpr int kGuestEaiBadflags = 3;
constexpr int kGuestEaiFail = 4;
constexpr int kGuestEaiFamily = 5;
constexpr int kGuestEaiMemory = 6;
constexpr int kGuestEaiNodata = 7;
constexpr int kGuestEaiNoname = 8;
constexpr int kGuestEaiService = 9;
constexpr int kGuestEaiSocktype = 10;
constexpr int kGuestEaiSystem = 11;
constexpr int kGuestEaiBadhints = 12;
constexpr int kGuestEaiProtocol = 13;
constexpr int kGuestEaiOverflow = 14;

constexpr uint64_t kGuestAddrinfoSize = 48;
constexpr uint64_t kGuestAddrinfoCanonname = 24;
constexpr uint64_t kGuestAddrinfoAddr = 32;
constexpr uint64_t kGuestAddrinfoNext = 40;

int TranslateGuestFamilyToHost(int family) {
  return family == kGuestAfInet6 ? AF_INET6 : family;
}

int TranslateHostFamilyToGuest(int family) {
  return family == AF_INET6 ? kGuestAfInet6 : family;
}

int TranslateGuestGaiFlags(uint32_t flags) {
  if ((flags & ~kGuestAiMask) != 0) return -1;
  int host_flags = 0;
  if (flags & kGuestAiPassive) host_flags |= AI_PASSIVE;
  if (flags & kGuestAiCanonname) host_flags |= AI_CANONNAME;
  if (flags & kGuestAiNumerichost) host_flags |= AI_NUMERICHOST;
  if (flags & kGuestAiNumericserv) host_flags |= AI_NUMERICSERV;
  if (flags & kGuestAiAll) host_flags |= AI_ALL;
  if (flags & kGuestAiAddrconfig) host_flags |= AI_ADDRCONFIG;
  if (flags & kGuestAiV4mapped) host_flags |= AI_V4MAPPED;
  return host_flags;
}

int TranslateHostGaiError(int error) {
  if (error == EAI_AGAIN) return kGuestEaiAgain;
  if (error == EAI_BADFLAGS) return kGuestEaiBadflags;
  if (error == EAI_FAIL) return kGuestEaiFail;
  if (error == EAI_FAMILY) return kGuestEaiFamily;
  if (error == EAI_MEMORY) return kGuestEaiMemory;
  if (error == EAI_NONAME) return kGuestEaiNoname;
  if (error == EAI_SERVICE) return kGuestEaiService;
  if (error == EAI_SOCKTYPE) return kGuestEaiSocktype;
  if (error == EAI_SYSTEM) return kGuestEaiSystem;
#ifdef EAI_ADDRFAMILY
  if (error == EAI_ADDRFAMILY) return kGuestEaiAddrfamily;
#endif
#ifdef EAI_NODATA
  if (error == EAI_NODATA) return kGuestEaiNodata;
#endif
#ifdef EAI_BADHINTS
  if (error == EAI_BADHINTS) return kGuestEaiBadhints;
#endif
#ifdef EAI_PROTOCOL
  if (error == EAI_PROTOCOL) return kGuestEaiProtocol;
#endif
#ifdef EAI_OVERFLOW
  if (error == EAI_OVERFLOW) return kGuestEaiOverflow;
#endif
  return kGuestEaiFail;
}

} // namespace

bool NativeRuntime::ExternalCallContext::DispatchPlatformRuntime(
    bool *handled) {
  *handled = false;
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
  auto release_guest_addrinfo = [&](uint64_t chain) {
    while (chain != 0) {
      uint64_t next = 0;
      uint64_t canonname = 0;
      uint64_t address = 0;
      if (!address_space_.ReadU64(chain + kGuestAddrinfoNext, &next)) break;
      address_space_.ReadU64(chain + kGuestAddrinfoCanonname, &canonname);
      address_space_.ReadU64(chain + kGuestAddrinfoAddr, &address);
      if (address != 0) ReleaseGuestAllocation(address);
      if (canonname != 0) ReleaseGuestAllocation(canonname);
      ReleaseGuestAllocation(chain);
      chain = next;
    }
  };
  if (name == "getpagesize") {
    return finish(set_result(syscalls_->guest_page_size()));
  }
  // 图形/资产/Windowing 平台符号：当前 nativevm 未桥接 GPU 上下文，统一
  // 以失败/空结果返回，让上层（例如 PAG 的 EGL 初始化）走无 GPU 降级路径。
  if (name == "eglGetConfigAttrib") {
    if (cpu.ReadX(3) != 0) address_space_.WriteU32(cpu.ReadX(3), 0);
    return finish(set_result(1));
  }
  if (name.rfind("gl", 0) == 0 || name.rfind("egl", 0) == 0 ||
      name.rfind("AAsset", 0) == 0 || name.rfind("ANativeWindow_", 0) == 0 ||
      name == "srand") {
    return finish(set_result(0));
  }
  if (name == "__cxa_thread_atexit_impl") {
    return finish(set_result(0));
  }
  if (name == "inet_pton") {
    const int guest_family = static_cast<int>(cpu.ReadX(0));
    const int family = TranslateGuestFamilyToHost(guest_family);
    const std::string text = read_string(cpu.ReadX(1));
    uint8_t address[16] = {};
    const int result = ::inet_pton(family, text.c_str(), address);
    if (result <= 0) {
      return result < 0 ? finish(set_syscall_error(errno))
                        : finish(set_result(0));
    }
    const size_t length = guest_family == AF_INET
                              ? 4
                              : guest_family == kGuestAfInet6 ? 16 : 0;
    if (length == 0 ||
        !address_space_.IsWritable(cpu.ReadX(2), length) ||
        !address_space_.Write(cpu.ReadX(2), address, length)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(1));
  }
  if (name == "inet_ntop") {
    const int guest_family = static_cast<int>(cpu.ReadX(0));
    const int family = TranslateGuestFamilyToHost(guest_family);
    const size_t length = guest_family == AF_INET
                              ? 4
                              : guest_family == kGuestAfInet6 ? 16 : 0;
    if (length == 0) return finish(set_syscall_error(EAFNOSUPPORT));
    uint8_t address[16] = {};
    if (!address_space_.IsReadable(cpu.ReadX(1), length) ||
        !address_space_.Read(cpu.ReadX(1), address, length)) {
      return finish(set_syscall_error(EFAULT));
    }
    char text[INET6_ADDRSTRLEN] = {};
    if (::inet_ntop(family, address, text, sizeof(text)) == nullptr) {
      return finish(set_syscall_error(errno));
    }
    const size_t required = std::strlen(text) + 1;
    const uint64_t capacity = cpu.ReadX(3);
    if (capacity < required) return finish(set_syscall_error(ENOSPC));
    if (!address_space_.IsWritable(cpu.ReadX(2), required) ||
        !address_space_.Write(cpu.ReadX(2), text, required)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(cpu.ReadX(2)));
  }
  if (name == "getaddrinfo") {
    const uint64_t node_address = cpu.ReadX(0);
    const uint64_t service_address = cpu.ReadX(1);
    const uint64_t hints_address = cpu.ReadX(2);
    const uint64_t result_address = cpu.ReadX(3);
    if (result_address == 0 ||
        !address_space_.IsWritable(result_address, sizeof(uint64_t)) ||
        !address_space_.WriteU64(result_address, 0)) {
      return finish(set_result(static_cast<uint64_t>(kGuestEaiFail)));
    }

    struct addrinfo host_hints {};
    const struct addrinfo* hints_pointer = nullptr;
    if (hints_address != 0) {
      uint32_t flags = 0;
      uint32_t family = 0;
      uint32_t socktype = 0;
      uint32_t protocol = 0;
      if (!address_space_.ReadU32(hints_address, &flags) ||
          !address_space_.ReadU32(hints_address + 4, &family) ||
          !address_space_.ReadU32(hints_address + 8, &socktype) ||
          !address_space_.ReadU32(hints_address + 12, &protocol)) {
        return finish(set_result(static_cast<uint64_t>(kGuestEaiFail)));
      }
      const int host_flags = TranslateGuestGaiFlags(flags);
      if (host_flags < 0) {
        return finish(set_result(static_cast<uint64_t>(kGuestEaiBadflags)));
      }
      host_hints.ai_flags = host_flags;
      host_hints.ai_family =
          TranslateGuestFamilyToHost(static_cast<int>(family));
      host_hints.ai_socktype = static_cast<int>(socktype);
      host_hints.ai_protocol = static_cast<int>(protocol);
      hints_pointer = &host_hints;
    }

    const std::string node =
        node_address == 0 ? std::string() : read_string(node_address);
    const std::string service =
        service_address == 0 ? std::string() : read_string(service_address);
    struct addrinfo* host_results = nullptr;
    errno = 0;
    const int host_result =
        ::getaddrinfo(node_address == 0 ? nullptr : node.c_str(),
                      service_address == 0 ? nullptr : service.c_str(),
                      hints_pointer, &host_results);
    const int host_errno = errno;
    if (host_result != 0) {
      const int guest_result = TranslateHostGaiError(host_result);
      if (host_result == EAI_SYSTEM) set_syscall_error(host_errno);
      return finish(set_result(static_cast<uint64_t>(guest_result)));
    }

    uint64_t head = 0;
    uint64_t tail = 0;
    uint64_t pending_node = 0;
    uint64_t pending_address = 0;
    uint64_t pending_name = 0;
    std::string allocation_error;
    auto release_pending = [&]() {
      if (pending_name != 0) {
        ReleaseGuestAllocation(pending_name);
        pending_name = 0;
      }
      if (pending_address != 0) {
        ReleaseGuestAllocation(pending_address);
        pending_address = 0;
      }
      if (pending_node != 0) {
        ReleaseGuestAllocation(pending_node);
        pending_node = 0;
      }
    };
    auto fail = [&](int result) -> bool {
      release_pending();
      release_guest_addrinfo(head);
      if (host_results != nullptr) {
        ::freeaddrinfo(host_results);
        host_results = nullptr;
      }
      address_space_.WriteU64(result_address, 0);
      return finish(set_result(static_cast<uint64_t>(result)));
    };

    for (const struct addrinfo* entry = host_results; entry != nullptr;
         entry = entry->ai_next) {
      const int guest_family = TranslateHostFamilyToGuest(entry->ai_family);
      if (guest_family != AF_INET && guest_family != kGuestAfInet6) continue;
      if (entry->ai_addr == nullptr) return fail(kGuestEaiFail);

      uint8_t guest_sockaddr[28] = {};
      uint16_t family = static_cast<uint16_t>(guest_family);
      std::memcpy(guest_sockaddr, &family, sizeof(family));
      uint64_t guest_length = 0;
      if (entry->ai_family == AF_INET) {
        if (entry->ai_addrlen < sizeof(struct sockaddr_in))
          return fail(kGuestEaiFail);
        const struct sockaddr_in* in =
            reinterpret_cast<const struct sockaddr_in*>(entry->ai_addr);
        std::memcpy(guest_sockaddr + 2, &in->sin_port, sizeof(in->sin_port));
        std::memcpy(guest_sockaddr + 4, &in->sin_addr, sizeof(in->sin_addr));
        guest_length = 16;
      } else {
        if (entry->ai_addrlen < sizeof(struct sockaddr_in6))
          return fail(kGuestEaiFail);
        const struct sockaddr_in6* in6 =
            reinterpret_cast<const struct sockaddr_in6*>(entry->ai_addr);
        std::memcpy(guest_sockaddr + 2, &in6->sin6_port,
                    sizeof(in6->sin6_port));
        std::memcpy(guest_sockaddr + 4, &in6->sin6_flowinfo,
                    sizeof(in6->sin6_flowinfo));
        std::memcpy(guest_sockaddr + 8, &in6->sin6_addr,
                    sizeof(in6->sin6_addr));
        std::memcpy(guest_sockaddr + 24, &in6->sin6_scope_id,
                    sizeof(in6->sin6_scope_id));
        guest_length = 28;
      }

      pending_node = AllocateGuest(kGuestAddrinfoSize, 8, &allocation_error);
      if (pending_node == 0) return fail(kGuestEaiMemory);
      const uint8_t zero_addrinfo[kGuestAddrinfoSize] = {};
      if (!address_space_.Write(pending_node, zero_addrinfo,
                                sizeof(zero_addrinfo))) {
        return fail(kGuestEaiFail);
      }

      pending_address =
          AllocateGuest(static_cast<size_t>(guest_length), 8, &allocation_error);
      if (pending_address == 0) return fail(kGuestEaiMemory);
      if (!address_space_.IsWritable(pending_address, guest_length) ||
          !address_space_.Write(pending_address, guest_sockaddr,
                                guest_length)) {
        return fail(kGuestEaiFail);
      }

      const uint32_t guest_family_value = static_cast<uint32_t>(guest_family);
      if (!address_space_.WriteU32(pending_node + 4, guest_family_value) ||
          !address_space_.WriteU32(
              pending_node + 8, static_cast<uint32_t>(entry->ai_socktype)) ||
          !address_space_.WriteU32(
              pending_node + 12, static_cast<uint32_t>(entry->ai_protocol)) ||
          !address_space_.WriteU32(
              pending_node + 16, static_cast<uint32_t>(guest_length)) ||
          !address_space_.WriteU64(pending_node + kGuestAddrinfoAddr,
                                   pending_address)) {
        return fail(kGuestEaiFail);
      }
      if (entry->ai_canonname != nullptr) {
        pending_name =
            AllocateGuestString(entry->ai_canonname, &allocation_error);
        if (pending_name == 0) return fail(kGuestEaiMemory);
        if (!address_space_.WriteU64(pending_node + kGuestAddrinfoCanonname,
                                     pending_name)) {
          return fail(kGuestEaiFail);
        }
      }
      if (tail == 0) {
        head = pending_node;
      } else if (!address_space_.WriteU64(tail + kGuestAddrinfoNext,
                                          pending_node)) {
        return fail(kGuestEaiFail);
      }
      tail = pending_node;
      pending_node = 0;
      pending_address = 0;
      pending_name = 0;
    }
    if (head == 0) return fail(kGuestEaiFamily);
    if (!address_space_.WriteU64(result_address, head))
      return fail(kGuestEaiFail);
    ::freeaddrinfo(host_results);
    host_results = nullptr;
    return finish(set_result(0));
  }
  if (name == "freeaddrinfo") {
    release_guest_addrinfo(cpu.ReadX(0));
    return finish(set_result(0));
  }
  if (name == "btowc") {
    const int value = static_cast<unsigned char>(cpu.ReadX(0));
    return finish(set_result(value == 0 ? WEOF : static_cast<uint64_t>(value)));
  }
  if (name == "wctob") {
    const wint_t value = static_cast<wint_t>(cpu.ReadX(0));
    return finish(
        set_result(value <= 0x7f ? value : static_cast<uint64_t>(EOF)));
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
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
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
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)),
                        name == "chown", true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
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
    if (fd.error != 0)
      return finish(set_syscall_error(fd.error));
    return finish(set_result(0));
  }
  if (name == "fchmodat" || name == "fchmodat2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kFchmodAt2, arguments, true));
  }
  if (name == "fchownat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kFchownAt, arguments, true));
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
    GuestSyscallDispatcher::Arguments close_arguments{
        cpu.ReadX(0), 0, 0, 0, 0, 0};
    dispatch_syscall(syscall_numbers::kClose, close_arguments, true);
    const uint64_t handle = AllocateGuest(1, 8, error);
    const uint64_t entry_buffer = AllocateGuest(280, 8, error);
    if (handle == 0 || entry_buffer == 0) {
      if (handle != 0)
        ReleaseGuestAllocation(handle);
      if (entry_buffer != 0)
        ReleaseGuestAllocation(entry_buffer);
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
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    const off_t result = ::lseek(file->fd, static_cast<off_t>(cpu.ReadX(1)),
                                 static_cast<int>(cpu.ReadX(2)));
    return finish(result < 0 ? set_syscall_error(errno) : set_result(0));
  }
  if (name == "ftello") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    const off_t result = ::lseek(file->fd, 0, SEEK_CUR);
    return finish(result < 0 ? set_syscall_error(errno)
                             : set_result(static_cast<uint64_t>(result)));
  }
  if (name == "fgetpos") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    const off_t position = ::lseek(file->fd, 0, SEEK_CUR);
    if (position < 0)
      return finish(set_syscall_error(errno == 0 ? ESPIPE : errno));
    if (!address_space_.WriteU64(cpu.ReadX(1),
                                 static_cast<uint64_t>(position))) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(0));
  }
  if (name == "fsetpos") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    uint64_t position = 0;
    if (!address_space_.ReadU64(cpu.ReadX(1), &position)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(::lseek(file->fd, static_cast<off_t>(position), SEEK_SET) < 0
                      ? set_syscall_error(errno)
                      : set_result(0));
  }
  if (name == "fputwc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    if (file == nullptr || file->stream == nullptr) {
      return finish(set_result(WEOF));
    }
    return finish(
        set_result(::fputwc(static_cast<wchar_t>(cpu.ReadX(0)), file->stream)));
  }
  if (name == "getwc") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    return finish(set_result(file == nullptr || file->stream == nullptr
                                 ? WEOF
                                 : ::getwc(file->stream)));
  }
  if (name == "ungetwc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    return finish(set_result(
        file == nullptr || file->stream == nullptr
            ? WEOF
            : ::ungetwc(static_cast<wint_t>(cpu.ReadX(0)), file->stream)));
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
    return finish(
        dispatch_syscall(syscall_numbers::kSymlinkAt, arguments, true));
  }
  if (name == "symlinkat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kSymlinkAt, arguments, true));
  }
  if (name == "rename") {
    std::string source;
    std::string destination;
    int path_error = ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)),
                                     false, true, &source);
    if (path_error == 0) {
      path_error = ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(1)),
                                   false, true, &destination);
    }
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(
        set_negative_result(::rename(source.c_str(), destination.c_str())));
  }
  if (name == "truncate") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(set_negative_result(
        ::truncate(host_path.c_str(), static_cast<off_t>(cpu.ReadX(1)))));
  }
  if (name == "pathconf") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, false, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    errno = 0;
    const long result =
        ::pathconf(host_path.c_str(), static_cast<int>(cpu.ReadX(1)));
    return finish(result < 0 && errno != 0 ? set_syscall_error(errno)
                                           : set_result(result));
  }
  if (name == "sendfile") {
    const GuestSyscallResult result = syscalls_->Sendfile(
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "fallocate") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kFallocate, arguments, true));
  }
  if (name == "posix_fallocate") {
    GuestSyscallDispatcher::Arguments arguments{cpu.ReadX(0), 0, cpu.ReadX(1),
                                                cpu.ReadX(2), 0, 0};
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
    return finish(
        dispatch_syscall(syscall_numbers::kReadahead, arguments, true));
  }
  if (name == "dirname") {
    std::string path = read_string(cpu.ReadX(0));
    size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') --end;
    const size_t slash = path.find_last_of('/', end == 0 ? 0 : end - 1);
    std::string result;
    if (slash == std::string::npos)
      result = ".";
    else if (slash == 0)
      result = "/";
    else
      result = path.substr(0, slash);
    std::string alloc_error;
    const uint64_t pointer = AllocateGuestString(result, &alloc_error);
    return finish(set_result(pointer));
  }
  if (name == "flock") {
    return finish(set_result(0));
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
    if (cpu.ReadX(1) != 0 && end != nullptr)
      address_space_.WriteU64(cpu.ReadX(1), reinterpret_cast<uint64_t>(end));
    return finish(set_result(value));
  }
  if (name == "iswalpha_l" || name == "iswalnum" ||
      name == "iswalpha" || name == "iswblank" || name == "iswblank_l" ||
      name == "iswcntrl" || name == "iswcntrl_l" || name == "iswdigit" ||
      name == "iswdigit_l" || name == "iswgraph" || name == "iswlower" ||
      name == "iswlower_l" || name == "iswprint" || name == "iswprint_l" ||
      name == "iswpunct" || name == "iswpunct_l" || name == "iswspace" ||
      name == "iswspace_l" || name == "iswupper" || name == "iswupper_l" ||
      name == "iswxdigit" || name == "iswxdigit_l") {
    const wint_t value = static_cast<wint_t>(cpu.ReadX(0));
    int result = 0;
    if (name == "iswalpha_l" || name == "iswalpha")
      result = ::iswalpha(value);
    else if (name == "iswalnum")
      result = ::iswalnum(value);
    else if (name == "iswblank" || name == "iswblank_l")
      result = ::iswblank(value);
    else if (name == "iswcntrl" || name == "iswcntrl_l")
      result = ::iswcntrl(value);
    else if (name == "iswdigit" || name == "iswdigit_l")
      result = ::iswdigit(value);
    else if (name == "iswgraph")
      result = ::iswgraph(value);
    else if (name == "iswlower" || name == "iswlower_l")
      result = ::iswlower(value);
    else if (name == "iswprint" || name == "iswprint_l")
      result = ::iswprint(value);
    else if (name == "iswpunct" || name == "iswpunct_l")
      result = ::iswpunct(value);
    else if (name == "iswspace" || name == "iswspace_l")
      result = ::iswspace(value);
    else if (name == "iswupper" || name == "iswupper_l")
      result = ::iswupper(value);
    else
      result = ::iswxdigit(value);
    return finish(set_result(result != 0));
  }
  if (name == "towlower_l" || name == "towlower") {
    return finish(set_result(
        static_cast<uint64_t>(::towlower(static_cast<wint_t>(cpu.ReadX(0))))));
  }
  if (name == "towupper_l" || name == "towupper") {
    return finish(set_result(
        static_cast<uint64_t>(::towupper(static_cast<wint_t>(cpu.ReadX(0))))));
  }
  if (name == "tolower_l" || name == "toupper_l") {
    const int value = static_cast<int>(cpu.ReadX(0));
    const int result = name == "tolower_l" ? ::tolower(value) : ::toupper(value);
    return finish(set_result(static_cast<uint64_t>(result)));
  }
  if (name == "strcoll_l" || name == "strcoll") {
    return finish(set_result(
        static_cast<uint64_t>(::strcoll(read_string(cpu.ReadX(0)).c_str(),
                                        read_string(cpu.ReadX(1)).c_str()))));
  }
  if (name == "wcscoll_l" || name == "wcscoll" ||
      name == "wcsxfrm_l" || name == "wcsxfrm") {
    auto read_wide = [&](uint64_t address) {
      std::vector<wchar_t> value;
      for (size_t index = 0; index < 4096; ++index) {
        uint32_t code_unit = 0;
        if (!address_space_.ReadU32(address + index * 4, &code_unit) ||
            code_unit == 0) {
          break;
        }
        value.push_back(static_cast<wchar_t>(code_unit));
      }
      value.push_back(0);
      return value;
    };
    if (name == "wcscoll_l" || name == "wcscoll") {
      const std::vector<wchar_t> left = read_wide(cpu.ReadX(0));
      const std::vector<wchar_t> right = read_wide(cpu.ReadX(1));
      return finish(set_result(
          static_cast<uint64_t>(::wcscoll(left.data(), right.data()))));
    }
    const uint64_t destination = cpu.ReadX(0);
    const std::vector<wchar_t> source = read_wide(cpu.ReadX(1));
    const size_t capacity = static_cast<size_t>(
        cpu.ReadX(name == "wcsxfrm" ? 2 : 3));
    std::vector<wchar_t> transformed(capacity + 1, 0);
    const size_t length =
        ::wcsxfrm(transformed.data(), source.data(), capacity + 1);
    if (capacity != 0 && destination != 0) {
      const size_t copy_length = std::min(capacity, length) * 4;
      if (copy_length != 0 &&
          !address_space_.Write(destination, transformed.data(),
                                copy_length)) {
        return finish(set_syscall_error(EFAULT));
      }
      const uint32_t terminator = 0;
      address_space_.WriteU32(destination + copy_length, terminator);
    }
    return finish(set_result(static_cast<uint64_t>(length)));
  }
  if (name == "strxfrm_l" || name == "strxfrm") {
    const uint64_t destination = cpu.ReadX(0);
    const std::string source = read_string(cpu.ReadX(1));
    const size_t capacity =
        static_cast<size_t>(cpu.ReadX(name == "strxfrm" ? 2 : 3));
    std::vector<char> buffer(capacity + 1, '\0');
    const size_t length =
        ::strxfrm(buffer.data(), source.c_str(), capacity + 1);
    if (capacity != 0 && destination != 0) {
      const size_t copy_length = std::min(capacity, length + 1);
      if (!address_space_.Write(destination, buffer.data(), copy_length))
        return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(static_cast<uint64_t>(length)));
  }
  if (name == "utimensat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true));
  }
  if (name == "futimens") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), 0, cpu.ReadX(1), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true));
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
      if (times == 0)
        return finish(set_syscall_error(ENOMEM));
      for (size_t index = 0; index < 2; ++index) {
        uint64_t seconds = 0;
        uint64_t microseconds = 0;
        address_space_.ReadU64(timeval_address + index * 16, &seconds);
        address_space_.ReadU64(timeval_address + index * 16 + 8, &microseconds);
        if (static_cast<int64_t>(microseconds) < 0 || microseconds >= 1000000) {
          ReleaseGuestAllocation(times);
          return finish(set_syscall_error(EINVAL));
        }
        address_space_.WriteU64(times + index * 16, seconds);
        address_space_.WriteU64(times + index * 16 + 8, microseconds * 1000);
      }
    }
    GuestSyscallDispatcher::Arguments arguments{fd, path, times, 0, 0, 0};
    const bool result =
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true);
    if (times != 0)
      ReleaseGuestAllocation(times);
    return finish(result);
  }
#if defined(__ANDROID__)
  if (name == "gethostbyname") {
    const std::string host_name = read_string(cpu.ReadX(0));
    ::hostent *host = ::gethostbyname(host_name.c_str());
    if (host == nullptr) return finish(set_result(0));
    const uint64_t name_address = AllocateGuestString(host->h_name, error);
    const uint64_t aliases_address =
        AllocateGuest(sizeof(void *) * 2, sizeof(void *), error);
    uint64_t address_count = 0;
    if (host->h_addr_list != nullptr) {
      while (host->h_addr_list[address_count] != nullptr) ++address_count;
    }
    const size_t entry_size =
        host->h_length > 0 ? static_cast<size_t>(host->h_length) : 4;
    const uint64_t address_block =
        AllocateGuest(std::max<size_t>(entry_size * address_count, 1), 4, error);
    const uint64_t address_list =
        AllocateGuest((address_count + 1) * sizeof(void *), sizeof(void *), error);
    const uint64_t hostent_address =
        AllocateGuest(sizeof(::hostent), sizeof(void *), error);
    if (name_address == 0 || aliases_address == 0 || address_block == 0 ||
        address_list == 0 || hostent_address == 0) {
      return finish(set_syscall_error(ENOMEM));
    }
    address_space_.WriteU64(aliases_address, 0);
    for (uint64_t index = 0; index < address_count; ++index) {
      address_space_.Write(address_block + index * entry_size,
                           host->h_addr_list[index], entry_size);
      address_space_.WriteU64(address_list + index * sizeof(void *),
                              address_block + index * entry_size);
    }
    address_space_.WriteU64(address_list + address_count * sizeof(void *), 0);
    address_space_.WriteU64(hostent_address + offsetof(::hostent, h_name),
                            name_address);
    address_space_.WriteU64(hostent_address + offsetof(::hostent, h_aliases),
                            aliases_address);
    address_space_.WriteU32(hostent_address + offsetof(::hostent, h_addrtype),
                            static_cast<uint32_t>(host->h_addrtype));
    address_space_.WriteU32(hostent_address + offsetof(::hostent, h_length),
                            static_cast<uint32_t>(host->h_length));
    address_space_.WriteU64(hostent_address + offsetof(::hostent, h_addr_list),
                            address_list);
    return finish(set_result(hostent_address));
  }
  if (name == "inet_addr") {
    const std::string text = read_string(cpu.ReadX(0));
    return finish(
        set_result(static_cast<uint64_t>(::inet_addr(text.c_str()))));
  }
  if (name == "inet_ntoa") {
    struct ::in_addr address {};
    address.s_addr = static_cast<in_addr_t>(cpu.ReadX(0));
    const char *text = ::inet_ntoa(address);
    if (text == nullptr) return finish(set_result(0));
    static std::mutex buffer_mutex;
    static std::map<NativeRuntime *, uint64_t> buffers;
    std::lock_guard<std::mutex> lock(buffer_mutex);
    uint64_t &buffer = buffers[&owner];
    if (buffer == 0) buffer = AllocateGuest(32, 1, error);
    if (buffer == 0) return finish(set_syscall_error(ENOMEM));
    address_space_.Write(buffer, text, std::strlen(text) + 1);
    return finish(set_result(buffer));
  }
  if (name == "if_indextoname") {
    const unsigned int index = static_cast<unsigned int>(cpu.ReadX(0));
    const uint64_t output = cpu.ReadX(1);
    if (output == 0 || !address_space_.IsWritable(output, IF_NAMESIZE))
      return finish(set_syscall_error(EFAULT));
    char buffer[IF_NAMESIZE] = {};
    if (::if_indextoname(index, buffer) == nullptr)
      return finish(set_syscall_error(errno == 0 ? ENXIO : errno));
    address_space_.Write(output, buffer, std::strlen(buffer) + 1);
    return finish(set_result(output));
  }
  if (name == "if_nametoindex") {
    const std::string interface_name = read_string(cpu.ReadX(0));
    const unsigned int index = ::if_nametoindex(interface_name.c_str());
    if (index == 0) return finish(set_syscall_error(ENXIO));
    return finish(set_result(index));
  }
  if (name == "fnmatch") {
    const std::string pattern = read_string(cpu.ReadX(0));
    const std::string text = read_string(cpu.ReadX(1));
    return finish(set_result(static_cast<uint64_t>(
        ::fnmatch(pattern.c_str(), text.c_str(), static_cast<int>(cpu.ReadX(2))))));
  }
  if (name == "lldiv" || name == "ldiv") {
    const int64_t dividend = static_cast<int64_t>(cpu.ReadX(0));
    const int64_t divisor = static_cast<int64_t>(cpu.ReadX(1));
    if (divisor == 0) {
      address_space_.WriteU32(threads_->ErrnoAddress(current_thread), EDOM);
      cpu.context().x[0] = 0;
      cpu.context().x[1] = 0;
      return finish(true);
    }
    const int64_t quotient = dividend / divisor;
    const int64_t remainder = dividend % divisor;
    cpu.context().x[0] = static_cast<uint64_t>(quotient);
    cpu.context().x[1] = static_cast<uint64_t>(remainder);
    return finish(true);
  }
  if (name == "sched_get_priority_max" || name == "sched_get_priority_min") {
    const int policy = static_cast<int>(cpu.ReadX(0));
    const int result = name == "sched_get_priority_max"
                           ? ::sched_get_priority_max(policy)
                           : ::sched_get_priority_min(policy);
    return finish(result < 0 ? set_syscall_error(errno)
                             : set_result(static_cast<uint64_t>(result)));
  }
  if (name == "slCreateEngine") {
    if (cpu.ReadX(0) != 0) {
      address_space_.WriteU64(cpu.ReadX(0), 0);
    }
    // SL_RESULT_FEATURE_UNSUPPORTED：nativevm 未桥接 OpenSLES 引擎。
    return finish(set_result(12));
  }
  if (name == "regcomp") {
    const std::string pattern = read_string(cpu.ReadX(1));
    ::regex_t compiled {};
    const int result = ::regcomp(&compiled, pattern.c_str(),
                                 static_cast<int>(cpu.ReadX(2)));
    if (result != 0) return finish(set_result(static_cast<uint64_t>(result)));
    address_space_.Write(cpu.ReadX(0), &compiled, sizeof(::regex_t));
    return finish(set_result(0));
  }
  if (name == "regexec") {
    ::regex_t compiled {};
    if (!address_space_.Read(cpu.ReadX(0), &compiled, sizeof(::regex_t)))
      return finish(set_syscall_error(EFAULT));
    const std::string text = read_string(cpu.ReadX(1));
    const size_t match_count = static_cast<size_t>(cpu.ReadX(2));
    std::vector<::regmatch_t> matches(match_count);
    const int result = ::regexec(&compiled, text.c_str(), match_count,
                                 match_count == 0 ? nullptr : matches.data(),
                                 static_cast<int>(cpu.ReadX(4)));
    if (result == 0 && match_count != 0 && cpu.ReadX(3) != 0) {
      address_space_.Write(cpu.ReadX(3), matches.data(),
                           match_count * sizeof(::regmatch_t));
    }
    return finish(set_result(static_cast<uint64_t>(result)));
  }
  if (name == "regfree") {
    ::regex_t compiled {};
    if (!address_space_.Read(cpu.ReadX(0), &compiled, sizeof(::regex_t)))
      return finish(set_syscall_error(EFAULT));
    ::regfree(&compiled);
    address_space_.Write(cpu.ReadX(0), &compiled, sizeof(::regex_t));
    return finish(set_result(0));
  }
  if (name == "__cmsg_nxthdr") {
    const uint64_t message = cpu.ReadX(0);
    const uint64_t current = cpu.ReadX(1);
    uint64_t control = 0;
    uint64_t control_length = 0;
    uint64_t current_length = 0;
    if (!address_space_.ReadU64(message + offsetof(::msghdr, msg_control),
                                &control) ||
        !address_space_.ReadU64(message + offsetof(::msghdr, msg_controllen),
                                &control_length) ||
        !address_space_.ReadU64(current, &current_length)) {
      return finish(set_result(0));
    }
    if (current_length < sizeof(::cmsghdr)) return finish(set_result(0));
    const uint64_t aligned = (current_length + 7u) & ~7ull;
    const uint64_t next = current + aligned;
    if (next < current || control == 0 || next > control + control_length ||
        aligned > control + control_length - current ||
        control + control_length - next < sizeof(::cmsghdr)) {
      return finish(set_result(0));
    }
    return finish(set_result(next));
  }
  if (name == "compressBound") {
    return finish(set_result(::compressBound(
        static_cast<uLong>(cpu.ReadX(0)))));
  }
  if (name == "zlibCompileFlags") {
    return finish(set_result(::zlibCompileFlags()));
  }
  if (name == "compress" || name == "uncompress") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t destination_length_address = cpu.ReadX(1);
    const uint64_t source = cpu.ReadX(2);
    const size_t source_length = static_cast<size_t>(cpu.ReadX(3));
    uint64_t destination_capacity = 0;
    if (!address_space_.ReadU64(destination_length_address,
                                &destination_capacity) ||
        destination_capacity == 0) {
      return finish(set_syscall_error(EINVAL));
    }
    std::vector<uint8_t> source_bytes(source_length);
    std::vector<uint8_t> destination_bytes(destination_capacity);
    if (source_length != 0 &&
        !address_space_.Read(source, source_bytes.data(), source_length)) {
      return finish(set_syscall_error(EFAULT));
    }
    uLongf output_length = static_cast<uLongf>(destination_capacity);
    const int result =
        name == "compress"
            ? ::compress(destination_bytes.data(), &output_length,
                         source_bytes.data(), source_length)
            : ::uncompress(destination_bytes.data(), &output_length,
                           source_bytes.data(), source_length);
    if (result == Z_OK) {
      if (output_length > destination_capacity ||
          !address_space_.Write(destination, destination_bytes.data(),
                                output_length)) {
        return finish(set_syscall_error(EFAULT));
      }
      address_space_.WriteU64(destination_length_address, output_length);
    }
    return finish(set_result(static_cast<int64_t>(result)));
  }
  {
    struct GuestZlibState {
      ::z_stream stream {};
      uint64_t message_address = 0;
    };
    static std::mutex zlib_mutex;
    static std::map<std::pair<NativeRuntime *, uint64_t>,
                    std::unique_ptr<GuestZlibState>>
        zlib_states;
    if (name == "inflateInit_" || name == "inflateInit2_") {
      const uint64_t stream_address = cpu.ReadX(0);
      const int window_bits =
          name == "inflateInit2_" ? static_cast<int>(cpu.ReadX(1)) : MAX_WBITS;
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto state = std::make_unique<GuestZlibState>();
      const int result = ::inflateInit2_(&state->stream, window_bits,
                                         ZLIB_VERSION, sizeof(::z_stream));
      if (result != Z_OK) return finish(set_result(static_cast<int64_t>(result)));
      zlib_states[{&owner, stream_address}] = std::move(state);
      address_space_.WriteU64(stream_address + 16, 0);
      address_space_.WriteU64(stream_address + 40, 0);
      address_space_.WriteU64(stream_address + 48, 0);
      address_space_.WriteU64(stream_address + 56, 1);
      address_space_.WriteU32(stream_address + 88, 2);
      address_space_.WriteU64(stream_address + 96, 0);
      return finish(set_result(0));
    }
    if (name == "inflateEnd") {
      const uint64_t stream_address = cpu.ReadX(0);
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto entry = zlib_states.find({&owner, stream_address});
      if (entry == zlib_states.end()) return finish(set_result(Z_DATA_ERROR));
      const int result = ::inflateEnd(&entry->second->stream);
      zlib_states.erase(entry);
      address_space_.WriteU64(stream_address + 56, 0);
      address_space_.WriteU64(stream_address + 48, 0);
      return finish(set_result(static_cast<int64_t>(result)));
    }
    if (name == "inflate") {
      const uint64_t stream_address = cpu.ReadX(0);
      const int flush = static_cast<int>(cpu.ReadX(1));
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto entry = zlib_states.find({&owner, stream_address});
      if (entry == zlib_states.end()) return finish(set_result(Z_DATA_ERROR));
      GuestZlibState &state = *entry->second;
      uint64_t next_in = 0;
      uint64_t next_out = 0;
      uint32_t avail_in = 0;
      uint32_t avail_out = 0;
      if (!address_space_.ReadU64(stream_address + 0, &next_in) ||
          !address_space_.ReadU32(stream_address + 8, &avail_in) ||
          !address_space_.ReadU64(stream_address + 24, &next_out) ||
          !address_space_.ReadU32(stream_address + 32, &avail_out)) {
        return finish(set_result(Z_STREAM_ERROR));
      }
      std::vector<uint8_t> input(avail_in == 0 ? 1 : avail_in);
      std::vector<uint8_t> output(avail_out == 0 ? 1 : avail_out);
      if (avail_in != 0 &&
          !address_space_.Read(next_in, input.data(), avail_in)) {
        return finish(set_result(Z_STREAM_ERROR));
      }
      state.stream.next_in = input.data();
      state.stream.avail_in = avail_in;
      state.stream.next_out = output.data();
      state.stream.avail_out = avail_out;
      const int result = ::inflate(&state.stream, flush);
      const uint32_t consumed = avail_in - state.stream.avail_in;
      const uint32_t produced = avail_out - state.stream.avail_out;
      if (produced != 0 &&
          !address_space_.Write(next_out, output.data(), produced)) {
        return finish(set_result(Z_STREAM_ERROR));
      }
      address_space_.WriteU64(stream_address + 0, next_in + consumed);
      address_space_.WriteU32(stream_address + 8, state.stream.avail_in);
      address_space_.WriteU64(stream_address + 24, next_out + produced);
      address_space_.WriteU32(stream_address + 32, state.stream.avail_out);
      address_space_.WriteU64(stream_address + 16, state.stream.total_in);
      address_space_.WriteU64(stream_address + 40, state.stream.total_out);
      address_space_.WriteU32(stream_address + 88, state.stream.data_type);
      address_space_.WriteU64(stream_address + 96, state.stream.adler);
      if (state.stream.msg != nullptr) {
        if (state.message_address == 0) {
          state.message_address = AllocateGuestString(state.stream.msg, error);
        }
        address_space_.WriteU64(stream_address + 48, state.message_address);
      }
      return finish(set_result(static_cast<int64_t>(result)));
    }
  }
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
    return finish(
        address_space_.WriteU8(set + static_cast<size_t>(fd) / 8, value)
            ? set_result(0)
            : set_syscall_error(EFAULT));
  }
#endif

  return true;
}

} // namespace dexvm::nativevm
