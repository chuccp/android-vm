// Activity, Window, Application and Instrumentation semantics.

#include "framework/intrinsics/framework_app_common.h"
#include "runtime_lib/diag_log.h"
#include "core/builtins_api/classloader.h"
#include "core/exception.h"
#include "hostbridge/host_values.h"
#include "hostbridge/display_metrics.h"
#include "framework/intrinsics/framework_dialog.h"

namespace nestvm::runtime {
using namespace object_access;


// ---- android.content.Context ----

// getPackageName：mBase 链向下取首个非空 mPackageName（AOSP ContextWrapper 委派）。
Value CtxGetPackageName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VObject* c = self;
  while (c != nullptr) {
    VField* name_f = FindInstanceField(c->klass, "mPackageName");
    if (name_f != nullptr) {
      ObjHeader* s = GetRefField(c, name_f->offset);
      if (s != nullptr) {
        r.ref = s;
        return r;
      }
    }
    VField* base_f = FindInstanceField(c->klass, "mBase");
    c = base_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(c, base_f->offset)) : nullptr;
  }
  std::string fallback = ContextPackageName();
  if (fallback.empty()) fallback = state.guest.services.current_process_name;
  if (!fallback.empty()) {
    std::u16string u;
    u.reserve(fallback.size());
    for (char ch : fallback) u.push_back(static_cast<char16_t>(static_cast<unsigned char>(ch)));
    r.ref = state.linker->AllocString(u);
    return r;
  }
  r.ref = state.linker->AllocString(u"");
  return r;
}

// createPackageContext(packageName, flags)：同包返回当前 Context（AOSP 对自身
// 包的 ContextImpl 等价面；SoLoader.ApplicationSoSource 刷新 nativeLibraryDir
// 依赖此语义，此前 ThrowUnsupported 导致 Fresco NativeMemoryChunk <clinit> 失败）。
// 其余包：无跨包 ContextImpl 承载，按 AOSP 未安装包语义抛 NameNotFoundException。
Value CtxCreatePackageContext(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    ThrowNullPointerException(state, "packageName == null");
    *ok = false;
    return Value{};
  }
  std::string pkg = static_cast<VString*>(args[0].ref)->ToModifiedUtf8();
  bool own_ok = true;
  Value own = CtxGetPackageName(state, self, nullptr, 0, &own_ok);
  std::string own_pkg =
      (own.ref != nullptr) ? static_cast<VString*>(own.ref)->ToModifiedUtf8() : std::string();
  if (!pkg.empty() && pkg == own_pkg) {
    Value r{};
    r.ref = reinterpret_cast<ObjHeader*>(self);
    return r;
  }
  state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;", pkg);
  *ok = false;
  return Value{};
}

namespace {

bool PermissionArgument(VMState& state, const Value* args, size_t n,
                        std::string* permission) {
  if (n < 1 || args[0].ref == nullptr) {
    ThrowNullPointerException(state, "permission == null");
    return false;
  }
  *permission =
      reinterpret_cast<VString*>(args[0].ref)->ToModifiedUtf8();
  return true;
}

Value CheckPermission(VMState& state, const Value* args, size_t n, bool* ok) {
  *ok = true;
  std::string permission;
  Value result{};
  result.i = -1;  // PERMISSION_DENIED
  if (!PermissionArgument(state, args, n, &permission)) {
    *ok = false;
    return result;
  }
  result.i = ContextHasPermission(permission) ? 0 : -1;
  return result;
}

Value CheckPermissionForIdentity(VMState& state, const Value* args, size_t n,
                                 bool* ok) {
  *ok = true;
  std::string permission;
  Value result{};
  result.i = -1;
  if (!PermissionArgument(state, args, n, &permission)) {
    *ok = false;
    return result;
  }
  if (n < 3) {
    ThrowIllegalArgumentException(state, "checkPermission: pid/uid required");
    *ok = false;
    return result;
  }
  result.i = ContextPermissionAllows(
                 permission, static_cast<uint32_t>(args[1].i),
                 static_cast<uint32_t>(args[2].i))
                 ? 0
                 : -1;
  return result;
}

Value EnforcePermission(VMState& state, const Value* args, size_t n,
                        size_t message_index, bool check_identity, bool* ok) {
  *ok = true;
  std::string permission;
  if (!PermissionArgument(state, args, n, &permission)) {
    *ok = false;
    return Value{};
  }
  const bool allowed =
      check_identity
          ? (n >= 4 &&
             ContextPermissionAllows(permission,
                                     static_cast<uint32_t>(args[1].i),
                                     static_cast<uint32_t>(args[2].i)))
          : ContextHasPermission(permission);
  if (allowed) return Value{};
  std::string message = "Permission denial: " + permission;
  if (message_index < n && args[message_index].ref != nullptr) {
    message =
        reinterpret_cast<VString*>(args[message_index].ref)->ToModifiedUtf8();
  }
  ThrowSecurityException(state, message);
  *ok = false;
  return Value{};
}

}  // namespace

Value CtxCheckSelfPermission(VMState& state, VObject*, const Value* args,
                             size_t n, bool* ok) {
  return CheckPermission(state, args, n, ok);
}

Value CtxCheckCallingOrSelfPermission(VMState& state, VObject*,
                                      const Value* args, size_t n, bool* ok) {
  return CheckPermission(state, args, n, ok);
}

Value CtxCheckCallingPermission(VMState& state, VObject*, const Value* args,
                                size_t n, bool* ok) {
  return CheckPermission(state, args, n, ok);
}

Value CtxCheckPermission(VMState& state, VObject*, const Value* args,
                         size_t n, bool* ok) {
  return CheckPermissionForIdentity(state, args, n, ok);
}

Value CtxEnforceCallingOrSelfPermission(VMState& state, VObject*,
                                        const Value* args, size_t n, bool* ok) {
  return EnforcePermission(state, args, n, 1, false, ok);
}

Value CtxEnforcePermission(VMState& state, VObject*, const Value* args,
                           size_t n, bool* ok) {
  return EnforcePermission(state, args, n, 3, true, ok);
}

Value CtxRevokeSelfPermissionOnKill(VMState& state, VObject*,
                                    const Value* args, size_t n, bool* ok) {
  *ok = true;
  std::string permission;
  if (!PermissionArgument(state, args, n, &permission)) {
    *ok = false;
    return Value{};
  }
  ScheduleContextPermissionRevocation(permission);
  return Value{};
}

