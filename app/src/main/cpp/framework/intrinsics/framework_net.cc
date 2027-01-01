// android.net.* 连接性 framework 内建面（桥接优先口径）。
//
// VM 的 socket 栈直接跑在宿主进程系统调用上：宿主在线 = guest 网络可用。
// 本面把该事实投影为 Android ConnectivityManager/NetworkInfo/WifiManager 语义
// （getActiveNetworkInfo/isConnected/getNetworkCapabilities 等）；
// NetworkCallback 注册即回调 onAvailable（宿主网络已就绪）。真实连通性判定
// （DNS/证书/TCP）仍由宿主内核与 TLS 栈完成。
//
// 例外：启动窗口期（BootNetworkOffline，见 core/boot_network.h）投影为断网态。
// 这不是伪造宿主事实，而是 AOSP starting window 口径下“网络尚未就绪”的
// 启动语义——app 的配置/埋点请求直接走本地默认值，避免首帧被网络等待拖住；
// 首帧出现后立即恢复在线投影。
#include "core/builtins_api/common.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/classloader.h"
#include "core/boot_network.h"
#include "core/class_linker.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/net.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/lib_object_factory.h"
#include "core/vm_types.h"
#include "core/object_access.h"
#include "hostbridge/host_values.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace nestvm::runtime {
using namespace object_access;

namespace {
std::atomic<bool> g_boot_network_offline{false};
}  // namespace

void SetBootNetworkOffline(bool offline) {
  g_boot_network_offline.store(offline, std::memory_order_relaxed);
}

bool BootNetworkOffline() {
  return g_boot_network_offline.load(std::memory_order_relaxed);
}

