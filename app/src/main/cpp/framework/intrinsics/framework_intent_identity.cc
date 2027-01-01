// Intent filters, ComponentName and pending Activity launches.

#include "framework/intrinsics/framework_app_common.h"
#include "apk_resources/session.h"
#include "core/session_data.h"

#include <atomic>
#include <deque>
#include <unordered_map>
#include <unordered_set>

// 【GMP 多 Carrier】待启动 Activity 请求（pkg/class/intent）已由 thread_local
// 改为进程级共享：假定同一进程同一时刻只有一个活跃 VM 会话（AppProcessManager
// 只有单个 active_id_），各 Carrier 线程共用同一份待启动请求。读写由
// g_ctx_state_mutex 保护（声明见 framework/intrinsics/framework_api/misc.h）；锁内不调用 GC。


namespace nestvm::runtime { void DumpJavaStackForDiag(const char* tag); }

namespace nestvm::runtime {
using namespace object_access;
bool IsLifecycleDispatchActive();
namespace {
// 自动拉起 Activity 的闭环状态。
struct ActivityRuntimeState {
  bool auto_started = false;
  bool got_input = false;
};
// 每 VMState 一份（多 AppProcess 常驻：前台 Activity/生命周期分发态隔离）。
struct IntentActivitySessionState {
  std::atomic<int> lifecycle_dispatch_depth{0};
  std::unordered_map<ObjHeader*, ActivityRuntimeState> activity_states;
  ObjHeader* foreground_activity = nullptr;
  std::unordered_set<std::string> auto_dismissed_classes;
};
inline IntentActivitySessionState& IntentState() {
  return SessionData<IntentActivitySessionState>();
}
#define g_lifecycle_dispatch_depth (IntentState().lifecycle_dispatch_depth)
#define g_activity_states (IntentState().activity_states)
#define g_foreground_activity (IntentState().foreground_activity)
#define g_auto_dismissed_classes (IntentState().auto_dismissed_classes)
std::string NormalizeClassKey(const std::string& c) {
  if (c.size() > 2 && c[0] == 'L' && c.back() == ';') return c;
  std::string r;
  r.reserve(c.size() + 2);
  r.push_back('L');
  for (char ch : c) r.push_back(ch == '.' ? '/' : ch);
  r.push_back(';');
  return r;
}
}  // namespace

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

// AOSP IntentFilter 隐式解析（startActivity 的 CATEGORY_DEFAULT 语义）。
// 在当前会话 manifest 的 Activity intent-filter 中按 action/category/data 匹配；
// 返回首个最高优先级匹配（同优先级按声明顺序）。
bool MatchGlobPattern(const std::string& pattern, const std::string& value) {
  // AOSP PatternMatcher PATTERN_SIMPLE_GLOB: '.' 任意单字符, '*' 前一项 0..n 次.
  size_t p = 0, v = 0, star_p = std::string::npos, star_v = 0;
  while (v < value.size()) {
    if (p < pattern.size() && (pattern[p] == '.' || pattern[p] == value[v])) {
      ++p; ++v;
    } else if (p < pattern.size() && pattern[p] == '*') {
      star_p = p++;
      star_v = v;
    } else if (star_p != std::string::npos) {
      p = star_p + 1;
      v = ++star_v;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') ++p;
  return p == pattern.size();
}

bool MatchIntentFilterData(const apk::IntentFilterEntry& f, const std::string& uri,
                           const std::string& scheme, const std::string& host,
                           const std::string& path, const std::string& port) {
  if (f.data.empty()) return uri.empty();
  if (uri.empty()) return false;
  auto lower = [](std::string v) {
    for (char& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return v;
  };
  // AOSP IntentFilter 将同一 <intent-filter> 下多个 <data> 元素按字段聚合：
  // scheme/host/port/path 各自成集合，匹配时各需命中其一（不做交叉配对）。
  bool has_scheme = false, scheme_ok = false;
  bool has_host = false, host_ok = false;
  bool has_port = false, port_ok = false;
  bool has_path = false, path_ok = false;
  const std::string ls = lower(scheme);
  const std::string lh = lower(host);
  for (const auto& d : f.data) {
    if (!d.scheme.empty()) {
      has_scheme = true;
      if (lower(d.scheme) == ls) scheme_ok = true;
    }
    if (!d.host.empty()) {
      has_host = true;
      std::string h = lower(d.host);
      if (h.size() > 2 && h[0] == '*' && h[1] == '.') {
        std::string suffix = h.substr(1);
        if (lh.size() >= suffix.size() &&
            lh.compare(lh.size() - suffix.size(), suffix.size(), suffix) == 0) {
          host_ok = true;
        }
      } else if (h[0] == '*') {
        std::string suffix = h.substr(1);
        if (lh.size() >= suffix.size() &&
            lh.compare(lh.size() - suffix.size(), suffix.size(), suffix) == 0) {
          host_ok = true;
        }
      } else if (h == lh) {
        host_ok = true;
      }
    }
    if (!d.port.empty()) {
      has_port = true;
      if (d.port == port) port_ok = true;
    }
    if (!d.path.empty()) {
      has_path = true;
      if (d.path == path) path_ok = true;
    }
    if (!d.path_prefix.empty()) {
      has_path = true;
      if (path.compare(0, d.path_prefix.size(), d.path_prefix) == 0) path_ok = true;
    }
    if (!d.path_pattern.empty()) {
      has_path = true;
      if (MatchGlobPattern(d.path_pattern, path)) path_ok = true;
    }
  }
  if (has_scheme && !scheme_ok) return false;
  if (has_host && !host_ok) return false;
  if (has_port && !port_ok) return false;
  if (has_path && !path_ok) return false;
  return true;
}

std::string ResolveImplicitActivity(VMState& state, VObject* intent,
                                    const std::string& action, const std::string& uri,
                                    const std::vector<std::string>& categories) {
  if (action.empty() || state.manifest == nullptr) return std::string();
  // URI 拆解（scheme://host[:port]/path?query）
  std::string scheme, host, port, path;
  size_t pos = uri.find("://");
  if (pos != std::string::npos) {
    scheme = uri.substr(0, pos);
    size_t hs = pos + 3;
    size_t he = uri.find_first_of("/?#", hs);
    std::string authority = uri.substr(hs, he == std::string::npos ? std::string::npos : he - hs);
    size_t colon = authority.rfind(':');
    if (colon != std::string::npos) {
      host = authority.substr(0, colon);
      port = authority.substr(colon + 1);
    } else {
      host = authority;
    }
    if (he != std::string::npos && uri[he] == '/') {
      size_t pe = uri.find_first_of("?#", he);
      path = uri.substr(he, pe == std::string::npos ? std::string::npos : pe - he);
    }
  } else if (!uri.empty()) {
    size_t colon = uri.find(':');
    if (colon != std::string::npos) scheme = uri.substr(0, colon);
    path = colon == std::string::npos ? uri : uri.substr(colon + 1);
  }
  int best_priority = -1;
  std::string best;
  for (const auto& ae : state.manifest->activities) {
    if (!ae.enabled) continue;
    for (const auto& f : ae.intent_filters) {
      bool action_ok = false;
      for (const auto& a : f.actions) if (a == action) { action_ok = true; break; }
      if (!action_ok) continue;
      // startActivity 隐式解析要求 CATEGORY_DEFAULT；intent 自带的 category 也须齐全。
      bool has_default = false;
      for (const auto& c : f.categories) {
        if (c == "android.intent.category.DEFAULT") has_default = true;
      }
      if (!has_default) continue;
      bool categories_ok = true;
      for (const auto& c : categories) {
        if (c == "android.intent.category.DEFAULT") continue;
        bool found = false;
        for (const auto& fc : f.categories) if (fc == c) { found = true; break; }
        if (!found) { categories_ok = false; break; }
      }
      if (!categories_ok) continue;
      if (!MatchIntentFilterData(f, uri, scheme, host, path, port)) continue;
      if (f.priority > best_priority) {
        best_priority = f.priority;
        std::string name = ae.name;
        if (!name.empty() && name[0] == '.') name = state.manifest->package_name + name;
        else if (name.find('.') == std::string::npos) name = state.manifest->package_name + "." + name;
        best = name;
      }
      break;
    }
  }
  return best;
}

// Activity.startActivity 族：guest Intent 启动链的可观测落点。VM 单 Activity
// 生命周期（无 Activity 栈）：记录意图（进度日志），不切换生命周期阶段。
Value ActStartActivityImpl(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok, int request_code) {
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
    std::string data_str;
    std::string action_str;
    int32_t intent_flags = 0;
    for (VClass* k = intent->klass; k != nullptr; k = k->super_class) {
      for (auto& f : k->instance_fields) {
        if (f.name == "mFlags") {
          std::memcpy(&intent_flags, intent->field_data() + f.offset, sizeof(intent_flags));
        } else if (f.name == "mAction") {
          if (ObjHeader* s = GetRefField(intent, f.offset)) {
            action_str = static_cast<VString*>(s)->ToModifiedUtf8();
          }
        } else if (f.name == "mData") {
          if (ObjHeader* u = GetRefField(intent, f.offset)) {
            if (VField* uf = FindInstanceField(reinterpret_cast<VObject*>(u)->klass,
                                               "mUriString")) {
              if (ObjHeader* us = GetRefField(reinterpret_cast<VObject*>(u), uf->offset)) {
                data_str = static_cast<VString*>(us)->ToModifiedUtf8();
              }
            }
          }
        }
      }
    }
    if (cls.rfind("action=", 0) == 0) cls.clear();
    if (cls.empty() && !action_str.empty()) {
      std::vector<std::string> categories;
      Value cat_set{};
      if (CallVirtual(state, intent, "getCategories", {}, "Ljava/util/Set;", nullptr, 0, &cat_set)
          && cat_set.ref != nullptr) {
        Value arr{};
        if (CallVirtual(state, reinterpret_cast<VObject*>(cat_set.ref), "toArray",
                        {}, "[Ljava/lang/Object;", nullptr, 0, &arr) && arr.ref != nullptr) {
          VArray* a = reinterpret_cast<VArray*>(arr.ref);
          for (int32_t i = 0; i < a->length; ++i) {
            ObjHeader* item = reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(a->load_raw(i)));
            if (item != nullptr && item->klass != nullptr) {
              categories.push_back(static_cast<VString*>(item)->ToModifiedUtf8());
            }
          }
        } else if (state.HasPendingException()) {
          state.ClearException();
        }
      } else if (state.HasPendingException()) {
        state.ClearException();
      }
      std::string resolved = ResolveImplicitActivity(state, intent, action_str, data_str, categories);
      if (!resolved.empty()) {
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_INFO, "NestVmIntent",
                            "resolve implicit %s data=%s -> %s/%s",
                            action_str.c_str(), data_str.c_str(),
                            state.manifest->package_name.c_str(), resolved.c_str());
#endif
        if (pkg.empty()) pkg = state.manifest->package_name;
        cls = resolved;
      }
    }
    const bool from_lifecycle = IsLifecycleDispatchActive();
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmIntent",
                        "startActivity %s/%s%s act=%s data=%s flags=0x%x",
                        pkg.c_str(), cls.c_str(), from_lifecycle ? " [lifecycle]" : "",
                        action_str.c_str(), data_str.c_str(), intent_flags);
#else
    std::fprintf(stderr, "startActivity %s/%s%s\n", pkg.c_str(), cls.c_str(),
                 from_lifecycle ? " [lifecycle]" : "");
#endif
    // AOSP：AMS 后续调度目标 Activity 生命周期。VM 单线程协程模型 = 请求排队，
    // 当前 Activity 生命周期阶段结束后由 LifecycleDriver 排空（见
    // TakePendingActivityLaunch）——等价 ActivityThread 的 launch 调度点。
    if (!cls.empty() && cls.rfind("action=", 0) != 0) {
      if (from_lifecycle) {
        bool suppressed = false;
        {
          std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
          suppressed = g_auto_dismissed_classes.count(NormalizeClassKey(cls)) != 0;
        }
        if (suppressed) {
#if defined(__ANDROID__)
          __android_log_print(ANDROID_LOG_INFO, "NestVmIntent",
                              "suppress auto relaunch %s/%s (no user input)",
                              pkg.c_str(), cls.c_str());
#else
          std::fprintf(stderr, "suppress auto relaunch %s/%s\n", pkg.c_str(), cls.c_str());
#endif
          return Value{};
        }
      }
      SetPendingActivityLaunch(pkg, cls, state, intent, from_lifecycle, request_code);
    }
  }
  return Value{};
}

