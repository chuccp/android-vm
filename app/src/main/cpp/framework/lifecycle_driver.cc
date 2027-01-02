// LifecycleDriver：AOSP 可观察顺序的生命周期链（docs 10 章 19.2/19.3、
// 11 章 S5/S6）。语义基准 AOSP ActivityThread.handleBindApplication /
// handleLaunchActivity 公开可观察顺序：
//   create Application -> attachBaseContext -> installContentProviders
//   （descending initOrder；逐个 attachInfo -> onCreate）-> Application.onCreate
//   -> launcher Activity -> attach -> onCreate -> onStart -> onResume -> onPostResume。
// 失败即停：Guest 异常记录诊断后终止（S5：不可重试），后续阶段不再执行。
#include "framework/lifecycle_driver.h"
#include "runtime_lib/diag_log.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include "core/builtins_api/thread.h"
#include "core/class_linker.h"
#include "core/thread_runtime.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_dialog.h"
#include "core/object_access.h"
#include "classpath/loader_registry.h"
#include "core/virtual_invoke.h"

namespace nestvm::framework {

namespace {

using nestvm::runtime::ObjHeader;
using nestvm::runtime::Value;
using nestvm::runtime::VClass;
using nestvm::runtime::VField;
using nestvm::runtime::VMethod;
using nestvm::runtime::VMState;
using nestvm::runtime::VObject;
using nestvm::runtime::VString;
using nestvm::runtime::object_access::FindInstanceField;
using nestvm::runtime::object_access::GetRefField;
using nestvm::runtime::object_access::SetRefField;
using nestvm::runtime::object_access::SetIField;

struct LifecycleDispatchScope {
  LifecycleDispatchScope() { nestvm::runtime::PushLifecycleDispatch(); }
  ~LifecycleDispatchScope() { nestvm::runtime::PopLifecycleDispatch(); }
};

// AOSP ActivityRecord.finishing：finish() 一旦调用，该实例立即失去复用资格，
// 后续 startActivity(CLEAR_TOP/singleTop) 不得再向其派发 onNewIntent。
bool ActivityMarkedFinishing(VObject* activity) {
  if (activity == nullptr || activity->klass == nullptr) return false;
  if (VField* f = FindInstanceField(activity->klass, "mFinished")) {
    return *(activity->field_data() + f->offset) != 0;
  }
  return false;
}

// AOSP PackageParser 相对名展开：'.X' -> pkg.X；含 '.' 原样；否则 pkg.X。
std::string ExpandName(const std::string& pkg, const std::string& name) {
  if (name.empty()) return name;
  if (name[0] == '.') return pkg + name;
  if (name.find('.') != std::string::npos) return name;
  return pkg + "." + name;
}

// UTF-8 -> UTF-16（manifest 值含非 ASCII 时字符串面保真；非法序列 U+FFFD）
std::u16string Utf8ToUtf16(const std::string& s) {
  std::u16string out;
  out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    uint32_t cp = 0;
    size_t len = 1;
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1Fu;
      len = 2;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0Fu;
      len = 3;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07u;
      len = 4;
    } else {
      out.push_back(0xFFFD);
      i++;
      continue;
    }
    if (i + len > s.size()) {
      out.push_back(0xFFFD);
      break;
    }
    bool bad = false;
    for (size_t k = 1; k < len; k++) {
      const unsigned char cc = static_cast<unsigned char>(s[i + k]);
      if ((cc & 0xC0) != 0x80) {
        bad = true;
        break;
      }
      cp = (cp << 6) | (cc & 0x3Fu);
    }
    if (bad) {
      out.push_back(0xFFFD);
      i++;
      continue;
    }
    if (cp >= 0x10000) {
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
    } else {
      out.push_back(static_cast<char16_t>(cp));
    }
    i += len;
  }
  return out;
}

VString* AllocUtf8String(VMState& state, const std::string& s) {
  return state.linker->AllocString(Utf8ToUtf16(s));
}

// guest 虚调用（投影装配用；失败返回 false，pending exception 留给调用方处置）
bool CallGuest(VMState& state, VObject* obj, const char* name, std::vector<std::string> params,
               const char* ret, const Value* args, size_t n) {
  nestvm::runtime::VirtualCallPolicy policy;
  policy.throw_on_null = false;
  policy.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
  return InvokeVirtualByName(state, obj, name, std::move(params), ret, args, n,
                             nullptr, policy);
}

// Activity.mContentView：setContentView 落点。Android 允许 Activity 在
// onResume 之后才由主 Looper 上的异步初始化/后台线程回调填充内容（例如
// 启动壳先把首屏初始化工作丢到后台，完成后 post 回主线程 setContentView）。
// 这种窗口在真实 Android 上会一直显示 starting window 直到内容就绪。
// Activity 未 setContentView、而由 FragmentManager 把视图直接挂入
// android.R.id.content 时，ResolveActivityContentView 会以该窗口内容容器
// 作为实际内容根（AOSP 语义）。
VObject* ActivityContentView(VMState& state, VObject* activity) {
  return nestvm::runtime::ResolveActivityContentView(state, activity);
}

}  // namespace

LifecycleConfig ConfigFromManifest(const apk::ManifestInfo& manifest) {
  LifecycleConfig cfg;
  cfg.package_name = manifest.package_name;
  cfg.application_class =
      ExpandName(manifest.package_name, manifest.application_class);
  if (cfg.application_class.empty()) cfg.application_class = "android.app.Application";
  cfg.app_component_factory =
      ExpandName(manifest.package_name, manifest.application_app_component_factory);
  for (const auto& p : manifest.providers) {
    ProviderSpec spec;
    spec.class_name = ExpandName(manifest.package_name, p.name);
    spec.init_order = p.init_order;
    spec.entry = p;  // manifest 值投影源（ProviderInfo 装配）
    cfg.providers.push_back(std::move(spec));
  }
  cfg.activity_class = ExpandName(manifest.package_name, manifest.launcher_activity);
  if (!manifest.launcher_category.empty()) {
    cfg.launcher_category = manifest.launcher_category;
  }
  cfg.application_theme = manifest.application_theme;
  for (const auto& a : manifest.activities) {
    const std::string full = ExpandName(manifest.package_name, a.name);
    if (!full.empty() && a.launch_mode != 0) cfg.activity_launch_modes[full] = a.launch_mode;
    if (!a.target_name.empty() && a.launch_mode != 0) {
      cfg.activity_launch_modes[ExpandName(manifest.package_name, a.target_name)] =
          a.launch_mode;
    }
    if (!full.empty() && a.theme != 0) cfg.activity_themes[full] = a.theme;
    if (!a.target_name.empty() && a.theme != 0) {
      cfg.activity_themes[ExpandName(manifest.package_name, a.target_name)] = a.theme;
    }
  }
  // install Providers by descending initOrder（docs 19.2）
  std::stable_sort(cfg.providers.begin(), cfg.providers.end(),
                   [](const ProviderSpec& a, const ProviderSpec& b) {
                     return a.init_order > b.init_order;
                   });
  return cfg;
}

nestvm::runtime::VObject* AssembleMetaBundle(nestvm::runtime::VMState& state,
                                           const std::vector<apk::MetaEntry>& metas,
                                           std::string* error) {
  if (metas.empty()) return nullptr;  // AOSP：无 <meta-data> = metaData null
  VClass* b = state.linker->FindClass("Landroid/os/Bundle;");
  if (b == nullptr) {
    if (error != nullptr) *error = "metaData: Landroid/os/Bundle; class missing";
    return nullptr;
  }
  VObject* bundle = state.linker->AllocObject(b);
  if (bundle == nullptr) {
    if (error != nullptr) *error = "metaData: Bundle alloc failed (OOM)";
    return nullptr;
  }
  if (!CallGuest(state, bundle, "<init>", {}, "V", nullptr, 0)) {
    if (error != nullptr) *error = "metaData: Bundle.<init> failed";
    state.ClearException();
    return nullptr;
  }
  for (const auto& m : metas) {
    Value args[2] = {};
    VString* key = AllocUtf8String(state, m.name);
    if (key == nullptr) {
      if (error != nullptr) *error = "metaData: key string alloc failed: " + m.name;
      return nullptr;
    }
    args[0].ref = reinterpret_cast<ObjHeader*>(key);
    bool ok = false;
    const char* type_name = "unknown";
    switch (m.type) {
      case apk::MetaEntry::Type::kString: {
        type_name = "String";
        VString* v = AllocUtf8String(state, m.str);
        if (v == nullptr) {
          if (error != nullptr) *error = "metaData: value string alloc failed: " + m.name;
          return nullptr;
        }
        args[1].ref = reinterpret_cast<ObjHeader*>(v);
        ok = CallGuest(state, bundle, "putString", {"Ljava/lang/String;", "Ljava/lang/String;"},
                       "V", args, 2);
        break;
      }
      case apk::MetaEntry::Type::kInt:
      case apk::MetaEntry::Type::kResource:  // AOSP parseMetaData：resource -> putInt(resId)
        type_name = m.type == apk::MetaEntry::Type::kInt ? "Int" : "Resource";
        args[1].l = m.num;
        ok = CallGuest(state, bundle, "putInt", {"Ljava/lang/String;", "I"}, "V", args, 2);
        break;
      case apk::MetaEntry::Type::kBool:
        type_name = "Boolean";
        args[1].l = m.num != 0 ? 1 : 0;
        ok = CallGuest(state, bundle, "putBoolean", {"Ljava/lang/String;", "Z"}, "V", args, 2);
        break;
      case apk::MetaEntry::Type::kFloat: {
        type_name = "Float";
        uint32_t bits = 0;
        std::memcpy(&bits, &m.f, sizeof(bits));
        args[1].l = bits;
        ok = CallGuest(state, bundle, "putFloat", {"Ljava/lang/String;", "F"}, "V", args, 2);
        break;
      }
    }
    if (!ok) {
      if (error != nullptr) {
        *error = std::string("metaData: put") + type_name + " failed: " + m.name;
        if (state.HasPendingException()) *error += " (" + m.name + ")";
      }
      state.ClearException();
      return nullptr;
    }
  }
  return bundle;
}

