// JNI contract：libnestvm.so 对 App 唯一导出面（docs 01 章 §3）
//
// 注意：本 TU 用 "vm_jni/jni_env.h"（guest JNI 全面）替代系统 <jni.h>
// （jni_env.h 与 <jni.h> 同 TU 互斥）。ABI 面与真实 jni.h 完整布局兼容：
// 宿主 ART 传入的真实 JNIEnv*/JavaVM* 按 _JNIEnv/_JavaVM 首成员 functions
// 指针位型对接（tools/jni_full_tests.sh 槽位校验），故宿主 contract 面与
// guest JNI 面可在同一 TU 共存；C 调用风格 env->functions->X(env, ...)。
#include <dlfcn.h>
#include "runtime_lib/diag_log.h"
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/ucontext.h>  // ucontext_t/寄存器位型（<ucontext.h> 在 macOS 需 _XOPEN_SOURCE）
#include <unistd.h>        // access/unlink（设备验证探针 marker）

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <memory>
#include <string>
#include <thread>
#include <unordered_set>
#include <unordered_map>
#include <utility>
#include <vector>

#include <zlib.h>
#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include "bridge/bridge.h"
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
#include "hostbridge/host_vm.h"
#include "core/class_linker.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_api/resource_args.h"
#include "framework/intrinsics/framework_api/resources.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_dialog.h"
#include "core/gc.h"
#include "core/session_data.h"
#include "core/session_hooks.h"
#include "core/scope_state.h"
#include "core/thread_runtime.h"
#include "core/host_view_seams.h"
#include "contract/host_jni/host_event_bridge_jni.h"
#include "contract/host_jni/runtime_backend_jni.h"
#include "contract/host_jni/runtime_control_jni.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "hostbridge/notification_bridge.h"
#include "hostbridge/toast_bridge.h"
#include "hostbridge/ui_host_bridge.h"
#include "hostbridge/popup_bridge.h"
#include "hostbridge/sensor_bridge.h"
#include "dex/dex_file.h"
#include "diagnostics/device_exam/device_exam_api.h"
#include "diagnostics/progress_log.h"
#include "framework/lifecycle_driver.h"
#include "memory/clean_page_reclaimer.h"
#include "framework/render.h"
#include "vm_jni/jni_env.h"
#include "native_binding/native_manager.h"
#include "memory/heap.h"
#include "nativevm/a64_cpu.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"
#include "model/app_window.h"
#include "runtime_session/session.h"
#include "runtime_session/session_controller.h"
#include "runtime_session/app_process_manager.h"
#include "runtime_session/runtime_context.h"
#include "runtime_session/session_state.h"
#include "runtime_session/window_runtime.h"

#ifndef JNIEXPORT
#define JNIEXPORT __attribute__((visibility("default")))
#endif

// framework/intrinsics/framework_view.cc 实现体（会话帧每轮异步布局后派发 observer 面；
// requestLayout/invalidate 脏位驱动下一帧 traversal）。
namespace nestvm::runtime {
void DispatchViewTreeGlobalLayout(VMState& state, VObject* root);
bool DispatchViewTreePreDraw(VMState& state, VObject* root);
bool TakeGuestLayoutRequest(VMState& state);
}

namespace {

constexpr const char* kClassName = "com/nestvm/host/NativeBridge";
std::mutex g_host_class_mu;

std::unordered_map<uint64_t, nestvm::runtime::VObject*> g_guest_object_proxies;
std::unordered_map<nestvm::runtime::VObject*, int64_t> g_guest_host_views;
std::unordered_map<int64_t, nestvm::runtime::VObject*> g_host_handle_guest_objects;
std::mutex g_guest_host_views_mu;

jclass g_host_bridge_class = nullptr;
jclass g_host_object_bridge_class = nullptr;
// HostClassResolver 在 JNI_OnLoad（宿主调用线程、类加载器上下文正确）里解析并缓存：
// carrier 线程是 attach 出来的原生线程，在其上 FindClass 会走 ART 的
// ClassLinker::FindClass → ClassLoader.loadClass → VMClassLoader.findLoadedClass，
// 该路径出现过 CheckJNI “jstring is an invalid JNI transition frame reference” abort。
jclass g_host_class_resolver_class = nullptr;

// 当前是否在 guest task（fiber）栈上。fiber 栈是 VM 自己 mmap 的，与线程的
// pthread 栈无关；ART 的 art::Thread::Init 会用 pthread 栈界校验当前 SP，
// 在 fiber 栈上 AttachCurrentThread 会 CHECK 失败直接 abort。
bool OnGuestTaskStack() {
  // OS 线程模型：guest Java 线程就是宿主机 pthread，栈为真实线程栈，
  // ART AttachCurrentThread 的栈界校验成立；不再存在 VM mmap 的 fiber 栈。
  return false;
}

struct HostJavaEnv {
  JavaVM* vm = nullptr;
  JNIEnv* env = nullptr;
  bool attached = false;

  bool Open() {
    vm = reinterpret_cast<JavaVM*>(nestvm::runtime::HostJavaVM());
    if (vm == nullptr) return false;
    JNIEnv* current = nullptr;
    if (vm->functions->GetEnv(
            vm, reinterpret_cast<void**>(&current), JNI_VERSION_1_6) == JNI_OK) {
      env = current;
      return env != nullptr;
    }
    if (OnGuestTaskStack()) {
      env = nullptr;
      return false;
    }
    if (vm->functions->AttachCurrentThread(vm, &env, nullptr) != JNI_OK) {
      env = nullptr;
      return false;
    }
    attached = true;
    return env != nullptr;
  }

  ~HostJavaEnv() { (void)attached; }
};

struct HostLocalFrameScope {
  JNIEnv* env = nullptr;
  bool pushed = false;
  HostLocalFrameScope(JNIEnv* e, jint capacity) : env(e) {
    pushed = env != nullptr &&
             env->functions->PushLocalFrame(env, capacity) == 0;
  }
  ~HostLocalFrameScope() {
    if (pushed && env != nullptr) {
      env->functions->PopLocalFrame(env, nullptr);
    }
  }
  HostLocalFrameScope(const HostLocalFrameScope&) = delete;
  HostLocalFrameScope& operator=(const HostLocalFrameScope&) = delete;
};

bool HostBridgeClass(JNIEnv* env, jclass* out) {
  if (g_host_bridge_class != nullptr) {
    jclass cached = static_cast<jclass>(
        env->functions->NewLocalRef(env, g_host_bridge_class));
    if (cached != nullptr) {
      *out = cached;
      return true;
    }
  }
  return false;
}

bool HostObjectBridgeClass(JNIEnv* env, jclass* out) {
  if (g_host_object_bridge_class != nullptr) {
    jclass cached = static_cast<jclass>(
        env->functions->NewLocalRef(env, g_host_object_bridge_class));
    if (cached != nullptr) {
      *out = cached;
      return true;
    }
  }
  // C1：同上，不做懒查。
  return false;
}


// 取 HostClassResolver 的类引用：优先用 JNI_OnLoad 缓存的 global ref，
// 缓存缺失（桌面单测/无宿主）时才回落到 FindClass。
bool HostClassResolverClass(JNIEnv* env, jclass* out) {
  if (g_host_class_resolver_class != nullptr) {
    jclass cached = static_cast<jclass>(
        env->functions->NewLocalRef(env, g_host_class_resolver_class));
    if (cached != nullptr) {
      *out = cached;
      return true;
    }
  }
  // C1：同上，不做懒查。
  return false;
}

bool HostClassResolverStringCall(const char* method_name,
                                 const std::string& input,
                                 std::string* out, std::string* error);

// 借用锚点：把 hostContext.getClassLoader() 交给 HostClassResolver，让类元数据
// 解析走宿主真实 loader（借用能力），而不是解析器自己固定的 loader。
void HostInstallBorrowClassLoader(JNIEnv* env, jobject host_context) {
  if (env == nullptr || host_context == nullptr) return;
  HostLocalFrameScope frame(env, 8);
  jclass context_class = env->functions->GetObjectClass(env, host_context);
  if (context_class == nullptr) return;
  jmethodID get_loader = env->functions->GetMethodID(
      env, context_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
  if (get_loader == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, context_class);
    return;
  }
  jobject loader =
      env->functions->CallObjectMethod(env, host_context, get_loader);
  env->functions->DeleteLocalRef(env, context_class);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    if (loader != nullptr) env->functions->DeleteLocalRef(env, loader);
    return;
  }
  if (loader == nullptr) return;
  jclass resolver = nullptr;
  if (HostClassResolverClass(env, &resolver) && resolver != nullptr) {
    jmethodID use = env->functions->GetStaticMethodID(
        env, resolver, "useClassLoader", "(Ljava/lang/ClassLoader;)V");
    if (use != nullptr) {
      env->functions->CallStaticVoidMethod(env, resolver, use, loader);
      if (env->functions->ExceptionCheck(env)) env->functions->ExceptionClear(env);
    } else {
      env->functions->ExceptionClear(env);
    }
    env->functions->DeleteLocalRef(env, resolver);
  }
  env->functions->DeleteLocalRef(env, loader);
}

