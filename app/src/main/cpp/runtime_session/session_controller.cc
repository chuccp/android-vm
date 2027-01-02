#include "runtime_session/session_controller.h"
#include "runtime_lib/diag_log.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "apk_resources/session.h"
#include "bridge/bridge.h"
#include "bridge/ui_bridge_protocol.h"
#include "classpath/loader_registry.h"
#include "core/boot_network.h"
#include "core/builtins.h"
#include "core/builtins_api/common.h"
#include "core/class_linker.h"
#include "core/gc.h"
#include "core/interpreter.h"
#include "core/object_access.h"
#include "core/process_context.h"
#include "hostbridge/display_metrics.h"
#include "core/builtins_api/io.h"
#include "core/builtins_api/system.h"
#include "core/scope_state.h"
#include "dex/dex_file.h"
#include "core/session_hooks.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_dialog.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/lifecycle_driver.h"
#include "framework/render.h"
#include "framework/view_snapshot.h"
#include "hostbridge/host_vm.h"
#include "memory/heap.h"
#include "model/app_window.h"
#include "nativevm/a64_cpu.h"
#include "runtime_session/app_process_manager.h"
#include "runtime_session/runtime_context.h"
#include "runtime_session/session.h"
#include "runtime_session/session_state.h"
#include "runtime_session/window_runtime.h"
#include "vm_jni/jni_env.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace nestvm::session {
namespace {

std::mutex g_guest_package_mu;
std::string g_current_guest_package;

struct PendingLaunchIntent {
  std::string action;
  std::string data;
  std::string target_package;
  std::string target_class;
};
std::mutex g_pending_launch_mu;
std::map<std::string, PendingLaunchIntent> g_pending_launch;

bool TakePendingLaunchIntent(const std::string& apk_path, PendingLaunchIntent* out) {
  if (apk_path.empty() || out == nullptr) return false;
  std::lock_guard<std::mutex> lock(g_pending_launch_mu);
  auto it = g_pending_launch.find(apk_path);
  if (it == g_pending_launch.end()) return false;
  *out = it->second;
  g_pending_launch.erase(it);
  return true;
}

std::string DirName(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  if (slash == std::string::npos) return ".";
  if (slash == 0) return "/";
  return path.substr(0, slash);
}



void AttachSessionProgressObserver(nestvm::framework::LifecycleDriver& driver,
                            const nestvm::mem::Heap* heap = nullptr,
                            const nestvm::runtime::ClassLinker* linker = nullptr) {
  auto cumulative_us = std::make_shared<int64_t>(0);
  driver.set_observer([cumulative_us, heap, linker](
                          const std::string& phase, bool begin,
                          const nestvm::framework::PhaseRecord* rec) {
    if (begin || rec == nullptr) return;
    if (rec->ok) {
      nestvm::runtime::AppendSessionProgress("phase " + phase + " ok (" + std::to_string(rec->elapsed_ms) + " ms)");
    } else {
      nestvm::runtime::AppendSessionProgress("phase " + phase + " FAIL: " + rec->error);
    }
    *cumulative_us += rec->elapsed_us > 0 ? rec->elapsed_us : rec->elapsed_ms * 1000;
    auto escape = [](const std::string& text) {
      std::string out;
      out.reserve(text.size() + 8);
      for (char c : text) {
        if (c == '"' || c == '\\') out.push_back('\\');
        if (c == '\n') {
          out += "\\n";
        } else if (static_cast<unsigned char>(c) < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
          out += buf;
        } else {
          out.push_back(c);
        }
      }
      return out;
    };
    if (!nestvm::runtime::PerfDiagnosticsEnabled()) {
      return;
    }
    const int64_t delta_us = rec->elapsed_us > 0 ? rec->elapsed_us : rec->elapsed_ms * 1000;
    std::string json = "perf_snapshot {\"phase\":\"" + escape(phase) +
                       "\",\"ok\":" + (rec->ok ? "true" : "false") +
                       ",\"delta_us\":" + std::to_string(delta_us) +
                       ",\"delta_ms\":" + std::to_string(rec->elapsed_ms) +
                       ",\"total_us\":" + std::to_string(*cumulative_us) +
                       ",\"total_ms\":" + std::to_string(*cumulative_us / 1000);
    if (heap != nullptr) {
      json += ",\"heap_bytes\":" + std::to_string(heap->bytes_allocated()) +
              ",\"heap_live\":" + std::to_string(heap->live_count()) +
              ",\"gc_runs\":" + std::to_string(heap->gc_runs()) +
              ",\"gc_freed_bytes\":" + std::to_string(heap->gc_freed_bytes()) +
              ",\"gc_time_us\":" + std::to_string(heap->gc_time_us());
    }
    if (linker != nullptr) {
      json += ",\"clinit_wait_count\":" + std::to_string(linker->clinit_wait_count()) +
              ",\"clinit_wait_ns\":" + std::to_string(linker->clinit_wait_nanos());
    }
    json += ",\"jit_execs\":" + std::to_string(nestvm::nativevm::A64JitExecutionCount()) +
            ",\"jit_insns\":" + std::to_string(nestvm::nativevm::A64JitInstructionCount()) +
            ",\"jit_blocks\":" + std::to_string(nestvm::nativevm::A64JitCompiledBlockCount()) +
            ",\"jit_fallbacks\":" + std::to_string(nestvm::nativevm::A64JitFallbackCount()) +
            ",\"jit_boundaries\":" + std::to_string(nestvm::nativevm::A64JitBoundaryCount()) +
            ",\"jit_fb_top\":\"" + nestvm::nativevm::A64JitFallbackTopString() + "\",\"jit_b_top\":\"" + nestvm::nativevm::A64JitBoundaryTopString() + "\"}";
    nestvm::runtime::AppendSessionProgress(json);
    if (phase == "firstFrame.marked") {
    }
  });
}

void HandleGuestProcessExit(nestvm::runtime::VMState* state, bool pending_launch) {
  (void)state;
  __android_log_print(ANDROID_LOG_WARN, "NestVmGuestExitHook",
                      "guest process exit state=%p pending_launch=%d proc=%p", (void*)state,
                      pending_launch ? 1 : 0, (void*)CurrentAppProcess().get());
  if (auto process = CurrentAppProcess()) {
    std::lock_guard<std::mutex> lk(process->session.mu);
    process->session.self_exited = true;
    process->session.stop_requested = true;
    if (pending_launch) process->session.relaunch_requested = true;
  } else {
    SessionState& session = CurrentSessionState();
    std::lock_guard<std::mutex> lk(session.mu);
    session.self_exited = true;
    session.stop_requested = true;
    if (pending_launch) session.relaunch_requested = true;
  }
}

struct GuestProcessExitHookRegistrar {
  GuestProcessExitHookRegistrar() {
    nestvm::runtime::SetGuestProcessExitHook(&HandleGuestProcessExit);
  }
};
const GuestProcessExitHookRegistrar g_guest_process_exit_hook_registrar;

}  // namespace

