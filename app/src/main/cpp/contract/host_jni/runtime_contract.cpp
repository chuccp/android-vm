// JNI contract：libdexvm.so 对 App 唯一导出面（docs 01 章 §3）
//
// 注意：本 TU 用 "guest_jni/jni_env.h"（guest JNI 全面）替代系统 <jni.h>
// （jni_env.h 与 <jni.h> 同 TU 互斥）。ABI 面与真实 jni.h 完整布局兼容：
// 宿主 ART 传入的真实 JNIEnv*/JavaVM* 按 _JNIEnv/_JavaVM 首成员 functions
// 指针位型对接（tools/jni_full_tests.sh 槽位校验），故宿主 contract 面与
// guest JNI 面可在同一 TU 共存；C 调用风格 env->functions->X(env, ...)。
#include <dlfcn.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/ucontext.h>  // ucontext_t/寄存器位型（<ucontext.h> 在 macOS 需 _XOPEN_SOURCE）
#include <unistd.h>        // access/unlink（设备验证探针 marker）

#include <cstdarg>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <zlib.h>
#if defined(__ANDROID__)
#include <android/log.h>

#include <atomic>
#include <chrono>
#include <thread>
#endif

#include "bridge/bridge.h"
#include "bridge/ui_bridge_input.h"
#include "bridge/ui_bridge_protocol.h"
#include "core/boot_network.h"
#include "core/builtins.h"
#include "core/builtins_api/activity_window.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/classloader.h"
#include "core/builtins_api/exceptions.h"
#include "core/builtins_api/io.h"
#include "core/builtins_api/ref.h"
#include "core/builtins_api/reflect.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/thread.h"
#include "core/builtins_api/tls_bridge.h"
#include "core/builtins_api/unsafe.h"
#include "core/font_worker.h"
#include "core/host_java.h"
#include "core/class_linker.h"
#include "core/framework_builtins.h"
#include "core/framework_dialog.h"
#include "core/gc.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/notification_bridge.h"
#include "core/toast_bridge.h"
#include "core/ui_host_bridge.h"
#include "core/popup_bridge.h"
#include "core/sensor_bridge.h"
#include "core/skia_path_worker.h"
#include "core/tls_bridge.h"
#include "dex/dex_file.h"
#include "diagnostics/device_exam/device_exam_api.h"
#include "diagnostics/progress_log.h"
#include "framework/lifecycle_driver.h"
#include "framework/render.h"
#include "guest_jni/jni_env.h"
#include "hostbridge/host_values.h"
#include "native_binding/native_manager.h"
#include "memory/heap.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"
#include "runtime_session/guest_window.h"
#include "runtime_session/guest_session.h"
#include "runtime_session/app_process_manager.h"
#include "runtime_session/presentation_state.h"
#include "runtime_session/runtime_context.h"
#include "runtime_session/session_state.h"

#ifndef JNIEXPORT
#define JNIEXPORT __attribute__((visibility("default")))
#endif

// core/framework_view.cc 实现体（会话帧每轮异步布局后派发 observer 面；
// requestLayout/invalidate 脏位驱动下一帧 traversal）。
namespace dexvm::runtime {
void DispatchViewTreeGlobalLayout(VMState& state, VObject* root);
bool DispatchViewTreePreDraw(VMState& state, VObject* root);
bool TakeGuestLayoutRequest(VMState& state);
}

namespace {

constexpr const char* kClassName = "com/dexvm/host/NativeBridge";
std::mutex g_host_class_mu;
std::string g_host_class_source;
std::string g_host_class_prefix;

std::string HostClassSourceSnapshot() {
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  return g_host_class_source;
}

std::string HostClassPrefixSnapshot() {
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  return g_host_class_prefix;
}

void ProgressAppend(const std::string& line) {
  dexvm::diagnostics::AppendProgress(line);
}

void ProgressClear() {
  dexvm::diagnostics::ClearProgress();
}

std::string ProgressSnapshot() {
  return dexvm::diagnostics::SnapshotProgress();
}

// 生命周期阶段 -> 进度行（NativeRunApkLifecycle / NativeRunExam 共用观测器）
void AttachProgressObserver(dexvm::framework::LifecycleDriver& driver) {
  driver.set_observer([](const std::string& phase, bool begin,
                         const dexvm::framework::PhaseRecord* rec) {
    if (begin || rec == nullptr) return;
    if (rec->ok) {
      ProgressAppend("phase " + phase + " ok (" + std::to_string(rec->elapsed_ms) + " ms)");
    } else {
      ProgressAppend("phase " + phase + " FAIL: " + rec->error);
    }
  });
}

jstring NativeVmVersion(JNIEnv* env, jclass) {
  return env->functions->NewStringUTF(env, "dexvm-m1");
}

jlong NativeSkiaPathNextRequest(JNIEnv*, jclass) {
  return static_cast<jlong>(dexvm::runtime::HostSkiaPathNextRequest());
}

jbyteArray NativeSkiaPathRequest(JNIEnv* env, jclass, jlong id) {
  std::vector<uint8_t> request =
      dexvm::runtime::HostSkiaPathRequestBytes(static_cast<uint64_t>(id));
  if (request.empty()) return nullptr;
  jbyteArray array = env->functions->NewByteArray(env, static_cast<jsize>(request.size()));
  if (array == nullptr) return nullptr;
  env->functions->SetByteArrayRegion(
      env, array, 0, static_cast<jsize>(request.size()),
      reinterpret_cast<const jbyte*>(request.data()));
  return array;
}

void NativeSkiaPathComplete(JNIEnv* env, jclass, jlong id, jbyteArray response) {
  std::vector<uint8_t> bytes;
  if (response != nullptr) {
    const jsize length = env->functions->GetArrayLength(env, response);
    if (length > 0) {
      bytes.resize(static_cast<size_t>(length));
      env->functions->GetByteArrayRegion(env, response, 0, length,
                                         reinterpret_cast<jbyte*>(bytes.data()));
    }
  }
  dexvm::runtime::HostSkiaPathComplete(static_cast<uint64_t>(id), bytes);
}

// 运行中进度日志快照（UI 轮询；guest/考卷线程写入，互斥保护）
// 宿主桥接值面：宿主 Java 推入系统服务真值（k=v 行编码）-> Host.get 读取
void NativeSetHostValues(JNIEnv* env, jclass, jstring encoded) {
  if (encoded == nullptr) return;
  const char* text = env->functions->GetStringUTFChars(env, encoded, nullptr);
  if (text == nullptr) return;
  dexvm::hostbridge::ClearHostValues();
  std::string all(text);
  size_t start = 0;
  while (start <= all.size()) {
    size_t nl = all.find('\n', start);
    std::string line = all.substr(start, nl == std::string::npos ? std::string::npos
                                                                 : nl - start);
    size_t eq = line.find('=');
    if (eq != std::string::npos) {
      dexvm::hostbridge::SetHostValue(line.substr(0, eq), line.substr(eq + 1));
    }
    if (nl == std::string::npos) break;
    start = nl + 1;
  }
  env->functions->ReleaseStringUTFChars(env, encoded, text);
}

// 宿主传感器桥：SensorBridge.java 推入传感器描述表与实时事件。
// 仅入 VM 侧互斥队列（不触 guest 堆——宿主回调线程安全）。
void NativeSensorSetList(JNIEnv* env, jclass, jstring encoded) {
  if (encoded == nullptr) return;
  const char* text = env->functions->GetStringUTFChars(env, encoded, nullptr);
  if (text == nullptr) return;
  dexvm::runtime::SetHostSensorList(std::string(text));
  env->functions->ReleaseStringUTFChars(env, encoded, text);
}

void NativeSensorPush(JNIEnv* env, jclass, jint type, jfloatArray values, jlong timestamp) {
  float buf[16] = {};
  jsize len = 0;
  if (values != nullptr) {
    len = env->functions->GetArrayLength(env, values);
    if (len > static_cast<jsize>(sizeof(buf) / sizeof(buf[0]))) {
      len = static_cast<jsize>(sizeof(buf) / sizeof(buf[0]));
    }
    if (len > 0) {
      env->functions->GetFloatArrayRegion(env, values, 0, len, buf);
    }
  }
  dexvm::runtime::PushHostSensorEvent(static_cast<int32_t>(type), buf,
                                      static_cast<int32_t>(len),
                                      static_cast<int64_t>(timestamp));
}

// 宿主通知桥：NotificationBridge.java 分发线程阻塞取一条请求（200ms 超时返 null）。
jbyteArray NativeNotificationTake(JNIEnv* env, jclass) {
  dexvm::runtime::HostNotificationRequest req;
  if (!dexvm::runtime::TakeHostNotificationRequest(&req, 200)) return nullptr;
  std::string bytes = dexvm::runtime::EncodeHostNotificationRequest(req);
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(bytes.size()));
  if (arr != nullptr) {
    env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(bytes.size()),
                                       reinterpret_cast<const jbyte*>(bytes.data()));
  }
  return arr;
}