Value CtxRevokeSelfPermissionsOnKill(VMState& state, VObject*,
                                     const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    ThrowNullPointerException(state, "permissions == null");
    *ok = false;
    return Value{};
  }
  Value array_value{};
  if (!InvokeVirtualNamed(state,
                          reinterpret_cast<VObject*>(args[0].ref), "toArray",
                          {}, "[Ljava/lang/Object;", nullptr, 0,
                          &array_value) ||
      array_value.ref == nullptr) {
    *ok = false;
    return Value{};
  }
  VArray* permissions = reinterpret_cast<VArray*>(array_value.ref);
  for (int32_t index = 0; index < permissions->length; ++index) {
    ObjHeader* element = nullptr;
    std::memcpy(&element,
                permissions->data() + static_cast<size_t>(index) * sizeof(element),
                sizeof(element));
    if (element == nullptr) {
      ThrowNullPointerException(state, "permission == null");
      *ok = false;
      return Value{};
    }
    ScheduleContextPermissionRevocation(
        reinterpret_cast<VString*>(element)->ToModifiedUtf8());
  }
  return Value{};
}

// getApplicationContext：mBase 链上首个非空 mApplicationContext，否则 self。
Value CtxGetApplicationContext(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VObject* c = self;
  while (c != nullptr) {
    VField* app_f = FindInstanceField(c->klass, "mApplicationContext");
    if (app_f != nullptr) {
      ObjHeader* s = GetRefField(c, app_f->offset);
      if (s != nullptr) {
        r.ref = s;
        return r;
      }
    }
    VField* base_f = FindInstanceField(c->klass, "mBase");
    c = base_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(c, base_f->offset)) : nullptr;
  }
  r.ref = self;
  return r;
}

Value CtxGetBaseContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* base_f = FindInstanceField(self->klass, "mBase");
  if (base_f != nullptr) r.ref = GetRefField(self, base_f->offset);
  return r;
}

// ---- android.content.ContextWrapper ----

Value CWInitBase(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    VField* base_f = FindInstanceField(self->klass, "mBase");
    if (base_f != nullptr) SetRefField(self, base_f->offset, args[0].ref);
  }
  return Value{};
}

// attachBaseContext(Context)：ContextWrapper 语义（mBase = base）。
Value CWAttachBaseContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* base_f = FindInstanceField(self->klass, "mBase");
    if (base_f != nullptr) SetRefField(self, base_f->offset, args[0].ref);
  }
  return Value{};
}

// startActivity(Intent[, Bundle])：Context / ContextWrapper 的非 Activity 实例
// （Application 等）在 AOSP 中同样通过 AMS 拉起目标 Activity；此前仅靠
// api_stubs.inc 的 NoOp 补桩，导致 Application.startActivity 静默丢弃 Intent。
Value CtxStartActivity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  if (args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "intent == null");
    *ok = false;
    return Value{};
  }
  Value intent{};
  intent.ref = args[0].ref;
  return ActStartActivityImpl(state, self, &intent, 1, ok);
}

// startActivities(Intent[], Bundle)：按 FIFO 依次落到启动队列（同 AOSP
// 逐条 startActivity 语义）。
Value CtxStartActivities(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VArray* arr = reinterpret_cast<VArray*>(args[0].ref);
  for (int32_t i = 0; i < arr->length; ++i) {
    Value elem{};
    ObjHeader* item = nullptr;
    std::memcpy(&item, arr->element(i), sizeof(item));
    elem.ref = item;
    if (elem.ref != nullptr) {
      Value ret = ActStartActivityImpl(state, self, &elem, 1, ok);
      if (!*ok) return ret;
    }
  }
  return Value{};
}

// ---- android.app.Activity ----

// attach(Context, ActivityThread, Instrumentation, Intent)：ActivityThread
// 驱动的最小 attach 语义（AOSP hidden attach 的收敛面，docs 19.3）。
// Java 字段遮蔽语义：框架字段按框架声明类解析。guest Activity 子类可以声明
// 与框架同名的实例字段（如 BaseActivity.mContentView），它和 Activity.mContentView
// 是两个不同的槽位；native 侧读写框架槽位时不能从动态子类开始找。
VField* FindActivityDeclaredField(VObject* activity, const char* name) {
  if (activity != nullptr && activity->klass != nullptr) {
    for (VClass* k = activity->klass; k != nullptr; k = k->super_class) {
      if (k->descriptor == "Landroid/app/Activity;") {
        for (VClass* d = k; d != nullptr; d = d->super_class) {
          for (VField& f : d->instance_fields) {
            if (f.name == name) return &f;
          }
        }
        return nullptr;
      }
    }
  }
  return activity != nullptr ? FindInstanceField(activity->klass, name) : nullptr;
}

Value ActAttach(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 1) {
    VField* base_f = FindInstanceField(self->klass, "mBase");
    if (base_f != nullptr) SetRefField(self, base_f->offset, args[0].ref);
    // AOSP Activity.attach -> attachBaseContext(base)：子类覆写（壳/SDK 初始化
    // 钩子）必须经虚分发执行（MainActivity 等在此构建 delegate）。
    VMethod probe;
    probe.name = "attachBaseContext";
    probe.param_types = {"Landroid/content/Context;"};
    probe.return_type = "V";
    if (VMethod* m = self->klass->FindInterfaceImpl(&probe)) {
      Value av[2] = {};
      av[0].ref = self;
      av[1].ref = args[0].ref;
      Value r{};
      if (!InvokeMethod(state, m, av, 2, &r)) {
        *ok = false;
        return Value{};
      }
    }
  }
  if (n >= 2) {
    VField* thread_f = FindActivityDeclaredField(self, "mActivityThread");
    if (thread_f != nullptr) SetRefField(self, thread_f->offset, args[1].ref);
  }
  if (n >= 3) {
    VField* instr_f = FindActivityDeclaredField(self, "mInstrumentation");
    if (instr_f != nullptr) SetRefField(self, instr_f->offset, args[2].ref);
  }
  if (n >= 4) {
    VField* intent_f = FindActivityDeclaredField(self, "mIntent");
    if (intent_f != nullptr) SetRefField(self, intent_f->offset, args[3].ref);
  }
  Value ignored{};
  if (!InvokeVirtualNamed(state, self, "ensureDefaultTitle", {}, "V", nullptr, 0, &ignored)) {
    if (state.HasPendingException()) state.ClearException();
  }
  return Value{};
}

Value ActGetWindow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

namespace {
void EnsureFrameworkActionBar(VMState& state, VObject* activity) {
  if (activity == nullptr || activity->klass == nullptr) return;
  VField* win_f = FindActivityDeclaredField(activity, "mWindow");
  VObject* window =
      win_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(activity, win_f->offset))
                       : nullptr;
  if (window == nullptr) {
    bool wok = true;
    Value w = ActGetWindow(state, activity, nullptr, 0, &wok);
    if (!wok || w.ref == nullptr) return;
    window = reinterpret_cast<VObject*>(w.ref);
  }
  Value ignored{};
  if (!InvokeVirtualNamed(state, window, "ensureActionBarForContent", {}, "V", nullptr, 0,
                          &ignored)) {
    if (state.HasPendingException()) state.ClearException();
  }
}
}  // namespace

