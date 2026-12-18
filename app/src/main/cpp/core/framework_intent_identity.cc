// Intent filters, ComponentName and pending Activity launches.

#include "core/framework_app_common.h"

// 【GMP 多 Carrier】待启动 Activity 请求（pkg/class/intent）已由 thread_local
// 改为进程级共享：假定同一进程同一时刻只有一个活跃 VM 会话（AppProcessManager
// 只有单个 active_id_），各 Carrier 线程共用同一份待启动请求。读写由
// g_ctx_state_mutex 保护（声明见 core/framework_api/misc.h）；锁内不调用 GC。


namespace dexvm::runtime {
using namespace object_access;

// ---- android.app.ActivityThread ----

namespace {
VObject* CurrentActivityThread(ClassLinker* linker) {
  VClass* at = linker->FindClass("Landroid/app/ActivityThread;");
  if (at == nullptr || at->static_fields.empty()) return nullptr;
  return reinterpret_cast<VObject*>(at->static_storage[0].ref);
}

}  // namespace
Value ATCurrentActivityThread(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = CurrentActivityThread(state.linker);
  return r;
}

// ---- android.content.ComponentName（AOSP 值对象；PM 查询/壳反射面）----
namespace {
void SetStrField(VMState& state, VObject* obj, const char* name, const std::string& v) {
  if (obj == nullptr) return;
  VField* f = FindInstanceField(obj->klass, name);
  if (f == nullptr) return;
  SetRefField(obj, f->offset,
              reinterpret_cast<ObjHeader*>(state.linker->AllocString(
                  std::u16string(v.begin(), v.end()))));
}
std::string GetStrField(VObject* obj, const char* name) {
  if (obj == nullptr) return "";
  VField* f = FindInstanceField(obj->klass, name);
  ObjHeader* s = f != nullptr ? GetRefField(obj, f->offset) : nullptr;
  return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : "";
}
}  // namespace

Value ComponentNameInit2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 2) {
    SetStrField(state, self, "mPackage", Mutf8Arg(args[0]));
    SetStrField(state, self, "mClass", Mutf8Arg(args[1]));
  }
  return Value{};
}

Value ComponentNameInitCtx(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) return Value{};
  std::string pkg;
  if (args[0].ref != nullptr) {
    VObject* ctx = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
    VField* f = FindInstanceField(ctx->klass, "mPackageName");
    ObjHeader* s = f != nullptr ? GetRefField(ctx, f->offset) : nullptr;
    if (s != nullptr) pkg = static_cast<VString*>(s)->ToModifiedUtf8();
  }
  SetStrField(state, self, "mPackage", pkg);
  SetStrField(state, self, "mClass", Mutf8Arg(args[1]));
  return Value{};
}

Value ComponentNameInitCtxClass(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  if (n < 2 || args[1].ref == nullptr) return Value{};
  std::string pkg;
  if (args[0].ref != nullptr) {
    VObject* ctx = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
    VField* f = FindInstanceField(ctx->klass, "mPackageName");
    ObjHeader* s = f != nullptr ? GetRefField(ctx, f->offset) : nullptr;
    if (s != nullptr) pkg = static_cast<VString*>(s)->ToModifiedUtf8();
  }
  VClass* target = reinterpret_cast<VClass*>(const_cast<ObjHeader*>(args[1].ref));
  std::string cls = target->descriptor;
  if (cls.size() >= 2 && cls.front() == 'L' && cls.back() == ';') {
    cls = cls.substr(1, cls.size() - 2);
  }
  for (char& c : cls) {
    if (c == '/') c = '.';
  }
  SetStrField(state, self, "mPackage", pkg);
  SetStrField(state, self, "mClass", cls);
  return Value{};
}

Value ComponentNameGetPackageName(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  std::string pkg = GetStrField(self, "mPackage");
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(pkg.begin(), pkg.end())));
  return r;
}

Value ComponentNameGetClassName(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  std::string cls = GetStrField(self, "mClass");
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(cls.begin(), cls.end())));
  return r;
}