void ProjectPackageInfo(nestvm::runtime::VMState& state, nestvm::runtime::VObject* package_info,
                        const apk::ManifestInfo& manifest) {
  if (package_info == nullptr || package_info->klass == nullptr) return;
  VField* vc = FindInstanceField(package_info->klass, "versionCode");
  if (vc != nullptr) {
    if (vc->type_descriptor == "J" || vc->type_descriptor == "D") {
      uint64_t slot = static_cast<uint64_t>(static_cast<uint32_t>(manifest.version_code));
      std::memcpy(package_info->field_data() + vc->offset, &slot, sizeof(slot));
    } else {
      int32_t slot = manifest.version_code;
      std::memcpy(package_info->field_data() + vc->offset, &slot, sizeof(slot));
    }
  }
  VField* vn = FindInstanceField(package_info->klass, "versionName");
  if (vn != nullptr && !manifest.version_name.empty()) {
    VString* s = AllocUtf8String(state, manifest.version_name);
    if (s != nullptr) SetRefField(package_info, vn->offset, reinterpret_cast<ObjHeader*>(s));
  }
}

LifecycleDriver::LifecycleDriver(nestvm::runtime::VMState& state,
                                 nestvm::runtime::VObject* app_class_loader)
    : state_(state), app_loader_(app_class_loader) {}

std::string LifecycleDriver::TakeExceptionDiagnosis() {
  if (!state_.HasPendingException()) return "no pending exception";
  ObjHeader* ex = state_.pending_exception;
  std::string desc = ex != nullptr && ex->klass != nullptr ? ex->klass->descriptor
                                                          : "Ljava/lang/Throwable;";
  std::string msg;
  if (ex != nullptr && ex->klass != nullptr) {
    VObject* obj = reinterpret_cast<VObject*>(ex);
    for (VClass* k = obj->klass; k != nullptr && msg.empty(); k = k->super_class) {
      for (const auto& f : k->instance_fields) {
        if (f.name == "detailMessage") {
          ObjHeader* s = GetRefField(obj, f.offset);
          if (s != nullptr) msg = static_cast<VString*>(s)->ToModifiedUtf8();
          break;
        }
      }
    }
  }
  // 抛点栈（诊断归因：缺口在哪个 guest 方法）
  std::string trace;
  for (size_t i = 0; i < state_.last_throw_backtrace.size() && i < 8; i++) {
    trace += " @ " + state_.last_throw_backtrace.get()[i];
  }
  state_.ClearException();
  return desc + ": " + msg + trace;
}

bool LifecycleDriver::Fail(const std::string& reason) {
  error_ = reason;
  ok_ = false;
  return false;
}

bool LifecycleDriver::CallVirtualOn(VObject* obj, const char* name,
                                    std::vector<std::string> params, const char* ret,
                                    const Value* args, size_t n, Value* out) {
  if (obj == nullptr || obj->klass == nullptr) {
    return Fail(std::string(name) + ": receiver == null");
  }
  VMethod probe;
  probe.name = name;
  probe.param_types = std::move(params);
  probe.return_type = ret;
  VMethod* m = obj->klass->FindInterfaceImpl(&probe);
  if (m == nullptr) {
    return Fail(std::string(name) + ": no such method on " + obj->klass->descriptor);
  }
  std::vector<Value> full;
  full.reserve(n + 1);
  Value self_v{};
  self_v.ref = obj;
  full.push_back(self_v);
  for (size_t i = 0; i < n; i++) full.push_back(args[i]);
  Value r{};
  if (!nestvm::runtime::InvokeMethod(state_, m, full.data(), full.size(), &r)) {
    return Fail("guest exception " + TakeExceptionDiagnosis());
  }
  if (out != nullptr) *out = r;
  return true;
}

nestvm::runtime::VObject* LifecycleDriver::CurrentInstrumentation() {
  if (activity_thread_ != nullptr && activity_thread_->klass != nullptr) {
    VField* instr_f = FindInstanceField(activity_thread_->klass, "mInstrumentation");
    if (instr_f != nullptr) {
      ObjHeader* ref = GetRefField(activity_thread_, instr_f->offset);
      if (ref != nullptr) return reinterpret_cast<VObject*>(ref);
    }
  }
  return instrumentation_;
}

bool LifecycleDriver::CallInstrumentation(const char* name,
                                          std::vector<std::string> params,
                                          const Value* args, size_t n) {
  VObject* instr = CurrentInstrumentation();
  if (instr == nullptr) return Fail(std::string(name) + ": instrumentation == null");
  return CallVirtualOn(instr, name, std::move(params), "V", args, n, nullptr);
}

// 实例化：FindClass -> InitializeClass -> AllocObject -> <init>()V
bool LifecycleDriver::Instantiate(const std::string& class_name, VObject** out) {
  std::string desc = classpath::DotToDescriptor(class_name);
  nestvm::runtime::VClass* klass =
      state_.linker->FindClass(&state_, app_loader_, desc);
  if (klass == nullptr) {
    std::string reason = "instantiate " + class_name + ": class not found: " + desc;
    if (state_.HasPendingException()) reason += " (" + TakeExceptionDiagnosis() + ")";
    return Fail(reason);
  }
  if (!nestvm::runtime::CheckClassDefinition(state_, klass)) {
    std::string reason = "instantiate " + class_name + ": " + TakeExceptionDiagnosis();
    return Fail(reason);
  }
  if (!state_.linker->InitializeClass(klass, &state_)) {
    std::string reason = "instantiate " + class_name + ": class init failed: " + desc;
    if (state_.HasPendingException()) reason += " (" + TakeExceptionDiagnosis() + ")";
    return Fail(reason);
  }
  VObject* obj = state_.linker->AllocObject(klass);
  if (obj == nullptr) {
    return Fail("instantiate " + class_name + ": alloc failed (OOM)");
  }
  VMethod probe;
  probe.name = "<init>";
  probe.return_type = "V";
  VMethod* ctor = klass->FindInterfaceImpl(&probe);
  if (ctor != nullptr) {
    Value self_v{};
    self_v.ref = obj;
    Value r{};
    if (!nestvm::runtime::InvokeMethod(state_, ctor, &self_v, 1, &r)) {
      return Fail("instantiate " + class_name + ": ctor threw " + TakeExceptionDiagnosis());
    }
  }
  *out = obj;
  return true;
}

bool LifecycleDriver::InstantiateAppComponentFactory(VObject* app_info) {
  std::string factory_name = app_component_factory_name_;
  if (factory_name.empty()) factory_name = "android.app.AppComponentFactory";
  VObject* factory = nullptr;
  if (!Instantiate(factory_name, &factory)) {
    // AOSP LoadedApk.createAppFactory：自定义工厂实例化失败回落 DEFAULT，
    // 不阻断进程启动，也不把已回落的尝试记为启动错误。
    state_.ClearException();
    if (factory_name == "android.app.AppComponentFactory") return false;
    error_.clear();
    ok_ = true;
    factory_name = "android.app.AppComponentFactory";
    if (!Instantiate(factory_name, &factory)) {
      state_.ClearException();
      return false;
    }
  }
  app_component_factory_ = factory;
  if (base_context_ != nullptr) {
    if (VField* pkg_f = FindInstanceField(base_context_->klass, "mPackageInfo")) {
      ObjHeader* pref = GetRefField(base_context_, pkg_f->offset);
      if (pref != nullptr && pref->klass != nullptr) {
        VObject* lapk = reinterpret_cast<VObject*>(pref);
        if (VField* f = FindInstanceField(lapk->klass, "mAppComponentFactory")) {
          SetRefField(lapk, f->offset, reinterpret_cast<ObjHeader*>(factory));
        }
      }
    }
  }
  // AOSP LoadedApk.createClassLoaderLocked：
  //   mClassLoader = mAppComponentFactory.instantiateClassLoader(mDefaultClassLoader, appInfo)
  // 应用自定义 ClassLoader（动态模块/插件框架）在 Application/Provider 之前生效。
  Value args[2] = {};
  args[0].ref = reinterpret_cast<ObjHeader*>(app_loader_);
  args[1].ref = reinterpret_cast<ObjHeader*>(app_info);
  Value installed{};
  if (CallVirtualOn(factory, "instantiateClassLoader",
                    {"Ljava/lang/ClassLoader;", "Landroid/content/pm/ApplicationInfo;"},
                    "Ljava/lang/ClassLoader;", args, 2, &installed)) {
    if (installed.ref != nullptr && installed.ref != reinterpret_cast<ObjHeader*>(app_loader_)) {
      if (classpath::LoaderRegistry& reg = state_.linker->loaders();
          reg.Lookup(reinterpret_cast<VObject*>(installed.ref)) != nullptr) {
        if (base_context_ != nullptr) {
          if (VField* pkg_f = FindInstanceField(base_context_->klass, "mPackageInfo")) {
            if (ObjHeader* pref = GetRefField(base_context_, pkg_f->offset);
                pref != nullptr && pref->klass != nullptr) {
              VObject* lapk = reinterpret_cast<VObject*>(pref);
              if (VField* f = FindInstanceField(lapk->klass, "mClassLoader")) {
                SetRefField(lapk, f->offset, installed.ref);
              }
            }
          }
        }
        app_loader_ = reinterpret_cast<VObject*>(installed.ref);
        if (classpath::LoaderState* def = state_.linker->loaders().default_app()) {
          def->loader_object = app_loader_;
        }
      }
    }
  } else {
    state_.ClearException();
  }
  return true;
}

