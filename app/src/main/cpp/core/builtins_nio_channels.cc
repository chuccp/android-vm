// 【GMP 多 Carrier】本文件内的 select 唤醒登记（g_wake_read_by_write /
// g_wait_task_by_read）已由 thread_local 改为进程级共享：假定同一进程同一时刻
// 只有一个活跃 VM 会话（AppProcessManager 只有单个 active_id_），各 Carrier
// 线程共用同一张表。读写由 g_select_mu 保护；wake 会进调度器，故在锁外调用。
#include "core/builtins.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/classloader.h"
#include "core/builtins_api/io.h"
#include "core/builtins_api/thread.h"
#include "core/builtins_io_internal.h"
#include "core/interpreter.h"

#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace dexvm::runtime {
using namespace object_access;

// NIO 通道/选择器 native 面（sun.nio.ch.VmChannelIO；netty NIO 传输面）
// 通道 = 宿主 fd（非阻塞语义按 fd 标志）；选择器 = poll(fds) 就绪判定 +
// 自唤醒管道。地址面复用 InetAddress/sockaddr 既有缝（零特判）。
// =====================================================================
namespace {
bool NioTraceEnabled() {
  static int enabled = -1;
  if (enabled < 0)
    enabled = std::getenv("DEXVM_TRACE_NIO") != nullptr ? 1 : 0;
  return enabled == 1;
}

void ChannelSetNonBlocking(int fd, bool nonblocking) {
  int flags = ::fcntl(fd, F_GETFL, 0);
  if (flags < 0)
    return;
  if (nonblocking) {
    flags |= O_NONBLOCK;
  } else {
    flags &= ~O_NONBLOCK;
  }
  ::fcntl(fd, F_SETFL, flags);
}

void ChannelNoSigPipe(int fd) {
#ifdef SO_NOSIGPIPE
  int on = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#else
  (void)fd;
#endif
}

bool SocketAddressToSockaddr(VMState &state, VObject *isa, sockaddr_storage *ss,
                             socklen_t *slen, bool *ok) {
  Value addr{};
  if (!InvokeVirtualNamed(state, isa, "getAddress", {},
                          "Ljava/net/InetAddress;", nullptr, 0, &addr)) {
    *ok = false;
    return false;
  }
  if (addr.ref == nullptr) {
    state.ThrowNew("Ljava/net/UnknownHostException;",
                   "unresolved socket address");
    *ok = false;
    return false;
  }
  Value port{};
  if (!InvokeVirtualNamed(state, isa, "getPort", {}, "I", nullptr, 0, &port)) {
    *ok = false;
    return false;
  }
  return InetToSockaddr(state, static_cast<VObject *>(addr.ref), port.i, ss,
                        slen, ok);
}

VObject *MakeInetSocketAddress(VMState &state, const sockaddr_storage &ss,
                               bool *ok) {
  VObject *ia = SockaddrToInetAddress(state, ss, ok);
  if (!*ok)
    return nullptr;
  uint16_t port = 0;
  if (ss.ss_family == AF_INET) {
    sockaddr_in sin{};
    std::memcpy(&sin, &ss, sizeof(sin));
    port = ntohs(sin.sin_port);
  } else if (ss.ss_family == AF_INET6) {
    sockaddr_in6 sin6{};
    std::memcpy(&sin6, &ss, sizeof(sin6));
    port = ntohs(sin6.sin6_port);
  }
  VClass *cls = state.linker->FindClass("Ljava/net/InetSocketAddress;");
  if (cls == nullptr || !CheckClassDefinition(state, cls) ||
      !state.linker->InitializeClass(cls, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/InternalError;", "InetSocketAddress missing");
    }
    *ok = false;
    return nullptr;
  }
  VObject *obj = state.linker->AllocObject(cls);
  if (obj == nullptr) {
    ThrowOOM(state, "InetSocketAddress");
    *ok = false;
    return nullptr;
  }
  VMethod probe;
  probe.name = "<init>";
  probe.return_type = "V";
  probe.param_types = {"Ljava/net/InetAddress;", "I"};
  VMethod *ctor = cls->FindInterfaceImpl(&probe);
  if (ctor == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;",
                   "InetSocketAddress ctor missing");
    *ok = false;
    return nullptr;
  }
  Value args[3] = {};
  args[0].ref = obj;
  args[1].ref = reinterpret_cast<ObjHeader *>(ia);
  args[2].i = port;
  Value ignored{};
  if (!InvokeMethod(state, ctor, args, 3, &ignored)) {
    *ok = false;
    return nullptr;
  }
  *ok = true;
  return obj;
}