Value ComponentNameFlattenToString(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  std::string s = GetStrField(self, "mPackage") + "/" + GetStrField(self, "mClass");
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(s.begin(), s.end())));
  return r;
}

Value ComponentNameEquals(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  VObject* other = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  r.i = (GetStrField(self, "mPackage") == GetStrField(other, "mPackage") &&
         GetStrField(self, "mClass") == GetStrField(other, "mClass"))
            ? 1
            : 0;
  return r;
}

Value ComponentNameUnflatten(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  std::string flat = Mutf8Arg(args[0]);
  size_t slash = flat.find('/');
  if (slash == std::string::npos) return r;
  std::string pkg = flat.substr(0, slash);
  std::string cls = flat.substr(slash + 1);
  if (!cls.empty() && cls[0] == '.') cls = pkg + cls;
  VClass* k = state.linker->FindClass("Landroid/content/ComponentName;");
  if (k == nullptr) return r;
  VObject* cn = state.linker->AllocObject(k);
  if (cn == nullptr) return r;
  SetStrField(state, cn, "mPackage", pkg);
  SetStrField(state, cn, "mClass", cls);
  r.ref = reinterpret_cast<ObjHeader*>(cn);
  return r;
}

// Activity.register/unregisterActivityLifecycleCallbacks：AOSP 委派 Application。
// 回调表当前为登记面（生命周期事件分发后置；壳/兼容链只关心调用成功）。
Value ActLifecycleCallbacks(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

// Activity.startActivity 族：guest Intent 启动链的可观测落点。VM 单 Activity
// 生命周期（无 Activity 栈）：记录意图（进度日志），不切换生命周期阶段。
Value ActStartActivityImpl(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    VObject* intent = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
    std::string pkg;
    std::string cls;
    for (VClass* k = intent->klass; k != nullptr; k = k->super_class) {
      for (auto& f : k->instance_fields) {
        if (f.name != "mComponentClass" && f.name != "mComponentPackage" &&
            f.name != "mAction") {
          continue;
        }
        ObjHeader* s = GetRefField(intent, f.offset);
        if (s == nullptr) continue;
        std::string v = static_cast<VString*>(s)->ToModifiedUtf8();
        if (f.name == "mComponentClass") cls = v;
        else if (f.name == "mComponentPackage") pkg = v;
        else if (cls.empty() && pkg.empty()) cls = "action=" + v;
      }
    }
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "DexVmIntent", "startActivity %s/%s",
                        pkg.c_str(), cls.c_str());
#else
    std::fprintf(stderr, "startActivity %s/%s\n", pkg.c_str(), cls.c_str());
#endif
    // AOSP：AMS 后续调度目标 Activity 生命周期。VM 单线程协程模型 = 请求排队，
    // 当前 Activity 生命周期阶段结束后由 LifecycleDriver 排空（见
    // TakePendingActivityLaunch）——等价 ActivityThread 的 launch 调度点。
    if (!cls.empty() && cls.rfind("action=", 0) != 0) {
      SetPendingActivityLaunch(pkg, cls, state, intent);
    }
  }
  return Value{};
}

// ---- 待启动 Activity 请求（startActivity -> 驱动排空；AOSP AMS 调度等价面）----
namespace {
// 待启动 Activity 请求（进程级共享；锁 = g_ctx_state_mutex）。
std::string g_pending_pkg;
std::string g_pending_class;
ObjHeader* g_pending_intent = nullptr;
VObject* g_pending_finish_activity = nullptr;
}  // namespace

void SetPendingActivityLaunch(const std::string& pkg, const std::string& cls, VMState& state,
                              VObject* intent) {
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_pending_pkg = pkg;
    g_pending_class = cls;
    g_pending_intent = reinterpret_cast<ObjHeader*>(intent);
  }
  if (state.heap != nullptr && intent != nullptr) state.heap->Pin(intent);  // 请求期 GC 根
}

bool HasPendingActivityLaunch() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return !g_pending_class.empty();
}