bool LifecycleDriver::InstantiateComponent(const char* kind,
                                           const std::string& class_name,
                                           VObject** out) {
  if (app_component_factory_ == nullptr) return Instantiate(class_name, out);
  Value cl_arg{};
  cl_arg.ref = reinterpret_cast<ObjHeader*>(app_loader_);
  Value name_arg{};
  name_arg.ref = reinterpret_cast<ObjHeader*>(AllocUtf8String(state_, class_name));
  if (name_arg.ref == nullptr) return Fail("class name alloc failed");
  std::string method = "instantiateProvider";
  std::vector<std::string> params = {"Ljava/lang/ClassLoader;", "Ljava/lang/String;"};
  const char* ret = "Landroid/content/ContentProvider;";
  if (std::string(kind) == "application") {
    method = "instantiateApplication";
    ret = "Landroid/app/Application;";
  } else if (std::string(kind) == "activity") {
    method = "instantiateActivity";
    params.push_back("Landroid/content/Intent;");
    ret = "Landroid/app/Activity;";
  }
  Value args[3] = {};
  args[0] = cl_arg;
  args[1] = name_arg;
  if (method == "instantiateActivity") {
    args[2].ref = nullptr;
  }
  Value result{};
  if (!CallVirtualOn(app_component_factory_, method.c_str(), params, ret, args, args[2].ref == nullptr && method == "instantiateActivity" ? 3 : 2, &result)) {
    // 兜底：工厂方法缺失/默认桩返回 null 时退回 VM 直实例化（AOSP 默认
    // 工厂与直实例化等价；自定义工厂覆写时以上方返回值为准）。
    state_.ClearException();
    return Instantiate(class_name, out);
  }
  if (result.ref == nullptr) return Instantiate(class_name, out);
  *out = reinterpret_cast<VObject*>(result.ref);
  return true;
}

// 同步 android.app.ActivityManager.getRunningTasks 的顶层任务投影：
// AOSP 中 getRunningTasks 返回调用方自己的任务并带真实 topActivity/baseActivity
// 组件（ActivityTaskManagerService 维护 top-resumed）。VM 没有系统服务进程，
// 由生命周期驱动在 Activity 成为前台时写入最近前台组件。
static void SyncTopActivityForActivityManager(VMState& state, VObject* base_context,
                                              VObject* activity) {
  if (activity == nullptr || activity->klass == nullptr) return;
  std::string cls = activity->klass->descriptor;
  if (cls.size() >= 2 && cls.front() == 'L' && cls.back() == ';') {
    cls = cls.substr(1, cls.size() - 2);
  }
  for (char& c : cls) {
    if (c == '/') c = '.';
  }
  std::string pkg;
  if (base_context != nullptr) {
    if (VField* f = FindInstanceField(base_context->klass, "mPackageName")) {
      ObjHeader* s = GetRefField(base_context, f->offset);
      if (s != nullptr) pkg = static_cast<VString*>(s)->ToModifiedUtf8();
    }
  }
  VClass* am = state.linker->FindClass("Landroid/app/ActivityManager;");
  if (am == nullptr) {
    state.ClearException();
    return;
  }
  if (am->static_storage.empty() && !am->static_fields.empty()) {
    if (!state.linker->InitializeClass(am, &state)) {
      state.ClearException();
      return;
    }
  }
  for (auto& sf : am->static_fields) {
    if (sf.offset >= am->static_storage.size()) continue;
    if (sf.name == "sTopPackage") {
      am->static_storage[sf.offset].ref =
          reinterpret_cast<ObjHeader*>(AllocUtf8String(state, pkg));
    } else if (sf.name == "sTopClass") {
      am->static_storage[sf.offset].ref =
          reinterpret_cast<ObjHeader*>(AllocUtf8String(state, cls));
    }
  }
}

void LifecycleDriver::ApplyActivityTheme(VObject* activity, const std::string& class_name) {
  if (activity == nullptr || activity->klass == nullptr) return;
  int32_t theme = 0;
  auto it = activity_themes_.find(class_name);
  if (it != activity_themes_.end()) theme = it->second;
  if (theme == 0) theme = application_theme_;
  nestvm::runtime::SetAppThemeResId(theme);
  if (VField* tf = FindInstanceField(activity->klass, "mThemeResId")) {
    SetIField(activity, tf->offset, theme);
  }
  if (VField* mf = FindInstanceField(activity->klass, "mTheme")) {
    SetRefField(activity, mf->offset, nullptr);
  }
}

bool LifecycleDriver::LaunchActivity(const std::string& class_name, ObjHeader* intent,
                                     VObject** out, bool auto_launched, int request_code) {
  LifecycleDispatchScope lifecycle_scope;
  auto step_t = std::chrono::steady_clock::now();
  auto mark = [&](const char* step) {
    auto now = std::chrono::steady_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - step_t).count();
#if defined(__ANDROID__)
    NESTVM_DEBUG_LOGI("NestVmProgress",
                        "launch step %s %lld ms", step, static_cast<long long>(ms));
#endif
    step_t = now;
  };
  // AOSP launchMode / Intent flags：栈顶同实例复用（singleTop / singleTask /
  // singleInstance 或 FLAG_ACTIVITY_SINGLE_TOP），投递 onNewIntent 而非新建。
  if (activity_ != nullptr && activity_->klass != nullptr && request_code < 0) {
    std::string desc = activity_->klass->descriptor;
    std::string dotted;
    if (desc.size() > 2 && desc.front() == 'L' && desc.back() == ';') {
      dotted = desc.substr(1, desc.size() - 2);
      for (char& c : dotted) if (c == '/') c = '.';
    }
    int mode = 0;
    auto lm_it = launch_modes_.find(dotted);
    if (lm_it != launch_modes_.end()) mode = lm_it->second;
    int flags = 0;
    if (intent != nullptr) {
      VObject* intent_obj = reinterpret_cast<VObject*>(intent);
      if (VField* ff = FindInstanceField(intent_obj->klass, "mFlags")) {
        std::memcpy(&flags, intent_obj->field_data() + ff->offset, sizeof(flags));
      }
    }
    const bool same_top = dotted == class_name;
    const bool top_finishing = ActivityMarkedFinishing(activity_);
    const bool singleton_mode = (mode == 1 || mode == 2 || mode == 3);
    const bool flag_single_top = (flags & 0x20000000) != 0;
    if (same_top && !top_finishing && (singleton_mode || flag_single_top)) {
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmIntent",
                          "reuse top via onNewIntent cls=%s mode=%d flags=0x%x",
                          class_name.c_str(), mode, flags);
#endif
      // AOSP Activity.deliverNewIntent：先替换 mIntent，再回调 onNewIntent。
      if (VField* intent_f = FindInstanceField(activity_->klass, "mIntent")) {
        SetRefField(activity_, intent_f->offset, intent);
      }
      Value ni_arg[2] = {};
      ni_arg[0].ref = activity_;
      ni_arg[1].ref = intent;
      if (!CallInstrumentation("callActivityOnNewIntent",
                               {"Landroid/app/Activity;", "Landroid/content/Intent;"},
                               ni_arg, 2)) {
        return false;
      }
      mark("onNewIntent");
      CallVirtualOn(activity_, "performResume", {}, "V", nullptr, 0, nullptr);
      CallVirtualOn(activity_, "onPostResume", {}, "V", nullptr, 0, nullptr);
      mark("reuse.resume");
      *out = activity_;
      return true;
    }
  }
  if (activity_ != nullptr) {
    // AOSP：旧 Activity 先 onPause；onStop（/被 finish 时的 onDestroy）延后到
    // 新 Activity 首帧已经可见之后再跑，避免旧页面释放工作拖住新页面出画。
    CallVirtualOn(activity_, "performPause", {}, "V", nullptr, 0, nullptr);
    activity_stack_.push_back(activity_);
    QueueDeferredStop(activity_);
  }
  mark("old.pause");

  VObject* next_activity = nullptr;
  if (!InstantiateComponent("activity", class_name, &next_activity)) return false;
  ApplyActivityTheme(next_activity, class_name);
  nestvm::runtime::SetForegroundActivity(next_activity, auto_launched);
  SyncTopActivityForActivityManager(state_, base_context_, next_activity);
  mark("instantiate");
  if (VField* intent_f = FindInstanceField(next_activity->klass, "mIntent")) {
    SetRefField(next_activity, intent_f->offset, intent);
  }
  if (VField* rc_f = FindInstanceField(next_activity->klass, "mLaunchedRequestCode")) {
    int32_t rc = request_code;
    std::memcpy(next_activity->field_data() + rc_f->offset, &rc, sizeof(rc));
  }
  Value attach_args[4] = {};
  attach_args[0].ref = base_context_;
  attach_args[1].ref = activity_thread_;
  attach_args[2].ref = CurrentInstrumentation();
  attach_args[3].ref = intent;
  if (!CallVirtualOn(next_activity, "attach",
                     {"Landroid/content/Context;", "Landroid/app/ActivityThread;",
                      "Landroid/app/Instrumentation;", "Landroid/content/Intent;"},
                     "V", attach_args, 4, nullptr)) {
    return false;
  }
  mark("attach");
  Value create_arg[2] = {};
  create_arg[0].ref = next_activity;
  if (!CallInstrumentation("callActivityOnCreate",
                           {"Landroid/app/Activity;", "Landroid/os/Bundle;"},
                           create_arg, 2)) {
    return false;
  }
  mark("onCreate");
  if (!CallVirtualOn(next_activity, "performStart", {}, "V", nullptr, 0, nullptr)) {
    return false;
  }
  mark("onStart");
  Value post_create_arg[2] = {};
  post_create_arg[0].ref = next_activity;
  if (!CallInstrumentation("callActivityOnPostCreate",
                           {"Landroid/app/Activity;", "Landroid/os/Bundle;"},
                           post_create_arg, 2)) {
    return false;
  }
  mark("onPostCreate");
  if (!CallVirtualOn(next_activity, "performResume", {}, "V", nullptr, 0, nullptr)) {
    return false;
  }
  mark("onResume");
  if (!CallVirtualOn(next_activity, "onPostResume", {}, "V", nullptr, 0, nullptr)) {
    return false;
  }
  mark("onPostResume");
  *out = next_activity;
  return true;
}

