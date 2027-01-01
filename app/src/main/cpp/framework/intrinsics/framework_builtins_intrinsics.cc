// framework_builtins_intrinsics.cc —— framework 内建 intrinsic 实现族：
// 默认返回/上下文/系统属性/JIT 诊断统计/Service 生命周期调度等。
// （从 framework_builtins.cc 拆出；类注册分片与主聚合 TU 共享本文件导出符号。）

#include "framework/intrinsics/framework_builtins_shared.h"

namespace nestvm::runtime {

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
  std::memset(obj->field_data(), 0, 48);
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
    // 沿 mBase 链解析源 Context 的 mPackageInfo / mLoadedApk / mOuterContext，
    // 复制引用到配置上下文（AOSP 各 ContextImpl 共享同一 LoadedApk）。
    ObjHeader* pkg_info = nullptr;
    ObjHeader* loaded_apk = nullptr;
    ObjHeader* outer_ctx = nullptr;
    VObject* cur = self;
    int guard = 0;
    while (cur != nullptr && cur->klass != nullptr && guard++ < 32) {
      if (pkg_info == nullptr) {
        if (VField* f = FindInstanceField(cur->klass, "mPackageInfo")) {
          pkg_info = GetRefField(cur, f->offset);
        }
      }
      if (loaded_apk == nullptr) {
        if (VField* f = FindInstanceField(cur->klass, "mLoadedApk")) {
          loaded_apk = GetRefField(cur, f->offset);
        }
      }
      if (outer_ctx == nullptr) {
        if (VField* f = FindInstanceField(cur->klass, "mOuterContext")) {
          outer_ctx = GetRefField(cur, f->offset);
        }
      }
      if (outer_ctx == nullptr && pkg_info == nullptr && loaded_apk == nullptr) {
        // continue walking
      }
      VField* bf = FindInstanceField(cur->klass, "mBase");
      cur = bf != nullptr ? reinterpret_cast<VObject*>(GetRefField(cur, bf->offset)) : nullptr;
    }
    if (pkg_info != nullptr) std::memcpy(obj->field_data() + 24, &pkg_info, sizeof(pkg_info));
    if (loaded_apk != nullptr) {
      std::memcpy(obj->field_data() + 32, &loaded_apk, sizeof(loaded_apk));
    } else if (pkg_info != nullptr) {
      std::memcpy(obj->field_data() + 32, &pkg_info, sizeof(pkg_info));
    }
    if (outer_ctx != nullptr) std::memcpy(obj->field_data() + 40, &outer_ctx, sizeof(outer_ctx));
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


namespace {

struct ServiceComponent {
  VObject* intent = nullptr;
  VObject* name = nullptr;
  std::string class_name;
  std::string descriptor;
  std::string process_name;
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

// AOSP ActivityManagerService.getServiceInfo 的进程归属语义：经 PackageManager
// 取 ServiceInfo.processName；空 = 应用主进程，':' 相对进程补包名前缀，普通名原样。
std::string QueryServiceProcessName(VMState& state, VObject* context,
                                    VObject* component_name) {
  if (context == nullptr || component_name == nullptr) return {};
  bool pm_ok = true;
  Value pm = CtxGetPackageManager(state, context, nullptr, 0, &pm_ok);
  if (!pm_ok || pm.ref == nullptr) {
    if (state.HasPendingException()) state.ClearException();
    return {};
  }
  Value args[2];
  args[0].ref = reinterpret_cast<ObjHeader*>(component_name);
  args[1].i = 0;
  Value info{};
  if (!CallVirtual(state, static_cast<VObject*>(pm.ref), "getServiceInfo",
                   {"Landroid/content/ComponentName;", "I"},
                   "Landroid/content/pm/ServiceInfo;", args, 2, &info) ||
      info.ref == nullptr) {
    if (state.HasPendingException()) state.ClearException();
    return {};
  }
  auto read_str = [&](const char* field_name) -> std::string {
    VObject* obj = reinterpret_cast<VObject*>(info.ref);
    VField* f = FindInstanceField(obj->klass, field_name);
    if (f == nullptr) return {};
    ObjHeader* ref = GetRefField(obj, f->offset);
    return ref != nullptr ? static_cast<VString*>(ref)->ToModifiedUtf8() : std::string();
  };
  std::string pkg = read_str("packageName");
  std::string proc = read_str("processName");
  if (proc.empty()) proc = pkg;
  if (!proc.empty() && proc.front() == ':' && !pkg.empty()) proc = pkg + proc;
  return proc;
}

// Service 进程作用域：AOSP 中 service 运行在其 manifest android:process
// 声明的进程里；单进程 VM 通过 process_name/override 在生命周期派发期间
// 投影该进程名（AOSP currentProcessName 同口径）。
class ServiceProcessScope {
 public:
  ServiceProcessScope(VMState& s, const std::string& process_name)
      : state(s), active(!process_name.empty()) {
    if (!active) return;
    saved_name = state.guest.services.current_process_name;
    saved_override = GetContextProcessNameOverride();
    state.guest.services.current_process_name = process_name;
    SetContextProcessNameOverride(process_name);
  }
  ~ServiceProcessScope() {
    if (!active) return;
    state.guest.services.current_process_name = saved_name;
    SetContextProcessNameOverride(saved_override);
  }