std::shared_ptr<AppProcess> FindAppProcess(int32_t process_id) {
  return AppProcessManager::Instance().Find(process_id);
}

std::string CurrentGuestPackageName() {
  std::lock_guard<std::mutex> lock(g_guest_package_mu);
  return g_current_guest_package;
}

void SetCurrentGuestPackageName(const std::string& package_name) {
  std::lock_guard<std::mutex> lock(g_guest_package_mu);
  g_current_guest_package = package_name;
}

void SetPendingAppLaunchIntent(const std::string& apk_path,
                               const std::string& action,
                               const std::string& data,
                               const std::string& target_package,
                               const std::string& target_class) {
  if (apk_path.empty()) return;
  std::lock_guard<std::mutex> lock(g_pending_launch_mu);
  if (action.empty() && data.empty() && target_package.empty() && target_class.empty()) {
    g_pending_launch.erase(apk_path);
    return;
  }
  PendingLaunchIntent pending;
  pending.action = action;
  pending.data = data;
  pending.target_package = target_package;
  pending.target_class = target_class;
  g_pending_launch[apk_path] = std::move(pending);
}

std::string RunApkLifecycle(const char* boot_path, const char* app_path) {
  std::string result;

  do {
    if (boot_path == nullptr || app_path == nullptr) {
      result = "FAIL null path argument";
      break;
    }
    nestvm::runtime::ClearSessionProgress();
    nestvm::runtime::AppendSessionProgress("target: " + std::string(app_path));
    // 慢方法采样线程已移除：它未 attach 到 ART，却在 std::thread 里直接
    // __android_log_print，会进 ART 的 logger 适配器并崩在
    // __android_log_logd_logger（tombstone #00-#05 全在日志链）。
    // 需要采样时再以 attach 过的线程 + 显式开关重建，不再无条件启动。
    // 引导 VM（docs 03 章 §7；lifecycle_smoke 同款）
    nestvm::session::RuntimeContext runtime;
    nestvm::mem::Heap& heap = runtime.heap;
    nestvm::runtime::InternTable& intern = runtime.intern;
    nestvm::runtime::ClassLinker& linker = runtime.linker;
    std::vector<std::unique_ptr<nestvm::apk::Session>> sessions;
    // uses-library 共享库 jar 的字节所有权（DexFile 借用 Session dex blob 字节，
    // 需存活到 VM 销毁；独立容器避免改变 sessions.back() = 目标 App 的约定）。
    std::vector<std::unique_ptr<nestvm::apk::Session>> shared_lib_sessions;
    std::vector<std::unique_ptr<nestvm::dex::DexFile>> owned_dex;

    // 会话作用域必须在 RegisterFrameworkBuiltins 之前绑定：该函数会按
    // CurrentVMState() 清空本会话的 Resources/ApplicationInfo/PMS 缓存；
    // 若此时尚未绑定新 VMState，就会命中宿主线程残留/active 的旧会话，
    // 把后台驻留应用（例如知乎）的 Context 资源清空。绑定到新建 VMState
    // 后，初始化只作用于即将启动的会话，不影响其他 AppProcess。
    nestvm::runtime::VMState state;
    nestvm::runtime::scope::ScopedHostVMState host_session_scope(&state);

    // Compatibility JDK overlay. When the host installs a sibling
    // "legacy-jdk.dex" next to the base APK, its java/javax/sun/jdk classes
    // take precedence over the trimmed classes in the current base. Other
    // packages are ignored by the prefix filter.
    {
      std::string legacy_path;
      const std::string boot_path_string(boot_path);
      const size_t slash = boot_path_string.find_last_of('/');
      if (slash != std::string::npos) {
        legacy_path = boot_path_string.substr(0, slash + 1) + "legacy-jdk.dex";
      }
      if (!legacy_path.empty() && access(legacy_path.c_str(), R_OK) == 0) {
        std::string legacy_error;
        auto legacy_session =
            nestvm::apk::Session::Open(legacy_path, &legacy_error);
        if (legacy_session != nullptr) {
          int added = 0;
          for (const auto& blob : legacy_session->dex_blobs()) {
            auto dex = nestvm::dex::DexFile::Open(
                blob.data(), blob.size(), &legacy_error);
            if (dex == nullptr) continue;
            linker.AddClassOverlayDexFile(
                dex.get(), {"Ljava/", "Ljavax/", "Lsun/", "Ljdk/"});
            owned_dex.push_back(std::move(dex));
            added++;
          }
          sessions.push_back(std::move(legacy_session));
          nestvm::runtime::AppendSessionProgress("legacy jdk overlay dexes=" + std::to_string(added));
        } else {
          nestvm::runtime::AppendSessionProgress("legacy jdk overlay skipped: " + legacy_error);
        }
      }
    }


    nestvm::runtime::RegisterBuiltins(&linker);
    // 对齐 builtin_classes.def 与 RegisterFrameworkBuiltins 的注册面期间，暂时
    // 打开 framework 内建注册：让 AssertBuiltinRegistration 打印完整差异清单。
    // 清单对齐并复验通过后再定稿这条判据。
    const bool bridge_only =
        std::string(boot_path).find("bridge-boot.dex") != std::string::npos;
    if (bridge_only) {
      nestvm::runtime::RegisterBridgeOnlySeams(&linker);
      nestvm::framework::RegisterRenderCanvasBootstrap(&linker);
    } else {
      nestvm::runtime::RegisterFrameworkBuiltins(&linker);
    }
    // 反射借用已停用（用户要求）：不再为缺失类构造宿主反射壳，也不再给借用
    // 方法挂 HostBridgeMethodDefault。类供给只剩 lib（android-base.apk）→
    // app dex 这两级，缺失即 NoClassDefFoundError（Android 单一 ClassLoader
    // 链的语义）。需要恢复借用时把下面两行注册回来即可。
    // linker.SetBridgeClassResolver(&HostBridgeResolveClass);
    // linker.SetBridgeMethodRefresher(&HostEnsureBridgeMethod);
    // 启动线程作用域已在本函数入口绑定到本会话：内部所有 framework/GC/bridge
    // 调用按本 VMState 解析会话数据（不依赖全局 active，避免与后台会话串扰）。
    nestvm::runtime::VMState* previous_active_state = nullptr;
    bool swapped_legacy_active = false;
    auto app_process = nestvm::session::CurrentAppProcess();
    if (app_process != nullptr) {
      nestvm::session::AppProcessManager::Instance().SetVmState(app_process->id, &state);
      state.guest.services.vm_process_id = app_process->native_pid;
      state.guest.services.vm_parent_process_id = app_process->virtual_parent_pid;
      state.guest.services.vm_uid = app_process->native_uid;
      state.guest.services.vm_child_process_id = app_process->native_pid;
    } else {
      // 未绑定 AppProcess 的独立生命周期测试/诊断入口：临时回退到全局
      // active state，退出时恢复原值。
      previous_active_state = nestvm::runtime::scope::g_active_vm_state.exchange(&state);
      swapped_legacy_active = true;
    }
    state.guest.services.host_process_id = static_cast<int32_t>(::getpid());
    struct AppProcessStateBinding {
      std::shared_ptr<nestvm::session::AppProcess> process;
      ~AppProcessStateBinding() {
        if (process != nullptr) {
          nestvm::session::AppProcessManager::Instance().SetVmState(process->id, nullptr);
        }
      }
    } app_process_binding{app_process};
    struct LegacyActiveStateRestore {
      nestvm::runtime::VMState* previous = nullptr;
      bool active = false;
      ~LegacyActiveStateRestore() {
        if (active) nestvm::runtime::scope::g_active_vm_state.store(previous);
      }
    } legacy_active_restore{previous_active_state, swapped_legacy_active};
    struct VmSessionDataGuard {
      nestvm::runtime::VMState* state = nullptr;
      ~VmSessionDataGuard() {
        if (state != nullptr) {
          nestvm::jni::UnregisterEnvForState(state);
          nestvm::gc::GcDetach(*state);
          nestvm::runtime::CloseLocalSocketFdsForState(state);
          nestvm::runtime::EraseSessionDataFor(state);
        }
      }
    } session_data_guard{&state};
    // 本会话的桥轨 mirror/scene baseline 与 App-mode 身份缓存复位（按当前
    // 会话数据解析，不影响其他后台 AppProcess）。
    nestvm::runtime::ResetGuestExecutionCancel();
    nestvm::bridge::ResetUiBridgeProtocol();
    nestvm::runtime::ResetDeviceContextForSession();
    struct ShutdownHookScope {
      nestvm::runtime::VMState* state;
      ~ShutdownHookScope() {
        // 会话已请求停止或已进入收卷（quit/最近任务关闭等）时，guest 运行时与
        // native 线程环境已在会话主体内销毁；此时再回调 guest Java 代码会触发
        // 悬空 JNIEnv/NativeManager 崩溃（且收卷中调用也会立刻被取消拒绝）。
        if (state == nullptr) return;
        if (state->session_stop_requested.load(std::memory_order_acquire) ||
            state->execution_cancel_requested.load(std::memory_order_acquire)) {
          state->guest.services.shutdown_hooks.clear();
          return;
        }
        nestvm::runtime::RunRuntimeShutdownHooks(*state);
      }
    } shutdown_hooks{&state};
    state.heap = &heap;
    state.intern = &intern;
    state.linker = &linker;
    // 自动 GC 接线（docs 12 章 22.10）：分配失败→GC 重试链 + OOM 预留单例
    nestvm::gc::GcAttach(state);
    nestvm::runtime::EnsureOomReserve(state);

    // DEX 字节与 DexFile 生命周期随本调用（结果串已拷出，无需 static 保活）
    std::string error;

    // boot classpath：runtime.dex
    auto boot = nestvm::apk::Session::Open(boot_path, &error);
    if (boot == nullptr) {
      result = "FAIL open runtime dex: " + error;
      break;
    }
    sessions.push_back(std::move(boot));
    for (const auto& blob : sessions.back()->dex_blobs()) {
      auto dex = nestvm::dex::DexFile::Open(blob.data(), blob.size(), &error);
      if (dex == nullptr) {
        result = "FAIL boot dex " + blob.name + ": " + error;
        break;
      }
      linker.AddBootDexFile(dex.get());
      owned_dex.push_back(std::move(dex));
    }
    if (result.rfind("FAIL", 0) == 0) break;
#if defined(__ANDROID__)
    {
      dex::DexFile* tmp_dex = nullptr;
      int idx = linker.loaders().FindClassDef(linker.loaders().boot(),
                                              "Landroid/os/Process;", &tmp_dex);
      __android_log_print(ANDROID_LOG_INFO, "NestVmBootDiag",
                          "boot_dexes=%zu process_idx=%d", 
                          linker.loaders().boot()->dex_files.size(), idx);
    }
#endif

    // 反射借用已停用（见上方 SetBridgeClassResolver 注释），启动期宿主类
    // 元数据 dump 不再被任何链接路径消费；此前它会同步解压并扫描整个目标
    // APK 的全部 dex，占据启动关键路径。仅在恢复反射借用解析器时再启用。
    // if (DumpBridgeMetadata(app_path, boot_path, &dump_report, &dump_error)) ...

    // 渲染管线必须在 boot dex 装载后登记：lib 侧 widget（如 FrameLayout）此时
    // 才 Findable，onMeasure/onLayout 覆盖才能落到 lib 类上（早登记 = 覆盖缺失）。
    nestvm::framework::RegisterRenderPipeline(&linker);  // M4.2：measure/layout/draw 面
    // lib 类 API 补桩第二遍（首遍在 RegisterFrameworkBuiltins 时 lib 类不可见）。
    nestvm::runtime::ApplyFrameworkApiStubs(&linker);

    // app loader：目标 APK（Session 借字节；DexFile 随调用存活）
    auto app_session = nestvm::apk::Session::Open(app_path, &error);
    if (app_session == nullptr) {
      result = "FAIL open apk: " + error;
      break;
    }
    if (!app_session->has_manifest()) {
      result = "FAIL apk has no manifest";
      break;
    }
    // AOSP android:largeHeap：进程可用 Dalvik 堆上限从 heapgrowthlimit
    // (256MB) 提升到 heapmaxsize (512MB)。Guest 堆同时承载 Bitmap 像素等
    // 在 ART 里不计入 Java 堆的内存，按 manifest 声明应用同一预算语义。
    if (app_session->manifest().large_heap) {
      heap.SetCapacity(512ull * 1024 * 1024);
      nestvm::runtime::AppendSessionProgress("heap largeHeap=1 capacity=512MB");
    }
    sessions.push_back(std::move(app_session));
    for (const auto& blob : sessions.back()->dex_blobs()) {
      auto dex = nestvm::dex::DexFile::Open(blob.data(), blob.size(), &error);
      if (dex == nullptr) {
        result = "FAIL app dex " + blob.name + ": " + error;
        break;
      }
      linker.AddAppDexFile(dex.get());
      owned_dex.push_back(std::move(dex));
    }
    if (result.rfind("FAIL", 0) == 0) break;

    // AOSP <application><uses-library>：PackageManager 把系统共享库（如
    // org.apache.http.legacy）解析成 /<partition>/framework/<name>.jar，LoadedApk
    // 再把这些 jar 追加到应用 ClassLoader 的 dexPath（位于应用自身 dex 之后）。
    // 这里在应用 dex 装载之后附加，保持 DexPathList 的查找顺序与语义。
    {
      const auto uses_libraries = sessions.back()->manifest().uses_libraries;
      if (!uses_libraries.empty()) {
        static const char* kFrameworkDirs[] = {
            "/system/framework", "/system_ext/framework", "/product/framework",
            "/vendor/framework", "/odm/framework"};
        for (const auto& lib : uses_libraries) {
          std::string jar_path;
          struct stat st {};
          for (const char* dir : kFrameworkDirs) {
            for (const char* suffix : {".jar", ".boot.jar"}) {
              std::string candidate = std::string(dir) + "/" + lib.name + suffix;
              if (stat(candidate.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
                jar_path = candidate;
                break;
              }
            }
            if (!jar_path.empty()) break;
          }
          if (jar_path.empty()) {
            nestvm::runtime::AppendSessionProgress(std::string("shared library ") + lib.name +
                           (lib.required ? " missing (required)" : " missing (optional)"));
            continue;
          }
          std::string lib_error;
          auto lib_session = nestvm::apk::Session::Open(jar_path, &lib_error);
          if (lib_session == nullptr || lib_session->dex_blobs().empty()) {
            nestvm::runtime::AppendSessionProgress(std::string("shared library ") + lib.name + " open failed: " +
                           (lib_session == nullptr ? lib_error : "no dex"));
            continue;
          }
          int lib_dexes = 0;
          for (const auto& blob : lib_session->dex_blobs()) {
            auto dex = nestvm::dex::DexFile::Open(blob.data(), blob.size(),
                                                 &error);
            if (dex == nullptr) {
              nestvm::runtime::AppendSessionProgress(std::string("shared library ") + lib.name + " dex failed: " +
                             error);
              break;
            }
            linker.AddAppDexFile(dex.get());
            owned_dex.push_back(std::move(dex));
            lib_dexes++;
          }
          if (lib_dexes > 0) {
            linker.loaders().default_app()->resource_zips.push_back(jar_path);
            shared_lib_sessions.push_back(std::move(lib_session));
            nestvm::runtime::AppendSessionProgress(std::string("shared library ") + lib.name + " -> " + jar_path +
                           " dexes=" + std::to_string(lib_dexes));
          }
        }
      }
    }

    nestvm::runtime::VObject* app_loader = nullptr;
    {
      nestvm::runtime::VClass* cl = linker.FindClass("Ldalvik/system/PathClassLoader;");
      if (cl == nullptr) cl = linker.FindClass("Ljava/lang/ClassLoader;");
      app_loader = cl != nullptr ? linker.AllocObject(cl) : nullptr;
      if (app_loader == nullptr) {
        result = "FAIL alloc app ClassLoader: " + linker.last_error();
        break;
      }
      linker.loaders().BindObject(app_loader, linker.loaders().default_app());
      nestvm::runtime::InitializeGuestAppClassLoader(state, app_loader, app_path,
                                                    DirName(app_path) + "/nativeLibDir");
      // M5 资源面：APK zip 为 app loader 资源源（META-INF/services 等 entry）
      linker.loaders().default_app()->resource_zips.push_back(app_path);
    }

    // Manifest -> 生命周期配置 -> 驱动全链（S5 失败即停）
    nestvm::framework::LifecycleConfig cfg =
        nestvm::framework::ConfigFromManifest(sessions.back()->manifest());
    {
      PendingLaunchIntent pending;
      if (TakePendingLaunchIntent(app_path, &pending)) {
        cfg.launch_action = pending.action;
        cfg.launch_data = pending.data;
        cfg.launch_target_package = pending.target_package;
        cfg.launch_target_class = pending.target_class;
        if (!pending.target_class.empty()) cfg.activity_class = pending.target_class;
      }
    }
    SetCurrentGuestPackageName(cfg.package_name);
    // AOSP ContextImpl 装配：app ApplicationInfo（sourceDir/packageName）与 app
    // Resources 在生命周期之前就位。缺失时 Context.getResources() 直接抛
    // "no Resources installed"，guest 侧 getResources().getDisplayMetrics()
    // 就是 receiver == null 的 NPE。
    if (nestvm::runtime::VClass* ai_cls =
            linker.FindClass("Landroid/content/pm/ApplicationInfo;")) {
      if (nestvm::runtime::VObject* app_info = linker.AllocObject(ai_cls)) {
        auto set_str = [&](const char* name, const std::string& value) {
          if (value.empty()) return;
          nestvm::runtime::VField* field =
              nestvm::runtime::object_access::FindInstanceField(ai_cls, name);
          if (field == nullptr) return;
          nestvm::runtime::VString* text = linker.AllocString(
              std::u16string(value.begin(), value.end()));
          if (text != nullptr) {
            nestvm::runtime::object_access::SetRefField(
                app_info, field->offset,
                reinterpret_cast<nestvm::runtime::ObjHeader*>(text));
          }
        };
        // AOSP：ApplicationInfo.sourceDir 是 guest 可见的安装包虚拟路径；
        // 资源加载由 AllocResources 持有宿主真实 APK 路径，二者不可混用。
        const std::string guest_code_path =
            "/data/app/" + cfg.package_name + "/base.apk";
        set_str("sourceDir", guest_code_path);
        set_str("publicSourceDir", guest_code_path);
        set_str("packageName", cfg.package_name);
        set_str("dataDir", "/data/user/0/" + cfg.package_name);
        set_str("primaryCpuAbi", "arm64-v8a");
        set_str("nativeLibraryRootDir", "/data/user/0/" + cfg.package_name + "/lib");
        set_str("nativeLibraryDir", "/data/user/0/" + cfg.package_name + "/lib");
        const nestvm::apk::ManifestInfo& mi = sessions.back()->manifest();
        auto expand_component_name = [&](const std::string& name) {
          if (name.empty()) return name;
          if (name[0] == '.') return cfg.package_name + name;
          if (name.find('.') != std::string::npos) return name;
          return cfg.package_name + "." + name;
        };
        if (!mi.application_class.empty()) {
          set_str("className", expand_component_name(mi.application_class));
        }
        if (!mi.application_app_component_factory.empty()) {
          set_str("appComponentFactory",
                  expand_component_name(mi.application_app_component_factory));
        }
        auto set_int = [&](const char* name, int32_t value) {
          nestvm::runtime::VField* field =
              nestvm::runtime::object_access::FindInstanceField(ai_cls, name);
          if (field == nullptr) return;
          if (field->type_descriptor == "I") {
            std::memcpy(app_info->field_data() + field->offset, &value, sizeof(value));
          } else if (field->type_descriptor == "Z") {
            uint8_t b = value ? 1 : 0;
            std::memcpy(app_info->field_data() + field->offset, &b, sizeof(b));
          }
        };
        // 与 PackageManager/parseBaseApplication 同口径：<uses-sdk> 与
        // <application> 标志必须真实投影；缺失会让三方 SDK 依据
        // targetSdkVersion=0 走 legacy 路径（如 ACCS 选择 bind-only 而不
        // startService，随后 onServiceConnected 内 unbind 触发 onDestroy
        // 自杀）。manifest 未声明时按平台默认值补齐。
        set_int("targetSdkVersion", mi.target_sdk > 0 ? mi.target_sdk : 35);
        set_int("minSdkVersion", mi.min_sdk > 0 ? mi.min_sdk : 23);
        uint32_t app_flags = 0;
        if (mi.has_code) app_flags |= 0x4;
        if (mi.debuggable) app_flags |= 0x2;
        if (mi.large_heap) app_flags |= 0x1000000;
        set_int("flags", static_cast<int32_t>(app_flags));
        set_int("theme", mi.application_theme);
        if (mi.application_label_res != 0) set_int("labelRes", mi.application_label_res);
        if (!mi.application_label.empty()) {
          set_str("nonLocalizedLabel", mi.application_label);
        }
        if (mi.application_icon != 0) set_int("icon", mi.application_icon);
        int32_t vm_pid = state.guest.services.vm_process_id != 0
                             ? state.guest.services.vm_process_id
                             : 10001;
        set_int("uid", vm_pid);
        nestvm::runtime::SetContextApplicationInfo(app_info);
        nestvm::runtime::VObject* installed_resources =
            nestvm::runtime::AllocResources(state, app_path, cfg.package_name);
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_INFO, "NestVmContextInstall",
                            "appInfo=%p resources=%p apk=%s pkg=%s",
                            static_cast<void*>(app_info),
                            static_cast<void*>(installed_resources), app_path,
                            cfg.package_name.c_str());
#endif
        if (nestvm::runtime::VObject* app_resources = installed_resources) {
          nestvm::runtime::SetContextResources(app_resources);
          if (state.heap != nullptr) state.heap->Pin(app_resources);
        }
      }
    }
    state.manifest = &sessions.back()->manifest();
    nestvm::framework::LifecycleDriver driver(state, app_loader);
    AttachSessionProgressObserver(driver, &heap, &linker);
    // M4.2：首帧管线钩子（onPostResume 后 addView→traversal→submit→present→mark）
    nestvm::bridge::UIBridge ui;
    nestvm::runtime::VObject* guest_activity = nullptr;  // 会话 loop 的内容根来源
    const nestvm::session::AppWindowSize guest_window =
        nestvm::session::CurrentAppWindowSize();
    const int32_t guest_w = guest_window.width;
    const int32_t guest_h = guest_window.height;
    // Activity/Application 初始化前就让 DisplayMetrics 看到最终 guest 画布。
    // 若等到首帧后才设置，按物理宽自算设计比例的 guest 应用会先读到
    // framework_dialog 的默认窗口值并缓存 0.667 缩放，之后即使旋转
    // 重排也不会重新计算，整页始终比正式版小 1/3。
    nestvm::runtime::SetDialogHostView(nullptr, guest_w, guest_h);
    // AOSP 首帧前 Resources.getConfiguration() 就必须反映真实窗口朝向/尺寸：
    // 之前只在运行期 resize 时更新，启动阶段 orientation 恒为 UNDEFINED，
    // 按方向二选一 Activity（横/竖屏两套页面）的应用会选错布局变体。
    nestvm::runtime::UpdateGuestWindowConfiguration(state, guest_w, guest_h);
    // 常驻会话使用真实宿主网络状态。Android 应用在首帧前同样可以访问网络；
    // 不能为了缩短首帧把在线宿主投影成断网。
    nestvm::session::SessionRun run;
    run.state = &state;
    run.linker = &linker;
    run.manifest = &sessions.back()->manifest();
    run.cfg = &cfg;
    run.driver = &driver;
    run.target_apk = app_path;
    run.files_dir = DirName(app_path);
    run.app_dex_blobs = &sessions.back()->dex_blobs();
    run.app_loader = app_loader;
    run.keep_alive = true;
    run.ui = &ui;
    run.activity_slot = &guest_activity;
    run.width = guest_w;
    run.height = guest_h;
    driver.set_first_frame_presenter([&](nestvm::runtime::VObject* activity,
                                    const nestvm::framework::PhaseRunner& run_phase,
                                    std::string* error) {
      guest_activity = activity;
      // 全屏/旋转造成的宿主视口 resize 会更新 run.width/height；后续 Activity
      // 的首帧必须按当前会话窗口导出，不能沿用会话创建时捕获的旧宽高，
      // 否则新页面会按旧视口排版并被宿主裁切。
      bool ok = nestvm::framework::RunFirstFramePipeline(state, activity, &ui, run.width,
                                                        run.height, run_phase, error);
      // 首帧已出现：恢复网络。启动期的离线快失败只服务于“先出基础界面”；
      // 会话 tick 里 app 的重试/配置请求正常走宿主网络。
      nestvm::runtime::SetBootNetworkOffline(false);
      return ok;
    });
    // 生命周期全链 + 首帧：main GuestTask 上跑（semface Context 单例装配 +
    // 协程调度器；Thread/Handler/Looper 语义前提）
    {
      nestvm::runtime::SetBootNetworkOffline(false);
      std::string guest_err;
      if (!nestvm::session::RunSession(&run, &guest_err)) {
        if (nestvm::runtime::GuestExecutionCancelled()) {
          result = "OK stopped";
          break;
        }
        result = "FAIL guest runtime: " + guest_err;
        break;
      }
      if (!run.driver_ok) {
        if (nestvm::runtime::GuestExecutionCancelled()) {
          result = "OK stopped";
          break;
        }
        result = "FAIL " + driver.error();
        break;
      }
    }

    // 成功：OK + 空格分隔 phase 名 + |log=<application.lifecycleLog>
    std::string out = "OK";
    for (const auto& p : driver.phases()) {
      out += " " + p.name;
    }
    out += " |log=";

    std::string log;
    nestvm::runtime::VClass* app_cls =
        linker.FindClass(nestvm::classpath::DotToDescriptor(cfg.application_class));
    if (app_cls != nullptr) {
      for (nestvm::runtime::VClass* k = app_cls; k != nullptr && log.empty(); k = k->super_class) {
        for (const auto& f : k->static_fields) {
          if (f.name != "lifecycleLog" || !f.is_static) continue;
          if (f.offset < app_cls->static_storage.size()) {
            const nestvm::runtime::Value& slot = app_cls->static_storage[f.offset];
            if (slot.ref != nullptr) {
              log = static_cast<nestvm::runtime::VString*>(slot.ref)->ToModifiedUtf8();
            }
          }
          break;
        }
      }
    }
    out += log;
    // 桥轨首帧标注（缝B PresentViewTree 产物；自绘位图链已退役，位图经
    // nativeGetViewSnapshot envelope 宿主物化出画）
    {
      char frame_buf[64];
      std::snprintf(frame_buf, sizeof(frame_buf), " |viewtree=%d", ui.view_tree_present_count());
      out += frame_buf;
    }
    result = out;
  } while (false);

  // 异常/提前退出兜底：不让离线/采样开关泄漏到后续会话或宿主线程。
  nestvm::runtime::SetBootNetworkOffline(false);
  return result;
}



std::string RunAppProcess(const std::shared_ptr<AppProcess>& process,
                          const char* runtime_dex_path, const char* apk_path) {
  if (process == nullptr) return "FAIL unknown app process";
  {
    std::lock_guard<std::mutex> lk(process->session.mu);
    if (process->session.running) return "FAIL app process already running";
    process->session.running = true;
    process->session.active = false;
    process->session.self_exited = false;
    process->session.relaunch_requested = false;
  }
  BindCurrentAppProcess(process);
  std::string result = RunApkLifecycle(runtime_dex_path, apk_path);
  BindCurrentAppProcess(nullptr);
  {
    std::lock_guard<std::mutex> lk(process->session.mu);
    process->session.active = false;
    process->session.running = false;
    process->session.frames.clear();
  }
  return result;
}

}  // namespace nestvm::session