// 直接缓冲区地址（lib java.nio.Buffer.address；非直接缓冲区返回 nullptr）。
uint8_t *DirectBufferBase(VObject *buf) {
  if (buf == nullptr || buf->klass == nullptr)
    return nullptr;
  VField *f = FindInstanceField(buf->klass, "address");
  if (f == nullptr || f->type_descriptor != "J")
    return nullptr;
  int64_t addr = 0;
  std::memcpy(&addr, buf->field_data() + f->offset, sizeof(addr));
  return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(addr));
}

int ChannelRecv(int fd, void *dst, size_t len) {
  ssize_t n;
  do {
    n = ::recv(fd, dst, len, 0);
  } while (n < 0 && errno == EINTR);
  if (n < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK)
      return 0; // 非阻塞：暂无数据
    return -2;  // 其它错误（调用方抛）
  }
  return static_cast<int>(n);
}

int ChannelSend(int fd, const void *src, size_t len) {
  int flags = 0;
#ifdef MSG_NOSIGNAL
  flags = MSG_NOSIGNAL;
#endif
  ssize_t n;
  do {
    n = ::send(fd, src, len, flags);
  } while (n < 0 && errno == EINTR);
  if (n < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK)
      return 0;
    return -2;
  }
  return static_cast<int>(n);
}
} // namespace