std::atomic<int> g_host_class_describe_in_flight{0};

struct ScopedHostClassDescribe {
  bool entered = false;
  ScopedHostClassDescribe() {
    int expected = 0;
    if (g_host_class_describe_in_flight.compare_exchange_strong(expected, 1)) {
      entered = true;
    }
  }
  ~ScopedHostClassDescribe() {
    if (entered) g_host_class_describe_in_flight.store(0);
  }
  ScopedHostClassDescribe(const ScopedHostClassDescribe&) = delete;
  ScopedHostClassDescribe& operator=(const ScopedHostClassDescribe&) = delete;
};

bool HostClassResolverStringCallOnHostThread(const char* method_name,
                                            const std::string& input,
                                            std::string* out, std::string* error) {
  ScopedHostClassDescribe describe_scope;
  if (!describe_scope.entered) {
    *error = "reentrant host class describe skipped";
    return false;
  }
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  HostLocalFrameScope frame(env, 8);
  jclass klass = nullptr;
  if (!HostClassResolverClass(env, &klass)) {
    *error = "HostClassResolver class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, method_name, "(Ljava/lang/String;)Ljava/lang/String;");
  jstring argument = env->functions->NewStringUTF(env, input.c_str());
  if (method == nullptr || argument == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    if (argument != nullptr) env->functions->DeleteLocalRef(env, argument);
    *error = std::string("HostClassResolver.") + method_name + " not found";
    return false;
  }
  jstring result = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(env, klass, method, argument));
  env->functions->DeleteLocalRef(env, argument);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = std::string("HostClassResolver.") + method_name + " threw";
    return false;
  }
  if (result == nullptr) {
    *error = std::string("HostClassResolver.") + method_name + " returned null";
    return false;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, result);
    *error = std::string("HostClassResolver.") + method_name + " unreadable";
    return false;
  }
  *out = chars;
  env->functions->ReleaseStringUTFChars(env, result, chars);
  env->functions->DeleteLocalRef(env, result);
  return true;
}

bool HostResolveViewTagDescriptor(const std::string& tag,
                                  std::string* descriptor,
                                  std::string* error) {
  return HostClassResolverStringCall(
      "resolveViewTag", tag, descriptor, error);
}

bool HostBridgeStringResult(JNIEnv* env, jstring result, std::string* out,
                            const char* error) {
  if (result == nullptr) {
    if (env->functions->ExceptionCheck(env)) env->functions->ExceptionClear(env);
    if (error != nullptr) *out = error;
    return false;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, result);
    if (error != nullptr) *out = error;
    return false;
  }
  *out = chars;
  env->functions->ReleaseStringUTFChars(env, result, chars);
  env->functions->DeleteLocalRef(env, result);
  return true;
}

std::string HostPendingException(JNIEnv* env, const char* context) {
  jthrowable throwable = env->functions->ExceptionOccurred(env);
  env->functions->ExceptionClear(env);
  std::string text = context == nullptr ? "host exception" : context;
  if (throwable == nullptr) return text;
  jclass throwable_class =
      env->functions->GetObjectClass(env, throwable);
  if (throwable_class != nullptr) {
    jclass class_class =
        env->functions->GetObjectClass(env, throwable_class);
    jmethodID get_name =
        class_class == nullptr
            ? nullptr
            : env->functions->GetMethodID(
                  env, class_class, "getName",
                  "()Ljava/lang/String;");
    jstring class_name = nullptr;
    if (get_name != nullptr) {
      class_name = static_cast<jstring>(
          env->functions->CallObjectMethod(
              env, throwable_class, get_name));
    }
    if (env->functions->ExceptionCheck(env)) {
      env->functions->ExceptionClear(env);
      class_name = nullptr;
    }
    if (class_name != nullptr) {
      const char* chars =
          env->functions->GetStringUTFChars(env, class_name, nullptr);
      if (chars != nullptr) {
        text += " [";
        text += chars;
        text += "]";
        env->functions->ReleaseStringUTFChars(env, class_name, chars);
      }
      env->functions->DeleteLocalRef(env, class_name);
    }
    if (class_class != nullptr) {
      env->functions->DeleteLocalRef(env, class_class);
    }
  }
  jmethodID to_string =
      throwable_class == nullptr
          ? nullptr
          : env->functions->GetMethodID(
                env, throwable_class, "toString",
                "()Ljava/lang/String;");
  jstring rendered = nullptr;
  if (to_string != nullptr) {
    rendered = static_cast<jstring>(
        env->functions->CallObjectMethod(
            env, throwable, to_string));
  }
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    rendered = nullptr;
  }
  if (rendered != nullptr) {
    const char* chars =
        env->functions->GetStringUTFChars(env, rendered, nullptr);
    if (chars != nullptr) {
      text += ": ";
      text += chars;
      env->functions->ReleaseStringUTFChars(env, rendered, chars);
    }
    env->functions->DeleteLocalRef(env, rendered);
  }
  if (throwable_class != nullptr) {
    env->functions->DeleteLocalRef(env, throwable_class);
  }
  env->functions->DeleteLocalRef(env, throwable);
  return text;
}

// 宿主类解析使用的常驻 ART worker 池（粘性 worker + 任务队列）：worker 启动时
// AttachCurrentThread，类加载的 JNI transition frame 与 pthread 栈界约束成立，
// 不必为每次调用新建/销毁一条 16MB 栈线程。当前只有类解析进入此队列；普通宿主
// 桥接调用在调用线程就地执行（RunOnHostThread）。
struct HostThreadTask {
  std::function<bool()> fn;
  bool done = false;
  bool result = false;
  std::mutex mutex;
  std::condition_variable cv;
};

std::mutex g_host_ui_mutex;
std::condition_variable g_host_ui_cv;
std::deque<std::shared_ptr<HostThreadTask>> g_host_ui_queue;
// 固定大小池；当前类解析调用由进程级护栏串行化。保留多个 worker 以便后续把
// 阻塞型宿主调用移入队列时，单个阻塞调用不会饿死其他调用。
constexpr int kHostUiWorkers = 4;
thread_local bool t_on_host_ui_thread = false;

void HostUiThreadMain() {
  t_on_host_ui_thread = true;
  JavaVM* vm = reinterpret_cast<JavaVM*>(nestvm::runtime::HostJavaVM());
  JNIEnv* env = nullptr;
  bool attached = false;
  if (vm != nullptr) {
    if (vm->functions->GetEnv(vm, reinterpret_cast<void**>(&env),
                              JNI_VERSION_1_6) != JNI_OK) {
      attached =
          vm->functions->AttachCurrentThread(vm, &env, nullptr) == JNI_OK;
    }
  }
  for (;;) {
    std::shared_ptr<HostThreadTask> task;
    {
      std::unique_lock<std::mutex> lock(g_host_ui_mutex);
      g_host_ui_cv.wait(lock, [] { return !g_host_ui_queue.empty(); });
      task = g_host_ui_queue.front();
      g_host_ui_queue.pop_front();
    }
    if (task == nullptr) continue;
    // 该工程以 -fno-exceptions 编译：宿主调用的失败由各 HostXxx 返回 false +
    // error 串表达，这里不做异常捕获。
    const bool result = task->fn();
    {
      std::lock_guard<std::mutex> lock(task->mutex);
      task->result = result;
      task->done = true;
    }
    task->cv.notify_all();
  }
  if (attached && vm != nullptr) vm->functions->DetachCurrentThread(vm);
}

// 普通宿主桥接/反射调用仍在当前线程执行（性能取向）：逐调用跨线程等待会显著
// 拖慢 onCreate，阻塞型宿主调用也容易占住 worker。类加载是例外，见下方
// RunOnHostClassThread：guest carrier/fiber 正处在 guest JNI transition frame 内，
// 直接在该线程让 ART 加载类会被 CheckJNI 判成 "invalid JNI transition frame
// reference"，或因 fiber 栈不在 ART 的 pthread 栈界内而 attach 失败。
bool RunOnHostThread(std::function<bool()> fn) {
  // 每次调用都跨线程等待曾把 onCreate 从 ~1 ms 拉到 ~900 ms；普通借用方法
  // 就地执行，宿主不可用时由调用方按默认语义降级（0/null/no-op）。
  return fn();
}