namespace {

constexpr uint32_t kPub = 0x1;
constexpr uint32_t kPriv = 0x2;
constexpr uint32_t kStatic = 0x8;
constexpr uint32_t kCtor = 0x10000;

Value NetNoOp(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  return Value{};
}

Value NetZeroInt(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  return r;
}

VClass* AllocClass(ClassLinker* linker) {
  void* mem = linker->heap()->Alloc(sizeof(VClass), true);
  if (mem == nullptr) return nullptr;
  VClass* k = new (mem) VClass();
  k->status = ClassStatus::kInitialized;
  return k;
}

VClass* MakeClass(ClassLinker* linker, std::vector<VClass*>* all, const char* descriptor,
                  VClass* super, uint32_t instance_bytes, uint32_t access) {
  VClass* k = AllocClass(linker);
  if (k == nullptr) return nullptr;
  k->descriptor = descriptor;
  k->super_class = super;
  k->access_flags = access;
  uint32_t size = static_cast<uint32_t>(sizeof(ObjHeader)) + instance_bytes;
  // 与 builtins.cc MakeClass 同口径：子类实例区不得小于超类，否则继承字段
  // （如 Throwable.stackTrace/suppressed）会写到对象分配边界之外损坏相邻对象。
  if (super != nullptr && super->object_size > size) size = super->object_size;
  k->object_size = size;
  all->push_back(k);
  return k;
}

void AddMethodSkeleton(VClass* klass, const char* name, std::vector<std::string> param_types,
                       const char* return_type, uint32_t access) {
  VMethod m;
  m.declaring = klass;
  m.name = name;
  m.param_types = std::move(param_types);
  m.return_type = return_type;
  std::string shorty;
  shorty.push_back(return_type[0] == 'L' || return_type[0] == '[' ? 'L' : return_type[0]);
  for (const auto& p : m.param_types) {
    shorty.push_back(p[0] == 'L' || p[0] == '[' ? 'L' : p[0]);
  }
  m.access_flags = access;
  m.code = nullptr;
  klass->direct_methods.push_back(std::move(m));
}

void AddIntrinsicMethod(VClass* klass, const char* name, std::vector<std::string> param_types,
                        const char* return_type, uint32_t access, IntrinsicFn fn) {
  AddMethodSkeleton(klass, name, std::move(param_types), return_type, access);
  klass->direct_methods.back().SetNativeFn(ToIntrinsicSlot(fn));
}

void AddStaticField(VClass* klass, const char* name, const char* type) {
  VField f;
  f.declaring = klass;
  f.name = name;
  f.type_descriptor = type;
  // 网络类内建常量在 AOSP 中为 public static，支持反射读取。
  f.access_flags = 0x1 | kStatic;
  f.offset = static_cast<uint32_t>(klass->static_fields.size());
  f.is_static = true;
  klass->static_fields.push_back(std::move(f));
  Value zero;
  std::memset(&zero, 0, sizeof(zero));
  klass->static_storage.resize(klass->static_fields.size(), zero);
}

void SetStaticInt(VClass* klass, const char* name, int32_t value) {
  for (size_t i = 0; i < klass->static_fields.size(); i++) {
    if (klass->static_fields[i].name == name) {
      klass->static_storage[i].i = value;
      return;
    }
  }
}

void SetStaticRef(VClass* klass, const char* name, ObjHeader* value) {
  for (size_t i = 0; i < klass->static_fields.size(); i++) {
    if (klass->static_fields[i].name == name) {
      klass->static_storage[i].ref = value;
      return;
    }
  }
}

ObjHeader* GetStaticRef(VClass* klass, const char* name) {
  if (klass == nullptr) return nullptr;
  VField* field = object_access::FindStaticField(klass, name);
  if (field == nullptr || field->offset >= klass->static_storage.size()) return nullptr;
  return klass->static_storage[field->offset].ref;
}

VField* FindField(VObject* obj, const char* name) {
  if (obj == nullptr || obj->klass == nullptr) return nullptr;
  return object_access::FindInstanceField(obj->klass, name);
}

int32_t GetIntField(VObject* obj, const char* name) {
  VField* field = FindField(obj, name);
  return field != nullptr ? object_access::GetIField(obj, field->offset) : 0;
}

void SetIntField(VObject* obj, const char* name, int32_t value) {
  VField* field = FindField(obj, name);
  if (field != nullptr) object_access::SetIField(obj, field->offset, value);
}

ObjHeader* GetRefField(VObject* obj, const char* name) {
  VField* field = FindField(obj, name);
  return field != nullptr ? object_access::GetRefField(obj, field->offset) : nullptr;
}

void SetRefField(VObject* obj, const char* name, ObjHeader* value) {
  VField* field = FindField(obj, name);
  if (field != nullptr) object_access::SetRefField(obj, field->offset, value);
}

ObjHeader* NewString(ClassLinker* linker, const std::string& text) {
  std::u16string utf16(text.begin(), text.end());
  return reinterpret_cast<ObjHeader*>(linker->AllocString(utf16));
}

VObject* Alloc(VMState& state, const char* descriptor) {
  VClass* k = state.linker->FindClass(descriptor);
  if (k == nullptr) return nullptr;
  return state.linker->AllocObject(k);
}

VObject* NewNetworkInfo(VMState& state, int32_t type);
VObject* NewNetwork(VMState& state, int32_t net_id);
VObject* NewNetworkCapabilities(VMState& state);
VObject* NewLinkProperties(VMState& state);
VObject* NewWifiInfo(VMState& state);
VObject* NewNetworkRequest(VMState& state);
VObject* NewConnectivityManager(VMState& state);

// ---------------------------------------------------------------------------
// NetworkInfo host snapshot
// ---------------------------------------------------------------------------

int HostNetworkInt(const char* key, int fallback) {
  std::string raw;
  if (!nestvm::hostbridge::GetHostValue(key, &raw) || raw.empty()) return fallback;
  return static_cast<int>(std::strtol(raw.c_str(), nullptr, 10));
}

std::string HostNetworkString(const char* key, const char* fallback) {
  std::string raw;
  if (!nestvm::hostbridge::GetHostValue(key, &raw)) return fallback;
  return raw;
}

// 宿主当前默认网络的 AOSP ConnectivityManager.TYPE_*；缺省保持旧 WIFI 投影。
int HostActiveTransportType() {
  int type = HostNetworkInt("network.transportType", 1);
  if (type != 0 && type != 1 && type != 9 && type != 17) type = 1;
  return type;
}

VObject* NewNetworkInfo(VMState& state, int32_t type) {
  bool ok = true;
  Value arg{};
  arg.i = type;
  VObject* info = NewLibObject(state, "Landroid/net/NetworkInfo;", {"I"}, &arg, 1, &ok);
  if (info == nullptr) return nullptr;
  // 蜂窝网络子类型/漫游取宿主真实 Telephony（Emulator/真机的 LTE/NR 等），
  // 让 ConnectivityManager.getNetworkInfo(TYPE_MOBILE).getSubtype() 与直装同口径。
  if (type == 0) {
    int subtype = HostNetworkInt("network.subtype", 0);
    std::string subtypeName = HostNetworkString("network.subtypeName", "");
    if (subtype > 0 || !subtypeName.empty()) {
      Value a[2] = {};
      a[0].i = subtype;
      a[1].ref = subtypeName.empty()
                     ? nullptr
                     : reinterpret_cast<ObjHeader*>(
                           state.linker->AllocString(std::u16string(
                               subtypeName.begin(), subtypeName.end())));
      Value out{};
      if (InvokeVirtualNamed(state, info, "setSubtype",
                             {"I", "Ljava/lang/String;"}, "V", a, 2, &out)) {
        state.ClearException();
      }
    }
    int roaming = HostNetworkInt("network.roaming", 0) != 0 ? 1 : 0;
    Value rarg{};
    rarg.i = roaming;
    Value rout{};
    if (InvokeVirtualNamed(state, info, "setRoaming", {"Z"}, "V", &rarg, 1, &rout)) {
      state.ClearException();
    }
  }
  return info;
}

// ---------------------------------------------------------------------------
// Network / NetworkCapabilities / LinkProperties / LinkAddress / RouteInfo
// ---------------------------------------------------------------------------

VObject* NewNetwork(VMState& state, int32_t net_id) {
  bool ok = true;
  Value arg{};
  arg.i = net_id;
  return NewLibObject(state, "Landroid/net/Network;", {"I"}, &arg, 1, &ok);
}

VObject* NewNetworkCapabilities(VMState& state) {
  bool ok = true;
  VObject* caps = NewLibObject(state, "Landroid/net/NetworkCapabilities;", {}, nullptr, 0, &ok);
  if (caps != nullptr) {
    // 宿主真实默认网络传输类型映射为 NetworkCapabilities.TRANSPORT_*：
    // TYPE_MOBILE(0)->CELLULAR(0)、TYPE_WIFI(1)->WIFI(1)、TYPE_ETHERNET(9)->ETHERNET(3)、
    // TYPE_VPN(17)->VPN(4)。能力位按宿主事实给出：蜂窝为计费网络（不含 NOT_METERED），
    // 漫游时不含 NOT_ROAMING。
    int hostType = HostActiveTransportType();
    int transport = 1;
    if (hostType == 0) transport = 0;
    else if (hostType == 1) transport = 1;
    else if (hostType == 9) transport = 3;
    else if (hostType == 17) transport = 4;
    bool metered = hostType == 0;
    bool roaming = HostNetworkInt("network.roaming", 0) != 0;
    auto call1 = [&](const char* method, int value) {
      Value a{};
      a.i = value;
      Value out{};
      InvokeVirtualNamed(state, caps, method, {"I"}, "V", &a, 1, &out);
      state.ClearException();
    };
    call1("addTransportType", transport);
    static const int kCaps[] = {11, 12, 13, 14, 15, 16, 18, 19, 20, 21};
    for (int c : kCaps) {
      if (c == 11 && metered) continue;       // NOT_METERED
      if (c == 18 && roaming) continue;       // NOT_ROAMING
      call1("addCapability", c);
    }
  }
  return caps;
}

VObject* NewLinkProperties(VMState& state) {
  bool ok = true;
  return NewLibObject(state, "Landroid/net/LinkProperties;", {}, nullptr, 0, &ok);
}

// ---------------------------------------------------------------------------
// ConnectivityManager// ---------------------------------------------------------------------------
// ConnectivityManager / NetworkRequest / NetworkCallback
// ---------------------------------------------------------------------------

Value CallbackNotify(VMState& state, VObject* callback, const char* name,
                     std::vector<std::string> params, const Value* args, size_t n) {
  Value out{};
  if (!InvokeVirtualNamed(state, callback, name, std::move(params), "V", args, n, &out)) {
    state.ClearException();
  }
  return out;
}

void NotifyAvailable(VMState& state, VObject* callback) {
  if (callback == nullptr) return;
  VObject* network = NewNetwork(state, 1);
  VObject* caps = NewNetworkCapabilities(state);
  VObject* link = NewLinkProperties(state);
  Value a1[1] = {};
  a1[0].ref = network;
  CallbackNotify(state, callback, "onAvailable", {"Landroid/net/Network;"}, a1, 1);
  // API 26+ 重载：onAvailable(long networkHandle)
  Value ah[1] = {};
  ah[0].l = 0x100000000LL + 1;
  CallbackNotify(state, callback, "onAvailable", {"J"}, ah, 1);
  Value a2[2] = {};
  a2[0].ref = network;
  a2[1].ref = caps;
  CallbackNotify(state, callback, "onCapabilitiesChanged",
                 {"Landroid/net/Network;", "Landroid/net/NetworkCapabilities;"}, a2, 2);
  Value a3[2] = {};
  a3[0].ref = network;
  a3[1].ref = link;
  CallbackNotify(state, callback, "onLinkPropertiesChanged",
                 {"Landroid/net/Network;", "Landroid/net/LinkProperties;"}, a3, 2);
}

Value CMGetActiveNetworkInfo(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  if (BootNetworkOffline()) return r;  // 启动窗口期：无活动网络（AOSP 断网语义）
  r.ref = NewNetworkInfo(state, HostActiveTransportType());
  return r;
}

Value CMGetNetworkInfo(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (BootNetworkOffline()) return r;
  int32_t type = n > 0 ? args[0].i : 1;
  if (type != 0 && type != 1 && type != 9) return r;  // MOBILE/WIFI/ETHERNET 之外 null
  r.ref = NewNetworkInfo(state, type);
  return r;
}

Value CMGetNetworkInfoForNetwork(VMState& state, VObject*, const Value* args, size_t n,
                                  bool* ok) {
  *ok = true;
  Value r{};
  // API 23+: ConnectivityManager.getNetworkInfo(Network)。TTNet/Cronet 的
  // NetworkChangeNotifierAutoDetect 用该方法把活动 Network 映射为
  // NetworkInfo.getType()/getSubtype()，从而计算 ConnectionType。若缺此实现会
  // 落到 false stub 返回 null，Cronet 会把网络判定为 CONNECTION_NONE，
  // 图片等走 TTNet 的请求永远不会发起。
  if (BootNetworkOffline() || n < 1 || args[0].ref == nullptr) return r;
  r.ref = NewNetworkInfo(state, HostActiveTransportType());
  return r;
}

Value CMGetAllNetworks(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  VClass* network_cls = state.linker->FindClass("Landroid/net/Network;");
  if (network_cls == nullptr) return r;
  VClass* arr_cls = state.linker->FindArrayClass(network_cls);
  if (arr_cls == nullptr) return r;
  if (BootNetworkOffline()) {
    r.ref = state.linker->AllocArray(arr_cls, 0);
    return r;
  }
  VArray* arr = state.linker->AllocArray(arr_cls, 1);
  if (arr == nullptr) return r;
  ObjHeader* network = NewNetwork(state, 1);
  std::memcpy(arr->data(), &network, sizeof(network));
  r.ref = arr;
  return r;
}

Value CMGetActiveNetwork(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  if (BootNetworkOffline()) return r;
  r.ref = NewNetwork(state, 1);
  return r;
}

Value CMGetNetworkCapabilities(VMState& state, VObject*, const Value* args, size_t n,
                               bool* ok) {
  *ok = true;
  Value r{};
  // AOSP：network 为 null 或启动窗口期无网时返回 null。
  if (BootNetworkOffline() || n < 1 || args[0].ref == nullptr) return r;
  r.ref = NewNetworkCapabilities(state);
  return r;
}

Value CMGetLinkProperties(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (BootNetworkOffline() || n < 1 || args[0].ref == nullptr) return r;
  r.ref = NewLinkProperties(state);
  return r;
}

Value CMIsMetered(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  // 无默认网络 / 蜂窝计费网络时 AOSP 返回 true；Wi-Fi/以太网返回 false。
  r.i = (BootNetworkOffline() || HostActiveTransportType() == 0) ? 1 : 0;
  return r;
}

Value CMIsDefaultNetworkActive(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = BootNetworkOffline() ? 0 : 1;
  return r;
}

bool IsNetworkCallbackInstance(VObject* obj) {
  if (obj == nullptr) return false;
  for (VClass* k = obj->klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == "Landroid/net/ConnectivityManager$NetworkCallback;") return true;
  }
  return false;
}