Value ActSetContentView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 1) {
    VField* cv_f = FindActivityDeclaredField(self, "mContentView");
    if (cv_f != nullptr) SetRefField(self, cv_f->offset, args[0].ref);
    EnsureFrameworkActionBar(state, self);
  }
  return Value{};
}

// Activity.getWindow()：窗口对象单例（lib android.view.Window 面；窗口系统
// 归桥接层，getDecorView/setContentView 由 VM 覆写承接——见 BindWellKnownNatives）
Value ActGetWindow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* win_f = FindActivityDeclaredField(self, "mWindow");
  if (win_f == nullptr) return r;
  VObject* existing = reinterpret_cast<VObject*>(GetRefField(self, win_f->offset));
  if (existing != nullptr) {
#if defined(__ANDROID__)
    NESTVM_VERBOSE_LOGI("NestVmWindow", "getWindow act=%p reuse win=%p",
                        (void*)self, (void*)existing);
#endif
  NoteWindowOwner(state, existing, self);
    if (state.heap != nullptr) state.heap->Pin(existing);  // 侧表键：GC 根
    r.ref = existing;
    return r;
  }
  VClass* window_cls = state.linker->FindClass("Landroid/view/Window;");
  if (window_cls == nullptr || !CheckClassDefinition(state, window_cls) ||
      !state.linker->InitializeClass(window_cls, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/InternalError;", "android.view.Window missing");
    }
    *ok = false;
    return Value{};
  }
  VObject* window = state.linker->AllocObject(window_cls);
  if (window == nullptr) {
    ThrowOOM(state, "Activity.getWindow");
    *ok = false;
    return Value{};
  }
  SetRefField(self, win_f->offset, reinterpret_cast<ObjHeader*>(window));
  // AOSP PhoneWindow(context, ...)：Window 的 context 是所属 Activity。
  if (VField* ctx_f = FindInstanceField(window->klass, "mContext")) {
    SetRefField(window, ctx_f->offset, reinterpret_cast<ObjHeader*>(self));
  }
  if (VField* cb_f = FindInstanceField(window->klass, "mCallback")) {
    SetRefField(window, cb_f->offset, reinterpret_cast<ObjHeader*>(self));
  }
  // AOSP Activity.attach：Window.setCallback(this)——Activity 即 Window.Callback
  NoteWindowOwner(state, window, self);
  // Guest 侧表只存裸指针，GC 不扫 C++ 容器；窗口对象必须钉住，否则键地址
  // 被复用时侧表命中错误条目，decor 也可能随窗口一起被回收。
  if (state.heap != nullptr) state.heap->Pin(window);
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmWindow", "getWindow act=%p NEW win=%p", (void*)self,
                      (void*)window);
#endif
  r.ref = window;
  return r;
}

// Window.getDecorView()：decor View（宿主桥接物化面）；每窗口惰性单例。
// Window decor（AOSP PhoneWindow 形制）：decor FrameLayout + 内容父容器
// （android.R.id.content=0x01020002）。AppCompat createSubDecor 依赖该内容父
// 容器存在（window.findViewById(android.R.id.content)），随后把 subDecor 作为
// 窗口内容（window.setContentView）——本 VM 把窗口内容落回 Activity.mContentView
// （桥接出画的内容根）。
namespace {
constexpr int32_t kAndroidRIdContent = 0x01020002;

VObject* MakeGroup(VMState& state, const char* desc, VObject* context, int32_t id) {
  VClass* cls = state.linker->FindClass(desc);
  if (cls == nullptr || !CheckClassDefinition(state, cls) ||
      !state.linker->InitializeClass(cls, &state)) {
    state.ClearException();
    return nullptr;
  }
  VObject* v = state.linker->AllocObject(cls);
  if (v == nullptr) return nullptr;
  for (auto& m : cls->direct_methods) {
    if (m.name != "<init>") continue;
    Value cargs[3] = {};
    cargs[0].ref = v;
    size_t an = 1;
    bool match = m.param_types.empty();
    if (!match && m.param_types[0] == "Landroid/content/Context;") {
      cargs[1].ref = context;
      an = 2;
      match = m.param_types.size() == 1;
      if (!match && m.param_types.size() == 2 &&
          m.param_types[1] == "Landroid/util/AttributeSet;") {
        match = true;  // attrs null 面
      }
    }
    if (!match) continue;
    Value ret{};
    if (!InvokeMethod(state, &m, cargs, an, &ret)) {
      state.ClearException();
      continue;
    }
    if (id != 0) {
      if (VField* f = FindInstanceField(cls, "mId")) SetIField(v, f->offset, id);
    }
    return v;
  }
  return nullptr;
}

bool AddChildV(VMState& state, VObject* parent, VObject* child) {
  VMethod probe;
  probe.name = "addView";
  probe.param_types = {"Landroid/view/View;"};
  probe.return_type = "V";
  if (parent == nullptr || child == nullptr) return false;
  VMethod* m = parent->klass->FindInterfaceImpl(&probe);
  if (m == nullptr) {
#if defined(__ANDROID__)
    NESTVM_VERBOSE_LOGI("NestVmWinDiag", "AddChildV no method parent=%s",
                        parent->klass ? parent->klass->descriptor.c_str() : "?");
#endif
    return false;
  }
  Value av[2] = {};
  av[0].ref = parent;
  av[1].ref = reinterpret_cast<ObjHeader*>(child);
  Value r{};
  bool okv = InvokeMethod(state, m, av, 2, &r);
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmWinDiag", "AddChildV parent=%p(%s) child=%p(%s) ok=%d pending=%d",
                      (void*)parent, parent->klass ? parent->klass->descriptor.c_str() : "?",
                      (void*)child, child->klass ? child->klass->descriptor.c_str() : "?",
                      okv ? 1 : 0, state.HasPendingException() ? 1 : 0);
#endif
  if (state.HasPendingException()) state.ClearException();
  return okv;
}

bool IsActivityObject(VObject* o) {
  if (o == nullptr || o->klass == nullptr) return false;
  for (VClass* k = o->klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == "Landroid/app/Activity;") return true;
  }
  return false;
}

