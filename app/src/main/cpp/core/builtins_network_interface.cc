#include "core/builtins.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/io.h"
#include "core/builtins_api/system.h"
#include "core/builtins_io_internal.h"
#include "core/interpreter.h"
#include "hostbridge/host_values.h"

#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace nestvm::runtime {
using namespace object_access;

// ---- java.net.NetworkInterface native 面（ifaddrs 枚举；AOSP 形态）----
namespace {
struct IfaceInfo {
  std::string name;
  int index = 0;
  std::vector<VObject *> addrs;
};

std::vector<IfaceInfo> CollectInterfaces(VMState &state, bool *ok) {
  std::vector<IfaceInfo> out;
  struct ifaddrs *list = nullptr;
  if (::getifaddrs(&list) != 0) {
    *ok = true; // 无可枚举接口：空集（JDK 语义）
    return out;
  }
  for (struct ifaddrs *it = list; it != nullptr; it = it->ifa_next) {
    if (it->ifa_name == nullptr || it->ifa_addr == nullptr)
      continue;
    int family = it->ifa_addr->sa_family;
    if (family != AF_INET && family != AF_INET6)
      continue;
    VObject *addr = nullptr;
    if (family == AF_INET) {
      auto *sin = reinterpret_cast<sockaddr_in *>(it->ifa_addr);
      addr = MakeInetAddressBytes(
          state, reinterpret_cast<const uint8_t *>(&sin->sin_addr), 4, nullptr,
          0, ok);
    } else {
      auto *sin6 = reinterpret_cast<sockaddr_in6 *>(it->ifa_addr);
      addr = MakeInetAddressBytes(
          state, reinterpret_cast<const uint8_t *>(&sin6->sin6_addr), 16,
          nullptr, static_cast<int32_t>(sin6->sin6_scope_id), ok);
    }
    if (!*ok) {
      ::freeifaddrs(list);
      return out;
    }
    IfaceInfo *info = nullptr;
    for (auto &e : out) {
      if (e.name == it->ifa_name) {
        info = &e;
        break;
      }
    }
    if (info == nullptr) {
      IfaceInfo created;
      created.name = it->ifa_name;
      created.index = static_cast<int>(::if_nametoindex(it->ifa_name));
      out.push_back(std::move(created));
      info = &out.back();
    }
    info->addrs.push_back(addr);
  }
  ::freeifaddrs(list);
  return out;
}

VObject *MakeNetworkInterfaceObject(VMState &state, const IfaceInfo &info,
                                    bool *ok) {
  VClass *ni = state.linker->FindClass("Ljava/net/NetworkInterface;");
  if (ni == nullptr || !CheckClassDefinition(state, ni) ||
      !state.linker->InitializeClass(ni, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/InternalError;", "NetworkInterface missing");
    }
    *ok = false;
    return nullptr;
  }
  VObject *obj = state.linker->AllocObject(ni);
  VClass *ia_cls = state.linker->FindClass("[Ljava/net/InetAddress;");
  VArray *arr = ia_cls != nullptr
                    ? state.linker->AllocArray(
                          ia_cls, static_cast<int32_t>(info.addrs.size()))
                    : nullptr;
  if (obj == nullptr || arr == nullptr) {
    ThrowOOM(state, "NetworkInterface");
    *ok = false;
    return nullptr;
  }
  for (size_t i = 0; i < info.addrs.size(); i++) {
    ArrSetRef(arr, static_cast<int32_t>(i),
              reinterpret_cast<ObjHeader *>(info.addrs[i]));
  }
  std::u16string u16;
  for (char c : info.name)
    u16.push_back(static_cast<char16_t>(static_cast<unsigned char>(c)));
  VString *name = state.linker->AllocString(u16);
  VMethod probe;
  probe.name = "<init>";
  probe.return_type = "V";
  probe.param_types = {"Ljava/lang/String;", "I", "[Ljava/net/InetAddress;"};
  VMethod *ctor = ni->FindInterfaceImpl(&probe);
  if (ctor == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;",
                   "NetworkInterface ctor missing");
    *ok = false;
    return nullptr;
  }
  Value args[4] = {};
  args[0].ref = obj;
  args[1].ref = name;
  args[2].i = info.index;
  args[3].ref = arr;
  Value ignored{};
  if (!InvokeMethod(state, ctor, args, 4, &ignored)) {
    *ok = false;
    return nullptr;
  }
  *ok = true;
  return obj;
}

unsigned IffFlagsForName(const std::string &name) {
  unsigned flags = 0;
  struct ifaddrs *list = nullptr;
  if (::getifaddrs(&list) == 0) {
    for (struct ifaddrs *it = list; it != nullptr; it = it->ifa_next) {
      if (it->ifa_name != nullptr && name == it->ifa_name) {
        flags = it->ifa_flags;
        break;
      }
    }
    ::freeifaddrs(list);
  }
  return flags;
}
} // namespace

Value NetIfInit(VMState &state, VObject *self, const Value *args, size_t n,
                bool *ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

Value NetIfGetAll(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)self;
  (void)args;
  (void)n;
  std::vector<IfaceInfo> infos = CollectInterfaces(state, ok);
  if (!*ok)
    return Value{};
  VClass *arr_cls = state.linker->FindClass("[Ljava/net/NetworkInterface;");
  VArray *arr = arr_cls != nullptr
                    ? state.linker->AllocArray(
                          arr_cls, static_cast<int32_t>(infos.size()))
                    : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "NetworkInterface[]");
    *ok = false;
    return Value{};
  }
  for (size_t i = 0; i < infos.size(); i++) {
    VObject *ni = MakeNetworkInterfaceObject(state, infos[i], ok);
    if (!*ok)
      return Value{};
    ArrSetRef(arr, static_cast<int32_t>(i), reinterpret_cast<ObjHeader *>(ni));
  }
  Value r{};
  r.ref = arr;
  *ok = true;
  return r;
}

