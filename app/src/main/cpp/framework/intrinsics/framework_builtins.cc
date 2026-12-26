// Guest framework 内建类 registrar（瘦身后）：共享助手 + RegisterFrameworkBuiltins
// 注册聚合 + Context/Resources seam 公开面 + 消息泵入口。各语义面实现按 A 档分组
// 拆分到 framework_os/view/activity/content/resources 等职责编译单元（纯移动重构，
// 行为不变）。跨 TU 共享面声明见 core/framework_api/common.h。
//
// 【GMP 多 Carrier】本文件内的会话/应用上下文全局量（权限集合、包名/签名、
// PMS/ApplicationInfo/Resources 单例、PMS 注册表、uptime 基准）已由 thread_local
// 改为进程级共享：假定同一进程同一时刻只有一个活跃 VM 会话（AppProcessManager
// 只有单个 active_id_），各 Carrier 线程读到的是同一份会话态。运行期会被并发
// 读写的容器由 g_ctx_state_mutex 保护（定义在本 TU，声明见 core/framework_api/
// misc.h）；锁内不调用会回调 VM/调度器的函数，需要时先取快照再解锁。

#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/sqlite.h"
#include "framework/intrinsics/framework_service_resolver.h"
#include "model/view_diag.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include <unistd.h>

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <new>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "hostbridge/host_values.h"
#include "framework/input/ui_bridge_input.h"
#include "core/builtins.h"
#include "core/exception.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/lib_object_factory.h"
#include "core/skia_path_worker.h"
#include "nativevm/a64_cpu.h"
#include "framework/intrinsics/framework_api/app.h"
#include "framework/intrinsics/framework_api/view.h"
#include "framework/intrinsics/framework_api/os.h"
#include "framework/intrinsics/framework_api/resources.h"
#include "framework/intrinsics/framework_api/net.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_dialog.h"
#include "framework/intrinsics/framework_gles.h"
#include "hostbridge/toast_bridge.h"
#include "core/virtual_invoke.h"

#ifndef NESTVM_ALLOW_HOST_ABI_GUEST
#define NESTVM_ALLOW_HOST_ABI_GUEST 0
#endif

namespace nestvm::runtime {
using namespace object_access;
void BindFrameworkNativeIntrinsics(VClass* klass);
namespace {
Value CtxGetClassLoaderIntrinsic(VMState& state, VObject*, const Value*,
                                 size_t, bool* ok);
}

// 会话/应用上下文状态已迁入 core/framework_session.h（按 VMState 隔离）。

namespace {


}  // namespace

namespace {
constexpr const char* kEglNativeField = "mNativeObject";
bool CallVirtual(VMState& state, VObject* obj, const char* name,
                 std::vector<std::string> params, const char* ret,
                 const Value* args, size_t n, Value* out);




Value ViewDispatchTouchEvent(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  auto delegate = state.guest.input.touch_delegates.find(self);
  if (delegate != state.guest.input.touch_delegates.end() &&
      delegate->second != nullptr) {
    Value handled{};
    if (CallVirtual(state, reinterpret_cast<VObject*>(delegate->second), "onTouchEvent",
                    {"Landroid/view/MotionEvent;"}, "Z", args, 1, &handled) &&
        handled.i != 0) {
      return handled;
    }
    if (state.HasPendingException()) state.ClearException();
  }
  auto listener = state.guest.input.touch_listeners.find(self);
  if (listener != state.guest.input.touch_listeners.end() &&
      listener->second != nullptr) {
    Value listener_args[2] = {};
    listener_args[0].ref = reinterpret_cast<ObjHeader*>(self);
    listener_args[1] = args[0];
    Value handled{};
    if (CallVirtual(state, reinterpret_cast<VObject*>(listener->second), "onTouch",
                    {"Landroid/view/View;", "Landroid/view/MotionEvent;"}, "Z",
                    listener_args, 2, &handled) &&
        handled.i != 0) {
      return handled;
    }
    if (state.HasPendingException()) state.ClearException();
  }
  Value handled{};
  if (!CallVirtual(state, self, "onTouchEvent", {"Landroid/view/MotionEvent;"}, "Z",
                   args, 1, &handled)) {
    state.ClearException();
    handled.i = 0;
  }

  Value action_value{};
  if (!CallVirtual(state, args[0].ref ? reinterpret_cast<VObject*>(args[0].ref) : nullptr,
                   "getActionMasked", {}, "I", nullptr, 0, &action_value)) {
    state.ClearException();
    return handled;
  }
  const int32_t action = action_value.i;
  const bool clickable = nestvm::bridge::HasGuestClickListener(state, self);
  const bool long_clickable = nestvm::bridge::HasGuestLongClickListener(state, self);
  bool editable = false;
  for (VClass* klass = self->klass; klass != nullptr; klass = klass->super_class) {
    if (klass->descriptor == "Landroid/widget/EditText;" ||
        klass->descriptor == "Landroid/widget/AutoCompleteTextView;") {
      editable = true;
      break;
    }
  }
  if (action == 0) {
    if (editable || IsViewFocusable(state, self)) {
      Value focused{};
      if (!CallVirtual(state, self, "requestFocus", {}, "Z", nullptr, 0, &focused)) {
        state.ClearException();
      }
    }
    state.guest.input.touch_pressed[self] = clickable || long_clickable;
    RefreshViewDrawableState(state, self);
    state.guest.view.layout_requested = true;
    state.guest.input.touch_long_dispatched[self] = false;
    Value time{};
    if (clickable || long_clickable) {
      if (CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getEventTime",
                      {}, "J", nullptr, 0, &time)) {
        state.guest.input.touch_down_time[self] = time.l;
      } else {
        state.ClearException();
      }
      Value x{};
      Value y{};
      if (CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getX",
                      {}, "F", nullptr, 0, &x) &&
          CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getY",
                      {}, "F", nullptr, 0, &y)) {
        state.guest.input.touch_down_x[self] = x.f;
        state.guest.input.touch_down_y[self] = y.f;
      } else {
        state.ClearException();
      }
    }
    handled.i = (clickable || long_clickable || editable) ? 1 : 0;
    return handled;
  }
  auto pressed = state.guest.input.touch_pressed.find(self);
  const bool is_pressed =
      pressed != state.guest.input.touch_pressed.end() && pressed->second;
  if (!is_pressed) return handled;
  if (action == 2) {
    Value x{};
    Value y{};
    if (CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getX",
                    {}, "F", nullptr, 0, &x) &&
        CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getY",
                    {}, "F", nullptr, 0, &y)) {
      float dx = x.f - state.guest.input.touch_down_x[self];
      float dy = y.f - state.guest.input.touch_down_y[self];
      if (dx * dx + dy * dy > 16.0f * 16.0f) {
        state.guest.input.touch_pressed[self] = false;
        RefreshViewDrawableState(state, self);
        state.guest.view.layout_requested = true;
        return handled;
      }
    } else if (state.HasPendingException()) {
      state.ClearException();
    }
    if (long_clickable && !state.guest.input.touch_long_dispatched[self]) {
      Value time{};
      if (CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getEventTime",
                      {}, "J", nullptr, 0, &time) &&
          time.l - state.guest.input.touch_down_time[self] >= 500) {
        Value long_result{};
        if (CallVirtual(state, self, "performLongClick", {}, "Z", nullptr, 0,
                        &long_result)) {
          state.guest.input.touch_long_dispatched[self] = long_result.i != 0;
        } else {
          state.ClearException();
        }
      } else if (state.HasPendingException()) {
        state.ClearException();
      }
    }
    handled.i = 1;
    return handled;
  }
  if (action == 1) {
    // Some host-backed widgets (notably Toolbar) consume ACTION_DOWN in
    // onTouchEvent but do not consume ACTION_UP. Their guest listener still
    // needs AOSP performClick semantics. If onTouchEvent already consumed UP it
    // has already performed the click, so only fill the missing path here.
    if (clickable && handled.i == 0 &&
        !state.guest.input.touch_long_dispatched[self]) {
      Value click_result{};
      if (!CallVirtual(state, self, "performClick", {}, "Z", nullptr, 0, &click_result)) {
        state.ClearException();
      }
    }
    state.guest.input.touch_pressed[self] = false;
    RefreshViewDrawableState(state, self);
    state.guest.view.layout_requested = true;
    state.guest.input.touch_long_dispatched[self] = false;
    handled.i = 1;
    return handled;
  }
  if (action == 3) {
    state.guest.input.touch_pressed[self] = false;
    RefreshViewDrawableState(state, self);
    state.guest.view.layout_requested = true;
    state.guest.input.touch_long_dispatched[self] = false;
    handled.i = 1;
  }
  return handled;
}

Value ViewDispatchKeyEvent(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  VObject* event = reinterpret_cast<VObject*>(args[0].ref);
  Value action{};
  if (!CallVirtual(state, event, "getAction", {}, "I", nullptr, 0, &action)) {
    state.ClearException();
    return Value{};
  }
  const char* method = action.i == 0 ? "onKeyDown"
                       : action.i == 1 ? "onKeyUp"
                                       : "onKeyMultiple";
  Value key_code{};
  if (!CallVirtual(state, event, "getKeyCode", {}, "I", nullptr, 0, &key_code)) {
    state.ClearException();
    return Value{};
  }
  Value method_args[2] = {};
  method_args[0].i = key_code.i;
  method_args[1] = args[0];
  Value handled{};
  if (!CallVirtual(state, self, method, {"I", "Landroid/view/KeyEvent;"}, "Z",
                   method_args, 2, &handled)) {
    if (state.HasPendingException()) state.ClearException();
    handled.i = 0;
  }
  // AOSP View treats ENTER, DPAD_CENTER and SPACE as activation keys for a
  // clickable focused View. Custom onKeyDown overrides still win because this
  // fallback only runs after the virtual dispatch returned false.
  if (handled.i == 0 && nestvm::bridge::HasGuestClickListener(state, self) &&
      (key_code.i == 23 /* DPAD_CENTER */ || key_code.i == 62 /* SPACE */ ||
       key_code.i == 66 /* ENTER */)) {
    if (action.i == 0) {
      Value click{};
      if (!CallVirtual(state, self, "performClick", {}, "Z", nullptr, 0, &click)) {
        state.ClearException();
      }
      handled.i = 1;
    } else if (action.i == 1) {
      handled.i = 1;
    }
  }
  return handled;
}

Value ViewDispatchGenericMotionEvent(VMState& state, VObject* self,
                                     const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  Value handled{};
  if (!CallVirtual(state, self, "onGenericMotionEvent",
                   {"Landroid/view/MotionEvent;"}, "Z", args, 1, &handled)) {
    if (state.HasPendingException()) state.ClearException();
    handled.i = 0;
  }
  return handled;
}
}  // namespace

// VmViewHost 的三个派发包装已删除：类与绑定入口下线后不再有调用点。
// 真正的事件派发仍走 DispatchGuestViewTouch / framework_view_touch.cc。

Value DispatchGuestViewTouch(VMState& state, VObject* self,
                             const Value* args, size_t n, bool* ok) {
  return ViewDispatchTouchEvent(state, self, args, n, ok);
}

ObjHeader* GetViewOverlayObject(VMState& state, VObject* view) {
  auto existing = state.guest.view.view_overlays.find(view);
  return existing == state.guest.view.view_overlays.end()
             ? nullptr
             : reinterpret_cast<ObjHeader*>(existing->second);
}


namespace {
constexpr uint32_t kAccPublic = 0x1;
constexpr uint32_t kAccPrivate = 0x2;
constexpr uint32_t kAccProtected = 0x4;
constexpr uint32_t kAccStatic = 0x8;
constexpr uint32_t kAccFinal = 0x10;
constexpr uint32_t kAccConstructor = 0x10000;
constexpr uint32_t kAccInterface = 0x200;
constexpr uint32_t kAccAbstract = 0x400;

VClass* AllocClass(ClassLinker* linker) {
  void* mem = linker->heap()->Alloc(sizeof(VClass), true);
  if (mem == nullptr) return nullptr;
  VClass* k = new (mem) VClass();
  k->status = ClassStatus::kInitialized;
  return k;
}

// instance_bytes：实例字段区字节数（对象头之外）；klass 元指针随后统一填。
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
  m.shorty = shorty;
  m.access_flags = access;
  m.code = nullptr;
  klass->direct_methods.push_back(std::move(m));
}

void AddIntrinsicMethod(VClass* klass, const char* name, std::vector<std::string> param_types,
                        const char* return_type, uint32_t access, IntrinsicFn fn) {
  AddMethodSkeleton(klass, name, std::move(param_types), return_type, access);
  klass->direct_methods.back().native_fn = ToIntrinsicSlot(fn);
}

VObject* IntrinsicViewArg(const Value* args, size_t n) {
  return n > 0 && args[0].ref != nullptr
             ? reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref))
             : nullptr;
}

// 实例字段（内置类不走 LinkClass：offset 手工布局，8 字节槽与链接器一致）。
void AddInstanceField(VClass* klass, const char* name, const char* type, uint32_t offset) {
  VField f;
  f.declaring = klass;
  f.name = name;
  f.type_descriptor = type;
  f.access_flags = kAccPrivate;
  f.offset = offset;
  f.is_static = false;
  klass->instance_fields.push_back(std::move(f));
}

void AddStaticField(VClass* klass, const char* name, const char* type) {
  VField f;
  f.declaring = klass;
  f.name = name;
  f.type_descriptor = type;
  // 框架内建静态字段在 AOSP 中均为 public static（如 Build.VERSION.SDK_INT、
  // Context 常量），需可被 Class.getField / Kotlin 反射读取。
  f.access_flags = kAccPublic | kAccStatic;
  f.offset = static_cast<uint32_t>(klass->static_fields.size());
  f.is_static = true;
  klass->static_fields.push_back(std::move(f));
  // 全宽清零（Value{} 聚合初始化只清首成员 4 字节，ref 槽高位不可脏）
  Value zero;
  std::memset(&zero, 0, sizeof(zero));
  klass->static_storage.resize(klass->static_fields.size(), zero);
}

}  // namespace

namespace {
std::string Mutf8Arg(const Value& v) {
  if (v.ref == nullptr) return "";
  return static_cast<VString*>(v.ref)->ToModifiedUtf8();
}

// ---- 通用 intrinsic ----

// 空实现（void 生命周期方法：可覆写、super 可调用）。
Value NoOp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

// ---- API 面批量补桩（api_stubs.inc：android.jar 差集；返回值默认语义）----
Value ReturnZeroLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.l = 0;
  return r;
}

Value ReturnZeroFloat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.f = 0.0f;
  return r;
}

Value ReturnZeroDouble(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.d = 0.0;
  return r;
}

Value CtxReturnSelf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(self);
  return r;
}

// Context.createConfigurationContext(Configuration)：独立配置上下文（资源表 =
// 全局资源表副本 + 覆盖配置）。AOSP 返回新 ContextImpl；AppCompat
// ContextThemeWrapper.getResources() 会 createConfigurationContext(cfg)
// .getResources()——返回 self 会让其 getResources <-> b() 无限递归。
Value CtxCreateConfigurationContext(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VClass* cls = state.linker->FindClass("Landroid/content/VmConfigurationContext;");
  if (cls == nullptr) {
    state.ClearException();
    return r;
  }
  VObject* obj = state.linker->AllocObject(cls);
  if (obj == nullptr) return r;
  std::memset(obj->field_data(), 0, 24);
  {
    // 继承 Context 字段：mPackageName@0 / mApplicationContext@8 从源 Context
    // 沿 mBase 链解析后写入，保证新 Context 的包名/应用上下文语义完整。
    bool ok_tmp = true;
    Value pkg{};
    if (!self) {
      // no-op
    } else {
      VObject* c = self;
      while (c != nullptr && pkg.ref == nullptr) {
        VField* nf = FindInstanceField(c->klass, "mPackageName");
        if (nf != nullptr) pkg.ref = GetRefField(c, nf->offset);
        if (pkg.ref != nullptr) break;
        VField* bf = FindInstanceField(c->klass, "mBase");
        c = bf != nullptr ? reinterpret_cast<VObject*>(GetRefField(c, bf->offset)) : nullptr;
      }
    }
    if (pkg.ref == nullptr) {
      bool ok2 = true;
      pkg = CtxGetPackageName(state, self, nullptr, 0, &ok2);
    }
    if (pkg.ref != nullptr) std::memcpy(obj->field_data(), &pkg.ref, sizeof(pkg.ref));
    Value app_ctx = CtxGetApplicationContext(state, self, nullptr, 0, &ok_tmp);
    if (app_ctx.ref != nullptr) {
      std::memcpy(obj->field_data() + 8, &app_ctx.ref, sizeof(app_ctx.ref));
    }
  }
  VObject* res = nullptr;
  VObject* ctx_res = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    ctx_res = g_context_resources;
  }
  if (ctx_res != nullptr && ctx_res->klass != nullptr) {
    VClass* res_cls = ctx_res->klass;
    res = state.linker->AllocObject(res_cls);
    if (res != nullptr) {
      uint32_t bytes = res_cls->object_size > sizeof(ObjHeader)
                           ? res_cls->object_size - sizeof(ObjHeader)
                           : 0;
      std::memcpy(res->field_data(), ctx_res->field_data(), bytes);
      // Resources.mConfiguration @16 <- 入参 Configuration 副本（浅拷贝）
      if (n >= 1 && args[0].ref != nullptr && bytes >= 24) {
        VClass* cfg_cls = args[0].ref->klass;
        if (cfg_cls != nullptr) {
          VObject* cfg = state.linker->AllocObject(cfg_cls);
          if (cfg != nullptr) {
            uint32_t cbytes = cfg_cls->object_size > sizeof(ObjHeader)
                                  ? cfg_cls->object_size - sizeof(ObjHeader)
                                  : 0;
            std::memcpy(cfg->field_data(),
                        reinterpret_cast<VObject*>(args[0].ref)->field_data(), cbytes);
            ObjHeader* cref = reinterpret_cast<ObjHeader*>(cfg);
            std::memcpy(res->field_data() + 16, &cref, sizeof(cref));
          }
        }
      }
    }
  }
  ObjHeader* res_ref = reinterpret_cast<ObjHeader*>(res);
  std::memcpy(obj->field_data() + 16, &res_ref, sizeof(res_ref));
  r.ref = obj;
  return r;
}

// VmConfigurationContext.getResources()：返回携带覆盖配置的资源表副本。
Value VmConfigCtxGetResources(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (self != nullptr) std::memcpy(&r.ref, self->field_data() + 16, sizeof(r.ref));
  if (r.ref == nullptr) {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    r.ref = reinterpret_cast<ObjHeader*>(g_context_resources);
  }
  return r;
}


Value ReturnZeroInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};  // 零 Value（int 0）
}


Value ReturnNull(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

// android.widget.Toast（宿主 Toast 桥：文案/时长入队，宿主 ToastBridge 用
// 真 Toast.makeText().show() 呈现）。
// Toast.show()：文案/时长入宿主 Toast 桥队列（宿主 ToastBridge 用真
// Toast.makeText().show() 呈现；guest 侧 show/cancel 不再空转）。
Value ToastShow(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  HostToastRequest req;
  if (self != nullptr) {
    if (VField* f = FindInstanceField(self->klass, "mText")) {
      ObjHeader* text = GetRefField(self, f->offset);
      if (text != nullptr) req.text = static_cast<VString*>(text)->ToModifiedUtf8();
    }
    if (VField* f = FindInstanceField(self->klass, "mDuration")) {
      req.duration = GetIField(self, f->offset);
    }
  }
  PushHostToastRequest(std::move(req));
  return Value{};
}

std::string ReadSystemProperty(const std::string& key) {
#if defined(__ANDROID__)
  char value[PROP_VALUE_MAX]{};
  const int length = __system_property_get(key.c_str(), value);
  return length > 0 ? std::string(value, static_cast<size_t>(length))
                    : std::string();
#else
  const char* value = std::getenv(key.c_str());
  return value != nullptr ? value : "";
#endif
}

void WriteSystemProperty(const std::string& key, const std::string& value) {
#if defined(__ANDROID__)
  __system_property_set(key.c_str(), value.c_str());
#else
  ::setenv(key.c_str(), value.c_str(), 1);
#endif
}

Value SystemPropertiesGet(VMState& state, VObject* self, const Value* args,
                          size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  const std::string value = ReadSystemProperty(Mutf8Arg(args[0]));
  if (!value.empty()) {
    Value result{};
    result.ref = reinterpret_cast<ObjHeader*>(
        state.linker->AllocString(std::u16string(value.begin(), value.end())));
    return result;
  }
  Value result{};
  if (n >= 2) result.ref = args[1].ref;
  return result;
}

int64_t SystemPropertyInteger(const Value* args, size_t n, int64_t fallback) {
  if (n < 1 || args[0].ref == nullptr) return fallback;
  const std::string value = ReadSystemProperty(Mutf8Arg(args[0]));
  if (value.empty()) return fallback;
  char* end = nullptr;
  errno = 0;
  const long long parsed = std::strtoll(value.c_str(), &end, 10);
  if (errno != 0 || end == value.c_str() || *end != '\0') return fallback;
  return parsed;
}

Value SystemPropertiesGetInt(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value result{};
  result.i = static_cast<int32_t>(
      SystemPropertyInteger(args, n, n >= 2 ? args[1].i : 0));
  return result;
}

Value SystemPropertiesGetLong(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value result{};
  result.l = SystemPropertyInteger(args, n, n >= 2 ? args[1].l : 0);
  return result;
}

Value SystemPropertiesGetBoolean(VMState& state, VObject* self,
                                 const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  const int32_t fallback = n >= 2 ? (args[1].i != 0 ? 1 : 0) : 0;
  if (n < 1 || args[0].ref == nullptr) {
    Value result{};
    result.i = fallback;
    return result;
  }
  std::string value = ReadSystemProperty(Mutf8Arg(args[0]));
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char ch) {
                   return static_cast<char>(std::tolower(ch));
                 });
  Value result{};
  result.i =
      value == "1" || value == "y" || value == "yes" || value == "true" ||
              value == "on"
          ? 1
          : 0;
  if (value.empty()) result.i = fallback;
  return result;
}

Value SystemPropertiesSet(VMState& state, VObject* self, const Value* args,
                          size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  if (n >= 2 && args[0].ref != nullptr) {
    WriteSystemProperty(Mutf8Arg(args[0]),
                        args[1].ref != nullptr ? Mutf8Arg(args[1]) : "");
  }
  return Value{};
}


Value VmBlockCacheSetEnabled(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  if (n > 0) nestvm::nativevm::SetA64BlockCacheEnabled(args[0].i != 0);
  return Value{};
}

Value VmBlockCacheIsEnabled(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.i = nestvm::nativevm::A64BlockCacheEnabled() ? 1 : 0;
  return result;
}

Value VmBlockCacheExecutions(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.l = static_cast<int64_t>(nestvm::nativevm::A64BlockExecutionCount());
  return result;
}

Value VmJitSetEnabled(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  if (n > 0) nestvm::nativevm::SetA64JitEnabled(args[0].i != 0);
  return Value{};
}

Value VmJitIsEnabled(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.i = nestvm::nativevm::A64JitEnabled() ? 1 : 0;
  return result;
}

Value VmJitExecutions(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.l = static_cast<int64_t>(nestvm::nativevm::A64JitExecutionCount());
  return result;
}

Value VmJitInstructions(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.l = static_cast<int64_t>(nestvm::nativevm::A64JitInstructionCount());
  return result;
}

Value VmJitFallbacks(VMState& state, VObject* self, const Value* args, size_t n,
                     bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.l = static_cast<int64_t>(nestvm::nativevm::A64JitFallbackCount());
  return result;
}

Value VmJitBoundaries(VMState& state, VObject* self, const Value* args, size_t n,
                      bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.l = static_cast<int64_t>(nestvm::nativevm::A64JitBoundaryCount());
  return result;
}

Value VmJitBlocks(VMState& state, VObject* self, const Value* args, size_t n,
                  bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.l = static_cast<int64_t>(nestvm::nativevm::A64JitCompiledBlockCount());
  return result;
}

Value VmJitLastUnsupportedPc(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.l = static_cast<int64_t>(nestvm::nativevm::A64JitLastUnsupportedPc());
  return result;
}

Value VmJitLastUnsupportedInstruction(VMState& state, VObject* self,
                                      const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.i = static_cast<int32_t>(
      nestvm::nativevm::A64JitLastUnsupportedInstruction());
  return result;
}

// 虚分发一次（Intrinsic 内再入解释器：对照 CallJavaLoadClass 先例）。
bool CallVirtual(VMState& state, VObject* obj, const char* name, std::vector<std::string> params,
                 const char* ret, const Value* args, size_t n, Value* out) {
  return InvokeVirtualByName(state, obj, name, std::move(params), ret, args, n, out);
}