VObject* WindowOwnerActivity(VMState& state, VObject* window) {
  auto it = state.guest.activity.window_callback.find(reinterpret_cast<ObjHeader*>(window));
  if (it == state.guest.activity.window_callback.end()) return nullptr;
  VObject* cb = reinterpret_cast<VObject*>(it->second);
  // Dialog 窗口的 callback 是 Dialog/AppCompatDialog（Window.setCallback(this)）：
  // 不是 Activity，不能当 owner 走 Activity 内容槽。
  return IsActivityObject(cb) ? cb : nullptr;
}

void SetActivityContentView(VObject* activity, VObject* view) {
  if (activity == nullptr) return;
  if (VField* f = FindActivityDeclaredField(activity, "mContentView")) {
    SetRefField(activity, f->offset, reinterpret_cast<ObjHeader*>(view));
  }
}

// Dialog/无 owner Window 自身的内容槽（lib Window.mContentView；Activity 窗口
// 不使用该字段，内容落 Activity.mContentView——桥接出画面不变）。
VObject* WindowSelfContentView(VObject* window) {
  if (window == nullptr || window->klass == nullptr) return nullptr;
  VField* f = FindInstanceField(window->klass, "mContentView");
  return f != nullptr ? reinterpret_cast<VObject*>(GetRefField(window, f->offset)) : nullptr;
}

VObject* WindowSelfContext(VObject* window) {
  if (window == nullptr || window->klass == nullptr) return nullptr;
  VField* f = FindInstanceField(window->klass, "mContext");
  return f != nullptr ? reinterpret_cast<VObject*>(GetRefField(window, f->offset)) : nullptr;
}
}  // namespace

Value WindowGetDecorView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.activity.decor_by_window.find(reinterpret_cast<ObjHeader*>(self));
  if (it != state.guest.activity.decor_by_window.end()) {
#if defined(__ANDROID__)
    {
      VObject* d = reinterpret_cast<VObject*>(it->second);
      int32_t dec_id = 0, dec_children = -1;
      if (d && d->klass) {
        if (VField* f = FindInstanceField(d->klass, "mId")) dec_id = GetIField(d, f->offset);
        if (VField* f = FindInstanceField(d->klass, "mChildren")) {
          VArray* arr = reinterpret_cast<VArray*>(GetRefField(d, f->offset));
          dec_children = arr != nullptr ? arr->length : -1;
        }
      }
      int32_t c0_id = -1;
      const char* c0_desc = "null";
      if (d && d->klass) {
        if (VField* f = FindInstanceField(d->klass, "mChildren")) {
          VArray* arr = reinterpret_cast<VArray*>(GetRefField(d, f->offset));
          if (arr != nullptr && arr->length > 0) {
            VObject* c0 = reinterpret_cast<VObject*>((uint64_t)arr->load_raw(0));
            if (c0 != nullptr && c0->klass != nullptr) {
              c0_desc = c0->klass->descriptor.c_str();
              if (VField* cf = FindInstanceField(c0->klass, "mId")) c0_id = GetIField(c0, cf->offset);
            }
          }
        }
      }
      VMethod jprobe2;
      jprobe2.name = "findViewById";
      jprobe2.param_types = {"I"};
      jprobe2.return_type = "Landroid/view/View;";
      Value jr2{};
      if (d != nullptr) {
        VMethod* jm2 = d->klass->FindInterfaceImpl(&jprobe2);
        Value ja2[2] = {};
        ja2[0].ref = d;
        ja2[1].i = kAndroidRIdContent;
        if (jm2 != nullptr) InvokeMethod(state, jm2, ja2, 2, &jr2);
        if (state.HasPendingException()) state.ClearException();
      }
      NESTVM_VERBOSE_LOGI("NestVmWinDiag",
                          "decor cache hit win=%p decor=%p(%s id=%d children=%d) child0=%p(%s id=%d) javaFind=%p",
                          (void*)self, (void*)d,
                          d && d->klass ? d->klass->descriptor.c_str() : "?", dec_id, dec_children,
                          (void*)0, c0_desc, c0_id, (void*)jr2.ref);
    }
#endif
    r.ref = it->second;
    return r;
  }
  VObject* activity = WindowOwnerActivity(state, self);
  // 无 owner Activity = Dialog/普通 Window：窗口自带上下文与内容槽。
  VObject* window_context = activity != nullptr ? activity : WindowSelfContext(self);
  VObject* decor = MakeGroup(state, "Landroid/widget/FrameLayout;", window_context, 0);
  if (decor == nullptr) {
    decor = MakeGroup(state, "Landroid/view/View;", window_context, 0);
  }
  if (decor == nullptr) {
    ThrowOOM(state, "Window.getDecorView");
    *ok = false;
    return Value{};
  }
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmWindow", "win=%p getDecorView build owner=%p",
                      (void*)self, (void*)WindowOwnerActivity(state, self));