Value NetIfGetByName(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)self;
  std::string name = n > 0 ? Mutf8Arg(args[0]) : "";
  std::vector<IfaceInfo> infos = CollectInterfaces(state, ok);
  if (!*ok)
    return Value{};
  for (const auto &info : infos) {
    if (info.name == name) {
      Value r{};
      r.ref = MakeNetworkInterfaceObject(state, info, ok);
      return r;
    }
  }
  *ok = true;
  return Value{}; // null（JDK：不存在返回 null）
}

Value NetIfGetByIndex(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)self;
  int index = n > 0 ? args[0].i : 0;
  std::vector<IfaceInfo> infos = CollectInterfaces(state, ok);
  if (!*ok)
    return Value{};
  for (const auto &info : infos) {
    if (info.index == index) {
      Value r{};
      r.ref = MakeNetworkInterfaceObject(state, info, ok);
      return r;
    }
  }
  *ok = true;
  return Value{};
}

Value NetIfGetByInetAddress(VMState &state, VObject *self, const Value *args,
                            size_t n, bool *ok) {
  (void)self;
  VObject *ia = n > 0 ? static_cast<VObject *>(args[0].ref) : nullptr;
  if (ia == nullptr) {
    *ok = true;
    return Value{};
  }
  std::vector<uint8_t> want;
  int32_t scope = 0;
  if (!InetAddrBytes(state, ia, &want, &scope, ok))
    return Value{};
  std::vector<IfaceInfo> infos = CollectInterfaces(state, ok);
  if (!*ok)
    return Value{};
  for (const auto &info : infos) {
    for (VObject *addr : info.addrs) {
      std::vector<uint8_t> have;
      int32_t have_scope = 0;
      if (!InetAddrBytes(state, addr, &have, &have_scope, ok))
        return Value{};
      if (have == want) {
        Value r{};
        r.ref = MakeNetworkInterfaceObject(state, info, ok);
        return r;
      }
    }
  }
  *ok = true;
  return Value{};
}

namespace {
Value NetIfFlagProbe(VMState &state, const Value *args, size_t n, unsigned flag,
                     bool negate, bool *ok) {
  (void)state;
  std::string name = n > 0 ? Mutf8Arg(args[0]) : "";
  unsigned flags = IffFlagsForName(name);
  bool set = (flags & flag) != 0;
  Value r{};
  r.i = (negate ? !set : set) ? 1 : 0;
  *ok = true;
  return r;
}
} // namespace

Value NetIfIsUp(VMState &state, VObject *self, const Value *args, size_t n,
                bool *ok) {
  (void)self;
  return NetIfFlagProbe(state, args, n, IFF_UP, false, ok);
}
Value NetIfIsLoopback(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)self;
  return NetIfFlagProbe(state, args, n, IFF_LOOPBACK, false, ok);
}
Value NetIfSupportsMulticast(VMState &state, VObject *self, const Value *args,
                             size_t n, bool *ok) {
  (void)self;
  return NetIfFlagProbe(state, args, n, IFF_MULTICAST, false, ok);
}
Value NetIfIsP2P(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  (void)self;
  return NetIfFlagProbe(state, args, n, IFF_POINTOPOINT, false, ok);
}

Value NetIfGetMTU(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)state;
  (void)self;
  std::string name = n > 0 ? Mutf8Arg(args[0]) : "";
  int mtu = 1500;
  int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (fd >= 0) {
    struct ifreq ifr;
    std::memset(&ifr, 0, sizeof(ifr));
    std::strncpy(ifr.ifr_name, name.c_str(), IFNAMSIZ - 1);
    if (::ioctl(fd, SIOCGIFMTU, &ifr) == 0)
      mtu = ifr.ifr_mtu;
    ::close(fd);
  }
  Value r{};
  r.i = mtu;
  *ok = true;
  return r;
}

Value NetIfGetMacAddr(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)self;
  *ok = true;
  if (n >= 2 && args[1].ref != nullptr) {
    std::string name = Mutf8Arg(args[1]);
    if (name == "lo") return Value{};  // 回环接口无硬件地址
  }
  std::string mac;
  nestvm::hostbridge::GetHostValue("network.mac", &mac);
  if (mac.empty()) mac = "02:00:00:00:00:00";
  unsigned int bytes[6] = {};
  if (std::sscanf(mac.c_str(), "%x:%x:%x:%x:%x:%x",
                  &bytes[0], &bytes[1], &bytes[2], &bytes[3],
                  &bytes[4], &bytes[5]) != 6) {
    std::sscanf("02:00:00:00:00:00", "%x:%x:%x:%x:%x:%x",
                &bytes[0], &bytes[1], &bytes[2], &bytes[3],
                &bytes[4], &bytes[5]);
  }
  VClass *arr_cls = state.linker != nullptr ? state.linker->FindClass("[B") : nullptr;
  VArray *arr = arr_cls != nullptr ? state.linker->AllocArray(arr_cls, 6) : nullptr;
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "getHardwareAddress");
    *ok = false;
    return Value{};
  }
  for (int i = 0; i < 6; i++) {
    arr->data()[i] = static_cast<char>(bytes[i] & 0xFFu);
  }
  Value r{};
  r.ref = arr;
  return r;
}

// =====================================================================

} // namespace nestvm::runtime