Value CMRegisterCallback(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  // 启动窗口期无网络：只注册不回调（AOSP 无默认网络时不会 onAvailable）。
  if (BootNetworkOffline()) return Value{};
  // (NetworkRequest, NetworkCallback[, Handler]) / (NetworkCallback)
  // 按类继承链识别回调：应用子类名通常被混淆，不能靠自身类名匹配；
  // 3 参重载最后一个参数是 Handler，不能误当回调调用。
  VObject* callback = nullptr;
  for (size_t i = 0; i < n; i++) {
    VObject* candidate = static_cast<VObject*>(args[i].ref);
    if (IsNetworkCallbackInstance(candidate)) {
      callback = candidate;
      break;
    }
  }
  if (callback == nullptr && n >= 2) {
    VObject* candidate = static_cast<VObject*>(args[1].ref);
    if (IsNetworkCallbackInstance(candidate)) callback = candidate;
  }
  if (callback == nullptr && n == 1) {
    VObject* candidate = static_cast<VObject*>(args[0].ref);
    if (IsNetworkCallbackInstance(candidate)) callback = candidate;
  }
  if (callback != nullptr) NotifyAvailable(state, callback);
  return Value{};
}

Value CMUnregisterCallback(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  return Value{};
}

Value CMStartUsingFeature(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = 0;  // PhoneConstants.APN_ALREADY_ACTIVE
  return r;
}