// 宿主 Toast 桥：ToastBridge.java 分发线程阻塞取一条请求（200ms 超时返 null）。
jbyteArray NativeToastTake(JNIEnv* env, jclass) {
  dexvm::runtime::HostToastRequest req;
  if (!dexvm::runtime::TakeHostToastRequest(&req, 200)) return nullptr;
  std::string bytes = dexvm::runtime::EncodeHostToastRequest(req);
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(bytes.size()));
  if (arr != nullptr) {
    env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(bytes.size()),
                                       reinterpret_cast<const jbyte*>(bytes.data()));
  }
  return arr;
}

jbyteArray NativeUiTake(JNIEnv* env, jclass) {
  dexvm::runtime::HostUiRequest req;
  if (!dexvm::runtime::TakeHostUiRequest(&req, 200)) return nullptr;
  std::string bytes = dexvm::runtime::EncodeHostUiRequest(req);
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(bytes.size()));
  if (arr != nullptr) {
    env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(bytes.size()),
                                       reinterpret_cast<const jbyte*>(bytes.data()));
  }
  return arr;
}

void NativeUiApplied(JNIEnv*, jclass, jint kind, jboolean) {
  dexvm::runtime::NoteHostUiApplied(
      static_cast<dexvm::runtime::HostUiRequestKind>(kind), true);
}

dexvm::session::SessionState& ActiveAppSessionState();

void NativeDispatchTouch(JNIEnv* env, jclass, jint action, jint pointer_count,
                         jlong down_time, jlong event_time, jfloatArray xs,
                         jfloatArray ys, jintArray pointer_ids, jint meta_state,
                         jint source, jint flags) {
  if (pointer_count <= 0 || pointer_count > 16 || xs == nullptr || ys == nullptr ||
      pointer_ids == nullptr) {
    return;
  }
  int32_t count = pointer_count;
  if (env->functions->GetArrayLength(env, xs) < count ||
      env->functions->GetArrayLength(env, ys) < count ||
      env->functions->GetArrayLength(env, pointer_ids) < count) {
    return;
  }
  dexvm::session::TouchEvent event;
  event.action = action;
  event.pointer_count = count;
  event.down_time = down_time;
  event.event_time = event_time;
  event.meta_state = meta_state;
  event.source = source;
  event.flags = flags;
  env->functions->GetFloatArrayRegion(env, xs, 0, count, event.xs);
  env->functions->GetFloatArrayRegion(env, ys, 0, count, event.ys);
  env->functions->GetIntArrayRegion(env, pointer_ids, 0, count, event.pointer_ids);
  dexvm::session::SessionState& session = ActiveAppSessionState();
  std::lock_guard<std::mutex> lk(session.mu);
  if (!session.active) return;
  if (session.touch_events.size() >= 512) session.touch_events.pop_front();
  session.touch_events.push_back(event);
}

jintArray NativeTakeOverscroll(JNIEnv* env, jclass) {
  uint32_t object_id = 0;
  int32_t x = 0;
  int32_t y = 0;
  if (!dexvm::bridge::TakeGuestOverscroll(&object_id, &x, &y)) return nullptr;
  jint values[3] = {static_cast<jint>(object_id), static_cast<jint>(x),
                    static_cast<jint>(y)};
  jintArray result = env->functions->NewIntArray(env, 3);
  if (result != nullptr) {
    env->functions->SetIntArrayRegion(env, result, 0, 3, values);
  }
  return result;
}

void NativeDispatchKeyEvent(JNIEnv*, jclass, jint action, jint key_code,
                            jint repeat_count, jlong down_time, jlong event_time,
                            jint meta_state, jint device_id, jint scan_code,
                            jint source, jint flags) {
  dexvm::session::SessionState& session = ActiveAppSessionState();
  std::lock_guard<std::mutex> lk(session.mu);
  if (!session.active) return;
  dexvm::session::GuestKeyEvent event;
  event.action = action;
  event.key_code = key_code;
  event.repeat_count = repeat_count;
  event.down_time = down_time;
  event.event_time = event_time;
  event.meta_state = meta_state;
  event.device_id = device_id;
  event.scan_code = scan_code;
  event.source = source;
  event.flags = flags;
  if (session.key_events.size() >= 256) session.key_events.pop_front();
  session.key_events.push_back(event);
}

void NativeDispatchGenericMotion(JNIEnv* env, jclass, jint action, jlong down_time,
                                 jlong event_time, jfloatArray axes,
                                 jint meta_state, jint source, jint flags) {
  if (axes == nullptr || env->functions->GetArrayLength(env, axes) < 64) return;
  dexvm::session::SessionState& session = ActiveAppSessionState();
  std::lock_guard<std::mutex> lk(session.mu);
  if (!session.active) return;
  dexvm::session::GenericMotionEvent event;
  event.action = action;
  event.down_time = down_time;
  event.event_time = event_time;
  event.meta_state = meta_state;
  event.source = source;
  event.flags = flags;
  env->functions->GetFloatArrayRegion(env, axes, 0, 64, event.axes);
  if (session.generic_motion_events.size() >= 128) {
    session.generic_motion_events.pop_front();
  }
  session.generic_motion_events.push_back(event);
}

void NativeDispatchImeText(JNIEnv* env, jclass, jint object_id, jstring text,
                           jint selection_start, jint selection_end, jint event_kind) {
  if (object_id == 0 || text == nullptr) return;
  const char* utf = env->functions->GetStringUTFChars(env, text, nullptr);
  if (utf == nullptr) return;
  std::string value(utf);
  env->functions->ReleaseStringUTFChars(env, text, utf);
  dexvm::session::SessionState& session = ActiveAppSessionState();
  std::lock_guard<std::mutex> lk(session.mu);
  if (!session.active) return;
  session.pending_text_object = static_cast<uint32_t>(object_id);
  session.pending_text = std::move(value);
  session.pending_text_selection_start = selection_start;
  session.pending_text_selection_end = selection_end;
  session.pending_text_kind = event_kind;
}