bool TakePendingActivityLaunch(std::string* pkg, std::string* cls, ObjHeader** intent) {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  if (g_pending_class.empty()) return false;
  if (pkg != nullptr) *pkg = g_pending_pkg;
  if (cls != nullptr) *cls = g_pending_class;
  if (intent != nullptr) *intent = g_pending_intent;
  g_pending_pkg.clear();
  g_pending_class.clear();
  g_pending_intent = nullptr;
  return true;
}

void ClearPendingActivityLaunch() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_pending_pkg.clear();
  g_pending_class.clear();
  g_pending_intent = nullptr;
}

void SetPendingActivityFinish(VMState& state, VObject* activity) {
  if (activity == nullptr) return;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_pending_finish_activity = activity;
  }
  if (state.heap != nullptr) state.heap->Pin(activity);  // 请求期 GC 根
}

bool HasPendingActivityFinish() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return g_pending_finish_activity != nullptr;
}

VObject* TakePendingActivityFinish() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  VObject* activity = g_pending_finish_activity;
  g_pending_finish_activity = nullptr;
  return activity;
}

void ClearPendingActivityFinish() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_pending_finish_activity = nullptr;
}

// Activity.getComponentName / getLocalClassName：AOSP = ComponentName(this, 类名)。
Value ActGetComponentName(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VClass* cn_cls = state.linker->FindClass("Landroid/content/ComponentName;");
  if (cn_cls == nullptr || !CheckClassDefinition(state, cn_cls) ||
      !state.linker->InitializeClass(cn_cls, &state)) {
    state.ClearException();
    *ok = false;
    return r;
  }
  VObject* cn = state.linker->AllocObject(cn_cls);
  if (cn == nullptr) {
    *ok = false;
    return r;
  }
  // ComponentName(Context, String)：Activity 的 mPackageName + 实例类名
  std::string pkg;
  for (VClass* k = self->klass; k != nullptr && pkg.empty(); k = k->super_class) {
    for (auto& f : k->instance_fields) {
      if (f.name == "mPackageName") {
        ObjHeader* s = GetRefField(self, f.offset);
        if (s != nullptr) pkg = static_cast<VString*>(s)->ToModifiedUtf8();
        break;
      }
    }
  }
  std::string cls = self->klass != nullptr ? self->klass->descriptor : "";
  if (cls.size() >= 2 && cls.front() == 'L' && cls.back() == ';') {
    cls = cls.substr(1, cls.size() - 2);
  }
  for (char& c : cls) {
    if (c == '/') c = '.';
  }
  VMethod* ctor = nullptr;
  for (auto& m : cn_cls->direct_methods) {
    if (m.name == "<init>" && m.param_types.size() == 2 &&
        m.param_types[0] == "Ljava/lang/String;" &&
        m.param_types[1] == "Ljava/lang/String;") {
      ctor = &m;
      break;
    }
  }
  if (ctor != nullptr) {
    Value cargs[3] = {};
    cargs[0].ref = cn;
    cargs[1].ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(
        std::u16string(pkg.begin(), pkg.end())));
    cargs[2].ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(
        std::u16string(cls.begin(), cls.end())));
    Value ret{};
    if (!InvokeMethod(state, ctor, cargs, 3, &ret)) {
      *ok = false;
      return r;
    }
  }
  r.ref = reinterpret_cast<ObjHeader*>(cn);
  return r;
}

Value ActGetLocalClassName(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  std::string cls = self->klass != nullptr ? self->klass->descriptor : "";
  if (cls.size() >= 2 && cls.front() == 'L' && cls.back() == ';') {
    cls = cls.substr(1, cls.size() - 2);
  }
  for (char& c : cls) {
    if (c == '/') c = '.';
  }
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(cls.begin(), cls.end())));
  return r;
}

// Application.registerComponentCallbacks / unregisterComponentCallbacks
// （AOSP Application.mComponentCallbacks；当前 VM 无配置变更/低内存事件源，
// 注册表保留，事件分发后置）。
Value IntentFilterInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  state.guest.intent_filter_actions[self].clear();
  state.guest.intent_filter_categories[self].clear();
  if (n >= 1 && args[0].ref != nullptr) {
    state.guest.intent_filter_actions[self].push_back(static_cast<VString*>(args[0].ref)->ToModifiedUtf8());
  }
  return Value{};
}