#endif
  // 内容父容器（android.R.id.content）：AppCompat 从窗口搬移内容用
  VObject* content =
      MakeGroup(state, "Landroid/widget/FrameLayout;", window_context, kAndroidRIdContent);
  if (content != nullptr) {
    AddChildV(state, decor, content);
#if defined(__ANDROID__)
    {
      int32_t dec_id = 0, con_id = 0;
      if (VField* f = FindInstanceField(decor->klass, "mId")) dec_id = GetIField(decor, f->offset);
      if (VField* f = FindInstanceField(content->klass, "mId")) con_id = GetIField(content, f->offset);
      int32_t dec_children = -1, dec_kind = 0;
      if (VField* f = FindInstanceField(decor->klass, "mChildren")) {
        VArray* arr = reinterpret_cast<VArray*>(GetRefField(decor, f->offset));
        dec_children = arr != nullptr ? arr->length : -1;
      }
      bool isvg = false;
      for (VClass* k = decor->klass; k != nullptr; k = k->super_class) {
        if (k->descriptor == "Landroid/view/ViewGroup;") isvg = true;
      }
      NESTVM_VERBOSE_LOGI("NestVmWinDiag",
                          "decor=%p(%s isvg=%d id=%d children=%d) content=%p(%s id=%d) target=%d",
                          (void*)decor, decor->klass ? decor->klass->descriptor.c_str() : "?", isvg ? 1 : 0,
                          dec_id, dec_children, (void*)content,
                          content->klass ? content->klass->descriptor.c_str() : "?", con_id,
                          kAndroidRIdContent);
      Value qargs[1] = {};
      qargs[0].i = kAndroidRIdContent;
      bool qok = true;
      Value qr = ViewFindViewById(state, decor, qargs, 1, &qok);
      NESTVM_VERBOSE_LOGI("NestVmWinDiag", "ViewFindViewById(decor, content) = %p",
                          (void*)qr.ref);
      {
        VMethod jprobe;
        jprobe.name = "findViewById";
        jprobe.param_types = {"I"};
        jprobe.return_type = "Landroid/view/View;";
        VMethod* jm = decor->klass->FindInterfaceImpl(&jprobe);
        Value ja[2] = {};
        ja[0].ref = decor;
        ja[1].i = kAndroidRIdContent;
        Value jr{};
        bool jok = jm != nullptr && InvokeMethod(state, jm, ja, 2, &jr);
        int pend = state.HasPendingException() ? 1 : 0;
        NESTVM_VERBOSE_LOGI("NestVmWinDiag",
                            "java decor.findViewById -> %p (jm=%s@%s ok=%d pend=%d)",
                            (void*)jr.ref, jm ? std::string(jm->name).c_str() : "null",
                            (jm && jm->declaring) ? jm->declaring->descriptor.c_str() : "?", jok ? 1 : 0,
                            pend);
        if (state.HasPendingException()) state.ClearException();
      }
    }
#endif
    state.guest.activity.content_by_window[reinterpret_cast<ObjHeader*>(self)] = content;
    // decor/content 只被侧表与子树引用：钉住防 GC 回收后裸指针悬空。
    if (state.heap != nullptr) {
      state.heap->Pin(decor);
      state.heap->Pin(content);
    }
    // 已有内容（Activity 先 setContentView / Dialog 先 Window.setContentView）
    // 时挂入内容父容器。
    VObject* existing = nullptr;
    if (activity != nullptr) {
      if (VField* f = FindActivityDeclaredField(activity, "mContentView")) {
        existing = reinterpret_cast<VObject*>(GetRefField(activity, f->offset));
      }
    } else {
      existing = WindowSelfContentView(self);
    }
    if (existing != nullptr) AddChildV(state, content, existing);
  }
  state.guest.activity.decor_by_window[reinterpret_cast<ObjHeader*>(self)] = decor;
  if (state.heap != nullptr) state.heap->Pin(decor);  // 侧表值：GC 根
  r.ref = reinterpret_cast<ObjHeader*>(decor);
  return r;
}

// ViewGroup 子视图数量（内容容器是否已经承载 Fragment/子内容）。
int ViewGroupChildCount(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return 0;
  VField* f = FindInstanceField(view->klass, "mChildren");
  if (f == nullptr) return 0;
  VArray* arr = reinterpret_cast<VArray*>(GetRefField(view, f->offset));
  return arr != nullptr ? static_cast<int>(arr->length) : 0;
}

// AOSP Activity 的内容根解析。Activity 可以不调用 setContentView，而由
// FragmentManager 直接把 Fragment 视图 add 到窗口的 android.R.id.content
// 容器（如拼多多登录页）；此时真实 Android 屏幕显示的就是该容器内容。
// 本 VM 以 mContentView 作为桥接出画/生命周期判定的内容根，这里在字段为空时
// 用窗口实际内容容器补齐（仅当容器已有子内容时，避免把空窗口误判为就绪）。
VObject* ResolveActivityWindowContent(VMState& state, VObject* activity, bool allow_empty) {
  if (activity == nullptr) return nullptr;
  VField* cv_f = FindActivityDeclaredField(activity, "mContentView");
  VObject* content =
      cv_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(activity, cv_f->offset)) : nullptr;
  if (content != nullptr) return content;
  VField* win_f = FindActivityDeclaredField(activity, "mWindow");
  VObject* window =
      win_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(activity, win_f->offset)) : nullptr;
  if (window == nullptr) {
    // AOSP Activity.attach 会立即创建 PhoneWindow；VM 延迟到 getWindow()。
    // 空内容 Activity 可能从未调用 getWindow/setContentView，这里按需补齐。
    bool wok = true;
    Value w = ActGetWindow(state, activity, nullptr, 0, &wok);
    if (state.HasPendingException()) state.ClearException();
    if (!wok || w.ref == nullptr) return nullptr;
    window = reinterpret_cast<VObject*>(w.ref);
  }
  auto cit = state.guest.activity.content_by_window.find(reinterpret_cast<ObjHeader*>(window));
  if (cit == state.guest.activity.content_by_window.end() || cit->second == nullptr) {
    // AOSP PhoneWindow.findViewById(android.R.id.content) -> getDecorView()：
    // 按需安装 decor 与内容父容器。
    bool dok = true;
    Value decor = WindowGetDecorView(state, window, nullptr, 0, &dok);
    (void)decor;
    if (state.HasPendingException()) state.ClearException();
    cit = state.guest.activity.content_by_window.find(reinterpret_cast<ObjHeader*>(window));
  }
  VObject* container = cit != state.guest.activity.content_by_window.end() ? cit->second : nullptr;
  if (container == nullptr) return nullptr;
  if (!allow_empty && ViewGroupChildCount(container) <= 0) return nullptr;
  if (cv_f != nullptr) {
    SetRefField(activity, cv_f->offset, reinterpret_cast<ObjHeader*>(container));
  }
  // Fragment 直接挂到 android.R.id.content、或空内容窗口由 decor 承载时，
  // 同样需要按主题安装框架 ActionBar。
  EnsureFrameworkActionBar(state, activity);
  VObject* resolved = container;
  if (cv_f != nullptr) {
    VObject* after = reinterpret_cast<VObject*>(GetRefField(activity, cv_f->offset));
    if (after != nullptr) resolved = after;
  }
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmWinDiag",
                      "ResolveActivityContentView act=%p(%s) -> content container=%p(%s) children=%d",
                      (void*)activity,
                      activity->klass ? activity->klass->descriptor.c_str() : "?",
                      (void*)resolved,
                      resolved->klass ? resolved->klass->descriptor.c_str() : "?",
                      ViewGroupChildCount(container));
#endif
  return resolved;
}

VObject* ResolveActivityContentView(VMState& state, VObject* activity) {
  return ResolveActivityWindowContent(state, activity, false);
}

// 查找渲染根 content_view 所属 Activity 窗口的 decor。（VM 以 Activity 内容根作为
// 宿主快照根，但 Window.getDecorView() 返回的是独立 decor；窗口级背景如
// BackgroundManager 写在 decor 上，需要在快照时体现。）
VObject* ActivityWindowDecorForContentView(VMState& state, VObject* content_view) {
  if (content_view == nullptr) return nullptr;
  for (auto& kv : state.guest.activity.decor_by_window) {
    ObjHeader* window = kv.first;
    VObject* decor = kv.second;
    if (window == nullptr || decor == nullptr || decor == content_view) continue;
    auto cb_it = state.guest.activity.window_callback.find(window);
    if (cb_it == state.guest.activity.window_callback.end() || cb_it->second == nullptr) {
      continue;
    }
    VObject* activity = reinterpret_cast<VObject*>(cb_it->second);
    if (!IsActivityObject(activity)) continue;
    VField* cv_f = FindActivityDeclaredField(activity, "mContentView");
    if (cv_f == nullptr) continue;
    ObjHeader* content = GetRefField(activity, cv_f->offset);
    if (content == reinterpret_cast<ObjHeader*>(content_view)) return decor;
  }
  return nullptr;
}