void NativeDispatchImeAction(JNIEnv*, jclass, jint object_id, jint action_id) {
  if (object_id == 0) return;
  dexvm::session::SessionState& session = ActiveAppSessionState();
  std::lock_guard<std::mutex> lk(session.mu);
  if (!session.active) return;
  session.pending_ime_action_object = static_cast<uint32_t>(object_id);
  session.pending_ime_action = action_id;
}

void NativeRequestUiSnapshot(JNIEnv*, jclass) {
  dexvm::session::SessionState& session = ActiveAppSessionState();
  std::lock_guard<std::mutex> lk(session.mu);
  if (session.active) session.reset_ui_requested = true;
}

// 宿主弹层桥：PopupMenuBridge.java 分发线程阻塞取一条请求（200ms 超时返 null）。
jbyteArray NativePopupTake(JNIEnv* env, jclass) {
  dexvm::runtime::HostPopupRequest req;
  if (!dexvm::runtime::TakeHostPopupRequest(&req, 200)) return nullptr;
  std::string bytes = dexvm::runtime::EncodeHostPopupRequest(req);
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(bytes.size()));
  if (arr != nullptr) {
    env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(bytes.size()),
                                       reinterpret_cast<const jbyte*>(bytes.data()));
  }
  return arr;
}

jstring NativeGetRunProgress(JNIEnv* env, jclass) {
  std::string snapshot = ProgressSnapshot();
  return env->functions->NewStringUTF(env, snapshot.c_str());
}

void NativeClearRunProgress(JNIEnv* env, jclass) {
  (void)env;
  ProgressClear();
}

using ApkSessionState = dexvm::session::SessionState;
ApkSessionState& g_fallback_session_state = dexvm::session::CurrentSessionState();

dexvm::session::SessionState& ActiveAppSessionState() {
  auto process = dexvm::session::AppProcessManager::Instance().Active();
  return process == nullptr ? g_fallback_session_state : process->session;
}

// JNI host-side calls carry no VMState pointer. All legacy input/display entry
// points therefore route to the selected foreground VM app process.
#define g_session_state ActiveAppSessionState()


std::string DirName(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  if (slash == std::string::npos) return ".";
  if (slash == 0) return "/";
  return path.substr(0, slash);
}