// Class loading must run on a real ART-attached pthread, never on a guest
// carrier/fiber that currently sits inside a guest JNI transition frame.
// CheckJNI otherwise aborts with "jstring is an invalid JNI transition frame
// reference" while the host class loader calls VMClassLoader.findLoadedClass.
// Ordinary host bridge calls stay inline (RunOnHostThread above); only class
// resolution is dispatched to the already-defined worker pool.
bool RunOnHostClassThread(std::function<bool()> fn) {
  if (t_on_host_ui_thread) return fn();
  static std::once_flag workers_once;
  std::call_once(workers_once, [] {
    for (int i = 0; i < kHostUiWorkers; ++i) {
      std::thread(HostUiThreadMain).detach();
    }
  });
  auto task = std::make_shared<HostThreadTask>();
  task->fn = std::move(fn);
  {
    std::lock_guard<std::mutex> lock(g_host_ui_mutex);
    g_host_ui_queue.push_back(task);
  }
  g_host_ui_cv.notify_one();
  std::unique_lock<std::mutex> lock(task->mutex);
  task->cv.wait(lock, [&] { return task->done; });
  return task->result;
}


bool HostClassResolverStringCall(const char* method_name,
                                 const std::string& input,
                                 std::string* out, std::string* error) {
  return RunOnHostClassThread([&] {
    return HostClassResolverStringCallOnHostThread(method_name, input, out, error);
  });
}

// 类解析统一走独立 attach 线程：guest carrier 线程正处在 guest JNI transition
// frame 里，直接在该线程上让 ART 加载类，CheckJNI 会拿失效的 transition frame
// 引用报 “jstring is an invalid JNI transition frame reference”
// （VMClassLoader.findLoadedClass -> GetStringUTFChars）。
bool HostSetViewId(int64_t handle, int32_t id, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) {
    *error = "HostUiBridge class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "setViewId", "(JI)V");
  if (method == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.setViewId unavailable";
    return false;
  }
  env->functions->CallStaticVoidMethod(
      env, klass, method, static_cast<jlong>(handle),
      static_cast<jint>(id));
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.setViewId threw";
    return false;
  }
  return true;
}

bool HostInvokeObjectOnHostThread(
    int64_t handle, const std::string& class_name,
    const std::string& method_name,
    const std::string& method_descriptor,
    const std::string& encoded_args,
    std::string* result, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostObjectBridgeClass(env, &klass)) {
    *error = "HostObjectBridge class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "invokeObject",
      "(JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)"
      "Ljava/lang/String;");
  jstring name = env->functions->NewStringUTF(env, class_name.c_str());
  jstring target = env->functions->NewStringUTF(env, method_name.c_str());
  jstring descriptor = env->functions->NewStringUTF(
      env, method_descriptor.c_str());
  jstring args = env->functions->NewStringUTF(env, encoded_args.c_str());
  if (method == nullptr || name == nullptr || target == nullptr
      || descriptor == nullptr || args == nullptr) {
    env->functions->ExceptionClear(env);
    if (name != nullptr) env->functions->DeleteLocalRef(env, name);
    if (target != nullptr) env->functions->DeleteLocalRef(env, target);
    if (descriptor != nullptr) env->functions->DeleteLocalRef(env, descriptor);
    if (args != nullptr) env->functions->DeleteLocalRef(env, args);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostViewBridge.invokeObject unavailable";
    return false;
  }
  jstring value = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(
          env, klass, method, handle, name, target, descriptor, args));
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, target);
  env->functions->DeleteLocalRef(env, descriptor);
  env->functions->DeleteLocalRef(env, args);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    // 带上宿主 Java 异常本身：否则只剩一句 "threw"，无法判断是句柄失效、
    // 方法签名不匹配还是反射目标不可达。
    const std::string detail =
        HostPendingException(env, "HostViewBridge.invokeObject");
    env->functions->ExceptionClear(env);
    *error = "HostViewBridge.invokeObject threw: " + detail;
    return false;
  }
  return HostBridgeStringResult(
      env, value, result, "HostViewBridge.invokeObject returned null");
}

bool HostInvokeObject(int64_t handle, const std::string& class_name,
                      const std::string& method_name,
                      const std::string& method_descriptor,
                      const std::string& encoded_args,
                      std::string* result, std::string* error) {
  const bool ok = RunOnHostThread([&] {
    return HostInvokeObjectOnHostThread(
        handle, class_name, method_name, method_descriptor,
        encoded_args, result, error);
  });
  return ok;
}

bool HostInvokeStaticObjectOnHostThread(
    const std::string& class_name,
    const std::string& method_name,
    const std::string& method_descriptor,
    const std::string& encoded_args,
    std::string* result, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostObjectBridgeClass(env, &klass)) {
    *error = "HostObjectBridge class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "invokeStatic",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)"
      "Ljava/lang/String;");
  jstring name = env->functions->NewStringUTF(env, class_name.c_str());
  jstring target = env->functions->NewStringUTF(env, method_name.c_str());
  jstring descriptor = env->functions->NewStringUTF(
      env, method_descriptor.c_str());
  jstring args = env->functions->NewStringUTF(env, encoded_args.c_str());
  if (method == nullptr || name == nullptr || target == nullptr
      || descriptor == nullptr || args == nullptr) {
    env->functions->ExceptionClear(env);
    if (name != nullptr) env->functions->DeleteLocalRef(env, name);
    if (target != nullptr) env->functions->DeleteLocalRef(env, target);
    if (descriptor != nullptr) env->functions->DeleteLocalRef(env, descriptor);
    if (args != nullptr) env->functions->DeleteLocalRef(env, args);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostViewBridge.invokeStatic unavailable";
    return false;
  }
  jstring value = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(
          env, klass, method, name, target, descriptor, args));
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, target);
  env->functions->DeleteLocalRef(env, descriptor);
  env->functions->DeleteLocalRef(env, args);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostViewBridge.invokeStatic threw";
    return false;
  }
  return HostBridgeStringResult(
      env, value, result, "HostViewBridge.invokeStatic returned null");
}

bool HostInvokeStaticObject(const std::string& class_name,
                            const std::string& method_name,
                            const std::string& method_descriptor,
                            const std::string& encoded_args,
                            std::string* result, std::string* error) {
  return RunOnHostThread([&] {
    return HostInvokeStaticObjectOnHostThread(
        class_name, method_name, method_descriptor,
        encoded_args, result, error);
  });
}

nestvm::runtime::VField* FindHostObjectHandleField(
    nestvm::runtime::VClass* klass) {
  for (auto* cursor = klass; cursor != nullptr; cursor = cursor->super_class) {
    for (auto& field : cursor->instance_fields) {
      if (field.name == "__hostHandle" && field.type_descriptor == "J") {
        return &field;
      }
    }
  }
  return nullptr;
}

int64_t GetHostObjectHandle(nestvm::runtime::VObject* object) {
  if (object == nullptr || object->klass == nullptr) return 0;
  nestvm::runtime::VField* field =
      FindHostObjectHandleField(object->klass);
  if (field == nullptr) return 0;
  int64_t value = 0;
  std::memcpy(&value, object->field_data() + field->offset, sizeof(value));
  return value;
}

void SetHostObjectHandle(nestvm::runtime::VObject* object, int64_t handle) {
  if (object == nullptr || object->klass == nullptr) return;
  nestvm::runtime::VField* field =
      FindHostObjectHandleField(object->klass);
  if (field == nullptr) return;
  std::memcpy(object->field_data() + field->offset, &handle, sizeof(handle));
}


nestvm::runtime::VObject* LookupGuestObjectProxy(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  auto found = g_guest_object_proxies.find(id);
  return found == g_guest_object_proxies.end() ? nullptr : found->second;
}