// AOSP ProviderInfo 装配：manifest ProviderEntry -> 真实实例（字段面 =
// framework_builtins ProviderInfo；值语义 = AOSP ProviderInfo/PackageItemInfo/
// ComponentInfo 公开字段）。authority 保留 ';'-多值原串（AOSP ContentProvider
// setAuthorities 内拆分口径的源串）；name = 相对名展开（AOSP PackageItemInfo）。
// 供 BuildProviderInfo（attachInfo 链）与 resolveContentProvider 注册表共用。
nestvm::runtime::VObject* AssembleProviderInfo(nestvm::runtime::VMState& state,
                                              const std::string& package_name,
                                              const apk::ProviderEntry& entry,
                                              nestvm::runtime::VObject** out,
                                              std::string* error) {
  VClass* klass = state.linker->FindClass("Landroid/content/pm/ProviderInfo;");
  if (klass == nullptr) {
    if (error != nullptr) *error = "ProviderInfo: Landroid/content/pm/ProviderInfo; class missing";
    return nullptr;
  }
  VObject* info = state.linker->AllocObject(klass);
  if (info == nullptr) {
    if (error != nullptr) *error = "ProviderInfo: instance alloc failed (OOM)";
    return nullptr;
  }
  const apk::ProviderEntry& e = entry;
  auto set_str = [&](const char* field, const std::string& v) {
    if (v.empty()) return;  // AOSP：未声明属性保持 null
    VField* f = FindInstanceField(klass, field);
    if (f == nullptr) return;
    VString* s = AllocUtf8String(state, v);
    if (s != nullptr) SetRefField(info, f->offset, reinterpret_cast<ObjHeader*>(s));
  };
  auto set_bool = [&](const char* field, bool v) {
    VField* f = FindInstanceField(klass, field);
    if (f == nullptr) return;
    uint64_t slot = v ? 1 : 0;
    std::memcpy(info->field_data() + f->offset, &slot, sizeof(slot));
  };
  auto set_int = [&](const char* field, int32_t v) {
    VField* f = FindInstanceField(klass, field);
    if (f == nullptr) return;
    uint64_t slot = static_cast<uint64_t>(static_cast<uint32_t>(v));
    std::memcpy(info->field_data() + f->offset, &slot, sizeof(slot));
  };
  set_str("name", ExpandName(package_name, e.name));  // 相对名展开（AOSP 同口径）
  set_str("packageName", package_name);
  set_str("authority", e.authorities);
  // processName：AOSP buildProcessName——空 = 包名；':' 前缀 = 私有进程 pkg+name；
  // 其余（含全局进程名）原样。
  std::string proc = e.process_name;
  if (proc.empty()) {
    proc = package_name;
  } else if (proc[0] == ':') {
    proc = package_name + proc;
  }
  set_str("processName", proc);
  set_str("readPermission", e.read_permission);
  set_str("writePermission", e.write_permission);
  set_bool("exported", e.exported);
  set_bool("enabled", e.enabled);
  set_bool("multiprocess", e.multiprocess);
  // grantUriPermissions（0x0101001b 值投影）：FileProvider.attachInfo 消费面。
  // pathPermissions 后置：<path-permission> 元组投影待需求出现再补（字段面已留）。
  set_bool("grantUriPermissions", e.grant_uri_permissions);
  set_int("initOrder", e.init_order);
  // applicationInfo = Context 服务桥单例（AOSP ComponentInfo.applicationInfo 同源）
  VField* ai_f = FindInstanceField(klass, "applicationInfo");
  if (ai_f != nullptr) {
    SetRefField(info, ai_f->offset, nestvm::runtime::GetContextApplicationInfo());
  }
  // metaData：<meta-data> 投影（AOSP：无 <meta-data> = null）
  if (!e.meta_data.empty()) {
    std::string bundle_error;
    VObject* bundle = AssembleMetaBundle(state, e.meta_data, &bundle_error);
    if (bundle == nullptr) {
      if (error != nullptr) {
        *error = bundle_error.empty() ? std::string("metaData: Bundle assembly failed")
                                      : bundle_error;
      }
      return nullptr;
    }
    VField* md_f = FindInstanceField(klass, "metaData");
    if (md_f != nullptr) SetRefField(info, md_f->offset, bundle);
  }
  *out = info;
  return info;
}

// Resources 面字节缝挂载（session -> framework_builtins；幂等）
void InstallResourceSeam() {
  nestvm::runtime::SetResourceSeam(nestvm::runtime::ResourceSeam{
      &apk::ReadResourceFile,
      &apk::LookupResourceId,
      &apk::ParseResourceXml,
      &apk::LookupResourceString,
      &apk::LookupResourceStringArray,
      &apk::LookupResourceIntArray,
      &apk::LookupResourceValue,
      &apk::LookupResourceStyle,
      &apk::LookupResourceStyleCached,
      &apk::LookupResourceName,
      &apk::ReadAssetFile,
      &apk::ListAssetDir,
      &apk::OpenAssetFd,
      &apk::OpenResourceFd,
      &apk::ReadApkEntryFile,
      &apk::LookupResourceDensity,
  });
}

void LifecycleDriver::RecordProviderRegistration(const std::string& line) {
  provider_registration_.push_back(line);
  if (diagnostic_sink_) diagnostic_sink_(line);
}

// authority 注册（';' 多值逐键 + 原串；预装配与 attach 时共用——AOSP PMS
// 全表可查语义：attachInfo 期间任意 authority 的 resolveContentProvider 命中）。
static void RegisterProviderAuthorities(VMState& state, const std::string& authorities,
                                        VObject* info) {
  if (authorities.empty() || info == nullptr) return;
  size_t start = 0;
  do {
    size_t semi = authorities.find(';', start);
    std::string tok =
        authorities.substr(start, semi == std::string::npos ? std::string::npos : semi - start);
    if (!tok.empty()) nestvm::runtime::RegisterProviderInfo(state, tok, info);
    start = semi == std::string::npos ? authorities.size() : semi + 1;
  } while (start < authorities.size());
  nestvm::runtime::RegisterProviderInfo(state, authorities, info);
}

// attachInfo 链装配入口（诊断收口；实例 = AssembleProviderInfo 同型）
bool LifecycleDriver::BuildProviderInfo(const LifecycleConfig& config, const ProviderSpec& spec,
                                        VObject** out) {
  std::string reason;
  VObject* info =
      AssembleProviderInfo(state_, config.package_name, spec.entry, out, &reason);
  if (info == nullptr) {
    RecordProviderRegistration("attach-reg " + spec.class_name + " FAILED: " + reason);
    return Fail(state_.HasPendingException()
                    ? "ProviderInfo assembly: " + TakeExceptionDiagnosis()
                    : "ProviderInfo assembly failed: " + reason);
  }
  // 兜底注册（预装配若有遗漏，本次 attach 前自注册 -> 自身 resolveContentProvider
  // 命中；FileProvider.getPathStrategy 消费面；AOSP 语义 PMS 先于 attach 全知）。
  RegisterProviderAuthorities(state_, spec.entry.authorities, info);
  RecordProviderRegistration("attach-reg " + spec.entry.authorities + " ok");
  return true;
}

bool LifecycleDriver::Run(const LifecycleConfig& config) {
  struct Payload {
    LifecycleDriver* self;
    const LifecycleConfig* cfg;
    bool ok;
  };
  Payload payload{this, &config, false};
  bool entered = nestvm::runtime::RunGuestMainImpl(
      state_,
      [](VMState&, void* arg) -> bool {
        Payload* p = static_cast<Payload*>(arg);
        p->ok = p->self->RunOnCurrentGuestThread(*p->cfg);
        return p->ok;
      },
      &payload);
  return entered && payload.ok;
}