ObjHeader* ActivityWindowBackgroundForContent(VMState& state, VObject* content_view) {
  VObject* decor = ActivityWindowDecorForContentView(state, content_view);
  if (decor == nullptr) return nullptr;
  ObjHeader* bg = nullptr;
  if (VField* bf = FindInstanceField(decor->klass, "mBackground")) {
    bg = GetRefField(decor, bf->offset);
  }
  if (bg == nullptr) bg = GetViewBackgroundDrawable(state, decor);
  return bg;
}

int32_t ActivityWindowBackgroundColorForContent(VMState& state, VObject* content_view) {
  VObject* decor = ActivityWindowDecorForContentView(state, content_view);
  if (decor == nullptr) return 0;
  if (VField* cf = FindInstanceField(decor->klass, "mBackgroundColor")) {
    return GetIField(decor, cf->offset);
  }
  return 0;
}

// Window.peekDecorView()：不创建 decor，只返回已安装的窗口 decor 视图
// （AOSP Window.peekDecorView 语义）。无 owner Activity 的 Dialog 窗口在未建
// decor 时沿用自身内容槽。FragmentActivity 等用 peekDecorView 判断窗口是否已附挂。
Value WindowPeekDecorView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.activity.decor_by_window.find(reinterpret_cast<ObjHeader*>(self));
  if (it != state.guest.activity.decor_by_window.end() && it->second != nullptr) {
    r.ref = it->second;
    return r;
  }
  if (WindowOwnerActivity(state, self) == nullptr) {
    VObject* content = WindowSelfContentView(self);
    if (content != nullptr) r.ref = content;
  }
  return r;
}

// Window.findViewById(id)：AOSP PhoneWindow.findViewById 会先确保 decor 已安装
// （getDecorView），再从 decor 树查找；未命中回落 owner Activity 内容树
// （AppCompat 在窗口内容父容器搬移完成后用新内容根查询的场景）。
Value WindowFindViewById(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  auto it = state.guest.activity.decor_by_window.find(reinterpret_cast<ObjHeader*>(self));
  if (it == state.guest.activity.decor_by_window.end() || it->second == nullptr) {
    // 关键 Android 语义：setContentView 之前也可查 android.R.id.content；
    // 很多 FragmentManager 直接按该 id 找容器。PhoneWindow 会在此安装 decor。
    bool dok = true;
    Value decor = WindowGetDecorView(state, self, nullptr, 0, &dok);
    (void)decor;
    if (!dok && state.HasPendingException()) state.ClearException();
    it = state.guest.activity.decor_by_window.find(reinterpret_cast<ObjHeader*>(self));
  }
  if (it != state.guest.activity.decor_by_window.end() && it->second != nullptr) {
    VObject* decor = it->second;
    Value found = ViewFindViewById(state, decor, args, 1, ok);
#if defined(__ANDROID__)

#endif
    if (found.ref != nullptr) return found;
  }
  VObject* activity = WindowOwnerActivity(state, self);
#if defined(__ANDROID__)

#endif
  if (activity != nullptr) {
    if (VField* f = FindActivityDeclaredField(activity, "mContentView")) {
      VObject* content = reinterpret_cast<VObject*>(GetRefField(activity, f->offset));
#if defined(__ANDROID__)

#endif
      if (content != nullptr) {
        Value found = ViewFindViewById(state, content, args, 1, ok);
#if defined(__ANDROID__)

#endif
        return found;
      }
    }
  }
  return r;
}

Value WindowSetContentView(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  // 同名重载 setContentView(View) / setContentView(int) 共用一个 intrinsic：
  // 用堆指针判定（资源 id 是 32 位小整数，不可能是 GC 堆对象起点）。
  const bool is_view =
      state.heap != nullptr && state.heap->IsHeapStart(args[0].ref);
  // AOSP Window.setContentView(View)：窗口内容 = view；本 VM 内容根 =
  // owner Activity.mContentView（桥接出画消费面）。AppCompat 路径传 subDecor。
  VObject* activity = WindowOwnerActivity(state, self);
  if (activity != nullptr) {
    if (!is_view) return Value{};  // Activity 的 res 变体走 Activity intrinsic
    VObject* view = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
#if defined(__ANDROID__)
    NESTVM_VERBOSE_LOGI("NestVmWindow", "win=%p setContentView(%s) owner=%p",
                        (void*)self,
                        view->klass != nullptr ? view->klass->descriptor.c_str() : "?",
                        (void*)activity);
#endif
    // AOSP PhoneWindow.setContentView(View)：先 installDecor（确保 content
    // 容器存在），再把内容挂入 content 父容器。
    auto cit = state.guest.activity.content_by_window.find(reinterpret_cast<ObjHeader*>(self));
    if (cit == state.guest.activity.content_by_window.end() || cit->second == nullptr) {
      bool dok = true;
      Value decor = WindowGetDecorView(state, self, nullptr, 0, &dok);
      (void)decor;
      if (state.HasPendingException()) state.ClearException();
      cit = state.guest.activity.content_by_window.find(reinterpret_cast<ObjHeader*>(self));
    }
    SetActivityContentView(activity, view);
    if (cit != state.guest.activity.content_by_window.end() && cit->second != nullptr &&
        cit->second != view) {
      VGRemoveAllViews(state, cit->second, nullptr, 0, ok);
      if (!*ok) return Value{};
      AddChildV(state, cit->second, view);
    }
    EnsureFrameworkActionBar(state, activity);
    return Value{};
  }
  // Dialog/普通 Window：内容归属窗口自身（lib Window.mContentView）；decor
  // 已建时同步挂入 android.R.id.content 容器（AppCompat installContent 口径）。
  VObject* view = nullptr;
  if (is_view) {
    view = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  } else {
    bool iok = true;
    view = InflateWindowContentView(state, self, static_cast<uint32_t>(args[0].i), &iok);
    if (!iok) {
      *ok = false;
      return Value{};
    }
  }
  if (view == nullptr) return Value{};
  if (VField* f = FindInstanceField(self->klass, "mContentView")) {
    SetRefField(self, f->offset, reinterpret_cast<ObjHeader*>(view));
  }
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmWindow", "win=%p setContentView(dialog %s)",
                      (void*)self,
                      view->klass != nullptr ? view->klass->descriptor.c_str() : "?");