// guest 侧「UI Context」：宿主借用的 View 没有自己的 guest Context，语义上的
// Context 是承载当前窗口的 Activity（Activity 是 lib Context 的宿主面）；无
// Activity 时退回 Application（同为 lib Context）。
bool DecodeBridgeResult(nestvm::runtime::VMState& state,
                        const std::string& return_type,
                        const std::string& encoded,
                        nestvm::runtime::Value* result) {
  nestvm::runtime::Value value;
  if (encoded == "n:" || encoded == "v:") {
    *result = value;
    return true;
  }
  if (encoded.size() < 2 || encoded[1] != ':') return false;
  const std::string payload = encoded.substr(2);
  if (!return_type.empty() && return_type[0] == '[' && encoded[0] == 'a') {
    size_t cursor = 0;
    auto parse_number = [&](size_t* parsed) -> bool {
      const size_t colon = payload.find(':', cursor);
      if (colon == std::string::npos) return false;
      const std::string text = payload.substr(cursor, colon - cursor);
      if (text.empty()) return false;
      char* end = nullptr;
      const long long number = std::strtoll(text.c_str(), &end, 10);
      if (end == nullptr || *end != '\0' || number < 0 ||
          number > std::numeric_limits<int32_t>::max()) {
        return false;
      }
      *parsed = static_cast<size_t>(number);
      cursor = colon + 1;
      return true;
    };
    size_t length = 0;
    if (!parse_number(&length)) return false;
    nestvm::runtime::VClass* array_class =
        state.linker->FindClass(return_type);
    if (array_class == nullptr) return false;
    nestvm::runtime::VArray* array =
        state.linker->AllocArray(array_class, static_cast<int32_t>(length));
    if (array == nullptr) return false;
    const std::string element_type = return_type.substr(1);
    for (size_t i = 0; i < length; ++i) {
      size_t element_length = 0;
      if (!parse_number(&element_length) ||
          cursor + element_length > payload.size()) {
        return false;
      }
      nestvm::runtime::Value element;
      if (!DecodeBridgeResult(
              state, element_type,
              payload.substr(cursor, element_length), &element)) {
        return false;
      }
      nestvm::runtime::object_access::SetArrRef(
          array, static_cast<int32_t>(i), element.ref);
      cursor += element_length;
    }
    if (cursor != payload.size()) return false;
    value.ref = reinterpret_cast<nestvm::runtime::ObjHeader*>(array);
    *result = value;
    return true;
  }
  switch (encoded[0]) {
    case 's': {
      std::u16string chars(payload.begin(), payload.end());
      value.ref = state.linker->AllocString(chars);
      break;
    }
    case 'h': {
      if (return_type.empty() ||
          (return_type[0] != 'L' && return_type[0] != '[')) {
        return false;
      }
      const int64_t handle =
          std::strtoll(payload.c_str(), nullptr, 10);
      {
        std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
        auto found = g_host_handle_guest_objects.find(handle);
        if (found != g_host_handle_guest_objects.end()) {
          value.ref =
              reinterpret_cast<nestvm::runtime::ObjHeader*>(found->second);
          break;
        }
      }
      nestvm::runtime::VClass* klass =
          state.linker->FindClass(return_type);
      value.ref = klass == nullptr ? nullptr
                                   : state.linker->AllocObject(klass);
      if (value.ref == nullptr) return false;
      auto* object = reinterpret_cast<nestvm::runtime::VObject*>(value.ref);
      SetHostObjectHandle(object, handle);
      {
        std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
        g_host_handle_guest_objects[handle] = object;
      }
      break;
    }
    case 'o': {
      value.ref = LookupGuestObjectProxy(
          static_cast<uint64_t>(std::strtoull(payload.c_str(), nullptr, 10)));
      if (value.ref == nullptr) return false;
      break;
    }
    case 'z':
      value.i = payload == "true" ? 1 : 0;
      break;
    case 'b':
    case 'q':
    case 'i':
      value.i = static_cast<int32_t>(std::strtol(payload.c_str(), nullptr, 10));
      break;
    case 'c':
      value.i = static_cast<int32_t>(std::strtol(payload.c_str(), nullptr, 10));
      break;
    case 'j':
      value.l = std::strtoll(payload.c_str(), nullptr, 10);
      break;
    case 'f':
      value.f = std::strtof(payload.c_str(), nullptr);
      break;
    case 'd':
      value.d = std::strtod(payload.c_str(), nullptr);
      break;
    default:
      return false;
  }
  *result = value;
  return true;
}

nestvm::session::SessionState& ActiveAppSessionState();

using ApkSessionState = nestvm::session::SessionState;
ApkSessionState& g_fallback_session_state = nestvm::session::CurrentSessionState();

nestvm::session::SessionState& ActiveAppSessionState() {
  auto process = nestvm::session::AppProcessManager::Instance().Active();
  return process == nullptr ? g_fallback_session_state : process->session;
}

// JNI host-side calls carry no VMState pointer. All legacy input/display entry
// points therefore route to the selected foreground VM app process.
#define g_session_state ActiveAppSessionState()


// M4.1/M4.2 设备化入口：引导 VM 跑目标 APK 全生命周期链 + 首帧管线
// （docs 19.6：addView→traversal→submit→present→mark first frame）。
// 引导模式照抄 tests/core/lifecycle_smoke.cc（boot=runtime.dex，app=目标 APK）。
// 返回：成功 "OK <phase 名...> |log=<application.lifecycleLog> |viewtree=<n>"；
// 失败 "FAIL <error>"。
jint NativeCreateAppProcess(JNIEnv* env, jclass, jobject host_context,
                            jstring runtime_dex_path, jstring apk_path) {
  // 借用能力接线：类元数据解析用这个 Context 的 ClassLoader（不保管额外
  // global ref；guest Context 永远是 lib ContextImpl/VmContext）。
  if (host_context != nullptr) {
    HostInstallBorrowClassLoader(env, host_context);
  }
  if (runtime_dex_path == nullptr || apk_path == nullptr) return 0;
  const char* runtime = env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* apk = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  int32_t id = 0;
  if (runtime != nullptr && apk != nullptr) {
    id = nestvm::session::AppProcessManager::Instance().Create(runtime, apk);
  }
  if (runtime != nullptr) {
    env->functions->ReleaseStringUTFChars(env, runtime_dex_path, runtime);
  }
  if (apk != nullptr) env->functions->ReleaseStringUTFChars(env, apk_path, apk);
  return id;
}

void NativeSetPendingLaunchIntent(JNIEnv* env, jclass, jstring apk_path,
                                  jstring action, jstring data,
                                  jstring target_package, jstring target_class) {
  if (apk_path == nullptr) return;
  auto jstring_to_utf8 = [env](jstring value) -> std::string {
    if (value == nullptr) return std::string();
    const char* chars = env->functions->GetStringUTFChars(env, value, nullptr);
    if (chars == nullptr) return std::string();
    std::string out(chars);
    env->functions->ReleaseStringUTFChars(env, value, chars);
    return out;
  };
  const std::string apk = jstring_to_utf8(apk_path);
  if (apk.empty()) return;
  nestvm::session::SetPendingAppLaunchIntent(
      apk, jstring_to_utf8(action), jstring_to_utf8(data),
      jstring_to_utf8(target_package), jstring_to_utf8(target_class));
}

jstring NativeRunAppProcess(JNIEnv* env, jclass, jint id, jstring runtime_dex_path,
                            jstring apk_path) {
  auto process = nestvm::session::FindAppProcess(id);
  if (process == nullptr) return env->functions->NewStringUTF(env, "FAIL unknown app process");

  JavaVM* host_vm = nullptr;
  env->functions->GetJavaVM(env, &host_vm);
  nestvm::runtime::SetHostJavaVM(reinterpret_cast<void*>(host_vm));

  const char* boot_path = env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* app_path = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  // running 状态、BindCurrentAppProcess、生命周期与最终清理由会话层持有。
  std::string result = nestvm::session::RunAppProcess(process, boot_path, app_path);
  if (boot_path != nullptr) {
    env->functions->ReleaseStringUTFChars(env, runtime_dex_path, boot_path);
  }
  if (app_path != nullptr) {
    env->functions->ReleaseStringUTFChars(env, apk_path, app_path);
  }
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    if (result.empty()) result = "OK stopped";
  }
  return env->functions->NewStringUTF(env, result.c_str());
}

void NativeSetActiveAppProcess(JNIEnv*, jclass, jint id) {
  nestvm::session::AppProcessManager::Instance().SetActive(id);
}

jboolean NativeAppProcessIsRunning(JNIEnv*, jclass, jint id) {
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return JNI_FALSE;
  std::lock_guard<std::mutex> lk(process->session.mu);
  return process->session.running ? JNI_TRUE : JNI_FALSE;
}

jboolean NativeAppProcessSelfExited(JNIEnv*, jclass, jint id) {
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return JNI_FALSE;
  std::lock_guard<std::mutex> lk(process->session.mu);
  return process->session.self_exited ? JNI_TRUE : JNI_FALSE;
}

jboolean NativeAppProcessRelaunchRequested(JNIEnv*, jclass, jint id) {
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return JNI_FALSE;
  std::lock_guard<std::mutex> lk(process->session.mu);
  return process->session.relaunch_requested ? JNI_TRUE : JNI_FALSE;
}

void NativeStopAppProcess(JNIEnv*, jclass, jint id) {
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return;
  __android_log_print(ANDROID_LOG_WARN, "NestVmHostStop", "NativeStopAppProcess id=%d tid=%d",
                      static_cast<int>(id), static_cast<int>(::gettid()));
  if (process->vm_state != nullptr) {
    nestvm::runtime::RequestGuestExecutionCancelForState(process->vm_state);
  }
  std::lock_guard<std::mutex> lk(process->session.mu);
  process->session.stop_requested = true;
}