namespace {

struct ServiceComponent {
  VObject* intent = nullptr;
  VObject* name = nullptr;
  std::string class_name;
  std::string descriptor;
};

bool ResolveServiceComponent(VMState& state, VObject* intent, ServiceComponent* component) {
  if (intent == nullptr) return false;
  VObject* component_name = nullptr;
  std::string class_string;
  Value name{};
  if (CallVirtual(state, intent, "getComponent", {}, "Landroid/content/ComponentName;", nullptr,
                  0, &name) &&
      name.ref != nullptr) {
    Value class_name{};
    if (!CallVirtual(state, static_cast<VObject*>(name.ref), "getClassName", {},
                     "Ljava/lang/String;", nullptr, 0, &class_name) ||
        class_name.ref == nullptr) {
      return false;
    }
    class_string = Mutf8Arg(class_name);
    component_name = static_cast<VObject*>(name.ref);
  } else {
    // AOSP bindService/startService 隐式 Intent：经 PackageManager 服务解析
    //（manifest <service><intent-filter> action/category/data/package 匹配）。
    std::string package_name;
    if (!nestvm::framework::ResolveServiceComponent(
            state, reinterpret_cast<VObject*>(intent), &package_name, &class_string) ||
        class_string.empty() || package_name.empty()) {
      return false;
    }
    VClass* comp_cls = state.linker->FindClass("Landroid/content/ComponentName;");
    if (comp_cls == nullptr) return false;
    state.linker->InitializeClass(comp_cls, &state);
    if (state.pending_exception != nullptr) {
      state.ClearException();
      return false;
    }
    VMethod* ctor = nullptr;
    for (VMethod& method : comp_cls->direct_methods) {
      if (method.name == "<init>" && method.param_types.size() == 2 &&
          method.param_types[0] == "Ljava/lang/String;" &&
          method.param_types[1] == "Ljava/lang/String;") {
        ctor = &method;
        break;
      }
    }
    if (ctor == nullptr) return false;
    component_name = state.linker->AllocObject(comp_cls);
    if (component_name == nullptr) return false;
    auto make_string = [&](const std::string& text) {
      std::u16string utf16(text.begin(), text.end());
      return reinterpret_cast<ObjHeader*>(state.linker->AllocString(utf16));
    };
    Value ctor_args[3];
    ctor_args[0].ref = component_name;
    ctor_args[1].ref = make_string(package_name);
    ctor_args[2].ref = make_string(class_string);
    Value ignored{};
    if (!InvokeMethod(state, ctor, ctor_args, 3, &ignored)) {
      state.ClearException();
      return false;
    }
  }
  if (class_string.empty()) return false;
  std::string descriptor = "L";
  for (char c : class_string) descriptor.push_back(c == '.' ? '/' : c);
  descriptor.push_back(';');
  component->intent = intent;
  component->name = component_name;
  component->class_name = std::move(class_string);
  component->descriptor = std::move(descriptor);
  return true;
}

bool ResolveServiceClass(VMState& state, const std::string& descriptor, VClass** out) {
  VClass* klass = state.linker->FindClass(descriptor);
  if (klass == nullptr) return false;
  state.linker->InitializeClass(klass, &state);
  if (state.pending_exception != nullptr) return false;
  *out = klass;
  return true;
}

void AttachServiceContext(VObject* service, VClass* klass, VObject* context) {
  for (VClass* current = klass; current != nullptr; current = current->super_class) {
    for (VField& field : current->instance_fields) {
      if (field.name == "mBase" && field.type_descriptor == "Landroid/content/Context;") {
        std::memcpy(service->field_data() + field.offset, &context, sizeof(context));
        return;
      }
    }
  }
}

bool InvokeServiceLifecycle(VMState& state, runtime::GuestServiceRecord& record,
                            const char* name, std::vector<std::string> params, const char* ret,
                            const Value* args, size_t arg_count, Value* result) {
  record.dispatch_depth = true;
  __android_log_print(ANDROID_LOG_ERROR, "NestVmSvc", "lifecycle enter %s", name);
  bool invoked = CallVirtual(state, record.instance, name, std::move(params), ret, args,
                             arg_count, result);
  __android_log_print(ANDROID_LOG_ERROR, "NestVmSvc", "lifecycle exit %s invoked=%d pending=%d", name, invoked ? 1 : 0, state.HasPendingException() ? 1 : 0);
  record.dispatch_depth = false;
  return invoked;
}

bool EnsureServiceInstance(VMState& state, VObject* context, VClass* klass,
                           runtime::GuestServiceRecord& record) {
  if (record.instance != nullptr) return true;
  VObject* service = state.linker->AllocObject(klass);
  if (service == nullptr) return false;
  VMethod* constructor = nullptr;
  for (VMethod& method : klass->direct_methods) {
    if (method.name == "<init>" && method.param_types.empty()) {
      constructor = &method;
      break;
    }
  }
  if (constructor == nullptr) return false;
  Value constructor_args[1];
  constructor_args[0].ref = service;
  Value ignored{};
  if (!InvokeMethod(state, constructor, constructor_args, 1, &ignored)) { __android_log_print(ANDROID_LOG_ERROR, "NestVmSvc", "ctor FAILED"); return false; }
  AttachServiceContext(service, klass, context);
  record.instance = service;
  Value lifecycle_result{};
  bool oc = InvokeServiceLifecycle(state, record, "onCreate", {}, "V", nullptr, 0,
                                &lifecycle_result);
  __android_log_print(ANDROID_LOG_ERROR, "NestVmSvc", "onCreate result=%d", oc ? 1 : 0);
  return oc;
}

runtime::GuestServiceRecord* FindServiceRecord(VMState& state, VObject* instance) {
  for (auto& [descriptor, record] : state.guest.services.service_records) {
    (void)descriptor;
    if (record.instance == instance) return &record;
  }
  return nullptr;
}

void DropServiceRecord(VMState& state, const std::string& descriptor) {
  auto it = state.guest.services.service_records.find(descriptor);
  if (it == state.guest.services.service_records.end()) return;
  if (state.heap != nullptr && it->second.instance != nullptr) {
    state.heap->Unpin(it->second.instance);
  }
  state.guest.services.service_records.erase(it);
}

void ClearServiceForeground(runtime::GuestServiceRecord& record, bool remove_notification) {
  record.foreground = false;
  record.foreground_id = 0;
  if (remove_notification) record.foreground_notification = nullptr;
}

void DestroyServiceIfIdle(VMState& state, const std::string& descriptor) {
  auto it = state.guest.services.service_records.find(descriptor);
  if (it == state.guest.services.service_records.end()) return;
  runtime::GuestServiceRecord& record = it->second;
  if (record.instance == nullptr || record.started || !record.bindings.empty() ||
      record.rebind_pending || record.dispatch_depth) {
    return;
  }
  if (state.pending_exception != nullptr) {
    DropServiceRecord(state, descriptor);
    return;
  }
  record.dispatch_depth = true;
  Value ignored{};
  CallVirtual(state, record.instance, "onDestroy", {}, "V", nullptr, 0, &ignored);
  record.dispatch_depth = false;
  DropServiceRecord(state, descriptor);
}

void StopServiceRecord(VMState& state, const std::string& descriptor,
                       runtime::GuestServiceRecord& record) {
  record.started = false;
  record.start_count = 0;
  record.last_start_id = 0;
  record.rebind_pending = false;
  ClearServiceForeground(record, true);
  DestroyServiceIfIdle(state, descriptor);
}

bool EnqueueDeferredServiceOp(VMState& state, runtime::DeferredServiceOp op) {
  const int64_t op_id = state.guest.services.next_deferred_service_op++;
  state.guest.services.deferred_service_ops.emplace(op_id, std::move(op));
  Value id_arg{};
  id_arg.l = op_id;
  bool runnable_ok = true;
  VObject* runnable = NewLibObject(state, "Landroid/os/VmServiceScheduler;", {"J"},
                                   &id_arg, 1, &runnable_ok);
  if (runnable == nullptr || !runnable_ok ||
      !PostRunnableToMainLooper(state, runnable)) {
    state.guest.services.deferred_service_ops.erase(op_id);
    if (state.HasPendingException()) state.ClearException();
    return false;
  }
  return true;
}

void DispatchStartServiceOp(VMState& state, const runtime::DeferredServiceOp& op) {
  __android_log_print(ANDROID_LOG_ERROR, "NestVmSvc", "dispatchStart %s", op.descriptor.c_str());
  auto it = state.guest.services.service_records.find(op.descriptor);
  if (it == state.guest.services.service_records.end()) { __android_log_print(ANDROID_LOG_ERROR, "NestVmSvc", "dispatchStart no record"); return; }
  runtime::GuestServiceRecord& record = it->second;
  if (!record.started) { __android_log_print(ANDROID_LOG_ERROR, "NestVmSvc", "dispatchStart not started"); return; }
  VClass* klass = nullptr;
  if (!ResolveServiceClass(state, op.descriptor, &klass)) {
    record.started = false;
    DropServiceRecord(state, op.descriptor);
    return;
  }
  if (!EnsureServiceInstance(state, op.context, klass, record)) {
    record.started = false;
    DropServiceRecord(state, op.descriptor);
    return;
  }
  record.last_start_id = op.start_id;
  Value start_args[3];
  start_args[0].ref = op.intent;
  start_args[1].i = 0;
  start_args[2].i = op.start_id;
  Value start_result{};
  if (!InvokeServiceLifecycle(state, record, "onStartCommand",
                              {"Landroid/content/Intent;", "I", "I"}, "I", start_args, 3,
                              &start_result)) {
    record.started = false;
    DropServiceRecord(state, op.descriptor);
    return;
  }
  DestroyServiceIfIdle(state, op.descriptor);
}

void DispatchBindServiceOp(VMState& state, const runtime::DeferredServiceOp& op) {
  __android_log_print(ANDROID_LOG_ERROR, "NestVmSvc", "dispatchBind %s", op.descriptor.c_str());
  auto it = state.guest.services.service_records.find(op.descriptor);
  if (it == state.guest.services.service_records.end()) return;
  runtime::GuestServiceRecord& record = it->second;
  VObject* connection = op.connection;
  if (connection == nullptr) return;
  for (const runtime::GuestServiceBinding& binding : record.bindings) {
    if (binding.connection == connection) return;
  }
  VClass* klass = nullptr;
  if (!ResolveServiceClass(state, op.descriptor, &klass)) {
    DestroyServiceIfIdle(state, op.descriptor);
    return;
  }
  if (!EnsureServiceInstance(state, op.context, klass, record)) {
    DestroyServiceIfIdle(state, op.descriptor);
    return;
  }
  const bool rebind = record.rebind_pending && record.last_binder != nullptr;
  if (rebind) record.rebind_pending = false;
  Value intent_args[1];
  intent_args[0].ref = op.intent;
  Value binder_value{};
  if (rebind) {
    if (!InvokeServiceLifecycle(state, record, "onRebind", {"Landroid/content/Intent;"}, "V",
                                intent_args, 1, &binder_value)) {
      record.rebind_pending = true;
      DestroyServiceIfIdle(state, op.descriptor);
      return;
    }
    binder_value.ref = record.last_binder;
  } else if (!InvokeServiceLifecycle(state, record, "onBind", {"Landroid/content/Intent;"},
                                     "Landroid/os/IBinder;", intent_args, 1, &binder_value)) {
    DestroyServiceIfIdle(state, op.descriptor);
    return;
  }
  record.bindings.push_back({connection, static_cast<VObject*>(binder_value.ref), op.intent});
  record.last_bind_intent = op.intent;
  record.last_binder = static_cast<VObject*>(binder_value.ref);
  Value connected_args[2];
  connected_args[0].ref = op.component_name;
  connected_args[1].ref = binder_value.ref;
  Value connected_result{};
  if (!CallVirtual(state, connection, "onServiceConnected",
                   {"Landroid/content/ComponentName;", "Landroid/os/IBinder;"}, "V",
                   connected_args, 2, &connected_result)) {
    record.bindings.pop_back();
    DestroyServiceIfIdle(state, op.descriptor);
    return;
  }
  record.bind_count++;
}

Value StartLocalService(VMState& state, VObject* self, const Value* args, bool* ok) {
  *ok = true;
  Value result{};
  if (args == nullptr || args[0].ref == nullptr || state.linker == nullptr) return result;
  ServiceComponent component;
  if (!ResolveServiceComponent(state, static_cast<VObject*>(args[0].ref), &component)) {
    return result;
  }
  runtime::GuestServiceRecord& record =
      state.guest.services.service_records[component.descriptor];
  record.started = true;
  record.start_count++;
  runtime::DeferredServiceOp op;
  op.bind = false;
  op.descriptor = component.descriptor;
  op.context = self;
  op.intent = component.intent;
  op.component_name = component.name;
  op.start_id = record.next_start_id++;
  if (!EnqueueDeferredServiceOp(state, std::move(op))) {
    return result;
  }
  result.ref = component.name;
  return result;
}
}  // namespace

Value CtxStartService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  return StartLocalService(state, self, args, ok);
}

Value CtxStartForegroundService(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)n;
  return StartLocalService(state, self, args, ok);
}

namespace {
bool ReadIntentStringMethod(VMState& state, VObject* intent, const char* method,
                            std::string* out) {
  Value value{};
  if (!CallVirtual(state, intent, method, {}, "Ljava/lang/String;", nullptr, 0, &value)) {
    state.ClearException();
    return false;
  }
  if (value.ref == nullptr) {
    out->clear();
    return true;
  }
  *out = Mutf8Arg(value);
  return true;
}

// 宿主 GMS 广告标识桥：guest 没有安装 GMS，HostServiceSnapshot 从宿主真实
// AdvertisingIdService 取回广告标识后，这里按 AIDL descriptor/transaction 语义
// 提供给 guest 的 IBinder 客户端（不是针对具体 App 的 stub）。
bool BindHostGmsAdvertisingService(VMState& state, VObject* intent, VObject* connection,
                                   Value* result) {
  std::string installed;
  if (!nestvm::hostbridge::GetHostValue("host.package.com.google.android.gms", &installed) ||
      installed != "1") {
    return false;
  }
  std::string action;
  std::string pkg;
  if (!ReadIntentStringMethod(state, intent, "getAction", &action) ||
      !ReadIntentStringMethod(state, intent, "getPackage", &pkg)) {
    return false;
  }
  if (action != "com.google.android.gms.ads.identifier.service.START" ||
      pkg != "com.google.android.gms") {
    if (action.find("gms") != std::string::npos || pkg.find("gms") != std::string::npos) {
      __android_log_print(ANDROID_LOG_INFO, "DexVmGmsBind", "skip action=%s pkg=%s",
                          action.c_str(), pkg.c_str());
    }
    return false;
  }
  std::string ad_id;
  if (!nestvm::hostbridge::GetHostValue("gms.advertising_id", &ad_id) || ad_id.empty()) {
    return false;
  }
  __android_log_print(ANDROID_LOG_INFO, "DexVmGmsBind", "enter action=%s pkg=%s id_len=%zu",
                      action.c_str(), pkg.c_str(), ad_id.size());
  std::string limit;
  nestvm::hostbridge::GetHostValue("gms.limit_ad_tracking", &limit);
  VClass* binder_cls = state.linker->FindClass("Landroid/os/VmHostBinder;");
  if (binder_cls == nullptr) return false;
  state.linker->InitializeClass(binder_cls, &state);
  if (state.pending_exception != nullptr) {
    state.ClearException();
    return false;
  }
  VObject* binder = state.linker->AllocObject(binder_cls);
  if (binder == nullptr) return false;
  VMethod* ctor = nullptr;
  for (VMethod& method : binder_cls->direct_methods) {
    if (method.name == "<init>" && method.param_types.size() == 1 &&
        method.param_types[0] == "Ljava/lang/String;") {
      ctor = &method;
      break;
    }
  }
  if (ctor == nullptr) return false;
  const std::string descriptor =
      "com.google.android.gms.ads.identifier.internal.IAdvertisingIdService";
  auto make_string = [&](const std::string& text) {
    std::u16string utf16(text.begin(), text.end());
    return reinterpret_cast<ObjHeader*>(state.linker->AllocString(utf16));
  };
  Value ctor_args[2];
  ctor_args[0].ref = binder;
  ctor_args[1].ref = make_string(descriptor);
  Value ignored{};
  if (!InvokeMethod(state, ctor, ctor_args, 2, &ignored)) {
    state.ClearException();
    return false;
  }
  auto set_string_field = [&](const char* name, const std::string& text) {
    VField* field = FindInstanceField(binder_cls, name);
    if (field != nullptr) SetRefField(binder, field->offset, make_string(text));
  };
  set_string_field("mInterfaceDescriptor", descriptor);
  set_string_field("mStringValue", ad_id);
  if (VField* int_field = FindInstanceField(binder_cls, "mIntValue")) {
    SetIField(binder, int_field->offset, limit == "1" ? 1 : 0);
  }
  VObject* component = nullptr;
  if (VClass* comp_cls = state.linker->FindClass("Landroid/content/ComponentName;")) {
    state.linker->InitializeClass(comp_cls, &state);
    if (state.pending_exception != nullptr) {
      state.ClearException();
    } else {
      VMethod* comp_ctor = nullptr;
      for (VMethod& method : comp_cls->direct_methods) {
        if (method.name == "<init>" && method.param_types.size() == 2 &&
            method.param_types[0] == "Ljava/lang/String;" &&
            method.param_types[1] == "Ljava/lang/String;") {
          comp_ctor = &method;
          break;
        }
      }
      if (comp_ctor != nullptr) {
        component = state.linker->AllocObject(comp_cls);
        if (component != nullptr) {
          Value comp_args[3];
          comp_args[0].ref = component;
          comp_args[1].ref = make_string("com.google.android.gms");
          comp_args[2].ref = make_string(
              "com.google.android.gms.ads.identifier.service.AdvertisingIdService");
          if (!InvokeMethod(state, comp_ctor, comp_args, 3, &ignored)) {
            state.ClearException();
            component = nullptr;
          }
        }
      }
    }
  }
  Value connected_args[2];
  connected_args[0].ref = component;
  connected_args[1].ref = binder;
  Value connected_result{};
  __android_log_print(ANDROID_LOG_INFO, "DexVmGmsBind", "calling onServiceConnected");
  if (!CallVirtual(state, connection, "onServiceConnected",
                   {"Landroid/content/ComponentName;", "Landroid/os/IBinder;"}, "V",
                   connected_args, 2, &connected_result)) {
    __android_log_print(ANDROID_LOG_INFO, "DexVmGmsBind", "onServiceConnected failed");
    state.ClearException();
    return false;
  }
  __android_log_print(ANDROID_LOG_INFO, "DexVmGmsBind", "onServiceConnected ok");
  result->i = 1;
  return true;
}
}  // namespace

Value CtxBindService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr || state.linker == nullptr) {
    return result;
  }
  if (BindHostGmsAdvertisingService(state, static_cast<VObject*>(args[0].ref),
                                    static_cast<VObject*>(args[1].ref), &result)) {
    return result;
  }
  ServiceComponent component;
  if (!ResolveServiceComponent(state, static_cast<VObject*>(args[0].ref), &component)) {
    return result;
  }
  VObject* connection = static_cast<VObject*>(args[1].ref);
  runtime::GuestServiceRecord& record =
      state.guest.services.service_records[component.descriptor];
  for (const runtime::GuestServiceBinding& binding : record.bindings) {
    if (binding.connection == connection) {
      result.i = 1;
      return result;
    }
  }
  for (const auto& [op_id, op] : state.guest.services.deferred_service_ops) {
    (void)op_id;
    if (op.bind && op.descriptor == component.descriptor && op.connection == connection) {
      result.i = 1;
      return result;
    }
  }
  runtime::DeferredServiceOp op;
  op.bind = true;
  op.descriptor = component.descriptor;
  op.context = self;
  op.intent = component.intent;
  op.connection = connection;
  op.component_name = component.name;
  if (!EnqueueDeferredServiceOp(state, std::move(op))) {
    return result;
  }
  result.i = 1;
  return result;
}
Value CtxUnbindService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value result{};
  if (n < 1 || args[0].ref == nullptr) return result;
  VObject* connection = static_cast<VObject*>(args[0].ref);
  for (auto op_it = state.guest.services.deferred_service_ops.begin();
       op_it != state.guest.services.deferred_service_ops.end();) {
    if (op_it->second.bind && op_it->second.connection == connection) {
      op_it = state.guest.services.deferred_service_ops.erase(op_it);
    } else {
      ++op_it;
    }
  }
  for (auto& [descriptor, record] : state.guest.services.service_records) {
    auto binding = std::find_if(
        record.bindings.begin(), record.bindings.end(),
        [connection](const runtime::GuestServiceBinding& item) {
          return item.connection == connection;
        });
    if (binding == record.bindings.end()) continue;
    VObject* bind_intent = binding->intent;
    record.bindings.erase(binding);
    if (!record.bindings.empty()) break;

    Value unbind_args[1];
    unbind_args[0].ref = bind_intent;
    Value unbind_result{};
    if (!record.dispatch_depth) {
      if (!InvokeServiceLifecycle(state, record, "onUnbind",
                                  {"Landroid/content/Intent;"}, "Z", unbind_args, 1,
                                  &unbind_result)) {
        record.rebind_pending = false;
      } else {
        record.rebind_pending = (unbind_result.i & 0xff) != 0;
      }
    }
    if (!record.rebind_pending) {
      DestroyServiceIfIdle(state, descriptor);
    }
    break;
  }
  return result;
}

Value CtxStopService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value result{};
  if (n < 1 || args[0].ref == nullptr || state.linker == nullptr) return result;
  ServiceComponent component;
  if (!ResolveServiceComponent(state, static_cast<VObject*>(args[0].ref), &component)) {
    return result;
  }
  auto it = state.guest.services.service_records.find(component.descriptor);
  if (it == state.guest.services.service_records.end()) return result;
  if (it->second.instance == nullptr && !it->second.started &&
      it->second.bindings.empty()) {
    return result;
  }
  StopServiceRecord(state, component.descriptor, it->second);
  result.i = 1;
  return result;
}

Value ServiceStopSelf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  runtime::GuestServiceRecord* record = FindServiceRecord(state, self);
  if (record == nullptr) return result;
  if (n > 0 && args[0].i != record->last_start_id) return result;
  auto it = std::find_if(
      state.guest.services.service_records.begin(), state.guest.services.service_records.end(),
      [self](const auto& entry) { return entry.second.instance == self; });
  if (it == state.guest.services.service_records.end()) return result;
  std::string descriptor = it->first;
  StopServiceRecord(state, descriptor, it->second);
  return result;
}

Value ServiceStopSelfResult(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  *ok = true;
  Value result{};
  if (n < 1) return result;
  runtime::GuestServiceRecord* record = FindServiceRecord(state, self);
  if (record == nullptr || args[0].i != record->last_start_id) return result;
  ServiceStopSelf(state, self, args, n, ok);
  result.i = 1;
  return result;
}

Value ServiceStartForeground(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  *ok = true;
  Value result{};
  if (n < 2) return result;
  runtime::GuestServiceRecord* record = FindServiceRecord(state, self);
  if (record == nullptr) return result;
  record->foreground = true;
  record->foreground_id = args[0].i;
  record->foreground_notification = static_cast<VObject*>(args[1].ref);
  return result;
}

Value ServiceStopForeground(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  *ok = true;
  Value result{};
  runtime::GuestServiceRecord* record = FindServiceRecord(state, self);
  if (record == nullptr) return result;
  const bool remove_notification = n > 0 && (args[0].i & 1) != 0;
  ClearServiceForeground(*record, remove_notification);
  return result;
}

Value ServiceIsForeground(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  runtime::GuestServiceRecord* record = FindServiceRecord(state, self);
  result.i = record != nullptr && record->foreground ? 1 : 0;
  return result;
}

VObject* VmServiceArg(const Value* args, size_t n) {
  return n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
}

Value VmServiceStopSelf(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ServiceStopSelf(state, VmServiceArg(args, n), nullptr, 0, ok);
}

Value VmServiceStopSelfWithId(VMState& state, VObject*, const Value* args, size_t n,
                              bool* ok) {
  return ServiceStopSelf(state, VmServiceArg(args, n), n > 1 ? args + 1 : nullptr,
                         n > 1 ? n - 1 : 0, ok);
}

Value VmServiceStopSelfResult(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ServiceStopSelfResult(state, VmServiceArg(args, n), n > 1 ? args + 1 : nullptr,
                               n > 1 ? n - 1 : 0, ok);
}

Value VmServiceStartForeground(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ServiceStartForeground(state, VmServiceArg(args, n), n > 1 ? args + 1 : nullptr,
                                n > 1 ? n - 1 : 0, ok);
}

Value VmServiceStopForeground(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ServiceStopForeground(state, VmServiceArg(args, n), n > 1 ? args + 1 : nullptr,
                               n > 1 ? n - 1 : 0, ok);
}

Value VmServiceIsForeground(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ServiceIsForeground(state, VmServiceArg(args, n), nullptr, 0, ok);
}


// 数据根读写（framework_builtins.h 公开面；内部态在匿名域）
}  // namespace
namespace {
}  // namespace

Value VmServiceSchedulerDispatch(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  (void)self;
  *ok = true;
  Value result{};
  if (n < 1) return result;
  const int64_t op_id = args[0].l;
  auto it = state.guest.services.deferred_service_ops.find(op_id);
  if (it == state.guest.services.deferred_service_ops.end()) return result;
  runtime::DeferredServiceOp op = std::move(it->second);
  state.guest.services.deferred_service_ops.erase(it);
  if (op.bind) {
    DispatchBindServiceOp(state, op);
  } else {
    DispatchStartServiceOp(state, op);
  }
  return result;
}

// Resources 面公开落点（实现态在匿名域）
// 资源缝 = 会话初始化期一次性装配的函数指针表（写入加锁；读取点拿到的是
// 稳定地址 &g_resource_seam，跨 TU 读取面见各消费文件）。
void SetResourceSeam(const ResourceSeam& seam) {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_resource_seam = seam;
}
const ResourceSeam* GetResourceSeam() { return &g_resource_seam; }
void SetContextResources(VObject* resources) {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_context_resources = resources;
}
VObject* AllocResources(VMState& state, const std::string& apk_path,
                        const std::string& package_name) {
  return MakeResourcesObject(state, apk_path, package_name);
}
void RegisterProviderInfo(VMState& state, const std::string& authority, VObject* info) {
  if (authority.empty() || info == nullptr) return;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_provider_registry[authority] = info;
  }
  if (state.heap != nullptr) state.heap->Pin(info);  // 注册表根（PMS 自身即根等价）
}

namespace {
// API 面批量补桩（android.jar 公开方法面差集；tools/api_stub_gen.py 生成）。
// 语义：缺失方法 = 可调用面（V=NoOp / 数值 0 / 引用 null）；已有实现（含继承
// 链）绝不覆盖；接口类不加桩（派发语义归实现类）。
// dex_classes_only=true：只补 lib 类（boot dex 装载后的第二遍；内建类已在
// RegisterFrameworkBuiltins 首遍补过，避免重复扫描/重复登记）。
void ApplyApiStubs(ClassLinker* linker, bool dex_classes_only) {
  auto add_api_stub = [&](const char* desc, const char* name, const char* params_pipe,
                          const char* ret, bool is_static) {
    VClass* klass = linker->FindClass(desc);
    if (klass == nullptr || klass->IsInterface()) return;
    if (dex_classes_only && klass->dex_file == nullptr) return;
    std::vector<std::string> params;
    if (params_pipe != nullptr && params_pipe[0] != 0) {
      std::string all(params_pipe);
      size_t start = 0;
      while (start <= all.size()) {
        size_t bar = all.find('|', start);
        params.push_back(all.substr(start, bar == std::string::npos ? std::string::npos
                                                                    : bar - start));
        if (bar == std::string::npos) break;
        start = bar + 1;
      }
    }
    VMethod probe;
    probe.name = name;
    probe.param_types = params;
    probe.return_type = ret;
    if (klass->FindInterfaceImpl(&probe) != nullptr) return;  // 已有（含继承）
    IntrinsicFn fn = ReturnNull;
    switch (ret[0]) {
      case 'V':
        fn = NoOp;
        break;
      case 'J':
        fn = ReturnZeroLong;
        break;
      case 'F':
        fn = ReturnZeroFloat;
        break;
      case 'D':
        fn = ReturnZeroDouble;
        break;
      case 'Z':
      case 'B':
      case 'S':
      case 'C':
      case 'I':
        fn = ReturnZeroInt;
        break;
      default:
        fn = ReturnNull;
        break;
    }
    // removeDetachedView(V, Z)：RecyclerView/ViewPager2 回收子 View 的关键语义，
    // 不能退化成 NoOp，否则 mChildren/mParent 状态不一致会打断 tab 切换重排。
    if (false && strcmp(desc, "Landroid/view/ViewGroup;") == 0 &&
        strcmp(name, "removeDetachedView") == 0) {
      fn = VGRemoveDetachedView;
    }
    AddIntrinsicMethod(klass, name, std::move(params), ret,
                       kAccPublic | (is_static ? kAccStatic : 0), fn);
  };
#define NESTVM_STUB(desc, name, params, ret, is_static) \
  add_api_stub(desc, name, params, ret, is_static);
#include "core/api_stubs.inc"
#include "core/api_stubs_compat.inc"
#undef NESTVM_STUB
}
}  // namespace

void ApplyFrameworkApiStubs(ClassLinker* linker) {
  ApplyApiStubs(linker, /*dex_classes_only=*/true);
  // boot dex（runtime.dex）装载后补：android.database.Cursor extends java.io.Closeable。
  if (VClass* cursor = linker->FindClass("Landroid/database/Cursor;")) {
    if (VClass* closeable = linker->FindClass("Ljava/io/Closeable;")) {
      if (std::find(cursor->interfaces.begin(), cursor->interfaces.end(), closeable) ==
          cursor->interfaces.end()) {
        cursor->interfaces.push_back(closeable);
      }
    }
  }
  if (VClass* application_info = linker->FindClass("Landroid/content/pm/ApplicationInfo;")) {
    if (FindInstanceField(application_info, "nonLocalizedLabel") == nullptr) {
      VField field;
      field.declaring = application_info;
      field.name = "nonLocalizedLabel";
      field.type_descriptor = "Ljava/lang/CharSequence;";
      field.access_flags = kAccPublic;
      field.is_static = false;
      application_info->instance_fields.push_back(std::move(field));
    }
  }
}

void RegisterOsPlatformBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                                VClass* object, uint32_t ctor, uint32_t pub,
                                uint32_t stat, uint32_t pub_final,
                                VClass* view_group) {
  {
    void MaybeStartAllThreadDumpDiag();
    MaybeStartAllThreadDumpDiag();
  }
  // ---- android.util.Log（stderr 落点） ----
  VClass* log = MakeClass(linker, &all, "Landroid/util/Log;", object, 0, kAccPublic | kAccFinal);
  if (log != nullptr) {
    AddIntrinsicMethod(log, "d", {"Ljava/lang/String;", "Ljava/lang/String;"}, "I", stat, LogD);
    AddIntrinsicMethod(log, "i", {"Ljava/lang/String;", "Ljava/lang/String;"}, "I", stat, LogI);
    AddIntrinsicMethod(log, "w", {"Ljava/lang/String;", "Ljava/lang/String;"}, "I", stat, LogW);
    AddIntrinsicMethod(log, "e", {"Ljava/lang/String;", "Ljava/lang/String;"}, "I", stat, LogE);
    AddIntrinsicMethod(log, "v", {"Ljava/lang/String;", "Ljava/lang/String;"}, "I", stat, LogV);
    AddIntrinsicMethod(log, "println", {"I", "Ljava/lang/String;", "Ljava/lang/String;"}, "I",
                       stat, LogPrintln);
    AddIntrinsicMethod(log, "getStackTraceString", {"Ljava/lang/Throwable;"},
                       "Ljava/lang/String;", stat, LogGetStackTraceString);
  }

  // ---- android.os.Build / Build$VERSION（平台身份面；业务码 <clinit> 常读 SDK_INT）----
  // 值 = 当前 Android 构建目标对应的设备/ABI 身份；不伪造推断值。
  VClass* build = MakeClass(linker, &all, "Landroid/os/Build;", object, 0, kAccPublic);
  VClass* build_ver = MakeClass(linker, &all, "Landroid/os/Build$VERSION;", object, 0, kAccPublic);
  VClass* sdk_ext = MakeClass(linker, &all, "Landroid/os/ext/VmSdkExtensions;", object, 0,
                              kAccPublic);
  if (sdk_ext != nullptr) {
    // AndroidX BuildCompat 在 API 30+ 读取扩展版本；完整平台 API 的扩展按 0 投影。
    AddIntrinsicMethod(sdk_ext, "getExtensionVersion", {"I"}, "I", stat, ReturnZeroInt);
  }
  if (build != nullptr && build_ver != nullptr) {
    auto set_str = [&](VClass* k, const char* name, const char16_t* v) {
      for (auto& f : k->static_fields) {
        if (f.name == name) {
          Value slot;
          std::memset(&slot, 0, sizeof(slot));
          slot.ref = reinterpret_cast<ObjHeader*>(linker->AllocString(v));
          k->static_storage[f.offset] = slot;
          return;
        }
      }
    };
    auto set_int = [&](VClass* k, const char* name, int32_t v) {
      for (auto& f : k->static_fields) {
        if (f.name == name) {
          Value slot;
          std::memset(&slot, 0, sizeof(slot));
          slot.i = v;
          k->static_storage[f.offset] = slot;
          return;
        }
      }
    };
    auto set_long = [&](VClass* k, const char* name, int64_t v) {
      for (auto& f : k->static_fields) {
        if (f.name == name) {
          Value slot;
          std::memset(&slot, 0, sizeof(slot));
          slot.l = v;
          k->static_storage[f.offset] = slot;
          return;
        }
      }
    };
    auto set_prop = [&](VClass* k, const char* name, const char* key,
                        const char* fallback) {
      std::string value = ReadSystemProperty(key);
      if (value.empty()) value = fallback;
      std::u16string text(value.begin(), value.end());
      set_str(k, name, text.c_str());
    };
    const char* kBuildStrs[] = {"MANUFACTURER", "MODEL",     "BRAND",      "DEVICE",
                                "PRODUCT",      "HARDWARE",  "FINGERPRINT", "ID",
                                "DISPLAY",      "TYPE",      "TAGS",       "BOARD",
                                "BOOTLOADER",   "HOST",      "USER",       "SERIAL",
                                "CPU_ABI",      "CPU_ABI2",  "SOC_MODEL",  "SOC_MANUFACTURER"};
    for (const char* n : kBuildStrs) AddStaticField(build, n, "Ljava/lang/String;");
    // ABI 数组面（Baidu Map/SoLoader 等 <clinit> 直接读 SUPPORTED_ABIS；
    // 缺失即 NoSuchFieldError → clinit 失败 → messagePump 中止）
    AddStaticField(build, "SUPPORTED_ABIS", "[Ljava/lang/String;");
    AddStaticField(build, "SUPPORTED_32_BIT_ABIS", "[Ljava/lang/String;");
    AddStaticField(build, "SUPPORTED_64_BIT_ABIS", "[Ljava/lang/String;");
    AddStaticField(build, "TIME", "J");
    const char* kVerStrs[] = {"SDK", "RELEASE", "CODENAME", "INCREMENTAL", "SECURITY_PATCH",
                              "BASE_OS"};
    for (const char* n : kVerStrs) AddStaticField(build_ver, n, "Ljava/lang/String;");
    AddStaticField(build_ver, "SDK_INT", "I");
    AddStaticField(build_ver, "PREVIEW_SDK_INT", "I");
#if defined(__x86_64__)
#if NESTVM_ALLOW_HOST_ABI_GUEST
    const char* kDefaultModel = "sdk_gphone64_x86_64";
    const char* kDefaultDevice = "emu64xa";
    const char* kDefaultProduct = "sdk_gphone64_x86_64";
    const char* kDefaultFingerprint =
        "google/sdk_gphone64_x86_64/emu64xa:15/AE3A.240806.043/12960925:userdebug/dev-keys";
    const char* kDefaultBoard = "goldfish_x86_64";
    const char* kDefaultAbi = "x86_64";
#else
    const char* kDefaultModel = "sdk_gphone64_arm64";
    const char* kDefaultDevice = "emu64a";
    const char* kDefaultProduct = "sdk_gphone64_arm64";
    const char* kDefaultFingerprint =
        "google/sdk_gphone64_arm64/emu64a:15/AE3A.240806.043/12960925:userdebug/dev-keys";
    const char* kDefaultBoard = "goldfish_arm64";
    const char* kDefaultAbi = "arm64-v8a";
#endif
#elif defined(__aarch64__)
    const char* kDefaultModel = "sdk_gphone64_arm64";
    const char* kDefaultDevice = "emu64a";
    const char* kDefaultProduct = "sdk_gphone64_arm64";
    const char* kDefaultFingerprint =
        "google/sdk_gphone64_arm64/emu64a:15/AE3A.240806.043/12960925:userdebug/dev-keys";
    const char* kDefaultBoard = "goldfish_arm64";
    const char* kDefaultAbi = "arm64-v8a";
#else
    const char* kDefaultModel = "android";
    const char* kDefaultDevice = "unknown";
    const char* kDefaultProduct = "unknown";
    const char* kDefaultFingerprint = "unknown";
    const char* kDefaultBoard = "unknown";
    const char* kDefaultAbi = "unknown";
#endif
    // Build.* 语义：与宿主设备真实系统属性保持一致（不是写死的模拟器常量）。
    // 设备指纹/风控会交叉校验这些字段，写死值会与宿主真实设备语义不一致。
    set_prop(build, "MANUFACTURER", "ro.product.manufacturer", "Google");
    set_prop(build, "MODEL", "ro.product.model", kDefaultModel);
    set_prop(build, "BRAND", "ro.product.brand", "google");
    set_prop(build, "DEVICE", "ro.product.device", kDefaultDevice);
    set_prop(build, "PRODUCT", "ro.product.name", kDefaultProduct);
    set_prop(build, "HARDWARE", "ro.hardware", "ranchu");
    set_prop(build, "FINGERPRINT", "ro.build.fingerprint", kDefaultFingerprint);
    set_prop(build, "ID", "ro.build.id", "AE3A.240806.043");
    set_prop(build, "DISPLAY", "ro.build.display.id", "AE3A.240806.043");
    set_prop(build, "TYPE", "ro.build.type", "userdebug");
    set_prop(build, "TAGS", "ro.build.tags", "dev-keys");
    set_prop(build, "BOARD", "ro.product.board", kDefaultBoard);
    set_prop(build, "BOOTLOADER", "ro.bootloader", "unknown");
    set_prop(build, "HOST", "ro.build.host", "aacf82aa7fb9");
    set_prop(build, "USER", "ro.build.user", "android-build");
    set_str(build, "SERIAL", u"unknown");
    set_prop(build, "CPU_ABI", "ro.product.cpu.abi", kDefaultAbi);
    set_prop(build, "CPU_ABI2", "ro.product.cpu.abi2", "unknown");
    set_prop(build, "SOC_MODEL", "ro.soc.model", kDefaultModel);
    set_prop(build, "SOC_MANUFACTURER", "ro.soc.manufacturer", "Google");
    set_prop(build_ver, "SDK", "ro.build.version.sdk", "35");
    set_prop(build_ver, "RELEASE", "ro.build.version.release", "15");
    set_prop(build_ver, "CODENAME", "ro.build.version.codename", "REL");
    set_prop(build_ver, "INCREMENTAL", "ro.build.version.incremental", "12960925");
    set_prop(build_ver, "SECURITY_PATCH", "ro.build.version.security_patch",
             "2024-09-05");
    set_prop(build_ver, "BASE_OS", "ro.build.version.base_os", "");
    int sdk_int = 35;
    {
      std::string sdk = ReadSystemProperty("ro.build.version.sdk");
      if (!sdk.empty()) {
        int parsed = std::atoi(sdk.c_str());
        if (parsed > 0) sdk_int = parsed;
      }
    }
    int preview_sdk = 0;
    {
      std::string preview = ReadSystemProperty("ro.build.version.preview_sdk");
      if (!preview.empty()) preview_sdk = std::atoi(preview.c_str());
    }
    int64_t build_time_ms = 0;
    {
      std::string secs = ReadSystemProperty("ro.build.date.utc");
      if (!secs.empty()) {
        build_time_ms = static_cast<int64_t>(std::atoll(secs.c_str())) * 1000LL;
      }
    }
    set_int(build_ver, "SDK_INT", sdk_int);
    set_int(build_ver, "PREVIEW_SDK_INT", preview_sdk);
    set_long(build, "TIME", build_time_ms);
    auto set_strs = [&](VClass* k, const char* name,
                        std::initializer_list<const char16_t*> vals) {
      VClass* str_cls = linker->FindClass("Ljava/lang/String;");
      VClass* arr_cls = str_cls != nullptr ? linker->FindArrayClass(str_cls) : nullptr;
      if (arr_cls == nullptr) return;
      VArray* arr = linker->AllocArray(arr_cls, static_cast<int32_t>(vals.size()));
      if (arr == nullptr) return;
      int32_t i = 0;
      for (const char16_t* v : vals) {
        SetArrRef(arr, i, reinterpret_cast<ObjHeader*>(linker->AllocString(v)));
        i++;
      }
      for (auto& f : k->static_fields) {
        if (f.name == name) {
          Value slot;
          std::memset(&slot, 0, sizeof(slot));
          slot.ref = reinterpret_cast<ObjHeader*>(arr);
          k->static_storage[f.offset] = slot;
          return;
        }
      }
    };
#if defined(__x86_64__)
#if NESTVM_ALLOW_HOST_ABI_GUEST
    set_strs(build, "SUPPORTED_ABIS", {u"x86_64", u"arm64-v8a"});
    set_strs(build, "SUPPORTED_64_BIT_ABIS", {u"x86_64", u"arm64-v8a"});
#else
    set_strs(build, "SUPPORTED_ABIS", {u"arm64-v8a"});
    set_strs(build, "SUPPORTED_64_BIT_ABIS", {u"arm64-v8a"});
#endif
    set_strs(build, "SUPPORTED_32_BIT_ABIS", {});
#elif defined(__aarch64__)
    set_strs(build, "SUPPORTED_ABIS", {u"arm64-v8a"});
    set_strs(build, "SUPPORTED_32_BIT_ABIS", {});
    set_strs(build, "SUPPORTED_64_BIT_ABIS", {u"arm64-v8a"});
#endif
  }

  VClass* system_properties =
      MakeClass(linker, &all, "Landroid/os/VmSystemProperties;", object, 0,
                kAccPublic | kAccFinal);
  if (system_properties != nullptr) {
    AddIntrinsicMethod(system_properties, "get", {"Ljava/lang/String;"},
                       "Ljava/lang/String;", stat, SystemPropertiesGet);
    AddIntrinsicMethod(system_properties, "get",
                       {"Ljava/lang/String;", "Ljava/lang/String;"},
                       "Ljava/lang/String;", stat, SystemPropertiesGet);
    AddIntrinsicMethod(system_properties, "getInt",
                       {"Ljava/lang/String;", "I"}, "I", stat,
                       SystemPropertiesGetInt);
    AddIntrinsicMethod(system_properties, "getLong",
                       {"Ljava/lang/String;", "J"}, "J", stat,
                       SystemPropertiesGetLong);
    AddIntrinsicMethod(system_properties, "getBoolean",
                       {"Ljava/lang/String;", "Z"}, "Z", stat,
                       SystemPropertiesGetBoolean);
    AddIntrinsicMethod(system_properties, "set",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "V", stat,
                       SystemPropertiesSet);
  }

  VClass* process = MakeClass(linker, &all, "Landroid/os/VmProcess;", object, 0,
                              pub | kAccFinal);
  if (process != nullptr) {
    AddIntrinsicMethod(process, "myPid", {}, "I", stat, ProcessMyPid);
    AddIntrinsicMethod(process, "myTid", {}, "I", stat, ProcessMyTid);
    AddIntrinsicMethod(process, "killProcess", {"I"}, "V", stat, ProcessKillProcess);
    AddIntrinsicMethod(process, "myUid", {}, "I", stat, ProcessMyUid);
    AddIntrinsicMethod(process, "myProcessName", {}, "Ljava/lang/String;", stat,
                       AppGetProcessName);
    AddIntrinsicMethod(process, "currentProcessName", {}, "Ljava/lang/String;", stat,
                       [](VMState& state, VObject*, const Value*, size_t, bool* ok) {
                         *ok = true;
                         Value result{};
                         const std::string& name = state.guest.services.current_process_name;
                         if (!name.empty()) {
                           std::u16string text(name.begin(), name.end());
                           result.ref =
                               reinterpret_cast<ObjHeader*>(state.linker->AllocString(text));
                         }
                         return result;
                       });
    AddIntrinsicMethod(process, "myUserHandle", {}, "Landroid/os/UserHandle;", stat,
                       ProcessMyUserHandle);
    AddIntrinsicMethod(process, "setThreadPriority", {"I"}, "V", stat,
                       ProcessSetThreadPriority);
    AddIntrinsicMethod(process, "setThreadPriority", {"I", "I"}, "V", stat,
                       ProcessSetThreadPriorityForTid);
    AddIntrinsicMethod(process, "getThreadPriority", {"I"}, "I", stat,
                       ProcessGetThreadPriority);
    (void)process;
  }
  VClass* debug = MakeClass(linker, &all, "Landroid/os/VmDebug;", object, 0,
                            pub | kAccFinal);
  if (debug != nullptr) {
    AddIntrinsicMethod(debug, "isDebuggerConnected", {}, "Z", stat, ReturnZeroInt);
    AddIntrinsicMethod(debug, "waitingForDebugger", {}, "Z", stat, ReturnZeroInt);
  }
  VClass* egl_display =
      MakeClass(linker, &all, "Landroid/opengl/EGLDisplay;", object, 8, pub);
  VClass* egl_surface =
      MakeClass(linker, &all, "Landroid/opengl/EGLSurface;", object, 8, pub);
  VClass* egl_context =
      MakeClass(linker, &all, "Landroid/opengl/EGLContext;", object, 8, pub);
  VClass* egl_config =
      MakeClass(linker, &all, "Landroid/opengl/EGLConfig;", object, 8, pub);
  VClass* egl14 = MakeClass(linker, &all, "Landroid/opengl/EGL14;", object, 0, pub);
  if (egl14 != nullptr && egl_display != nullptr && egl_surface != nullptr &&
      egl_context != nullptr && egl_config != nullptr) {
    AddInstanceField(egl_display, kEglNativeField, "J", 0);
    AddInstanceField(egl_surface, kEglNativeField, "J", 0);
    AddInstanceField(egl_context, kEglNativeField, "J", 0);
    AddInstanceField(egl_config, kEglNativeField, "J", 0);
    const struct {
      const char* name;
      int32_t value;
    } constants[] = {
        {"EGL_DEFAULT_DISPLAY", 0},
        {"EGL_RENDERABLE_TYPE", 0x3040},
        {"EGL_OPENGL_ES2_BIT", 4},
        {"EGL_SURFACE_TYPE", 0x3033},
        {"EGL_PBUFFER_BIT", 1},
        {"EGL_WINDOW_BIT", 4},
        {"EGL_PIXMAP_BIT", 2},
        {"EGL_BUFFER_SIZE", 0x3020},
        {"EGL_ALPHA_SIZE", 0x3021},
        {"EGL_BLUE_SIZE", 0x3022},
        {"EGL_GREEN_SIZE", 0x3023},
        {"EGL_RED_SIZE", 0x3024},
        {"EGL_DEPTH_SIZE", 0x3025},
        {"EGL_STENCIL_SIZE", 0x3026},
        {"EGL_CONFIG_CAVEAT", 0x3027},
        {"EGL_CONFIG_ID", 0x3028},
        {"EGL_LEVEL", 0x3029},
        {"EGL_MAX_PBUFFER_HEIGHT", 0x302A},
        {"EGL_MAX_PBUFFER_WIDTH", 0x302B},
        {"EGL_MAX_PBUFFER_PIXELS", 0x302C},
        {"EGL_NATIVE_RENDERABLE", 0x302D},
        {"EGL_NATIVE_VISUAL_ID", 0x302E},
        {"EGL_NATIVE_VISUAL_TYPE", 0x302F},
        {"EGL_PRESERVED_RESOURCES", 0x3030},
        {"EGL_SAMPLES", 0x3031},
        {"EGL_SAMPLE_BUFFERS", 0x3032},
        {"EGL_TRANSPARENT_TYPE", 0x3034},
        {"EGL_TRANSPARENT_BLUE_VALUE", 0x3035},
        {"EGL_TRANSPARENT_GREEN_VALUE", 0x3036},
        {"EGL_TRANSPARENT_RED_VALUE", 0x3037},
        {"EGL_BIND_TO_TEXTURE_RGB", 0x3039},
        {"EGL_BIND_TO_TEXTURE_RGBA", 0x303A},
        {"EGL_MIN_SWAP_INTERVAL", 0x303B},
        {"EGL_MAX_SWAP_INTERVAL", 0x303C},
        {"EGL_LUMINANCE_SIZE", 0x303D},
        {"EGL_COLOR_BUFFER_TYPE", 0x303F},
        {"EGL_RGB_BUFFER", 0x308E},
        {"EGL_LUMINANCE_BUFFER", 0x308F},
        {"EGL_OPENGL_ES3_BIT", 0x0040},
        {"EGL_OPENGL_ES_API", 0x30A0},
        {"EGL_OPENGL_API", 0x30A2},
        {"EGL_SWAP_BEHAVIOR", 0x3093},
        {"EGL_BUFFER_PRESERVED", 0x3094},
        {"EGL_BUFFER_DESTROYED", 0x3095},
        {"EGL_CONFORMANT", 0x3042},
        {"EGL_NO_TEXTURE", 0},
        {"EGL_TEXTURE_2D", 0x305F},
        {"EGL_TEXTURE", 0x305C},
        {"EGL_TEXTURE_RGB", 0x305D},
        {"EGL_TEXTURE_RGBA", 0x305E},
        {"EGL_NONE", 0x3038},
        {"EGL_WIDTH", 0x3057},
        {"EGL_HEIGHT", 0x3056},
        {"EGL_CONTEXT_CLIENT_VERSION", 0x3098},
        {"EGL_SUCCESS", 0x3000},
        {"EGL_NOT_INITIALIZED", 0x3001},
        {"EGL_BAD_ACCESS", 0x3002},
        {"EGL_BAD_ALLOC", 0x3003},
        {"EGL_BAD_ATTRIBUTE", 0x3004},
        {"EGL_BAD_CONFIG", 0x3005},
        {"EGL_BAD_CONTEXT", 0x3006},
        {"EGL_BAD_CURRENT_SURFACE", 0x3007},
        {"EGL_BAD_DISPLAY", 0x3008},
        {"EGL_BAD_MATCH", 0x3009},
        {"EGL_BAD_NATIVE_PIXMAP", 0x300A},
        {"EGL_BAD_NATIVE_WINDOW", 0x300B},
        {"EGL_BAD_PARAMETER", 0x300C},
        {"EGL_BAD_SURFACE", 0x300D},
    };
    for (const auto& item : constants) {
      AddStaticField(egl14, item.name, "I");
      egl14->static_storage.back().i = item.value;
    }
    AddStaticField(egl14, "EGL_NO_DISPLAY", "Landroid/opengl/EGLDisplay;");
    AddStaticField(egl14, "EGL_NO_SURFACE", "Landroid/opengl/EGLSurface;");
    AddStaticField(egl14, "EGL_NO_CONTEXT", "Landroid/opengl/EGLContext;");
    AddIntrinsicMethod(egl14, "eglGetDisplay", {"I"},
                       "Landroid/opengl/EGLDisplay;", stat, EglGetDisplay);
    AddIntrinsicMethod(egl14, "eglInitialize",
                       {"Landroid/opengl/EGLDisplay;", "[I", "I", "[I", "I"},
                       "Z", stat, EglInitialize);
    AddIntrinsicMethod(egl14, "eglChooseConfig",
                       {"Landroid/opengl/EGLDisplay;", "[I", "I",
                        "[Landroid/opengl/EGLConfig;", "I", "I", "[I", "I"},
                       "Z", stat, EglChooseConfig);
    AddIntrinsicMethod(egl14, "eglCreatePbufferSurface",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLConfig;",
                        "[I", "I"},
                       "Landroid/opengl/EGLSurface;", stat, EglCreatePbufferSurface);
    AddIntrinsicMethod(egl14, "eglCreateWindowSurface",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLConfig;",
                        "Ljava/lang/Object;", "[I", "I"},
                       "Landroid/opengl/EGLSurface;", stat, EglCreateWindowSurface);
    AddIntrinsicMethod(egl14, "eglCreateContext",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLConfig;",
                        "Landroid/opengl/EGLContext;", "[I", "I"},
                       "Landroid/opengl/EGLContext;", stat, EglCreateContext);
    AddIntrinsicMethod(egl14, "eglMakeCurrent",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLSurface;",
                        "Landroid/opengl/EGLSurface;", "Landroid/opengl/EGLContext;"},
                       "Z", stat, EglMakeCurrent);
    AddIntrinsicMethod(egl14, "eglDestroyContext",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLContext;"},
                       "Z", stat, EglDestroyContext);
    AddIntrinsicMethod(egl14, "eglDestroySurface",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLSurface;"},
                       "Z", stat, EglDestroySurface);
    AddIntrinsicMethod(egl14, "eglTerminate", {"Landroid/opengl/EGLDisplay;"},
                       "Z", stat, EglTerminate);
    AddIntrinsicMethod(egl14, "eglGetError", {}, "I", stat, EglGetError);
    AddIntrinsicMethod(egl14, "eglReleaseThread", {}, "Z", stat, EglReleaseThread);
    AddIntrinsicMethod(egl14, "eglSwapBuffers",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLSurface;"},
                       "Z", stat, EglSwapBuffers);
  }
  VClass* gles20 = MakeClass(linker, &all, "Landroid/opengl/GLES20;", object, 0, pub);
  if (gles20 != nullptr) {
    const struct {
      const char* name;
      int32_t value;
    } gl_constants[] = {
        {"GL_VENDOR", 0x1F00},
        {"GL_RENDERER", 0x1F01},
        {"GL_VERSION", 0x1F02},
        {"GL_NO_ERROR", 0},
        {"GL_INVALID_ENUM", 0x0500},
        {"GL_INVALID_VALUE", 0x0501},
        {"GL_INVALID_OPERATION", 0x0502},
        {"GL_OUT_OF_MEMORY", 0x0505},
        {"GL_COLOR_BUFFER_BIT", 0x4000},
        {"GL_RGBA", 0x1908},
        {"GL_UNSIGNED_BYTE", 0x1401},
        {"GL_VERTEX_SHADER", 0x8B31},
        {"GL_FRAGMENT_SHADER", 0x8B30},
        {"GL_COMPILE_STATUS", 0x8B81},
        {"GL_LINK_STATUS", 0x8B82},
        {"GL_TRUE", 1},
        {"GL_FALSE", 0},
        {"GL_TEXTURE_2D", 0x0DE1},
        {"GL_TEXTURE0", 0x84C0},
        {"GL_TEXTURE_MIN_FILTER", 0x2801},
        {"GL_TEXTURE_MAG_FILTER", 0x2800},
        {"GL_TEXTURE_WRAP_S", 0x2802},
        {"GL_TEXTURE_WRAP_T", 0x2803},
        {"GL_LINEAR", 0x2601},
        {"GL_NEAREST", 0x2600},
        {"GL_CLAMP_TO_EDGE", 0x812F},
        {"GL_FRAMEBUFFER", 0x8D40},
        {"GL_COLOR_ATTACHMENT0", 0x8CE0},
        {"GL_ARRAY_BUFFER", 0x8892},
        {"GL_STATIC_DRAW", 0x88E4},
        {"GL_DYNAMIC_DRAW", 0x88E8},
        {"GL_STREAM_DRAW", 0x88E0},
        {"GL_TRIANGLES", 0x0004},
        {"GL_TRIANGLE_STRIP", 0x0005},
        {"GL_TRIANGLE_FAN", 0x0006},
        {"GL_FLOAT", 0x1406},
        {"GL_SHORT", 0x1402},
        {"GL_UNSIGNED_SHORT", 0x1403},
        {"GL_UNSIGNED_INT", 0x1405},
        {"GL_RGB", 0x1907},
        {"GL_R8", 0x8229},
        {"GL_RED", 0x1903},
        {"GL_DEPTH_COMPONENT16", 0x81A5},
        {"GL_DEPTH_TEST", 0x0B71},
        {"GL_BLEND", 0x0BE2},
        {"GL_SRC_ALPHA", 0x0302},
        {"GL_ONE_MINUS_SRC_ALPHA", 0x0303},
        {"GL_ONE", 1},
        {"GL_TEXTURE_EXTERNAL_OES", 0x8D65},
        {"GL_TEXTURE_WRAP_S", 0x2802},
        {"GL_UNPACK_ALIGNMENT", 0x0CF5},
        {"GL_PACK_ALIGNMENT", 0x0D05},
        {"GL_MAX_TEXTURE_SIZE", 0x0D33},
        {"GL_VIEWPORT", 0x0BA2},
        {"GL_CURRENT_PROGRAM", 0x8B8D},
    };
    for (const auto& item : gl_constants) {
      AddStaticField(gles20, item.name, "I");
      gles20->static_storage.back().i = item.value;
    }
    AddIntrinsicMethod(gles20, "glGetString", {"I"}, "Ljava/lang/String;", stat,
                       GlesGetString);
    AddIntrinsicMethod(gles20, "glGetError", {}, "I", stat, GlesGetError);
    AddIntrinsicMethod(gles20, "glClearColor", {"F", "F", "F", "F"}, "V", stat,
                       GlesClearColor);
    AddIntrinsicMethod(gles20, "glClear", {"I"}, "V", stat, GlesClear);
    AddIntrinsicMethod(gles20, "glViewport", {"I", "I", "I", "I"}, "V", stat,
                       GlesViewport);
    AddIntrinsicMethod(gles20, "glCreateShader", {"I"}, "I", stat, GlesCreateShader);
    AddIntrinsicMethod(gles20, "glShaderSource", {"I", "Ljava/lang/String;"}, "V", stat,
                       GlesShaderSource);
    AddIntrinsicMethod(gles20, "glCompileShader", {"I"}, "V", stat, GlesCompileShader);
    AddIntrinsicMethod(gles20, "glGetShaderiv", {"I", "I", "[I", "I"}, "V", stat,
                       GlesGetShaderiv);
    AddIntrinsicMethod(gles20, "glCreateProgram", {}, "I", stat, GlesCreateProgram);
    AddIntrinsicMethod(gles20, "glAttachShader", {"I", "I"}, "V", stat, GlesAttachShader);
    AddIntrinsicMethod(gles20, "glLinkProgram", {"I"}, "V", stat, GlesLinkProgram);
    AddIntrinsicMethod(gles20, "glGetProgramiv", {"I", "I", "[I", "I"}, "V", stat,
                       GlesGetProgramiv);
    AddIntrinsicMethod(gles20, "glUseProgram", {"I"}, "V", stat, GlesUseProgram);
    AddIntrinsicMethod(gles20, "glReadPixels",
                       {"I", "I", "I", "I", "I", "I", "Ljava/nio/Buffer;"}, "V", stat,
                       GlesReadPixels);
    AddIntrinsicMethod(gles20, "glGenTextures", {"I", "[I", "I"}, "V", stat,
                       GlesGenTextures);
    AddIntrinsicMethod(gles20, "glDeleteTextures", {"I", "[I", "I"}, "V", stat,
                       GlesDeleteTextures);
    AddIntrinsicMethod(gles20, "glBindTexture", {"I", "I"}, "V", stat,
                       GlesBindTexture);
    AddIntrinsicMethod(gles20, "glActiveTexture", {"I"}, "V", stat,
                       GlesActiveTexture);
    AddIntrinsicMethod(gles20, "glTexParameteri", {"I", "I", "I"}, "V", stat,
                       GlesTexParameteri);
    AddIntrinsicMethod(gles20, "glTexImage2D",
                       {"I", "I", "I", "I", "I", "I", "I", "I",
                        "Ljava/nio/Buffer;"},
                       "V", stat, GlesTexImage2D);
    AddIntrinsicMethod(gles20, "glTexSubImage2D",
                       {"I", "I", "I", "I", "I", "I", "I", "I",
                        "Ljava/nio/Buffer;"},
                       "V", stat, GlesTexSubImage2D);
    AddIntrinsicMethod(gles20, "glGetIntegerv", {"I", "[I", "I"}, "V", stat,
                       GlesGetIntegerv);
    AddIntrinsicMethod(gles20, "glBindFramebuffer", {"I", "I"}, "V", stat,
                       GlesBindFramebuffer);
    AddIntrinsicMethod(gles20, "glFramebufferTexture2D", {"I", "I", "I", "I", "I"},
                       "V", stat, GlesFramebufferTexture2D);
    AddIntrinsicMethod(gles20, "glGetShaderInfoLog", {"I"}, "Ljava/lang/String;",
                       stat, GlesGetShaderInfoLog);
    AddIntrinsicMethod(gles20, "glGetProgramInfoLog", {"I"}, "Ljava/lang/String;",
                       stat, GlesGetProgramInfoLog);
    AddIntrinsicMethod(gles20, "glDeleteShader", {"I"}, "V", stat,
                       GlesDeleteShader);
    AddIntrinsicMethod(gles20, "glDeleteProgram", {"I"}, "V", stat,
                       GlesDeleteProgram);
  }
  // android.system.StructStat / Os / ErrnoException（真实 syscall 投影面）。
  VClass* struct_stat =
      MakeClass(linker, &all, "Landroid/system/StructStat;", object, 112,
                pub | kAccFinal);
  if (struct_stat != nullptr) {
    AddInstanceField(struct_stat, "st_dev", "J", 0);
    AddInstanceField(struct_stat, "st_ino", "J", 8);
    AddInstanceField(struct_stat, "st_mode", "I", 16);
    AddInstanceField(struct_stat, "st_nlink", "J", 24);
    AddInstanceField(struct_stat, "st_uid", "I", 32);
    AddInstanceField(struct_stat, "st_gid", "I", 40);
    AddInstanceField(struct_stat, "st_rdev", "J", 48);
    AddInstanceField(struct_stat, "st_size", "J", 56);
    AddInstanceField(struct_stat, "st_blksize", "J", 64);
    AddInstanceField(struct_stat, "st_blocks", "J", 72);
    AddInstanceField(struct_stat, "st_atime", "J", 80);
    AddInstanceField(struct_stat, "st_mtime", "J", 88);
    AddInstanceField(struct_stat, "st_ctime", "J", 96);
    AddMethodSkeleton(struct_stat, "<init>", {}, "V", ctor);
  }
  VClass* struct_utsname =
      MakeClass(linker, &all, "Landroid/system/StructUtsname;", object, 40,
                pub | kAccFinal);
  if (struct_utsname != nullptr) {
    AddInstanceField(struct_utsname, "sysname", "Ljava/lang/String;", 0);
    AddInstanceField(struct_utsname, "nodename", "Ljava/lang/String;", 8);
    AddInstanceField(struct_utsname, "release", "Ljava/lang/String;", 16);
    AddInstanceField(struct_utsname, "version", "Ljava/lang/String;", 24);
    AddInstanceField(struct_utsname, "machine", "Ljava/lang/String;", 32);
    AddMethodSkeleton(struct_utsname, "<init>", {}, "V", ctor);
  }
  VClass* struct_statvfs =
      MakeClass(linker, &all, "Landroid/system/StructStatVfs;", object, 112,
                pub | kAccFinal);
  if (struct_statvfs != nullptr) {
    AddInstanceField(struct_statvfs, "f_bsize", "J", 0);
    AddInstanceField(struct_statvfs, "f_frsize", "J", 8);
    AddInstanceField(struct_statvfs, "f_blocks", "J", 16);
    AddInstanceField(struct_statvfs, "f_bfree", "J", 24);
    AddInstanceField(struct_statvfs, "f_bavail", "J", 32);
    AddInstanceField(struct_statvfs, "f_files", "J", 40);
    AddInstanceField(struct_statvfs, "f_ffree", "J", 48);
    AddInstanceField(struct_statvfs, "f_favail", "J", 56);
    AddInstanceField(struct_statvfs, "f_fsid", "J", 64);
    AddInstanceField(struct_statvfs, "f_flag", "J", 72);
    AddInstanceField(struct_statvfs, "f_namemax", "J", 80);
    AddMethodSkeleton(struct_statvfs, "<init>", {}, "V", ctor);
  }
  VClass* os_constants =
      MakeClass(linker, &all, "Landroid/system/OsConstants;", object, 0,
                pub | kAccFinal);
  if (os_constants != nullptr) {
    struct OsConstDef { const char* name; int32_t value; };
    static const OsConstDef kOsConsts[] = {
        {"_SC_NPROCESSORS_CONF", 96}, {"_SC_NPROCESSORS_ONLN", 97},
        {"_SC_PAGESIZE", 39}, {"_SC_PAGE_SIZE", 40}, {"_SC_CLK_TCK", 6},
        {"R_OK", 4}, {"W_OK", 2}, {"X_OK", 1},
        {"F_OK", 0}, {"SEEK_SET", 0}, {"SEEK_CUR", 1}, {"SEEK_END", 2},
        {"SIGHUP", 1}, {"SIGINT", 2}, {"SIGQUIT", 3}, {"SIGILL", 4},
        {"SIGTRAP", 5}, {"SIGABRT", 6}, {"SIGBUS", 7}, {"SIGFPE", 8},
        {"SIGKILL", 9}, {"SIGUSR1", 10}, {"SIGSEGV", 11}, {"SIGUSR2", 12},
        {"SIGPIPE", 13}, {"SIGALRM", 14}, {"SIGTERM", 15}, {"SIGSTKFLT", 16}, {"SIGCHLD", 17},
        {"SIGCONT", 18}, {"SIGSTOP", 19}, {"SIGTSTP", 20}, {"SIGTTIN", 21},
        {"SIGTTOU", 22}, {"SIGURG", 23}, {"SIGXCPU", 24}, {"SIGXFSZ", 25},
        {"SIGVTALRM", 26}, {"SIGPROF", 27}, {"SIGWINCH", 28}, {"SIGIO", 29},
        {"SIGPWR", 30}, {"SIGSYS", 31},
        {"EPERM", 1}, {"ENOENT", 2}, {"ESRCH", 3}, {"EINTR", 4}, {"EIO", 5},
        {"ENXIO", 6}, {"E2BIG", 7}, {"ENOEXEC", 8}, {"EBADF", 9},
        {"ECHILD", 10}, {"EAGAIN", 11}, {"ENOMEM", 12}, {"EACCES", 13},
        {"EFAULT", 14}, {"EBUSY", 16}, {"EEXIST", 17}, {"EXDEV", 18},
        {"ENODEV", 19}, {"ENOTDIR", 20}, {"EISDIR", 21}, {"EINVAL", 22},
        {"ENFILE", 23}, {"EMFILE", 24}, {"ENOTTY", 25}, {"ENOSPC", 28},
        {"ESPIPE", 29}, {"EROFS", 30}, {"EPIPE", 32}, {"EDOM", 33},
        {"ERANGE", 34}, {"ENAMETOOLONG", 36}, {"ENOSYS", 38},
        {"ENOTEMPTY", 39}, {"ELOOP", 40}, {"ECONNRESET", 104},
        {"ETIMEDOUT", 110}, {"ECONNREFUSED", 111},
        {"O_RDONLY", 0}, {"O_WRONLY", 1}, {"O_RDWR", 2}, {"O_CREAT", 0100},
        {"O_EXCL", 0200}, {"O_TRUNC", 01000}, {"O_APPEND", 02000},
        {"O_NONBLOCK", 04000}, {"O_CLOEXEC", 02000000},
        {"STDIN_FILENO", 0}, {"STDOUT_FILENO", 1}, {"STDERR_FILENO", 2},
        {"AF_UNSPEC", 0}, {"AF_UNIX", 1}, {"AF_INET", 2}, {"AF_INET6", 10},
        {"SOCK_STREAM", 1}, {"SOCK_DGRAM", 2}, {"SOCK_RAW", 3},
        {"IPPROTO_IP", 0}, {"IPPROTO_ICMP", 1}, {"IPPROTO_TCP", 6},
        {"IPPROTO_UDP", 17}, {"IPPROTO_IPV6", 41}, {"SOL_SOCKET", 1},
        {"SO_REUSEADDR", 2}, {"SO_RCVBUF", 8}, {"SO_SNDBUF", 7},
        {"SO_KEEPALIVE", 9}, {"SO_LINGER", 13}, {"SO_RCVTIMEO", 20},
        {"SO_SNDTIMEO", 21}, {"SHUT_RD", 0}, {"SHUT_WR", 1},
        {"SHUT_RDWR", 2}, {"PROT_NONE", 0}, {"PROT_READ", 1},
        {"PROT_WRITE", 2}, {"PROT_EXEC", 4}, {"MAP_SHARED", 1},
        {"MAP_PRIVATE", 2}, {"MAP_FIXED", 0x10}, {"MAP_ANONYMOUS", 0x20},
        {"WNOHANG", 1}, {"WUNTRACED", 2},
    };
    size_t idx = 0;
    for (const OsConstDef& def : kOsConsts) {
      AddStaticField(os_constants, def.name, "I");
      os_constants->static_storage[idx++].i = def.value;
    }
  }
  VClass* os_cls = MakeClass(linker, &all, "Landroid/system/Os;", object, 0, pub | kAccFinal);
  if (os_cls != nullptr) {
    AddIntrinsicMethod(os_cls, "readlink", {"Ljava/lang/String;"}, "Ljava/lang/String;", stat,
                       OsReadlink);
    AddIntrinsicMethod(os_cls, "lstat", {"Ljava/lang/String;"},
                       "Landroid/system/StructStat;", stat, OsLstat);
    AddIntrinsicMethod(os_cls, "stat", {"Ljava/lang/String;"},
                       "Landroid/system/StructStat;", stat, OsLstat);
    AddIntrinsicMethod(os_cls, "getxattr",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "[B", stat,
                       OsGetxattr);
    AddIntrinsicMethod(os_cls, "access", {"Ljava/lang/String;", "I"}, "Z", stat,
                       OsAccess);
    AddIntrinsicMethod(os_cls, "symlink",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "V", stat,
                       OsSymlink);
    AddIntrinsicMethod(os_cls, "statvfs", {"Ljava/lang/String;"},
                       "Landroid/system/StructStatVfs;", stat, OsStatvfs);
    AddIntrinsicMethod(os_cls, "uname", {}, "Landroid/system/StructUtsname;", stat,
                       OsUname);
    AddIntrinsicMethod(os_cls, "sysconf", {"I"}, "J", stat, OsSysconf);
    AddIntrinsicMethod(os_cls, "getpid", {}, "I", stat, OsMyPid);
    AddIntrinsicMethod(os_cls, "getuid", {}, "I", stat, OsMyUid);
    AddIntrinsicMethod(os_cls, "geteuid", {}, "I", stat, OsMyUid);
    AddIntrinsicMethod(os_cls, "getgid", {}, "I", stat, OsMyGid);
    AddIntrinsicMethod(os_cls, "getegid", {}, "I", stat, OsMyGid);
    AddIntrinsicMethod(os_cls, "gettid", {}, "I", stat, OsMyPid);
    AddIntrinsicMethod(os_cls, "getppid", {}, "I", stat, OsGetPpid);
    AddIntrinsicMethod(os_cls, "lseek",
                       {"Ljava/io/FileDescriptor;", "J", "I"}, "J", stat, OsLseek);
    AddIntrinsicMethod(os_cls, "socket", {"I", "I", "I"},
                       "Ljava/io/FileDescriptor;", stat, OsSocket);
    AddIntrinsicMethod(os_cls, "connect",
                       {"Ljava/io/FileDescriptor;", "Ljava/net/SocketAddress;"},
                       "V", stat, OsConnect);
    AddIntrinsicMethod(os_cls, "close", {"Ljava/io/FileDescriptor;"}, "V", stat,
                       OsClose);
    AddIntrinsicMethod(os_cls, "dup", {"Ljava/io/FileDescriptor;"},
                       "Ljava/io/FileDescriptor;", stat, OsDup);
    AddIntrinsicMethod(os_cls, "chmod", {"Ljava/lang/String;", "I"}, "V", stat,
                       OsChmod);
    AddIntrinsicMethod(os_cls, "setenv",
                       {"Ljava/lang/String;", "Ljava/lang/String;", "Z"}, "V", stat,
                       OsSetenv);
  }
  VClass* errno_ex = MakeClass(linker, &all, "Landroid/system/ErrnoException;",
                               linker->FindClass("Ljava/lang/Exception;"), 48, pub);
  if (errno_ex != nullptr) {
    // Throwable 布局：detailMessage@0 + cause@8 + stackTrace@16 +
    // suppressedExceptions@24（共 32 字节）→ 本类字段从 @32 续排，不能复用
    // 16/24 槽位，否则会覆盖 Throwable.stackTrace/suppressed、printStackTrace 崩溃。
    AddInstanceField(errno_ex, "functionName", "Ljava/lang/String;", 32);
    AddInstanceField(errno_ex, "errno", "I", 40);
    AddIntrinsicMethod(errno_ex, "<init>", {"Ljava/lang/String;", "I"}, "V", ctor,
                       ErrnoExceptionInit);
  }

}