 private:
  VMState& state;
  bool active = false;
  std::string saved_name;
  std::string saved_override;
};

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
  bool invoked = CallVirtual(state, record.instance, name, std::move(params), ret, args,
                             arg_count, result);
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
  if (!InvokeMethod(state, constructor, constructor_args, 1, &ignored)) return false;
  AttachServiceContext(service, klass, context);
  record.instance = service;
  Value lifecycle_result{};
  bool oc = InvokeServiceLifecycle(state, record, "onCreate", {}, "V", nullptr, 0,
                                &lifecycle_result);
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
  for (const auto& [pending_id, pending] : state.guest.services.deferred_service_ops) {
    (void)pending_id;
    if (pending.bind && pending.descriptor == descriptor) return;
  }
  if (state.pending_exception != nullptr) {
    DropServiceRecord(state, descriptor);
    return;
  }
  record.dispatch_depth = true;
  {
    ServiceProcessScope process_scope(state, record.process_name);
    Value ignored{};
    CallVirtual(state, record.instance, "onDestroy", {}, "V", nullptr, 0, &ignored);
  }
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
  auto it = state.guest.services.service_records.find(op.descriptor);
  if (it == state.guest.services.service_records.end()) return;
  runtime::GuestServiceRecord& record = it->second;
  if (!record.started) return;
  if (!op.process_name.empty()) record.process_name = op.process_name;
  ServiceProcessScope process_scope(state, record.process_name);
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
  auto it = state.guest.services.service_records.find(op.descriptor);
  if (it == state.guest.services.service_records.end()) return;
  runtime::GuestServiceRecord& record = it->second;
  if (!op.process_name.empty()) record.process_name = op.process_name;
  ServiceProcessScope process_scope(state, record.process_name);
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
  bool connected = CallVirtual(state, connection, "onServiceConnected",
                   {"Landroid/content/ComponentName;", "Landroid/os/IBinder;"}, "V",
                   connected_args, 2, &connected_result);
  if (!connected) {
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
  component.process_name = QueryServiceProcessName(state, self, component.name);
  runtime::GuestServiceRecord& record =
      state.guest.services.service_records[component.descriptor];
  if (!component.process_name.empty()) record.process_name = component.process_name;
  record.started = true;
  record.start_count++;
  runtime::DeferredServiceOp op;
  op.bind = false;
  op.descriptor = component.descriptor;
  op.process_name = component.process_name;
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
  component.process_name = QueryServiceProcessName(state, self, component.name);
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
  op.process_name = component.process_name;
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
    // AOSP bindService 调用同步进入 system_server 维护绑定计数：在 onBind
    // 内发起的新 bindService（如 ACCS BaseService.onBind 的自绑定保活）即使
    // 其 onServiceConnected 回调还没派发，也必须已计入 binding，否则这里
    // 会误判「最后一个客户端已解绑」而调用 onUnbind/onDestroy。
    bool has_pending_bind = false;
    for (const auto& [pending_id, pending] : state.guest.services.deferred_service_ops) {
      (void)pending_id;
      if (pending.bind && pending.descriptor == descriptor) {
        has_pending_bind = true;
        break;
      }
    }
    if (has_pending_bind) break;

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

}  // namespace nestvm::runtime