// 多会话后台驻留：切走时协作挂起该会话 guest 线程（保留全部 VM/UI 状态），
// 切回时恢复执行；不停止进程、不销毁 AppProcess。
void NativeSuspendAppProcess(JNIEnv*, jclass, jint id) {
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  __android_log_print(ANDROID_LOG_INFO, "NestVmSwitch",
                      "suspend id=%d process=%d state=%d tid=%d", (int)id,
                      process != nullptr ? 1 : 0,
                      process != nullptr && process->vm_state != nullptr ? 1 : 0,
                      (int)::gettid());
  if (process == nullptr) return;
  {
    // 后台化的进程不再处于冷启动阶段，启动预览窗失效，避免下次启动
    // 其它应用时错误复用上一个应用的启动画面。
    std::lock_guard<std::mutex> lock(process->starting_window_mu);
    process->starting_window_valid = false;
    process->starting_window_bitmap.clear();
    process->starting_window_icon_bitmap.clear();
    process->starting_window_icon_background.clear();
    process->starting_window_icon_foreground.clear();
  }
  if (process->vm_state == nullptr) return;
  auto* state = static_cast<nestvm::runtime::VMState*>(process->vm_state);
  nestvm::runtime::GuestSessionSuspend(state);
  if (state != nullptr && state->native_address_space != nullptr) {
    // 给仍在 JIT 块边界的线程一个极短退出窗口；块本身都是微秒级，随后该
    // 会话没有线程停留在生成代码里，可以安全回收其全部共享块与代码页。
    ::usleep(20000);
    auto* space = static_cast<nestvm::nativevm::GuestAddressSpace*>(
        state->native_address_space);
    space->InvalidateAllCode();
    nestvm::nativevm::RetireSharedNativeBlocksForAddressSpace(
        reinterpret_cast<uintptr_t>(space));
  }
}

void NativeResumeAppProcess(JNIEnv*, jclass, jint id) {
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  __android_log_print(ANDROID_LOG_INFO, "NestVmSwitch",
                      "resume id=%d process=%d state=%d tid=%d", (int)id,
                      process != nullptr ? 1 : 0,
                      process != nullptr && process->vm_state != nullptr ? 1 : 0,
                      (int)::gettid());
  if (process == nullptr || process->vm_state == nullptr) return;
  nestvm::runtime::GuestSessionResume(
      static_cast<nestvm::runtime::VMState*>(process->vm_state));
}

void NativeReleaseAppProcess(JNIEnv* env, jclass, jint id) {
  nestvm::runtime::ApplyPendingContextPermissionRevocations();
  nestvm::session::AppProcessManager::Instance().Release(id);
}

// 切换面板运行统计：[0]=ok, [1]=堆已用字节, [2]=堆上限字节,
// [3]=CPU 占用（0.1% 单位，例如 15 表示 1.5%）。CPU 由该 AppProcess 的
// guest OS 线程 CPU 时间（/proc/self/task/<tid>/stat utime+stime）差值采样。
jlongArray NativeGetAppProcessStats(JNIEnv* env, jclass, jint id) {
  uint64_t heap_used = 0;
  uint64_t heap_capacity = 0;
  int32_t cpu_deci_percent = 0;
  const bool ok = nestvm::session::AppProcessManager::Instance().QueryMetrics(
      id, &heap_used, &heap_capacity, &cpu_deci_percent);
  jlong values[4] = {
      ok ? 1 : 0,
      static_cast<jlong>(heap_used),
      static_cast<jlong>(heap_capacity),
      static_cast<jlong>(cpu_deci_percent),
  };
  jlongArray array = env->functions->NewLongArray(env, 4);
  if (array == nullptr) return nullptr;
  env->functions->SetLongArrayRegion(env, array, 0, 4, values);
  return array;
}

void NativeRequestAppProcessSnapshot(JNIEnv*, jclass, jint id) {
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return;
  std::lock_guard<std::mutex> lk(process->session.mu);
  // 切回该会话/窗口尺寸变化：丢弃队列里属于其他进程基线或旧尺寸的残留 patch，
  // 由 reset_ui 重新导出全量 Scene；否则宿主在 reset 帧到达前会先应用旧 patch。
  process->session.frames.clear();
  process->session.reset_ui_requested = true;
}

void NativeSetAppProcessWindowSize(JNIEnv*, jclass, jint id, jint width, jint height) {
  int32_t w = nestvm::session::ClampWindowWidth(width);
  int32_t h = nestvm::session::ClampWindowHeight(height);
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return;
  nestvm::session::AppProcessManager::Instance().SetWindowSize(id, w, h);
  std::lock_guard<std::mutex> lk(process->session.mu);
  // 启动期也可能发生尺寸校正：即使会话尚未激活，也保留待处理尺寸，
  // 由常驻会话循环在接管后立即重排，避免 guest 停在旧视口尺寸。
  process->session.pending_window_width = w;
  process->session.pending_window_height = h;
}