VObject* NewNetworkRequest(VMState& state) {
  bool ok = true;
  return NewLibObject(state, "Landroid/net/NetworkRequest;", {}, nullptr, 0, &ok);
}

// ---------------------------------------------------------------------------
// WifiManager / WifiInfo
// ---------------------------------------------------------------------------

Value WifiCreateLock(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = Alloc(state, "Landroid/net/wifi/WifiManager$WifiLock;");
  return r;
}

Value WifiCreateMulticastLock(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = Alloc(state, "Landroid/net/wifi/WifiManager$MulticastLock;");
  return r;
}

Value WifiGetConnectionInfo(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = NewWifiInfo(state);
  return r;
}

Value WifiIsEnabled(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = BootNetworkOffline() ? 0 : 1;
  return r;
}

Value WifiGetState(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = BootNetworkOffline() ? 1 : 3;  // BOOT: WIFI_STATE_DISABLED；在线: ENABLED
  return r;
}

Value WifiInfoGetSSID(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = NewString(state.linker, "\"NestVmWifi\"");
  return r;
}

Value WifiInfoGetBSSID(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = NewString(state.linker, "02:00:00:00:00:00");
  return r;
}

Value WifiInfoGetMac(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = NewString(state.linker, "02:00:00:00:00:00");
  return r;
}