#endif
  auto cit = state.guest.activity.content_by_window.find(reinterpret_cast<ObjHeader*>(self));
  if (cit != state.guest.activity.content_by_window.end() && cit->second != nullptr) {
    VGRemoveAllViews(state, cit->second, nullptr, 0, ok);
    if (!*ok) return Value{};
    AddChildV(state, cit->second, view);
  }
  return Value{};
}

// Window callback 面（AOSP：Activity.attach 内 setCallback(this)；AppCompat 的
// WindowCallbackWrapper 断言 callback 非空）。Window 是 lib 类无实例槽——
// 按窗口对象地址侧表；ActGetWindow 落 activity 为默认 callback
  // （window_callback 声明见上：decor/content 侧表层内共用）。

void NoteWindowOwner(VMState& state, VObject* window, VObject* activity) {
  if (window == nullptr || activity == nullptr) return;
  state.guest.activity.window_callback[reinterpret_cast<ObjHeader*>(window)] =
      reinterpret_cast<ObjHeader*>(activity);
}

Value WindowGetCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.activity.window_callback.find(reinterpret_cast<ObjHeader*>(self));
  if (it != state.guest.activity.window_callback.end()) r.ref = it->second;
  return r;
}

// Window 装饰/系统栏/标志面：宿主窗口归桥接层，这些调用为语义空转
// （AOSP Window 状态面；AppCompat/inset 链只要求可调用）。
Value WindowSetDecorFitsSystemWindows(VMState& state, VObject* self, const Value* args,
                                      size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

Value WindowSetStatusBarColor(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

Value WindowSetCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 1) {
    state.guest.activity.window_callback[reinterpret_cast<ObjHeader*>(self)] =
        const_cast<ObjHeader*>(args[0].ref);
    // callback（Activity/包装器）只被侧表引用：钉住防 GC 回收后悬空。
    if (state.heap != nullptr) {
      state.heap->Pin(self);
      if (args[0].ref != nullptr) state.heap->Pin(args[0].ref);
    }
  }
  return Value{};
}

// Resources(AssetManager, DisplayMetrics, Configuration) 构造面：保留传入的
// Configuration（AOSP 构造后 Resources 持有该配置；资源表身份由宿主 seam
// 注入的 mApkPath/mPackageName 决定，裸构造对象沿用空身份）。
Value ResInitWithConfig(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (self != nullptr && n >= 3 && args[2].ref != nullptr) {
    if (VField* cfg_f = FindInstanceField(self->klass, "mConfiguration")) {
      SetRefField(self, cfg_f->offset, args[2].ref);
    }
    NotifyGuestLocaleFromConfiguration(
        state, reinterpret_cast<VObject*>(args[2].ref));
  }
  return Value{};
}

// Resources.getConfiguration()：设备配置单例（lib Configuration 对象；
// 字段取宿主默认值——AOSP 每 Resources 一份）。
Value ResGetConfiguration(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* cfg_f = FindInstanceField(self->klass, "mConfiguration");
  if (cfg_f == nullptr) return r;
  // 宿主 Configuration 公开字段面（screenLayout/uiMode/touchscreen/...）同步到
  // guest：此前 intrinsic 直接返回裸 mConfiguration，screenLayout 恒 0，业务
  // 码按 SCREENLAYOUT_SIZE_MASK 判设备形态全部走错分支（如平板/展开框策略）。
  auto sync_host_config = [](VObject* cfg) {
    if (cfg == nullptr) return;
    // 窗口配置随当前 guest 显示窗口实时同步：应用自建的 Resources/Configuration
    // （如 createConfigurationContext 或框架侧包装对象）不会经过启动时的默认
    // Resources 更新，screenWidthDp/densityDpi 会停在 0/160，应用据此算出的
    // 缩放/字号比例与直装不同。AOSP 中每个 Resources 的 Configuration 都是
    // 设备窗口配置的投影，这里在读取时统一对齐。
    const int32_t gw = GuestWindowWidth();
    const int32_t gh = GuestWindowHeight();
    const float gdensity = GuestDensity();
    if (gw > 0 && gh > 0 && gdensity > 0.01f) {
      const int32_t dw = static_cast<int32_t>(gw / gdensity);
      const int32_t dh = static_cast<int32_t>(gh / gdensity);
      if (VField* f = FindInstanceField(cfg->klass, "screenWidthDp")) SetIField(cfg, f->offset, dw);
      if (VField* f = FindInstanceField(cfg->klass, "screenHeightDp")) SetIField(cfg, f->offset, dh);
      if (VField* f = FindInstanceField(cfg->klass, "smallestScreenWidthDp")) {
        SetIField(cfg, f->offset, dw < dh ? dw : dh);
      }
      if (VField* f = FindInstanceField(cfg->klass, "orientation")) {
        SetIField(cfg, f->offset, gw >= gh ? 2 : 1);
      }
      if (VField* f = FindInstanceField(cfg->klass, "densityDpi")) {
        SetIField(cfg, f->offset, GuestDensityDpi());
      }
      if (VField* f = FindInstanceField(cfg->klass, "density")) {
        SetFField(cfg, f->offset, gdensity);
      }
    }
    const char* pairs[][2] = {
        {"screenLayout", "config.screenLayout"},
        {"uiMode", "config.uiMode"},
        {"touchscreen", "config.touchscreen"},
        {"keyboard", "config.keyboard"},
        {"keyboardHidden", "config.keyboardHidden"},
        {"navigation", "config.navigation"},
        {"navigationHidden", "config.navigationHidden"},
    };
    for (const auto& pair : pairs) {
      std::string raw;
      if (!nestvm::hostbridge::GetHostValue(pair[1], &raw) || raw.empty()) continue;
      char* end = nullptr;
      const long value = std::strtol(raw.c_str(), &end, 10);
      if (end == raw.c_str()) continue;
      if (VField* f = FindInstanceField(cfg->klass, pair[0])) {
        SetIField(cfg, f->offset, static_cast<int32_t>(value));
      }
    }
  };
  VObject* existing = reinterpret_cast<VObject*>(GetRefField(self, cfg_f->offset));
  if (existing != nullptr) {
    sync_host_config(existing);
    r.ref = existing;
    return r;
  }
  VClass* cfg_cls = state.linker->FindClass("Landroid/content/res/Configuration;");
  if (cfg_cls == nullptr || !CheckClassDefinition(state, cfg_cls) ||
      !state.linker->InitializeClass(cfg_cls, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/InternalError;", "Configuration missing");
    }
    *ok = false;
    return Value{};
  }
  VObject* cfg = state.linker->AllocObject(cfg_cls);
  if (cfg == nullptr) {
    ThrowOOM(state, "Resources.getConfiguration");
    *ok = false;
    return Value{};
  }
  VMethod* ctor = nullptr;
  for (auto& m : cfg_cls->direct_methods) {
    if (m.name == "<init>" && m.param_types.empty() && !m.IsStatic()) {
      ctor = &m;
      break;
    }
  }
  if (ctor != nullptr) {
    Value cargs[1] = {};
    cargs[0].ref = cfg;
    Value ignored{};
    if (!InvokeMethod(state, ctor, cargs, 1, &ignored)) {
      *ok = false;
      return Value{};
    }
  }
  sync_host_config(cfg);
  SetRefField(self, cfg_f->offset, reinterpret_cast<ObjHeader*>(cfg));
  r.ref = cfg;
  return r;
}