// M4.1/M4.2 设备化入口：引导 VM 跑目标 APK 全生命周期链 + 首帧管线
// （docs 19.6：addView→traversal→submit→present→mark first frame）。
// 引导模式照抄 tests/core/lifecycle_smoke.cc（boot=runtime.dex，app=目标 APK）。
// 返回：成功 "OK <phase 名...> |log=<application.lifecycleLog> |viewtree=<n>"；
// 失败 "FAIL <error>"。
std::string RunApkLifecycleImpl(const char* boot_path, const char* app_path) {
  std::string result;
  dexvm::runtime::ResetGuestExecutionCancel();

  do {
    if (boot_path == nullptr || app_path == nullptr) {
      result = "FAIL null path argument";
      break;
    }
    ProgressClear();
    ProgressAppend("target: " + std::string(app_path));
#if defined(__ANDROID__)
    // 启动慢方法采样线程（每 200ms 记录当前 guest 方法；仅 profile 开启时输出）。
    static std::atomic<bool> g_profiler_started{false};
    if (!g_profiler_started.exchange(true, std::memory_order_relaxed)) {
      std::thread([] {
        for (;;) {
          std::this_thread::sleep_for(std::chrono::milliseconds(200));
          // 锁内拷出方法名：采样线程不得在会话拆栈后解引用 VMethod*。
          std::string method;
          if (!dexvm::runtime::FormatCurrentGuestMethod(&method)) continue;
          __android_log_print(ANDROID_LOG_INFO, "DexVmProfile", "%s", method.c_str());
        }
      }).detach();
    }
#endif
    // 桥轨 mirror 复位：同进程多次打开 app 时，上一会话的 baseline 会让本次
    // 首帧 present 变成 patch（宿主新物化器无基线 -> 拉不到全量树）。
    dexvm::bridge::ResetUiBridgeProtocol();

    // 引导 VM（docs 03 章 §7；lifecycle_smoke 同款）
    dexvm::session::RuntimeContext runtime;
    dexvm::mem::Heap& heap = runtime.heap;
    dexvm::runtime::InternTable& intern = runtime.intern;
    dexvm::runtime::ClassLinker& linker = runtime.linker;
    dexvm::runtime::RegisterBuiltins(&linker);
    dexvm::runtime::RegisterFrameworkBuiltins(&linker);
    dexvm::runtime::VMState state;
    auto app_process = dexvm::session::CurrentAppProcess();
    if (app_process != nullptr) {
      app_process->vm_state = &state;
      state.guest.vm_process_id = app_process->native_pid;
      state.guest.vm_parent_process_id = app_process->virtual_parent_pid;
      state.guest.vm_uid = app_process->native_uid;
      state.guest.vm_child_process_id = app_process->native_pid;
    }
    state.guest.host_process_id = static_cast<int32_t>(::getpid());
    struct AppProcessStateBinding {
      std::shared_ptr<dexvm::session::AppProcess> process;
      ~AppProcessStateBinding() {
        if (process != nullptr) process->vm_state = nullptr;
      }
    } app_process_binding{app_process};
    struct ShutdownHookScope {
      dexvm::runtime::VMState* state;
      ~ShutdownHookScope() { dexvm::runtime::RunRuntimeShutdownHooks(*state); }
    } shutdown_hooks{&state};
    state.heap = &heap;
    state.intern = &intern;
    state.linker = &linker;
    // 自动 GC 接线（docs 12 章 22.10）：分配失败→GC 重试链 + OOM 预留单例
    dexvm::gc::GcAttach(state);
    dexvm::runtime::EnsureOomReserve(state);

    // DEX 字节与 DexFile 生命周期随本调用（结果串已拷出，无需 static 保活）
    std::string error;
    std::vector<std::unique_ptr<dexvm::apk::Session>> sessions;
    std::vector<std::unique_ptr<dexvm::dex::DexFile>> owned_dex;

    // boot classpath：runtime.dex
    auto boot = dexvm::apk::Session::Open(boot_path, &error);
    if (boot == nullptr) {
      result = "FAIL open runtime dex: " + error;
      break;
    }
    sessions.push_back(std::move(boot));
    for (const auto& blob : sessions.back()->dex_blobs()) {
      auto dex = dexvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &error);
      if (dex == nullptr) {
        result = "FAIL boot dex " + blob.name + ": " + error;
        break;
      }
      linker.AddBootDexFile(dex.get());
      owned_dex.push_back(std::move(dex));
    }
    if (result.rfind("FAIL", 0) == 0) break;

    // Controlled class overlay: the host APK may define a small set of View
    // classes that the Guest VM links and executes itself. No host ART object
    // is shared; only class definitions from the host app dex are added.
    const std::string host_class_source = HostClassSourceSnapshot();
    if (!host_class_source.empty()) {
      ProgressAppend("host class overlay source=" + host_class_source);
      std::string host_error;
      auto host_session = dexvm::apk::Session::Open(host_class_source, &host_error);
      if (host_session != nullptr) {
        int added = 0;
        for (const auto& blob : host_session->dex_blobs()) {
          auto dex = dexvm::dex::DexFile::Open(
              blob.bytes.data(), blob.bytes.size(), &host_error);
          if (dex == nullptr) continue;
          linker.AddClassOverlayDexFile(
              dex.get(), {HostClassPrefixSnapshot()});
          owned_dex.push_back(std::move(dex));
          added++;
        }
        sessions.push_back(std::move(host_session));
        ProgressAppend("host class overlay dexes=" + std::to_string(added));
      } else {
        ProgressAppend("host class overlay skipped: " + host_error);
      }
    }
    // 渲染管线必须在 boot dex 装载后登记：lib 侧 widget（如 FrameLayout）此时
    // 才 Findable，onMeasure/onLayout 覆盖才能落到 lib 类上（早登记 = 覆盖缺失）。
    dexvm::framework::RegisterRenderPipeline(&linker);  // M4.2：measure/layout/draw 面
    // lib 类 API 补桩第二遍（首遍在 RegisterFrameworkBuiltins 时 lib 类不可见）。
    dexvm::runtime::ApplyFrameworkApiStubs(&linker);

    // app loader：目标 APK（Session 借字节；DexFile 随调用存活）
    auto app_session = dexvm::apk::Session::Open(app_path, &error);
    if (app_session == nullptr) {
      result = "FAIL open apk: " + error;
      break;
    }
    if (!app_session->has_manifest()) {
      result = "FAIL apk has no manifest";
      break;
    }
    sessions.push_back(std::move(app_session));
    for (const auto& blob : sessions.back()->dex_blobs()) {
      auto dex = dexvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &error);
      if (dex == nullptr) {
        result = "FAIL app dex " + blob.name + ": " + error;
        break;
      }
      linker.AddAppDexFile(dex.get());
      owned_dex.push_back(std::move(dex));
    }
    if (result.rfind("FAIL", 0) == 0) break;

    dexvm::runtime::VObject* app_loader = nullptr;
    {
      dexvm::runtime::VClass* cl = linker.FindClass("Ljava/lang/ClassLoader;");
      app_loader = cl != nullptr ? linker.AllocObject(cl) : nullptr;
      if (app_loader == nullptr) {
        result = "FAIL alloc app ClassLoader: " + linker.last_error();
        break;
      }
      linker.loaders().BindObject(app_loader, linker.loaders().default_app());
      // M5 资源面：APK zip 为 app loader 资源源（META-INF/services 等 entry）
      linker.loaders().default_app()->resource_zips.push_back(app_path);
    }

    // Manifest -> 生命周期配置 -> 驱动全链（S5 失败即停）
    dexvm::framework::LifecycleConfig cfg =
        dexvm::framework::ConfigFromManifest(sessions.back()->manifest());
    dexvm::framework::LifecycleDriver driver(state, app_loader);
    AttachProgressObserver(driver);
    // M4.2：首帧管线钩子（onPostResume 后 addView→traversal→submit→present→mark）
    dexvm::bridge::UIBridge ui;
    dexvm::runtime::VObject* guest_activity = nullptr;  // 会话 loop 的内容根来源
    const dexvm::session::GuestWindowSize guest_window =
        dexvm::session::CurrentGuestWindowSize();
    const int32_t guest_w = guest_window.width;
    const int32_t guest_h = guest_window.height;
    // Activity/Application 初始化前就让 DisplayMetrics 看到最终 guest 画布。
    // 若等到首帧后才设置，按物理宽自算设计比例的 guest 应用会先读到
    // framework_dialog 的 720x1280 默认值并缓存 0.667 缩放，之后即使旋转
    // 重排也不会重新计算，整页始终比正式版小 1/3。
    dexvm::runtime::SetDialogHostView(nullptr, guest_w, guest_h);
    driver.set_first_frame_presenter([&](dexvm::runtime::VObject* activity,
                                    const dexvm::framework::PhaseRunner& run_phase,
                                    std::string* error) {
      guest_activity = activity;
      bool ok = dexvm::framework::RunFirstFramePipeline(state, activity, &ui, guest_w, guest_h,
                                                        run_phase, error);
      // 首帧已出现：恢复网络。启动期的离线快失败只服务于“先出基础界面”；
      // 会话 tick 里 app 的重试/配置请求正常走宿主网络。
      dexvm::runtime::SetBootNetworkOffline(false);
      dexvm::runtime::SetGuestMethodProfile(false);
      return ok;
    });
    // 生命周期全链 + 首帧：main GuestTask 上跑（semface Context 单例装配 +
    // 协程调度器；Thread/Handler/Looper 语义前提）
    {
      // 常驻会话使用真实宿主网络状态。Android 应用在首帧前同样可以访问网络；
      // 不能为了缩短首帧把在线宿主投影成断网。
      dexvm::runtime::SetBootNetworkOffline(false);
      dexvm::runtime::SetGuestMethodProfile(true);
      dexvm::session::GuestSessionRun run;
      run.state = &state;
      run.linker = &linker;
      run.manifest = &sessions.back()->manifest();
      run.cfg = &cfg;
      run.driver = &driver;
      run.target_apk = app_path;
      run.files_dir = DirName(app_path);
      run.app_loader = app_loader;
      run.keep_alive = true;
      run.ui = &ui;
      run.activity_slot = &guest_activity;
      run.width = guest_w;
      run.height = guest_h;
      std::string guest_err;
      if (!dexvm::session::RunGuestSession(&run, &guest_err)) {
        if (dexvm::runtime::GuestExecutionCancelled()) {
          result = "OK stopped";
          break;
        }
        result = "FAIL guest runtime: " + guest_err;
        break;
      }
      if (!run.driver_ok) {
        if (dexvm::runtime::GuestExecutionCancelled()) {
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
    dexvm::runtime::VClass* app_cls =
        linker.FindClass(dexvm::classpath::DotToDescriptor(cfg.application_class));
    if (app_cls != nullptr) {
      for (dexvm::runtime::VClass* k = app_cls; k != nullptr && log.empty(); k = k->super_class) {
        for (const auto& f : k->static_fields) {
          if (f.name != "lifecycleLog" || !f.is_static) continue;
          if (f.offset < app_cls->static_storage.size()) {
            const dexvm::runtime::Value& slot = app_cls->static_storage[f.offset];
            if (slot.ref != nullptr) {
              log = static_cast<dexvm::runtime::VString*>(slot.ref)->ToModifiedUtf8();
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
  dexvm::runtime::SetBootNetworkOffline(false);
  dexvm::runtime::SetGuestMethodProfile(false);
  return result;
}

// 常驻会话入口：首帧后保持 VM 存活（消息泵/增量出画/点击回灌），宿主
// nativeSessionStop 后返回最终 phase 报告（尾部 report 与 one-shot 同形）。
jstring NativeRunApkSession(JNIEnv* env, jclass, jstring runtime_dex_path, jstring apk_path) {
  // 宿主 JavaVM 交接（native -> 宿主 Java 字体桥；core/host_java.h）。
  JavaVM* host_vm = nullptr;
  env->functions->GetJavaVM(env, &host_vm);
  dexvm::runtime::SetHostJavaVM(reinterpret_cast<void*>(host_vm));
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "DexVmFont", "NativeRunApkSession host vm=%p",
                      reinterpret_cast<void*>(host_vm));
#endif
  const char* boot_path = env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* app_path = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  {
    std::lock_guard<std::mutex> lk(g_session_state.mu);
    if (g_session_state.running) {
      if (boot_path != nullptr) {
        env->functions->ReleaseStringUTFChars(env, runtime_dex_path, boot_path);
      }
      if (app_path != nullptr) {
        env->functions->ReleaseStringUTFChars(env, apk_path, app_path);
      }
      return env->functions->NewStringUTF(env, "FAIL session already running");
    }
    g_session_state.running = true;
    g_session_state.active = false;
    g_session_state.stop_requested = false;
  }
  std::string result = RunApkLifecycleImpl(boot_path, app_path);
  {
    std::lock_guard<std::mutex> lk(g_session_state.mu);
    g_session_state.active = false;
    g_session_state.running = false;
    g_session_state.frames.clear();
  }
  if (boot_path != nullptr) env->functions->ReleaseStringUTFChars(env, runtime_dex_path, boot_path);
  if (app_path != nullptr) env->functions->ReleaseStringUTFChars(env, apk_path, app_path);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    if (result.empty()) result = "OK stopped";
  }
  return env->functions->NewStringUTF(env, result.c_str());
}

jint NativeCreateAppProcess(JNIEnv* env, jclass, jstring runtime_dex_path,
                            jstring apk_path) {
  if (runtime_dex_path == nullptr || apk_path == nullptr) return 0;
  const char* runtime = env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* apk = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  int32_t id = 0;
  if (runtime != nullptr && apk != nullptr) {
    id = dexvm::session::AppProcessManager::Instance().Create(runtime, apk);
  }
  if (runtime != nullptr) {
    env->functions->ReleaseStringUTFChars(env, runtime_dex_path, runtime);
  }
  if (apk != nullptr) env->functions->ReleaseStringUTFChars(env, apk_path, apk);
  return id;
}

jstring NativeRunAppProcess(JNIEnv* env, jclass, jint id, jstring runtime_dex_path,
                            jstring apk_path) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return env->functions->NewStringUTF(env, "FAIL unknown app process");

  JavaVM* host_vm = nullptr;
  env->functions->GetJavaVM(env, &host_vm);
  dexvm::runtime::SetHostJavaVM(reinterpret_cast<void*>(host_vm));
  const char* boot_path = env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* app_path = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  {
    std::lock_guard<std::mutex> lk(process->session.mu);
    if (process->session.running) {
      if (boot_path != nullptr) {
        env->functions->ReleaseStringUTFChars(env, runtime_dex_path, boot_path);
      }
      if (app_path != nullptr) {
        env->functions->ReleaseStringUTFChars(env, apk_path, app_path);
      }
      return env->functions->NewStringUTF(env, "FAIL app process already running");
    }
    process->session.running = true;
    process->session.active = false;
  }
  dexvm::session::BindCurrentAppProcess(process);
  std::string result = RunApkLifecycleImpl(boot_path, app_path);
  dexvm::session::BindCurrentAppProcess(nullptr);
  {
    std::lock_guard<std::mutex> lk(process->session.mu);
    process->session.active = false;
    process->session.running = false;
    process->session.frames.clear();
  }
  if (boot_path != nullptr) {
    env->functions->ReleaseStringUTFChars(env, runtime_dex_path, boot_path);
  }
  if (app_path != nullptr) env->functions->ReleaseStringUTFChars(env, apk_path, app_path);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    if (result.empty()) result = "OK stopped";
  }
  return env->functions->NewStringUTF(env, result.c_str());
}

void NativeSetActiveAppProcess(JNIEnv*, jclass, jint id) {
  dexvm::session::AppProcessManager::Instance().SetActive(id);
}

jboolean NativeAppProcessIsRunning(JNIEnv*, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return JNI_FALSE;
  std::lock_guard<std::mutex> lk(process->session.mu);
  return process->session.running ? JNI_TRUE : JNI_FALSE;
}

void NativeStopAppProcess(JNIEnv*, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return;
  dexvm::runtime::RequestGuestExecutionCancelForState(process->vm_state);
  std::lock_guard<std::mutex> lk(process->session.mu);
  process->session.stop_requested = true;
}

void NativeReleaseAppProcess(JNIEnv*, jclass, jint id) {
  dexvm::runtime::ApplyPendingContextPermissionRevocations();
  dexvm::session::AppProcessManager::Instance().Release(id);
}

void NativeRequestAppProcessSnapshot(JNIEnv*, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return;
  std::lock_guard<std::mutex> lk(process->session.mu);
  process->session.reset_ui_requested = true;
}

void NativeSetAppProcessWindowSize(JNIEnv*, jclass, jint id, jint width, jint height) {
  int32_t w = width < 320 ? 320 : (width > 2048 ? 2048 : width);
  int32_t h = height < 480 ? 480 : (height > 4096 ? 4096 : height);
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return;
  dexvm::session::AppProcessManager::Instance().SetWindowSize(id, w, h);
  std::lock_guard<std::mutex> lk(process->session.mu);
  if (process->session.active) {
    process->session.pending_window_width = w;
    process->session.pending_window_height = h;
  }
}

jbyteArray NativePollAppProcessFrames(JNIEnv* env, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return nullptr;
  std::deque<std::vector<uint8_t>> frames;
  {
    std::lock_guard<std::mutex> lk(process->session.mu);
    if (process->session.frames.empty()) return nullptr;
    frames.swap(process->session.frames);
  }
  size_t total = 4;
  for (const auto& f : frames) total += 4 + f.size();
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(total));
  if (arr == nullptr) return nullptr;
  std::vector<uint8_t> blob(total);
  size_t off = 0;
  auto put_u32 = [&](uint32_t v) {
    blob[off++] = static_cast<uint8_t>(v);
    blob[off++] = static_cast<uint8_t>(v >> 8);
    blob[off++] = static_cast<uint8_t>(v >> 16);
    blob[off++] = static_cast<uint8_t>(v >> 24);
  };
  put_u32(static_cast<uint32_t>(frames.size()));
  for (const auto& f : frames) {
    put_u32(static_cast<uint32_t>(f.size()));
    std::memcpy(blob.data() + off, f.data(), f.size());
    off += f.size();
  }
  env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(blob.size()),
                                     reinterpret_cast<const jbyte*>(blob.data()));
  return arr;
}

// ---- 常驻会话 JNI 通道（宿主轮询拉帧/点击/停止）----
jbyteArray NativeSessionPollFrames(JNIEnv* env, jclass) {
  std::deque<std::vector<uint8_t>> frames;
  {
    std::lock_guard<std::mutex> lk(g_session_state.mu);
    if (g_session_state.frames.empty()) return nullptr;
    frames.swap(g_session_state.frames);
  }
  size_t total = 4;
  for (const auto& f : frames) total += 4 + f.size();
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(total));
  if (arr == nullptr) return nullptr;
  std::vector<uint8_t> blob(total);
  size_t off = 0;
  auto put_u32 = [&](uint32_t v) {
    blob[off++] = static_cast<uint8_t>(v);
    blob[off++] = static_cast<uint8_t>(v >> 8);
    blob[off++] = static_cast<uint8_t>(v >> 16);
    blob[off++] = static_cast<uint8_t>(v >> 24);
  };
  put_u32(static_cast<uint32_t>(frames.size()));
  for (const auto& f : frames) {
    put_u32(static_cast<uint32_t>(f.size()));
    std::memcpy(blob.data() + off, f.data(), f.size());
    off += f.size();
  }
  env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(blob.size()),
                                     reinterpret_cast<const jbyte*>(blob.data()));
  return arr;
}