// 设备 TLS 桥接自检：引导 runtime.dex 后调用 guest TlsSelfTest.run(host,port)。
// 覆盖 OkHttp 同款链路（TrustManagerFactory -> SSLContext -> createSocket(wrap)
// -> 宿主 TlsBridge.java -> 真实 TLS）。返回 "OK ..."/"FAIL ..." 诊断串。
jstring NativeRunTlsSelfTest(JNIEnv* env, jclass, jstring runtime_dex_path, jstring host_str) {
  using nestvm::runtime::Value;
  using nestvm::runtime::VClass;
  using nestvm::runtime::VMethod;
  using nestvm::runtime::VString;
  using nestvm::runtime::VMState;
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
    nestvm::mem::Heap heap;
    nestvm::runtime::InternTable intern;
    nestvm::runtime::ClassLinker linker(&heap, &intern);
    nestvm::runtime::RegisterBuiltins(&linker);
    nestvm::runtime::RegisterFrameworkBuiltins(&linker);
    std::string err;
    auto session = nestvm::apk::Session::Open(dex_path, &err);
    if (session == nullptr) {
      result = "FAIL open runtime.dex: " + err;
      break;
    }
    std::vector<std::unique_ptr<nestvm::dex::DexFile>> dex_files;
    bool dex_ok = true;
    for (const auto& blob : session->dex_blobs()) {
      auto dex = nestvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &err);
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
    nestvm::gc::GcAttach(state);
    nestvm::runtime::EnsureOomReserve(state);
    nestvm::runtime::SetGuestRunBudgetMs(120000);
    std::string guest_result;
    bool invoked = nestvm::runtime::RunGuestMain(state, [&](VMState& s) -> bool {
      VClass* k = linker.FindClass("Lcom/nestvm/runtime/TlsSelfTest;");
      if (k == nullptr) {
        guest_result = "FAIL TlsSelfTest class not found";
        return true;
      }
      if (!linker.InitializeClass(k, &s)) {
        guest_result = "FAIL TlsSelfTest clinit: " +
                       nestvm::diagnostics::DescribeGuestException(s.pending_exception);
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
      args[0].ref = reinterpret_cast<nestvm::runtime::ObjHeader*>(
          linker.AllocString(std::u16string(host, host + std::strlen(host))));
      args[1].i = 443;
      Value out{};
      if (!InvokeMethod(s, run, args, 2, &out) || out.ref == nullptr) {
        guest_result = "FAIL TlsSelfTest.run threw: " +
                       nestvm::diagnostics::DescribeGuestException(s.pending_exception);
        s.ClearException();
        return true;
      }
      guest_result = static_cast<VString*>(out.ref)->ToModifiedUtf8();
      return true;
    });
    if (!invoked && guest_result.empty()) {
      guest_result = std::string("FAIL guest run: ") +
                     nestvm::runtime::GuestRunFailureReason();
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

extern "C" jstring Java_com_nestvm_host_NativeBridge_nativeSocketDiag(JNIEnv*, jclass, jint);

const JNINativeMethod kMethods[] = {
    {"nativeVmVersion", "()Ljava/lang/String;",
     reinterpret_cast<void*>(nestvm::contract::NativeVmVersion)},
    {"nativeSocketDiag", "(I)Ljava/lang/String;",
     reinterpret_cast<void*>(Java_com_nestvm_host_NativeBridge_nativeSocketDiag)},
    {"nativeGetRunProgress", "()Ljava/lang/String;",
     reinterpret_cast<void*>(nestvm::contract::NativeGetRunProgress)},
    {"nativeClearRunProgress", "()V",
     reinterpret_cast<void*>(nestvm::contract::NativeClearRunProgress)},
    {"nativeSetHostValues", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(nestvm::contract::NativeSetHostValues)},
    {"nativeCreateAppProcess",
     "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)I",
     reinterpret_cast<void*>(NativeCreateAppProcess)},
    {"nativeSetPendingLaunchIntent",
     "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
     "Ljava/lang/String;)V",
     reinterpret_cast<void*>(NativeSetPendingLaunchIntent)},
    {"nativeRunAppProcess",
     "(ILjava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunAppProcess)},
    {"nativeSetActiveAppProcess", "(I)V",
     reinterpret_cast<void*>(NativeSetActiveAppProcess)},
    {"nativeAppProcessIsRunning", "(I)Z",
     reinterpret_cast<void*>(NativeAppProcessIsRunning)},
    {"nativeAppProcessSelfExited", "(I)Z",
     reinterpret_cast<void*>(NativeAppProcessSelfExited)},
    {"nativeAppProcessRelaunchRequested", "(I)Z",
     reinterpret_cast<void*>(NativeAppProcessRelaunchRequested)},
    {"nativeStopAppProcess", "(I)V", reinterpret_cast<void*>(NativeStopAppProcess)},
    {"nativeSuspendAppProcess", "(I)V", reinterpret_cast<void*>(NativeSuspendAppProcess)},
    {"nativeResumeAppProcess", "(I)V", reinterpret_cast<void*>(NativeResumeAppProcess)},
    {"nativeReleaseAppProcess", "(I)V",
     reinterpret_cast<void*>(NativeReleaseAppProcess)},
    {"nativeRequestAppProcessSnapshot", "(I)V",
     reinterpret_cast<void*>(NativeRequestAppProcessSnapshot)},
    {"nativeGetAppProcessStats", "(I)[J",
     reinterpret_cast<void*>(NativeGetAppProcessStats)},
    {"nativeSetAppProcessWindowSize", "(III)V",
     reinterpret_cast<void*>(NativeSetAppProcessWindowSize)},
    {"nativePollAppProcessFrames", "(I)[B",
     reinterpret_cast<void*>(nestvm::contract::NativePollAppProcessFrames)},
    {"nativeSessionPollFrames", "()[B",
     reinterpret_cast<void*>(nestvm::contract::NativeSessionPollFrames)},
    {"nativeFontNextRequest", "()J",
     reinterpret_cast<void*>(nestvm::contract::NativeFontNextRequest)},
    {"nativeFontOp", "(J)I",
     reinterpret_cast<void*>(nestvm::contract::NativeFontOp)},
    {"nativeFontStyle", "(J)I",
     reinterpret_cast<void*>(nestvm::contract::NativeFontStyle)},
    {"nativeFontSize", "(J)F",
     reinterpret_cast<void*>(nestvm::contract::NativeFontSize)},
    {"nativeFontBase", "(J)J",
     reinterpret_cast<void*>(nestvm::contract::NativeFontBase)},
    {"nativeFontString", "(J)Ljava/lang/String;",
     reinterpret_cast<void*>(nestvm::contract::NativeFontString)},
    {"nativeFontText", "(J)Ljava/lang/String;",
     reinterpret_cast<void*>(nestvm::contract::NativeFontText)},
    {"nativeFontComplete", "(JJF[IZ)V",
     reinterpret_cast<void*>(nestvm::contract::NativeFontComplete)},
    {"nativeFontCompleteText", "(JJLjava/lang/String;)V",
     reinterpret_cast<void*>(nestvm::contract::NativeFontCompleteText)},
    {"nativeFontColor", "(J)I",
     reinterpret_cast<void*>(nestvm::contract::NativeFontColor)},
    {"nativeFontAlign", "(J)I",
     reinterpret_cast<void*>(nestvm::contract::NativeFontAlign)},
    {"nativeFontX", "(J)F",
     reinterpret_cast<void*>(nestvm::contract::NativeFontX)},
    {"nativeFontY", "(J)F",
     reinterpret_cast<void*>(nestvm::contract::NativeFontY)},
    {"nativeFontWidth", "(J)I",
     reinterpret_cast<void*>(nestvm::contract::NativeFontWidth)},
    {"nativeFontHeight", "(J)I",
     reinterpret_cast<void*>(nestvm::contract::NativeFontHeight)},
    {"nativeFontScaleX", "(J)F",
     reinterpret_cast<void*>(nestvm::contract::NativeFontScaleX)},
    {"nativeFontCompletePixels", "(J[III)V",
     reinterpret_cast<void*>(nestvm::contract::NativeFontCompletePixels)},
    {"nativeSkiaPathNextRequest", "()J",
     reinterpret_cast<void*>(nestvm::contract::NativeSkiaPathNextRequest)},
    {"nativeSkiaPathRequest", "(J)[B",
     reinterpret_cast<void*>(nestvm::contract::NativeSkiaPathRequest)},
    {"nativeSkiaPathComplete", "(J[B)V",
     reinterpret_cast<void*>(nestvm::contract::NativeSkiaPathComplete)},
    {"nativeGetStartingWindow", "()[B",
     reinterpret_cast<void*>(nestvm::contract::NativeGetStartingWindow)},
    {"nativeSessionStop", "()V",
     reinterpret_cast<void*>(nestvm::contract::NativeSessionStop)},
    {"nativeSessionIsRunning", "()Z",
     reinterpret_cast<void*>(nestvm::contract::NativeSessionIsRunning)},
    {"nativeSetGuestTrace", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(nestvm::contract::NativeSetGuestTrace)},
    {"nativeSetGuestWindowSize", "(II)V",
     reinterpret_cast<void*>(nestvm::contract::NativeSetGuestWindowSize)},
    {"nativeTlsTake", "()[B",
     reinterpret_cast<void*>(nestvm::contract::NativeTlsTake)},
    {"nativeTlsReply", "(JIJ[B)V",
     reinterpret_cast<void*>(nestvm::contract::NativeTlsReply)},
    {"nativeTlsReplySlice", "(JIJ[BII)V",
     reinterpret_cast<void*>(nestvm::contract::NativeTlsReplySlice)},
    {"nativeSensorSetList", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(nestvm::contract::NativeSensorSetList)},
    {"nativeSensorPush", "(I[FJ)V",
     reinterpret_cast<void*>(nestvm::contract::NativeSensorPush)},
    {"nativeNotificationTake", "()[B",
     reinterpret_cast<void*>(nestvm::contract::NativeNotificationTake)},
    {"nativeToastTake", "()[B",
     reinterpret_cast<void*>(nestvm::contract::NativeToastTake)},
    {"nativeUiTake", "()[B",
     reinterpret_cast<void*>(nestvm::contract::NativeUiTake)},
    {"nativeUiApplied", "(IZ)V",
     reinterpret_cast<void*>(nestvm::contract::NativeUiApplied)},
    {"nativeDispatchTouch", "(IIJJ[F[F[IIII)V",
     reinterpret_cast<void*>(nestvm::contract::NativeDispatchTouch)},
    {"nativeTakeOverscroll", "()[I",
     reinterpret_cast<void*>(nestvm::contract::NativeTakeOverscroll)},
    {"nativeDispatchKeyEvent", "(IIIJJIIIII)V",
     reinterpret_cast<void*>(nestvm::contract::NativeDispatchKeyEvent)},
    {"nativeDispatchGenericMotion", "(IJJ[FIII)V",
     reinterpret_cast<void*>(nestvm::contract::NativeDispatchGenericMotion)},
    {"nativeDispatchWebViewEvent",
     "(IILjava/lang/String;Ljava/lang/String;Ljava/lang/String;I)V",
     reinterpret_cast<void*>(nestvm::contract::NativeDispatchWebViewEvent)},
    {"nativeDispatchImeText", "(ILjava/lang/String;III)V",
     reinterpret_cast<void*>(nestvm::contract::NativeDispatchImeText)},
    {"nativeDispatchImeAction", "(II)V",
     reinterpret_cast<void*>(nestvm::contract::NativeDispatchImeAction)},
    {"nativeRequestUiSnapshot", "()V",
     reinterpret_cast<void*>(nestvm::contract::NativeRequestUiSnapshot)},
    {"nativeBeginFrame", "(IJ)V",
     reinterpret_cast<void*>(nestvm::contract::NativeBeginFrame)},
    {"nativePopupTake", "()[B",
     reinterpret_cast<void*>(nestvm::contract::NativePopupTake)},
    {"nativeSqliteTake", "()[B",
     reinterpret_cast<void*>(nestvm::contract::NativeSqliteTake)},
    {"nativeSqliteComplete", "(J[B)V",
     reinterpret_cast<void*>(nestvm::contract::NativeSqliteComplete)},
    {"nativeRunTlsSelfTest", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunTlsSelfTest)},
    {"nativeRunExam", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(nestvm::contract::NativeRunExam)},
};

}  // namespace

namespace nestvm::runtime {

// ---- VmHostView 通道：lib View -> 宿主真 View ----
//
// 语义分工与旧实现一致：类、字段、公开语义都留在 guest 的 View/TextView；
// 这里只承载“必须存在一个真实宿主控件”的那部分（创建 / 设文本 / 读文本 / 释放）。

bool HostBridgeCreateView(const std::string& class_name, int64_t* handle,
                          std::string* error) {
  if (handle == nullptr) return false;
  *handle = 0;
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) {
    *error = "HostUiBridge class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "createView", "(Ljava/lang/String;)J");
  jstring name = env->functions->NewStringUTF(env, class_name.c_str());
  if (method == nullptr || name == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.createView unavailable";
    return false;
  }
  jlong value = env->functions->CallStaticLongMethod(env, klass, method, name);
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
#if defined(__ANDROID__)
    static int s_create_view_diag = 0;
    if (s_create_view_diag < 3) {
      s_create_view_diag++;
      __android_log_print(ANDROID_LOG_INFO, "NestVmHostView",
                          "createView(%s) threw:", class_name.c_str());
      env->functions->ExceptionDescribe(env);
    }
#endif
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.createView threw";
    return false;
  }
  *handle = static_cast<int64_t>(value);
  return true;
}

bool HostBridgeSetText(int64_t handle, const std::string& text,
                       std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) {
    *error = "HostUiBridge class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "setText", "(JLjava/lang/String;)V");
  jstring value = env->functions->NewStringUTF(env, text.c_str());
  if (method == nullptr || value == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.setText unavailable";
    return false;
  }
  env->functions->CallStaticVoidMethod(env, klass, method,
                                       static_cast<jlong>(handle), value);
  env->functions->DeleteLocalRef(env, value);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.setText threw";
    return false;
  }
  return true;
}

bool HostBridgeGetText(int64_t handle, std::string* value, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) {
    *error = "HostUiBridge class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "getText", "(J)Ljava/lang/String;");
  if (method == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.getText unavailable";
    return false;
  }
  jstring result = static_cast<jstring>(env->functions->CallStaticObjectMethod(
      env, klass, method, static_cast<jlong>(handle)));
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.getText threw";
    return false;
  }
  if (result == nullptr) {
    value->clear();
    return true;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars != nullptr) {
    *value = chars;
    env->functions->ReleaseStringUTFChars(env, result, chars);
  }
  env->functions->DeleteLocalRef(env, result);
  return true;
}