bool LifecycleDriver::RunOnCurrentGuestThread(const LifecycleConfig& config) {
  LifecycleDispatchScope lifecycle_scope;
  phases_.clear();
  error_.clear();
  ok_ = true;
  app_component_factory_name_ = config.app_component_factory;
  launch_modes_ = config.activity_launch_modes;
  activity_themes_ = config.activity_themes;
  application_theme_ = config.application_theme;
  nestvm::runtime::SetAppThemeResId(application_theme_);
  nestvm::runtime::ClearPendingActivityLaunch();  // 起点清（跨轮残留）
  nestvm::runtime::GuestSafepointPoll();  // 主线程 active 期间的 GC 安全点

  // Resources 面字节缝（session arsc/zip/AXML 解析；幂等自挂——设备/宿主测试
  // 零额外接线，未跑 Run 的宿主面保持"查无"语义不变）
  InstallResourceSeam();

  // manifest ProviderEntry -> ProviderInfo 全量预装配注册（AOSP PMS 全表可查
  // 语义：任一 provider attachInfo 期间可 resolveContentProvider 任意 authority
  // ——FileProvider.parsePathStrategy 消费面）。authority ';' 多值逐键注册（AOSP
  // 每 authority 一条记录同口径）。装配失败 = 该键查无（后续 loadXmlMetaData
  // 缺口可见），不阻塞生命周期链。
  provider_registration_.clear();
  for (const ProviderSpec& p : config.providers) {
    VObject* info = nullptr;
    std::string reason;
    if (AssembleProviderInfo(state_, config.package_name, p.entry, &info, &reason) == nullptr) {
      state_.ClearException();
      RecordProviderRegistration("pre-reg " + p.class_name + " FAILED: " + reason);
      continue;
    }
    RegisterProviderAuthorities(state_, p.entry.authorities, info);
    RecordProviderRegistration("pre-reg " + p.class_name + " auth=" + p.entry.authorities + " ok");
  }

  // 每步观测 + 失败即停（docs 11 章 S5：Guest 异常记录后终止启动）
  // AOSP 启动事务语义：ActivityThread 在同一个 EXECUTE_TRANSACTION 消息里
  // 连续跑完 onCreate→onStart→onPostCreate→onResume→onPostResume→addView，
  // 期间 Handler.post 的任务排在事务之后；ViewRootImpl 通过 Choreographer
  // 同步屏障优先完成首帧 traversal。因此 Activity 生命周期到首帧之间不能
  // 每阶段清空主 Looper 队列（会把广告/RN/主题等重任务全跑完才出首画）。
  bool defer_phase_pump = false;
  auto phase = [this, &defer_phase_pump](const std::string& name, auto&& fn) -> bool {
    nestvm::runtime::GuestSafepointPoll();  // 阶段边界安全点
    PhaseRecord rec;
    rec.name = name;
    if (observer_) observer_(name, true, nullptr);
    auto t0 = std::chrono::steady_clock::now();
    std::string reason;
    rec.ok = fn(&reason);
    const auto elapsed = std::chrono::steady_clock::now() - t0;
    rec.elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
    rec.elapsed_ms = rec.elapsed_us / 1000;
    rec.error = reason;
    phases_.push_back(rec);
    if (observer_) observer_(name, false, &phases_.back());
    if (!rec.ok) {
      error_ = name + ": " + reason;
      ok_ = false;
      return false;
    }
    // M4.3 消息泵（docs 14.10）：阶段间只派发**已到期**消息（realtime 语义，
    // 与 session tick 一致）。旧实现用虚拟时间推进 postDelayed，启动期会把
    // 应用的延迟初始化/网络重试任务提前连跑，activity.launch 被拖到 90s+；
    // AOSP 主线程不会快进延迟消息，这里按真实时间出队，启动阶段只推进
    // 立即任务，延迟任务留给首帧后的 session tick。
    // dispatch 抛 guest 异常：记录 messagePump 缺口但**不中止**——真机语义是
    // 未捕获异常崩溃进程，本 VM 里这类异常多来自长尾 API 缺口，不应阻断与
    // 首个画面无关的主流程。
    if (!defer_phase_pump) {
      std::string pump_err;
      auto pump_t0 = std::chrono::steady_clock::now();
      if (!nestvm::runtime::PumpLooperQueuesRealtime(state_, &pump_err, nullptr)) {
        PhaseRecord prec;
        prec.name = "messagePump";
        prec.ok = false;
        prec.error = pump_err;
        if (observer_) observer_("messagePump", true, nullptr);
        phases_.push_back(prec);
        if (observer_) observer_("messagePump", false, &phases_.back());
        if (diagnostic_sink_) diagnostic_sink_("messagePump tolerated: " + pump_err);
      }
      auto pump_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now() - pump_t0)
                         .count();
      if (pump_ms >= 100 && diagnostic_sink_) {
        diagnostic_sink_("pump after " + name + " took " + std::to_string(pump_ms) + " ms");
      }
    }
    nestvm::runtime::GuestSafepointPoll();  // 阶段收尾安全点（pump 后锁已释放）
    // AOSP 语义：应用可通过 ContextImpl.mPackageInfo.mClassLoader 安装自定义
    // ClassLoader（动态模块 auto-init 钩子）；下一阶段Class加载走新 loader。
    if (base_context_ != nullptr) {
      if (VObject* installed =
              nestvm::runtime::SyncAppClassLoaderFromContext(state_, base_context_)) {
        app_loader_ = installed;
      }
    }
    return true;
  };

  // providers：descending initOrder（Run 内再次排序，语义归驱动器）
  std::vector<ProviderSpec> providers = config.providers;
  std::stable_sort(providers.begin(), providers.end(),
                   [](const ProviderSpec& a, const ProviderSpec& b) {
                     return a.init_order > b.init_order;
                   });

  // 冷启动 launch Intent 由驱动提前构建：AOSP 中它在进程启动的
  // LAUNCH_ACTIVITY 事务里已存在，Application 初始化期间即可被框架/应用读取。
  VObject* launch_intent = nullptr;

  // ---- S4 最小 Framework state（docs 19.1）----
  if (!phase("frameworkState", [&](std::string* reason) {
        using nestvm::runtime::ClassLinker;
        ClassLinker* linker = state_.linker;
        auto* thread_cls = linker->FindClass("Landroid/app/ActivityThread;");
        auto* instr_cls = linker->FindClass("Landroid/app/Instrumentation;");
        auto* ctxw_cls = linker->FindClass("Landroid/content/ContextWrapper;");
        if (thread_cls == nullptr || instr_cls == nullptr || ctxw_cls == nullptr) {
          *reason = "framework builtins missing (RegisterFrameworkBuiltins?)";
          return false;
        }
        if (!Instantiate("android.app.ActivityThread", &activity_thread_)) {
          *reason = error_;
          return false;
        }
        if (!Instantiate("android.app.Instrumentation", &instrumentation_)) {
          *reason = error_;
          return false;
        }
        // base Context 由 VM 自己构造（AOSP ContextImpl）：叶子 Context 承接
        // 包名/资源/主题/服务（全走 VmContext）。不能传 mBase=null 的
        // ContextWrapper——那会让 getBaseContext/getPackageName/getAssets 全 null。
        if (!Instantiate("android.app.ContextImpl", &base_context_)) {
          *reason = error_;
          return false;
        }
        // Context 绑定：包名（docs 29.2 ①：虚拟身份类加载前就绪）
        VField* pkg_f = FindInstanceField(base_context_->klass, "mPackageName");
        if (pkg_f != nullptr && !config.package_name.empty()) {
          VString* pkg =
              state_.linker->AllocString(std::u16string(config.package_name.begin(),
                                                        config.package_name.end()));
          SetRefField(base_context_, pkg_f->offset, reinterpret_cast<ObjHeader*>(pkg));
        }
        // ActivityThread 状态：sCurrentActivityThread / mInstrumentation
        // C++ 侧 CurrentActivityThread 固定读 static_storage[0]；同时按名称写 Java
        // 字段 sCurrentActivityThread，保证两侧看到同一个 ActivityThread 实例。
        if (!thread_cls->static_storage.empty()) {
          thread_cls->static_storage[0].ref = activity_thread_;
        }
        for (auto& sf : thread_cls->static_fields) {
          if (sf.name == "sCurrentActivityThread") {
            thread_cls->static_storage[sf.offset].ref = activity_thread_;
            break;
          }
        }
        VField* instr_f = FindInstanceField(activity_thread_->klass, "mInstrumentation");
        if (instr_f != nullptr) SetRefField(activity_thread_, instr_f->offset, instrumentation_);
        // AOSP ActivityThread 启动事务语义：进程主 Looper 队列中挂有待处理的
        // LAUNCH_ACTIVITY 消息（what=159，obj=ClientTransaction 携带
        // LaunchActivityItem: mIntent/mInfo/mReferrer/mState），Application
        // 绑定与初始化期间保持可见，直到启动 Activity 前由驱动派发给 mH。
        if (!config.activity_class.empty()) {
          VObject* launch_data_uri = nullptr;
          if (!Instantiate("android.content.Intent", &launch_intent)) {
            *reason = error_;
            return false;
          }
          auto set_intent_str = [&](const char* method, const std::string& value) {
            Value v{};
            v.ref = reinterpret_cast<ObjHeader*>(AllocUtf8String(state_, value));
            return CallVirtualOn(launch_intent, method, {"Ljava/lang/String;"},
                                 "Landroid/content/Intent;", &v, 1, nullptr);
          };
          const bool shortcut_launch =
              !config.launch_action.empty() || !config.launch_data.empty();
          const std::string launch_action =
              config.launch_action.empty()
                  ? (shortcut_launch ? "android.intent.action.VIEW"
                                     : "android.intent.action.MAIN")
                  : config.launch_action;
          if (!set_intent_str("setAction", launch_action) ||
              (!shortcut_launch &&
               !set_intent_str("addCategory", config.launcher_category))) {
            *reason = error_;
            return false;
          }
          if (!config.launch_data.empty()) {
            if (!Instantiate("android.net.Uri", &launch_data_uri)) {
              *reason = error_;
              return false;
            }
            VField* uri_field = FindInstanceField(launch_data_uri->klass, "mUriString");
            if (uri_field == nullptr) {
              *reason = "Uri.mUriString field missing";
              return false;
            }
            SetRefField(launch_data_uri, uri_field->offset,
                        reinterpret_cast<ObjHeader*>(
                            AllocUtf8String(state_, config.launch_data)));
            Value uri_arg{};
            uri_arg.ref = reinterpret_cast<ObjHeader*>(launch_data_uri);
            if (!CallVirtualOn(launch_intent, "setData", {"Landroid/net/Uri;"},
                               "Landroid/content/Intent;", &uri_arg, 1, nullptr)) {
              *reason = error_;
              return false;
            }
          }
          {
            const std::string& target_package =
                config.launch_target_package.empty() ? config.package_name
                                                     : config.launch_target_package;
            Value cn[2] = {};
            cn[0].ref = reinterpret_cast<ObjHeader*>(
                AllocUtf8String(state_, target_package));
            cn[1].ref = reinterpret_cast<ObjHeader*>(
                AllocUtf8String(state_, config.activity_class));
            if (!CallVirtualOn(launch_intent, "setClassName",
                               {"Ljava/lang/String;", "Ljava/lang/String;"},
                               "Landroid/content/Intent;", cn, 2, nullptr)) {
              *reason = error_;
              return false;
            }
          }
          {
            Value flags{};
            flags.i = 0x10200000;  // NEW_TASK | RESET_TASK_IF_NEEDED
            if (!CallVirtualOn(launch_intent, "addFlags", {"I"},
                               "Landroid/content/Intent;", &flags, 1, nullptr)) {
              *reason = error_;
              return false;
            }
          }
          VObject* activity_info = nullptr;
          if (!Instantiate("android.content.pm.ActivityInfo", &activity_info)) {
            *reason = error_;
            return false;
          }
          for (const char* field_name : {"packageName", "processName"}) {
            VField* f = FindInstanceField(activity_info->klass, field_name);
            if (f != nullptr) {
              VString* v = AllocUtf8String(state_, config.package_name);
              SetRefField(activity_info, f->offset, reinterpret_cast<ObjHeader*>(v));
            }
          }
          Value pl[3] = {};
          pl[0].ref = reinterpret_cast<ObjHeader*>(launch_intent);
          pl[1].ref = reinterpret_cast<ObjHeader*>(activity_info);
          pl[2].ref = nullptr;  // referrer
          if (!CallVirtualOn(activity_thread_, "installPendingLaunch",
                             {"Landroid/content/Intent;",
                              "Landroid/content/pm/ActivityInfo;",
                              "Ljava/lang/String;"},
                             "V", pl, 3, nullptr)) {
            *reason = error_;
            return false;
          }
        }
        return true;
      })) {
    return false;
  }

  // ---- S4.5：AppComponentFactory（AOSP LoadedApk.createClassLoader）----
  if (!phase("appComponentFactory", [&](std::string* reason) {
        VObject* app_info = nestvm::runtime::GetContextApplicationInfo();
        if (!InstantiateAppComponentFactory(app_info)) {
          state_.ClearException();
          reason->clear();
        }
        return true;
      })) {
    return false;
  }

  // ---- S5：Application ----
  if (!phase("application.create", [&](std::string* reason) {
        if (!InstantiateComponent("application", config.application_class, &application_)) {
          *reason = error_;
          return false;
        }
        state_.guest.services.initial_application = application_;
        VField* app_f = FindInstanceField(activity_thread_->klass, "mInitialApplication");
        if (app_f != nullptr) SetRefField(activity_thread_, app_f->offset, application_);
        // AOSP ActivityThread.mBoundApplication：绑定信息（LoadedApk/ApplicationInfo）。
        // 加固壳（如 MyJni.run/cp/ip）通过 JNI 读 mBoundApplication 完成 Application
        // 替换；缺字段会导致 NoSuchFieldError 使替换静默失败。
        if (VField* bound_f = FindInstanceField(activity_thread_->klass, "mBoundApplication")) {
          if (VClass* bind_cls = state_.linker->FindClass(
                  "Landroid/app/ActivityThread$AppBindData;")) {
            if (VObject* bind = state_.linker->AllocObject(bind_cls)) {
              auto set_ref = [&](const char* name, ObjHeader* v) {
                if (v == nullptr) return;
                if (VField* f = FindInstanceField(bind_cls, name)) {
                  SetRefField(bind, f->offset, v);
                }
              };
              if (base_context_ != nullptr) {
                if (VField* pkg_f = FindInstanceField(base_context_->klass, "mPackageInfo")) {
                  set_ref("info", GetRefField(base_context_, pkg_f->offset));
                }
              }
              set_ref("appInfo", nestvm::runtime::GetContextApplicationInfo());
              if (VString* proc = AllocUtf8String(state_, config.package_name)) {
                set_ref("processName", reinterpret_cast<ObjHeader*>(proc));
              }
              set_ref("instrumentation", reinterpret_cast<ObjHeader*>(instrumentation_));
              SetRefField(activity_thread_, bound_f->offset,
                          reinterpret_cast<ObjHeader*>(bind));
            }
          }
        }
        // AOSP：ContextImpl.mOuterContext 指向 Application（setOuterContext 语义）
        if (base_context_ != nullptr) {
          if (VField* outer_f = FindInstanceField(base_context_->klass, "mOuterContext")) {
            SetRefField(base_context_, outer_f->offset,
                        reinterpret_cast<ObjHeader*>(application_));
          }
        }
        // AOSP ContextImpl.mPackageInfo(LoadedApk).mApplication 指向当前顶层 Application；
        // 加固壳会在 onCreate 中经 JNI 将 mApplication 替换为真实 Application。
        if (base_context_ != nullptr) {
          VField* pkg_f = FindInstanceField(base_context_->klass, "mPackageInfo");
          if (pkg_f != nullptr) {
            VObject* lapk =
                reinterpret_cast<VObject*>(GetRefField(base_context_, pkg_f->offset));
            if (lapk != nullptr && lapk->klass != nullptr) {
              if (VField* app_f2 = FindInstanceField(lapk->klass, "mApplication")) {
                SetRefField(lapk, app_f2->offset, reinterpret_cast<ObjHeader*>(application_));
              }
              if (VField* name_f = FindInstanceField(lapk->klass, "mPackageName")) {
                VString* pkg_name = AllocUtf8String(state_, config.package_name);
                if (pkg_name != nullptr) {
                  SetRefField(lapk, name_f->offset,
                              reinterpret_cast<ObjHeader*>(pkg_name));
                }
              }
            }
          }
        }
        return true;
      })) {
    return false;
  }

  if (activity_thread_ != nullptr) {
    Value dbg{};
    dbg.ref = reinterpret_cast<ObjHeader*>(
        AllocUtf8String(state_, "before-application.attachBaseContext"));
    CallVirtualOn(activity_thread_, "debugMainQueue", {"Ljava/lang/String;"}, "V", &dbg, 1,
                  nullptr);
  }
  if (!phase("application.attachBaseContext", [&](std::string* reason) {
        // getApplicationContext 语义：base 上的 app context = Application（AOSP ContextImpl）
        VField* app_ctx_f = FindInstanceField(base_context_->klass, "mApplicationContext");
        if (app_ctx_f != nullptr) SetRefField(base_context_, app_ctx_f->offset, application_);
        Value ctx{};
        ctx.ref = base_context_;
        if (!CallVirtualOn(application_, "attachBaseContext", {"Landroid/content/Context;"}, "V",
                           &ctx, 1, nullptr)) {
          *reason = error_;
          return false;
        }
        return true;
      })) {
    return false;
  }

  // ---- install Providers（docs 19.2：descending initOrder，逐个 attachInfo+onCreate）----
  std::vector<VObject*> provider_objs;
  provider_objs.reserve(providers.size());
  for (size_t i = 0; i < providers.size(); i++) {
    const std::string declared_process = providers[i].entry.process_name;
    if (declared_process.empty()) {
      state_.guest.services.current_process_name = config.package_name;
    } else if (declared_process.front() == ':') {
      state_.guest.services.current_process_name = config.package_name + declared_process;
    } else {
      state_.guest.services.current_process_name = declared_process;
    }
    const std::string tag = "provider[" + std::to_string(i) + "]";
    VObject* pobj = nullptr;
    if (!phase(tag + ".create", [&](std::string* reason) {
          if (!InstantiateComponent("provider", providers[i].class_name, &pobj)) {
            *reason = error_;
            return false;
          }
          return true;
        })) {
      return false;
    }
    provider_objs.push_back(pobj);
    // Register provider instance for ContentResolver dispatch and record its
    // manifest process (worker-process simulation during provider calls).
    if (!providers[i].entry.authorities.empty()) {
      std::string proc = providers[i].entry.process_name;
      if (!proc.empty() && proc[0] == ':') {
        proc = config.package_name + proc;
      }
      nestvm::runtime::RegisterContentProviderAuthorities(
          state_, providers[i].entry.authorities, pobj);
      nestvm::runtime::RegisterContentProviderProcessName(
          state_, providers[i].entry.authorities, proc);
    }
    if (!phase(tag + ".attachInfo", [&](std::string* reason) {
          // AOSP installProvider：attachInfo(context, ProviderInfo) 携真实
          // ProviderInfo（manifest 值投影装配，attachInfo 覆写读字段不空指针）；
          // context = Application（AOSP ActivityThread.installContentProviders(app, ...)
          // -> installProvider 经 ContextImpl.getOuterContext 取 Application 实例——
          // provider 侧 (Application) getContext() 强转语义成立）
          VObject* info = nullptr;
          if (!BuildProviderInfo(config, providers[i], &info)) {
            *reason = error_;
            return false;
          }
          Value args[2] = {};
          args[0].ref = application_;
          args[1].ref = info;
          if (!CallVirtualOn(pobj, "attachInfo",
                             {"Landroid/content/Context;", "Landroid/content/pm/ProviderInfo;"},
                             "V", args, 2, nullptr)) {
            *reason = error_;
            return false;
          }
          return true;
        })) {
      return false;
    }
    if (!phase(tag + ".onCreate", [&](std::string* reason) {
          // AOSP ContentProvider.attachInfo 内调 onCreate，返回值忽略；异常上抛（S5）
          if (!CallVirtualOn(pobj, "onCreate", {}, "Z", nullptr, 0, nullptr)) {
            *reason = error_;
            return false;
          }
          return true;
        })) {
      return false;
    }
  }
  state_.guest.services.current_process_name = config.package_name;

  if (!phase("application.onCreate", [&](std::string* reason) {
        Value app_arg[1] = {};
        app_arg[0].ref = application_;
        if (!CallInstrumentation("callApplicationOnCreate",
                                 {"Landroid/app/Application;"}, app_arg, 1)) {
          *reason = error_;
          return false;
        }
        return true;
      })) {
    return false;
  }

  // ---- S6：launcher Activity（docs 19.3）----
  if (!config.activity_class.empty()) {
    // AOSP ActivityThread 在构造 Activity 前处理主队列中的 LAUNCH_ACTIVITY
    // 事务消息（mH.dispatchMessage）；VM 直接驱动生命周期，这里补派发。
    if (activity_thread_ != nullptr) {
      Value disp{};
      if (!CallVirtualOn(activity_thread_, "dispatchPendingLaunch", {}, "Z", nullptr, 0,
                         &disp)) {
        state_.ClearException();
      }
    }
    if (!phase("activity.create", [&](std::string* reason) {
          if (!Instantiate(config.activity_class, &activity_)) {
            *reason = error_;
            return false;
          }
          ApplyActivityTheme(activity_, config.activity_class);
          nestvm::runtime::SetForegroundActivity(activity_, false);
          SyncTopActivityForActivityManager(state_, base_context_, activity_);
          return true;
        })) {
      return false;
    }
    if (!phase("activity.attach", [&](std::string* reason) {
          // AOSP ActivityThread.handleLaunchActivity：每个 Activity 的启动
          // Intent 非空。Launcher 冷启动使用进程启动事务中记录的 MAIN +
          // LAUNCHER + 显式组件 + NEW_TASK/RESET_TASK_IF_NEEDED Intent。
          if (launch_intent == nullptr) {
            *reason = "launch intent unavailable";
            return false;
          }
          Value args[4] = {};
          args[0].ref = base_context_;
          args[1].ref = activity_thread_;
          args[2].ref = CurrentInstrumentation();
          args[3].ref = reinterpret_cast<ObjHeader*>(launch_intent);
          if (!CallVirtualOn(activity_, "attach",
                             {"Landroid/content/Context;", "Landroid/app/ActivityThread;",
                              "Landroid/app/Instrumentation;", "Landroid/content/Intent;"},
                             "V", args, 4, nullptr)) {
            *reason = error_;
            return false;
          }
          return true;
        })) {
      return false;
    }
    struct Step {
      const char* name;
      const char* method;
      bool has_bundle;
    };
    // AOSP Activity 生命周期顺序：onCreate -> onStart -> onPostCreate ->
    // onResume -> onPostResume。onPostCreate 是 app 挂"一次性的建立动作"的
    // 标准点（Activity 生命周期 onPostCreate 后构建内容容器）。
    defer_phase_pump = true;
    const Step kSteps[] = {
        {"activity.onCreate", "performCreate", true},
        {"activity.onStart", "performStart", false},
        {"activity.onPostCreate", "onPostCreate", true},
        {"activity.onResume", "performResume", false},
        {"activity.onPostResume", "onPostResume", false},
    };
    for (const Step& s : kSteps) {
      if (!phase(s.name, [&](std::string* reason) {
            if (std::strcmp(s.method, "performCreate") == 0) {
              Value args[2] = {};
              args[0].ref = activity_;
              if (!CallInstrumentation("callActivityOnCreate",
                                       {"Landroid/app/Activity;", "Landroid/os/Bundle;"},
                                       args, 2)) {
                *reason = error_;
                return false;
              }
              return true;
            }
            if (std::strcmp(s.method, "onPostCreate") == 0) {
              Value args[2] = {};
              args[0].ref = activity_;
              if (!CallInstrumentation("callActivityOnPostCreate",
                                       {"Landroid/app/Activity;", "Landroid/os/Bundle;"},
                                       args, 2)) {
                *reason = error_;
                return false;
              }
              return true;
            }
            Value args[1] = {};  // savedInstanceState = null
            const Value* ap = nullptr;
            size_t an = 0;
            std::vector<std::string> params;
            if (s.has_bundle) {
              params.push_back("Landroid/os/Bundle;");
              ap = args;
              an = 1;
            }
            if (!CallVirtualOn(activity_, s.method, std::move(params), "V", ap, an, nullptr)) {
              *reason = error_;
              return false;
            }
            return true;
          })) {
        return false;
      }
    }

    // ---- startActivity 请求排空（AOSP AMS 调度等价面）----
    // 当前 Activity 到 onPostResume 后，按 guest 请求逐个驱动目标 Activity
    // （AOSP 顺序：旧 onPause/onStop -> 新 attach -> onCreate/onStart/onResume/
    // onPostResume）。首帧以最终前台 Activity 的内容树出画。
    for (int guard = 0; guard < 8; guard++) {
      std::string launch_pkg;
      std::string launch_cls;
      ObjHeader* launch_intent = nullptr;
      bool launch_from_lifecycle = false;
      int launch_request_code = -1;
      if (!nestvm::runtime::TakePendingActivityLaunch(&launch_pkg, &launch_cls,
                                                     &launch_intent,
                                                     &launch_from_lifecycle,
                                                     &launch_request_code)) {
        break;
      }
      // 同一 Activity 的 singleTask/singleTop 自拉起（常见于启动路由把 launcher
      // intent 转成 app 内 schema）在 AOSP 中要经过主 Looper 的下一条消息。
      // 先把当前已到期的立即消息（如已排队的观察者回调）派发掉，再投递
      // onNewIntent，避免新 intent 回调抢在已排队的 UI 状态更新之前执行。
      if (activity_ != nullptr && activity_->klass != nullptr) {
        const std::string current = nestvm::classpath::DescriptorToDot(
            activity_->klass->descriptor);
        if (current == launch_cls) {
          std::string pump_err;
          nestvm::runtime::PumpLooperQueuesRealtimeBudget(
              state_, &pump_err, nullptr, 128, false);
          if (state_.HasPendingException()) state_.ClearException();
        }
      }
      const std::string tag = "activity.launch[" +
                              nestvm::classpath::DescriptorToDot(launch_cls) + "]";
      VObject* next_activity = nullptr;
      if (!phase(tag, [&](std::string* reason) {
            if (!LaunchActivity(launch_cls, launch_intent, &next_activity,
                                launch_from_lifecycle, launch_request_code)) {
              *reason = error_;
              return false;
            }
            return true;
          })) {
        return false;
      }
      activity_ = next_activity;
    }
  }

  // ---- M4.2：首帧管线（docs 10 章 19.6：addView→traversal→submit→present
  // →mark first frame）。仅在钩子存在且 Activity 已 RESUMED（onPostResume
  // 已跑完）时执行；未设钩子时 phase 序列保持 M4.1 的 13 项不变。----
  if (first_frame_presenter_ && activity_ != nullptr) {
    // 内容视图可能由主 Looper 上的异步任务稍后设置；先按真实 Looper 语义
    // pump 已到期消息等待内容就绪，避免把合法的异步首屏误判为启动失败。
    WaitForActivityContent(60000);
    PhaseRunner runner = [&phase](const std::string& name,
                                  const std::function<bool(std::string*)>& fn) {
      return phase(name, fn);
    };
    std::string reason;
    if (!first_frame_presenter_(activity_, runner, &reason)) {
      // run_phase 内失败已带 "phase 名: 原因" 落 error_；钩子级失败补前缀。
      if (error_.empty()) error_ = reason.empty() ? "firstFrame: failed" : "firstFrame: " + reason;
      ok_ = false;
      return false;
    }
  }

  // 首帧已现：解除延迟，后续生命周期/会话阶段恢复正常消息泵。
  defer_phase_pump = false;
  return true;
}

