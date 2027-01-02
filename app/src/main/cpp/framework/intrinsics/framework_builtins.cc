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

// 本文件在拆分后只保留：应用/类加载器 seam 聚合注册（RegisterFrameworkBuiltins /
// RegisterBridgeOnlySeams）、API 补桩、消息泵/帧派发与 ClassLoader 装配。各语义面
// 注册实现见 framework_builtins_os/view/content/app.cc；共享 intrinsic 实现见
// framework_builtins_intrinsics.cc；共享声明见 framework_builtins_shared.h。

#include "framework/intrinsics/framework_builtins_shared.h"
#include "core/builtins_api/classloader.h"

namespace nestvm::runtime {
using namespace object_access;
void BindFrameworkNativeIntrinsics(VClass* klass);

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
  // VmGL10 内建类在 boot dex 之前登记；GL10 接口来自 runtime.dex，装载后补接口
  // 关系，保证应用把 EGLContext.getGL() 强转为 GL10/做 instanceof 时类型成立。
  if (VClass* vmgl10 = linker->FindClass("Ljavax/microedition/khronos/opengles/VmGL10;")) {
    for (const char* iface_desc : {"Ljavax/microedition/khronos/opengles/GL11Ext;",
                                   "Ljavax/microedition/khronos/opengles/GL10Ext;",
                                   "Ljavax/microedition/khronos/opengles/GL11;",
                                   "Ljavax/microedition/khronos/opengles/GL10;"}) {
      VClass* iface = linker->FindClass(iface_desc);
      if (iface == nullptr) continue;
      if (std::find(vmgl10->interfaces.begin(), vmgl10->interfaces.end(), iface) ==
          vmgl10->interfaces.end()) {
        vmgl10->interfaces.push_back(iface);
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

}  // namespace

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
      AddIntrinsicMethod(vm_identity, "getActivityInfo",
                         {"Landroid/content/ComponentName;", "I"},
                         "Landroid/content/pm/ActivityInfo;", stat,
                         PMGetActivityInfo);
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
    AddIntrinsicMethod(vm_identity, "getActivityInfo",
                       {"Landroid/content/ComponentName;", "I"},
                       "Landroid/content/pm/ActivityInfo;", stat,
                       PMGetActivityInfo);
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
    AddIntrinsicMethod(vm_fonts, "systemFontTable", {}, "Ljava/lang/String;", stat,
                       VmHostFontsSystemFontTable);
    AddIntrinsicMethod(vm_fonts, "shapeTextRun",
                       {"J", "F", "Ljava/lang/String;", "[I"},
                       "Ljava/lang/String;", stat, VmHostFontsShapeTextRun);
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
  // DexPathList 的 nativeLibraryDirectories / nativeLibraryPathElements 按
  // AOSP API 26+ 形态同步（反射注入原生库搜索目录后 System.loadLibrary 可见）。
  SetDexPathListNativeLibraryPaths(state, dpl, native_lib_dir);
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