void HostBridgeReleaseView(int64_t handle) {
  HostJavaEnv host;
  if (!host.Open()) return;
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) return;
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "releaseButton", "(J)V");
  if (method != nullptr) {
    env->functions->CallStaticVoidMethod(env, klass, method,
                                         static_cast<jlong>(handle));
  }
  if (env->functions->ExceptionCheck(env)) env->functions->ExceptionClear(env);
  env->functions->DeleteLocalRef(env, klass);
}

Value HostIdentityPackageName(
    VMState& state, VObject*, const Value*, size_t, bool* ok) {
  std::string name = state.guest.services.current_process_name;
  if (name.empty()) name = nestvm::session::CurrentGuestPackageName();
  Value result{};
  result.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(name.begin(), name.end())));
  *ok = result.ref != nullptr;
  return result;
}

Value WebViewDispatchJsResult(
    VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 3 || args == nullptr) return {};
  const int32_t token = args[0].i;
  const int32_t action = args[1].i;
  std::string value;
  if (args[2].ref != nullptr) {
    value = static_cast<nestvm::runtime::VString*>(args[2].ref)->ToModifiedUtf8();
  }
  std::string escaped;
  escaped.reserve(value.size());
  for (char ch : value) {
    if (ch == '%') escaped += "%25";
    else if (ch == '\n') escaped += "%0A";
    else if (ch == '\r') escaped += "%0D";
    else escaped.push_back(ch);
  }
  std::string encoded = "i:" + std::to_string(token) + "\ni:" +
                        std::to_string(action) + "\ns:" + escaped;
  std::string result, error;
  if (!HostInvokeStaticObject(
          "com.nestvm.host.scene.WebViewDialogBridge", "resolveJsResult",
          "(IILjava/lang/String;)V", encoded, &result, &error)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmWebView",
                        "dispatchJsResult failed token=%d action=%d: %s",
                        token, action, error.c_str());
#endif
  }
  return {};
}

Value HostServicesWindowManager(
    VMState& state, VObject*, const Value*, size_t, bool* ok) {
  std::string encoded;
  std::string error;
  if (!HostInvokeStaticObject(
          "com.nestvm.host.platform.HostUiBridge",
          "getHostWindowManager",
          "()Landroid/view/WindowManager;", "", &encoded, &error)) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", error);
    *ok = false;
    return {};
  }
  Value result{};
  if (!DecodeBridgeResult(
          state, "Landroid/view/WindowManager;", encoded, &result)) {
    state.ThrowNew(
        "Ljava/lang/IllegalStateException;",
        "cannot decode host WindowManager");
    *ok = false;
    return {};
  }
  *ok = true;
  return result;
}

Value HostServicesAudioManager(
    VMState& state, VObject*, const Value*, size_t, bool* ok) {
  std::string encoded;
  std::string error;
  if (!HostInvokeStaticObject(
          "com.nestvm.host.platform.HostUiBridge",
          "getHostAudioManager",
          "()Landroid/media/AudioManager;", "", &encoded, &error)) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", error);
    *ok = false;
    return {};
  }
  Value result{};
  if (!DecodeBridgeResult(
          state, "Landroid/media/AudioManager;", encoded, &result)) {
    state.ThrowNew(
        "Ljava/lang/IllegalStateException;",
        "cannot decode host AudioManager");
    *ok = false;
    return {};
  }
  *ok = true;
  return result;
}

void SyncHostViewId(VObject* view, int32_t id) {
  const int64_t handle = GetHostObjectHandle(view);
  if (handle == 0) return;
  std::string error;
  RunOnHostThread([&] {
    return HostSetViewId(handle, id, &error);
  });
}

std::string ResolveHostXmlViewTag(const std::string& tag) {
  // XML inflation resolves the same custom View tags repeatedly (for every
  // section and every app launch). Host class loading must stay off the guest
  // carrier thread, so cache successful descriptors to avoid repeated worker
  // round trips and Class.forName scans.
  static std::mutex cache_mutex;
  static std::unordered_map<std::string, std::string> cache;
  {
    std::lock_guard<std::mutex> lock(cache_mutex);
    auto cached = cache.find(tag);
    if (cached != cache.end()) return cached->second;
  }
  std::string descriptor;
  std::string error;
  if (!HostResolveViewTagDescriptor(tag, &descriptor, &error)) {
#if defined(__ANDROID__)
    NESTVM_VERBOSE_LOGI("NestVmInflate",
                        "host xml tag resolve failed %s: %s",
                        tag.c_str(), error.c_str());
#endif
    return "";
  }
  {
    std::lock_guard<std::mutex> lock(cache_mutex);
    cache.emplace(tag, descriptor);
  }
  return descriptor;
}

void SyncHostViewMeasure(VObject* view, int32_t width_spec,
                         int32_t height_spec) {
  if (view == nullptr || view->klass == nullptr) return;
  const int64_t handle = GetHostObjectHandle(view);
  if (handle == 0) return;
  std::string encoded;
  std::string error;
  const std::string measure_args = "i:" + std::to_string(width_spec) + "\n" +
                                   "i:" + std::to_string(height_spec);
  if (!HostInvokeObject(
          handle, "android.view.View", "measure", "(II)V",
          measure_args, &encoded, &error)) {
    return;
  }
  std::string width_result;
  std::string height_result;
  if (!HostInvokeObject(
          handle, "android.view.View", "getMeasuredWidth", "()I",
          "", &width_result, &error) ||
      !HostInvokeObject(
          handle, "android.view.View", "getMeasuredHeight", "()I",
          "", &height_result, &error)) {
    return;
  }
  int measured_width = 0;
  int measured_height = 0;
  if (std::sscanf(width_result.c_str(), "i:%d", &measured_width) != 1 ||
      std::sscanf(height_result.c_str(), "i:%d", &measured_height) != 1) {
    return;
  }
  for (VClass* cursor = view->klass; cursor != nullptr;
       cursor = cursor->super_class) {
    for (auto& field : cursor->instance_fields) {
      if (field.type_descriptor != "I") continue;
      if (field.name == "mMeasuredWidth") {
        std::memcpy(view->field_data() + field.offset, &measured_width,
                    sizeof(measured_width));
      } else if (field.name == "mMeasuredHeight") {
        std::memcpy(view->field_data() + field.offset, &measured_height,
                    sizeof(measured_height));
      }
    }
  }
}

