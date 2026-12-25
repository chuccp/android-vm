// 【GMP 多 Carrier】本文件内的代理分发表（g_proxy_dispatch / g_proxy_defined）
// 已由 thread_local 改为进程级共享：假定同一进程同一时刻只有一个活跃 VM 会话
// （AppProcessManager 只有单个 active_id_），各 Carrier 线程共用同一份合成
// 代理类登记。读写由 g_proxy_mu 保护；锁内不调用会回调 VM 的函数。
#include "core/builtins.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/common.h"
#include "core/builtins_api/io.h"
#include "core/builtins_api/reflect.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/unsafe.h"
#include "core/builtins_reflect_internal.h"
#include "core/interpreter.h"
#include "core/session_data.h"
#include "core/intrinsic.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>
#include <android/log.h>

namespace nestvm::runtime {
using namespace object_access;

// ---- java.lang.reflect.Proxy 分发接缝（§31.7：C 档 lib 本体 + VM 薄缝）----
// Proxy Java 本体在 lib（runtime-libs java/lang/reflect/Proxy.java 补源：API
// 形状/参数校验/实例化全 Java）；VM 缝只做两件事（BindWellKnownNatives 绑到
// lib native 槽）：
//   defineProxyClass0 —— 合成代理类（super=lib Proxy、interfaces=接口族、每
//     方法一条分发 intrinsic）——OpenJDK 生成字节码在 dex VM 的等价物；
//   isProxyClass0 —— 合成登记判定。
// 方法身份 = 分发槽 trampoline（编译期模板函数表；IntrinsicFn 槽位不携带
// VMethod*，身份经【槽号 + 接收者类】在分发表定位）。容量 = 每代理类每方法
// 一槽（kProxyDispatchSlots；超限 UnsupportedOperationException 如实报）。
// 分发语义（OpenJDK 生成体的等价物）：接口闭包全部实例方法（含 default/超
// 接口）+ Object 公共面（equals/hashCode/toString）路由
// InvocationHandler.invoke(this, Method, Object[]）；参数装箱、返回值按声明
// 返回型拆箱（handler 返回 null 拆箱 = NPE）；handler 抛出按原异常穿出
// （UndeclaredThrowableException 包装后置）。非移动 GC 下裸指针安全。
namespace {
constexpr size_t kProxyDispatchSlots = 96;

} // namespace
struct ProxyDispatchTarget {
  VClass *proxy_klass = nullptr;
  VMethod *iface_method = nullptr;
};
namespace {
// 每 VMState 独立代理分发表（合成 VClass/VMethod* 属于本会话 ClassLinker）。
struct ProxySessionState {
  std::mutex mu;
  std::vector<ProxyDispatchTarget> dispatch[kProxyDispatchSlots];
  std::vector<std::pair<std::string, VClass *>> defined;
};
inline ProxySessionState &ProxyState() {
  return SessionData<ProxySessionState>();
}
#define g_proxy_mu (ProxyState().mu)
#define g_proxy_dispatch (ProxyState().dispatch)
#define g_proxy_defined (ProxyState().defined)

VMethod *ProxyTargetFor(VClass *klass, size_t slot) {
  if (klass == nullptr || slot >= kProxyDispatchSlots)
    return nullptr;
  std::lock_guard<std::mutex> lk(g_proxy_mu);
  for (const auto &t : g_proxy_dispatch[slot]) {
    if (t.proxy_klass == klass)
      return t.iface_method;
  }
  return nullptr;
}

// lib Proxy 布局契约：protected InvocationHandler h（沿继承链找）
VField *ProxyHandlerField(VClass *klass) {
  for (VClass *k = klass; k != nullptr; k = k->super_class) {
    for (auto &f : k->instance_fields) {
      if (f.name == "h")
        return &f;
    }
  }
  return nullptr;
}

Value ProxyDispatchImpl(size_t slot, VMState &state, VObject *self,
                        const Value *args, size_t n, bool *ok) {
  VMethod *target = self != nullptr && self->klass != nullptr
                        ? ProxyTargetFor(self->klass, slot)
                        : nullptr;
  if (target == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "proxy dispatch target lost");
    *ok = false;
    return Value{};
  }
  if (target->declaring != nullptr &&
      target->declaring->descriptor.find("RCTDeviceEventEmitter") !=
          std::string::npos) {
    std::string ev;
    if (n > 0 && args[0].ref != nullptr && args[0].ref->klass != nullptr &&
        args[0].ref->klass->descriptor == "Ljava/lang/String;") {
      ev = reinterpret_cast<const VString*>(args[0].ref)->ToModifiedUtf8();
      if (ev.size() > 80) ev.resize(80);
    }
    std::string a1 = "null";
    if (n > 1 && args[1].ref != nullptr && args[1].ref->klass != nullptr) {
      a1 = args[1].ref->klass->descriptor;
      if (a1 == "[B") {
        const VArray* ba = reinterpret_cast<const VArray*>(args[1].ref);
        int32_t len = ba->length;
        a1 += " len=" + std::to_string(len) + " runs=";
        std::string cur;
        for (int32_t i = 0; i < len && i < 500; ++i) {
          uint8_t ch = ba->element(i)[0];
          if (ch >= 0x20 && ch < 0x7f) {
            cur.push_back(static_cast<char>(ch));
          } else {
            if (cur.size() >= 4) { a1 += cur; a1 += "|"; }
            cur.clear();
          }
        }
        if (cur.size() >= 4) { a1 += cur; a1 += "|"; }
        if (a1.size() > 320) a1.resize(320);
        if (len <= 400) {
          static const char* kHex = "0123456789abcdef";
          std::string hx = " hex=";
          for (int32_t i = 0; i < len; ++i) {
            uint8_t b = ba->element(i)[0];
            hx.push_back(kHex[b >> 4]);
            hx.push_back(kHex[b & 15]);
          }
          a1 += hx;
        }
      }
    }
    __android_log_print(ANDROID_LOG_INFO, "NestProxy",
                        "RCTDeviceEventEmitter.%s n=%zu ev=%s a1=%s",
                        target->name.c_str(), n, ev.c_str(), a1.c_str());
  }
  if (target->name == "receiveTouches") {
    __android_log_print(ANDROID_LOG_INFO, "NestProxy",
                        "TOUCH %s.%s n=%zu", target->declaring ? target->declaring->descriptor.c_str() : "?",
                        target->name.c_str(), n);
  }
  if (target->declaring != nullptr &&
      target->declaring->descriptor ==
          "Lcom/facebook/react/modules/core/JSTimers;") {
    int32_t alen = -1;
    if (n > 0 && args[0].ref != nullptr)
      alen = reinterpret_cast<VArray *>(args[0].ref)->length;
    __android_log_print(ANDROID_LOG_INFO, "NestProxy",
                        "JSTimers.%s n=%zu arr=%d", target->name.c_str(), n,
                        alen);
  }
  VField *h_f = ProxyHandlerField(self->klass);
  ObjHeader *handler = nullptr;
  if (h_f != nullptr) {
    std::memcpy(&handler, self->field_data() + h_f->offset, sizeof(handler));
  }
  if (handler == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "proxy handler == null");
    *ok = false;
    return Value{};
  }
  // Method 镜像（接口方法声明；Object 方法同口径）
  VObject *mirror = MakeMethodMirror(state, target);
  // 参数装箱 -> Object[]
  VClass *obj_cls = state.linker->FindClass("Ljava/lang/Object;");
  VClass *oarr_cls =
      obj_cls != nullptr ? state.linker->FindArrayClass(obj_cls) : nullptr;
  VArray *argv =
      oarr_cls != nullptr
          ? state.linker->AllocArray(oarr_cls, static_cast<int32_t>(n))
          : nullptr;
  if (mirror == nullptr || argv == nullptr) {
    ThrowOOM(state, "proxy dispatch");
    *ok = false;
    return Value{};
  }
  for (size_t i = 0; i < n; i++) {
    char tc = i < target->param_types.size() && !target->param_types[i].empty()
                  ? target->param_types[i][0]
                  : 'L';
    if (tc == 'L' || tc == '[') {
      ArrSetRef(argv, static_cast<int32_t>(i), args[i].ref);
    } else {
      ObjHeader *boxed = nullptr;
      if (!BoxValue(state, tc, args[i], &boxed)) {
        *ok = false;
        return Value{};
      }
      ArrSetRef(argv, static_cast<int32_t>(i), boxed);
    }
  }
  // h.invoke(this, method, args)
  VMethod probe;
  probe.name = "invoke";
  probe.param_types = {"Ljava/lang/Object;", "Ljava/lang/reflect/Method;",
                       "[Ljava/lang/Object;"};
  probe.return_type = "Ljava/lang/Object;";
  VMethod *invoke_m = handler->klass != nullptr
                          ? handler->klass->FindInterfaceImpl(&probe)
                          : nullptr;
  if (invoke_m == nullptr) {
    state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                   "InvocationHandler.invoke(Object,Method,Object[])");
    *ok = false;
    return Value{};
  }
  Value call[4] = {};
  call[0].ref = handler;
  call[1].ref = self;
  call[2].ref = mirror;
  call[3].ref = argv;
  Value r{};
  if (!InvokeMethod(state, invoke_m, call, 4, &r)) {
    *ok = false;
    return Value{};
  }
  const std::string &rt = target->return_type;
  if (rt == "V")
    return Value{};
  if (!rt.empty() && (rt[0] == 'L' || rt[0] == '['))
    return r;
  if (r.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;",
                   "proxy handler returned null for " + MethodSigStr(target));
    *ok = false;
    return Value{};
  }
  Value out{};
  if (!UnboxValue(state, r.ref, rt[0], &out)) {
    *ok = false;
    return Value{};
  }
  return out;
}