// ---- 宿主字体 worker 通道（com.dexvm.host.FontBridge；Java->native 方向）----
jlong NativeFontNextRequest(JNIEnv*, jclass) {
  return static_cast<jlong>(dexvm::runtime::HostFontNextRequest());
}

jint NativeFontOp(JNIEnv*, jclass, jlong id) {
  return dexvm::runtime::HostFontOp(static_cast<uint64_t>(id));
}

jint NativeFontStyle(JNIEnv*, jclass, jlong id) {
  return dexvm::runtime::HostFontStyle(static_cast<uint64_t>(id));
}

jfloat NativeFontSize(JNIEnv*, jclass, jlong id) {
  return dexvm::runtime::HostFontSize(static_cast<uint64_t>(id));
}

jlong NativeFontBase(JNIEnv*, jclass, jlong id) {
  return static_cast<jlong>(dexvm::runtime::HostFontBase(static_cast<uint64_t>(id)));
}

jstring NativeFontString(JNIEnv* env, jclass, jlong id) {
  std::string s = dexvm::runtime::HostFontString(static_cast<uint64_t>(id));
  return env->functions->NewStringUTF(env, s.c_str());
}

jstring NativeFontText(JNIEnv* env, jclass, jlong id) {
  std::u16string s = dexvm::runtime::HostFontText(static_cast<uint64_t>(id));
  return env->functions->NewString(env, reinterpret_cast<const jchar*>(s.data()),
                                   static_cast<jsize>(s.size()));
}