bool LifecycleDriver::WaitForActivityContent(int timeout_ms) {
  auto has_dialog_window = []() {
    nestvm::runtime::DialogWindowInfo dialogs[8] = {};
    return nestvm::runtime::CollectDialogWindows(dialogs, 8) > 0;
  };
  if (ActivityContentView(state_, activity_) != nullptr || has_dialog_window()) return true;
  const auto start_time = std::chrono::steady_clock::now();
  const auto deadline = start_time + std::chrono::milliseconds(timeout_ms);
  bool reported = false;
  size_t total_pumped = 0;
  while (std::chrono::steady_clock::now() < deadline) {
    if (nestvm::runtime::GuestExecutionCancelled()) return false;
    // 等待首屏期间应用可能在主 Looper 消息里 startActivity（如启动页 ->
    // 首页）：等价于 AMS 切换，旧 Activity 压栈并驱动新 Activity 生命周期。
    for (int guard = 0; guard < 8; guard++) {
      std::string launch_pkg;
      std::string launch_cls;
      ObjHeader* launch_intent = nullptr;
      bool launch_from_lifecycle = false;
      int launch_request_code = -1;
      if (!nestvm::runtime::TakePendingActivityLaunch(
              &launch_pkg, &launch_cls, &launch_intent, &launch_from_lifecycle,
              &launch_request_code)) {
        break;
      }
      VObject* next_activity = nullptr;
      if (!LaunchActivity(launch_cls, launch_intent, &next_activity,
                          launch_from_lifecycle, launch_request_code)) {
        if (error_.empty()) error_ = "activity.launch: failed";
        ok_ = false;
        return false;
      }
      activity_ = next_activity;
#if defined(__ANDROID__)
      NESTVM_DEBUG_LOGI("NestVmProgress",
                          "contentWait switch activity -> %s",
                          launch_cls.c_str());
#endif
      if (ActivityContentView(state_, activity_) != nullptr || has_dialog_window()) return true;
    }
    std::string pump_err;
    size_t pumped = 0;
    nestvm::runtime::PumpLooperQueuesRealtime(state_, &pump_err, &pumped);
    total_pumped += pumped;
    if (state_.HasPendingException()) state_.ClearException();
    if (ActivityContentView(state_, activity_) != nullptr || has_dialog_window()) return true;
    // Activity 已 RESUMED 且主线程队列已空闲，仍没有 setContentView：这是合法的
    // 空内容窗口（AOSP 仍会安装 Decor/ActionBar 并绘制窗口背景），按可渲染空根
    // 继续首帧，而不是等待到超时。仍有待处理消息（异步 setContentView）时继续等。
    bool has_pending_message = false;
    (void)nestvm::runtime::NextLooperMessageDelayMs(state_, &has_pending_message);
    if (!has_pending_message &&
        nestvm::runtime::ResolveActivityWindowContent(state_, activity_, true) != nullptr) {
      return true;
    }
    if (!reported) {
      reported = true;
#if defined(__ANDROID__)
      NESTVM_DEBUG_LOGI("NestVmProgress",
                          "activity content pending; pumping main looper");
#endif
    }
    const auto waited_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - start_time)
                               .count();
    static thread_local int last_log_sec = -1;
    if (waited_ms >= 1000 && static_cast<int>(waited_ms / 1000) != last_log_sec) {
      last_log_sec = static_cast<int>(waited_ms / 1000);
#if defined(__ANDROID__)
      bool has_msg = false;
      const int64_t msg_delay = nestvm::runtime::NextLooperMessageDelayMs(state_, &has_msg);
      NESTVM_DEBUG_LOGI("NestVmProgress",
                          "contentWait t=%lldms pumped_total=%zu last_pumped=%zu has_msg=%d delay=%lld err=%s",
                          static_cast<long long>(waited_ms), total_pumped, pumped,
                          has_msg ? 1 : 0, static_cast<long long>(msg_delay),
                          pump_err.c_str());
#endif
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return ActivityContentView(state_, activity_) != nullptr || has_dialog_window();
}

LifecycleDriver::DeferredRetire* LifecycleDriver::FindDeferredRetire(VObject* activity) {
  if (activity == nullptr) return nullptr;
  for (auto& entry : pending_retire_) {
    if (entry.activity == activity) return &entry;
  }
  return nullptr;
}

void LifecycleDriver::QueueDeferredStop(VObject* activity) {
  if (activity == nullptr) return;
  if (FindDeferredRetire(activity) != nullptr) return;
  if (state_.heap != nullptr) state_.heap->Pin(activity);
  DeferredRetire entry;
  entry.activity = activity;
  entry.stopped = false;
  entry.destroy = false;
  pending_retire_.push_back(entry);
}

LifecycleDriver::DeferredRetire LifecycleDriver::TakeDeferredRetire(VObject* activity) {
  DeferredRetire empty;
  if (activity == nullptr) return empty;
  for (auto it = pending_retire_.begin(); it != pending_retire_.end(); ++it) {
    if (it->activity == activity) {
      DeferredRetire entry = *it;
      pending_retire_.erase(it);
      return entry;
    }
  }
  return empty;
}

void LifecycleDriver::RunDeferredActivityRetire() {
  if (pending_retire_.empty()) return;
  // move 出来再执行：生命周期回调里可能再次 startActivity/finish，从而向
  // pending_retire_ 追加新条目，不能边迭代边被重入破坏。
  std::vector<DeferredRetire> batch;
  batch.swap(pending_retire_);
  for (auto& entry : batch) {
    if (entry.activity == nullptr) continue;
    const auto t0 = std::chrono::steady_clock::now();
    if (!entry.stopped) {
      CallVirtualOn(entry.activity, "performStop", {}, "V", nullptr, 0, nullptr);
      if (state_.HasPendingException()) state_.ClearException();
    }
    const auto t1 = std::chrono::steady_clock::now();
    if (entry.destroy) {
      nestvm::runtime::NoteActivityFinished(entry.activity);
      CallVirtualOn(entry.activity, "performDestroy", {}, "V", nullptr, 0, nullptr);
      if (state_.HasPendingException()) state_.ClearException();
    }
#if defined(__ANDROID__)
    const long long stop_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  t1 - t0).count();
    const long long destroy_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - t1).count();
    NESTVM_DEBUG_LOGI("NestVmProgress",
                        "retire step %s stop=%lld ms destroy=%lld ms",
                        entry.destroy ? "stop.destroy" : "stop", stop_ms, destroy_ms);
#endif
    if (state_.heap != nullptr) state_.heap->Unpin(entry.activity);
  }
}

