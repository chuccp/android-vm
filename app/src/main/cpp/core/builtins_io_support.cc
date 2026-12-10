#include "core/builtins_io_internal.h"

#include <arpa/inet.h>
#include <netinet/in.h>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "core/interpreter.h"

namespace dexvm::runtime {

bool ArrGetBytes(VArray *a, int32_t off, int32_t len, uint8_t *dst) {
  for (int32_t i = 0; i < len; i++) {
    uint64_t slot = 0;
    std::memcpy(&slot, a->data() + (static_cast<size_t>(off) + i) * 8,
                sizeof(slot));
    dst[i] = static_cast<uint8_t>(slot & 0xffu);
  }
  return true;
}

void ArrSetBytes(VArray *a, int32_t off, int32_t len, const uint8_t *src) {
  for (int32_t i = 0; i < len; i++) {
    uint64_t slot = src[i];
    std::memcpy(a->data() + (static_cast<size_t>(off) + i) * 8, &slot,
                sizeof(slot));
  }
}

// InetAddress → 地址字节（走 lib getAddress() 虚调用：Inet4=4/Inet6=16 字节）
// + scope（Inet6 getScopeId()，无该方法 = 0）
bool InetAddrBytes(VMState &state, VObject *ia, std::vector<uint8_t> *out,
                   int32_t *scope, bool *ok) {
  *scope = 0;
  if (ia == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "InetAddress");
    *ok = false;
    return false;
  }
  VMethod probe;
  probe.name = "getAddress";
  probe.return_type = "[B";
  VMethod *m = ia->klass->FindInterfaceImpl(&probe);
  if (m == nullptr) {
    state.ThrowNew("Ljava/net/SocketException;", "InetAddress without address");
    *ok = false;
    return false;
  }
  Value self_v{};
  self_v.ref = ia;
  Value r{};
  if (!InvokeMethod(state, m, &self_v, 1, &r) || !*ok) {
    *ok = false;
    return false;
  }
  VArray *arr = static_cast<VArray *>(r.ref);
  if (arr == nullptr || (arr->length != 4 && arr->length != 16)) {
    state.ThrowNew("Ljava/net/SocketException;", "InetAddress without address");
    *ok = false;
    return false;
  }
  out->resize(static_cast<size_t>(arr->length));
  ArrGetBytes(arr, 0, arr->length, out->data());
  if (arr->length == 16) {
    VMethod sp;
    sp.name = "getScopeId";
    sp.return_type = "I";
    VMethod *sm = ia->klass->FindInterfaceImpl(&sp);
    if (sm != nullptr) {
      Value sr{};
      if (InvokeMethod(state, sm, &self_v, 1, &sr) && *ok)
        *scope = sr.i;
    }
  }
  return true;
}

// InetAddress + port → sockaddr（v4=sockaddr_in / v6=sockaddr_in6+scope）
bool InetToSockaddr(VMState &state, VObject *ia, int32_t port,
                    sockaddr_storage *ss, socklen_t *slen, bool *ok) {
  std::vector<uint8_t> bytes;
  int32_t scope = 0;
  if (!InetAddrBytes(state, ia, &bytes, &scope, ok))
    return false;
  std::memset(ss, 0, sizeof(*ss));
  if (bytes.size() == 4) {
    sockaddr_in sin{};
    sin.sin_family = AF_INET;
    sin.sin_port = htons(static_cast<uint16_t>(port));
    std::memcpy(&sin.sin_addr, bytes.data(), 4);
    std::memcpy(ss, &sin, sizeof(sin));
    *slen = sizeof(sin);
  } else {
    sockaddr_in6 sin6{};
    sin6.sin6_family = AF_INET6;
    sin6.sin6_port = htons(static_cast<uint16_t>(port));
    std::memcpy(&sin6.sin6_addr, bytes.data(), 16);
    sin6.sin6_scope_id = static_cast<uint32_t>(scope);
    std::memcpy(ss, &sin6, sizeof(sin6));
    *slen = sizeof(sin6);
  }
  return true;
}