// ---- 待启动 Activity 请求（startActivity -> 驱动排空；AOSP AMS 调度等价面）----
namespace {
// 待启动 Activity 请求队列（进程级共享；锁 = g_ctx_state_mutex）。
// 同一生命周期窗口内可能连续 startActivity（如 Trampoline -> OAuth，同时热启
// 广告页触发），单槽会丢请求，按 FIFO 排队。
struct PendingActivityLaunch {
  std::string pkg;
  std::string cls;
  ObjHeader* intent = nullptr;
  bool from_lifecycle = false;
  int request_code = -1;
};
struct IntentPendingSessionState {
  std::deque<PendingActivityLaunch> launches;
  std::deque<VObject*> finishes;
};
inline IntentPendingSessionState& IntentPendingState() {
  return SessionData<IntentPendingSessionState>();
}
#define g_pending_launches (IntentPendingState().launches)
#define g_pending_finishes (IntentPendingState().finishes)

}  // namespace

bool IsLifecycleDispatchActive() { return g_lifecycle_dispatch_depth.load() > 0; }
void PushLifecycleDispatch() { g_lifecycle_dispatch_depth.fetch_add(1); }
void PopLifecycleDispatch() {
  int v = g_lifecycle_dispatch_depth.load();
  if (v > 0) g_lifecycle_dispatch_depth.fetch_sub(1);
}
VObject* CurrentForegroundActivity() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return reinterpret_cast<VObject*>(g_foreground_activity);
}
void SetForegroundActivity(VObject* activity, bool auto_started) {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  ObjHeader* key = reinterpret_cast<ObjHeader*>(activity);
  g_foreground_activity = key;
  if (key == nullptr) return;
  auto it = g_activity_states.find(key);
  if (it == g_activity_states.end()) {
    ActivityRuntimeState st;
    st.auto_started = auto_started;
    g_activity_states.emplace(key, st);
  } else if (auto_started) {
    it->second.auto_started = true;
  }
}
void NoteUserInputForForeground() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  if (g_foreground_activity != nullptr) {
    g_activity_states[g_foreground_activity].got_input = true;
    // 新的显式用户手势说明前台已恢复交互：先前因“无用户输入即结束”被标记的
    // 自动拉起类应重新允许由后续用户操作触发，否则后续显式点击会被永久抑制。
    g_auto_dismissed_classes.clear();
  }
}
void NoteActivityFinished(VObject* activity) {
  ObjHeader* key = reinterpret_cast<ObjHeader*>(activity);
  if (key == nullptr) return;
  std::string dismissed_cls;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    auto it = g_activity_states.find(key);
    if (it != g_activity_states.end()) {
      if (it->second.auto_started && !it->second.got_input && key->klass != nullptr) {
        dismissed_cls = key->klass->descriptor;
        if (!dismissed_cls.empty()) g_auto_dismissed_classes.insert(NormalizeClassKey(dismissed_cls));
      }
      g_activity_states.erase(it);
    }
    if (g_foreground_activity == key) g_foreground_activity = nullptr;
  }
  if (!dismissed_cls.empty()) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmIntent",
                        "auto-dismissed class %s (finished before user input)",
                        dismissed_cls.c_str());