Value ReturnMinusOne(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = -1;
  return r;
}

Value ReturnNegative55(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = -55;
  return r;
}

Value Return866(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = 866;
  return r;
}

Value Return5180(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = 5180;
  return r;
}

Value WifiInfoToString(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = NewString(state.linker, "WifiInfo{SSID=\"NestVmWifi\", BSSID=02:00:00:00:00:00}");
  return r;
}

VObject* NewWifiInfo(VMState& state) {
  bool ok = true;
  return NewLibObject(state, "Landroid/net/wifi/WifiInfo;", {}, nullptr, 0, &ok);
}

VObject* NewConnectivityManager(VMState& state) {
  return Alloc(state, "Landroid/net/ConnectivityManager;");
}

// ConnectivityManager owns the host snapshot; DTOs are runtime-lib classes.

}  // namespace

VObject* AllocConnectivityManager(VMState& state) { return NewConnectivityManager(state); }

VObject* AllocWifiManager(VMState& state) {
  return Alloc(state, "Landroid/net/wifi/WifiManager;");
}

void RegisterNetworkBuiltins(ClassLinker* linker, std::vector<VClass*>* all) {
  if (linker == nullptr || all == nullptr) return;
  VClass* object = linker->FindClass("Ljava/lang/Object;");
  if (object == nullptr) return;

  // ---- ConnectivityManager + NetworkCallback ----
  VClass* cm =
      MakeClass(linker, all, "Landroid/net/ConnectivityManager;", object, 0, kPub);
  if (cm != nullptr) {
    const char* type_consts[] = {
        "TYPE_MOBILE", "TYPE_WIFI", "TYPE_MOBILE_MMS", "TYPE_MOBILE_SUPL",
        "TYPE_MOBILE_DUN", "TYPE_MOBILE_HIPRI", "TYPE_WIMAX", "TYPE_BLUETOOTH",
        "TYPE_DUMMY", "TYPE_ETHERNET", "TYPE_MOBILE_FOTA", "TYPE_MOBILE_IMS",
        "TYPE_MOBILE_CBS", "TYPE_WIFI_P2P", "TYPE_MOBILE_IA", "TYPE_MOBILE_EMERGENCY",
        "TYPE_PROXY", "TYPE_VPN"};
    for (size_t i = 0; i < 18; i++) AddStaticField(cm, type_consts[i], "I");
    for (size_t i = 0; i < 18; i++) SetStaticInt(cm, type_consts[i], static_cast<int32_t>(i));
    AddIntrinsicMethod(cm, "<init>", {}, "V", kPub | kCtor, NetNoOp);
    AddIntrinsicMethod(cm, "getActiveNetworkInfo", {}, "Landroid/net/NetworkInfo;", kPub,
                       CMGetActiveNetworkInfo);
    AddIntrinsicMethod(cm, "getNetworkInfo", {"I"}, "Landroid/net/NetworkInfo;", kPub,
                       CMGetNetworkInfo);
    AddIntrinsicMethod(cm, "getNetworkInfo", {"Landroid/net/Network;"},
                       "Landroid/net/NetworkInfo;", kPub, CMGetNetworkInfoForNetwork);
    AddIntrinsicMethod(cm, "getAllNetworks", {}, "[Landroid/net/Network;", kPub,
                       CMGetAllNetworks);
    AddIntrinsicMethod(cm, "getActiveNetwork", {}, "Landroid/net/Network;", kPub,
                       CMGetActiveNetwork);
    AddIntrinsicMethod(cm, "getNetworkCapabilities", {"Landroid/net/Network;"},
                       "Landroid/net/NetworkCapabilities;", kPub, CMGetNetworkCapabilities);
    AddIntrinsicMethod(cm, "getLinkProperties", {"Landroid/net/Network;"},
                       "Landroid/net/LinkProperties;", kPub, CMGetLinkProperties);
    AddIntrinsicMethod(cm, "isActiveNetworkMetered", {}, "Z", kPub, CMIsMetered);
    AddIntrinsicMethod(cm, "isDefaultNetworkActive", {}, "Z", kPub, CMIsDefaultNetworkActive);
    AddIntrinsicMethod(cm, "registerNetworkCallback",
                       {"Landroid/net/NetworkRequest;",
                        "Landroid/net/ConnectivityManager$NetworkCallback;"},
                       "V", kPub, CMRegisterCallback);
    AddIntrinsicMethod(cm, "registerNetworkCallback",
                       {"Landroid/net/NetworkRequest;",
                        "Landroid/net/ConnectivityManager$NetworkCallback;",
                        "Landroid/os/Handler;"},
                       "V", kPub, CMRegisterCallback);
    AddIntrinsicMethod(cm, "registerDefaultNetworkCallback",
                       {"Landroid/net/ConnectivityManager$NetworkCallback;"}, "V", kPub,
                       CMRegisterCallback);
    AddIntrinsicMethod(cm, "unregisterNetworkCallback",
                       {"Landroid/net/ConnectivityManager$NetworkCallback;"}, "V", kPub,
                       CMUnregisterCallback);
    AddIntrinsicMethod(cm, "requestNetwork",
                       {"Landroid/net/NetworkRequest;",
                        "Landroid/net/ConnectivityManager$NetworkCallback;"},
                       "V", kPub, CMRegisterCallback);
    AddIntrinsicMethod(cm, "requestNetwork",
                       {"Landroid/net/NetworkRequest;",
                        "Landroid/net/ConnectivityManager$NetworkCallback;", "I"},
                       "V", kPub, CMRegisterCallback);
    AddIntrinsicMethod(cm, "startUsingNetworkFeature", {"I", "Ljava/lang/String;"}, "I", kPub,
                       CMStartUsingFeature);
    AddIntrinsicMethod(cm, "stopUsingNetworkFeature", {"I", "Ljava/lang/String;"}, "I", kPub,
                       CMStartUsingFeature);
  }
  VClass* callback = MakeClass(linker, all,
                               "Landroid/net/ConnectivityManager$NetworkCallback;", object, 0,
                               kPub);
  if (callback != nullptr) {
    AddIntrinsicMethod(callback, "<init>", {}, "V", kPub | kCtor, NetNoOp);
    AddIntrinsicMethod(callback, "onAvailable", {"Landroid/net/Network;"}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(callback, "onAvailable", {"J"}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(callback, "onLost", {"Landroid/net/Network;"}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(callback, "onUnavailable", {}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(callback, "onCapabilitiesChanged",
                       {"Landroid/net/Network;", "Landroid/net/NetworkCapabilities;"}, "V",
                       kPub, NetNoOp);
    AddIntrinsicMethod(callback, "onLinkPropertiesChanged",
                       {"Landroid/net/Network;", "Landroid/net/LinkProperties;"}, "V", kPub,
                       NetNoOp);
    AddIntrinsicMethod(callback, "onLosing", {"Landroid/net/Network;", "I"}, "V", kPub,
                       NetNoOp);
  }

  // ConnectivityManager.OnNetworkActiveListener（API 23 公开接口）：Chromium
  // Cronet 的 NetworkActiveNotifier implements 该接口。android.net.* 不回落
  // 宿主，必须显式供给接口定义，否则实现类链接失败（"interface not found"）。
  VClass* active_listener =
      MakeClass(linker, all, "Landroid/net/ConnectivityManager$OnNetworkActiveListener;",
                object, 0, kPub | 0x200 | 0x400);
  if (active_listener != nullptr) {
    AddMethodSkeleton(active_listener, "onNetworkActive", {}, "V", kPub);
  }
  if (cm != nullptr) {
    AddIntrinsicMethod(cm, "addDefaultNetworkActiveListener",
                       {"Landroid/net/ConnectivityManager$OnNetworkActiveListener;"},
                       "V", kPub, NetNoOp);
    AddIntrinsicMethod(cm, "removeDefaultNetworkActiveListener",
                       {"Landroid/net/ConnectivityManager$OnNetworkActiveListener;"},
                       "V", kPub, NetNoOp);
  }

  // ---- WifiManager / WifiInfo ----
  VClass* wifi =
      MakeClass(linker, all, "Landroid/net/wifi/WifiManager;", object, 0, kPub);
  if (wifi != nullptr) {
    AddStaticField(wifi, "WIFI_STATE_DISABLED", "I");
    AddStaticField(wifi, "WIFI_STATE_DISABLING", "I");
    AddStaticField(wifi, "WIFI_STATE_ENABLED", "I");
    AddStaticField(wifi, "WIFI_STATE_ENABLING", "I");
    AddStaticField(wifi, "WIFI_STATE_UNKNOWN", "I");
    SetStaticInt(wifi, "WIFI_STATE_DISABLED", 1);
    SetStaticInt(wifi, "WIFI_STATE_DISABLING", 0);
    SetStaticInt(wifi, "WIFI_STATE_ENABLED", 3);
    SetStaticInt(wifi, "WIFI_STATE_ENABLING", 2);
    SetStaticInt(wifi, "WIFI_STATE_UNKNOWN", 4);
    AddIntrinsicMethod(wifi, "<init>", {}, "V", kPub | kCtor, NetNoOp);
    AddIntrinsicMethod(wifi, "getConnectionInfo", {}, "Landroid/net/wifi/WifiInfo;", kPub,
                       WifiGetConnectionInfo);
    AddIntrinsicMethod(wifi, "isWifiEnabled", {}, "Z", kPub, WifiIsEnabled);
    AddIntrinsicMethod(wifi, "setWifiEnabled", {"Z"}, "Z", kPub, WifiIsEnabled);
    AddIntrinsicMethod(wifi, "getWifiState", {}, "I", kPub, WifiGetState);
    AddIntrinsicMethod(wifi, "createWifiLock", {"I", "Ljava/lang/String;"},
                       "Landroid/net/wifi/WifiManager$WifiLock;", kPub, WifiCreateLock);
    AddIntrinsicMethod(wifi, "createWifiLock", {"Ljava/lang/String;"},
                       "Landroid/net/wifi/WifiManager$WifiLock;", kPub, WifiCreateLock);
    AddIntrinsicMethod(wifi, "createMulticastLock", {"Ljava/lang/String;"},
                       "Landroid/net/wifi/WifiManager$MulticastLock;", kPub,
                       WifiCreateMulticastLock);
  }
  VClass* wifi_lock = MakeClass(linker, all, "Landroid/net/wifi/WifiManager$WifiLock;",
                                object, 8, kPub);
  if (wifi_lock != nullptr) {
    AddIntrinsicMethod(wifi_lock, "<init>", {"Landroid/net/wifi/WifiManager;"}, "V",
                       kPub | kCtor, NetNoOp);
    AddIntrinsicMethod(wifi_lock, "<init>", {}, "V", kPub | kCtor, NetNoOp);
    AddIntrinsicMethod(wifi_lock, "acquire", {}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(wifi_lock, "release", {}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(wifi_lock, "setReferenceCounted", {"Z"}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(wifi_lock, "isHeld", {}, "Z", kPub, NetZeroInt);
    AddIntrinsicMethod(wifi_lock, "setWorkSource", {"Landroid/os/WorkSource;"}, "V", kPub,
                       NetNoOp);
  }
  VClass* multicast_lock =
      MakeClass(linker, all, "Landroid/net/wifi/WifiManager$MulticastLock;", object, 8, kPub);
  if (multicast_lock != nullptr) {
    AddIntrinsicMethod(multicast_lock, "<init>",
                       {"Landroid/net/wifi/WifiManager;", "Ljava/lang/String;"}, "V",
                       kPub | kCtor, NetNoOp);
    AddIntrinsicMethod(multicast_lock, "<init>", {}, "V", kPub | kCtor, NetNoOp);
    AddIntrinsicMethod(multicast_lock, "acquire", {}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(multicast_lock, "release", {}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(multicast_lock, "setReferenceCounted", {"Z"}, "V", kPub, NetNoOp);
    AddIntrinsicMethod(multicast_lock, "isHeld", {}, "Z", kPub, NetZeroInt);
    AddIntrinsicMethod(multicast_lock, "toString", {}, "Ljava/lang/String;", kPub, NetNoOp);
  }
}

}  // namespace nestvm::runtime