// 分发槽 trampoline（编译期展开；槽号经模板参数固化）
template <size_t N>
Value ProxyDispatchSlot(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  return ProxyDispatchImpl(N, state, self, args, n, ok);
}

template <size_t... I>
constexpr std::array<IntrinsicFn, sizeof...(I)>
ProxyTrampolineTable(std::index_sequence<I...>) {
  return {&ProxyDispatchSlot<I>...};
}
constexpr auto kProxyTrampolines =
    ProxyTrampolineTable(std::make_index_sequence<kProxyDispatchSlots>{});

// 合成类 <init>(InvocationHandler)：h 落字段（super ctor 语义的字段面）
Value ProxyInitHandler(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  if (self == nullptr || n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "proxy handler == null");
    *ok = false;
    return Value{};
  }
  VField *h_f = ProxyHandlerField(self->klass);
  if (h_f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "proxy h field missing");
    *ok = false;
    return Value{};
  }
  std::memcpy(self->field_data() + h_f->offset, &args[0].ref,
              sizeof(args[0].ref));
  *ok = true;
  return Value{};
}

} // namespace
// 会话收尾清空进程级代理登记：key 含会话内 loader/VClass 指针，下一会话
// 堆/类元数据地址会复用，残留项会让 defineProxyClass0 返回上一会话已失效
// 的 VClass*（表现为 Proxy.newProxyInstance 的 receiver 变成其他对象）。
void ResetProxySessionCaches() {
  std::lock_guard<std::mutex> lk(g_proxy_mu);
  for (auto &slot : g_proxy_dispatch) slot.clear();
  g_proxy_defined.clear();
}