#else
    std::fprintf(stderr, "auto-dismissed class %s\n", dismissed_cls.c_str());
#endif
  }
}

void SetPendingActivityLaunch(const std::string& pkg, const std::string& cls, VMState& state,
                              VObject* intent, bool from_lifecycle, int request_code) {
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    if (from_lifecycle) {
      const std::string key = NormalizeClassKey(cls);
      for (const auto& pending : g_pending_launches) {
        if (NormalizeClassKey(pending.cls) == key) return;  // 同轮同类自动拉起去重
      }
    }
    PendingActivityLaunch req;
    req.pkg = pkg;
    req.cls = cls;
    req.intent = reinterpret_cast<ObjHeader*>(intent);
    req.from_lifecycle = from_lifecycle;
    req.request_code = request_code;
    g_pending_launches.push_back(std::move(req));
  }
  if (state.heap != nullptr && intent != nullptr) state.heap->Pin(intent);  // 请求期 GC 根
}

bool HasPendingActivityLaunch() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return !g_pending_launches.empty();
}

bool TakePendingActivityLaunch(std::string* pkg, std::string* cls, ObjHeader** intent,
                               bool* from_lifecycle, int* request_code) {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  if (g_pending_launches.empty()) return false;
  PendingActivityLaunch req = std::move(g_pending_launches.front());
  g_pending_launches.pop_front();
  if (pkg != nullptr) *pkg = req.pkg;
  if (cls != nullptr) *cls = req.cls;
  if (intent != nullptr) *intent = req.intent;
  if (from_lifecycle != nullptr) *from_lifecycle = req.from_lifecycle;
  if (request_code != nullptr) *request_code = req.request_code;
  return true;
}