bool LifecycleDriver::ResumePendingActivities() {
  LifecycleDispatchScope lifecycle_scope;
  bool launched = false;
  bool transitioned = false;
  auto run_phase = [this](const std::string& name,
                          const std::function<bool(std::string*)>& fn) {
    PhaseRecord rec;
    rec.name = name;
    if (observer_) observer_(name, true, nullptr);
    auto started = std::chrono::steady_clock::now();
    rec.ok = fn(&rec.error);
    const auto elapsed_resume = std::chrono::steady_clock::now() - started;
    rec.elapsed_us =
        std::chrono::duration_cast<std::chrono::microseconds>(elapsed_resume).count();
    rec.elapsed_ms = rec.elapsed_us / 1000;
    phases_.push_back(rec);
    if (observer_) observer_(name, false, &phases_.back());
    if (!rec.ok) {
      error_ = name + ": " + rec.error;
      ok_ = false;
    }
    return rec.ok;
  };

  for (int guard = 0; guard < 8; guard++) {
    std::string launch_pkg;
    std::string launch_cls;
    ObjHeader* launch_intent = nullptr;
    bool launch_from_lifecycle = false;
    int launch_request_code = -1;
    if (!nestvm::runtime::TakePendingActivityLaunch(
            &launch_pkg, &launch_cls, &launch_intent, &launch_from_lifecycle,
            &launch_request_code)) {
      break;
    }
    VObject* next_activity = nullptr;
    const std::string tag = "activity.resume[" +
                            nestvm::classpath::DescriptorToDot(launch_cls) + "]";
    if (!run_phase(tag, [&](std::string* reason) {
          if (!LaunchActivity(launch_cls, launch_intent, &next_activity,
                              launch_from_lifecycle, launch_request_code)) {
            *reason = error_;
            return false;
          }
          return true;
        })) {
      return false;
    }
    activity_ = next_activity;
    launched = true;
    transitioned = true;
  }

  // AOSP Activity.finish：当前 Activity onPause -> onStop -> onDestroy，然后
  // 前一个 Activity onRestart -> onStart -> onResume -> onPostResume，把它重新
  // present 给宿主。
  while (nestvm::runtime::HasPendingActivityFinish()) {
    nestvm::runtime::VObject* finishing = nestvm::runtime::TakePendingActivityFinish();
    if (finishing == nullptr) break;
    if (finishing == activity_) {
      // 若该 Activity 还挂着延迟 onStop（刚启动不久就被 finish），这里同步
      // 结算后再走正常销毁，避免 onStop 丢失或重复。
      DeferredRetire pending_self = TakeDeferredRetire(finishing);
      int child_request_code = -1;
      int child_result_code = 0;
      ObjHeader* child_result_data = nullptr;
      if (VField* f = FindInstanceField(activity_->klass, "mLaunchedRequestCode")) {
        std::memcpy(&child_request_code, activity_->field_data() + f->offset, sizeof(int32_t));
      }
      if (VField* f = FindInstanceField(activity_->klass, "mResultCode")) {
        std::memcpy(&child_result_code, activity_->field_data() + f->offset, sizeof(int32_t));
      }
      if (VField* f = FindInstanceField(activity_->klass, "mResultData")) {
        child_result_data = GetRefField(activity_, f->offset);
      }
      if (child_result_data != nullptr && state_.heap != nullptr) {
        state_.heap->Pin(child_result_data);
      }
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmIntent",
                          "finish top cls=%s stack=%zu req=%d res=%d",
                          activity_->klass && activity_->klass->descriptor.c_str()
                              ? activity_->klass->descriptor.c_str() : "?",
                          activity_stack_.size(), child_request_code, child_result_code);
#endif
      CallVirtualOn(activity_, "performPause", {}, "V", nullptr, 0, nullptr);
      if (!pending_self.stopped) {
        CallVirtualOn(activity_, "performStop", {}, "V", nullptr, 0, nullptr);
      }
      nestvm::runtime::NoteActivityFinished(activity_);
      CallVirtualOn(activity_, "performDestroy", {}, "V", nullptr, 0, nullptr);
      if (pending_self.activity != nullptr && state_.heap != nullptr) {
        state_.heap->Unpin(pending_self.activity);
      }
      activity_ = nullptr;
      if (!activity_stack_.empty()) {
        activity_ = activity_stack_.back();
        activity_stack_.pop_back();
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_INFO, "NestVmIntent", "finish restore cls=%s remain=%zu",
                            activity_->klass && activity_->klass->descriptor.c_str()
                                ? activity_->klass->descriptor.c_str() : "?",
                            activity_stack_.size());
#endif
        // 恢复栈内前一页前，先把它的延迟 onStop 结算掉（否则从 paused
        // 未 stop 状态直接 onRestart/onStart 不符合 AOSP 生命周期顺序）。
        {
          DeferredRetire pending_restore = TakeDeferredRetire(activity_);
          if (pending_restore.activity != nullptr) {
            if (!pending_restore.stopped) {
              CallVirtualOn(activity_, "performStop", {}, "V", nullptr, 0, nullptr);
            }
            if (state_.heap != nullptr) state_.heap->Unpin(activity_);
          }
        }
        nestvm::runtime::SetForegroundActivity(activity_, false);
        SyncTopActivityForActivityManager(state_, base_context_, activity_);
        if (!CallVirtualOn(activity_, "performRestart", {}, "V", nullptr, 0, nullptr)) {
          CallVirtualOn(activity_, "onRestart", {}, "V", nullptr, 0, nullptr);
        }
        CallVirtualOn(activity_, "performStart", {}, "V", nullptr, 0, nullptr);
        if (child_request_code >= 0) {
          Value rargs[3] = {};
          rargs[0].i = child_request_code;
          rargs[1].i = child_result_code;
          rargs[2].ref = child_result_data;
          CallVirtualOn(activity_, "onActivityResult",
                        {"I", "I", "Landroid/content/Intent;"}, "V", rargs, 3, nullptr);
        }
        CallVirtualOn(activity_, "performResume", {}, "V", nullptr, 0, nullptr);
        CallVirtualOn(activity_, "onPostResume", {}, "V", nullptr, 0, nullptr);
      }
      transitioned = true;
    } else {
      // 非栈顶 finish：从栈里移除。若该页面的 onStop 还没派发（刚被新
      // Activity 压栈，处于延迟收尾表），则把 onStop/onDestroy 一并延后到
      // 新页面首帧入队后结算，不阻塞首帧出画；否则维持原来的立即销毁。
      for (auto it = activity_stack_.begin(); it != activity_stack_.end(); ++it) {
        if (*it == finishing) {
          DeferredRetire pending = TakeDeferredRetire(finishing);
          activity_stack_.erase(it);
          if (pending.activity != nullptr) {
            pending.destroy = true;
            if (state_.heap != nullptr) state_.heap->Pin(finishing);
            pending_retire_.push_back(pending);
          } else {
            nestvm::runtime::NoteActivityFinished(finishing);
            CallVirtualOn(finishing, "performDestroy", {}, "V", nullptr, 0, nullptr);
          }
          // New top activity may have been launched synchronously during the old
          // activity's lifecycle; even though the finished activity was not on
          // top, the foreground Activity binding changed and needs a fresh
          // first frame / content refresh.
          transitioned = true;
          break;
        }
      }
    }
  }

  if (transitioned && first_frame_presenter_ && activity_ != nullptr) {
    WaitForActivityContent(60000);
    std::string reason;
    if (!first_frame_presenter_(activity_, run_phase, &reason)) {
      if (error_.empty()) {
        error_ = reason.empty() ? "firstFrame: failed" : "firstFrame: " + reason;
      }
      ok_ = false;
      return false;
    }
  }
  return transitioned;
}

}  // namespace nestvm::framework
