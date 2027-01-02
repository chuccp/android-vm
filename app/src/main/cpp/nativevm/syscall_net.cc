#include "runtime_lib/diag_log.h"
#include "nativevm/syscall_runtime.h"
#include "nativevm/vm_signal.h"
#include "nativevm/syscall_internal.h"

#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace nestvm::nativevm {
using namespace syscall_internal;

namespace {
bool NetCancelled(GuestThreadManager& threads) {
  GuestThread* thread = threads.Current();
  return thread != nullptr && thread->should_cancel_at_point();
}
bool HostFdNonblocking(int host_fd) {
  const int fl = ::fcntl(host_fd, F_GETFL);
  return fl >= 0 && (fl & O_NONBLOCK) != 0;
}
bool WaitNetFd(int host_fd, short events, GuestThreadManager& threads) {
  for (;;) {
    if (NetCancelled(threads)) return false;
    pollfd p{};
    p.fd = host_fd;
    p.events = events;
    const int pr = ::poll(&p, 1, 20);
    if (pr < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (pr > 0) return !NetCancelled(threads);
  }
}
}  // namespace

GuestSyscallResult GuestSyscallDispatcher::Socket(int domain, int type,
                                                  int protocol) {
  const int guest_flags =
      ((type & kGuestSockNonblock) != 0 ? kLinuxONonblock : 0) |
      ((type & kGuestSockCloexec) != 0 ? kLinuxOCloexec : 0);
  const int host_fd = ::socket(domain, type & 0xF, protocol);
  if (host_fd < 0) return GuestSyscallResult::Error(errno);
  if ((guest_flags & kLinuxONonblock) != 0) {
    ::fcntl(host_fd, F_SETFL, ::fcntl(host_fd, F_GETFL) | O_NONBLOCK);
  }
  if ((guest_flags & kLinuxOCloexec) != 0) {
    ::fcntl(host_fd, F_SETFD, FD_CLOEXEC);
  }
  const uint64_t guest_fd = AddGuestFd(host_fd, true, {}, guest_flags);
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    files_[guest_fd].guest_path =
        "socket:[" + std::to_string(guest_fd) + "]";
  }
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmNet", "socket domain=%d type=0x%x proto=%d -> gfd=%llu hfd=%d",
                      domain, static_cast<unsigned>(type), protocol,
                      static_cast<unsigned long long>(guest_fd), host_fd);
#endif
  return GuestSyscallResult::Ok(guest_fd);
}