void SyncHostText(VObject* view, const std::string& text) {
  const int64_t handle = GetHostObjectHandle(view);
  if (handle == 0) return;
  std::string ignored;
  std::string error;
  std::string encoded = "s:" + text;
  RunOnHostThread([&] {
    return HostInvokeObjectOnHostThread(
        handle, "android.widget.TextView", "setText",
        "(Ljava/lang/CharSequence;)V", encoded, &ignored, &error);
  });
}

void SyncHostViewStyle(VObject* view, const char* owner, const char* method,
                       const char* descriptor, const std::string& encoded) {
  const int64_t handle = GetHostObjectHandle(view);
  if (handle == 0) return;
  std::string ignored;
  std::string error;
  RunOnHostThread([&] {
    return HostInvokeObjectOnHostThread(
        handle, owner, method, descriptor, encoded, &ignored, &error);
  });
}

void SyncHostTextColor(VObject* view, int32_t color) {
  SyncHostViewStyle(view, "android.widget.TextView", "setTextColor", "(I)V",
                    "i:" + std::to_string(color));
}

void SyncHostTextSize(VObject* view, float size) {
  // Guest inflater stores dimensions as pixels. The single-float host API
  // interprets its argument as sp, so pass COMPLEX_UNIT_PX explicitly.
  SyncHostViewStyle(view, "android.widget.TextView", "setTextSize", "(IF)V",
                    "i:0\nf:" + std::to_string(size));
}

void SyncHostTextStyle(VObject* view, int32_t style) {
  const int64_t handle = GetHostObjectHandle(view);
  if (handle == 0) return;
  std::string ignored;
  std::string error;
  const std::string encoded =
      "j:" + std::to_string(handle) + "\ni:" + std::to_string(style);
  RunOnHostThread([&] {
    return HostInvokeStaticObjectOnHostThread(
        "com.nestvm.host.platform.HostUiBridge", "setTextStyle", "(JI)V",
        encoded, &ignored, &error);
  });
}

void SyncHostGravity(VObject* view, int32_t gravity) {
  SyncHostViewStyle(view, "android.widget.TextView", "setGravity", "(I)V",
                    "i:" + std::to_string(gravity));
}

void SyncHostPadding(VObject* view, int32_t left, int32_t top, int32_t right,
                     int32_t bottom) {
  SyncHostViewStyle(
      view, "android.view.View", "setPadding", "(IIII)V",
      "i:" + std::to_string(left) + "\ni:" + std::to_string(top) +
          "\ni:" + std::to_string(right) + "\ni:" + std::to_string(bottom));
}

void HostReleaseGuestAgent(void* task) {
  (void)task;
}

void HostInterruptGuestAgent(void* task) {
  (void)task;
}

}  // namespace nestvm::runtime

// 按快照 handle.object_id 入队的点击（ui_bridge_jni.cc 调用）。object_id
// 是 guest View 身份，mId==0 的视图也能精确寻址。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueObjectClick(
    uint32_t object_id) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_object_click = object_id;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueFocus(
    uint32_t object_id, int32_t focused) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_focus_object = object_id;
  g_session_state.pending_focus_value = focused != 0 ? 1 : 0;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueAdapterClick(
    uint32_t object_id, int32_t position, int64_t row_id) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_adapter_object = object_id;
  g_session_state.pending_adapter_position = position;
  g_session_state.pending_adapter_id = row_id;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueAdapterSelection(
    uint32_t object_id, int32_t position) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_selection_object = object_id;
  g_session_state.pending_selection_position = position;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// 长按回灌入队（ui_bridge_jni.cc 调用）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueLongClick(
    uint32_t object_id) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_long_object = object_id;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// 文本输入回灌入队（宿主 EditText 键入 -> guest setText/TextWatcher）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueText(
    uint32_t object_id, const char* text, size_t len) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_text_object = object_id;
  if (text != nullptr && len > 0) {
    g_session_state.pending_text.assign(text, len);
  } else {
    g_session_state.pending_text.clear();
  }
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// SeekBar 拖拽回灌入队（phase：0 progress / 1 start / 2 stop）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueSeek(
    uint32_t object_id, int32_t progress, int32_t phase) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_seek_object = object_id;
  g_session_state.pending_seek_progress = progress;
  g_session_state.pending_seek_phase = phase;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// RatingBar 拖星回灌入队（milliRating = rating * 1000）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueRating(
    uint32_t object_id, int32_t milli_rating) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_rating_object = object_id;
  g_session_state.pending_rating_milli = milli_rating;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// Scrollable 语义回灌入队：宿主本地 viewport 手势/fling 结束后，把最终
// scrollTo(x,y) 写回 guest View（view.scrollOffset 的语义 owner）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueScroll(
    uint32_t object_id, int32_t x, int32_t y) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_scroll_object = object_id;
  g_session_state.pending_scroll_x = x;
  g_session_state.pending_scroll_y = y;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// DrawerLayout 开合回灌入队（open：1 开 / 0 合）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueDrawer(
    uint32_t object_id, int32_t open) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_drawer_object = object_id;
  g_session_state.pending_drawer_open = open;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// Toolbar 菜单项点击回灌入队（index = 菜单项序号）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueMenuClick(
    uint32_t object_id, int32_t index) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_menu_object = object_id;
  g_session_state.pending_menu_index = index;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// DatePicker/TimePicker 字段回灌入队（a,b,c = 年月日 / 时分）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueueFields(
    uint32_t object_id, int32_t a, int32_t b, int32_t c) {
  if (object_id == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_fields_object = object_id;
  g_session_state.pending_fields_a = a;
  g_session_state.pending_fields_b = b;
  g_session_state.pending_fields_c = c;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

// 窗口类弹层回灌入队（kind：0 菜单项点击 / 1 外点关闭；token = 弹层身份）。
extern "C" __attribute__((visibility("default"))) bool NestVmSessionEnqueuePopupEvent(
    uint32_t token, int32_t kind, int32_t index) {
  if (token == 0) return false;
  void* waiter = nullptr;
  {
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_popup_token = token;
  g_session_state.pending_popup_kind = kind;
  g_session_state.pending_popup_index = index;
  waiter = g_session_state.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
  return true;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  nestvm::memory::ConfigureAllocatorForLowMemory();
  nestvm::diagnostics::InstallDeviceExamServices();
  nestvm::runtime::SetSessionProgressHooks(&nestvm::diagnostics::AppendProgress,
                                           &nestvm::diagnostics::ClearProgress);

  // 不安装 carrier 启动/退出钩子。guest 任务在 VM 自建的 fiber 栈上执行，
  // 该栈与 pthread 栈界无关：attach 后的宿主 Java 调用会经 ART 的 transition
  // 帧校验，实测在 fiber 栈上做 resolveViewTag -> Class.forName 直接
  // CheckJNI abort（jstring is an invalid JNI transition frame reference）。
  // 因此 guest 执行期不借宿主类壳，类供给由 lib/builtin 完成；
  // 宿主 JNI 只在确实位于 pthread 栈的宿主回调路径上使用。
  JNIEnv* env = nullptr;
  if (vm->functions->GetEnv(vm, reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
    return JNI_ERR;
  }
  jclass clazz = env->functions->FindClass(env, kClassName);
  if (clazz == nullptr) {
    return JNI_ERR;
  }
  jclass ui_bridge = env->functions->FindClass(
      env, "com/nestvm/host/platform/HostUiBridge");
  if (ui_bridge != nullptr) {
    g_host_bridge_class = static_cast<jclass>(
        env->functions->NewGlobalRef(env, ui_bridge));
    env->functions->DeleteLocalRef(env, ui_bridge);
  } else {
    env->functions->ExceptionClear(env);
  }
  jclass object_bridge = env->functions->FindClass(
      env, "com/nestvm/host/platform/HostObjectBridge");
  if (object_bridge == nullptr) return JNI_ERR;
  g_host_object_bridge_class = static_cast<jclass>(
      env->functions->NewGlobalRef(env, object_bridge));
  env->functions->DeleteLocalRef(env, object_bridge);
  if (g_host_object_bridge_class == nullptr) return JNI_ERR;
  jclass resolver = env->functions->FindClass(
      env, "com/nestvm/host/platform/HostClassResolver");
  if (resolver != nullptr) {
    g_host_class_resolver_class =
        static_cast<jclass>(env->functions->NewGlobalRef(env, resolver));
    env->functions->DeleteLocalRef(env, resolver);
  } else {
    env->functions->ExceptionClear(env);
  }
  if (env->functions->RegisterNatives(env, clazz, kMethods, std::size(kMethods)) != 0) {
    return JNI_ERR;
  }
  return JNI_VERSION_1_6;
}