void NativeFontComplete(JNIEnv* env, jclass, jlong id, jlong handle, jfloat width,
                        jintArray metrics, jboolean metrics_ok) {
  int32_t out[5] = {0, 0, 0, 0, 0};
  bool ok = metrics_ok == JNI_TRUE && metrics != nullptr;
  if (ok && env->functions->GetArrayLength(env, metrics) >= 5) {
    jint vals[5] = {0, 0, 0, 0, 0};
    env->functions->GetIntArrayRegion(env, metrics, 0, 5, vals);
    for (int i = 0; i < 5; i++) out[i] = vals[i];
  } else {
    ok = false;
  }
  dexvm::runtime::HostFontComplete(static_cast<uint64_t>(id), handle, width, out, ok);
}

// ---- AOSP starting window（首帧前预览层）----
// VM 侧按 activity 主题解析 windowBackground（framework ResolveStartingWindowTheme），
// 宿主仅按协议显示：u32 bgColor / u32 gravity / u32 bitmapLen / bitmap bytes。
jbyteArray NativeGetStartingWindow(JNIEnv* env, jclass) {
  dexvm::session::StartingWindowState info = dexvm::session::SnapshotStartingWindow();
  if (!info.valid) return nullptr;
  size_t total = 12 + info.bitmap.size();
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(total));
  if (arr == nullptr) return nullptr;
  std::vector<uint8_t> blob(total);
  auto put_u32 = [&](size_t off, uint32_t v) {
    blob[off] = static_cast<uint8_t>(v);
    blob[off + 1] = static_cast<uint8_t>(v >> 8);
    blob[off + 2] = static_cast<uint8_t>(v >> 16);
    blob[off + 3] = static_cast<uint8_t>(v >> 24);
  };
  put_u32(0, info.color);
  put_u32(4, static_cast<uint32_t>(info.gravity));
  put_u32(8, static_cast<uint32_t>(info.bitmap.size()));
  if (!info.bitmap.empty()) {
    std::memcpy(blob.data() + 12, info.bitmap.data(), info.bitmap.size());
  }
  env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(blob.size()),
                                     reinterpret_cast<const jbyte*>(blob.data()));
  return arr;
}

void NativeSessionStop(JNIEnv*, jclass) {
  dexvm::runtime::RequestGuestExecutionCancel();
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  g_session_state.stop_requested = true;
}

jboolean NativeSessionIsRunning(JNIEnv*, jclass) {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  return g_session_state.running ? JNI_TRUE : JNI_FALSE;
}

// 会话窗口逻辑尺寸（宿主按内容区宽高比设定；首帧前/会话启动前调用）。
// 不改变 guest 密度（2.0），只调整窗口高度，使宿主物化画面等比缩放。
void NativeSetGuestWindowSize(JNIEnv*, jclass, jint width, jint height) {
  int32_t w = width < 320 ? 320 : (width > 2048 ? 2048 : width);
  int32_t h = height < 480 ? 480 : (height > 4096 ? 4096 : height);
  dexvm::session::SetGuestWindowSize(w, h);
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (g_session_state.active) {
    g_session_state.pending_window_width = w;
    g_session_state.pending_window_height = h;
  }
}

// 调试面：guest 方法入口 trace（逗号分隔类 descriptor 子串；空 = 关闭）。
void NativeSetGuestTrace(JNIEnv* env, jclass, jstring patterns) {
  std::string csv;
  if (patterns != nullptr) {
    const char* p = env->functions->GetStringUTFChars(env, patterns, nullptr);
    if (p != nullptr) {
      csv = p;
      env->functions->ReleaseStringUTFChars(env, patterns, p);
    }
  }
  dexvm::runtime::SetGuestMethodTrace(std::move(csv));
}

// 设备 TLS 桥接自检：引导 runtime.dex 后调用 guest TlsSelfTest.run(host,port)。
// 覆盖 OkHttp 同款链路（TrustManagerFactory -> SSLContext -> createSocket(wrap)
// -> 宿主 TlsBridge.java -> 真实 TLS）。返回 "OK ..."/"FAIL ..." 诊断串。
jstring NativeRunTlsSelfTest(JNIEnv* env, jclass, jstring runtime_dex_path, jstring host_str) {
  using dexvm::runtime::Value;
  using dexvm::runtime::VClass;
  using dexvm::runtime::VMethod;
  using dexvm::runtime::VString;
  using dexvm::runtime::VMState;
  const char* dex_path =
      runtime_dex_path != nullptr
          ? env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr)
          : nullptr;
  const char* host =
      host_str != nullptr ? env->functions->GetStringUTFChars(env, host_str, nullptr) : nullptr;
  std::string result;
  do {
    if (dex_path == nullptr || host == nullptr) {
      result = "FAIL null argument";
      break;
    }
    dexvm::mem::Heap heap;
    dexvm::runtime::InternTable intern;
    dexvm::runtime::ClassLinker linker(&heap, &intern);
    dexvm::runtime::RegisterBuiltins(&linker);
    dexvm::runtime::RegisterFrameworkBuiltins(&linker);
    std::string err;
    auto session = dexvm::apk::Session::Open(dex_path, &err);
    if (session == nullptr) {
      result = "FAIL open runtime.dex: " + err;
      break;
    }
    std::vector<std::unique_ptr<dexvm::dex::DexFile>> dex_files;
    bool dex_ok = true;
    for (const auto& blob : session->dex_blobs()) {
      auto dex = dexvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &err);
      if (dex == nullptr) {
        result = "FAIL dex " + blob.name + ": " + err;
        dex_ok = false;
        break;
      }
      linker.AddBootDexFile(dex.get());
      dex_files.push_back(std::move(dex));
    }
    if (!dex_ok) break;
    VMState state;
    state.heap = &heap;
    state.intern = &intern;
    state.linker = &linker;
    dexvm::gc::GcAttach(state);
    dexvm::runtime::EnsureOomReserve(state);
    dexvm::runtime::SetGuestSchedOps(dexvm::runtime::VmSchedBackendOps());
    dexvm::runtime::SetGuestRunBudgetMs(120000);
    std::string guest_result;
    bool invoked = dexvm::runtime::RunGuestMain(state, [&](VMState& s) -> bool {
      VClass* k = linker.FindClass("Lcom/dexvm/runtime/TlsSelfTest;");
      if (k == nullptr) {
        guest_result = "FAIL TlsSelfTest class not found";
        return true;
      }
      if (!linker.InitializeClass(k, &s)) {
        guest_result = "FAIL TlsSelfTest clinit: " +
                       dexvm::diagnostics::DescribeGuestException(s.pending_exception);
        s.ClearException();
        return true;
      }
      VMethod* run = nullptr;
      for (auto* list : {&k->direct_methods, &k->virtual_methods}) {
        for (auto& m : *list) {
          if (m.name == "run" && m.IsStatic() && m.param_types.size() == 2 &&
              m.param_types[0] == "Ljava/lang/String;" && m.param_types[1] == "I" &&
              m.return_type == "Ljava/lang/String;") {
            run = &m;
            break;
          }
        }
        if (run != nullptr) break;
      }
      if (run == nullptr) {
        guest_result = "FAIL TlsSelfTest.run(String,int) not found";
        return true;
      }
      Value args[2] = {};
      args[0].ref = reinterpret_cast<dexvm::runtime::ObjHeader*>(
          linker.AllocString(std::u16string(host, host + std::strlen(host))));
      args[1].i = 443;
      Value out{};
      if (!InvokeMethod(s, run, args, 2, &out) || out.ref == nullptr) {
        guest_result = "FAIL TlsSelfTest.run threw: " +
                       dexvm::diagnostics::DescribeGuestException(s.pending_exception);
        s.ClearException();
        return true;
      }
      guest_result = static_cast<VString*>(out.ref)->ToModifiedUtf8();
      return true;
    });
    if (!invoked && guest_result.empty()) {
      guest_result = std::string("FAIL guest run: ") +
                     dexvm::runtime::GuestRunFailureReason();
    }
    result = guest_result.empty() ? "FAIL empty guest result" : guest_result;
  } while (false);
  if (dex_path != nullptr) {
    env->functions->ReleaseStringUTFChars(env, runtime_dex_path, dex_path);
  }
  if (host != nullptr) env->functions->ReleaseStringUTFChars(env, host_str, host);
  if (env->functions->ExceptionCheck(env)) env->functions->ExceptionClear(env);
  return env->functions->NewStringUTF(env, result.c_str());
}