VClass* RegisterViewDomainBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                                  VClass* object, uint32_t ctor, uint32_t prot,
                                  uint32_t pub, uint32_t stat) {

  VClass* view_group = nullptr;
  {
    struct IfaceSig {
      const char* desc;
      const char* method;
      const char* ret;
      std::vector<std::string> params;
    };
    static const IfaceSig kInterfaces[] = {
        {"Landroid/view/Choreographer$FrameCallback;", "doFrame", "V", {"J"}},
        {"Landroid/text/InputFilter;", "filter", "Ljava/lang/CharSequence;",
         {"Ljava/lang/CharSequence;", "I", "I", "Landroid/text/Spanned;", "I", "I"}},
        {"Landroid/graphics/drawable/Animatable;", "start", "V", {}},
        {"Landroid/graphics/drawable/Animatable;", "stop", "V", {}},
        {"Landroid/graphics/drawable/Animatable;", "isRunning", "Z", {}},
        {"Landroid/view/SurfaceHolder$Callback;", "surfaceCreated", "V",
         {"Landroid/view/SurfaceHolder;"}},
        {"Landroid/view/SurfaceHolder$Callback;", "surfaceChanged", "V",
         {"Landroid/view/SurfaceHolder;", "I", "I", "I"}},
        {"Landroid/view/SurfaceHolder$Callback;", "surfaceDestroyed", "V",
         {"Landroid/view/SurfaceHolder;"}},
        {"Landroid/util/Printer;", "println", "V", {"Ljava/lang/String;"}},
        {"Landroid/media/ImageReader$OnImageAvailableListener;", "onImageAvailable", "V",
         {"Landroid/media/ImageReader;"}},
        {"Landroid/media/MediaPlayer$OnInfoListener;", "onInfo", "Z",
         {"Landroid/media/MediaPlayer;", "I", "I"}},
        {"Landroid/widget/Checkable;", "setChecked", "V", {"Z"}},
        {"Landroid/widget/Checkable;", "isChecked", "Z", {}},
        {"Landroid/widget/Checkable;", "toggle", "V", {}},
    };
    std::vector<VClass*> created;
    for (const auto& sig : kInterfaces) {
      VClass* klass = nullptr;
      for (VClass* candidate : created) {
        if (candidate->descriptor == sig.desc) {
          klass = candidate;
          break;
        }
      }
      if (klass == nullptr) {
        klass = MakeClass(linker, &all, sig.desc, object, 0,
                          kAccPublic | kAccInterface | kAccAbstract);
        if (klass != nullptr) created.push_back(klass);
      }
      if (klass != nullptr) {
        AddMethodSkeleton(klass, sig.method, sig.params, sig.ret, pub | kAccAbstract);
      }
    }
  }
  // VmViewHost is owned by runtime-lib Java and bound by
  // BindVmViewHostMethods after LinkClass. C++ must not create this class.
  VClass* view_host = nullptr;
  if (view_host != nullptr) {
    AddIntrinsicMethod(
        view_host, "requestLayout", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) return Value{};
          return ViewRequestLayout(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "invalidate", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) return Value{};
          return ViewInvalidate(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "measureHost", {"Landroid/view/View;", "I", "I"}, "V",
        stat,
        [](VMState&, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 3) {
            SyncHostViewMeasure(
                IntrinsicViewArg(args, n), args[1].i, args[2].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "post",
        {"Landroid/view/View;", "Ljava/lang/Runnable;", "J", "Z"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          Value call[2] = {args[1], args[2]};
          return ViewPost(state, view, call, 2, ok);
        });
    AddIntrinsicMethod(
        view_host, "removeCallbacks",
        {"Landroid/view/View;", "Ljava/lang/Runnable;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewRemoveCallbacks(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "requestFocus",
        {"Landroid/view/View;", "I", "Landroid/graphics/Rect;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          *ok = true;
          Value result{};
          result.i = RequestViewFocus(state, view) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "clearFocus", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) return Value{};
          *ok = true;
          if (IsViewFocused(state, view)) ClearViewFocus(state);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "isFocused", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = IsViewFocused(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "hasWindowFocus", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewHasWindowFocus(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setEnabled", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) SetViewEnabled(state, IntrinsicViewArg(args, n), args[1].i != 0);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "setClickableListener",
        {"Landroid/view/View;", "Landroid/view/View$OnClickListener;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnClickListener(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setLongClickableListener",
        {"Landroid/view/View;", "Landroid/view/View$OnLongClickListener;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnLongClickListener(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setSelected", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            Value value = args[1];
            ViewSetSelected(state, IntrinsicViewArg(args, n), &value, 1, ok);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "isSelected", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = IsViewSelected(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setActivated", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            Value value = args[1];
            ViewSetActivated(state, IntrinsicViewArg(args, n), &value, 1, ok);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "isActivated", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = IsViewActivated(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setRotation", {"Landroid/view/View;", "F"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) SetViewRotation(state, IntrinsicViewArg(args, n), args[1].f);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getRotation", {"Landroid/view/View;"}, "F", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.f = GetViewRotation(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setContentDescription",
        {"Landroid/view/View;", "Ljava/lang/CharSequence;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetContentDescription(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "getContentDescription", {"Landroid/view/View;"},
        "Ljava/lang/CharSequence;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewGetContentDescription(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setFitsSystemWindows", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) SetViewFitsSystemWindows(state, IntrinsicViewArg(args, n), args[1].i != 0);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getFitsSystemWindows", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewFitsSystemWindows(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setOnApplyWindowInsetsListener",
        {"Landroid/view/View;", "Landroid/view/View$OnApplyWindowInsetsListener;"},
        "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnApplyWindowInsetsListener(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "requestApplyInsets", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewRequestApplyInsets(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "getRootWindowInsets", {"Landroid/view/View;"},
        "Landroid/view/WindowInsets;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewGetRootWindowInsets(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setImportantForAccessibility", {"Landroid/view/View;", "I"},
        "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewImportantForAccessibility(state, IntrinsicViewArg(args, n), args[1].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getImportantForAccessibility", {"Landroid/view/View;"}, "I",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewImportantForAccessibility(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setAccessibilityLiveRegion", {"Landroid/view/View;", "I"}, "V",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewAccessibilityLiveRegion(state, IntrinsicViewArg(args, n), args[1].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getAccessibilityLiveRegion", {"Landroid/view/View;"}, "I",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewAccessibilityLiveRegion(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setBackground",
        {"Landroid/view/View;", "Landroid/graphics/drawable/Drawable;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewBackgroundDrawable(state, IntrinsicViewArg(args, n), args[1].ref);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getBackground", {"Landroid/view/View;"},
        "Landroid/graphics/drawable/Drawable;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.ref = GetViewBackgroundDrawable(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setBackgroundResource", {"Landroid/view/View;", "I"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) SetViewBackgroundResource(state, IntrinsicViewArg(args, n), args[1].i);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "dispatchTouchEvent",
        {"Landroid/view/View;", "Landroid/view/MotionEvent;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewDispatchTouchEvent(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "dispatchKeyEvent",
        {"Landroid/view/View;", "Landroid/view/KeyEvent;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewDispatchKeyEvent(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "dispatchGenericMotionEvent",
        {"Landroid/view/View;", "Landroid/view/MotionEvent;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewDispatchGenericMotionEvent(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "startAnimation",
        {"Landroid/view/View;", "Landroid/view/animation/Animation;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetAnimation(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "getAnimation", {"Landroid/view/View;"},
        "Landroid/view/animation/Animation;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewGetAnimation(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "clearAnimation", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewClearAnimation(state, view, args + 1, n - 1, ok);
        });
  }
  VClass* vm_toast =
      MakeClass(linker, &all, "Landroid/widget/VmHostToast;", object, 0, pub | kAccFinal);
  if (vm_toast != nullptr) {
    AddIntrinsicMethod(vm_toast, "show", {"Landroid/widget/Toast;"}, "V", stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return ToastShow(s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref)
                                                  : nullptr,
                                          nullptr, 0, ok);
                       });
  }
  VClass* vm_video_view =
      MakeClass(linker, &all, "Landroid/widget/VmVideoView;", object, 0, pub | kAccFinal);
  if (vm_video_view != nullptr) {
    AddIntrinsicMethod(vm_video_view, "start", {"Landroid/widget/VideoView;"}, "V", stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return VideoViewStart(s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref)
                                                        : nullptr,
                                               nullptr, 0, ok);
                       });
    AddIntrinsicMethod(vm_video_view, "stop", {"Landroid/widget/VideoView;"}, "V", stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return VideoViewStop(s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref)
                                                       : nullptr,
                                              nullptr, 0, ok);
                       });
    AddIntrinsicMethod(vm_video_view, "pause", {"Landroid/widget/VideoView;"}, "V", stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return VideoViewStop(s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref)
                                                       : nullptr,
                                              nullptr, 0, ok);
                       });
    AddIntrinsicMethod(vm_video_view, "seekTo", {"Landroid/widget/VideoView;", "I"}, "V",
                       stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return VideoViewSeekTo(
                             s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref) : nullptr,
                             n > 1 ? a + 1 : nullptr, n > 1 ? 1 : 0, ok);
                       });
  }
  return view_group;
}

void RegisterContentResourcesBuiltins(ClassLinker* linker,
                                      std::vector<VClass*>& all, VClass* object,
                                      uint32_t ctor, uint32_t pub, uint32_t stat) {
  // ---- ContentProvider 签名类型面（ContentValues/Cursor/Uri/ProviderInfo） ----
  // ContentValues 已按 §31.7 POJO→lib 归位（runtime-libs android/content/
  // ContentValues.java 随 runtime.dex 打包；HashMap 数据载体），不再内建。
  //
  // Cursor（AOSP android.database 接口全形骨架：方法面按公开集登记，实现类
  // = dex（MatrixCursor 等 lib/dex 形），无覆写调用按 AbstractMethodError）。
  VClass* cursor = MakeClass(linker, &all, "Landroid/database/Cursor;", object, 0,
                             kAccPublic | kAccInterface | kAccAbstract);
  if (cursor != nullptr) {
    // AOSP android.database.Cursor extends java.io.Closeable（try-with-resources 语义）。
    if (VClass* closeable = linker->FindClass("Ljava/io/Closeable;")) {
      cursor->interfaces.push_back(closeable);
    }
    AddMethodSkeleton(cursor, "close", {}, "V", pub);
    AddMethodSkeleton(cursor, "getCount", {}, "I", pub);
    AddMethodSkeleton(cursor, "getPosition", {}, "I", pub);
    AddMethodSkeleton(cursor, "move", {"I"}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToPosition", {"I"}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToFirst", {}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToLast", {}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToNext", {}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToPrevious", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isFirst", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isLast", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isBeforeFirst", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isAfterLast", {}, "Z", pub);
    AddMethodSkeleton(cursor, "getColumnIndex", {"Ljava/lang/String;"}, "I", pub);
    AddMethodSkeleton(cursor, "getColumnIndexOrThrow", {"Ljava/lang/String;"}, "I", pub);
    AddMethodSkeleton(cursor, "getColumnName", {"I"}, "Ljava/lang/String;", pub);
    AddMethodSkeleton(cursor, "getColumnNames", {}, "[Ljava/lang/String;", pub);
    AddMethodSkeleton(cursor, "getColumnCount", {}, "I", pub);
    AddMethodSkeleton(cursor, "getBlob", {"I"}, "[B", pub);
    AddMethodSkeleton(cursor, "getString", {"I"}, "Ljava/lang/String;", pub);
    AddMethodSkeleton(cursor, "copyStringToBuffer",
                      {"I", "Landroid/database/CharArrayBuffer;"}, "V", pub);
    AddMethodSkeleton(cursor, "getShort", {"I"}, "S", pub);
    AddMethodSkeleton(cursor, "getInt", {"I"}, "I", pub);
    AddMethodSkeleton(cursor, "getLong", {"I"}, "J", pub);
    AddMethodSkeleton(cursor, "getFloat", {"I"}, "F", pub);
    AddMethodSkeleton(cursor, "getDouble", {"I"}, "D", pub);
    AddMethodSkeleton(cursor, "getType", {"I"}, "I", pub);
    AddMethodSkeleton(cursor, "isNull", {"I"}, "Z", pub);
    AddMethodSkeleton(cursor, "deactivate", {}, "V", pub);
    AddMethodSkeleton(cursor, "requery", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isClosed", {}, "Z", pub);
    AddMethodSkeleton(cursor, "registerContentObserver",
                      {"Landroid/database/ContentObserver;"}, "V", pub);
    AddMethodSkeleton(cursor, "unregisterContentObserver",
                      {"Landroid/database/ContentObserver;"}, "V", pub);
    AddMethodSkeleton(cursor, "registerDataSetObserver",
                      {"Landroid/database/DataSetObserver;"}, "V", pub);
    AddMethodSkeleton(cursor, "unregisterDataSetObserver",
                      {"Landroid/database/DataSetObserver;"}, "V", pub);
    AddMethodSkeleton(cursor, "setNotificationUri",
                      {"Landroid/content/ContentResolver;", "Landroid/net/Uri;"}, "V", pub);
    AddMethodSkeleton(cursor, "setNotificationUris",
                      {"Landroid/content/ContentResolver;", "Ljava/util/List;"}, "V", pub);
    AddMethodSkeleton(cursor, "getNotificationUri", {}, "Landroid/net/Uri;", pub);
    AddMethodSkeleton(cursor, "getNotificationUris", {}, "Ljava/util/List;", pub);
    AddMethodSkeleton(cursor, "getWantsAllOnMoveCalls", {}, "Z", pub);
    AddMethodSkeleton(cursor, "setExtras", {"Landroid/os/Bundle;"}, "V", pub);
    AddMethodSkeleton(cursor, "getExtras", {}, "Landroid/os/Bundle;", pub);
    AddMethodSkeleton(cursor, "respond", {"Landroid/os/Bundle;"}, "Landroid/os/Bundle;", pub);
  }
  // ProviderInfo 类链（AOSP android.content.pm 继承链原样）：
  //   PackageItemInfo <- ComponentInfo <- ProviderInfo。
  // 字段按 AOSP 归属分布（offset 全局布局不变，8 字节槽约定）：
  //   PackageItemInfo.name/packageName/metaData + ComponentInfo.processName/
  //   exported/enabled/applicationInfo + ProviderInfo.authority/initOrder/
  //   readPermission/writePermission/multiprocess/grantUriPermissions/
  //   pathPermissions。方法引用声明类（GDTFileProvider 等直指
  //   PackageItemInfo.loadXmlMetaData）经 ResolveMethod 超链 + FindInterfaceImpl
  //   超链双命中。值装配 = 生命周期驱动侧
  // framework/lifecycle_driver.cc AssembleProviderInfo，manifest 值投影源 =
  // apk::ProviderEntry。
  // PackageItemInfo / ComponentInfo / ProviderInfo 已按 AOSP 形态归 runtime-lib
  // （纯 Java 数据类，零 native）：C++ 不再造类，避免同 descriptor 双 owner。
  // 值装配仍由 framework/lifecycle_driver.cc AssembleProviderInfo 负责，
  // 字段按名定位（name/packageName/authority/readPermission/...）。
  // pm 信息族续（ServiceInfo/ActivityInfo/ApplicationInfo/PackageInfo）按既有
  // 分工归 semface（contract/host_jni/runtime_contract.cpp Complete：同 ApplicationInfo 形态
  // 值投影；framework_builtins 不重复登记防双 VClass 换布局红线）。

  // ---- android.content.res / pm.PackageManager（docs 20 章 Resources 面）----
  // Resources（每 APK 资源表；mApkPath/mPackageName = 资源表身份）。
  // getXml/openXmlResourceParser：resId -> AXML 事件流 -> XmlBlock$Parser。
  VClass* resources = MakeClass(linker, &all, "Landroid/content/res/Resources;", object, 32, pub);
  if (resources != nullptr) {
    AddInstanceField(resources, "mApkPath", "Ljava/lang/String;", 0);
    AddInstanceField(resources, "mPackageName", "Ljava/lang/String;", 8);
    AddInstanceField(resources, "mConfiguration", "Landroid/content/res/Configuration;", 16);
    AddIntrinsicMethod(resources, "getConfiguration", {}, "Landroid/content/res/Configuration;",
                       pub, ResGetConfiguration);
    AddIntrinsicMethod(resources, "updateConfiguration",
                       {"Landroid/content/res/Configuration;",
                        "Landroid/util/DisplayMetrics;"},
                       "V", pub, ResUpdateConfiguration);
    AddMethodSkeleton(resources, "<init>", {}, "V", ctor);
    AddIntrinsicMethod(resources, "<init>",
                       {"Landroid/content/res/AssetManager;", "Landroid/util/DisplayMetrics;",
                        "Landroid/content/res/Configuration;"},
                       "V", ctor, ResInitWithConfig);
    AddIntrinsicMethod(resources, "<init>", {"Ljava/lang/ClassLoader;"}, "V", ctor, NoOp);
    // android.content.res.Resources$Theme（内建内嵌类：主题面骨架）
    VClass* theme = MakeClass(linker, &all, "Landroid/content/res/Resources$Theme;", object, 16,
                              kAccPublic);
    if (theme != nullptr) {
      AddInstanceField(theme, "mResources", "Landroid/content/res/Resources;", 0);
      AddInstanceField(theme, "mThemeResId", "I", 8);
      AddIntrinsicMethod(theme, "<init>", {}, "V", ctor, NoOp);
      AddIntrinsicMethod(theme, "setTo", {"Landroid/content/res/Resources$Theme;"}, "V", pub,
                         ThemeSetTo);
      AddIntrinsicMethod(theme, "applyStyle", {"I", "Z"}, "V", pub, ThemeApplyStyle);
      AddIntrinsicMethod(theme, "obtainStyledAttributes", {"I", "[I"},
                         "Landroid/content/res/TypedArray;", pub, ThemeObtainStyled28);
      AddIntrinsicMethod(theme, "obtainStyledAttributes", {"I", "[I", "I", "I"},
                         "Landroid/content/res/TypedArray;", pub, ThemeObtainStyled28);
      AddIntrinsicMethod(theme, "obtainStyledAttributes",
                         {"Landroid/util/AttributeSet;", "[I"}, "Landroid/content/res/TypedArray;",
                         pub, ThemeObtainStyledSet);
      AddIntrinsicMethod(theme, "obtainStyledAttributes",
                         {"Landroid/util/AttributeSet;", "[I", "I", "I"},
                         "Landroid/content/res/TypedArray;", pub, ThemeObtainStyledSet);
      AddIntrinsicMethod(theme, "obtainStyledAttributes", {"[I"},
                         "Landroid/content/res/TypedArray;", pub, ThemeObtainStyledSelf);
      AddIntrinsicMethod(theme, "resolveAttribute", {"I", "Landroid/util/TypedValue;", "Z"}, "Z",
                         pub, ThemeResolveAttribute);
      AddIntrinsicMethod(theme, "getResources", {}, "Landroid/content/res/Resources;", pub,
                         ResGetResourcesSelf);
      AddIntrinsicMethod(theme, "rebase", {}, "V", pub, NoOp);
    }
    AddIntrinsicMethod(resources,
                       "getIdentifier",
                       {"Ljava/lang/String;", "Ljava/lang/String;", "Ljava/lang/String;"},
                       "I", pub, ResGetIdentifier);
    AddIntrinsicMethod(resources, "getXml", {"I"}, "Landroid/content/res/XmlResourceParser;", pub,
                       ResOpenXmlParser);
    // Resources.getLayout(int)：AOSP 返回布局资源的 XmlResourceParser（与
    // getXml 同面；app 直接取布局解析器的调用点必需）。
    AddIntrinsicMethod(resources, "getLayout", {"I"},
                       "Landroid/content/res/XmlResourceParser;", pub, ResOpenXmlParser);
    AddIntrinsicMethod(resources, "openXmlResourceParser", {"I"},
                       "Landroid/content/res/XmlResourceParser;", pub, ResOpenXmlParser);
    // 值面（docs 20 章：arsc string/array 值缝）
    AddIntrinsicMethod(resources, "getString", {"I"}, "Ljava/lang/String;", pub, ResGetString);
    AddIntrinsicMethod(resources, "getText", {"I"}, "Ljava/lang/CharSequence;", pub, ResGetString);
    AddIntrinsicMethod(resources, "getResourcePackageName", {"I"}, "Ljava/lang/String;", pub,
                       ResGetResourcePackageName);
    AddIntrinsicMethod(resources, "getColor", {"I"}, "I", pub, ResGetColor);
    AddIntrinsicMethod(resources, "newTheme", {}, "Landroid/content/res/Resources$Theme;", pub,
                       ResNewTheme);
    // ---- Resources 值面批（常用 getter 组；真实 arsc 值 + 缺省回落）----
    AddIntrinsicMethod(resources, "getDisplayMetrics", {}, "Landroid/util/DisplayMetrics;", pub,
                       ResGetDisplayMetrics);
    AddIntrinsicMethod(resources, "getDimensionPixelSize", {"I"}, "I", pub, ResGetDimensionPx);
    AddIntrinsicMethod(resources, "getDimensionPixelOffset", {"I"}, "I", pub, ResGetDimensionPx);
    AddIntrinsicMethod(resources, "getDimension", {"I"}, "F", pub, ResGetDimension);
    AddIntrinsicMethod(resources, "getFraction", {"I", "I", "I"}, "F", pub, ResGetDimension);
    AddIntrinsicMethod(resources, "getColorStateList", {"I"},
                       "Landroid/content/res/ColorStateList;", pub, ResGetColorStateList);
    AddIntrinsicMethod(resources, "getColorStateList",
                       {"I", "Landroid/content/res/Resources$Theme;"},
                       "Landroid/content/res/ColorStateList;", pub, ResGetColorStateList);
    AddIntrinsicMethod(resources, "getDrawable",
                       {"I", "Landroid/content/res/Resources$Theme;"},
                       "Landroid/graphics/drawable/Drawable;", pub, ResGetDrawable);
    AddIntrinsicMethod(resources, "getDrawableForDensity",
                       {"I", "I", "Landroid/content/res/Resources$Theme;"},
                       "Landroid/graphics/drawable/Drawable;", pub, ResGetDrawable);
    AddIntrinsicMethod(resources, "getDrawableForDensity", {"I", "I"},
                       "Landroid/graphics/drawable/Drawable;", pub, ResGetDrawable);
    AddIntrinsicMethod(resources, "getColor",
                       {"I", "Landroid/content/res/Resources$Theme;"}, "I", pub, ResGetColor);
    AddIntrinsicMethod(resources, "getValue",
                       {"Ljava/lang/String;", "Landroid/util/TypedValue;", "Z"}, "V", pub,
                       ResGetValue);
    AddIntrinsicMethod(resources, "getString", {"I", "[Ljava/lang/Object;"},
                       "Ljava/lang/String;", pub, ResGetStringArgs);
    AddIntrinsicMethod(resources, "getText", {"I", "[Ljava/lang/CharSequence;"},
                       "Ljava/lang/CharSequence;", pub, ResGetStringArgs);
    AddIntrinsicMethod(resources, "getQuantityString", {"I", "I"}, "Ljava/lang/String;", pub,
                       ResGetQuantityString);
    AddIntrinsicMethod(resources, "getQuantityString",
                       {"I", "I", "[Ljava/lang/Object;"}, "Ljava/lang/String;", pub,
                       ResGetQuantityString);
    AddIntrinsicMethod(resources, "getQuantityText", {"I", "I"},
                       "Ljava/lang/CharSequence;", pub, ResGetQuantityString);
    AddIntrinsicMethod(resources, "getBoolean", {"I"}, "Z", pub, ResGetBoolean);
    AddIntrinsicMethod(resources, "getInteger", {"I"}, "I", pub, ResGetInteger);
    AddIntrinsicMethod(resources, "getInteger", {"I", "I"}, "I", pub, ResGetInteger);
    AddIntrinsicMethod(resources, "openRawResource", {"I"}, "Ljava/io/InputStream;", pub,
                       ResOpenRawResource);
    AddIntrinsicMethod(resources, "openRawResource",
                       {"I", "Landroid/util/TypedValue;"}, "Ljava/io/InputStream;", pub,
                       ResOpenRawResource);
    AddIntrinsicMethod(resources, "openRawResourceFd", {"I"},
                       "Landroid/content/res/AssetFileDescriptor;", pub,
                       ResOpenRawResourceFd);
    AddIntrinsicMethod(resources, "openRawResourceFd",
                       {"I", "Landroid/util/TypedValue;"},
                       "Landroid/content/res/AssetFileDescriptor;", pub,
                       ResOpenRawResourceFd);
    AddIntrinsicMethod(resources, "getResourceName", {"I"}, "Ljava/lang/String;", pub,
                       ResResourceName);
    AddIntrinsicMethod(resources, "getResourceEntryName", {"I"}, "Ljava/lang/String;", pub,
                       ResResourceEntryName);
    AddIntrinsicMethod(resources, "getResourceTypeName", {"I"}, "Ljava/lang/String;", pub,
                       ResResourceTypeName);
    AddIntrinsicMethod(resources, "getAssets", {}, "Landroid/content/res/AssetManager;", pub,
                       ResGetAssets);
    AddIntrinsicMethod(resources, "getSystem", {}, "Landroid/content/res/Resources;",
                       pub | kAccStatic, ResGetSystem);
    AddIntrinsicMethod(resources, "getValue",
                       {"I", "Landroid/util/TypedValue;", "Z"}, "V", pub, ResGetValue);
    AddIntrinsicMethod(resources, "getDrawable", {"I"}, "Landroid/graphics/drawable/Drawable;",
                       pub, ResGetDrawable);
    AddIntrinsicMethod(resources, "getValue", {"Ljava/lang/String;", "Landroid/util/TypedValue;", "Z"},
                       "V", pub, ResGetValue);
    AddIntrinsicMethod(resources, "getStringArray", {"I"}, "[Ljava/lang/String;", pub,
                       ResGetStringArray);
    AddIntrinsicMethod(resources, "getTextArray", {"I"}, "[Ljava/lang/CharSequence;", pub,
                       ResGetStringArray);
    AddIntrinsicMethod(resources, "getIntArray", {"I"}, "[I", pub, ResGetIntArray);
  }
  // android.app.IntentService 为 runtime-lib 纯 Java 类（Service 子类）；
// 其上还有 android.appwidget.* 纯 Java 标准类。
// Resources.NotFoundException（AOSP：extends RuntimeException）
  MakeClass(linker, &all, "Landroid/content/res/Resources$NotFoundException;",
            linker->FindClass("Ljava/lang/RuntimeException;"), 16, pub);
  // android.content.pm.PackageManager（AOSP 系统服务桥类；设备/宿主装配单例）。
  // resolveContentProvider/getResourcesForApplication = manifest/资源表查询面
  // （RegisterProviderInfo/AllocResources 落点）；getPackageInfo/getApplicationInfo
  // 等身份面由 semface/宿主测试按需补（方法骨架不预置防重复登记）。
  VClass* pm_cls = MakeClass(linker, &all, "Landroid/content/pm/PackageManager;", object, 0, pub);
  if (pm_cls != nullptr) {
    static const struct { const char* name; int32_t value; } kPmInts[] = {
        {"CERT_INPUT_RAW_X509", 0},
        {"CERT_INPUT_SHA256", 1},
        {"COMPONENT_ENABLED_STATE_DEFAULT", 0},
        {"COMPONENT_ENABLED_STATE_ENABLED", 1},
        {"COMPONENT_ENABLED_STATE_DISABLED", 2},
        {"COMPONENT_ENABLED_STATE_DISABLED_USER", 3},
        {"COMPONENT_ENABLED_STATE_DISABLED_UNTIL_USED", 4},
        {"DONT_KILL_APP", 1},
        {"DELETE_ARCHIVE", 16},
        {"FLAG_PERMISSION_WHITELIST_SYSTEM", 1},
        {"FLAG_PERMISSION_WHITELIST_INSTALLER", 2},
        {"FLAG_PERMISSION_WHITELIST_UPGRADE", 4},
        {"GET_ACTIVITIES", 1},
        {"GET_RECEIVERS", 2},
        {"GET_SERVICES", 4},
        {"GET_PROVIDERS", 8},
        {"GET_INSTRUMENTATION", 16},
        {"GET_INTENT_FILTERS", 32},
        {"GET_RESOLVED_FILTER", 64},
        {"GET_SIGNATURES", 64},
        {"GET_META_DATA", 128},
        {"GET_GIDS", 256},
        {"GET_DISABLED_COMPONENTS", 512},
        {"GET_SHARED_LIBRARY_FILES", 1024},
        {"GET_URI_PERMISSION_PATTERNS", 2048},
        {"GET_PERMISSIONS", 4096},
        {"GET_UNINSTALLED_PACKAGES", 8192},
        {"GET_CONFIGURATIONS", 16384},
        {"GET_DISABLED_UNTIL_USED_COMPONENTS", 32768},
        {"GET_SIGNING_CERTIFICATES", 134217728},
        {"GET_ATTRIBUTIONS", -2147483648},
        {"INSTALL_REASON_UNKNOWN", 0},
        {"INSTALL_REASON_POLICY", 1},
        {"INSTALL_REASON_DEVICE_RESTORE", 2},
        {"INSTALL_REASON_DEVICE_SETUP", 3},
        {"INSTALL_REASON_USER", 4},
        {"INSTALL_SCENARIO_DEFAULT", 0},
        {"INSTALL_SCENARIO_FAST", 1},
        {"INSTALL_SCENARIO_BULK", 2},
        {"INSTALL_SCENARIO_BULK_SECONDARY", 3},
        {"MATCH_DEFAULT_ONLY", 65536},
        {"MATCH_ALL", 131072},
        {"MATCH_DISABLED_COMPONENTS", 512},
        {"MATCH_DISABLED_UNTIL_USED_COMPONENTS", 32768},
        {"MATCH_DIRECT_BOOT_UNAWARE", 262144},
        {"MATCH_DIRECT_BOOT_AWARE", 524288},
        {"MATCH_DIRECT_BOOT_AUTO", 268435456},
        {"MATCH_SYSTEM_ONLY", 1048576},
        {"MATCH_UNINSTALLED_PACKAGES", 8192},
        {"MATCH_APEX", 1073741824},
        {"PERMISSION_DENIED", -1},
        {"PERMISSION_GRANTED", 0},
        {"SIGNATURE_FIRST_NOT_SIGNED", -1},
        {"SIGNATURE_SECOND_NOT_SIGNED", -2},
        {"SIGNATURE_NO_MATCH", -3},
        {"SIGNATURE_UNKNOWN_PACKAGE", -4},
        {"SIGNATURE_MATCH", 0},
        {"SIGNATURE_NEITHER_SIGNED", 1},
        {"SYNCHRONOUS", 2},
        {"VERIFICATION_ALLOW", 1},
    };
    for (const auto& c : kPmInts) {
      AddStaticField(pm_cls, c.name, "I");
      pm_cls->static_storage.back().i = c.value;
    }
    AddMethodSkeleton(pm_cls, "<init>", {}, "V", ctor);
    AddIntrinsicMethod(pm_cls, "resolveContentProvider", {"Ljava/lang/String;", "I"},
                       "Landroid/content/pm/ProviderInfo;", pub, PMResolveContentProvider);
    AddIntrinsicMethod(pm_cls, "getProviderInfo", {"Landroid/content/ComponentName;", "I"},
                       "Landroid/content/pm/ProviderInfo;", pub, PMGetProviderInfo);
    // 身份面 truthful 语义：真实设备只安装当前 guest 包（以及框架包 android）；
    // 其余包名必须抛 NameNotFoundException，供社交 SDK 的已安装检测走缺省分支。
    AddIntrinsicMethod(pm_cls, "getPackageInfo", {"Ljava/lang/String;", "I"},
                       "Landroid/content/pm/PackageInfo;", pub, PMGetPackageInfo);
    AddIntrinsicMethod(pm_cls, "getPackageInfo",
                       {"Ljava/lang/String;",
                        "Landroid/content/pm/PackageManager$PackageInfoFlags;"},
                       "Landroid/content/pm/PackageInfo;", pub, PMGetPackageInfoFlags);
    AddIntrinsicMethod(pm_cls, "getApplicationInfo", {"Ljava/lang/String;", "I"},
                       "Landroid/content/pm/ApplicationInfo;", pub, PMGetApplicationInfo);
    AddIntrinsicMethod(pm_cls, "getApplicationInfo",
                       {"Ljava/lang/String;",
                        "Landroid/content/pm/PackageManager$PackageInfoFlags;"},
                       "Landroid/content/pm/ApplicationInfo;", pub, PMGetApplicationInfoFlags);
    AddIntrinsicMethod(pm_cls, "getApplicationInfo",
                       {"Ljava/lang/String;",
                        "Landroid/content/pm/ApplicationInfoFlags;"},
                       "Landroid/content/pm/ApplicationInfo;", pub, PMGetApplicationInfoFlags);
    AddIntrinsicMethod(pm_cls, "getResourcesForApplication",
                       {"Landroid/content/pm/ApplicationInfo;"},
                       "Landroid/content/res/Resources;", pub, PMGetResourcesForApplication);
    AddIntrinsicMethod(pm_cls, "getXml",
                       {"Ljava/lang/String;", "I", "Landroid/content/pm/ApplicationInfo;"},
                       "Landroid/content/res/XmlResourceParser;", pub, PMGetXml);
    AddIntrinsicMethod(pm_cls, "getText",
                       {"Ljava/lang/String;", "I", "Landroid/content/pm/ApplicationInfo;"},
                       "Ljava/lang/CharSequence;", pub, PMGetText);
    AddIntrinsicMethod(pm_cls, "getPackageUid", {"Ljava/lang/String;", "I"}, "I", pub,
                       PMGetPackageUid);
    AddIntrinsicMethod(pm_cls, "getPackageUid",
                       {"Ljava/lang/String;",
                        "Landroid/content/pm/PackageManager$PackageInfoFlags;"},
                       "I", pub, PMGetPackageUidFlags);
    AddIntrinsicMethod(pm_cls, "hasSystemFeature", {"Ljava/lang/String;"}, "Z", pub,
                       VmHostFeaturesHas);
    AddIntrinsicMethod(pm_cls, "hasSystemFeature", {"Ljava/lang/String;", "I"}, "Z", pub,
                       VmHostFeaturesHas);
    // 组件启用态面（AOSP PMS；VM 无 PackageManager 写入面——默认态/空转）
    AddIntrinsicMethod(pm_cls, "getComponentEnabledSetting",
                       {"Landroid/content/ComponentName;"}, "I", pub, ReturnZeroInt);
    AddIntrinsicMethod(pm_cls, "setComponentEnabledSetting",
                       {"Landroid/content/ComponentName;", "I", "I"}, "V", pub, NoOp);
    AddIntrinsicMethod(pm_cls, "getApplicationEnabledSetting", {"Ljava/lang/String;"}, "I", pub,
                       ReturnZeroInt);
    AddIntrinsicMethod(pm_cls, "setApplicationEnabledSetting",
                       {"Ljava/lang/String;", "I", "I"}, "V", pub, NoOp);
  }
  // ActivityInfo 同样按 AOSP 形态归 runtime-lib（纯 Java 数据类）：字段与
  // SCREEN_ORIENTATION_* 常量都在 lib 声明，C++ 不再造类（防同 descriptor 双 owner
  // 以及父类布局冲突——它的父类 ComponentInfo 已归 lib）。

  // com.nestvm.runtime.Host：宿主桥接值面（telephony.* 等系统服务真值快照；
  // 宿主 Java 经 nativeSetHostValues 推入）。lib 同名源仅为 Java 可见入口。
  VClass* host_bridge =
      MakeClass(linker, &all, "Lcom/nestvm/runtime/Host;", object, 0, pub | kAccFinal);
  if (host_bridge != nullptr) {
    AddIntrinsicMethod(host_bridge, "get", {"Ljava/lang/String;"}, "Ljava/lang/String;", stat,
                       HostGet);
  }
  VClass* vm_block_cache = MakeClass(
      linker, &all, "Lcom/nestvm/runtime/VmBlockCache;", object, 0, pub | kAccFinal);
  if (vm_block_cache != nullptr) {
    AddIntrinsicMethod(vm_block_cache, "setEnabled", {"Z"}, "V", stat,
                       VmBlockCacheSetEnabled);
    AddIntrinsicMethod(vm_block_cache, "isEnabled", {}, "Z", stat,
                       VmBlockCacheIsEnabled);
    AddIntrinsicMethod(vm_block_cache, "executions", {}, "J", stat,
                       VmBlockCacheExecutions);
  }
  VClass* vm_jit =
      MakeClass(linker, &all, "Lcom/nestvm/runtime/VmJit;", object, 0, pub | kAccFinal);
  if (vm_jit != nullptr) {
    AddIntrinsicMethod(vm_jit, "setEnabled", {"Z"}, "V", stat, VmJitSetEnabled);
    AddIntrinsicMethod(vm_jit, "isEnabled", {}, "Z", stat, VmJitIsEnabled);
    AddIntrinsicMethod(vm_jit, "executions", {}, "J", stat, VmJitExecutions);
    AddIntrinsicMethod(vm_jit, "instructions", {}, "J", stat, VmJitInstructions);
    AddIntrinsicMethod(vm_jit, "fallbacks", {}, "J", stat, VmJitFallbacks);
    AddIntrinsicMethod(vm_jit, "boundaries", {}, "J", stat, VmJitBoundaries);
    AddIntrinsicMethod(vm_jit, "blocks", {}, "J", stat, VmJitBlocks);
    AddIntrinsicMethod(vm_jit, "lastUnsupportedPc", {}, "J", stat,
                       VmJitLastUnsupportedPc);
    AddIntrinsicMethod(vm_jit, "lastUnsupportedInstruction", {}, "I", stat,
                       VmJitLastUnsupportedInstruction);
  }

  VClass* skia_path =
      MakeClass(linker, &all, "Landroid/graphics/VmHostSkiaPath;",
                object, 0, pub | kAccFinal);
  if (skia_path != nullptr) {
    AddIntrinsicMethod(
        skia_path, "op", {"[F", "I", "[F", "I", "I"}, "[F", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          if (n < 5 || args[0].ref == nullptr || args[2].ref == nullptr) return result;
          auto read_floats = [](VArray* array) {
            std::vector<float> values;
            if (array == nullptr) return values;
            values.resize(static_cast<size_t>(std::max(0, array->length)));
            for (int32_t i = 0; i < array->length; i++) {
              uint32_t bits = static_cast<uint32_t>(array->load_raw(i));
              float value = 0.0f;
              std::memcpy(&value, &bits, sizeof(value));
              values[static_cast<size_t>(i)] = value;
            }
            return values;
          };
          std::vector<float> path_a =
              read_floats(reinterpret_cast<VArray*>(args[0].ref));
          std::vector<float> path_b =
              read_floats(reinterpret_cast<VArray*>(args[2].ref));
          std::vector<float> encoded;
          if (!RequestSkiaPathBoolean(path_a, args[1].i, path_b, args[3].i,
                                      args[4].i, &encoded)) {
            return result;
          }
          VClass* array_class =
              state.linker->FindArrayClass(state.linker->PrimitiveClass('F'));
          VArray* array =
              state.linker->AllocArray(array_class, static_cast<int32_t>(encoded.size()));
          if (array == nullptr) return result;
          for (size_t i = 0; i < encoded.size(); i++) {
            uint32_t bits = 0;
            std::memcpy(&bits, &encoded[i], sizeof(bits));
            array->store_raw(static_cast<int32_t>(i), bits);
          }
          result.ref = reinterpret_cast<ObjHeader*>(array);
          return result;
        });
  }

  // android.view.LayoutInflater$Factory / $Factory2（AOSP 接口面）：androidx 的
  // FragmentLayoutInflaterFactory 等实现类需要 implements 它们。android.view.*
  // 不回落宿主（REV-1.13），因此必须由内建显式供给，否则链接期报
  // "interface not found"（实测：activity.create 卡死点）。
  VClass* lf_factory = MakeClass(linker, &all, "Landroid/view/LayoutInflater$Factory;",
                                 object, 0, kAccPublic | kAccInterface | kAccAbstract);
  if (lf_factory != nullptr) {
    AddMethodSkeleton(lf_factory, "onCreateView",
                      {"Ljava/lang/String;", "Landroid/content/Context;",
                       "Landroid/util/AttributeSet;"},
                      "Landroid/view/View;", pub);
  }
  VClass* lf_factory2 = MakeClass(linker, &all, "Landroid/view/LayoutInflater$Factory2;",
                                  lf_factory != nullptr ? lf_factory : object, 0,
                                  kAccPublic | kAccInterface | kAccAbstract);
  if (lf_factory2 != nullptr) {
    AddMethodSkeleton(lf_factory2, "onCreateView",
                      {"Landroid/view/View;", "Ljava/lang/String;", "Landroid/content/Context;",
                       "Landroid/util/AttributeSet;"},
                      "Landroid/view/View;", pub);
  }

  // android.view.VmLayoutHost：lib VmLayoutInflater 的平台钩子（资源布局引擎
  // core/framework_inflate.cc 入口；类先于 lib 定义，静态面 intrinsic）。
  VClass* vm_layout_host =
      MakeClass(linker, &all, "Landroid/view/VmLayoutHost;", object, 0, pub);
  if (vm_layout_host != nullptr) {
    AddIntrinsicMethod(vm_layout_host, "inflate",
                       {"Landroid/view/LayoutInflater;", "I", "Landroid/view/ViewGroup;", "Z"},
                       "Landroid/view/View;", stat, VmLayoutHostInflate);
    // Dialog 窗口面：内容树登记为 VM 窗口根（快照叠加导出；Dialog 对象不出 guest）。
    AddIntrinsicMethod(
        vm_layout_host, "showDialog",
        {"Ljava/lang/Object;", "Landroid/view/View;", "I", "I", "I", "F", "Z"}, "V", stat,
        VmDialogShow);
    AddIntrinsicMethod(vm_layout_host, "dismissDialog", {"Ljava/lang/Object;"}, "V", stat,
                       VmDialogDismiss);
    // 窗口类弹层：PopupMenu（宿主真弹层菜单）/ PopupWindow（叠加浮层卡片）。
    AddIntrinsicMethod(vm_layout_host, "showPopupMenu",
                       {"Ljava/lang/Object;", "Landroid/view/View;", "[Ljava/lang/String;"},
                       "V", stat, VmPopupShowMenu);
    AddIntrinsicMethod(vm_layout_host, "dismissPopupMenu", {"Ljava/lang/Object;"}, "V", stat,
                       VmPopupDismissMenu);
    AddIntrinsicMethod(vm_layout_host, "showPopupWindow",
                       {"Ljava/lang/Object;", "Landroid/view/View;", "I", "I", "I", "I"}, "V",
                       stat, VmPopupShowWindow);
    AddIntrinsicMethod(vm_layout_host, "dismissPopupWindow", {"Ljava/lang/Object;"}, "V", stat,
                       VmPopupDismissWindow);
  }

  // android.content.res.VmAssets：lib AssetManager.open 的资产读取钩子
  // （assets/<name> -> APK zip 原始字节；查无返回 null）。
  VClass* vm_assets =
      MakeClass(linker, &all, "Landroid/content/res/VmAssets;", object, 0, pub);
  if (vm_assets != nullptr) {
    AddIntrinsicMethod(vm_assets, "open", {"Ljava/lang/String;"}, "[B", stat, VmAssetsOpen);
    AddIntrinsicMethod(vm_assets, "openInApk",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "[B", stat,
                       VmAssetsOpenInApk);
    AddIntrinsicMethod(vm_assets, "list", {"Ljava/lang/String;"}, "[Ljava/lang/String;", stat,
                       VmAssetsList);
    AddIntrinsicMethod(vm_assets, "listInApk",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "[Ljava/lang/String;", stat,
                       VmAssetsListInApk);
    AddIntrinsicMethod(vm_assets, "openFd", {"Ljava/lang/String;"}, "[J", stat, VmAssetsOpenFd);
  }

  // java.security.VmDigest：lib sun.security.provider 摘要 SPI 的原生桥
  // （启动期 JarVerifier 全 APK 摘要校验热点；AOSP 口径 MessageDigest 由
  // native Conscrypt/BoringSSL 承接，这里由 libnestvm C++ 摘要实现承接）。
  VClass* vm_digest = MakeClass(linker, &all, "Ljava/security/VmDigest;", object, 0, pub);
  if (vm_digest != nullptr) {
    AddIntrinsicMethod(vm_digest, "create", {"Ljava/lang/String;"}, "J", stat, VmDigestCreate);
    AddIntrinsicMethod(vm_digest, "update", {"J", "[B", "I", "I"}, "V", stat, VmDigestUpdate);
    AddIntrinsicMethod(vm_digest, "digest", {"J"}, "[B", stat, VmDigestDigest);
    AddIntrinsicMethod(vm_digest, "reset", {"J"}, "V", stat, VmDigestReset);
    AddIntrinsicMethod(vm_digest, "close", {"J"}, "V", stat, VmDigestClose);
  }

  // java.lang.VmSerialization：Java 对象反序列化“序列化构造器”的 VM 接缝
  // （ObjectStreamClass.getSerializableConstructor → ReflectionFactory
  // .newConstructorForSerialization 语义：分配实例 + 仅调首个非 Serializable
  // 超类无参构造器）。
  Value VmNewSerializationConstructor(VMState& state, VObject* self,
                                      const Value* args, size_t n, bool* ok);
  VClass* vm_ser =
      MakeClass(linker, &all, "Ljava/lang/VmSerialization;", object, 0, pub);
  if (vm_ser != nullptr) {
    AddIntrinsicMethod(vm_ser, "newSerializationConstructor",
                       {"Ljava/lang/Class;"}, "Ljava/lang/reflect/Constructor;",
                       stat, VmNewSerializationConstructor);
  }

  // java.util.VmLinkedList：lib LinkedList 节点遍历原生桥（启动期 app 模块
  // 追踪按 index 反复取节点，解释器下是 O(n²) 调用开销热点）。
  // android.graphics.VmHostFonts：runtime-lib 字体基础类的宿主字体桥
  // （真 Typeface 创建 + 文本度量；AOSP：字体解析与 shaping 在平台 native）。
  VClass* vm_fonts =
      MakeClass(linker, &all, "Landroid/graphics/VmHostFonts;", object, 0, pub);
  if (vm_fonts != nullptr) {
    AddIntrinsicMethod(vm_fonts, "available", {}, "Z", stat, VmHostFontsAvailable);
    AddIntrinsicMethod(vm_fonts, "createFromFamily", {"Ljava/lang/String;", "I"}, "J", stat,
                       VmHostFontsCreateFromFamily);
    AddIntrinsicMethod(vm_fonts, "createFromFile", {"Ljava/lang/String;", "I"}, "J", stat,
                       VmHostFontsCreateFromFile);
    AddIntrinsicMethod(vm_fonts, "materializeAssetFont", {"Ljava/lang/String;"},
                       "Ljava/lang/String;", stat, VmHostFontsMaterializeAssetFont);
    AddIntrinsicMethod(vm_fonts, "restyle", {"J", "I"}, "J", stat, VmHostFontsRestyle);
    AddIntrinsicMethod(vm_fonts, "createFromResource", {"I", "I"}, "J", stat,
                       VmHostFontsCreateFromResource);
    AddIntrinsicMethod(vm_fonts, "measureText", {"J", "Ljava/lang/String;", "F"}, "F", stat,
                       VmHostFontsMeasureText);
    AddIntrinsicMethod(vm_fonts, "fontMetrics", {"J", "F", "[I"}, "Z", stat,
                       VmHostFontsFontMetrics);
  }

  VClass* vm_linked_list =
      MakeClass(linker, &all, "Ljava/util/VmLinkedList;", object, 0, pub);
  if (vm_linked_list != nullptr) {
    AddIntrinsicMethod(vm_linked_list, "get",
                       {"Ljava/util/LinkedList;", "I"}, "Ljava/lang/Object;", stat,
                       VmLinkedListGet);
    AddIntrinsicMethod(vm_linked_list, "node",
                       {"Ljava/util/LinkedList;", "I"}, "Ljava/lang/Object;", stat,
                       VmLinkedListNode);
  }

  // android.hardware.VmHostAudio：guest AudioTrack PCM -> 宿主 AAudio 输出流。
  VClass* vm_audio =
      MakeClass(linker, &all, "Landroid/hardware/VmHostAudio;", object, 0, pub);
  if (vm_audio != nullptr) {
    AddIntrinsicMethod(vm_audio, "open", {"I", "I", "I", "I"}, "I", stat, VmHostAudioOpen);
    AddIntrinsicMethod(vm_audio, "write", {"I", "[B", "I", "I", "I"}, "I", stat,
                       VmHostAudioWrite);
    AddIntrinsicMethod(vm_audio, "play", {"I"}, "V", stat, VmHostAudioPlay);
    AddIntrinsicMethod(vm_audio, "pause", {"I"}, "V", stat, VmHostAudioPause);
    AddIntrinsicMethod(vm_audio, "stop", {"I"}, "V", stat, VmHostAudioStop);
    AddIntrinsicMethod(vm_audio, "flush", {"I"}, "V", stat, VmHostAudioFlush);
    AddIntrinsicMethod(vm_audio, "release", {"I"}, "V", stat, VmHostAudioRelease);
    AddIntrinsicMethod(vm_audio, "setVolume", {"I", "F"}, "V", stat, VmHostAudioSetVolume);
  }

  // android.hardware.VmHostSensors：runtime-lib SensorManager 的宿主桥
  // （list() 描述表、pollEvent([F[J)I 事件轮询；宿主 SensorBridge.java 推送）。
  VClass* vm_sensors =
      MakeClass(linker, &all, "Landroid/hardware/VmHostSensors;", object, 0, pub);
  if (vm_sensors != nullptr) {
    AddIntrinsicMethod(vm_sensors, "list", {}, "Ljava/lang/String;", stat, VmHostSensorsList);
    AddIntrinsicMethod(vm_sensors, "pollEvent", {"[F", "[J"}, "I", stat, VmHostSensorsPoll);
  }

  // android.app.VmHostNotifications：runtime-lib NotificationManager 的宿主桥
  // （请求入队列 -> 宿主 NotificationBridge.java 真通知下发）。
  VClass* vm_notifications =
      MakeClass(linker, &all, "Landroid/app/VmHostNotifications;", object, 0, pub);
  if (vm_notifications != nullptr) {
    AddIntrinsicMethod(vm_notifications, "post",
                       {"I", "Ljava/lang/String;", "Ljava/lang/String;", "Ljava/lang/String;",
                        "Ljava/lang/String;", "I", "I"},
                       "V", stat, VmHostNotificationsPost);
    AddIntrinsicMethod(vm_notifications, "cancel", {"I", "Ljava/lang/String;"}, "V", stat,
                       VmHostNotificationsCancel);
    AddIntrinsicMethod(vm_notifications, "cancelAll", {}, "V", stat, VmHostNotificationsCancelAll);
    AddIntrinsicMethod(vm_notifications, "createChannel",
                       {"Ljava/lang/String;", "Ljava/lang/String;", "I"}, "V", stat,
                       VmHostNotificationsCreateChannel);
    AddIntrinsicMethod(vm_notifications, "deleteChannel", {"Ljava/lang/String;"}, "V", stat,
                       VmHostNotificationsDeleteChannel);
  }
  // PackageManager.NameNotFoundException 由 runtime-lib 的
  // android/content/pm/PackageManager.java 提供（继承 Exception，布局与
  // Throwable 一致）。不要在此用 MakeClass 覆盖：那会按 16 字节重算
  // object_size，导致 detailMessage 等 Throwable 字段越界，guest 一旦
  // printStackTrace 就会读到垃圾指针而崩溃。
  // android.net.Uri / Uri$Builder 已归位 lib（android/net/Uri.java：纯字符串
  // 解析/构造逻辑，无 VM 布局/native 需求——§31.7 C 档）。

  // ---- android.content.ContentResolver（§31.7 B 档：CRUD 路由钩子；
  //      authority -> provider 实例分发，AOSP ContentService 语义面）----
  VClass* cr_cls = MakeClass(linker, &all, "Landroid/content/ContentResolver;", object, 0,
                             kAccPublic | kAccAbstract);
  if (cr_cls != nullptr) {
    AddMethodSkeleton(cr_cls, "<init>", {"Landroid/content/Context;"}, "V", ctor);
    // CRUD 路由（query/insert/update/delete/getType -> provider 实例方法）
    AddIntrinsicMethod(cr_cls, "query",
                       {"Landroid/net/Uri;", "[Ljava/lang/String;", "Ljava/lang/String;",
                        "[Ljava/lang/String;", "Ljava/lang/String;"},
                       "Landroid/database/Cursor;", pub, CRQuery);
    AddIntrinsicMethod(cr_cls, "query",
                       {"Landroid/net/Uri;", "[Ljava/lang/String;", "Ljava/lang/String;",
                        "[Ljava/lang/String;", "Ljava/lang/String;",
                        "Landroid/os/CancellationSignal;"},
                       "Landroid/database/Cursor;", pub, CRQuerySignal);
    AddIntrinsicMethod(cr_cls, "query",
                       {"Landroid/net/Uri;", "[Ljava/lang/String;", "Landroid/os/Bundle;",
                        "Landroid/os/CancellationSignal;"},
                       "Landroid/database/Cursor;", pub, CRQueryBundle);
    AddIntrinsicMethod(cr_cls, "insert", {"Landroid/net/Uri;", "Landroid/content/ContentValues;"},
                       "Landroid/net/Uri;", pub, CRInsert);
    AddIntrinsicMethod(cr_cls, "insert",
                       {"Landroid/net/Uri;", "Landroid/content/ContentValues;", "Landroid/os/Bundle;"},
                       "Landroid/net/Uri;", pub, CRInsertExtras);
    AddIntrinsicMethod(cr_cls, "update",
                       {"Landroid/net/Uri;", "Landroid/content/ContentValues;", "Ljava/lang/String;",
                        "[Ljava/lang/String;"},
                       "I", pub, CRUpdate);
    AddIntrinsicMethod(cr_cls, "update",
                       {"Landroid/net/Uri;", "Landroid/content/ContentValues;", "Landroid/os/Bundle;"},
                       "I", pub, CRUpdateExtras);
    AddIntrinsicMethod(cr_cls, "delete", {"Landroid/net/Uri;", "Ljava/lang/String;",
                                          "[Ljava/lang/String;"},
                       "I", pub, CRDelete);
    AddIntrinsicMethod(cr_cls, "delete", {"Landroid/net/Uri;", "Landroid/os/Bundle;"}, "I", pub,
                       CRDeleteExtras);
    AddIntrinsicMethod(cr_cls, "getType", {"Landroid/net/Uri;"}, "Ljava/lang/String;", pub,
                       CRGetType);
    AddIntrinsicMethod(cr_cls, "bulkInsert", {"Landroid/net/Uri;", "[Landroid/content/ContentValues;"},
                       "I", pub, CRBulkInsert);
    AddIntrinsicMethod(cr_cls, "call",
                       {"Landroid/net/Uri;", "Ljava/lang/String;", "Ljava/lang/String;",
                        "Landroid/os/Bundle;"},
                       "Landroid/os/Bundle;", pub, CRCallUri);
    AddIntrinsicMethod(cr_cls, "call",
                       {"Ljava/lang/String;", "Ljava/lang/String;", "Ljava/lang/String;",
                        "Landroid/os/Bundle;"},
                       "Landroid/os/Bundle;", pub, CRCallAuth);
    // 观察者/通知面：无变更泵语义 = 登记空操作（AOSP 无监听者时的同效口径）
    AddIntrinsicMethod(cr_cls, "notifyChange",
                       {"Landroid/net/Uri;", "Landroid/database/ContentObserver;"}, "V", pub, NoOp);
    AddIntrinsicMethod(cr_cls, "notifyChange",
                       {"Landroid/net/Uri;", "Landroid/database/ContentObserver;", "Z"}, "V", pub,
                       NoOp);
    AddIntrinsicMethod(cr_cls, "notifyChange",
                       {"Landroid/net/Uri;", "Landroid/database/ContentObserver;", "I"}, "V", pub,
                       NoOp);
    AddIntrinsicMethod(cr_cls, "notifyChange",
                       {"Ljava/util/Collection;", "Landroid/database/ContentObserver;", "I"}, "V",
                       pub, NoOp);
    AddIntrinsicMethod(cr_cls, "registerContentObserver",
                       {"Landroid/net/Uri;", "Z", "Landroid/database/ContentObserver;"}, "V", pub,
                       NoOp);
    AddIntrinsicMethod(cr_cls, "unregisterContentObserver",
                       {"Landroid/database/ContentObserver;"}, "V", pub, NoOp);
    AddIntrinsicMethod(cr_cls, "getStreamTypes", {"Landroid/net/Uri;", "Ljava/lang/String;"},
                       "[Ljava/lang/String;", pub, ReturnNull);
    // Client 包装面后置（AOSP acquire*Client 无主返回 null 同值口径）
    AddIntrinsicMethod(cr_cls, "acquireContentProviderClient", {"Landroid/net/Uri;"},
                       "Landroid/content/ContentProviderClient;", pub, ReturnNull);
    AddIntrinsicMethod(cr_cls, "acquireUnstableContentProviderClient", {"Landroid/net/Uri;"},
                       "Landroid/content/ContentProviderClient;", pub, ReturnNull);
    // fd/流面 + 事务面：方法骨架（解析可达；调用 = AbstractMethodError 显式缺口）
    AddMethodSkeleton(cr_cls, "openInputStream", {"Landroid/net/Uri;"}, "Ljava/io/InputStream;",
                      pub);
    AddMethodSkeleton(cr_cls, "openOutputStream", {"Landroid/net/Uri;"}, "Ljava/io/OutputStream;",
                      pub);
    AddMethodSkeleton(cr_cls, "openOutputStream", {"Landroid/net/Uri;", "Ljava/lang/String;"},
                      "Ljava/io/OutputStream;", pub);
    AddMethodSkeleton(cr_cls, "openFileDescriptor", {"Landroid/net/Uri;", "Ljava/lang/String;"},
                      "Landroid/os/ParcelFileDescriptor;", pub);
    AddMethodSkeleton(cr_cls, "openFileDescriptor",
                      {"Landroid/net/Uri;", "Ljava/lang/String;", "Landroid/os/CancellationSignal;"},
                      "Landroid/os/ParcelFileDescriptor;", pub);
    AddIntrinsicMethod(cr_cls, "openAssetFileDescriptor",
                       {"Landroid/net/Uri;", "Ljava/lang/String;"},
                       "Landroid/content/res/AssetFileDescriptor;", pub,
                       CROpenAssetFileDescriptor);
    AddMethodSkeleton(cr_cls, "openTypedAssetFileDescriptor",
                      {"Landroid/net/Uri;", "Ljava/lang/String;", "Landroid/os/Bundle;"},
                      "Landroid/content/res/AssetFileDescriptor;", pub);
    AddMethodSkeleton(cr_cls, "openTypedAssetFile",
                      {"Landroid/net/Uri;", "Ljava/lang/String;", "Landroid/os/Bundle;",
                       "Landroid/os/CancellationSignal;"},
                      "Landroid/content/res/AssetFileDescriptor;", pub);
    AddMethodSkeleton(cr_cls, "applyBatch", {"Ljava/lang/String;", "Ljava/util/ArrayList;"},
                      "[Landroid/content/ContentProviderResult;", pub);
    AddMethodSkeleton(cr_cls, "getPersistedUriPermissions", {}, "Ljava/util/List;", pub);
    AddMethodSkeleton(cr_cls, "getOutgoingPersistedUriPermissions", {}, "Ljava/util/List;", pub);
    AddMethodSkeleton(cr_cls, "loadThumbnail",
                      {"Landroid/net/Uri;", "Landroid/util/Size;", "Landroid/os/CancellationSignal;"},
                      "Landroid/graphics/Bitmap;", pub);
  }

}

VClass* RegisterApplicationBuiltins(ClassLinker* linker,
                                    std::vector<VClass*>& all, VClass* object,
                                    uint32_t ctor, uint32_t prot, uint32_t pub,
                                    uint32_t stat) {
  // ---- android.content.Context（骨架；mPackageName/mApplicationContext） ----
  VClass* ctx = MakeClass(linker, &all, "Landroid/content/Context;", object, 16,
                          kAccPublic | kAccAbstract);
  if (ctx != nullptr) {
    // 平台 API 常量面：runtime-lib 的 android.content.Context 被 C++ 内建骨架子类
    // 覆盖，但常量字段由 Java 类提供；JNI/反射按字段名查找（如 WIFI_SERVICE）时必须
    // 在内建类上同样存在。与 runtime-lib Context.java 常量表保持一致。
    {
      static const struct { const char* name; const char* value; } kCtxStrings[] = {
          {"ACCESSIBILITY_SERVICE", "accessibility"},
          {"ACCOUNT_SERVICE", "account"},
          {"ACTIVITY_SERVICE", "activity"},
          {"ADVANCED_PROTECTION_SERVICE", "advanced_protection"},
          {"ALARM_SERVICE", "alarm"},
          {"APPWIDGET_SERVICE", "appwidget"},
          {"APP_FUNCTION_SERVICE", "app_function"},
          {"APP_OPS_SERVICE", "appops"},
          {"APP_SEARCH_SERVICE", "app_search"},
          {"AUDIO_SERVICE", "audio"},
          {"AUTOFILL_SERVICE", "autofill"},
          {"BATTERY_SERVICE", "batterymanager"},
          {"BIOMETRIC_SERVICE", "biometric"},
          {"BLOB_STORE_SERVICE", "blob_store"},
          {"BLUETOOTH_SERVICE", "bluetooth"},
          {"BUGREPORT_SERVICE", "bugreport"},
          {"CAMERA_SERVICE", "camera"},
          {"CAPTIONING_SERVICE", "captioning"},
          {"CARRIER_CONFIG_SERVICE", "carrier_config"},
          {"CHOOSER_SERVICE", "chooser"},
          {"CLIPBOARD_SERVICE", "clipboard"},
          {"COMPANION_DEVICE_SERVICE", "companiondevice"},
          {"CONNECTIVITY_DIAGNOSTICS_SERVICE", "connectivity_diagnostics"},
          {"CONNECTIVITY_SERVICE", "connectivity"},
          {"CONSUMER_IR_SERVICE", "consumer_ir"},
          {"CONTACT_KEYS_SERVICE", "contact_keys"},
          {"CREDENTIAL_SERVICE", "credential"},
          {"CROSS_PROFILE_APPS_SERVICE", "crossprofileapps"},
          {"DEVICE_LOCK_SERVICE", "device_lock"},
          {"DEVICE_POLICY_SERVICE", "device_policy"},
          {"DISPLAY_HASH_SERVICE", "display_hash"},
          {"DISPLAY_SERVICE", "display"},
          {"DOMAIN_VERIFICATION_SERVICE", "domain_verification"},
          {"DOWNLOAD_SERVICE", "download"},
          {"DROPBOX_SERVICE", "dropbox"},
          {"EUICC_SERVICE", "euicc"},
          {"FILE_INTEGRITY_SERVICE", "file_integrity"},
          {"FILE_SERVICE", "file"},
          {"FINGERPRINT_SERVICE", "fingerprint"},
          {"GAME_SERVICE", "game"},
          {"GRAMMATICAL_INFLECTION_SERVICE", "grammatical_inflection"},
          {"HARDWARE_PROPERTIES_SERVICE", "hardware_properties"},
          {"HEALTHCONNECT_SERVICE", "healthconnect"},
          {"INPUT_METHOD_SERVICE", "input_method"},
          {"INPUT_SERVICE", "input"},
          {"IPSEC_SERVICE", "ipsec"},
          {"JOB_SCHEDULER_SERVICE", "jobscheduler"},
          {"KEYGUARD_SERVICE", "keyguard"},
          {"KEYSTORE_SERVICE", "keystore"},
          {"LAUNCHER_APPS_SERVICE", "launcherapps"},
          {"LAYOUT_INFLATER_SERVICE", "layout_inflater"},
          {"LOCALE_SERVICE", "locale"},
          {"LOCATION_SERVICE", "location"},
          {"MEDIA_COMMUNICATION_SERVICE", "media_communication"},
          {"MEDIA_METRICS_SERVICE", "media_metrics"},
          {"MEDIA_PROJECTION_SERVICE", "media_projection"},
          {"MEDIA_QUALITY_SERVICE", "media_quality"},
          {"MEDIA_ROUTER_SERVICE", "media_router"},
          {"MEDIA_SESSION_SERVICE", "media_session"},
          {"MIDI_SERVICE", "midi"},
          {"NETWORK_STATS_SERVICE", "netstats"},
          {"NFC_SERVICE", "nfc"},
          {"NOTIFICATION_SERVICE", "notification"},
          {"NPU_SERVICE", "npu"},
          {"NSD_SERVICE", "servicediscovery"},
          {"OVERLAY_SERVICE", "overlay"},
          {"PCC_SANDBOX_SERVICE", "pcc_sandbox"},
          {"PEOPLE_SERVICE", "people"},
          {"PERFORMANCE_HINT_SERVICE", "performance_hint"},
          {"PERSISTENT_DATA_BLOCK_SERVICE", "persistent_data_block"},
          {"POWER_SERVICE", "power"},
          {"PRINT_SERVICE", "print"},
          {"PROFILING_SERVICE", "profiling"},
          {"RESTRICTIONS_SERVICE", "restrictions"},
          {"ROLE_SERVICE", "role"},
          {"SATELLITE_SERVICE", "satellite"},
          {"SEARCH_SERVICE", "search"},
          {"SECURITY_STATE_SERVICE", "security_state"},
          {"SENSOR_SERVICE", "sensor"},
          {"SERIAL_SERVICE", "serial"},
          {"SHORTCUT_SERVICE", "shortcut"},
          {"STATUS_BAR_SERVICE", "statusbar"},
          {"STORAGE_SERVICE", "storage"},
          {"STORAGE_STATS_SERVICE", "storagestats"},
          {"SYSTEM_HEALTH_SERVICE", "systemhealth"},
          {"TELECOM_SERVICE", "telecom"},
          {"TELEPHONY_IMS_SERVICE", "telephony_ims"},
          {"TELEPHONY_PHONE_NUMBER_SERVICE", "telephony_phone_number"},
          {"TELEPHONY_SERVICE", "phone"},
          {"TELEPHONY_SUBSCRIPTION_SERVICE", "telephony_subscription_service"},
          {"TETHERING_SERVICE", "tethering"},
          {"TEXT_CLASSIFICATION_SERVICE", "textclassification"},
          {"TEXT_SERVICES_MANAGER_SERVICE", "textservices"},
          {"TV_AD_SERVICE", "tv_ad"},
          {"TV_INPUT_SERVICE", "tv_input"},
          {"TV_INTERACTIVE_APP_SERVICE", "tv_interactive_app"},
          {"UI_MODE_SERVICE", "uimode"},
          {"USAGE_STATS_SERVICE", "usagestats"},
          {"USB_SERVICE", "usb"},
          {"USER_SERVICE", "user"},
          {"VIBRATOR_MANAGER_SERVICE", "vibrator_manager"},
          {"VIBRATOR_SERVICE", "vibrator"},
          {"VIRTUAL_DEVICE_SERVICE", "virtualdevice"},
          {"VPN_MANAGEMENT_SERVICE", "vpn_management"},
          {"WALLPAPER_SERVICE", "wallpaper"},
          {"WEB_APP_SERVICE", "web_app"},
          {"WIFI_AWARE_SERVICE", "wifiaware"},
          {"WIFI_P2P_SERVICE", "wifip2p"},
          {"WIFI_RTT_RANGING_SERVICE", "wifirtt"},
          {"WIFI_SERVICE", "wifi"},
          {"WINDOW_SERVICE", "window"},
      };
      static const struct { const char* name; int32_t value; } kCtxInts[] = {
          {"BIND_AUTO_CREATE", static_cast<int32_t>(1u)},
          {"BIND_DEBUG_UNBIND", static_cast<int32_t>(2u)},
          {"BIND_NOT_FOREGROUND", static_cast<int32_t>(4u)},
          {"BIND_ABOVE_CLIENT", static_cast<int32_t>(8u)},
          {"BIND_ALLOW_OOM_MANAGEMENT", static_cast<int32_t>(16u)},
          {"BIND_WAIVE_PRIORITY", static_cast<int32_t>(32u)},
          {"BIND_IMPORTANT", static_cast<int32_t>(64u)},
          {"BIND_ADJUST_WITH_ACTIVITY", static_cast<int32_t>(128u)},
          {"BIND_NOT_PERCEPTIBLE", static_cast<int32_t>(256u)},
          {"BIND_ALLOW_ACTIVITY_STARTS", static_cast<int32_t>(512u)},
          {"BIND_INCLUDE_CAPABILITIES", static_cast<int32_t>(4096u)},
          {"BIND_SHARED_ISOLATED_PROCESS", static_cast<int32_t>(8192u)},
          {"BIND_PACKAGE_ISOLATED_PROCESS", static_cast<int32_t>(16384u)},
          {"BIND_EXTERNAL_SERVICE", static_cast<int32_t>(2147483648u)},
          {"CONTEXT_INCLUDE_CODE", static_cast<int32_t>(1u)},
          {"CONTEXT_IGNORE_SECURITY", static_cast<int32_t>(2u)},
          {"CONTEXT_RESTRICTED", static_cast<int32_t>(4u)},
          {"MODE_PRIVATE", static_cast<int32_t>(0u)},
          {"MODE_WORLD_READABLE", static_cast<int32_t>(1u)},
          {"MODE_WORLD_WRITEABLE", static_cast<int32_t>(2u)},
          {"MODE_MULTI_PROCESS", static_cast<int32_t>(4u)},
          {"MODE_ENABLE_WRITE_AHEAD_LOGGING", static_cast<int32_t>(8u)},
          {"MODE_NO_LOCALIZED_COLLATORS", static_cast<int32_t>(16u)},
          {"MODE_APPEND", static_cast<int32_t>(32768u)},
          {"RECEIVER_VISIBLE_TO_INSTANT_APPS", static_cast<int32_t>(1u)},
          {"RECEIVER_EXPORTED", static_cast<int32_t>(2u)},
          {"RECEIVER_NOT_EXPORTED", static_cast<int32_t>(4u)},
          {"DEVICE_ID_DEFAULT", static_cast<int32_t>(0u)},
          {"DEVICE_ID_INVALID", static_cast<int32_t>(4294967295u)},
      };
      for (const auto& c : kCtxStrings) {
        AddStaticField(ctx, c.name, "Ljava/lang/String;");
        for (auto& f : ctx->static_fields) {
          if (f.name == c.name) {
            Value slot;
            std::memset(&slot, 0, sizeof(slot));
            std::u16string utf16;
            for (const char* ch = c.value; *ch != 0; ++ch)
              utf16.push_back(static_cast<char16_t>(static_cast<unsigned char>(*ch)));
            slot.ref = reinterpret_cast<ObjHeader*>(linker->AllocString(utf16));
            ctx->static_storage[f.offset] = slot;
            break;
          }
        }
      }
      for (const auto& c : kCtxInts) {
        AddStaticField(ctx, c.name, "I");
        for (auto& f : ctx->static_fields) {
          if (f.name == c.name) {
            Value slot;
            std::memset(&slot, 0, sizeof(slot));
            slot.i = c.value;
            ctx->static_storage[f.offset] = slot;
            break;
          }
        }
      }
    }
    AddInstanceField(ctx, "mPackageName", "Ljava/lang/String;", 0);
    AddInstanceField(ctx, "mApplicationContext", "Landroid/content/Context;", 8);
    AddIntrinsicMethod(ctx, "getPackageName", {}, "Ljava/lang/String;", pub, CtxGetPackageName);
    AddIntrinsicMethod(ctx, "getOpPackageName", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageName);
    AddIntrinsicMethod(ctx, "getApplicationContext", {}, "Landroid/content/Context;", pub,
                       CtxGetApplicationContext);
    AddIntrinsicMethod(ctx, "getBaseContext", {}, "Landroid/content/Context;", pub,
                       CtxGetBaseContext);
    AddIntrinsicMethod(ctx, "getClassLoader", {}, "Ljava/lang/ClassLoader;", pub,
                       CtxGetClassLoaderIntrinsic);
    // 系统服务面：audio -> AudioManager 单例（AOSP ActivityThread 服务缓存同形）
    AddIntrinsicMethod(ctx, "getSystemService", {"Ljava/lang/String;"}, "Ljava/lang/Object;", pub,
                       CtxGetSystemService);
    AddIntrinsicMethod(ctx, "getSystemService", {"Ljava/lang/Class;"}, "Ljava/lang/Object;", pub,
                       CtxGetSystemServiceClass);
    // 主 Looper/执行器与权限面（AOSP Context 常用组；权限为已授权投影）
    AddIntrinsicMethod(ctx, "getMainLooper", {}, "Landroid/os/Looper;", pub, CtxGetMainLooper);
    AddIntrinsicMethod(ctx, "getMainExecutor", {}, "Ljava/util/concurrent/Executor;", pub,
                       ReturnNull);
    AddIntrinsicMethod(ctx, "checkSelfPermission", {"Ljava/lang/String;"}, "I", pub,
                       CtxCheckSelfPermission);
    AddIntrinsicMethod(ctx, "checkCallingOrSelfPermission", {"Ljava/lang/String;"}, "I", pub,
                       CtxCheckCallingOrSelfPermission);
    AddIntrinsicMethod(ctx, "checkCallingPermission", {"Ljava/lang/String;"}, "I", pub,
                       CtxCheckCallingPermission);
    AddIntrinsicMethod(ctx, "checkPermission",
                       {"Ljava/lang/String;", "I", "I"}, "I", pub,
                       CtxCheckPermission);
    AddIntrinsicMethod(ctx, "enforceCallingOrSelfPermission",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "V", pub,
                       CtxEnforceCallingOrSelfPermission);
    AddIntrinsicMethod(ctx, "enforcePermission",
                       {"Ljava/lang/String;", "I", "I", "Ljava/lang/String;"}, "V",
                       pub, CtxEnforcePermission);
    AddIntrinsicMethod(ctx, "revokeSelfPermissionOnKill",
                       {"Ljava/lang/String;"}, "V", pub,
                       CtxRevokeSelfPermissionOnKill);
    AddIntrinsicMethod(ctx, "revokeSelfPermissionsOnKill",
                       {"Ljava/util/Collection;"}, "V", pub,
                       CtxRevokeSelfPermissionsOnKill);
    AddIntrinsicMethod(ctx, "getObbDir", {}, "Ljava/io/File;", pub, CtxGetCacheDir);
    AddIntrinsicMethod(ctx, "getExternalMediaDirs", {}, "[Ljava/io/File;", pub,
                       CtxGetExternalMediaDirs);
    // String 资源带参形态（Context.getString(id, args...) = getResources().getString 委派）
    AddIntrinsicMethod(ctx, "getString", {"I", "[Ljava/lang/Object;"}, "Ljava/lang/String;", pub,
                       CtxGetStringArgs);
    AddIntrinsicMethod(ctx, "getText", {"I", "[Ljava/lang/CharSequence;"},
                       "Ljava/lang/CharSequence;", pub, CtxGetStringArgs);
    // 广播注册面（无广播派发源：注册成功语义 = 返回 null sticky Intent；
    // unregister 安全空转——壳/SDK 启动链消费）
    AddIntrinsicMethod(ctx, "registerReceiver",
                       {"Landroid/content/BroadcastReceiver;", "Landroid/content/IntentFilter;"},
                       "Landroid/content/Intent;", pub, ReturnNull);
    AddIntrinsicMethod(ctx, "registerReceiver",
                       {"Landroid/content/BroadcastReceiver;", "Landroid/content/IntentFilter;",
                        "I"},
                       "Landroid/content/Intent;", pub, ReturnNull);
    AddIntrinsicMethod(ctx, "registerReceiver",
                       {"Landroid/content/BroadcastReceiver;", "Landroid/content/IntentFilter;",
                        "Ljava/lang/String;", "Landroid/os/Handler;"},
                       "Landroid/content/Intent;", pub, ReturnNull);
    AddIntrinsicMethod(ctx, "registerReceiver",
                       {"Landroid/content/BroadcastReceiver;", "Landroid/content/IntentFilter;",
                        "Ljava/lang/String;", "Landroid/os/Handler;", "I"},
                       "Landroid/content/Intent;", pub, ReturnNull);
    AddIntrinsicMethod(ctx, "unregisterReceiver", {"Landroid/content/BroadcastReceiver;"}, "V",
                       pub, NoOp);
    // Service 启动面：VM 不承载系统 Service 管理（宿主 AMS 归桥接）；AOSP
    // startService 返回待启动 ComponentName，未解析到组件 = null（不伪造）。
    AddIntrinsicMethod(ctx, "startService", {"Landroid/content/Intent;"},
                       "Landroid/content/ComponentName;", pub, CtxStartService);
    AddIntrinsicMethod(ctx, "startForegroundService", {"Landroid/content/Intent;"},
                       "Landroid/content/ComponentName;", pub, CtxStartForegroundService);
    // Service 绑定面（同进程本地服务；FileDownloader 等 SDK 下载链依赖）：
    // 实例化 + attach 上下文 + onCreate/onBind + onServiceConnected 回调。
    // binder 缝走 lib Binder.queryLocalInterface 本地短路（AIDL Stub.asInterface
    // 同进程直调，不经 Parcel.transact）。
    AddIntrinsicMethod(ctx, "bindService",
                       {"Landroid/content/Intent;", "Landroid/content/ServiceConnection;", "I"},
                       "Z", pub, CtxBindService);
    AddIntrinsicMethod(ctx, "unbindService", {"Landroid/content/ServiceConnection;"}, "V", pub,
                       CtxUnbindService);
    AddIntrinsicMethod(ctx, "stopService", {"Landroid/content/Intent;"}, "Z", pub,
                       CtxStopService);
    AddIntrinsicMethod(ctx, "createPackageContext", {"Ljava/lang/String;", "I"},
                       "Landroid/content/Context;", pub, CtxCreatePackageContext);
    AddIntrinsicMethod(ctx, "getAssets", {}, "Landroid/content/res/AssetManager;", pub,
                       ResGetAssets);
    // Resources 面（docs 20 章）：app 资源表单例（SetContextResources 装配）
    AddIntrinsicMethod(ctx, "getResources", {}, "Landroid/content/res/Resources;", pub,
                       CtxGetResources);
    // 主题面（AOSP ContextThemeWrapper/Activity.getTheme；侧表懒建）
    AddIntrinsicMethod(ctx, "getTheme", {}, "Landroid/content/res/Resources$Theme;", pub,
                       CtxGetTheme);
    AddIntrinsicMethod(ctx, "setTheme", {"I"}, "V", pub, ActSetTheme);
    AddIntrinsicMethod(ctx, "getThemeResId", {}, "I", pub,
                       [](VMState& s, VObject*, const Value*, size_t, bool* ok) {
                         (void)s;
                         *ok = true;
                         Value r{};
                         r.i = GetAppThemeResId();
                         return r;
                       });
    // 资源值面（AOSP ContextImpl：getResources().get* 委派；arsc 值缝）
    AddIntrinsicMethod(ctx, "getString", {"I"}, "Ljava/lang/String;", pub, CtxGetString);
    AddIntrinsicMethod(ctx, "getText", {"I"}, "Ljava/lang/CharSequence;", pub, CtxGetText);
    AddIntrinsicMethod(ctx, "getStringArray", {"I"}, "[Ljava/lang/String;", pub, CtxGetStringArray);
    AddIntrinsicMethod(ctx, "getTextArray", {"I"}, "[Ljava/lang/CharSequence;", pub,
                       CtxGetTextArray);
    // SharedPreferences 面（§31.7 B 档 lib 缝：转调 lib SharedPreferencesImpl.getInstance(name)）
    AddIntrinsicMethod(ctx, "getSharedPreferences", {"Ljava/lang/String;", "I"},
                       "Landroid/content/SharedPreferences;", pub, CtxGetSharedPreferences);
    // 设备保护存储面（VM 单存储面等价语义）
    AddIntrinsicMethod(ctx, "createDeviceProtectedStorageContext", {},
                       "Landroid/content/Context;", pub, CtxDeviceProtectedContext);
    AddIntrinsicMethod(ctx, "isDeviceProtectedStorage", {}, "Z", pub, CtxIsDeviceProtected);
    AddIntrinsicMethod(ctx, "moveSharedPreferencesFrom",
                       {"Landroid/content/Context;", "Ljava/lang/String;"}, "Z", pub,
                       CtxMoveSharedPreferencesFrom);
    // 文件/存储面（AOSP ContextImpl 语义；数据根 = SetContextDataDir 落点）
    AddIntrinsicMethod(ctx, "getDataDir", {}, "Ljava/io/File;", pub, CtxGetDataDir);
    AddIntrinsicMethod(ctx, "getFilesDir", {}, "Ljava/io/File;", pub, CtxGetFilesDir);
    AddIntrinsicMethod(ctx, "openFileOutput", {"Ljava/lang/String;", "I"},
                       "Ljava/io/FileOutputStream;", pub, CtxOpenFileOutput);
    AddIntrinsicMethod(ctx, "openFileInput", {"Ljava/lang/String;"},
                       "Ljava/io/FileInputStream;", pub, CtxOpenFileInput);
    AddIntrinsicMethod(ctx, "getColor", {"I"}, "I", pub, CtxGetColor);
    // createConfigurationContext：返回独立配置上下文（资源表 = 全局资源表副本
    // + 覆盖配置）。AOSP 返回新 ContextImpl；AppCompat ContextThemeWrapper 的
    // getResources() 会 createConfigurationContext(cfg).getResources()——返回
    // self 会让其进入 getResources <-> b() 无限递归（实测 activity.attach
    // StackOverflowError）。VM 资源表单一，副本仅覆盖 Configuration 字段。
    AddIntrinsicMethod(ctx, "createConfigurationContext",
                       {"Landroid/content/res/Configuration;"},
                       "Landroid/content/Context;", pub, CtxCreateConfigurationContext);
    AddIntrinsicMethod(ctx, "createDisplayContext", {"Landroid/view/Display;"},
                       "Landroid/content/Context;", pub, CtxReturnSelf);
    // 独立配置上下文（createConfigurationContext 落点；资源表字段态）
    // 继承 Context 的 mPackageName@0 / mApplicationContext@8，自有资源字段必须
    // 从 16 起排，不能与 mPackageName 重叠（否则 getPackageName 返回 Resources）。
    VClass* vm_config_ctx =
        MakeClass(linker, &all, "Landroid/content/VmConfigurationContext;", ctx, 24, pub);
    if (vm_config_ctx != nullptr) {
      AddInstanceField(vm_config_ctx, "mResources", "Landroid/content/res/Resources;", 16);
      AddIntrinsicMethod(vm_config_ctx, "getResources", {},
                         "Landroid/content/res/Resources;", pub, VmConfigCtxGetResources);
    }
    // android.content.VmPrefsStore：lib SharedPreferencesImpl 落盘钩子
    VClass* vm_prefs =
        MakeClass(linker, &all, "Landroid/content/VmPrefsStore;", object, 0, pub);
    if (vm_prefs != nullptr) {
      AddIntrinsicMethod(vm_prefs, "read", {"Ljava/lang/String;"}, "Ljava/lang/String;", stat,
                         VmPrefsRead);
      AddIntrinsicMethod(vm_prefs, "write", {"Ljava/lang/String;", "Ljava/lang/String;"}, "V",
                         stat, VmPrefsWrite);
      AddIntrinsicMethod(vm_prefs, "decodeV2", {"Ljava/lang/String;"}, "Ljava/lang/String;",
                         stat, VmPrefsDecodeV2);
      AddIntrinsicMethod(vm_prefs, "encodeV2", {"Ljava/lang/String;"}, "Ljava/lang/String;",
                         stat, VmPrefsEncodeV2);
      AddIntrinsicMethod(vm_prefs, "decodeV1", {"Ljava/lang/String;"}, "Ljava/lang/String;",
                         stat, VmPrefsDecodeV1);
    }
    // org.json.VmJson：JSONTokener 字符扫描/转义快路径（纯 native，避免逐字符解释执行）。
    VClass* vm_json =
        MakeClass(linker, &all, "Lorg/json/VmJson;", object, 0, pub);
    if (vm_json != nullptr) {
      AddIntrinsicMethod(vm_json, "scanClean", {"Ljava/lang/String;", "I"}, "J", stat,
                         VmJsonScanClean);
      AddIntrinsicMethod(vm_json, "scanString", {"Ljava/lang/String;", "I", "I"}, "J", stat,
                         VmJsonScanString);
      AddIntrinsicMethod(vm_json, "scanTo", {"Ljava/lang/String;", "I", "Ljava/lang/String;"},
                         "I", stat, VmJsonScanTo);
      AddIntrinsicMethod(vm_json, "unescapeString", {"Ljava/lang/String;", "I", "I"},
                         "Ljava/lang/String;", stat, VmJsonUnescapeString);
    }
    // java.util.regex.VmRegex：宿主正则桥（匹配/分组委托宿主 ART Pattern）。
    VClass* vm_regex =
        MakeClass(linker, &all, "Ljava/util/regex/VmRegex;", object, 0, pub);
    if (vm_regex != nullptr) {
      AddIntrinsicMethod(vm_regex, "match",
                         {"Ljava/lang/String;", "I", "Ljava/lang/String;", "I", "I", "I"},
                         "[Ljava/lang/Object;", stat, VmRegexMatch);
      AddIntrinsicMethod(vm_regex, "replace",
                         {"Ljava/lang/String;", "I", "Ljava/lang/String;",
                          "Ljava/lang/String;", "Z"},
                         "Ljava/lang/String;", stat, VmRegexReplace);
    }
    // Context.getDrawable(int) = getResources().getDrawable(id)（AOSP ContextImpl）
    AddIntrinsicMethod(ctx, "getDrawable", {"I"}, "Landroid/graphics/drawable/Drawable;", pub,
                       [](VMState& s, VObject* self, const Value* a, size_t n, bool* ok) {
                         (void)self;
                         *ok = true;
                         Value r{};
                         VObject* res = nullptr;
                         {
                           std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
                           res = g_context_resources;
                         }
                         if (res != nullptr) return ResGetDrawable(s, res, a, n, ok);
                         return r;
                       });
    // obtainStyledAttributes 三形态（主题值面后置；空值 TypedArray，getter 走默认）
    AddIntrinsicMethod(ctx, "obtainStyledAttributes",
                       {"Landroid/util/AttributeSet;", "[I"},
                       "Landroid/content/res/TypedArray;", pub, CtxObtainStyledAttributes);
    AddIntrinsicMethod(ctx, "obtainStyledAttributes",
                       {"Landroid/util/AttributeSet;", "[I", "I", "I"},
                       "Landroid/content/res/TypedArray;", pub, CtxObtainStyledAttributes);
    AddIntrinsicMethod(ctx, "obtainStyledAttributes", {"[I"},
                       "Landroid/content/res/TypedArray;", pub, CtxObtainStyledAttributes);
    AddIntrinsicMethod(ctx, "obtainStyledAttributes", {"I", "[I"},
                       "Landroid/content/res/TypedArray;", pub, CtxObtainStyledAttrsRes);
    AddIntrinsicMethod(ctx, "getCacheDir", {}, "Ljava/io/File;", pub, CtxGetCacheDir);
    // 外部存储面（AOSP ContextImpl.getExternal*Dirs；FileProvider paths 的
    // external-files-path/external-cache-path/external-media-path 消费面）
    AddIntrinsicMethod(ctx, "getExternalFilesDir", {"Ljava/lang/String;"}, "Ljava/io/File;", pub,
                       CtxGetExternalFilesDir);
    AddIntrinsicMethod(ctx, "getExternalFilesDirs", {"Ljava/lang/String;"},
                       "[Ljava/io/File;", pub, CtxGetExternalFilesDirs);
    AddIntrinsicMethod(ctx, "getExternalCacheDir", {}, "Ljava/io/File;", pub,
                       CtxGetExternalCacheDir);
    AddIntrinsicMethod(ctx, "getExternalCacheDirs", {}, "[Ljava/io/File;", pub,
                       CtxGetExternalCacheDirs);
    AddIntrinsicMethod(ctx, "getExternalMediaDirs", {}, "[Ljava/io/File;", pub,
                       CtxGetExternalMediaDirs);
    AddIntrinsicMethod(ctx, "getCodeCacheDir", {}, "Ljava/io/File;", pub, CtxGetCodeCacheDir);
    AddIntrinsicMethod(ctx, "getNoBackupFilesDir", {}, "Ljava/io/File;", pub,
                       CtxGetNoBackupFilesDir);
    AddIntrinsicMethod(ctx, "getDir", {"Ljava/lang/String;", "I"}, "Ljava/io/File;", pub,
                       CtxGetDir);
    AddIntrinsicMethod(ctx, "getDatabasePath", {"Ljava/lang/String;"}, "Ljava/io/File;", pub,
                       CtxGetDatabasePath);
    AddIntrinsicMethod(
        ctx, "openOrCreateDatabase",
        {"Ljava/lang/String;", "I",
         "Landroid/database/sqlite/SQLiteDatabase$CursorFactory;"},
        "Landroid/database/sqlite/SQLiteDatabase;", pub, CtxOpenOrCreateDatabase);
    AddIntrinsicMethod(
        ctx, "openOrCreateDatabase",
        {"Ljava/lang/String;", "I",
         "Landroid/database/sqlite/SQLiteDatabase$CursorFactory;",
         "Landroid/database/DatabaseErrorHandler;"},
        "Landroid/database/sqlite/SQLiteDatabase;", pub, CtxOpenOrCreateDatabase);
    AddIntrinsicMethod(ctx, "getDatabaseNames", {}, "[Ljava/lang/String;", pub,
                       CtxGetDatabaseNames);
    AddIntrinsicMethod(ctx, "deleteDatabase", {"Ljava/lang/String;"}, "Z", pub,
                       CtxDeleteDatabase);
    AddIntrinsicMethod(ctx, "getSharedPreferencesPath", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetSharedPreferencesPath);
    // AOSP 隐藏公共 API（@UnsupportedAppUsage）：Context.getSharedPrefsFile(String)
    // 与 getSharedPreferencesPath 同实现（ContextImpl 中前者直接转发后者），
    // app 通过反射 getMethod("getSharedPrefsFile", String.class) 访问。
    AddIntrinsicMethod(ctx, "getSharedPrefsFile", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetSharedPreferencesPath);
    AddIntrinsicMethod(ctx, "moveDatabaseFrom",
                       {"Landroid/content/Context;", "Ljava/lang/String;"}, "Z", pub,
                       CtxMoveDatabaseFrom);
    // 服务桥（系统服务单例；AOSP 同 PM 全 Context 可得）
    AddIntrinsicMethod(ctx, "getPackageManager", {}, "Landroid/content/pm/PackageManager;", pub,
                       CtxGetPackageManager);
    AddIntrinsicMethod(ctx, "getApplicationInfo", {}, "Landroid/content/pm/ApplicationInfo;", pub,
                       CtxGetApplicationInfo);
    AddIntrinsicMethod(ctx, "getPackageCodePath", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageCodePath);
    AddIntrinsicMethod(ctx, "getPackageResourcePath", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageCodePath);
    // ContentResolver 面（§31.7 B 档：CRUD 路由钩子单例，AOSP ContextImpl.mResolver）
    AddIntrinsicMethod(ctx, "getContentResolver", {}, "Landroid/content/ContentResolver;", pub,
                       CtxGetContentResolver);
    // startActivity/startActivities：AOSP 经 AMS 拉起目标 Activity 的 Context 面；
    // 非 Activity Context 同样必须真实入队，不能退化为 NoOp API 桩。
    AddIntrinsicMethod(ctx, "startActivity", {"Landroid/content/Intent;"}, "V", pub,
                       CtxStartActivity);
    AddIntrinsicMethod(ctx, "startActivity", {"Landroid/content/Intent;", "Landroid/os/Bundle;"},
                       "V", pub, CtxStartActivity);
    AddIntrinsicMethod(ctx, "startActivities", {"[Landroid/content/Intent;"}, "V", pub,
                       CtxStartActivities);
    AddIntrinsicMethod(ctx, "startActivities",
                       {"[Landroid/content/Intent;", "Landroid/os/Bundle;"}, "V", pub,
                       CtxStartActivities);
  }

  // ---- android.content.ContextWrapper（mBase；attachBaseContext 语义落点） ----
  VClass* ctx_wrapper = nullptr;
  if (ctx != nullptr) {
    ctx_wrapper = MakeClass(linker, &all, "Landroid/content/ContextWrapper;", ctx, 24, kAccPublic);
    AddInstanceField(ctx_wrapper, "mBase", "Landroid/content/Context;", 16);
    AddMethodSkeleton(ctx_wrapper, "<init>", {}, "V", ctor);
    AddIntrinsicMethod(ctx_wrapper, "<init>", {"Landroid/content/Context;"}, "V", ctor, CWInitBase);
    AddIntrinsicMethod(ctx_wrapper, "attachBaseContext", {"Landroid/content/Context;"}, "V",
                       kAccProtected, CWAttachBaseContext);
    // AOSP ContextWrapper 将包路径查询委派给 mBase；此处统一投影当前 app
    // 的 guest APK 路径，避免落回 api_stubs 的 ReturnNull 桩。
    AddIntrinsicMethod(ctx_wrapper, "getPackageCodePath", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageCodePath);
    AddIntrinsicMethod(ctx_wrapper, "getPackageResourcePath", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageCodePath);
    // ContextWrapper.startActivity(s)：AOSP 委派 mBase；VM 统一落到 AMS 启动语义，
    // 避免 Application/ContextThemeWrapper 命中 NoOp 桩（如 LarkContext.getApplication()
    // 作为非 Activity Context 调 startActivity 静默丢弃登录 Intent）。
    AddIntrinsicMethod(ctx_wrapper, "startActivity", {"Landroid/content/Intent;"}, "V", pub,
                       CtxStartActivity);
    AddIntrinsicMethod(ctx_wrapper, "startActivity",
                       {"Landroid/content/Intent;", "Landroid/os/Bundle;"}, "V", pub,
                       CtxStartActivity);
    AddIntrinsicMethod(ctx_wrapper, "startActivities", {"[Landroid/content/Intent;"}, "V", pub,
                       CtxStartActivities);
    AddIntrinsicMethod(ctx_wrapper, "startActivities",
                       {"[Landroid/content/Intent;", "Landroid/os/Bundle;"}, "V", pub,
                       CtxStartActivities);
  }

  VClass* ctx_theme = nullptr;
  if (ctx_wrapper != nullptr) {
    ctx_theme =
        MakeClass(linker, &all, "Landroid/content/ContextThemeWrapper;", ctx_wrapper, 32, kAccPublic);
    // ContextWrapper.mBase@16 之后（勿与 mBase 重叠：0x..90 指针被读成 int 事故）
    AddInstanceField(ctx_theme, "mThemeResId", "I", 24);
    AddMethodSkeleton(ctx_theme, "<init>", {}, "V", ctor);
    AddMethodSkeleton(ctx_theme, "<init>", {"Landroid/content/Context;"}, "V", ctor);
    // AOSP android.view.ContextThemeWrapper（平台侧同名类，AppCompat wrapContext
    // 构造面）：extends content.ContextThemeWrapper。(Context,int)/(Context,Theme)
    VClass* view_ctx_theme =
        MakeClass(linker, &all, "Landroid/view/ContextThemeWrapper;", ctx_theme, 32, kAccPublic);
    if (view_ctx_theme != nullptr) {
      AddIntrinsicMethod(view_ctx_theme, "<init>", {"Landroid/content/Context;"}, "V", ctor,
                         CWInitBase);
      AddIntrinsicMethod(view_ctx_theme, "<init>", {"Landroid/content/Context;", "I"}, "V",
                         ctor, ContextThemeWrapperInitRes);
      AddIntrinsicMethod(view_ctx_theme, "<init>",
                         {"Landroid/content/Context;", "Landroid/content/res/Resources$Theme;"},
                         "V", ctor, ContextThemeWrapperInitTheme);
      AddIntrinsicMethod(view_ctx_theme, "getTheme", {},
                         "Landroid/content/res/Resources$Theme;", pub, CtxGetTheme);
      AddIntrinsicMethod(view_ctx_theme, "setTheme", {"I"}, "V", pub, ContextThemeWrapperSetTheme);
      AddIntrinsicMethod(view_ctx_theme, "applyOverrideConfiguration",
                         {"Landroid/content/res/Configuration;"}, "V", pub, NoOp);
      AddIntrinsicMethod(view_ctx_theme, "getResources", {},
                         "Landroid/content/res/Resources;", pub, CtxGetResources);
      AddIntrinsicMethod(view_ctx_theme, "getAssets", {},
                         "Landroid/content/res/AssetManager;", pub, ResGetAssets);
    }
  }

  // android.app.Service is a runtime-lib class. These statics are the narrow
  // seam to the VM-owned GuestServiceRuntime record.
  VClass* vm_service =
      MakeClass(linker, &all, "Landroid/app/VmService;", object, 0, pub | kAccFinal);
  if (vm_service != nullptr) {
    AddIntrinsicMethod(vm_service, "stopSelf", {"Landroid/app/Service;"}, "V", stat,
                       VmServiceStopSelf);
    AddIntrinsicMethod(vm_service, "stopSelf", {"Landroid/app/Service;", "I"}, "V", stat,
                       VmServiceStopSelfWithId);
    AddIntrinsicMethod(vm_service, "stopSelfResult",
                       {"Landroid/app/Service;", "I"}, "Z", stat, VmServiceStopSelfResult);
    AddIntrinsicMethod(vm_service, "startForeground",
                       {"Landroid/app/Service;", "I", "Landroid/app/Notification;"}, "V", stat,
                       VmServiceStartForeground);
    AddIntrinsicMethod(vm_service, "stopForeground", {"Landroid/app/Service;", "I"}, "V", stat,
                       VmServiceStopForeground);
    AddIntrinsicMethod(vm_service, "isForeground", {"Landroid/app/Service;"}, "Z", stat,
                       VmServiceIsForeground);
  }

  // ---- android.content.Intent：lib 归位（§31.7 B 档 POJO→lib——Intent 数据面
  // putExtra/getXxxExtra 族随 runtime.dex android/content/Intent.java 承接），
  // 不再内建 ----

  // ---- android.os.Bundle：lib 归位（§31.7 B 档 POJO→lib），不再内建 ----

  VClass* vm_instrumentation =
      MakeClass(linker, &all, "Landroid/app/VmInstrumentation;", object, 0, pub | kAccFinal);
  if (vm_instrumentation != nullptr) {
    AddIntrinsicMethod(vm_instrumentation, "newApplication",
                       {"Ljava/lang/Class;", "Landroid/content/Context;"}, "Landroid/app/Application;",
                       stat, InstrNewApplication);
    AddIntrinsicMethod(vm_instrumentation, "callApplicationOnCreate",
                       {"Landroid/app/Application;"}, "V", stat, InstrCallApplicationOnCreate);
    AddIntrinsicMethod(vm_instrumentation, "callActivityOnCreate",
                       {"Landroid/app/Activity;", "Landroid/os/Bundle;"}, "V", stat,
                       InstrCallActivityOnCreate);
  }

  VClass* vm_activity =
      MakeClass(linker, &all, "Landroid/app/VmHostActivity;",
                object, 0, pub | kAccFinal);
  if (vm_activity != nullptr) {
    AddIntrinsicMethod(vm_activity, "getWindow", {"Landroid/app/Activity;"},
                       "Landroid/view/Window;", stat, VmHostActivityGetWindow);
    AddIntrinsicMethod(vm_activity, "getApplication", {"Landroid/app/Activity;"},
                       "Landroid/app/Application;", stat, VmHostActivityGetApplication);
    AddIntrinsicMethod(vm_activity, "setContentView", {"Landroid/app/Activity;", "I"}, "V", stat,
                       VmHostActivitySetContentView);
    AddIntrinsicMethod(vm_activity, "addContentView",
                       {"Landroid/app/Activity;", "Landroid/view/View;",
                        "Landroid/view/ViewGroup$LayoutParams;"},
                       "V", stat, VmHostActivityAddContentView);
    AddIntrinsicMethod(vm_activity, "startActivity",
                       {"Landroid/app/Activity;", "Landroid/content/Intent;"}, "V", stat,
                       VmHostActivityStartActivity);
    AddIntrinsicMethod(vm_activity, "startActivityForResult",
                       {"Landroid/app/Activity;", "Landroid/content/Intent;", "I"}, "V", stat,
                       VmHostActivityStartActivityForResult);
    AddIntrinsicMethod(vm_activity, "finish", {"Landroid/app/Activity;"}, "V", stat,
                       VmHostActivityFinish);
    AddIntrinsicMethod(vm_activity, "getProcessName", {}, "Ljava/lang/String;", stat,
                       VmHostActivityGetProcessName);
  }

  VClass* vm_fragment =
      MakeClass(linker, &all, "Landroid/app/VmFragment;", object, 0, pub | kAccFinal);
  if (vm_fragment != nullptr) {
    AddIntrinsicMethod(vm_fragment, "managerFor", {"Landroid/app/Activity;"},
                       "Landroid/app/FragmentManager;", stat, VmFragmentManagerForActivity);
  }

  return nullptr;
}

namespace {

Value VmResGetString(VMState& state, VObject*, const Value* args,
                         size_t n, bool* ok) {
  VObject* resources =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  return ResGetString(state, resources, n > 1 ? args + 1 : args,
                      n > 1 ? n - 1 : 0, ok);
}

Value VmResGetColor(VMState& state, VObject*, const Value* args,
                        size_t n, bool* ok) {
  VObject* resources =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  return ResGetColor(state, resources, n > 1 ? args + 1 : args,
                     n > 1 ? n - 1 : 0, ok);
}

Value VmResGetDimension(VMState& state, VObject*, const Value* args,
                            size_t n, bool* ok) {
  VObject* resources =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  return ResGetDimension(state, resources, n > 1 ? args + 1 : args,
                         n > 1 ? n - 1 : 0, ok);
}

Value VmResGetDimensionPx(VMState& state, VObject*, const Value* args,
                              size_t n, bool* ok) {
  VObject* resources =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  return ResGetDimensionPx(state, resources, n > 1 ? args + 1 : args,
                           n > 1 ? n - 1 : 0, ok);
}

Value VmResGetInteger(VMState& state, VObject*, const Value* args,
                          size_t n, bool* ok) {
  VObject* resources =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  return ResGetInteger(state, resources, n > 1 ? args + 1 : args,
                       n > 1 ? n - 1 : 0, ok);
}

Value VmResGetBoolean(VMState& state, VObject*, const Value* args,
                          size_t n, bool* ok) {
  VObject* resources =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  return ResGetBoolean(state, resources, n > 1 ? args + 1 : args,
                       n > 1 ? n - 1 : 0, ok);
}

Value VmClassLoaderGet(VMState& state, VObject*, const Value*, size_t,
                           bool* ok) {
  Value result{};
  auto* loader = state.linker->loaders().default_app();
  result.ref = loader == nullptr
      ? nullptr : reinterpret_cast<ObjHeader*>(loader->loader_object);
  *ok = result.ref != nullptr;
  return result;
}

// AOSP 语义：Context.getClassLoader() 的权威落点是
// ContextImpl.mPackageInfo(LoadedApk).mClassLoader。应用/框架可经反射替换该字段
// （动态模块 auto-init ClassLoader 等），这里沿 mBase/mPackageInfo 链读取。
VObject* ExtractContextClassLoaderObject(VObject* context) {
  VObject* obj = context;
  for (int depth = 0; obj != nullptr && obj->klass != nullptr && depth < 8; ++depth) {
    if (VField* cl = FindInstanceField(obj->klass, "mClassLoader")) {
      ObjHeader* ref = GetRefField(obj, cl->offset);
      if (ref != nullptr) return reinterpret_cast<VObject*>(ref);
    }
    if (VField* pkg = FindInstanceField(obj->klass, "mPackageInfo")) {
      ObjHeader* ref = GetRefField(obj, pkg->offset);
      if (ref != nullptr) {
        VObject* pi = reinterpret_cast<VObject*>(ref);
        if (pi->klass != nullptr) {
          if (VField* cl = FindInstanceField(pi->klass, "mClassLoader")) {
            ObjHeader* lref = GetRefField(pi, cl->offset);
            if (lref != nullptr) return reinterpret_cast<VObject*>(lref);
          }
        }
      }
    }
    if (VField* base = FindInstanceField(obj->klass, "mBase")) {
      ObjHeader* ref = GetRefField(obj, base->offset);
      if (ref == nullptr) break;
      VObject* next = reinterpret_cast<VObject*>(ref);
      if (next == obj) break;
      obj = next;
      continue;
    }
    break;
  }
  return nullptr;
}

Value CtxGetClassLoaderIntrinsic(VMState& state, VObject* self, const Value*, size_t,
                                 bool* ok) {
  *ok = true;
  Value result{};
  if (VObject* installed = ExtractContextClassLoaderObject(self)) {
    result.ref = reinterpret_cast<ObjHeader*>(installed);
    return result;
  }
  auto* loader = state.linker->loaders().default_app();
  if (loader != nullptr) {
    result.ref = reinterpret_cast<ObjHeader*>(loader->loader_object);
  }
  return result;
}

}  // namespace

VObject* SyncAppClassLoaderFromContext(VMState& state, VObject* context) {
  if (state.linker == nullptr || context == nullptr) return nullptr;
  VObject* loader_obj = ExtractContextClassLoaderObject(context);
  if (loader_obj == nullptr) return nullptr;
  classpath::LoaderRegistry& reg = state.linker->loaders();
  if (reg.Lookup(loader_obj) == nullptr) return nullptr;
  if (reg.default_app()->loader_object != loader_obj) {
    reg.default_app()->loader_object = loader_obj;
  }
  return loader_obj;
}

void RegisterFrameworkBuiltins(ClassLinker* linker) {
  if (linker == nullptr) return;
  // 幂等：framework 内建已登记
  if (linker->FindClass("Landroid/app/ActivityThread;") != nullptr) return;

  // 新 VM 引导：消息循环 VM 侧状态复位（跨考试/测试运行不残留）
  // PMS 注册表/资源表缓存同口径复位（根因修复：注册表值 = GC 钉住对象，
  // 跨 VM 残留 = 旧堆销毁后悬挂指针——PMGetProviderInfo/resolveContentProvider
  // 解引用 SEGV。新 VM 引导全量重建，不残留）
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_uptime_anchor_us = 0;
    g_provider_registry.clear();
    g_resources_by_apk.clear();
  }
  // Context 服务桥单例（PM/ApplicationInfo/Resources）同口径复位：新 VM 由
  // semface/测试装配重新落点，避免悬挂旧堆指针
  SetContextResources(nullptr);
  SetContextPackageManager(nullptr);
  SetContextApplicationInfo(nullptr);
  // Thread.sleep 泵点接线（builtins MessagePump -> 本 TU 消息泵）
  SetMessagePump([](VMState& s, std::string* e) { return PumpLooperQueues(s, e); });
  // framework 私有 native 面（VmLooper/VmHost* 等）挂到 core 分发器。
  SetFrameworkNativeBinder(BindFrameworkNativeIntrinsics);

  std::vector<VClass*> all;
  VClass* object = linker->FindClass("Ljava/lang/Object;");
  VClass* class_class = linker->FindClass("Ljava/lang/Class;");
  if (object == nullptr || class_class == nullptr) return;

  const uint32_t ctor = kAccPublic | kAccConstructor;
  const uint32_t prot = kAccProtected;
  const uint32_t pub = kAccPublic;
  const uint32_t stat = kAccPublic | kAccStatic;
  const uint32_t pub_final = kAccPublic | kAccFinal;

  (void)RegisterApplicationBuiltins(linker, all, object, ctor, prot, pub, stat);
  RegisterContentResourcesBuiltins(linker, all, object, ctor, pub, stat);
  RegisterSqliteBuiltins(linker, all, object, pub, stat);
  {
    VClass* vm_resources = MakeClass(
        linker, &all, "Landroid/content/res/VmResources;", object, 0,
        pub | kAccFinal);
    if (vm_resources != nullptr) {
      AddIntrinsicMethod(vm_resources, "getString",
                         {"Landroid/content/res/Resources;", "I"},
                         "Ljava/lang/String;", stat,
                         VmResGetString);
      AddIntrinsicMethod(vm_resources, "getColor",
                         {"Landroid/content/res/Resources;", "I"}, "I", stat,
                         VmResGetColor);
      AddIntrinsicMethod(vm_resources, "getDimension",
                         {"Landroid/content/res/Resources;", "I"}, "F", stat,
                         VmResGetDimension);
      AddIntrinsicMethod(vm_resources, "getDimensionPixelOffset",
                         {"Landroid/content/res/Resources;", "I"}, "I", stat,
                         VmResGetDimensionPx);
      AddIntrinsicMethod(vm_resources, "getDimensionPixelSize",
                         {"Landroid/content/res/Resources;", "I"}, "I", stat,
                         VmResGetDimensionPx);
      AddIntrinsicMethod(vm_resources, "getInteger",
                         {"Landroid/content/res/Resources;", "I"}, "I", stat,
                         VmResGetInteger);
      AddIntrinsicMethod(vm_resources, "getBoolean",
                         {"Landroid/content/res/Resources;", "I"}, "Z", stat,
                         VmResGetBoolean);
      AddIntrinsicMethod(vm_resources, "openRawFd",
                         {"Landroid/content/res/Resources;", "I"}, "[J", stat,
                         VmResOpenRawFd);
      AddIntrinsicMethod(
          vm_resources, "getAppResources", {"Landroid/content/Context;"},
          "Landroid/content/res/Resources;", stat, CtxGetResources);
    }
    VClass* vm_class_loader =
        MakeClass(linker, &all, "Landroid/content/VmClassLoader;",
                  object, 0, pub_final);
    if (vm_class_loader != nullptr) {
      AddIntrinsicMethod(vm_class_loader, "get", {},
                         "Ljava/lang/ClassLoader;", stat,
                         VmClassLoaderGet);
    }
  }
  // Vm seam 类（VmIdentity/VmServices）：与 RegisterBridgeOnlySeams 同口径登记，
  // 保证非 bridge-boot 引导（android-base.apk）下内建实现不被 runtime-lib DEX 的
  // native 声明版本遮蔽（否则 guest .so 经 JNI 回调时报 UnsatisfiedLinkError）。
  {
    VClass* vm_identity = MakeClass(
        linker, &all, "Landroid/content/VmIdentity;", object, 0, pub_final);
    if (vm_identity != nullptr) {
      AddIntrinsicMethod(vm_identity, "packageName", {},
                         "Ljava/lang/String;", stat, HostIdentityPackageName);
    }
    VClass* vm_services = MakeClass(
        linker, &all, "Landroid/content/VmServices;", object, 0, pub_final);
    if (vm_services != nullptr) {
      AddIntrinsicMethod(vm_services, "getWindowManager", {},
                         "Landroid/view/WindowManager;", stat,
                         HostServicesWindowManager);
      AddIntrinsicMethod(vm_services, "getAudioManager", {},
                         "Landroid/media/AudioManager;", stat,
                         HostServicesAudioManager);
    }
  }
  VClass* view_group = RegisterViewDomainBuiltins(
      linker, all, object, ctor, prot, pub, stat);
  RegisterOsPlatformBuiltins(linker, all, object, ctor, pub, stat, pub_final,
                             view_group);
  // android.net.* 连接性面（ConnectivityManager/NetworkInfo/Wifi*；宿主在线
  // 投影——TLS 上游网络初始化依赖，见 framework_net.cc）
  RegisterNetworkBuiltins(linker, &all);

  for (VClass* k : all) {
    if (k != nullptr && class_class != nullptr) k->klass = class_class;
    linker->RegisterBuiltinClass(k);
  }
  AssertBuiltinRegistration(all, FrameworkBuiltinClassManifest(),
                            "RegisterFrameworkBuiltins");
  ApplyApiStubs(linker, /*dex_classes_only=*/false);
}

void RegisterBridgeOnlySeams(ClassLinker* linker) {
  VClass* object = linker->FindClass("Ljava/lang/Object;");
  VClass* class_class = linker->FindClass("Ljava/lang/Class;");
  if (object == nullptr || class_class == nullptr) return;
  std::vector<VClass*> all;
  const uint32_t pub = kAccPublic;
  const uint32_t stat = kAccPublic | kAccStatic;
  const uint32_t pub_final = pub | kAccFinal;

  VClass* vm_resources = MakeClass(
      linker, &all, "Landroid/content/res/VmResources;", object, 0,
      pub_final);
  if (vm_resources != nullptr) {
    AddIntrinsicMethod(vm_resources, "getString",
                       {"Landroid/content/res/Resources;", "I"},
                       "Ljava/lang/String;", stat,
                       VmResGetString);
    AddIntrinsicMethod(vm_resources, "getColor",
                       {"Landroid/content/res/Resources;", "I"}, "I", stat,
                       VmResGetColor);
    AddIntrinsicMethod(vm_resources, "getDimension",
                       {"Landroid/content/res/Resources;", "I"}, "F", stat,
                       VmResGetDimension);
    AddIntrinsicMethod(vm_resources, "getDimensionPixelOffset",
                       {"Landroid/content/res/Resources;", "I"}, "I", stat,
                       VmResGetDimensionPx);
    AddIntrinsicMethod(vm_resources, "getDimensionPixelSize",
                       {"Landroid/content/res/Resources;", "I"}, "I", stat,
                       VmResGetDimensionPx);
    AddIntrinsicMethod(vm_resources, "getInteger",
                       {"Landroid/content/res/Resources;", "I"}, "I", stat,
                       VmResGetInteger);
    AddIntrinsicMethod(vm_resources, "getBoolean",
                       {"Landroid/content/res/Resources;", "I"}, "Z", stat,
                       VmResGetBoolean);
    AddIntrinsicMethod(vm_resources, "openRawFd",
                       {"Landroid/content/res/Resources;", "I"}, "[J", stat,
                       VmResOpenRawFd);
    AddIntrinsicMethod(
        vm_resources, "getAppResources", {"Landroid/content/Context;"},
        "Landroid/content/res/Resources;", stat, CtxGetResources);
  }
  VClass* vm_class_loader =
      MakeClass(linker, &all, "Landroid/content/VmClassLoader;", object,
                0, pub_final);
  if (vm_class_loader != nullptr) {
    AddIntrinsicMethod(vm_class_loader, "get", {},
                       "Ljava/lang/ClassLoader;", stat,
                       VmClassLoaderGet);
  }

  VClass* vm_process =
      MakeClass(linker, &all, "Landroid/os/VmProcess;", object, 0, pub_final);
  if (vm_process != nullptr) {
    AddIntrinsicMethod(vm_process, "myPid", {}, "I", stat, ProcessMyPid);
    AddIntrinsicMethod(vm_process, "myTid", {}, "I", stat, ProcessMyTid);
    AddIntrinsicMethod(vm_process, "killProcess", {"I"}, "V", stat, ProcessKillProcess);
    AddIntrinsicMethod(vm_process, "myUid", {}, "I", stat, ProcessMyUid);
    AddIntrinsicMethod(vm_process, "myProcessName", {}, "Ljava/lang/String;", stat,
                       AppGetProcessName);
    AddIntrinsicMethod(vm_process, "currentProcessName", {},
                       "Ljava/lang/String;", stat,
                       [](VMState& state, VObject*, const Value*, size_t, bool* ok) {
                         *ok = true;
                         Value result{};
                         const std::string& name = state.guest.services.current_process_name;
                         if (!name.empty()) {
                           result.ref = reinterpret_cast<ObjHeader*>(
                               state.linker->AllocString(std::u16string(
                                   name.begin(), name.end())));
                         }
                         return result;
                       });
    AddIntrinsicMethod(vm_process, "myUserHandle", {}, "Landroid/os/UserHandle;",
                       stat, ProcessMyUserHandle);
    AddIntrinsicMethod(vm_process, "setThreadPriority", {"I"}, "V", stat,
                       ProcessSetThreadPriority);
    AddIntrinsicMethod(vm_process, "setThreadPriority", {"I", "I"}, "V", stat,
                       ProcessSetThreadPriorityForTid);
    AddIntrinsicMethod(vm_process, "getThreadPriority", {"I"}, "I", stat,
                       ProcessGetThreadPriority);
  }

  VClass* vm_identity = MakeClass(
      linker, &all, "Landroid/content/VmIdentity;", object, 0, pub_final);
  if (vm_identity != nullptr) {
    AddIntrinsicMethod(vm_identity, "packageName", {},
                       "Ljava/lang/String;", stat, HostIdentityPackageName);
  }

  VClass* vm_services = MakeClass(
      linker, &all, "Landroid/content/VmServices;", object, 0, pub_final);
  if (vm_services != nullptr) {
    AddIntrinsicMethod(vm_services, "getWindowManager", {},
                       "Landroid/view/WindowManager;", stat,
                       HostServicesWindowManager);
    AddIntrinsicMethod(vm_services, "getAudioManager", {},
                       "Landroid/media/AudioManager;", stat,
                       HostServicesAudioManager);
  }

  VClass* host_activity = MakeClass(
      linker, &all, "Landroid/app/VmHostActivity;", object, 0, pub_final);
  if (host_activity != nullptr) {
    AddIntrinsicMethod(host_activity, "getWindow",
                       {"Landroid/app/Activity;"}, "Landroid/view/Window;",
                       stat, VmHostActivityGetWindow);
    AddIntrinsicMethod(host_activity, "getApplication",
                       {"Landroid/app/Activity;"}, "Landroid/app/Application;",
                       stat, VmHostActivityGetApplication);
    AddIntrinsicMethod(host_activity, "setContentView",
                       {"Landroid/app/Activity;", "I"}, "V", stat,
                       VmHostActivitySetContentView);
    AddIntrinsicMethod(host_activity, "startActivity",
                       {"Landroid/app/Activity;", "Landroid/content/Intent;"},
                       "V", stat, VmHostActivityStartActivity);
    AddIntrinsicMethod(host_activity, "finish", {"Landroid/app/Activity;"},
                       "V", stat, VmHostActivityFinish);
    AddIntrinsicMethod(host_activity, "getProcessName", {},
                       "Ljava/lang/String;", stat, VmHostActivityGetProcessName);
  }

  VClass* vm_fragment =
      MakeClass(linker, &all, "Landroid/app/VmFragment;", object, 0, pub_final);
  if (vm_fragment != nullptr) {
    AddIntrinsicMethod(vm_fragment, "managerFor",
                       {"Landroid/app/Activity;"},
                       "Landroid/app/FragmentManager;", stat,
                       VmFragmentManagerForActivity);
  }

  VClass* vm_fonts =
      MakeClass(linker, &all, "Landroid/graphics/VmHostFonts;", object, 0, pub);
  if (vm_fonts != nullptr) {
    AddIntrinsicMethod(vm_fonts, "available", {}, "Z", stat, VmHostFontsAvailable);
    AddIntrinsicMethod(vm_fonts, "createFromFamily",
                       {"Ljava/lang/String;", "I"}, "J", stat,
                       VmHostFontsCreateFromFamily);
    AddIntrinsicMethod(vm_fonts, "createFromFile",
                       {"Ljava/lang/String;", "I"}, "J", stat,
                       VmHostFontsCreateFromFile);
    AddIntrinsicMethod(vm_fonts, "materializeAssetFont",
                       {"Ljava/lang/String;"}, "Ljava/lang/String;", stat,
                       VmHostFontsMaterializeAssetFont);
    AddIntrinsicMethod(vm_fonts, "restyle", {"J", "I"}, "J", stat,
                       VmHostFontsRestyle);
    AddIntrinsicMethod(vm_fonts, "createFromResource", {"I", "I"}, "J", stat,
                       VmHostFontsCreateFromResource);
    AddIntrinsicMethod(vm_fonts, "measureText",
                       {"J", "Ljava/lang/String;", "F"}, "F", stat,
                       VmHostFontsMeasureText);
    AddIntrinsicMethod(vm_fonts, "fontMetrics", {"J", "F", "[I"}, "Z", stat,
                       VmHostFontsFontMetrics);
  }

  // VmViewHost is not registered in the bridge-only C++ class path.
  VClass* vm_view_host = nullptr;
  if (vm_view_host != nullptr) {
    AddIntrinsicMethod(
        vm_view_host, "requestLayout", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) return Value{};
          return ViewRequestLayout(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "invalidate", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) return Value{};
          return ViewInvalidate(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "measureHost", {"Landroid/view/View;", "I", "I"}, "V",
        stat,
        [](VMState&, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 3) {
            SyncHostViewMeasure(
                IntrinsicViewArg(args, n), args[1].i, args[2].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "post",
        {"Landroid/view/View;", "Ljava/lang/Runnable;", "J", "Z"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          Value call[2] = {args[1], args[2]};
          return ViewPost(state, view, call, 2, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "removeCallbacks",
        {"Landroid/view/View;", "Ljava/lang/Runnable;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewRemoveCallbacks(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "isFocused", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = IsViewFocused(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        vm_view_host, "hasWindowFocus", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewHasWindowFocus(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "setEnabled", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewEnabled(state, IntrinsicViewArg(args, n), args[1].i != 0);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "setClickableListener",
        {"Landroid/view/View;", "Landroid/view/View$OnClickListener;"}, "V",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnClickListener(
              state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "setLongClickableListener",
        {"Landroid/view/View;", "Landroid/view/View$OnLongClickListener;"}, "V",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnLongClickListener(
              state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "setSelected", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            Value value = args[1];
            ViewSetSelected(
                state, IntrinsicViewArg(args, n), &value, 1, ok);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "isSelected", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i =
              IsViewSelected(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        vm_view_host, "setActivated", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            Value value = args[1];
            ViewSetActivated(
                state, IntrinsicViewArg(args, n), &value, 1, ok);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "isActivated", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i =
              IsViewActivated(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        vm_view_host, "setContentDescription",
        {"Landroid/view/View;", "Ljava/lang/CharSequence;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetContentDescription(
              state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "setBackground",
        {"Landroid/view/View;", "Landroid/graphics/drawable/Drawable;"}, "V",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewBackgroundDrawable(
                state, IntrinsicViewArg(args, n), args[1].ref);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "getBackground", {"Landroid/view/View;"},
        "Landroid/graphics/drawable/Drawable;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.ref =
              GetViewBackgroundDrawable(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        vm_view_host, "setBackgroundResource",
        {"Landroid/view/View;", "I"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewBackgroundResource(
                state, IntrinsicViewArg(args, n), args[1].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "setImportantForAccessibility",
        {"Landroid/view/View;", "I"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewImportantForAccessibility(
                state, IntrinsicViewArg(args, n), args[1].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "getImportantForAccessibility",
        {"Landroid/view/View;"}, "I", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewImportantForAccessibility(
              state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        vm_view_host, "setAccessibilityLiveRegion",
        {"Landroid/view/View;", "I"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewAccessibilityLiveRegion(
                state, IntrinsicViewArg(args, n), args[1].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "getAccessibilityLiveRegion",
        {"Landroid/view/View;"}, "I", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewAccessibilityLiveRegion(
              state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        vm_view_host, "setFitsSystemWindows",
        {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewFitsSystemWindows(
                state, IntrinsicViewArg(args, n), args[1].i != 0);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        vm_view_host, "getFitsSystemWindows",
        {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewFitsSystemWindows(
              state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        vm_view_host, "setOnApplyWindowInsetsListener",
        {"Landroid/view/View;", "Landroid/view/View$OnApplyWindowInsetsListener;"},
        "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnApplyWindowInsetsListener(
              state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "requestApplyInsets", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewRequestApplyInsets(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "getRootWindowInsets", {"Landroid/view/View;"},
        "Landroid/view/WindowInsets;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewGetRootWindowInsets(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        vm_view_host, "clearAnimation", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewClearAnimation(state, view, args + 1, n - 1, ok);
        });
  }

  RegisterSqliteBuiltins(linker, all, object, pub, stat);
  for (VClass* klass : all) {
    klass->klass = class_class;
    linker->RegisterBuiltinClass(klass);
  }
}

namespace {

std::pair<std::string, std::string> ConsumePendingExceptionText(VMState& state) {
  ObjHeader* exception = state.pending_exception;
  std::string descriptor =
      exception != nullptr && exception->klass != nullptr
          ? exception->klass->descriptor
          : "Ljava/lang/Throwable;";
  std::string message;
  if (exception != nullptr && exception->klass != nullptr) {
    VObject* object = reinterpret_cast<VObject*>(exception);
    for (VClass* klass = object->klass; klass != nullptr && message.empty();
         klass = klass->super_class) {
      for (const VField& field : klass->instance_fields) {
        if (field.name != "detailMessage") continue;
        ObjHeader* string = GetRefField(object, field.offset);
        if (string != nullptr) message = static_cast<VString*>(string)->ToModifiedUtf8();
        break;
      }
    }
  }
  state.ClearException();
  return {std::move(descriptor), std::move(message)};
}

}  // namespace

bool PumpLooperQueues(VMState& state, std::string* error) {
  return PumpLooperQueuesCount(state, error, nullptr);
}

bool PumpLooperQueuesCount(VMState& state, std::string* error, size_t* dispatched) {
  std::string local;
  if (PumpQueues(state, &local, false, dispatched)) return true;
  std::string diag = local;
  if (state.HasPendingException()) {
    auto [descriptor, message] = ConsumePendingExceptionText(state);
    diag = "guest exception " + descriptor + ": " + message;
  }
  if (error != nullptr) *error = diag;
  return false;
}

bool PumpLooperQueuesRealtime(VMState& state, std::string* error, size_t* dispatched) {
  return PumpLooperQueuesRealtimeBudget(state, error, dispatched, 1024, false);
}

bool PumpLooperQueuesRealtimeBudget(VMState& state, std::string* error,
                                    size_t* dispatched, size_t max_messages,
                                    bool time_budget) {
  std::string local;
  if (PumpQueuesRealtimeBudget(state, &local, dispatched, max_messages, time_budget)) {
    return true;
  }
  std::string diag = local;
  if (state.HasPendingException()) {
    auto [descriptor, message] = ConsumePendingExceptionText(state);
    diag = "guest exception " + descriptor +
           (message.empty() ? "" : ": " + message);
#if defined(__ANDROID__)
    for (size_t i = 0; i < state.last_throw_backtrace.size() && i < 12; i++) {
    }
#endif
  }
  if (error != nullptr) *error = diag;
  return false;
}

bool DispatchGuestChoreographerFrame(VMState& state, int64_t frame_time_nanos,
                                     bool* has_pending) {
  if (has_pending != nullptr) *has_pending = false;
  ClassLinker* linker = state.linker;
  if (linker == nullptr) return false;
  VClass* klass = linker->FindClass("Landroid/view/Choreographer;");
  if (klass == nullptr) {
    if (state.HasPendingException()) state.ClearException();
    return false;
  }
  VMethod* dispatch = nullptr;
  for (VMethod& candidate : klass->direct_methods) {
    if (candidate.name == "dispatchMainFrame" && candidate.IsStatic() &&
        candidate.param_types.size() == 1 && candidate.param_types[0] == "J" &&
        candidate.return_type == "Z") {
      dispatch = &candidate;
      break;
    }
  }
  static int choreo_diag = 0;
  static bool choreo_null_logged = false;
  if (dispatch == nullptr) {
    if (!choreo_null_logged) {
      choreo_null_logged = true;
    }
    return false;
  }
  Value args[1]{};
  args[0].l = frame_time_nanos;
  Value result{};
  bool invoked = InvokeMethod(state, dispatch, args, 1, &result);
  if (choreo_diag < 12) {
    ++choreo_diag;
  }
  if (!invoked) {
    std::string diag;
    if (state.HasPendingException()) {
      auto [descriptor, message] = ConsumePendingExceptionText(state);
      diag = "guest exception " + descriptor +
             (message.empty() ? "" : ": " + message);
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "DexVmChoreographer", "%s",
                          diag.c_str());
      for (size_t i = 0;
           i < state.last_throw_backtrace.size() && i < 12; i++) {
        __android_log_print(ANDROID_LOG_INFO, "DexVmChoreographer", "  at %s",
                            state.last_throw_backtrace.get()[i].c_str());
      }
#endif
    }
    return false;
  }
  if (has_pending != nullptr) *has_pending = result.i != 0;
  return true;
}

bool PumpAllLooperQueues(VMState& state, std::string* error) {
  std::string local;
  if (PumpQueues(state, &local, /*all_loopers=*/true)) return true;
  std::string diag = local;
  if (state.HasPendingException()) {
    auto [descriptor, message] = ConsumePendingExceptionText(state);
    diag = "guest exception " + descriptor + ": " + message;
  }
  if (error != nullptr) *error = diag;
  return false;
}

#if NESTVM_VIEW_DIAG
// 取证用：判定某个 intrinsic 是否为「默认返回」族（no-op / 0 / null），
// 即 api_stubs.inc 补桩与显式空实现共用的落点。
bool IsDefaultReturnIntrinsic(IntrinsicFn fn) {
  return fn == NoOp || fn == ReturnZeroInt || fn == ReturnNull ||
         fn == ReturnZeroFloat || fn == ReturnZeroLong || fn == ReturnZeroDouble;
}
#endif


void InitializeGuestAppClassLoader(VMState& state, VObject* loader,
                                   const std::string& apk_path,
                                   const std::string& native_lib_dir) {
  if (loader == nullptr || state.linker == nullptr) return;
  // AOSP BaseDexClassLoader 构造：DexPathList 保存 nativeLibraryDirectories，
  // ClassLoader.findLibrary 从这些目录解析映射名。保持 VM 的 LoaderState 同步，
  // 否则 SecurityGuard 等按标准路径调用 getMethod("findLibrary") 会拿到 null。
  if (!native_lib_dir.empty()) {
    if (classpath::LoaderState* st = state.linker->loaders().Lookup(loader)) {
      if (st->native_library_path.empty()) st->native_library_path = native_lib_dir;
    }
  }
  VClass* dpl_cls = state.linker->FindClass("Ldalvik/system/DexPathList;");
  if (dpl_cls == nullptr) return;
  VObject* dpl = state.linker->AllocObject(dpl_cls);
  if (dpl == nullptr) return;
  VClass* obj_cls = state.linker->FindClass("Ljava/lang/Object;");
  VClass* obj_arr_cls = obj_cls != nullptr ? state.linker->FindArrayClass(obj_cls) : nullptr;
  VClass* elem_cls = state.linker->FindClass("Ldalvik/system/DexPathList$Element;");
  VClass* elem_arr_cls = elem_cls != nullptr ? state.linker->FindArrayClass(elem_cls) : nullptr;
  VArray* elements =
      elem_arr_cls != nullptr ? state.linker->AllocArray(elem_arr_cls, 1) : nullptr;
  VObject* element = nullptr;
  if (elem_cls != nullptr) {
    element = state.linker->AllocObject(elem_cls);
  }
  // AOSP API 26+ Element：path/zip 是 java.io.File，dexFile 是 dalvik.system.DexFile。
  VObject* apk_file = nullptr;
  {
    std::u16string u(apk_path.begin(), apk_path.end());
    VString* s = state.linker->AllocString(u);
    if (s != nullptr) {
      Value arg{};
      arg.ref = s;
      bool file_ok = true;
      apk_file = NewLibObject(state, "Ljava/io/File;", {"Ljava/lang/String;"}, &arg, 1,
                              &file_ok);
    }
  }
  VObject* dex_obj = nullptr;
  if (VClass* dex_cls = state.linker->FindClass("Ldalvik/system/DexFile;")) {
    if (state.linker->InitializeClass(dex_cls, &state)) {
      dex_obj = state.linker->AllocObject(dex_cls);
    }
  }
  if (elem_cls != nullptr && element != nullptr) {
    for (const VField& f : elem_cls->instance_fields) {
      ObjHeader* ref = nullptr;
      if (f.name == "path" || f.name == "zip") {
        ref = reinterpret_cast<ObjHeader*>(apk_file);
      } else if (f.name == "dexFile") {
        ref = reinterpret_cast<ObjHeader*>(dex_obj);
      } else if (f.name == "isPrimitive") {
        int32_t zero = 0;
        std::memcpy(element->field_data() + f.offset, &zero, sizeof(zero));
        continue;
      }
      if (ref != nullptr) {
        std::memcpy(element->field_data() + f.offset, &ref, sizeof(ref));
      }
    }
  }
  if (elements != nullptr && element != nullptr) {
    ObjHeader* ref = reinterpret_cast<ObjHeader*>(element);
    std::memcpy(elements->data(), &ref, sizeof(ref));
  }
  // AOSP DexPathList.nativeLibraryDirectories 是 List<File>（非数组）。
  VObject* native_dirs = nullptr;
  {
    bool ok = true;
    native_dirs = NewLibObject(state, "Ljava/util/ArrayList;", {}, nullptr, 0, &ok);
    if (native_dirs != nullptr && !native_lib_dir.empty() && apk_file != nullptr) {
      std::u16string u(native_lib_dir.begin(), native_lib_dir.end());
      if (VString* ns = state.linker->AllocString(u)) {
        Value arg{};
        arg.ref = ns;
        bool dir_ok = true;
        VObject* dir_file =
            NewLibObject(state, "Ljava/io/File;", {"Ljava/lang/String;"}, &arg, 1, &dir_ok);
        if (dir_file != nullptr) {
          Value add_arg{};
          add_arg.ref = dir_file;
          Value add_ret{};
          InvokeVirtualByName(state, native_dirs, "add", {"Ljava/lang/Object;"}, "Z",
                              &add_arg, 1, &add_ret);
        }
      }
    }
  }
  VObject* sys_native_dirs = nullptr;
  {
    bool ok = true;
    sys_native_dirs = NewLibObject(state, "Ljava/util/ArrayList;", {}, nullptr, 0, &ok);
  }
  VArray* native_elements =
      obj_arr_cls != nullptr ? state.linker->AllocArray(obj_arr_cls, 0) : nullptr;
  for (const VField& f : dpl_cls->instance_fields) {
    ObjHeader* ref = nullptr;
    if (f.name == "definingContext") {
      ref = reinterpret_cast<ObjHeader*>(loader);
    } else if (f.name == "dexElements") {
      ref = reinterpret_cast<ObjHeader*>(elements);
    } else if (f.name == "nativeLibraryDirectories") {
      ref = reinterpret_cast<ObjHeader*>(native_dirs);
    } else if (f.name == "nativeLibraryPathElements") {
      ref = reinterpret_cast<ObjHeader*>(native_elements);
    } else if (f.name == "systemNativeLibraryDirectories") {
      ref = reinterpret_cast<ObjHeader*>(sys_native_dirs);
    }
    if (ref != nullptr) {
      std::memcpy(dpl->field_data() + f.offset, &ref, sizeof(ref));
    }
  }
  // BaseDexClassLoader.pathList @8 (inherits ClassLoader.parent @0).
  VClass* k = loader->klass;
  for (VClass* c = k; c != nullptr; c = c->super_class) {
    for (const VField& f : c->instance_fields) {
      if (f.name == "pathList") {
        ObjHeader* ref = reinterpret_cast<ObjHeader*>(dpl);
        std::memcpy(loader->field_data() + f.offset, &ref, sizeof(ref));
      }
    }
  }
  // DexPathList.Element.dexFile ↔ LoaderState 现有 dex 的绑定（动态注入/合并
  // dexElements 后可按元素恢复类查找顺序）。
  if (dex_obj != nullptr) {
    if (classpath::LoaderState* st = state.linker->loaders().Lookup(loader)) {
      if (!st->dex_files.empty()) {
        state.linker->loaders().BindDexFileObject(dex_obj, st->dex_files.front());
      }
    }
  }
  if (state.heap != nullptr) {
    state.heap->Pin(dpl);
    if (elements != nullptr) state.heap->Pin(elements);
    if (element != nullptr) state.heap->Pin(element);
  }
}

}  // namespace nestvm::runtime