void ClearPendingActivityLaunch() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_pending_launches.clear();
}

void SetPendingActivityFinish(VMState& state, VObject* activity) {
  if (activity == nullptr) return;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_pending_finishes.push_back(activity);
  }
  if (state.heap != nullptr) state.heap->Pin(activity);  // 请求期 GC 根
}

bool HasPendingActivityFinish() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return !g_pending_finishes.empty();
}

VObject* TakePendingActivityFinish() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  if (g_pending_finishes.empty()) return nullptr;
  VObject* activity = g_pending_finishes.front();
  g_pending_finishes.pop_front();
  return activity;
}

void ClearPendingActivityFinish() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_pending_finishes.clear();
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
  state.guest.view.intent_filter_actions[self].clear();
  state.guest.view.intent_filter_categories[self].clear();
  if (n >= 1 && args[0].ref != nullptr) {
    state.guest.view.intent_filter_actions[self].push_back(static_cast<VString*>(args[0].ref)->ToModifiedUtf8());
  }
  return Value{};
}

Value IntentFilterAddAction(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    state.guest.view.intent_filter_actions[self].push_back(static_cast<VString*>(args[0].ref)->ToModifiedUtf8());
  }
  return Value{};
}

Value IntentFilterAddCategory(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    state.guest.view.intent_filter_categories[self].push_back(static_cast<VString*>(args[0].ref)->ToModifiedUtf8());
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
  r.i = static_cast<int32_t>(state.guest.view.intent_filter_actions[self].size());
  return r;
}