// ---- guest TLS 桥接通道（TlsBridge.java 专用线程消费；core/tls_bridge.h）----
// nativeTlsTake 阻塞在请求队列上（宿主 Java 线程，不是 guest 线程）；guest 侧
// 的等待在 core/tls_bridge.cc 内经 GuestSched 协作切片 + 跨线程 wake 完成。
jbyteArray NativeTlsTake(JNIEnv* env, jclass) {
  // 宿主桥接线程已就绪：guest BridgedTls.open 的 availability 判据。
  dexvm::runtime::TlsSetBridgeAvailable(true);
  dexvm::runtime::TlsRequest request;
  if (!dexvm::runtime::TlsTakeRequest(&request)) return nullptr;  // shutdown
  std::string op = dexvm::runtime::TlsEncodeRequest(request);
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(op.size()));
  if (arr == nullptr) return nullptr;
  env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(op.size()),
                                     reinterpret_cast<const jbyte*>(op.data()));
  return arr;
}

void NativeTlsReply(JNIEnv* env, jclass, jlong id, jint status, jlong handle,
                    jbyteArray data) {
  std::string bytes;
  if (data != nullptr) {
    const jsize len = env->functions->GetArrayLength(env, data);
    if (len > 0) {
      bytes.resize(static_cast<size_t>(len));
      env->functions->GetByteArrayRegion(env, data, 0, len,
                                         reinterpret_cast<jbyte*>(bytes.data()));
    }
  }
  dexvm::runtime::TlsDeliverReply(static_cast<int64_t>(id), static_cast<int32_t>(status),
                                  static_cast<int64_t>(handle), bytes);
}

jstring NativeRunExam(JNIEnv* env, jclass, jstring runtime_dex_path, jstring apk_path) {
  if (runtime_dex_path == nullptr || apk_path == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL null path argument");
  }
  const char* runtime_dex =
      env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* apk = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  if (runtime_dex == nullptr || apk == nullptr) {
    if (runtime_dex != nullptr) {
      env->functions->ReleaseStringUTFChars(env, runtime_dex_path, runtime_dex);
    }
    if (apk != nullptr) {
      env->functions->ReleaseStringUTFChars(env, apk_path, apk);
    }
    return env->functions->NewStringUTF(env, "FAIL null path argument");
  }
  std::string report = dexvm::diagnostics::RunDeviceExam(runtime_dex, apk);
  env->functions->ReleaseStringUTFChars(env, runtime_dex_path, runtime_dex);
  env->functions->ReleaseStringUTFChars(env, apk_path, apk);
  return env->functions->NewStringUTF(env, report.c_str());
}

void NativeSetHostClassSource(JNIEnv* env, jclass, jstring path,
                              jstring descriptor_prefix) {
  std::string value;
  std::string prefix;
  if (path != nullptr) {
    const char* chars = env->functions->GetStringUTFChars(env, path, nullptr);
    if (chars != nullptr) {
      value = chars;
      env->functions->ReleaseStringUTFChars(env, path, chars);
    }
  }
  if (descriptor_prefix != nullptr) {
    const char* chars = env->functions->GetStringUTFChars(
        env, descriptor_prefix, nullptr);
    if (chars != nullptr) {
      prefix = chars;
      env->functions->ReleaseStringUTFChars(env, descriptor_prefix, chars);
    }
  }
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  g_host_class_source = std::move(value);
  g_host_class_prefix = std::move(prefix);
}