Value ProxyDefine0(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)self;
  Value r{};
  VObject *loader = (n > 0 && args[0].ref != nullptr)
                        ? reinterpret_cast<VObject *>(args[0].ref)
                        : nullptr;
  VArray *ifaces = (n > 1 && args[1].ref != nullptr)
                       ? reinterpret_cast<VArray *>(args[1].ref)
                       : nullptr;
  if (ifaces == nullptr || ifaces->length == 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "no interfaces");
    *ok = false;
    return r;
  }
  std::vector<VClass *> direct;
  std::string key = std::to_string(reinterpret_cast<uintptr_t>(loader)) + "|";
  for (int32_t i = 0; i < ifaces->length; i++) {
    VClass *ic = reinterpret_cast<VClass *>(ArrRef(ifaces, i));
    if (ic == nullptr) {
      state.ThrowNew("Ljava/lang/NullPointerException;", "interface == null");
      *ok = false;
      return r;
    }
    if (!ic->IsInterface()) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;",
                     "not an interface: " + ic->descriptor);
      *ok = false;
      return r;
    }
    for (VClass *seen : direct) {
      if (seen == ic) {
        state.ThrowNew("Ljava/lang/IllegalArgumentException;",
                       "repeated interface: " + ic->descriptor);
        *ok = false;
        return r;
      }
    }
    direct.push_back(ic);
    key += ic->descriptor + ";";
  }
  std::vector<std::pair<std::string, VClass *>> defined_snapshot;
  {
    std::lock_guard<std::mutex> lk(g_proxy_mu);
    defined_snapshot = g_proxy_defined;
  }
  for (const auto &e : defined_snapshot) {
    if (e.first == key) {
      r.ref = e.second;
      *ok = true;
      return r;
    }
  }

  // 方法集：接口闭包全部实例方法（含 default/超接口）按签名去重；
  // Object 公共面（equals/hashCode/toString）并入（OpenJDK 路由 handler
  // 口径）。
  std::vector<VMethod *> methods;
  auto add_method = [&methods](VMethod *m) {
    for (VMethod *seen : methods) {
      if (seen->name == m->name && seen->return_type == m->return_type &&
          seen->param_types == m->param_types) {
        return;
      }
    }
    methods.push_back(m);
  };
  std::vector<VClass *> stack = direct;
  std::vector<VClass *> seen_ifaces;
  while (!stack.empty()) {
    VClass *cur = stack.back();
    stack.pop_back();
    if (cur == nullptr)
      continue;
    bool dup = false;
    for (VClass *s : seen_ifaces)
      dup = dup || s == cur;
    if (dup)
      continue;
    seen_ifaces.push_back(cur);
    for (VClass *pi : cur->interfaces)
      stack.push_back(pi);
    for (auto &m : cur->virtual_methods) {
      if (!m.IsStatic() && m.name != "<init>" && m.name != "<clinit>")
        add_method(&m);
    }
    for (auto &m : cur->direct_methods) {
      if (!m.IsStatic() && m.name != "<init>" && m.name != "<clinit>")
        add_method(&m);
    }
  }
  {
    VClass *obj = state.linker->FindClass("Ljava/lang/Object;");
    const char *kObjectTrio[] = {"equals", "hashCode", "toString"};
    for (const char *nm : kObjectTrio) {
      if (obj == nullptr)
        break;
      VMethod *found = nullptr;
      for (auto &m : obj->virtual_methods) {
        if (m.name == nm) {
          found = &m;
          break;
        }
      }
      if (found == nullptr) {
        for (auto &m : obj->direct_methods) {
          if (m.name == nm) {
            found = &m;
            break;
          }
        }
      }
      if (found != nullptr)
        add_method(found);
    }
  }
  if (methods.size() > kProxyDispatchSlots) {
    state.ThrowNew("Ljava/lang/UnsupportedOperationException;",
                   "proxy method count " + std::to_string(methods.size()) +
                       " exceeds " + std::to_string(kProxyDispatchSlots));
    *ok = false;
    return r;
  }

  VClass *proxy_super = state.linker->FindClass("Ljava/lang/reflect/Proxy;");
  if (proxy_super == nullptr) {
    state.ThrowNew("Ljava/lang/NoClassDefFoundError;",
                   "Ljava/lang/reflect/Proxy;");
    *ok = false;
    return r;
  }
  void *mem = state.linker->heap()->Alloc(sizeof(VClass), true);
  if (mem == nullptr) {
    ThrowOOM(state, "proxy class");
    *ok = false;
    return r;
  }
  VClass *k = new (mem) VClass();
  static int32_t s_proxy_seq = 0;
  k->descriptor =
      "Ljava/lang/reflect/Proxy$Proxy" + std::to_string(s_proxy_seq++) + ";";
  k->super_class = proxy_super;
  k->interfaces = direct;
  k->access_flags = 0x1 | 0x10; // public final
  k->object_size = proxy_super->object_size;
  k->status = ClassStatus::kInitialized;
  k->class_loader = loader;
  k->klass = state.linker->FindClass("Ljava/lang/Class;");
  for (size_t i = 0; i < methods.size(); i++) {
    VMethod m = *methods[i];
    m.declaring = k;
    m.access_flags = (m.access_flags & ~(0x400u | 0x100u)) |
                     0x1u; // 去 abstract/native，public
    m.code = nullptr;
    m.dex_file = nullptr;
    m.method_idx = 0;
    m.jni_native_fn = nullptr;
    m.native_fn = ToIntrinsicSlot(kProxyTrampolines[i]);
    k->virtual_methods.push_back(m);
    {
      std::lock_guard<std::mutex> lk(g_proxy_mu);
      g_proxy_dispatch[i].push_back({k, methods[i]});
    }
  }
  {
    VMethod init;
    init.declaring = k;
    init.name = "<init>";
    init.shorty = "VL";
    init.param_types = {"Ljava/lang/reflect/InvocationHandler;"};
    init.return_type = "V";
    init.access_flags = 0x1u | 0x10000u; // public <init>
    init.native_fn = ToIntrinsicSlot(ProxyInitHandler);
    k->direct_methods.push_back(init);
  }
  state.linker->RegisterBuiltinClass(k);
  {
    std::lock_guard<std::mutex> lk(g_proxy_mu);
    g_proxy_defined.push_back({key, k});
  }
  r.ref = k;
  *ok = true;
  return r;
}

Value ProxyIsProxy0(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  VClass *k = (n > 0 && args[0].ref != nullptr)
                  ? reinterpret_cast<VClass *>(args[0].ref)
                  : nullptr;
  Value r{};
  std::vector<std::pair<std::string, VClass *>> defined_snapshot;
  {
    std::lock_guard<std::mutex> lk(g_proxy_mu);
    defined_snapshot = g_proxy_defined;
  }
  for (const auto &e : defined_snapshot) {
    if (e.second == k) {
      r.i = 1;
      *ok = true;
      return r;
    }
  }
  r.i = 0;
  *ok = true;
  return r;
}

} // namespace nestvm::runtime