Value IntentFilterGetAction(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  auto& list = state.guest.view.intent_filter_actions[self];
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
  for (const auto& a : state.guest.view.intent_filter_actions[self]) {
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
  state.guest.view.component_callbacks[self].push_back(reinterpret_cast<VObject*>(args[0].ref));
  return Value{};
}

Value AppUnregisterComponentCallbacks(VMState& state, VObject* self, const Value* args, size_t n,
                                      bool* ok) {
  (void)state;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  auto& list = state.guest.view.component_callbacks[self];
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
    bool pkg_ok = true;
    Value pkg = CtxGetPackageName(state, app, nullptr, 0, &pkg_ok);
    if (pkg.ref != nullptr &&
        !static_cast<VString*>(pkg.ref)->ToModifiedUtf8().empty()) {
      return pkg;
    }
  }
  // AOSP API 28+ Application.getProcessName() 不依赖 Application 实例就位：
  // 主进程进程名即应用包名（Zygote/AMS 启动时已确定），attachBaseContext
  // 阶段早期调用也必须返回 guest 包名，否则调用方会误判为非主进程。
  std::string pkg = ContextPackageName();
  if (pkg.empty()) pkg = state.guest.services.current_process_name;
  if (pkg.empty()) return r;
  std::u16string uic;
  for (char c : pkg) uic.push_back(static_cast<char16_t>(c));
  VObject* text = reinterpret_cast<VObject*>(state.linker->AllocString(uic));
  if (text != nullptr && state.heap != nullptr) state.heap->Pin(text);
  r.ref = reinterpret_cast<ObjHeader*>(text);
  return r;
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

void ResetIntentIdentitySessionCaches() {
  g_activity_states.clear();
  g_foreground_activity = nullptr;
  g_pending_launches.clear();
  g_pending_finishes.clear();
  g_auto_dismissed_classes.clear();
}


}  // namespace nestvm::runtime