const JNINativeMethod kMethods[] = {
    {"nativeVmVersion", "()Ljava/lang/String;", reinterpret_cast<void*>(NativeVmVersion)},
    {"nativeSetHostClassSource", "(Ljava/lang/String;Ljava/lang/String;)V",
     reinterpret_cast<void*>(NativeSetHostClassSource)},
    {"nativeGetRunProgress", "()Ljava/lang/String;",
     reinterpret_cast<void*>(NativeGetRunProgress)},
    {"nativeClearRunProgress", "()V", reinterpret_cast<void*>(NativeClearRunProgress)},
    {"nativeSetHostValues", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(NativeSetHostValues)},
    {"nativeRunApkSession", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunApkSession)},
    {"nativeCreateAppProcess", "(Ljava/lang/String;Ljava/lang/String;)I",
     reinterpret_cast<void*>(NativeCreateAppProcess)},
    {"nativeRunAppProcess",
     "(ILjava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunAppProcess)},
    {"nativeSetActiveAppProcess", "(I)V",
     reinterpret_cast<void*>(NativeSetActiveAppProcess)},
    {"nativeAppProcessIsRunning", "(I)Z",
     reinterpret_cast<void*>(NativeAppProcessIsRunning)},
    {"nativeStopAppProcess", "(I)V", reinterpret_cast<void*>(NativeStopAppProcess)},
    {"nativeReleaseAppProcess", "(I)V",
     reinterpret_cast<void*>(NativeReleaseAppProcess)},
    {"nativeRequestAppProcessSnapshot", "(I)V",
     reinterpret_cast<void*>(NativeRequestAppProcessSnapshot)},
    {"nativeSetAppProcessWindowSize", "(III)V",
     reinterpret_cast<void*>(NativeSetAppProcessWindowSize)},
    {"nativePollAppProcessFrames", "(I)[B",
     reinterpret_cast<void*>(NativePollAppProcessFrames)},
    {"nativeSessionPollFrames", "()[B", reinterpret_cast<void*>(NativeSessionPollFrames)},
    {"nativeFontNextRequest", "()J", reinterpret_cast<void*>(NativeFontNextRequest)},
    {"nativeFontOp", "(J)I", reinterpret_cast<void*>(NativeFontOp)},
    {"nativeFontStyle", "(J)I", reinterpret_cast<void*>(NativeFontStyle)},
    {"nativeFontSize", "(J)F", reinterpret_cast<void*>(NativeFontSize)},
    {"nativeFontBase", "(J)J", reinterpret_cast<void*>(NativeFontBase)},
    {"nativeFontString", "(J)Ljava/lang/String;", reinterpret_cast<void*>(NativeFontString)},
    {"nativeFontText", "(J)Ljava/lang/String;", reinterpret_cast<void*>(NativeFontText)},
    {"nativeFontComplete", "(JJF[IZ)V", reinterpret_cast<void*>(NativeFontComplete)},
    {"nativeSkiaPathNextRequest", "()J",
     reinterpret_cast<void*>(NativeSkiaPathNextRequest)},
    {"nativeSkiaPathRequest", "(J)[B",
     reinterpret_cast<void*>(NativeSkiaPathRequest)},
    {"nativeSkiaPathComplete", "(J[B)V",
     reinterpret_cast<void*>(NativeSkiaPathComplete)},
    {"nativeGetStartingWindow", "()[B",
     reinterpret_cast<void*>(NativeGetStartingWindow)},
    {"nativeSessionStop", "()V", reinterpret_cast<void*>(NativeSessionStop)},
    {"nativeSessionIsRunning", "()Z", reinterpret_cast<void*>(NativeSessionIsRunning)},
    {"nativeSetGuestTrace", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(NativeSetGuestTrace)},
    {"nativeSetGuestWindowSize", "(II)V",
     reinterpret_cast<void*>(NativeSetGuestWindowSize)},
    {"nativeTlsTake", "()[B", reinterpret_cast<void*>(NativeTlsTake)},
    {"nativeTlsReply", "(JIJ[B)V", reinterpret_cast<void*>(NativeTlsReply)},
    {"nativeSensorSetList", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(NativeSensorSetList)},
    {"nativeSensorPush", "(I[FJ)V", reinterpret_cast<void*>(NativeSensorPush)},
    {"nativeNotificationTake", "()[B", reinterpret_cast<void*>(NativeNotificationTake)},
    {"nativeToastTake", "()[B", reinterpret_cast<void*>(NativeToastTake)},
    {"nativeUiTake", "()[B", reinterpret_cast<void*>(NativeUiTake)},
    {"nativeUiApplied", "(IZ)V", reinterpret_cast<void*>(NativeUiApplied)},
    {"nativeDispatchTouch", "(IIJJ[F[F[IIII)V",
     reinterpret_cast<void*>(NativeDispatchTouch)},
    {"nativeTakeOverscroll", "()[I",
     reinterpret_cast<void*>(NativeTakeOverscroll)},
    {"nativeDispatchKeyEvent", "(IIIJJIIIII)V",
     reinterpret_cast<void*>(NativeDispatchKeyEvent)},
    {"nativeDispatchGenericMotion", "(IJJ[FIII)V",
     reinterpret_cast<void*>(NativeDispatchGenericMotion)},
    {"nativeDispatchImeText", "(ILjava/lang/String;III)V",
     reinterpret_cast<void*>(NativeDispatchImeText)},
    {"nativeDispatchImeAction", "(II)V",
     reinterpret_cast<void*>(NativeDispatchImeAction)},
    {"nativeRequestUiSnapshot", "()V",
     reinterpret_cast<void*>(NativeRequestUiSnapshot)},
    {"nativePopupTake", "()[B", reinterpret_cast<void*>(NativePopupTake)},
    {"nativeRunTlsSelfTest", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunTlsSelfTest)},
    {"nativeRunExam", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunExam)},
};

}  // namespace

// 按快照 handle.object_id 入队的点击（ui_bridge_jni.cc 调用）。object_id
// 是 guest View 身份，mId==0 的视图也能精确寻址。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueObjectClick(
    uint32_t object_id) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_object_click = object_id;
  return true;
}

extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueFocus(
    uint32_t object_id, int32_t focused) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_focus_object = object_id;
  g_session_state.pending_focus_value = focused != 0 ? 1 : 0;
  return true;
}

extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueAdapterClick(
    uint32_t object_id, int32_t position, int64_t row_id) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_adapter_object = object_id;
  g_session_state.pending_adapter_position = position;
  g_session_state.pending_adapter_id = row_id;
  return true;
}

extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueAdapterSelection(
    uint32_t object_id, int32_t position) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_selection_object = object_id;
  g_session_state.pending_selection_position = position;
  return true;
}

// 长按回灌入队（ui_bridge_jni.cc 调用）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueLongClick(
    uint32_t object_id) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_long_object = object_id;
  return true;
}

// 文本输入回灌入队（宿主 EditText 键入 -> guest setText/TextWatcher）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueText(
    uint32_t object_id, const char* text, size_t len) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_text_object = object_id;
  if (text != nullptr && len > 0) {
    g_session_state.pending_text.assign(text, len);
  } else {
    g_session_state.pending_text.clear();
  }
  return true;
}

// SeekBar 拖拽回灌入队（phase：0 progress / 1 start / 2 stop）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueSeek(
    uint32_t object_id, int32_t progress, int32_t phase) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_seek_object = object_id;
  g_session_state.pending_seek_progress = progress;
  g_session_state.pending_seek_phase = phase;
  return true;
}

// RatingBar 拖星回灌入队（milliRating = rating * 1000）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueRating(
    uint32_t object_id, int32_t milli_rating) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_rating_object = object_id;
  g_session_state.pending_rating_milli = milli_rating;
  return true;
}

// DrawerLayout 开合回灌入队（open：1 开 / 0 合）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueDrawer(
    uint32_t object_id, int32_t open) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_drawer_object = object_id;
  g_session_state.pending_drawer_open = open;
  return true;
}

// Toolbar 菜单项点击回灌入队（index = 菜单项序号）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueMenuClick(
    uint32_t object_id, int32_t index) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_menu_object = object_id;
  g_session_state.pending_menu_index = index;
  return true;
}

// DatePicker/TimePicker 字段回灌入队（a,b,c = 年月日 / 时分）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueFields(
    uint32_t object_id, int32_t a, int32_t b, int32_t c) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_fields_object = object_id;
  g_session_state.pending_fields_a = a;
  g_session_state.pending_fields_b = b;
  g_session_state.pending_fields_c = c;
  return true;
}

// 窗口类弹层回灌入队（kind：0 菜单项点击 / 1 外点关闭；token = 弹层身份）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueuePopupEvent(
    uint32_t token, int32_t kind, int32_t index) {
  if (token == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_popup_token = token;
  g_session_state.pending_popup_kind = kind;
  g_session_state.pending_popup_index = index;
  return true;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  dexvm::diagnostics::InstallDeviceExamServices();
  JNIEnv* env = nullptr;
  if (vm->functions->GetEnv(vm, reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
    return JNI_ERR;
  }
  jclass clazz = env->functions->FindClass(env, kClassName);
  if (clazz == nullptr) {
    return JNI_ERR;
  }
  if (env->functions->RegisterNatives(env, clazz, kMethods, std::size(kMethods)) != 0) {
    return JNI_ERR;
  }
  return JNI_VERSION_1_6;
}