Value IntentFilterAddAction(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    state.guest.intent_filter_actions[self].push_back(static_cast<VString*>(args[0].ref)->ToModifiedUtf8());
  }
  return Value{};
}

Value IntentFilterAddCategory(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    state.guest.intent_filter_categories[self].push_back(static_cast<VString*>(args[0].ref)->ToModifiedUtf8());
  }
  return Value{};
}

Value IntentFilterCountActions(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = static_cast<int32_t>(state.guest.intent_filter_actions[self].size());
  return r;
}

Value IntentFilterGetAction(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  auto& list = state.guest.intent_filter_actions[self];
  int32_t i = args[0].i;
  if (i >= 0 && i < static_cast<int32_t>(list.size())) {
    std::u16string u16(list[i].begin(), list[i].end());
    r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(u16));
  }
  return r;
}

Value IntentFilterHasAction(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  std::string want = static_cast<VString*>(args[0].ref)->ToModifiedUtf8();
  for (const auto& a : state.guest.intent_filter_actions[self]) {
    if (a == want) {
      r.i = 1;
      break;
    }
  }
  return r;
}

Value AppRegisterComponentCallbacks(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "registerComponentCallbacks: null");
    *ok = false;
    return Value{};
  }
  state.guest.component_callbacks[self].push_back(reinterpret_cast<VObject*>(args[0].ref));
  return Value{};
}

Value AppUnregisterComponentCallbacks(VMState& state, VObject* self, const Value* args, size_t n,
                                      bool* ok) {
  (void)state;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  auto& list = state.guest.component_callbacks[self];
  for (auto it = list.begin(); it != list.end(); ++it) {
    if (*it == reinterpret_cast<VObject*>(args[0].ref)) {
      list.erase(it);
      break;
    }
  }
  return Value{};
}

// Application.getProcessName（API 28+）：Android 语义主进程 processName == packageName；
// 经 ActivityThread.mInitialApplication 的 mBase 链取 mPackageName（AOSP 同源语义）。
Value AppGetProcessName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  const std::string process_override = GetContextProcessNameOverride();
  if (!process_override.empty()) {
    std::u16string uic;
    for (char c : process_override) uic.push_back(static_cast<char16_t>(c));
    VObject* text = reinterpret_cast<VObject*>(state.linker->AllocString(uic));
    if (text != nullptr && state.heap != nullptr) state.heap->Pin(text);
    r.ref = reinterpret_cast<ObjHeader*>(text);
    return r;
  }
  VObject* thread = CurrentActivityThread(state.linker);
  VObject* app = nullptr;
  if (thread != nullptr) {
    VField* app_f = FindInstanceField(thread->klass, "mInitialApplication");
    if (app_f != nullptr) app = static_cast<VObject*>(GetRefField(thread, app_f->offset));
  }
  if (app != nullptr) {
    return CtxGetPackageName(state, app, nullptr, 0, ok);
  }
  return r;  // Application 未就位：null（Java 语义无异常）
}
Value ATCurrentApplication(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VObject* thread = CurrentActivityThread(state.linker);
  if (thread != nullptr) {
    VField* app_f = FindInstanceField(thread->klass, "mInitialApplication");
    if (app_f != nullptr) r.ref = GetRefField(thread, app_f->offset);
  }
  return r;
}

// currentPackageName()（AOSP ActivityThread：mBoundApplication.appInfo.
// packageName 的 VM 收敛面）：mInitialApplication 的 mPackageName 链（mBase
// 链语义同 CtxGetPackageName）。加固链（梆梆 get_pkgname -> check_package_name）
// 依赖此面；缺位时 GetStaticMethodID 失败 -> .so strchr(NULL) 段错误（实测）。
Value ATCurrentPackageName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VObject* thread = CurrentActivityThread(state.linker);
  if (thread == nullptr) return r;
  VField* app_f = FindInstanceField(thread->klass, "mInitialApplication");
  VObject* app =
      app_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(thread, app_f->offset)) : nullptr;
  for (VObject* c = app; c != nullptr;) {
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
  return r;
}

}  // namespace dexvm::runtime