Value ChannelOpenStreamSocket(VMState &state, VObject *self, const Value *args,
                              size_t n, bool *ok) {
  (void)self;
  (void)args;
  (void)n;
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    state.ThrowNew("Ljava/io/IOException;",
                   std::string("socket: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  ChannelNoSigPipe(fd);
  Value r{};
  r.i = fd;
  *ok = true;
  return r;
}

Value ChannelBind(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  VObject *isa = n > 1 ? static_cast<VObject *>(args[1].ref) : nullptr;
  if (fd < 0 || isa == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "channel bind args");
    *ok = false;
    return Value{};
  }
  sockaddr_storage ss{};
  socklen_t slen = 0;
  if (!SocketAddressToSockaddr(state, isa, &ss, &slen, ok))
    return Value{};
  std::string adapt_err;
  if (!AdaptSockaddrForSocket(fd, &ss, &slen, &adapt_err)) {
    state.ThrowNew("Ljava/net/SocketException;",
                   "bind address family: " + adapt_err);
    *ok = false;
    return Value{};
  }
  if (::bind(fd, reinterpret_cast<sockaddr *>(&ss), slen) != 0) {
    state.ThrowNew("Ljava/net/SocketException;",
                   std::string("bind: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  *ok = true;
  return Value{};
}

Value ChannelListen(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  int backlog = n > 1 && args[1].i > 0 ? args[1].i : 50;
  if (fd < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "channel listen fd");
    *ok = false;
    return Value{};
  }
  if (::listen(fd, backlog) != 0) {
    state.ThrowNew("Ljava/net/SocketException;",
                   std::string("listen: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  *ok = true;
  return Value{};
}

Value ChannelAccept(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  int newfd;
  do {
    newfd = ::accept(fd, nullptr, nullptr);
  } while (newfd < 0 && errno == EINTR);
  Value r{};
  if (newfd < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      r.i = -1; // 无就绪连接（非阻塞）
      *ok = true;
      return r;
    }
    state.ThrowNew("Ljava/io/IOException;",
                   std::string("accept: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  ChannelNoSigPipe(newfd);
  if (NioTraceEnabled())
    std::fprintf(stderr, "[nio] accept fd=%d -> %d\n", fd, newfd);
  r.i = newfd;
  *ok = true;
  return r;
}

Value ChannelConnect(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  VObject *isa = n > 1 ? static_cast<VObject *>(args[1].ref) : nullptr;
  if (fd < 0 || isa == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;",
                   "channel connect args");
    *ok = false;
    return Value{};
  }
  sockaddr_storage ss{};
  socklen_t slen = 0;
  if (!SocketAddressToSockaddr(state, isa, &ss, &slen, ok))
    return Value{};
  std::string adapt_err;
  if (!AdaptSockaddrForSocket(fd, &ss, &slen, &adapt_err)) {
    state.ThrowNew("Ljava/net/SocketException;",
                   "connect address family: " + adapt_err);
    *ok = false;
    return Value{};
  }
  int rc;
  do {
    rc = ::connect(fd, reinterpret_cast<sockaddr *>(&ss), slen);
  } while (rc < 0 && errno == EINTR);
  Value r{};
  if (rc == 0) {
    r.i = 1; // 已连接
    *ok = true;
    return r;
  }
  if (errno == EINPROGRESS || errno == EWOULDBLOCK) {
    r.i = 0; // 连接挂起（selector OP_CONNECT）
    *ok = true;
    return r;
  }
  state.ThrowNew("Ljava/net/ConnectException;",
                 std::string("connect: ") + std::strerror(errno));
  *ok = false;
  return Value{};
}

Value ChannelFinishConnect(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  int err = 0;
  socklen_t len = sizeof(err);
  Value r{};
  if (fd < 0 || ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0) {
    state.ThrowNew("Ljava/io/IOException;", "finishConnect: socket error");
    *ok = false;
    return Value{};
  }
  if (err == 0) {
    r.i = 1;
    *ok = true;
    return r;
  }
  if (err == EINPROGRESS || err == EALREADY) {
    r.i = 0;
    *ok = true;
    return r;
  }
  state.ThrowNew("Ljava/net/ConnectException;",
                 std::string("finishConnect: ") + std::strerror(err));
  *ok = false;
  return Value{};
}

Value ChannelReadDirect(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  VObject *buf = n > 1 ? static_cast<VObject *>(args[1].ref) : nullptr;
  int pos = n > 2 ? args[2].i : 0;
  int len = n > 3 ? args[3].i : 0;
  uint8_t *base = DirectBufferBase(buf);
  if (fd < 0 || base == nullptr || pos < 0 || len <= 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "readDirect args");
    *ok = false;
    return Value{};
  }
  int got = ChannelRecv(fd, base + pos, static_cast<size_t>(len));
  if (NioTraceEnabled())
    std::fprintf(stderr, "[nio] readD fd=%d pos=%d len=%d -> %d\n", fd, pos,
                 len, got);
  if (got == -2) {
    state.ThrowNew("Ljava/io/IOException;",
                   std::string("read: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = got; // -1 EOF / 0 would-block / >0 bytes
  *ok = true;
  return r;
}

Value ChannelReadHeap(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  VArray *arr = n > 1 ? static_cast<VArray *>(args[1].ref) : nullptr;
  int off = n > 2 ? args[2].i : 0;
  int len = n > 3 ? args[3].i : 0;
  if (fd < 0 || arr == nullptr || off < 0 || len <= 0 ||
      off + len > arr->length) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "readHeap args");
    *ok = false;
    return Value{};
  }
  std::vector<uint8_t> tmp(static_cast<size_t>(len));
  int got = ChannelRecv(fd, tmp.data(), static_cast<size_t>(len));
  if (got > 0)
    ArrSetBytes(arr, off, got, tmp.data());
  if (NioTraceEnabled())
    std::fprintf(stderr, "[nio] readH fd=%d off=%d len=%d -> %d\n", fd, off,
                 len, got);
  if (got == -2) {
    state.ThrowNew("Ljava/io/IOException;",
                   std::string("read: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = got;
  *ok = true;
  return r;
}

Value ChannelWriteDirect(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  VObject *buf = n > 1 ? static_cast<VObject *>(args[1].ref) : nullptr;
  int pos = n > 2 ? args[2].i : 0;
  int len = n > 3 ? args[3].i : 0;
  uint8_t *base = DirectBufferBase(buf);
  if (fd < 0 || base == nullptr || pos < 0 || len <= 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "writeDirect args");
    *ok = false;
    return Value{};
  }
  int put = ChannelSend(fd, base + pos, static_cast<size_t>(len));
  if (NioTraceEnabled())
    std::fprintf(stderr, "[nio] writeD fd=%d pos=%d len=%d -> %d\n", fd, pos,
                 len, put);
  if (put == -2) {
    state.ThrowNew("Ljava/io/IOException;",
                   std::string("write: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = put; // 0 = would-block
  *ok = true;
  return r;
}

Value ChannelWriteHeap(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  VArray *arr = n > 1 ? static_cast<VArray *>(args[1].ref) : nullptr;
  int off = n > 2 ? args[2].i : 0;
  int len = n > 3 ? args[3].i : 0;
  if (fd < 0 || arr == nullptr || off < 0 || len <= 0 ||
      off + len > arr->length) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "writeHeap args");
    *ok = false;
    return Value{};
  }
  std::vector<uint8_t> tmp(static_cast<size_t>(len));
  ArrGetBytes(arr, off, len, tmp.data());
  int put = ChannelSend(fd, tmp.data(), static_cast<size_t>(len));
  if (NioTraceEnabled())
    std::fprintf(stderr, "[nio] writeH fd=%d off=%d len=%d -> %d\n", fd, off,
                 len, put);
  if (put == -2) {
    state.ThrowNew("Ljava/io/IOException;",
                   std::string("write: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = put;
  *ok = true;
  return r;
}

Value ChannelCloseFd(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  if (fd >= 0)
    ::close(fd);
  *ok = true;
  return Value{};
}

Value ChannelSetBlocking(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  (void)state;
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  bool block = n > 1 && args[1].i != 0; // Java configureBlocking(block)
  if (fd >= 0)
    ChannelSetNonBlocking(fd, !block);
  *ok = true;
  return Value{};
}

Value ChannelLocalAddress(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  sockaddr_storage ss{};
  socklen_t len = sizeof(ss);
  if (fd < 0 ||
      ::getsockname(fd, reinterpret_cast<sockaddr *>(&ss), &len) != 0) {
    state.ThrowNew("Ljava/io/IOException;", "getLocalAddress");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = MakeInetSocketAddress(state, ss, ok);
  return r;
}

Value ChannelRemoteAddress(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok) {
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  sockaddr_storage ss{};
  socklen_t len = sizeof(ss);
  if (fd < 0 ||
      ::getpeername(fd, reinterpret_cast<sockaddr *>(&ss), &len) != 0) {
    *ok = true;
    return Value{}; // 未连接：null（JDK getRemoteAddress 对未连接返回 null）
  }
  Value r{};
  r.ref = MakeInetSocketAddress(state, ss, ok);
  return r;
}

Value ChannelShutdownInput(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok) {
  (void)state;
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  if (fd >= 0)
    ::shutdown(fd, SHUT_RD);
  *ok = true;
  return Value{};
}

Value ChannelShutdownOutput(VMState &state, VObject *self, const Value *args,
                            size_t n, bool *ok) {
  (void)state;
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  if (fd >= 0)
    ::shutdown(fd, SHUT_WR);
  *ok = true;
  return Value{};
}

Value ChannelSetSockOpt(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  int value = (n > 1 && args[1].i != 0) ? 1 : 0;
  // args[2] = option id（0=TCP_NODELAY 1=SO_KEEPALIVE 2=SO_REUSEADDR
  // 3=SO_RCVBUF 4=SO_SNDBUF）
  int opt = n > 2 ? args[2].i : 0;
  if (fd >= 0) {
    if (opt == 0) {
      ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &value, sizeof(value));
    } else if (opt == 1) {
      ::setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &value, sizeof(value));
    } else if (opt == 2) {
      ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &value, sizeof(value));
    } else if (opt == 3) {
      ::setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &value, sizeof(value));
    } else if (opt == 4) {
      ::setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &value, sizeof(value));
    }
  }
  *ok = true;
  return Value{};
}

namespace {
// select 协程化：等待中的 guest task 登记（read fd -> task），wakeup 直醒；
// 常规就绪变化由切片超时（≤kSelectSliceMs）兜底，避免单 carrier 被 poll 独占。
constexpr int kSelectSliceMs = 20;
// select 唤醒登记（进程级共享；锁 = g_select_mu）：多 Carrier 下写端与读端
// 必须看到同一张表（原先按线程分片 = 跨 Carrier 唤醒失效）。
std::mutex g_select_mu;
std::unordered_map<int, int> g_wake_read_by_write;
std::unordered_map<int, void *> g_wait_task_by_read;
} // namespace

Value ChannelNewWakeupPipe(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok) {
  (void)self;
  (void)args;
  (void)n;
  int fds[2] = {-1, -1};
  if (::pipe(fds) != 0) {
    state.ThrowNew("Ljava/io/IOException;", "wakeup pipe");
    *ok = false;
    return Value{};
  }
  ChannelSetNonBlocking(fds[0], true);
  ChannelSetNonBlocking(fds[1], true);
  {
    std::lock_guard<std::mutex> lk(g_select_mu);
    g_wake_read_by_write[fds[1]] = fds[0];
  }
  VArray *arr = state.linker->AllocArray(state.linker->FindClass("[I"), 2);
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "wakeup pipe array");
    *ok = false;
    return Value{};
  }
  int tmp = fds[0];
  std::memcpy(arr->data(), &tmp, 4);
  tmp = fds[1];
  std::memcpy(arr->data() + 8, &tmp, 4);
  Value r{};
  r.ref = arr;
  *ok = true;
  return r;
}

Value ChannelWakeupSignal(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  (void)self;
  int fd = n > 0 ? args[0].i : -1;
  if (fd >= 0) {
    const char b = 1;
    ssize_t rc = ::write(fd, &b, 1);
    (void)rc;
    // 等待中的 select 直接唤醒（不必等切片超时）：表项快照后放锁，
    // wake 会进调度器——不得持锁调用。
    void *wait_task = nullptr;
    {
      std::lock_guard<std::mutex> lk(g_select_mu);
      auto it = g_wake_read_by_write.find(fd);
      if (it != g_wake_read_by_write.end()) {
        auto w = g_wait_task_by_read.find(it->second);
        if (w != g_wait_task_by_read.end())
          wait_task = w->second;
      }
    }
    const GuestSchedOps *ops = GuestSched();
    if (wait_task != nullptr && ops != nullptr) {
      ops->wake(wait_task, kGuestWaitJoin);
    }
  }
  *ok = true;
  return Value{};
}

Value ChannelSelect(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)self;
  (void)state;
  VArray *fds = n > 0 ? static_cast<VArray *>(args[0].ref) : nullptr;
  VArray *ops = n > 1 ? static_cast<VArray *>(args[1].ref) : nullptr;
  int wake_fd = n > 2 ? args[2].i : -1;
  int64_t timeout_ms = n > 3 ? args[3].l : -1;
  Value r{};
  if (fds == nullptr || ops == nullptr || fds->length != ops->length) {
    *ok = false;
    return r;
  }
  int count = fds->length;
  std::vector<struct pollfd> pfds;
  std::vector<int> key_ops;
  pfds.reserve(static_cast<size_t>(count) + 1);
  key_ops.reserve(static_cast<size_t>(count));
  for (int i = 0; i < count; i++) {
    int fd = 0;
    int op = 0;
    std::memcpy(&fd, fds->data() + static_cast<size_t>(i) * 8, 4);
    std::memcpy(&op, ops->data() + static_cast<size_t>(i) * 8, 4);
    if (fd < 0) {
      // 占位（无效 key）：ready=0，不参与 poll
      struct pollfd ph {};
      ph.fd = -1;
      pfds.push_back(ph);
      key_ops.push_back(0);
      continue;
    }
    struct pollfd p {};
    p.fd = fd;
    p.events = 0;
    if ((op & 0x1) != 0 || (op & 0x10) != 0)
      p.events |= POLLIN; // READ/ACCEPT
    if ((op & 0x4) != 0 || (op & 0x8) != 0)
      p.events |= POLLOUT; // WRITE/CONNECT
    pfds.push_back(p);
    key_ops.push_back(op);
  }
  struct pollfd wake_pfd {};
  int wake_index = -1;
  if (wake_fd >= 0) {
    wake_pfd.fd = wake_fd;
    wake_pfd.events = POLLIN;
    wake_index = static_cast<int>(pfds.size());
    pfds.push_back(wake_pfd);
  }
  // 协程化 select：poll 只做切片（≤kSelectSliceMs），无就绪时经调度器等待
  // 切片——单 carrier 下其他 GuestTask（定时器/业务线程）得以推进；wakeup
  // 立即唤醒等待任务重查就绪（native ChannelWakeupSignal）。
  auto start = std::chrono::steady_clock::now();
  int rc = 0;
  for (;;) {
    do {
      rc =
          ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), kSelectSliceMs);
    } while (rc < 0 && errno == EINTR);
    if (rc != 0)
      break;
    if (timeout_ms == 0)
      break; // selectNow：非阻塞一次
    long long elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - start)
                            .count();
    long long remaining = timeout_ms < 0 ? -1 : timeout_ms - elapsed;
    if (timeout_ms >= 0 && remaining <= 0)
      break;
    const GuestSchedOps *ops = GuestSched();
    if (ops != nullptr) {
      void *me = ops->current_task();
      if (me != nullptr && wake_fd >= 0) {
        std::lock_guard<std::mutex> lk(g_select_mu);
        g_wait_task_by_read[wake_fd] = me;
      }
      ops->wait(
          kGuestWaitJoin, ops->now_ms() + kSelectSliceMs,
          [](void *) -> bool { return false; }, nullptr);
      if (me != nullptr && wake_fd >= 0) {
        std::lock_guard<std::mutex> lk(g_select_mu);
        g_wait_task_by_read.erase(wake_fd);
      }
    } else {
      struct timespec ts {};
      ts.tv_sec = 0;
      ts.tv_nsec = kSelectSliceMs * 1000000L;
      ::nanosleep(&ts, nullptr);
    }
  }
  if (wake_index >= 0 &&
      (pfds[static_cast<size_t>(wake_index)].revents & POLLIN) != 0) {
    char drain[64];
    while (::read(wake_fd, drain, sizeof(drain)) > 0) {
    }
  }
  int ready = 0;
  for (int i = 0; i < count; i++) {
    int op = key_ops[static_cast<size_t>(i)];
    struct pollfd &p = pfds[static_cast<size_t>(i)];
    int out = 0;
    if (p.fd >= 0) {
      if ((p.revents & (POLLIN | POLLHUP | POLLERR)) != 0)
        out |= (op & 0x1) | (op & 0x10);
      if ((p.revents & POLLOUT) != 0)
        out |= (op & 0x4) | (op & 0x8);
      if (out != 0)
        ready++;
    }
    std::memcpy(ops->data() + static_cast<size_t>(i) * 8, &out, 4);
  }
  if (NioTraceEnabled() && ready > 0) {
    std::fprintf(stderr, "[nio] select ready=%d", ready);
    for (int i = 0; i < count; i++) {
      int fd = 0, op = 0;
      std::memcpy(&fd, fds->data() + static_cast<size_t>(i) * 8, 4);
      std::memcpy(&op, ops->data() + static_cast<size_t>(i) * 8, 4);
      if (op != 0)
        std::fprintf(stderr, " (fd=%d op=%d)", fd, op);
    }
    std::fprintf(stderr, "\n");
  }
  r.i = ready;
  *ok = true;
  return r;
}

} // namespace dexvm::runtime