Value ActGetIntent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* intent_f = FindActivityDeclaredField(self, "mIntent");
  if (intent_f != nullptr) r.ref = GetRefField(self, intent_f->offset);
  return r;
}

Value ActGetApplication(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  // AOSP Activity.getApplication() 返回 Activity.mApplication（attach 时由
  // ActivityThread 注入，随后可被 Instrumentation/插件框架替换）；仅当字段
  // 缺失时回退到 ActivityThread.mInitialApplication。
  VField* self_app_f = FindActivityDeclaredField(self, "mApplication");
  if (self_app_f != nullptr) r.ref = GetRefField(self, self_app_f->offset);
  VField* thread_f = FindActivityDeclaredField(self, "mActivityThread");
  VObject* thread =
      thread_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(self, thread_f->offset))
                          : nullptr;
  VField* app_f = nullptr;
  if (r.ref == nullptr && thread != nullptr) {
    app_f = FindInstanceField(thread->klass, "mInitialApplication");
    if (app_f != nullptr) r.ref = GetRefField(thread, app_f->offset);
  }
  if (r.ref == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmAppDiag",
                        "ActGetApplication null self=%p klass=%s thread_f=%s thread=%p app_f=%s app_off=%u",
                        self, self->klass ? self->klass->descriptor.c_str() : "?",
                        thread_f ? "Y" : "N", thread, app_f ? "Y" : "N",
                        app_f ? app_f->offset : 0u);
#endif
  }
  (void)state;
  return r;
}

// ---- android.app.Instrumentation ----

// newApplication(Class, Context)：实例化 + ctor + attachBaseContext（AOSP 语义）。
Value InstrNewApplication(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "newApplication class == null");
    *ok = false;
    return r;
  }
  VClass* klass = reinterpret_cast<VClass*>(args[0].ref);
  if (!CheckClassDefinition(state, klass)) {
    *ok = false;
    return r;
  }
  if (!state.linker->InitializeClass(klass, &state)) {
    *ok = false;
    return r;
  }
  VObject* app = state.linker->AllocObject(klass);
  if (app == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "newApplication alloc failed");
    *ok = false;
    return r;
  }
  VMethod probe;
  probe.name = "<init>";
  probe.return_type = "V";
  VMethod* ctor = klass->FindInterfaceImpl(&probe);
  if (ctor != nullptr) {
    Value self_v{};
    self_v.ref = app;
    Value cr{};
    if (!InvokeMethod(state, ctor, &self_v, 1, &cr)) {
      *ok = false;
      return r;
    }
  }
  Value ctx{};
  ctx.ref = args[1].ref;
  if (!CallVirtual(state, app, "attachBaseContext", {"Landroid/content/Context;"}, "V", &ctx, 1,
                   nullptr)) {
    *ok = false;
    return r;
  }
  r.ref = app;
  return r;
}

Value InstrCallApplicationOnCreate(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)self;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    if (!CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "onCreate", {}, "V", nullptr,
                     0, nullptr)) {
      *ok = false;
    }
  }
  return Value{};
}

Value InstrCallActivityOnCreate(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)self;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    Value bundle{};
    if (n >= 2) bundle = args[1];
    if (!CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "onCreate",
                     {"Landroid/os/Bundle;"}, "V", &bundle, 1, nullptr)) {
      *ok = false;
    }
  }
  return Value{};
}

Value VmHostActivityGetWindow(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "activity == null");
    *ok = false;
    return Value{};
  }
  return ActGetWindow(state, reinterpret_cast<VObject*>(args[0].ref), nullptr, 0, ok);
}

Value VmHostActivityGetApplication(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "activity == null");
    *ok = false;
    return Value{};
  }
  return ActGetApplication(state, reinterpret_cast<VObject*>(args[0].ref), nullptr, 0, ok);
}

Value VmHostActivitySetContentView(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "activity == null");
    *ok = false;
    return Value{};
  }
  Value layout{};
  layout.i = args[1].i;
  return ActSetContentViewInt(state, reinterpret_cast<VObject*>(args[0].ref), &layout, 1, ok);
}

Value VmHostActivityAddContentView(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 3 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "activity == null");
    *ok = false;
    return Value{};
  }
  return ActAddContentView(state, reinterpret_cast<VObject*>(args[0].ref), args + 1, 2, ok);
}

Value VmHostActivityStartActivity(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "activity/intent == null");
    *ok = false;
    return Value{};
  }
  Value intent{};
  intent.ref = args[1].ref;
  return ActStartActivityImpl(state, reinterpret_cast<VObject*>(args[0].ref), &intent, 1, ok);
}

Value VmHostActivityStartActivityForResult(VMState& state, VObject*, const Value* args,
                                           size_t n, bool* ok) {
  if (n < 3 || args[0].ref == nullptr || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "activity/intent == null");
    *ok = false;
    return Value{};
  }
  Value intent{};
  intent.ref = args[1].ref;
  return ActStartActivityImpl(state, reinterpret_cast<VObject*>(args[0].ref), &intent, 1, ok,
                              args[2].i);
}

Value VmHostActivityFinish(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "activity == null");
    *ok = false;
    return Value{};
  }
  VObject* activity = reinterpret_cast<VObject*>(args[0].ref);
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_WARN, "NestVmActFinish", "finish %s obj=%p",
                      activity->klass != nullptr
                          ? activity->klass->descriptor.c_str()
                          : "?", static_cast<void*>(activity));
  extern void DumpJavaStackForDiag(const char* tag);
  DumpJavaStackForDiag("actfinish");
#endif
  SetPendingActivityFinish(state, activity);
  return Value{};
}

Value VmHostActivityGetProcessName(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  return AppGetProcessName(state, self, args, n, ok);
}

}  // namespace nestvm::runtime