GuestSyscallResult GuestSyscallDispatcher::SocketPair(uint64_t output,
                                                      int domain, int type,
                                                      int protocol) {
  const int guest_flags =
      ((type & kGuestSockNonblock) != 0 ? kLinuxONonblock : 0) |
      ((type & kGuestSockCloexec) != 0 ? kLinuxOCloexec : 0);
  int host_pair[2] = {-1, -1};
  if (::socketpair(domain, type & 0xF, protocol, host_pair) != 0) {
    return GuestSyscallResult::Error(errno);
  }
  for (int host_fd : host_pair) {
    if ((guest_flags & kLinuxONonblock) != 0) {
      ::fcntl(host_fd, F_SETFL, ::fcntl(host_fd, F_GETFL) | O_NONBLOCK);
    }
    if ((guest_flags & kLinuxOCloexec) != 0) {
      ::fcntl(host_fd, F_SETFD, FD_CLOEXEC);
    }
  }
  const uint64_t first = AddGuestFd(host_pair[0], true, {}, guest_flags);
  const uint64_t second = AddGuestFd(host_pair[1], true, {}, guest_flags);
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    files_[first].guest_path =
        "socket:[" + std::to_string(first) + "]";
    files_[second].guest_path =
        "socket:[" + std::to_string(second) + "]";
  }
  if (!address_space_.IsWritable(output, 8)) {
    Close(first);
    Close(second);
    return GuestSyscallResult::Error(EFAULT);
  }
  address_space_.WriteU32(output, static_cast<uint32_t>(first));
  address_space_.WriteU32(output + 4, static_cast<uint32_t>(second));
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Bind(uint64_t guest_fd,
                                                uint64_t address,
                                                uint64_t address_length) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (address_length > 4096 ||
      !address_space_.IsReadable(address, address_length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  return ::bind(host_fd, reinterpret_cast<const sockaddr *>(address),
                static_cast<socklen_t>(address_length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Listen(uint64_t guest_fd,
                                                  int backlog) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  return ::listen(host_fd, backlog) == 0 ? GuestSyscallResult::Ok()
                                         : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Accept(uint64_t guest_fd,
                                                  uint64_t address,
                                                  uint64_t address_length,
                                                  bool peer, int flags) {
  (void)peer;
  if ((flags & ~(kLinuxONonblock | kLinuxOCloexec)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  socklen_t host_length = 0;
  sockaddr *host_address = nullptr;
  if (address_length != 0) {
    uint32_t guest_length = 0;
    if (!address_space_.ReadU32(address_length, &guest_length) ||
        guest_length > 4096 ||
        !address_space_.IsWritable(address, guest_length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    host_length = guest_length;
    host_address = reinterpret_cast<sockaddr *>(address);
  }
  if (NetCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
  if ((flags & kLinuxONonblock) == 0 && !HostFdNonblocking(host_fd) &&
      !WaitNetFd(host_fd, POLLIN, threads_)) {
    return GuestSyscallResult::Error(NetCancelled(threads_) ? EINTR : errno);
  }
  const int accepted = ::accept(
      host_fd, host_address, host_address == nullptr ? nullptr : &host_length);
  if (accepted < 0)
    return GuestSyscallResult::Error(errno);
  if (host_address != nullptr) {
    address_space_.WriteU32(address_length, host_length);
  }
  if ((flags & kLinuxONonblock) != 0) {
    ::fcntl(accepted, F_SETFL, ::fcntl(accepted, F_GETFL) | O_NONBLOCK);
  }
  if ((flags & kLinuxOCloexec) != 0) {
    ::fcntl(accepted, F_SETFD, FD_CLOEXEC);
  }
  const uint64_t accepted_guest_fd =
      AddGuestFd(accepted, true, {}, flags);
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    files_[accepted_guest_fd].guest_path =
        "socket:[" + std::to_string(accepted_guest_fd) + "]";
  }
  return GuestSyscallResult::Ok(accepted_guest_fd);
}

GuestSyscallResult GuestSyscallDispatcher::SocketName(uint64_t guest_fd,
                                                      uint64_t address,
                                                      uint64_t address_length,
                                                      bool peer) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  uint32_t guest_length = 0;
  if (address_length == 0 ||
      !address_space_.ReadU32(address_length, &guest_length) ||
      guest_length > 4096 ||
      !address_space_.IsWritable(address, guest_length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  socklen_t host_length = guest_length;
  const int status =
      peer ? ::getpeername(host_fd, reinterpret_cast<sockaddr *>(address),
                           &host_length)
           : ::getsockname(host_fd, reinterpret_cast<sockaddr *>(address),
                           &host_length);
  if (status != 0)
    return GuestSyscallResult::Error(errno);
  address_space_.WriteU32(address_length, host_length);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::Connect(uint64_t guest_fd,
                                                   uint64_t address,
                                                   uint64_t address_length) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (address_length > 4096 ||
      !address_space_.IsReadable(address, address_length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  const int rc = ::connect(host_fd, reinterpret_cast<const sockaddr *>(address),
                           static_cast<socklen_t>(address_length));
  if (rc == 0) return GuestSyscallResult::Ok();
  const int err = errno;
#if defined(__ANDROID__)
  const sockaddr *sa = reinterpret_cast<const sockaddr *>(address);
  int fam = sa != nullptr ? sa->sa_family : -1;
  int port = 0;
  char ipbuf[64] = {};
  if (sa != nullptr && fam == AF_INET) {
    const auto *s4 = reinterpret_cast<const sockaddr_in *>(sa);
    port = ntohs(s4->sin_port);
    ::inet_ntop(AF_INET, &s4->sin_addr, ipbuf, sizeof(ipbuf));
  } else if (sa != nullptr && fam == AF_INET6) {
    const auto *s6 = reinterpret_cast<const sockaddr_in6 *>(sa);
    port = ntohs(s6->sin6_port);
    ::inet_ntop(AF_INET6, &s6->sin6_addr, ipbuf, sizeof(ipbuf));
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmNet", "connect gfd=%llu hfd=%d fam=%d addr=%s port=%d len=%llu -> rc=%d errno=%d",
                      static_cast<unsigned long long>(guest_fd), host_fd, fam, ipbuf, port,
                      static_cast<unsigned long long>(address_length), rc, err);
#endif
  return GuestSyscallResult::Error(err);
}

GuestSyscallResult
GuestSyscallDispatcher::SendTo(uint64_t guest_fd, uint64_t buffer,
                               uint64_t length, int flags, uint64_t address,
                               uint64_t address_length, bool receive) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if ((receive ? !address_space_.IsWritable(buffer, length)
               : !address_space_.IsReadable(buffer, length)) ||
      (address != 0 && address_length > 4096)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (NetCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
  if ((flags & MSG_DONTWAIT) == 0 && !HostFdNonblocking(host_fd) &&
      !WaitNetFd(host_fd, receive ? POLLIN : POLLOUT, threads_)) {
    return GuestSyscallResult::Error(NetCancelled(threads_) ? EINTR : errno);
  }
  const ssize_t result =
      receive
          ? ::recvfrom(
                host_fd, reinterpret_cast<void *>(buffer), length, flags,
                address == 0 ? nullptr : reinterpret_cast<sockaddr *>(address),
                address == 0 ? nullptr
                             : reinterpret_cast<socklen_t *>(address_length))
          : ::sendto(host_fd, reinterpret_cast<const void *>(buffer), length,
                     flags,
                     address == 0 ? nullptr
                                  : reinterpret_cast<const sockaddr *>(address),
                     static_cast<socklen_t>(address_length));
#if defined(__ANDROID__)
  if (nestvm::runtime::NetIoDiagnosticsEnabled()) {
    struct stat st{};
    if (::fstat(host_fd, &st) == 0 && S_ISSOCK(st.st_mode)) {
      static std::atomic<uint64_t> io_logs{0};
      if (length != 1 && io_logs.fetch_add(1) < 3000) {
        const unsigned char* p = reinterpret_cast<const unsigned char*>(
            receive ? reinterpret_cast<const void*>(buffer)
                    : reinterpret_cast<const void*>(buffer));
        const size_t n = static_cast<size_t>(length);
        __android_log_print(ANDROID_LOG_INFO, "NestVmNetIO",
                            "%s gfd=%llu hfd=%d len=%llu flags=0x%x rc=%zd err=%d buf=%02x%02x%02x%02x%02x%02x%02x%02x",
                            receive ? "recvfrom" : "sendto",
                            static_cast<unsigned long long>(guest_fd), host_fd,
                            static_cast<unsigned long long>(length), flags,
                            result, result < 0 ? errno : 0,
                            n > 0 ? p[0] : 0, n > 1 ? p[1] : 0, n > 2 ? p[2] : 0,
                            n > 3 ? p[3] : 0, n > 4 ? p[4] : 0, n > 5 ? p[5] : 0,
                            n > 6 ? p[6] : 0, n > 7 ? p[7] : 0);
      }
    }
  }
#endif
  if (result < 0) {
    const int error = errno;
    if (error == EAGAIN || error == EWOULDBLOCK) {
      NotifyFdWouldBlock(guest_fd,
                         receive ? kGuestEpollIn : kGuestEpollOut);
    }
    return GuestSyscallResult::Error(error);
  }
  return GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::SendMsg(uint64_t guest_fd,
                                                   uint64_t message,
                                                   int flags) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  GuestMsgHdr guest{};
  if (!address_space_.Read(message, &guest, sizeof(guest)) ||
      guest.iov_length > 1024 || guest.control_length > 65536 ||
      guest.name_length > 4096) {
    return GuestSyscallResult::Error(EFAULT);
  }
  std::vector<iovec> vectors(static_cast<size_t>(guest.iov_length));
  for (size_t index = 0; index < vectors.size(); ++index) {
    GuestIoVec vector{};
    if (!address_space_.Read(
            guest.iov + index * sizeof(GuestIoVec), &vector, sizeof(vector)) ||
        vector.length > SIZE_MAX ||
        !address_space_.IsReadable(vector.base, vector.length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    vectors[index].iov_base = reinterpret_cast<void *>(vector.base);
    vectors[index].iov_len = static_cast<size_t>(vector.length);
  }
  if (guest.name != 0 &&
      !address_space_.IsReadable(guest.name, guest.name_length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  std::vector<uint8_t> host_control;
  if (guest.control != 0 && guest.control_length != 0) {
    std::vector<uint8_t> control(static_cast<size_t>(guest.control_length));
    if (!address_space_.Read(guest.control, control.data(), control.size())) {
      return GuestSyscallResult::Error(EFAULT);
    }
    size_t offset = 0;
    while (offset + sizeof(GuestControlHeader) <= control.size()) {
      GuestControlHeader header{};
      std::memcpy(&header, control.data() + offset, sizeof(header));
      if (header.length < sizeof(header) ||
          header.length > control.size() - offset ||
          GuestControlAlign(header.length) > control.size() - offset) {
        return GuestSyscallResult::Error(EINVAL);
      }
      if (header.level == 1 && header.type == 1) {
        const size_t payload =
            static_cast<size_t>(header.length) - sizeof(header);
        if (payload % sizeof(uint32_t) != 0) {
          return GuestSyscallResult::Error(EINVAL);
        }
        const size_t count = payload / sizeof(uint32_t);
        std::vector<int> host_fds(count);
        for (size_t index = 0; index < count; ++index) {
          uint32_t passed_fd = 0;
          std::memcpy(&passed_fd,
                      control.data() + offset + sizeof(header) +
                          index * sizeof(uint32_t),
                      sizeof(passed_fd));
          host_fds[index] = HostFd(passed_fd);
          if (host_fds[index] < 0) {
            return GuestSyscallResult::Error(EBADF);
          }
        }
        const size_t begin = host_control.size();
        const size_t cmsg_length = CMSG_LEN(count * sizeof(int));
        host_control.resize(begin + CMSG_SPACE(count * sizeof(int)), 0);
        cmsghdr *cmsg =
            reinterpret_cast<cmsghdr *>(host_control.data() + begin);
        cmsg->cmsg_len = cmsg_length;
        cmsg->cmsg_level = SOL_SOCKET;
        cmsg->cmsg_type = SCM_RIGHTS;
        if (!host_fds.empty()) {
          std::memcpy(CMSG_DATA(cmsg), host_fds.data(),
                      host_fds.size() * sizeof(int));
        }
      }
      offset += GuestControlAlign(header.length);
    }
  }
  if (nestvm::runtime::NetIoDiagnosticsEnabled()) {
    static std::atomic<uint64_t> smsg_logs{0};
    if (smsg_logs.fetch_add(1) < 1000) {
      size_t total = 0;
      for (const auto& v : vectors) total += v.iov_len;
      __android_log_print(ANDROID_LOG_INFO, "NestVmNetIO",
                          "sendmsg gfd=%llu hfd=%d iovs=%zu bytes=%zu flags=0x%x",
                          static_cast<unsigned long long>(guest_fd), host_fd,
                          vectors.size(), total, flags);
    }
  }
  msghdr host{};
  host.msg_name = guest.name == 0 ? nullptr
                                  : reinterpret_cast<void *>(guest.name);
  host.msg_namelen = guest.name_length;
  host.msg_iov = vectors.data();
  host.msg_iovlen = vectors.size();
  host.msg_control =
      host_control.empty() ? nullptr : host_control.data();
  host.msg_controllen = host_control.size();
  host.msg_flags = 0;
  if (NetCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
  if ((flags & MSG_DONTWAIT) == 0 && !HostFdNonblocking(host_fd) &&
      !WaitNetFd(host_fd, POLLOUT, threads_)) {
    return GuestSyscallResult::Error(NetCancelled(threads_) ? EINTR : errno);
  }
  const ssize_t result = ::sendmsg(host_fd, &host, flags);
  if (nestvm::runtime::NetIoDiagnosticsEnabled()) {
    static std::atomic<uint64_t> smsg_res_logs{0};
    if (smsg_res_logs.fetch_add(1) < 2000) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmNetIO",
                          "sendmsg_rc gfd=%llu hfd=%d rc=%zd err=%d",
                          static_cast<unsigned long long>(guest_fd), host_fd, result,
                          result < 0 ? errno : 0);
    }
  }
  if (result < 0) {
    const int error = errno;
    if (error == EAGAIN || error == EWOULDBLOCK) {
      NotifyFdWouldBlock(guest_fd, kGuestEpollOut);
    }
    return GuestSyscallResult::Error(error);
  }
  return GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::RecvMsg(uint64_t guest_fd,
                                                   uint64_t message,
                                                   int flags) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  if (nestvm::runtime::NetIoDiagnosticsEnabled()) {
    static std::atomic<uint64_t> rmsg_logs{0};
    if (rmsg_logs.fetch_add(1) < 1000) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmNetIO",
                          "recvmsg gfd=%llu hfd=%d flags=0x%x",
                          static_cast<unsigned long long>(guest_fd), host_fd, flags);
    }
  }
  GuestMsgHdr guest{};
  if (!address_space_.Read(message, &guest, sizeof(guest)) ||
      guest.iov_length > 1024 || guest.control_length > 65536 ||
      guest.name_length > 4096) {
    return GuestSyscallResult::Error(EFAULT);
  }
  std::vector<iovec> vectors(static_cast<size_t>(guest.iov_length));
  for (size_t index = 0; index < vectors.size(); ++index) {
    GuestIoVec vector{};
    if (!address_space_.Read(
            guest.iov + index * sizeof(GuestIoVec), &vector, sizeof(vector)) ||
        vector.length > SIZE_MAX ||
        !address_space_.IsWritable(vector.base, vector.length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    vectors[index].iov_base = reinterpret_cast<void *>(vector.base);
    vectors[index].iov_len = static_cast<size_t>(vector.length);
  }
  if (guest.name != 0 &&
      !address_space_.IsWritable(guest.name, guest.name_length)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  std::vector<uint8_t> host_control(
      static_cast<size_t>(guest.control_length));
  msghdr host{};
  host.msg_name = guest.name == 0 ? nullptr
                                  : reinterpret_cast<void *>(guest.name);
  host.msg_namelen = guest.name_length;
  host.msg_iov = vectors.data();
  host.msg_iovlen = vectors.size();
  host.msg_control =
      host_control.empty() ? nullptr : host_control.data();
  host.msg_controllen = host_control.size();
  host.msg_flags = 0;
  if (NetCancelled(threads_)) return GuestSyscallResult::Error(EINTR);
  if ((flags & MSG_DONTWAIT) == 0 && !HostFdNonblocking(host_fd) &&
      !WaitNetFd(host_fd, POLLIN, threads_)) {
    return GuestSyscallResult::Error(NetCancelled(threads_) ? EINTR : errno);
  }
  const ssize_t result = ::recvmsg(host_fd, &host, flags);
  if (nestvm::runtime::NetIoDiagnosticsEnabled()) {
    static std::atomic<uint64_t> rmsg_res_logs{0};
    if (rmsg_res_logs.fetch_add(1) < 2000) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmNetIO",
                          "recvmsg_rc gfd=%llu hfd=%d rc=%zd err=%d",
                          static_cast<unsigned long long>(guest_fd), host_fd, result,
                          result < 0 ? errno : 0);
    }
  }
  if (result < 0) {
    const int error = errno;
    if (error == EAGAIN || error == EWOULDBLOCK) {
      NotifyFdWouldBlock(guest_fd, kGuestEpollIn);
    }
    return GuestSyscallResult::Error(error);
  }

  std::vector<uint32_t> passed_fds;
  std::vector<int> host_received_fds;
  for (cmsghdr *cmsg = CMSG_FIRSTHDR(&host); cmsg != nullptr;
       cmsg = CMSG_NXTHDR(&host, cmsg)) {
    if (cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS ||
        cmsg->cmsg_len < CMSG_LEN(0)) {
      continue;
    }
    const size_t payload = cmsg->cmsg_len - CMSG_LEN(0);
    const size_t count = payload / sizeof(int);
    const int *fds = reinterpret_cast<const int *>(CMSG_DATA(cmsg));
    for (size_t index = 0; index < count; ++index) {
      host_received_fds.push_back(fds[index]);
    }
  }
  size_t guest_control_length = 0;
  const size_t required_control =
      host_received_fds.empty()
          ? 0
          : GuestControlAlign(sizeof(GuestControlHeader) +
                              host_received_fds.size() * sizeof(uint32_t));
  if (!host_received_fds.empty() &&
      guest.control_length >= required_control) {
    for (int received_fd : host_received_fds) {
      passed_fds.push_back(
          static_cast<uint32_t>(AddGuestFd(received_fd, true)));
    }
    guest_control_length =
        GuestControlAlign(sizeof(GuestControlHeader) +
                          passed_fds.size() * sizeof(uint32_t));
  } else {
    for (int received_fd : host_received_fds) ::close(received_fd);
  }
  if (guest.control != 0) {
    const size_t copy_length =
        std::min<size_t>(guest_control_length, host_control.size());
    std::vector<uint8_t> control(guest_control_length, 0);
    if (!passed_fds.empty() && copy_length >= sizeof(GuestControlHeader)) {
      GuestControlHeader header{
          sizeof(GuestControlHeader) +
              passed_fds.size() * sizeof(uint32_t),
          1,
          1};
      std::memcpy(control.data(), &header, sizeof(header));
      std::memcpy(control.data() + sizeof(header), passed_fds.data(),
                  passed_fds.size() * sizeof(uint32_t));
    }
    if (copy_length != 0 &&
        !address_space_.Write(guest.control, control.data(), copy_length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
  }
  address_space_.WriteU32(message + 8, host.msg_namelen);
  address_space_.WriteU64(message + 40,
                          std::min<size_t>(guest_control_length,
                                           guest.control_length));
  address_space_.WriteU32(message + 48, host.msg_flags);
  return GuestSyscallResult::Ok(static_cast<uint64_t>(result));
}

GuestSyscallResult GuestSyscallDispatcher::SendMmsg(uint64_t guest_fd,
                                                    uint64_t messages,
                                                    uint64_t count,
                                                    int flags) {
  if (count > 1024 || (HostFd(guest_fd) < 0)) {
    return GuestSyscallResult::Error(
        count > 1024 ? EINVAL : EBADF);
  }
  uint64_t sent = 0;
  for (; sent < count; ++sent) {
    const uint64_t message = messages + sent * sizeof(GuestMmsgHdr);
    GuestSyscallResult result = SendMsg(guest_fd, message, flags);
    if (result.error != 0) {
      if (sent == 0) return GuestSyscallResult::Error(result.error);
      break;
    }
    address_space_.WriteU32(
        message + offsetof(GuestMmsgHdr, message_length),
        static_cast<uint32_t>(result.value));
  }
  return GuestSyscallResult::Ok(sent);
}

GuestSyscallResult GuestSyscallDispatcher::RecvMmsg(
    uint64_t guest_fd, uint64_t messages, uint64_t count, int flags,
    uint64_t timeout) {
  if (count > 1024) return GuestSyscallResult::Error(EINVAL);
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0) return GuestSyscallResult::Error(EBADF);
  uint64_t timeout_seconds = 0;
  uint64_t timeout_nanoseconds = 0;
  if (timeout != 0 &&
      (!address_space_.ReadU64(timeout, &timeout_seconds) ||
       !address_space_.ReadU64(timeout + 8, &timeout_nanoseconds) ||
       timeout_nanoseconds >= 1000000000)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  const auto timeout_duration =
      std::chrono::seconds(timeout_seconds) +
      std::chrono::nanoseconds(timeout_nanoseconds);
  const auto deadline = std::chrono::steady_clock::now() + timeout_duration;
  uint64_t received = 0;
  for (; received < count; ++received) {
    if (timeout != 0) {
      const auto now = std::chrono::steady_clock::now();
      if (now >= deadline) {
        if (received == 0) return GuestSyscallResult::Error(EAGAIN);
        break;
      }
      const int milliseconds =
          static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                               deadline - now)
                               .count());
      pollfd ready{host_fd, POLLIN, 0};
      const int status = ::poll(&ready, 1, milliseconds);
      if (status < 0) {
        if (received == 0) return GuestSyscallResult::Error(errno);
        break;
      }
      if (status == 0) {
        if (received == 0) return GuestSyscallResult::Error(EAGAIN);
        break;
      }
    }
    const uint64_t message = messages + received * sizeof(GuestMmsgHdr);
    GuestSyscallResult result = RecvMsg(guest_fd, message, flags);
    if (result.error != 0) {
      if (received == 0) return GuestSyscallResult::Error(result.error);
      break;
    }
    address_space_.WriteU32(
        message + offsetof(GuestMmsgHdr, message_length),
        static_cast<uint32_t>(result.value));
  }
  return GuestSyscallResult::Ok(received);
}

GuestSyscallResult
GuestSyscallDispatcher::SetSockOpt(uint64_t guest_fd, int level, int option,
                                   uint64_t value, uint64_t length, bool get) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  if (get) {
    uint32_t guest_length = 0;
    if (!address_space_.IsWritable(length, 4) ||
        !address_space_.ReadU32(length, &guest_length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    if (!address_space_.IsWritable(value, guest_length)) {
      return GuestSyscallResult::Error(EFAULT);
    }
    socklen_t host_length = static_cast<socklen_t>(guest_length);
    const int rc = ::getsockopt(host_fd, level, option,
                                reinterpret_cast<void *>(value), &host_length);
    const int err = errno;
#if defined(__ANDROID__)
    if (level == SOL_SOCKET && option == SO_ERROR) {
      int so_err = -1;
      if (rc == 0 && guest_length >= sizeof(int)) {
        std::memcpy(&so_err, reinterpret_cast<const void *>(value), sizeof(int));
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmNet",
                          "getsockopt SO_ERROR gfd=%llu hfd=%d rc=%d err=%d val=%d",
                          static_cast<unsigned long long>(guest_fd), host_fd, rc,
                          rc == 0 ? 0 : err, so_err);
    }
#endif
    if (rc != 0) return GuestSyscallResult::Error(err);
    address_space_.WriteU32(length, static_cast<uint32_t>(host_length));
    return GuestSyscallResult::Ok();
  }
  return ::setsockopt(host_fd, level, option,
                      reinterpret_cast<const void *>(value),
                      static_cast<socklen_t>(length)) == 0
             ? GuestSyscallResult::Ok()
             : GuestSyscallResult::Error(errno);
}

GuestSyscallResult GuestSyscallDispatcher::Shutdown(uint64_t guest_fd,
                                                    int how) {
  const int host_fd = HostFd(guest_fd);
  if (host_fd < 0)
    return GuestSyscallResult::Error(EBADF);
  return ::shutdown(host_fd, how) == 0 ? GuestSyscallResult::Ok()
                                       : GuestSyscallResult::Error(errno);
}
} // namespace nestvm::nativevm