bool IsV4MappedV6(const sockaddr_in6 &sin6) {
  static const uint8_t pfx[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
  return std::memcmp(&sin6.sin6_addr, pfx, sizeof(pfx)) == 0;
}

bool IsLoopbackV6(const sockaddr_in6 &sin6) {
  static const uint8_t lo[16] = {0, 0, 0, 0, 0, 0, 0, 0,
                                 0, 0, 0, 0, 0, 0, 0, 1};
  return std::memcmp(&sin6.sin6_addr, lo, 16) == 0;
}

// 双栈口径适配（socketCreate 建 AF_INET6 双栈 socket；IPV6_V6ONLY=0）：
//   AF_INET6 socket + v4 目标 → v4-mapped；AF_INET socket + v6 目标 →
//   v4-mapped/::1 折回 v4，其余报 family 不支持。
bool AdaptSockaddrForSocket(int fd, sockaddr_storage *ss, socklen_t *slen,
                            std::string *err) {
  sockaddr_storage local{};
  socklen_t llen = sizeof(local);
  if (::getsockname(fd, reinterpret_cast<sockaddr *>(&local), &llen) != 0) {
    *err = std::strerror(errno);
    return false;
  }
  int sock_family = local.ss_family;
  int target_family = ss->ss_family;
  if (sock_family == target_family)
    return true;
  if (sock_family == AF_INET6 && target_family == AF_INET) {
    sockaddr_in sin{};
    std::memcpy(&sin, ss, sizeof(sin));
    sockaddr_in6 sin6{};
    sin6.sin6_family = AF_INET6;
    sin6.sin6_port = sin.sin_port;
    uint8_t *p = reinterpret_cast<uint8_t *>(&sin6.sin6_addr);
    p[10] = 0xff;
    p[11] = 0xff;
    std::memcpy(p + 12, &sin.sin_addr, 4);
    std::memcpy(ss, &sin6, sizeof(sin6));
    *slen = sizeof(sin6);
    return true;
  }
  if (sock_family == AF_INET && target_family == AF_INET6) {
    sockaddr_in6 sin6{};
    std::memcpy(&sin6, ss, sizeof(sin6));
    if (IsV4MappedV6(sin6)) {
      sockaddr_in sin{};
      sin.sin_family = AF_INET;
      sin.sin_port = sin6.sin6_port;
      std::memcpy(&sin.sin_addr,
                  reinterpret_cast<const uint8_t *>(&sin6.sin6_addr) + 12, 4);
      std::memcpy(ss, &sin, sizeof(sin));
      *slen = sizeof(sin);
      return true;
    }
    if (IsLoopbackV6(sin6)) {
      sockaddr_in sin{};
      sin.sin_family = AF_INET;
      sin.sin_port = sin6.sin6_port;
      uint32_t lo = htonl(INADDR_LOOPBACK);
      std::memcpy(&sin.sin_addr, &lo, 4);
      std::memcpy(ss, &sin, sizeof(sin));
      *slen = sizeof(sin);
      return true;
    }
    *err = "address family not supported by socket";
    return false;
  }
  *err = "address family not supported by socket";
  return false;
}

VObject *SockaddrToInetAddress(VMState &state, const sockaddr_storage &ss,
                               bool *ok) {
  if (ss.ss_family == AF_INET) {
    sockaddr_in sin{};
    std::memcpy(&sin, &ss, sizeof(sin));
    return MakeInetAddressBytes(
        state, reinterpret_cast<const uint8_t *>(&sin.sin_addr), 4, nullptr, 0,
        ok);
  }
  sockaddr_in6 sin6{};
  std::memcpy(&sin6, &ss, sizeof(sin6));
  const uint8_t *p = reinterpret_cast<const uint8_t *>(&sin6.sin6_addr);
  if (IsV4MappedV6(sin6)) {
    return MakeInetAddressBytes(state, p + 12, 4, nullptr, 0, ok);
  }
  return MakeInetAddressBytes(state, p, 16, nullptr,
                              static_cast<int32_t>(sin6.sin6_scope_id), ok);
}

} // namespace dexvm::runtime