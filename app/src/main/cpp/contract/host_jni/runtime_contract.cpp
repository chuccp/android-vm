// JNI contract：libdexvm.so 对 App 唯一导出面（docs 01 章 §3）
//
// 注意：本 TU 用 "guest_jni/jni_env.h"（guest JNI 全面）替代系统 <jni.h>
// （jni_env.h 与 <jni.h> 同 TU 互斥）。ABI 面与真实 jni.h 完整布局兼容：
// 宿主 ART 传入的真实 JNIEnv*/JavaVM* 按 _JNIEnv/_JavaVM 首成员 functions
// 指针位型对接（tools/jni_full_tests.sh 槽位校验），故宿主 contract 面与
// guest JNI 面可在同一 TU 共存；C 调用风格 env->functions->X(env, ...)。
#include <dlfcn.h>
#include "core/diag_log.h"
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
#include "core/host_java.h"
#include "core/class_linker.h"
#include "core/framework_api/misc.h"
#include "core/framework_api/resource_args.h"
#include "core/framework_api/resources.h"
#include "core/framework_builtins.h"
#include "core/framework_dialog.h"
#include "core/gc.h"
#include "core/session_data.h"
#include "core/scope_state.h"
#include "core/thread_runtime.h"
#include "core/host_view_seams.h"
#include "contract/host_jni/host_event_bridge_jni.h"
#include "contract/host_jni/runtime_backend_jni.h"
#include "contract/host_jni/runtime_control_jni.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/notification_bridge.h"
#include "core/toast_bridge.h"
#include "core/ui_host_bridge.h"
#include "core/popup_bridge.h"
#include "core/sensor_bridge.h"
#include "dex/dex_file.h"
#include "diagnostics/device_exam/device_exam_api.h"
#include "diagnostics/progress_log.h"
#include "framework/lifecycle_driver.h"
#include "framework/render.h"
#include "guest_jni/jni_env.h"
#include "native_binding/native_manager.h"
#include "memory/heap.h"
#include "nativevm/a64_cpu.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"
#include "runtime_session/guest_window.h"
#include "runtime_session/guest_session.h"
#include "runtime_session/app_process_manager.h"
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
std::string g_host_view_class_map;
std::string g_current_guest_package;

struct BridgeClassMetadata {
  std::string super_descriptor;
  std::vector<std::string> interfaces;
  uint32_t access_flags = 0;
};

struct BridgeMethodMetadata {
  std::string owner_descriptor;
  std::string name;
  std::vector<std::string> parameters;
  std::string return_type;
  uint32_t modifiers = 0;
};

struct BridgeFieldMetadata {
  std::string owner_descriptor;
  std::string name;
  std::string type_descriptor;
  uint32_t modifiers = 0;
  // 静态常量值（反射 dump 的第五段）：i/j 为整型原值，f/d 为原始位型，
  // s 为转义后的字符串。has_value=false 表示未采集。
  bool has_value = false;
  int64_t value = 0;
  std::string string_value;
};

std::unordered_map<std::string, BridgeClassMetadata> g_bridge_classes;
std::unordered_map<std::string, std::vector<BridgeMethodMetadata*>>
    g_bridge_methods;
std::vector<std::unique_ptr<BridgeMethodMetadata>> g_bridge_method_storage;
std::unordered_map<std::string, std::vector<BridgeFieldMetadata*>>
    g_bridge_fields;
std::vector<std::unique_ptr<BridgeFieldMetadata>> g_bridge_field_storage;
std::unordered_map<uint64_t, dexvm::runtime::VObject*> g_guest_object_proxies;
std::unordered_map<dexvm::runtime::VObject*, int64_t> g_guest_host_views;
std::unordered_map<int64_t, dexvm::runtime::VObject*> g_host_handle_guest_objects;
std::mutex g_guest_host_views_mu;

jclass g_host_bridge_class = nullptr;
jclass g_host_object_bridge_class = nullptr;
// HostClassResolver 在 JNI_OnLoad（宿主调用线程、类加载器上下文正确）里解析并缓存：
// carrier 线程是 attach 出来的原生线程，在其上 FindClass 会走 ART 的
// ClassLinker::FindClass → ClassLoader.loadClass → VMClassLoader.findLoadedClass，
// 该路径出现过 CheckJNI “jstring is an invalid JNI transition frame reference” abort。
jclass g_host_class_resolver_class = nullptr;

std::string HostClassSourceSnapshot() {
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  return g_host_class_source;
}

std::string HostClassPrefixSnapshot() {
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  return g_host_class_prefix;
}

std::string HostViewClassMapSnapshot() {
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  return g_host_view_class_map;
}

// 当前是否在 guest task（fiber）栈上。fiber 栈是 VM 自己 mmap 的，与线程的
// pthread 栈无关；ART 的 art::Thread::Init 会用 pthread 栈界校验当前 SP，
// 在 fiber 栈上 AttachCurrentThread 会 CHECK 失败直接 abort。
bool OnGuestTaskStack() {
  // OS 线程模型：guest Java 线程就是宿主机 pthread，栈为真实线程栈，
  // ART AttachCurrentThread 的栈界校验成立；不再存在 VM mmap 的 fiber 栈。
  return false;
}

// carrier OS 线程在本线程 pthread 栈上一次性 attach（由 CarrierMain 回调）。
thread_local bool g_carrier_attached_by_vm = false;

// 重入护栏：ART 的 AttachCurrentThread 内部会再触发 carrier 启动回调，若不加
// 这个标志就会 AttachHostCarrierThread -> AttachCurrentThread -> 回调 -> ...
// 无限递归直到栈溢出（crash buffer 里同一 pc 连续数百帧即是此形态）。
thread_local bool g_carrier_attach_in_progress = false;

void AttachHostCarrierThread() {
  if (g_carrier_attached_by_vm || g_carrier_attach_in_progress) return;
  JavaVM* vm = reinterpret_cast<JavaVM*>(dexvm::runtime::HostJavaVM());
  if (vm == nullptr) return;
  JNIEnv* env = nullptr;
  if (vm->functions->GetEnv(vm, reinterpret_cast<void**>(&env), JNI_VERSION_1_6) ==
      JNI_OK) {
    return;  // 已是宿主 Java 线程（主 carrier 复用调用线程时）
  }
  g_carrier_attach_in_progress = true;
  const jint attached = vm->functions->AttachCurrentThread(vm, &env, nullptr);
  g_carrier_attach_in_progress = false;
  if (attached != JNI_OK) return;
  g_carrier_attached_by_vm = true;
}

void DetachHostCarrierThread() {
  if (!g_carrier_attached_by_vm) return;
  g_carrier_attached_by_vm = false;
  JavaVM* vm = reinterpret_cast<JavaVM*>(dexvm::runtime::HostJavaVM());
  if (vm != nullptr) vm->functions->DetachCurrentThread(vm);
}

struct HostJavaEnv {
  JavaVM* vm = nullptr;
  JNIEnv* env = nullptr;
  bool attached = false;

  bool Open() {
    vm = reinterpret_cast<JavaVM*>(dexvm::runtime::HostJavaVM());
    if (vm == nullptr) return false;
    JNIEnv* current = nullptr;
    if (vm->functions->GetEnv(
            vm, reinterpret_cast<void**>(&current), JNI_VERSION_1_6) == JNI_OK) {
      env = current;
      return env != nullptr;
    }
    if (OnGuestTaskStack()) {
      // carrier 已在 pthread 栈上 attach；走到这里说明该线程没有 attach 过，
      // 此时在 fiber 栈上 attach 会让 ART 的栈界校验 abort。按失败返回。
#if defined(__ANDROID__)
      static std::atomic<int> skipped{0};
      if (skipped.fetch_add(1, std::memory_order_relaxed) < 4) {
        __android_log_print(ANDROID_LOG_ERROR, "DexVmHostJava",
                            "skip AttachCurrentThread on guest fiber stack");
      }
#endif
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

  ~HostJavaEnv() {
    // 不 Detach：AOSP 语义里线程 attach 后随线程生命周期存在，不会按调用栈弹出。
    // 这里曾按作用域 detach，ART 随即释放该线程的 logger/TLS；之后同一线程再打
    // 日志就崩在 __android_log_logd_logger（tombstone: liblog -> libbase
    // SplitByLogdChunks -> art::InitLogging::LogdLoggerLocked）。线程是 VM carrier，
    // 由会话生命周期回收，保持 attach 即可。
    (void)attached;
  }
};

// JNI 本地帧作用域：本 VM 的 JNI 调用会嵌在宿主 native 的调用链里
// （例如 Looper 泵点回调 -> 类解析），宿主 Java 下行调用时 CheckJNI 会拿
// 当前 transition frame 校验我们造的 jstring。显式 PushLocalFrame 给这些
// 引用一个 ART 认可的帧，避免 "invalid JNI transition frame reference"。
// 宿主类解析重入护栏（进程级单飞）：宿主 describeScannedClasses/describeClassMethods
// 解析类时会经 VMClassLoader 回调我们的 FindClass，再进桥接解析元数据，形成
// describe -> loadClass -> FindClass -> describe 的无限递归（crash 里同址数百帧）。
// 关键是这个调用会被 RunOnHostThread 投递到宿主线程执行，thread_local 标志在嵌套
// 上下文里各自独立、拦不住，所以必须用进程级 in-flight 标志：同一时刻只放一个
// describe 进来，其余直接按“宿主不可用”失败返回，调用方回落 VM 侧默认语义。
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

// 宿主 UI 桥（HostUiBridge）：global ref 在 JNI_OnLoad 缓存，业务路径只取
// local ref，不做懒查（懒查会走 ART 的 ClassLoader.loadClass，在 carrier 线程上
// 触发过 "invalid JNI transition frame reference" abort）。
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

bool HostResolveScannedClasses(const std::string& class_names,
                               std::string* report, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostClassResolverClass(env, &klass)) {
    *error = "HostClassResolver class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "resolveScannedClasses",
      "(Ljava/lang/String;)Ljava/lang/String;");
  jstring input = env->functions->NewStringUTF(env, class_names.c_str());
  if (method == nullptr || input == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostClassResolver.resolveScannedClasses not found";
    return false;
  }
  jstring result = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(env, klass, method, input));
  env->functions->DeleteLocalRef(env, input);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostClassResolver.resolveScannedClasses threw";
    return false;
  }
  if (result == nullptr) {
    *error = "HostClassResolver.resolveScannedClasses returned null";
    return false;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, result);
    *error = "HostClassResolver result unreadable";
    return false;
  }
  *report = chars;
  env->functions->ReleaseStringUTFChars(env, result, chars);
  env->functions->DeleteLocalRef(env, result);
  return true;
}

// 前向声明：包装版本定义在 RunOnHostThread 之后（解析统一走独立线程）。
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

bool HostDescribeScannedClassesOnHostThread(const std::string& class_names,
                                           std::string* report, std::string* error) {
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
  // 类名 jstring 必须在 ART 认可的本地帧里：宿主 classloader 解析类时
  // （ClassLoader.loadClass -> VMClassLoader.findLoadedClass）CheckJNI 会
  // 用当前 transition frame 校验这个引用，缺帧即 abort。
  HostLocalFrameScope frame(env, 16);
  jclass klass = nullptr;
  if (!HostClassResolverClass(env, &klass)) {
    *error = "HostClassResolver class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "describeScannedClasses",
      "(Ljava/lang/String;)Ljava/lang/String;");
  jstring input = env->functions->NewStringUTF(env, class_names.c_str());
  if (method == nullptr || input == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostClassResolver.describeScannedClasses not found";
    return false;
  }
  jstring result = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(env, klass, method, input));
  env->functions->DeleteLocalRef(env, input);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostClassResolver.describeScannedClasses threw";
    return false;
  }
  if (result == nullptr) {
    *error = "HostClassResolver.describeScannedClasses returned null";
    return false;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, result);
    *error = "HostClassResolver metadata unreadable";
    return false;
  }
  *report = chars;
  env->functions->ReleaseStringUTFChars(env, result, chars);
  env->functions->DeleteLocalRef(env, result);
  return true;
}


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

bool HostDescribeClassMethods(const std::string& owner_name,
                              std::string* report, std::string* error) {
  return HostClassResolverStringCall(
      "describeClassMethods", owner_name, report, error);
}

bool HostDescribeClassFields(const std::string& owner_name,
                             std::string* report, std::string* error) {
  return HostClassResolverStringCall(
      "describeClassFields", owner_name, report, error);
}

bool HostDescribeScannedMethods(const std::string& references,
                                std::string* report, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostClassResolverClass(env, &klass)) {
    *error = "HostClassResolver class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "describeScannedMethods",
      "(Ljava/lang/String;)Ljava/lang/String;");
  jstring input = env->functions->NewStringUTF(env, references.c_str());
  if (method == nullptr || input == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostClassResolver.describeScannedMethods not found";
    return false;
  }
  jstring result = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(env, klass, method, input));
  env->functions->DeleteLocalRef(env, input);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostClassResolver.describeScannedMethods threw";
    return false;
  }
  if (result == nullptr) {
    *error = "HostClassResolver.describeScannedMethods returned null";
    return false;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, result);
    *error = "HostClassResolver method metadata unreadable";
    return false;
  }
  *report = chars;
  env->functions->ReleaseStringUTFChars(env, result, chars);
  env->functions->DeleteLocalRef(env, result);
  return true;
}

bool HostDescribeScannedFields(const std::string& references,
                               std::string* report, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostClassResolverClass(env, &klass)) {
    *error = "HostClassResolver class not found";
    return false;
  }
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "describeScannedFields",
      "(Ljava/lang/String;)Ljava/lang/String;");
  jstring input = env->functions->NewStringUTF(env, references.c_str());
  if (method == nullptr || input == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostClassResolver.describeScannedFields not found";
    return false;
  }
  jstring result = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(env, klass, method, input));
  env->functions->DeleteLocalRef(env, input);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostClassResolver.describeScannedFields threw";
    return false;
  }
  if (result == nullptr) {
    *error = "HostClassResolver.describeScannedFields returned null";
    return false;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, result);
    *error = "HostClassResolver field metadata unreadable";
    return false;
  }
  *report = chars;
  env->functions->ReleaseStringUTFChars(env, result, chars);
  env->functions->DeleteLocalRef(env, result);
  return true;
}

struct BridgeDemand {
  std::vector<std::string> classes;
  std::vector<std::string> method_references;
  std::vector<std::string> field_references;
  size_t methods = 0;
  size_t fields = 0;
};

std::string MethodReference(const dexvm::dex::DexFile& dex,
                            uint32_t method_idx) {
  const dexvm::dex::MethodId& method = dex.GetMethodId(method_idx);
  std::string out(dex.GetTypeDescriptor(method.class_idx));
  out.push_back('.');
  out += dex.GetString(method.name_idx);
  out.push_back('(');
  uint32_t count = dex.GetProtoParamCount(method.proto_idx);
  for (uint32_t i = 0; i < count; ++i) {
    out += dex.GetTypeDescriptor(
        dex.GetProtoParamTypeIdx(method.proto_idx, i));
  }
  out.push_back(')');
  const dexvm::dex::ProtoId& proto = dex.GetProto(method.proto_idx);
  out += dex.GetTypeDescriptor(proto.return_type_idx);
  return out;
}

std::string FieldReference(const dexvm::dex::DexFile& dex,
                           uint32_t field_idx) {
  const dexvm::dex::FieldId& field = dex.GetFieldId(field_idx);
  std::string out(dex.GetTypeDescriptor(field.class_idx));
  out.push_back('.');
  out += dex.GetString(field.name_idx);
  out.push_back(':');
  out += dex.GetTypeDescriptor(field.type_idx);
  return out;
}

bool IsBridgeTypeCandidate(std::string_view descriptor) {
  return descriptor.rfind("Landroid/", 0) == 0
      || descriptor.rfind("Ljava/", 0) == 0
      || descriptor.rfind("Ljavax/", 0) == 0
      || descriptor.rfind("Ljdk/", 0) == 0
      || descriptor.rfind("Lsun/", 0) == 0
      || descriptor.rfind("Ldalvik/", 0) == 0;
}

void CollectDefinedClasses(const char* apk_path,
                           std::unordered_set<std::string>* defined) {
  std::string local_error;
  auto session = dexvm::apk::Session::Open(apk_path, &local_error);
  if (session == nullptr) return;
  std::vector<std::unique_ptr<dexvm::dex::DexFile>> owned;
  for (const auto& blob : session->dex_blobs()) {
    auto dex = dexvm::dex::DexFile::Open(
        blob.bytes.data(), blob.bytes.size(), &local_error);
    if (dex == nullptr) continue;
    for (uint32_t i = 0; i < dex->NumClassDefs(); ++i) {
      defined->insert(std::string(
          dex->GetTypeDescriptor(dex->GetClassDef(i).class_idx)));
    }
    owned.push_back(std::move(dex));
  }
}

bool ScanBridgeDemand(const char* apk_path, const char* base_path,
                      BridgeDemand* demand, std::string* error) {
  std::string local_error;
  auto session = dexvm::apk::Session::Open(apk_path, &local_error);
  if (session == nullptr) {
    *error = "open target APK: " + local_error;
    return false;
  }
  std::unordered_set<std::string> classes;
  std::unordered_set<std::string> methods;
  std::unordered_set<std::string> fields;
  std::unordered_set<std::string> defined;
  std::vector<std::unique_ptr<dexvm::dex::DexFile>> owned;
  for (const auto& blob : session->dex_blobs()) {
    auto dex = dexvm::dex::DexFile::Open(
        blob.bytes.data(), blob.bytes.size(), &local_error);
    if (dex == nullptr) continue;
    for (uint32_t i = 0; i < dex->NumClassDefs(); ++i) {
      defined.insert(std::string(
          dex->GetTypeDescriptor(dex->GetClassDef(i).class_idx)));
    }
    owned.push_back(std::move(dex));
  }
  if (base_path != nullptr && base_path[0] != '\0') {
    CollectDefinedClasses(base_path, &defined);
  }
  for (auto& dex : owned) {
    for (uint32_t i = 0; i < dex->NumTypeIds(); ++i) {
      std::string descriptor(dex->GetTypeDescriptor(i));
      if (IsBridgeTypeCandidate(descriptor)
          && defined.find(descriptor) == defined.end()
          && descriptor.size() > 2
          && descriptor.back() == ';') {
        classes.insert(descriptor.substr(1, descriptor.size() - 2));
      }
    }
    for (uint32_t i = 0; i < dex->NumMethodIds(); ++i) {
      const dexvm::dex::MethodId& method = dex->GetMethodId(i);
      std::string_view owner = dex->GetTypeDescriptor(method.class_idx);
      if (IsBridgeTypeCandidate(owner)
          && defined.find(std::string(owner)) == defined.end()) {
        methods.insert(MethodReference(*dex, i));
      }
    }
    for (uint32_t i = 0; i < dex->NumFieldIds(); ++i) {
      const dexvm::dex::FieldId& field = dex->GetFieldId(i);
      std::string_view owner = dex->GetTypeDescriptor(field.class_idx);
      if (IsBridgeTypeCandidate(owner)
          && defined.find(std::string(owner)) == defined.end()) {
        fields.insert(FieldReference(*dex, i));
      }
    }
  }
  const char* required[] = {
      "android/app/ActivityThread",
      "android/app/Instrumentation",
      "android/content/ContextWrapper",
  };
  for (const char* name : required) {
    std::string descriptor = std::string("L") + name + ";";
    if (defined.find(descriptor) == defined.end()) classes.insert(name);
  }
  demand->classes.assign(classes.begin(), classes.end());
  for (auto& name : demand->classes) {
    std::replace(name.begin(), name.end(), '/', '.');
  }
  std::sort(demand->classes.begin(), demand->classes.end());
  demand->methods = methods.size();
  demand->fields = fields.size();
  demand->method_references.assign(methods.begin(), methods.end());
  demand->field_references.assign(fields.begin(), fields.end());
  std::sort(demand->method_references.begin(),
            demand->method_references.end());
  std::sort(demand->field_references.begin(),
            demand->field_references.end());
  return true;
}

void ParseBridgeClassMetadata(const std::string& encoded, bool replace = true) {
  std::unordered_map<std::string, BridgeClassMetadata> parsed;
  size_t line_start = 0;
  while (line_start < encoded.size()) {
    size_t line_end = encoded.find('\n', line_start);
    if (line_end == std::string::npos) line_end = encoded.size();
    std::string line = encoded.substr(line_start, line_end - line_start);
    line_start = line_end + 1;
    size_t p1 = line.find('|');
    if (p1 == std::string::npos) continue;
    size_t p2 = line.find('|', p1 + 1);
    if (p2 == std::string::npos) continue;
    size_t p3 = line.find('|', p2 + 1);
    if (p3 == std::string::npos) continue;
    std::string descriptor = line.substr(0, p1);
    BridgeClassMetadata metadata;
    metadata.super_descriptor = line.substr(p1 + 1, p2 - p1 - 1);
    std::string interfaces = line.substr(p2 + 1, p3 - p2 - 1);
    size_t start = 0;
    while (!interfaces.empty() && start < interfaces.size()) {
      size_t comma = interfaces.find(',', start);
      if (comma == std::string::npos) comma = interfaces.size();
      metadata.interfaces.push_back(interfaces.substr(start, comma - start));
      start = comma + 1;
    }
    const std::string flags = line.substr(p3 + 1);
    char* flags_end = nullptr;
    unsigned long parsed_flags =
        std::strtoul(flags.c_str(), &flags_end, 10);
    metadata.access_flags =
        flags_end != flags.c_str() ? static_cast<uint32_t>(parsed_flags) : 1u;
    if (!descriptor.empty()) parsed[descriptor] = std::move(metadata);
  }
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  if (replace) {
    g_bridge_classes = std::move(parsed);
  } else {
    for (auto& [descriptor, metadata] : parsed) {
      g_bridge_classes[descriptor] = std::move(metadata);
    }
  }
}

std::vector<std::string> ParseParameterDescriptors(const std::string& encoded) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < encoded.size()) {
    size_t start = i;
    while (i < encoded.size() && encoded[i] == '[') ++i;
    if (i >= encoded.size()) break;
    if (encoded[i] == 'L') {
      size_t end = encoded.find(';', i);
      if (end == std::string::npos) break;
      i = end + 1;
    } else {
      ++i;
    }
    out.push_back(encoded.substr(start, i - start));
  }
  return out;
}

void ParseBridgeMethodMetadata(const std::string& encoded, bool replace = true) {
  auto storage = std::make_unique<
      std::vector<std::unique_ptr<BridgeMethodMetadata>>>();
  std::unordered_map<std::string, std::vector<BridgeMethodMetadata*>> parsed;
  size_t line_start = 0;
  while (line_start < encoded.size()) {
    size_t line_end = encoded.find('\n', line_start);
    if (line_end == std::string::npos) line_end = encoded.size();
    std::string line = encoded.substr(line_start, line_end - line_start);
    line_start = line_end + 1;
    size_t p1 = line.find('|');
    size_t p2 = p1 == std::string::npos ? p1 : line.find('|', p1 + 1);
    size_t p3 = p2 == std::string::npos ? p2 : line.find('|', p2 + 1);
    size_t p4 = p3 == std::string::npos ? p3 : line.find('|', p3 + 1);
    if (p4 == std::string::npos) continue;
    auto metadata = std::make_unique<BridgeMethodMetadata>();
    metadata->owner_descriptor = line.substr(0, p1);
    metadata->name = line.substr(p1 + 1, p2 - p1 - 1);
    metadata->parameters =
        ParseParameterDescriptors(line.substr(p2 + 1, p3 - p2 - 1));
    metadata->return_type = line.substr(p3 + 1, p4 - p3 - 1);
    const std::string flags = line.substr(p4 + 1);
    char* flags_end = nullptr;
    unsigned long parsed_flags =
        std::strtoul(flags.c_str(), &flags_end, 10);
    metadata->modifiers =
        flags_end != flags.c_str() ? static_cast<uint32_t>(parsed_flags) : 1u;
    BridgeMethodMetadata* raw = metadata.get();
    storage->push_back(std::move(metadata));
    parsed[raw->owner_descriptor].push_back(raw);
  }
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  if (replace) {
    g_bridge_methods = std::move(parsed);
    g_bridge_method_storage = std::move(*storage);
  } else {
    for (auto& metadata : *storage) {
      BridgeMethodMetadata* raw = metadata.get();
      g_bridge_methods[raw->owner_descriptor].push_back(raw);
      g_bridge_method_storage.push_back(std::move(metadata));
    }
  }
}

// 反射 dump 里带常量值的静态字段数（诊断/验证用）。
size_t BridgeStaticConstantCount() {
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  size_t count = 0;
  for (const auto& metadata : g_bridge_field_storage) {
    if (metadata != nullptr && metadata->has_value &&
        (metadata->modifiers & 0x0008u) != 0) {
      ++count;
    }
  }
  return count;
}

void ParseBridgeFieldMetadata(const std::string& encoded, bool replace = true) {
  auto storage = std::make_unique<
      std::vector<std::unique_ptr<BridgeFieldMetadata>>>();
  std::unordered_map<std::string, std::vector<BridgeFieldMetadata*>> parsed;
  size_t line_start = 0;
  while (line_start < encoded.size()) {
    size_t line_end = encoded.find('\n', line_start);
    if (line_end == std::string::npos) line_end = encoded.size();
    std::string line = encoded.substr(line_start, line_end - line_start);
    line_start = line_end + 1;
    size_t p1 = line.find('|');
    size_t p2 = p1 == std::string::npos ? p1 : line.find('|', p1 + 1);
    size_t p3 = p2 == std::string::npos ? p2 : line.find('|', p2 + 1);
    if (p3 == std::string::npos) continue;
    auto metadata = std::make_unique<BridgeFieldMetadata>();
    metadata->owner_descriptor = line.substr(0, p1);
    metadata->name = line.substr(p1 + 1, p2 - p1 - 1);
    metadata->type_descriptor = line.substr(p2 + 1, p3 - p2 - 1);
    const std::string flags = line.substr(p3 + 1);
    char* flags_end = nullptr;
    const unsigned long parsed_flags =
        std::strtoul(flags.c_str(), &flags_end, 10);
    metadata->modifiers = flags_end != flags.c_str()
                              ? static_cast<uint32_t>(parsed_flags)
                              : 1u;
    const size_t p4 = line.find('|', p3 + 1);
    if (p4 != std::string::npos) {
      const std::string encoded_value = line.substr(p4 + 1);
      if (encoded_value.size() > 2 && encoded_value[1] == ':') {
        const char kind = encoded_value[0];
        const std::string body = encoded_value.substr(2);
        if (kind == 'i' || kind == 'j') {
          char* end = nullptr;
          const long long parsed = std::strtoll(body.c_str(), &end, 10);
          if (end != body.c_str()) {
            metadata->has_value = true;
            metadata->value = static_cast<int64_t>(parsed);
          }
        } else if (kind == 'f' || kind == 'd') {
          char* end = nullptr;
          const unsigned long long bits =
              std::strtoull(body.c_str(), &end, 16);
          if (end != body.c_str()) {
            metadata->has_value = true;
            metadata->value = static_cast<int64_t>(bits);
          }
        } else if (kind == 's') {
          metadata->has_value = true;
          metadata->string_value = body;
          // %25/%7C/%0A/%0D 还原
          auto unescape = [](const std::string& in) {
            std::string out;
            out.reserve(in.size());
            for (size_t i = 0; i < in.size(); ++i) {
              if (in[i] == '%' && i + 2 < in.size()) {
                const std::string code = in.substr(i + 1, 2);
                if (code == "25") { out.push_back('%'); i += 2; continue; }
                if (code == "7C") { out.push_back('|'); i += 2; continue; }
                if (code == "0A") { out.push_back(static_cast<char>(10)); i += 2; continue; }
                if (code == "0D") { out.push_back(static_cast<char>(13)); i += 2; continue; }
              }
              out.push_back(in[i]);
            }
            return out;
          };
          metadata->string_value = unescape(metadata->string_value);
        }
      }
    }
    BridgeFieldMetadata* raw = metadata.get();
    storage->push_back(std::move(metadata));
    auto& fields = parsed[raw->owner_descriptor];
    bool duplicate = false;
    for (const auto* existing : fields) {
      if (existing->name == raw->name
          && existing->type_descriptor == raw->type_descriptor) {
        duplicate = true;
        break;
      }
    }
    if (!duplicate) fields.push_back(raw);
  }
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  if (replace) {
    g_bridge_fields = std::move(parsed);
    g_bridge_field_storage = std::move(*storage);
  } else {
    for (auto& metadata : *storage) {
      BridgeFieldMetadata* raw = metadata.get();
      g_bridge_fields[raw->owner_descriptor].push_back(raw);
      g_bridge_field_storage.push_back(std::move(metadata));
    }
  }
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
  JavaVM* vm = reinterpret_cast<JavaVM*>(dexvm::runtime::HostJavaVM());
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

// 类解析统一走独立 attach 线程：guest carrier 线程正处在 guest JNI transition
// frame 里，直接在该线程上让 ART 加载类，CheckJNI 会拿失效的 transition frame
// 引用报 “jstring is an invalid JNI transition frame reference”
// （VMClassLoader.findLoadedClass -> GetStringUTFChars）。
bool HostDescribeScannedClasses(const std::string& class_names,
                                std::string* report, std::string* error) {
  return RunOnHostClassThread([&] {
    return HostDescribeScannedClassesOnHostThread(class_names, report, error);
  });
}

bool HostClassResolverStringCall(const char* method_name,
                                 const std::string& input,
                                 std::string* out, std::string* error) {
  return RunOnHostClassThread([&] {
    return HostClassResolverStringCallOnHostThread(method_name, input, out, error);
  });
}

bool HostCreateObjectOnHostThread(const std::string& class_name,
                                  const std::string& constructor_descriptor,
                                  const std::string& encoded_args,
                                  int64_t* handle, std::string* error) {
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
      env, klass, "createObject",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)J");
  jstring name = env->functions->NewStringUTF(env, class_name.c_str());
  jstring descriptor = env->functions->NewStringUTF(
      env, constructor_descriptor.c_str());
  jstring args = env->functions->NewStringUTF(env, encoded_args.c_str());
  if (method == nullptr || name == nullptr || descriptor == nullptr
      || args == nullptr) {
    env->functions->ExceptionClear(env);
    if (name != nullptr) env->functions->DeleteLocalRef(env, name);
    if (descriptor != nullptr) env->functions->DeleteLocalRef(env, descriptor);
    if (args != nullptr) env->functions->DeleteLocalRef(env, args);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostViewBridge.createObject unavailable";
    return false;
  }
  const jboolean pending_before = env->functions->ExceptionCheck(env);
  if (pending_before) {
    *error = HostPendingException(
        env, "pending exception before createObject");
    env->functions->DeleteLocalRef(env, name);
    env->functions->DeleteLocalRef(env, descriptor);
    env->functions->DeleteLocalRef(env, args);
    env->functions->DeleteLocalRef(env, klass);
    return false;
  }
  jlong value = env->functions->CallStaticLongMethod(
      env, klass, method, name, descriptor, args);
  const jboolean pending_after =
      env->functions->ExceptionCheck(env);
  if (pending_after) {
    *error = HostPendingException(
        env, "HostUiBridge.createObject threw");
    env->functions->DeleteLocalRef(env, name);
    env->functions->DeleteLocalRef(env, descriptor);
    env->functions->DeleteLocalRef(env, args);
    env->functions->DeleteLocalRef(env, klass);
    return false;
  }
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, descriptor);
  env->functions->DeleteLocalRef(env, args);
  env->functions->DeleteLocalRef(env, klass);
  *handle = static_cast<int64_t>(value);
  return value != 0;
}

bool HostCreateObject(const std::string& class_name,
                      const std::string& constructor_descriptor,
                      const std::string& encoded_args, int64_t* handle,
                      std::string* error) {
  return RunOnHostThread([&] {
    return HostCreateObjectOnHostThread(
        class_name, constructor_descriptor, encoded_args, handle, error);
  });
}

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

int64_t HostFindViewHandle(int32_t id) {
  HostJavaEnv host;
  if (!host.Open()) return 0;
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) return 0;
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "findViewId", "(I)J");
  if (method == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    return 0;
  }
  jlong value = env->functions->CallStaticLongMethod(
      env, klass, method, static_cast<jint>(id));
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    return 0;
  }
  return static_cast<int64_t>(value);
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

bool HostGetStaticFieldOnHostThread(
    const std::string& class_name,
    const std::string& field_name,
    const std::string& field_descriptor,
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
      env, klass, "getStaticField",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)"
      "Ljava/lang/String;");
  jstring name = env->functions->NewStringUTF(env, class_name.c_str());
  jstring field = env->functions->NewStringUTF(env, field_name.c_str());
  jstring descriptor =
      env->functions->NewStringUTF(env, field_descriptor.c_str());
  if (method == nullptr || name == nullptr || field == nullptr
      || descriptor == nullptr) {
    env->functions->ExceptionClear(env);
    if (name != nullptr) env->functions->DeleteLocalRef(env, name);
    if (field != nullptr) env->functions->DeleteLocalRef(env, field);
    if (descriptor != nullptr) {
      env->functions->DeleteLocalRef(env, descriptor);
    }
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.getStaticField unavailable";
    return false;
  }
  jstring value = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(
          env, klass, method, name, field, descriptor));
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, field);
  env->functions->DeleteLocalRef(env, descriptor);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.getStaticField threw";
    return false;
  }
  return HostBridgeStringResult(
      env, value, result, "HostUiBridge.getStaticField returned null");
}

bool HostSetStaticFieldOnHostThread(
    const std::string& class_name,
    const std::string& field_name,
    const std::string& field_descriptor,
    const std::string& encoded_value,
    std::string* error) {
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
      env, klass, "setStaticField",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
      "Ljava/lang/String;)V");
  jstring name = env->functions->NewStringUTF(env, class_name.c_str());
  jstring field = env->functions->NewStringUTF(env, field_name.c_str());
  jstring descriptor =
      env->functions->NewStringUTF(env, field_descriptor.c_str());
  jstring value = env->functions->NewStringUTF(env, encoded_value.c_str());
  if (method == nullptr || name == nullptr || field == nullptr
      || descriptor == nullptr || value == nullptr) {
    env->functions->ExceptionClear(env);
    if (name != nullptr) env->functions->DeleteLocalRef(env, name);
    if (field != nullptr) env->functions->DeleteLocalRef(env, field);
    if (descriptor != nullptr) {
      env->functions->DeleteLocalRef(env, descriptor);
    }
    if (value != nullptr) env->functions->DeleteLocalRef(env, value);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.setStaticField unavailable";
    return false;
  }
  env->functions->CallStaticVoidMethod(
      env, klass, method, name, field, descriptor, value);
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, field);
  env->functions->DeleteLocalRef(env, descriptor);
  env->functions->DeleteLocalRef(env, value);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.setStaticField threw";
    return false;
  }
  return true;
}

bool HostGetObjectFieldOnHostThread(
    int64_t handle, const std::string& class_name,
    const std::string& field_name,
    const std::string& field_descriptor,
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
      env, klass, "getObjectField",
      "(JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;)"
      "Ljava/lang/String;");
  jstring name = env->functions->NewStringUTF(env, class_name.c_str());
  jstring field = env->functions->NewStringUTF(env, field_name.c_str());
  jstring descriptor =
      env->functions->NewStringUTF(env, field_descriptor.c_str());
  if (method == nullptr || name == nullptr || field == nullptr
      || descriptor == nullptr) {
    env->functions->ExceptionClear(env);
    if (name != nullptr) env->functions->DeleteLocalRef(env, name);
    if (field != nullptr) env->functions->DeleteLocalRef(env, field);
    if (descriptor != nullptr) {
      env->functions->DeleteLocalRef(env, descriptor);
    }
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.getObjectField unavailable";
    return false;
  }
  jstring value = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(
          env, klass, method, static_cast<jlong>(handle),
          name, field, descriptor));
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, field);
  env->functions->DeleteLocalRef(env, descriptor);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.getObjectField threw";
    return false;
  }
  return HostBridgeStringResult(
      env, value, result, "HostUiBridge.getObjectField returned null");
}

bool HostSetObjectFieldOnHostThread(
    int64_t handle, const std::string& class_name,
    const std::string& field_name,
    const std::string& field_descriptor,
    const std::string& encoded_value,
    std::string* error) {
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
      env, klass, "setObjectField",
      "(JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;"
      "Ljava/lang/String;)V");
  jstring name = env->functions->NewStringUTF(env, class_name.c_str());
  jstring field = env->functions->NewStringUTF(env, field_name.c_str());
  jstring descriptor =
      env->functions->NewStringUTF(env, field_descriptor.c_str());
  jstring value = env->functions->NewStringUTF(env, encoded_value.c_str());
  if (method == nullptr || name == nullptr || field == nullptr
      || descriptor == nullptr || value == nullptr) {
    env->functions->ExceptionClear(env);
    if (name != nullptr) env->functions->DeleteLocalRef(env, name);
    if (field != nullptr) env->functions->DeleteLocalRef(env, field);
    if (descriptor != nullptr) {
      env->functions->DeleteLocalRef(env, descriptor);
    }
    if (value != nullptr) env->functions->DeleteLocalRef(env, value);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.setObjectField unavailable";
    return false;
  }
  env->functions->CallStaticVoidMethod(
      env, klass, method, static_cast<jlong>(handle),
      name, field, descriptor, value);
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, field);
  env->functions->DeleteLocalRef(env, descriptor);
  env->functions->DeleteLocalRef(env, value);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.setObjectField threw";
    return false;
  }
  return true;
}

bool HostGetStaticField(const std::string& class_name,
                        const std::string& field_name,
                        const std::string& field_descriptor,
                        std::string* result, std::string* error) {
  return RunOnHostThread([&] {
    return HostGetStaticFieldOnHostThread(
        class_name, field_name, field_descriptor, result, error);
  });
}

bool HostSetStaticField(const std::string& class_name,
                        const std::string& field_name,
                        const std::string& field_descriptor,
                        const std::string& encoded_value,
                        std::string* error) {
  return RunOnHostThread([&] {
    return HostSetStaticFieldOnHostThread(
        class_name, field_name, field_descriptor, encoded_value, error);
  });
}

bool HostGetObjectField(int64_t handle, const std::string& class_name,
                        const std::string& field_name,
                        const std::string& field_descriptor,
                        std::string* result, std::string* error) {
  return RunOnHostThread([&] {
    return HostGetObjectFieldOnHostThread(
        handle, class_name, field_name, field_descriptor, result, error);
  });
}

bool HostSetObjectField(int64_t handle, const std::string& class_name,
                        const std::string& field_name,
                        const std::string& field_descriptor,
                        const std::string& encoded_value,
                        std::string* error) {
  return RunOnHostThread([&] {
    return HostSetObjectFieldOnHostThread(
        handle, class_name, field_name, field_descriptor,
        encoded_value, error);
  });
}

dexvm::runtime::VField* FindHostObjectHandleField(
    dexvm::runtime::VClass* klass) {
  for (auto* cursor = klass; cursor != nullptr; cursor = cursor->super_class) {
    for (auto& field : cursor->instance_fields) {
      if (field.name == "__hostHandle" && field.type_descriptor == "J") {
        return &field;
      }
    }
  }
  return nullptr;
}

int64_t GetHostObjectHandle(dexvm::runtime::VObject* object) {
  if (object == nullptr || object->klass == nullptr) return 0;
  dexvm::runtime::VField* field =
      FindHostObjectHandleField(object->klass);
  if (field == nullptr) return 0;
  int64_t value = 0;
  std::memcpy(&value, object->field_data() + field->offset, sizeof(value));
  return value;
}

void SetHostObjectHandle(dexvm::runtime::VObject* object, int64_t handle) {
  if (object == nullptr || object->klass == nullptr) return;
  dexvm::runtime::VField* field =
      FindHostObjectHandleField(object->klass);
  if (field == nullptr) return;
  std::memcpy(object->field_data() + field->offset, &handle, sizeof(handle));
}

uint64_t GuestObjectProxyId(dexvm::runtime::VObject* object) {
  const uint64_t id = static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(object));
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  g_guest_object_proxies[id] = object;
  return id;
}

dexvm::runtime::VObject* LookupGuestObjectProxy(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  auto found = g_guest_object_proxies.find(id);
  return found == g_guest_object_proxies.end() ? nullptr : found->second;
}

// guest 侧「UI Context」：宿主借用的 View 没有自己的 guest Context，语义上的
// Context 是承载当前窗口的 Activity（Activity 是 lib Context 的宿主面）；无
// Activity 时退回 Application（同为 lib Context）。
dexvm::runtime::VObject* GuestUiContextObject(dexvm::runtime::VMState& state) {
  for (auto& entry : state.guest.window_callback) {
    auto* callback = reinterpret_cast<dexvm::runtime::VObject*>(entry.second);
    if (callback == nullptr || callback->klass == nullptr) continue;
    for (auto* k = callback->klass; k != nullptr; k = k->super_class) {
      if (k->descriptor == "Landroid/app/Activity;") return callback;
    }
  }
  return state.guest.initial_application;
}

// 字符串参数走 "s:" 前缀、以 '\n' 分隔各参数：内容里若含换行，宿主侧按 '\n'
// 切分就会多出条目，报 "argument count mismatch"。这里做转义，宿主侧还原。
std::string EscapeBridgeString(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (char ch : text) {
    if (ch == '%') {
      out += "%25";
    } else if (ch == '\n') {
      out += "%0A";
    } else if (ch == '\r') {
      out += "%0D";
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

bool EncodeBridgeArguments(dexvm::runtime::VMState& state,
                           dexvm::runtime::VMethod* method,
                           const dexvm::runtime::Value* args, size_t n,
                           std::string* encoded) {
  if (n != method->param_types.size()) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "DexVmBridgeMethod",
                        "encode arity mismatch %s got=%zu want=%zu",
                        method->name.c_str(), n, method->param_types.size());
#endif
    return false;
  }
  encoded->clear();
  for (size_t i = 0; i < n; ++i) {
    const std::string& type = method->param_types[i];
    if (i > 0) encoded->push_back('\n');
    if (type.empty()) return false;
    char prefix = type[0];
    if (prefix == 'L' || prefix == '[') {
      if (args[i].ref == nullptr) {
        *encoded += "n:";
      } else if (args[i].ref->klass != nullptr &&
                 args[i].ref->klass->descriptor ==
                     "Landroid/view/MotionEvent;") {
        auto int_field = [&](const char* name) -> int32_t {
          auto* field = dexvm::runtime::object_access::FindInstanceField(
              args[i].ref->klass, name);
          return field == nullptr
              ? 0
              : dexvm::runtime::object_access::GetIField(
                    reinterpret_cast<dexvm::runtime::VObject*>(args[i].ref),
                    field->offset);
        };
        auto long_field = [&](const char* name) -> int64_t {
          auto* field = dexvm::runtime::object_access::FindInstanceField(
              args[i].ref->klass, name);
          return field == nullptr
              ? 0
              : dexvm::runtime::object_access::GetLField(
                    reinterpret_cast<dexvm::runtime::VObject*>(args[i].ref),
                    field->offset);
        };
        auto array_field = [&](const char* name) -> dexvm::runtime::VArray* {
          auto* field = dexvm::runtime::object_access::FindInstanceField(
              args[i].ref->klass, name);
          return field == nullptr
              ? nullptr
              : reinterpret_cast<dexvm::runtime::VArray*>(
                    dexvm::runtime::object_access::GetRefField(
                        reinterpret_cast<dexvm::runtime::VObject*>(
                            args[i].ref),
                        field->offset));
        };
        auto int_slot = [](dexvm::runtime::VArray* array, int32_t index) {
          if (array == nullptr || index < 0 || index >= array->length) return 0;
          return static_cast<int32_t>(array->load_raw(index));
        };
        auto float_slot = [](dexvm::runtime::VArray* array, int32_t index) {
          if (array == nullptr || index < 0 || index >= array->length) return 0.0f;
          uint32_t bits = static_cast<uint32_t>(array->load_raw(index));
          float value = 0.0f;
          std::memcpy(&value, &bits, sizeof(value));
          return value;
        };
        int32_t pointer_count = std::max(0, std::min(16, int_field("mPointerCount")));
        if (pointer_count == 0) pointer_count = 1;
        dexvm::runtime::VArray* xs = array_field("mX");
        dexvm::runtime::VArray* ys = array_field("mY");
        dexvm::runtime::VArray* raw_xs = array_field("mRawX");
        dexvm::runtime::VArray* raw_ys = array_field("mRawY");
        dexvm::runtime::VArray* ids = array_field("mPointerIds");
        *encoded += "m:";
        *encoded += std::to_string(int_field("mAction")) + "," +
                    std::to_string(long_field("mDownTime")) + "," +
                    std::to_string(long_field("mEventTime")) + "," +
                    std::to_string(int_field("mMetaState")) + "," +
                    std::to_string(int_field("mSource")) + "," +
                    std::to_string(int_field("mFlags")) + "," +
                    std::to_string(int_field("mDeviceId")) + "," +
                    std::to_string(int_field("mEdgeFlags")) + "," +
                    std::to_string(pointer_count);
        for (int32_t p = 0; p < pointer_count; ++p) {
          *encoded += ";" + std::to_string(int_slot(ids, p)) + "," +
                      std::to_string(float_slot(xs, p)) + "," +
                      std::to_string(float_slot(ys, p)) + "," +
                      std::to_string(float_slot(raw_xs, p)) + "," +
                      std::to_string(float_slot(raw_ys, p));
        }
      } else if (type.size() == 2 && type[0] == '[' &&
                 std::strchr("ZBCSIJFD", type[1]) != nullptr) {
        auto* array =
            reinterpret_cast<dexvm::runtime::VArray*>(args[i].ref);
        *encoded += "a:" + std::to_string(array->length) + ":";
        for (int32_t index = 0; index < array->length; ++index) {
          std::string element;
          const uint64_t raw = array->load_raw(index);
          const uint8_t* slot = reinterpret_cast<const uint8_t*>(&raw);
          switch (type[1]) {
            case 'Z': {
              bool value = (raw & 0xffu) != 0;
              element = value ? "z:true" : "z:false";
              break;
            }
            case 'B': {
              int8_t value = static_cast<int8_t>(raw & 0xffu);
              element = "b:" + std::to_string(value);
              break;
            }
            case 'C': {
              uint16_t value = static_cast<uint16_t>(raw & 0xffffu);
              element = "c:" + std::to_string(value);
              break;
            }
            case 'S': {
              int16_t value = static_cast<int16_t>(raw & 0xffffu);
              element = "q:" + std::to_string(value);
              break;
            }
            case 'I': {
              int32_t value = 0;
              std::memcpy(&value, slot, sizeof(value));
              element = "i:" + std::to_string(value);
              break;
            }
            case 'J': {
              int64_t value = 0;
              std::memcpy(&value, slot, sizeof(value));
              element = "j:" + std::to_string(value);
              break;
            }
            case 'F': {
              float value = 0.0f;
              std::memcpy(&value, slot, sizeof(value));
              element = "f:" + std::to_string(value);
              break;
            }
            case 'D': {
              double value = 0.0;
              std::memcpy(&value, slot, sizeof(value));
              element = "d:" + std::to_string(value);
              break;
            }
            default:
              break;
          }
          *encoded += std::to_string(element.size()) + ":" + element;
        }
      } else if (type == "Ljava/lang/String;") {
        *encoded += "s:";
        *encoded += EscapeBridgeString(
            static_cast<dexvm::runtime::VString*>(args[i].ref)->ToModifiedUtf8());
      } else if (args[i].ref->klass != nullptr &&
                 args[i].ref->klass->descriptor == "Ljava/lang/String;") {
        // A Guest String remains a String when passed through a wider
        // Object/CharSequence parameter. Project it at the host boundary
        // instead of degrading it to an opaque Guest-object proxy.
        *encoded += "s:";
        *encoded += EscapeBridgeString(
            static_cast<dexvm::runtime::VString*>(args[i].ref)->ToModifiedUtf8());
      } else {
        int64_t handle = GetHostObjectHandle(
            reinterpret_cast<dexvm::runtime::VObject*>(args[i].ref));
        if (handle == 0) {
          if (type == "Ljava/lang/Object;") {
            uint64_t id = GuestObjectProxyId(
                reinterpret_cast<dexvm::runtime::VObject*>(args[i].ref));
            *encoded += "o:" + std::to_string(id);
            continue;
          }
#if defined(__ANDROID__)
          __android_log_print(
              ANDROID_LOG_INFO, "DexVmBridgeMethod",
              "encode guest object %s arg=%zu type=%s class=%s",
              method->name.c_str(), i, type.c_str(),
              args[i].ref->klass == nullptr
                  ? "<null-class>"
                  : args[i].ref->klass->descriptor.c_str());
#endif
          *encoded += "g:" + type;
          continue;
        }
        *encoded += "h:" + std::to_string(handle);
      }
      continue;
    }
    switch (prefix) {
      case 'Z':
        *encoded += args[i].i != 0 ? "z:true" : "z:false";
        break;
      case 'B':
        *encoded += "b:" + std::to_string(args[i].i & 0xff);
        break;
      case 'C':
        *encoded += "c:" + std::to_string(args[i].i & 0xffff);
        break;
      case 'S':
        *encoded += "q:" + std::to_string(args[i].i & 0xffff);
        break;
      case 'I':
        *encoded += "i:" + std::to_string(args[i].i);
        break;
      case 'J':
        *encoded += "j:" + std::to_string(args[i].l);
        break;
      case 'F':
        *encoded += "f:" + std::to_string(args[i].f);
        break;
      case 'D':
        *encoded += "d:" + std::to_string(args[i].d);
        break;
      default:
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_INFO, "DexVmBridgeMethod",
                            "encode unsupported %s arg=%zu type=%s",
                            method->name.c_str(), i, type.c_str());
#endif
        return false;
    }
  }
  return true;
}

bool DecodeBridgeResult(dexvm::runtime::VMState& state,
                        const std::string& return_type,
                        const std::string& encoded,
                        dexvm::runtime::Value* result) {
  dexvm::runtime::Value value;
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
    dexvm::runtime::VClass* array_class =
        state.linker->FindClass(return_type);
    if (array_class == nullptr) return false;
    dexvm::runtime::VArray* array =
        state.linker->AllocArray(array_class, static_cast<int32_t>(length));
    if (array == nullptr) return false;
    const std::string element_type = return_type.substr(1);
    for (size_t i = 0; i < length; ++i) {
      size_t element_length = 0;
      if (!parse_number(&element_length) ||
          cursor + element_length > payload.size()) {
        return false;
      }
      dexvm::runtime::Value element;
      if (!DecodeBridgeResult(
              state, element_type,
              payload.substr(cursor, element_length), &element)) {
        return false;
      }
      dexvm::runtime::object_access::SetArrRef(
          array, static_cast<int32_t>(i), element.ref);
      cursor += element_length;
    }
    if (cursor != payload.size()) return false;
    value.ref = reinterpret_cast<dexvm::runtime::ObjHeader*>(array);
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
              reinterpret_cast<dexvm::runtime::ObjHeader*>(found->second);
          break;
        }
      }
      dexvm::runtime::VClass* klass =
          state.linker->FindClass(return_type);
      value.ref = klass == nullptr ? nullptr
                                   : state.linker->AllocObject(klass);
      if (value.ref == nullptr) return false;
      auto* object = reinterpret_cast<dexvm::runtime::VObject*>(value.ref);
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

std::string BridgeClassName(const std::string& descriptor);

// 宿主不可用（guest 线程在 fiber 栈上无法 attach）不构成 guest 的调用失败面：
// 借用方法按返回类型降级 —— V=无操作、数值=0、引用=null。Value{} 依赖 l 的
// NSDMI 做 8 字节清零，因此默认值统一为 Value{}。
bool IsHostUnavailableError(const std::string& error) {
  return error.find("host JavaVM unavailable") != std::string::npos;
}

void ThrowBridgeCallError(dexvm::runtime::VMState& state,
                          const std::string& error) {
  const size_t separator = error.find(':');
  const std::string class_name =
      separator == std::string::npos ? "" : error.substr(0, separator);
  const std::string message =
      separator == std::string::npos ? error : error.substr(separator + 1);
  if (class_name.rfind("java.", 0) == 0) {
    if (class_name == "java.lang.InterruptedException") {
      (void)dexvm::runtime::VmTakeCurrentInterrupted();
    }
    std::string descriptor = "L" + class_name + ";";
    std::replace(descriptor.begin() + 1, descriptor.end() - 1, '.', '/');
    if (state.linker != nullptr &&
        state.linker->FindClass(descriptor) != nullptr) {
      state.ThrowNew(descriptor, message);
      return;
    }
  }
  state.ThrowNew("Ljava/lang/IllegalStateException;", error);
}

bool HostBridgeFieldAccess(
    dexvm::runtime::VMState& state, dexvm::runtime::VObject* receiver,
    dexvm::runtime::VField* field, bool is_get,
    dexvm::runtime::Value* value, bool* ok) {
  *ok = false;
  if (field == nullptr || field->bridge_context == nullptr || value == nullptr) {
    return false;
  }
  auto* metadata =
      static_cast<BridgeFieldMetadata*>(field->bridge_context);
  // 反射 dump 已带静态常量值：静态读直接给 VM 侧快照，不触碰宿主。
  // 未采集（has_value=false）时仍走默认路径，宿主不可用按原有降级处理。
  if (is_get && metadata->has_value &&
      (metadata->modifiers & 0x0008u) != 0) {
    const char type_code = metadata->type_descriptor.empty()
                               ? 'V'
                               : metadata->type_descriptor[0];
    *ok = true;
    if (type_code == 'F') {
      const int32_t bits = static_cast<int32_t>(metadata->value);
      float parsed = 0.0f;
      std::memcpy(&parsed, &bits, sizeof(parsed));
      value->f = parsed;
    } else if (type_code == 'D') {
      double parsed = 0.0;
      std::memcpy(&parsed, &metadata->value, sizeof(parsed));
      value->d = parsed;
    } else if (type_code == 'L') {
      value->ref = nullptr;
      if (field->declaring != nullptr &&
          field->offset < field->declaring->static_storage.size()) {
        dexvm::runtime::Value& slot =
            field->declaring->static_storage[field->offset];
        // 字符串常量：首次读时分配并缓存进静态槽（GC 根）。
        if (slot.ref == nullptr && !metadata->string_value.empty() &&
            state.linker != nullptr) {
          std::u16string wide;
          wide.reserve(metadata->string_value.size());
          for (char ch : metadata->string_value) {
            wide.push_back(static_cast<char16_t>(ch));
          }
          slot.ref = reinterpret_cast<dexvm::runtime::ObjHeader*>(
              state.linker->AllocString(wide));
        }
        value->ref = slot.ref;
      }
    } else if (type_code == 'Z' || type_code == 'B' || type_code == 'S' ||
               type_code == 'C' || type_code == 'I') {
      value->i = static_cast<int32_t>(metadata->value);
    } else if (type_code == 'J') {
      value->l = metadata->value;
    } else {
      *ok = false;
    }
    return *ok;
  }
  const std::string class_name =
      BridgeClassName(metadata->owner_descriptor);
  std::string host_result;
  std::string error;
  bool host_ok = false;
  if ((metadata->modifiers & 0x0008u) != 0) {
    if (is_get) {
      host_ok = HostGetStaticField(
          class_name, metadata->name, metadata->type_descriptor,
          &host_result, &error);
    } else {
      dexvm::runtime::VMethod probe;
      probe.name = metadata->name;
      probe.param_types = {metadata->type_descriptor};
      std::string encoded;
      if (!EncodeBridgeArguments(state, &probe, value, 1, &encoded)) {
        error = "cannot encode field value " + metadata->name;
        host_ok = false;
      } else {
        host_ok = HostSetStaticField(
            class_name, metadata->name, metadata->type_descriptor,
            encoded, &error);
      }
    }
  } else {
    int64_t handle = GetHostObjectHandle(receiver);
    if (handle == 0) {
      error = "no host object handle for field " + metadata->name;
    } else if (is_get) {
      host_ok = HostGetObjectField(
          handle, class_name, metadata->name, metadata->type_descriptor,
          &host_result, &error);
    } else {
      dexvm::runtime::VMethod probe;
      probe.name = metadata->name;
      probe.param_types = {metadata->type_descriptor};
      std::string encoded;
      if (!EncodeBridgeArguments(state, &probe, value, 1, &encoded)) {
        error = "cannot encode field value " + metadata->name;
      } else {
        host_ok = HostSetObjectField(
            handle, class_name, metadata->name, metadata->type_descriptor,
            encoded, &error);
      }
    }
  }
  if (!host_ok) {
    ThrowBridgeCallError(state, error);
    return false;
  }
  if (is_get && !DecodeBridgeResult(
                    state, metadata->type_descriptor, host_result, value)) {
    state.ThrowNew(
        "Ljava/lang/IllegalStateException;",
        "cannot decode host field " + metadata->name);
    return false;
  }
  *ok = true;
  return true;
}

bool IsHostJavaBridgeClass(const std::string& descriptor) {
  return descriptor.rfind("Ljava/", 0) == 0
      || descriptor.rfind("Ljavax/", 0) == 0
      || descriptor.rfind("Ljdk/", 0) == 0
      || descriptor.rfind("Lsun/", 0) == 0;
}

std::string BridgeClassName(const std::string& descriptor) {
  if (descriptor.size() < 3 || descriptor.front() != 'L'
      || descriptor.back() != ';') {
    return "";
  }
  std::string name = descriptor.substr(1, descriptor.size() - 2);
  std::replace(name.begin(), name.end(), '/', '.');
  return name;
}

std::string BridgeMethodDescriptor(const BridgeMethodMetadata& metadata) {
  std::string descriptor = "(";
  for (const auto& parameter : metadata.parameters) descriptor += parameter;
  descriptor.push_back(')');
  descriptor += metadata.return_type;
  return descriptor;
}

bool LoadBridgeMetadataForDescriptor(const std::string& descriptor) {
  {
    std::lock_guard<std::mutex> lock(g_host_class_mu);
    if (g_bridge_classes.find(descriptor) != g_bridge_classes.end()) {
      return true;
    }
  }
  // 元数据只在启动期由宿主线程一次性 dump（nativeInspectBridgeDemand ->
  // describeScanned* -> Parse*Metadata）。执行期这里只查表，不再调宿主 JNI：
  // guest 线程在 fiber 栈上无法 attach，执行期借用必然失败。
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  return g_bridge_classes.find(descriptor) != g_bridge_classes.end();
}

dexvm::runtime::Value HostBridgeMethodDefault(
    dexvm::runtime::VMState& state, dexvm::runtime::VMethod* method,
    dexvm::runtime::VObject* self, const dexvm::runtime::Value* args, size_t n,
    bool* ok) {
  // 递归护栏：宿主默认派发会经 EncodeBridgeArguments 触达 guest 对象，若参数里
  // 又含需要默认派发的对象就会回到本函数。设备实测出现过 504 层自递归把 4MB
  // fiber 栈打爆（tombstone: "stack pointer is not in a rw map"）。深度超限时
  // 直接按默认语义返回，不再继续下沉。
  static thread_local int default_depth = 0;
  struct DefaultDepthGuard {
    explicit DefaultDepthGuard(int& depth) : d(depth) { ++d; }
    ~DefaultDepthGuard() { --d; }
    int& d;
  } depth_guard(default_depth);
  if (default_depth > 2) {
    *ok = true;
    return {};
  }
  static std::mutex logged_mu;
  static std::unordered_set<std::string> logged;
  auto* metadata =
      static_cast<BridgeMethodMetadata*>(method->bridge_context);
  // 同名重载/构造器在元数据表里可能有多条签名。若壳方法的实参签名与
  // bridge_context 指向的元数据不一致，就会出现：descriptor 按 metadata 拼、
  // 参数按 method->param_types 编码，宿主解析出 "argument count mismatch"。
  // 这里按 (owner, name, 实参签名) 回取正确元数据，让两者同源；
  // 取不到说明宿主没有该签名，按 VM 默认语义返回，不作为 guest 的失败面。
  if (method != nullptr && metadata != nullptr &&
      metadata->parameters != method->param_types) {
    BridgeMethodMetadata* matched = nullptr;
    {
      std::lock_guard<std::mutex> lock(g_host_class_mu);
      auto found = g_bridge_methods.find(metadata->owner_descriptor);
      if (found != g_bridge_methods.end()) {
        for (BridgeMethodMetadata* candidate : found->second) {
          if (candidate != nullptr && candidate->name == method->name &&
              candidate->parameters == method->param_types) {
            matched = candidate;
            break;
          }
        }
      }
    }
    if (matched == nullptr) {
      *ok = true;
      return dexvm::runtime::Value{};
    }
    metadata = matched;
  }
  {
    const std::string owner =
        metadata != nullptr
            ? metadata->owner_descriptor
            : (method->declaring != nullptr
                   ? method->declaring->descriptor
                   : std::string("<unknown>"));
    const std::string method_name = metadata != nullptr ? metadata->name : method->name;
    const std::string key = owner + "." + method_name;
    bool first = false;
    {
      std::lock_guard<std::mutex> lock(logged_mu);
      first = logged.insert(key).second;
    }
#if defined(__ANDROID__)
    if (first) {
      __android_log_print(
          ANDROID_LOG_INFO, "DexVmBridgeMethod",
          "default %s args=%zu ret=%s", key.c_str(),
          method->param_types.size(), method->return_type.c_str());
    }
#endif
  }
  if (metadata != nullptr
      && metadata->owner_descriptor == "Landroid/os/Looper;") {
    if (metadata->name == "getMainLooper"
        || metadata->name == "myLooper") {
      dexvm::runtime::VClass* looper =
          state.linker->FindClass("Landroid/os/Looper;");
      dexvm::runtime::Value value;
      value.ref = looper == nullptr ? nullptr : state.linker->AllocObject(looper);
      *ok = value.ref != nullptr;
      return value;
    }
    if (metadata->name == "getThread" && self != nullptr) {
      dexvm::runtime::VClass* thread =
          state.linker->FindClass("Ljava/lang/Thread;");
      if (thread != nullptr) {
        for (auto& candidate : thread->direct_methods) {
          if (candidate.name == "currentThread" && candidate.IsStatic()
              && candidate.param_types.empty()
              && candidate.return_type == "Ljava/lang/Thread;") {
            dexvm::runtime::Value value;
            if (dexvm::runtime::InvokeMethod(
                    state, &candidate, nullptr, 0, &value)
                && value.ref != nullptr) {
              *ok = true;
              return value;
            }
          }
        }
      }
    }
  }
  if (metadata != nullptr
      && metadata->owner_descriptor == "Landroid/app/Activity;"
      && (metadata->name == "getApplication"
          || metadata->name == "getApplicationContext")) {
    dexvm::runtime::Value value;
    value.ref = state.guest.initial_application;
    *ok = value.ref != nullptr;
    return value;
  }
  // View.getContext() 语义面：View 借宿主反射实现后，宿主 View 的 mContext 是
  // 宿主 Activity。若把它当 Context 交回 guest，随后 getTheme/getResources/
  // obtainStyledAttributes 全部读宿主资源表（宿主主题里没有 layout_width 等
  // guest 属性）。Context 语义留在 lib：这里回 guest 自己的 Context 对象。
  if (metadata != nullptr && self != nullptr &&
      metadata->name == "getContext" && metadata->parameters.empty() &&
      metadata->return_type == "Landroid/content/Context;") {
    bool is_view = false;
    for (auto* k = self->klass; k != nullptr; k = k->super_class) {
      if (k->descriptor == "Landroid/view/View;") { is_view = true; break; }
    }
    if (is_view) {
      dexvm::runtime::Value value;
      value.ref = GuestUiContextObject(state);
      if (value.ref != nullptr) {
        *ok = true;
        return value;
      }
    }
  }
  // View.getResources() 语义面：View 借宿主实现后宿主侧返回的是宿主资源表。
  // guest 里 Resources 的 owner 是 VM（APK 资源表），这里回 guest app Resources。
  // 按签名匹配，不依赖 self 的父类链：借用类的 super 链可能没有连到
  // Landroid/view/View（实测 ViewGroup.getResources 走默认派发返回 null，
  // 调用方 getResources().getDisplayMetrics() 直接 NPE）。
  // 资源的 owner 在 VM 里恒为 app Resources，这里统一回 guest 资源表。
  // 用 method 上的签名匹配，而不是 metadata：借用方法可能没有 bridge_context
  // （实测 default 日志显示 ViewGroup.getResources 走默认派发时 metadata 为空，
  // 依赖 metadata 的判断全被跳过，方法返回 null 引发 getDisplayMetrics NPE）。
  // 也不检查 self：CtxGetResources 只用 VM 的 app 资源单例，与接收者无关。
  if (method != nullptr && method->name == "getResources" &&
      method->param_types.empty() &&
      method->return_type == "Landroid/content/res/Resources;") {
    dexvm::runtime::Value resolved =
        dexvm::runtime::CtxGetResources(state, self, args, n, ok);
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "DexVmViewResources",
                        "getResources owner=%s self=%s ok=%d ref=%p",
                        metadata != nullptr ? metadata->owner_descriptor.c_str()
                                            : (method->declaring != nullptr
                                                   ? method->declaring->descriptor.c_str()
                                                   : "-"),
                        self != nullptr && self->klass != nullptr
                            ? self->klass->descriptor.c_str()
                            : "-",
                        ok != nullptr && *ok ? 1 : 0,
                        static_cast<void*>(resolved.ref));
#endif
    return resolved;
  }
  if (method->declaring != nullptr
      && method->declaring->descriptor == "Landroid/app/Activity;"
      && (method->name == "getLastNonConfigurationInstance"
          || method->name == "getLastCustomNonConfigurationInstance")) {
    *ok = true;
    return dexvm::runtime::Value{};
  }
  if (metadata != nullptr &&
      metadata->owner_descriptor == "Landroid/widget/Toolbar;" &&
      metadata->name == "setNavigationOnClickListener") {
    return ViewSetOnClickListener(state, self, args, n, ok);
  }
  // 阻塞型 I/O 不转发宿主：宿主实现（ServerSocket.accept / InputStream.read 等）
  // 会长期占住宿主调用线程，后面积压的借用调用全部超时（实测 onCreate 被拖住、
  // 其余调用报 host reflection timeout）。这类语义由 VM 侧就地承接：
  // accept = 无连接、read = EOF、socket 流 = 空。
  if (method != nullptr && metadata != nullptr) {
    const std::string& io_owner = metadata->owner_descriptor;
    const std::string& io_method = method->name;
    if (io_owner == "Ljava/net/ServerSocket;" && io_method == "accept") {
      *ok = true;
      return dexvm::runtime::Value{};
    }
    if (io_owner == "Ljava/net/Socket;" &&
        (io_method == "getInputStream" || io_method == "getOutputStream")) {
      *ok = true;
      return dexvm::runtime::Value{};
    }
    if ((io_owner == "Ljava/io/InputStream;" ||
         io_owner == "Ljava/io/Reader;") &&
        io_method == "read") {
      dexvm::runtime::Value eof{};
      eof.i = -1;
      *ok = true;
      return eof;
    }
  }
  // View/ViewGroup.draw(Canvas)：guest 的 Canvas 是 VM 对象，宿主侧没有句柄，
  // 编码后是 null。转发过去宿主 ViewGroup.dispatchDraw 会去调 canvas.enableZ()
  // 直接 NPE（实测每帧 traversal draw 重复报错）。按既定口径 UI 由 VM canvas
  // 绘制，这里就地按 VM 语义处理（无操作），不再转发宿主。
  if (method != nullptr && method->name == "draw" &&
      method->param_types.size() == 1 &&
      method->param_types[0] == "Landroid/graphics/Canvas;" &&
      method->return_type == "V") {
    *ok = true;
    return dexvm::runtime::Value{};
  }
  if (metadata != nullptr && self != nullptr &&
      metadata->name == "dispatchTouchEvent" &&
      metadata->parameters.size() == 1 &&
      metadata->parameters[0] == "Landroid/view/MotionEvent;") {
    // Reflected host widgets own their dispatchTouchEvent method. Route that
    // call back through the VM View touch state machine so guest click
    // listeners receive the same DOWN/UP sequence as lib-backed Views.
    return dexvm::runtime::DispatchGuestViewTouch(state, self, args, n, ok);
  }
  // 资源 id 参数：声明与解析都在上下文层（core/framework_api/resource_args.h），
  // 这里只查表，不出现任何 widget 专属分支。
  if (metadata != nullptr && n >= 1 && !method->param_types.empty() &&
      method->param_types[0] == "I") {
    const char* resource_target = dexvm::runtime::StringResourceArgumentTarget(
        metadata->owner_descriptor.c_str(), metadata->name.c_str(), 0);
    if (resource_target != nullptr) {
      std::string text;
      const int64_t handle = GetHostObjectHandle(self);
      if (handle != 0 &&
          dexvm::runtime::ResolveStringResourceArgument(
              state, self, metadata->owner_descriptor.c_str(),
              metadata->name.c_str(), 0, args[0].i, &text)) {
        std::string ignored;
        std::string error;
        if (HostInvokeObject(handle,
                             BridgeClassName(metadata->owner_descriptor),
                             metadata->name, resource_target, "s:" + text,
                             &ignored, &error)) {
          *ok = true;
          return {};
        }
      }
    }
  }
  if (metadata != nullptr) {
    std::string encoded_args;
    std::string host_result;
    std::string error;
    const std::string class_name =
        BridgeClassName(metadata->owner_descriptor);
    const std::string descriptor = BridgeMethodDescriptor(*metadata);
    if (!EncodeBridgeArguments(state, method, args, n, &encoded_args)) {
      if (metadata->name == "<init>") {
        // 构造器不需要把参数交给宿主：借用类只借壳，实例状态由 VM 自己初始化。
        // 宿主不可用（fiber 栈 / 未 attach）不构成错误，按 AOSP 语义完成构造即可。
        *ok = true;
        return {};
      }
      state.ThrowNew("Ljava/lang/IllegalStateException;",
                     "cannot encode bridge args for " + method->name);
      *ok = false;
      return {};
    }
    bool host_ok = false;
    if (metadata->name == "<init>") {
      // 借用类的 <init> 只有在声明类可实例化时才有宿主同级对象。guest 子类
      // （androidx 的 View/ViewGroup 子类）走 super.<init> 时，声明类是借用的
      // 抽象基类：宿主本来就实例化不了抽象类（AOSP 里也不允许 new），VM 里更
      // 没有该对象对应的宿主实例。此时把 VM 侧的构造走完即可，不建宿主对象。
      bool declaring_abstract = false;
      bool declaring_known = false;
      {
        std::lock_guard<std::mutex> lock(g_host_class_mu);
        auto found = g_bridge_classes.find(metadata->owner_descriptor);
        if (found != g_bridge_classes.end()) {
          declaring_known = true;
          declaring_abstract = (found->second.access_flags & 0x0400u) != 0;
        }
      }
      if (!declaring_known || declaring_abstract) {
        host_result = "v:";
        *ok = true;
        return {};
      }
      int64_t handle = 0;
      host_ok = HostCreateObject(
          class_name, descriptor, encoded_args, &handle, &error);
      if (host_ok) {
        SetHostObjectHandle(self, handle);
        {
          std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
          g_host_handle_guest_objects[handle] = self;
        }
        // A reflected platform widget may inherit a guest View/ViewGroup.
        // Run that guest superclass constructor on the proxy object so its
        // field initializers (notably ViewGroup.mChildren) are present.
        dexvm::runtime::VClass* parent =
            method->declaring == nullptr ? nullptr
                                         : method->declaring->super_class;
        dexvm::runtime::VMethod* parent_ctor = nullptr;
        if (parent != nullptr) {
          for (auto& candidate : parent->direct_methods) {
            if (candidate.name == "<init>"
                && candidate.param_types == method->param_types) {
              parent_ctor = &candidate;
              break;
            }
          }
        }
        if (parent_ctor != nullptr && parent_ctor->code != nullptr) {
          std::vector<dexvm::runtime::Value> ctor_args;
          ctor_args.reserve(n + 1);
          dexvm::runtime::Value receiver{};
          receiver.ref = self;
          ctor_args.push_back(receiver);
          for (size_t i = 0; i < n; ++i) ctor_args.push_back(args[i]);
          dexvm::runtime::Value ignored{};
          if (!dexvm::runtime::InvokeMethod(
                  state, parent_ctor, ctor_args.data(), ctor_args.size(),
                  &ignored)) {
            *ok = false;
            return {};
          }
        }
        if (dexvm::runtime::VField* orientation_field =
                dexvm::runtime::object_access::FindInstanceField(
                    self->klass, "mOrientation")) {
          std::string host_orientation;
          std::string orientation_error;
          if (HostInvokeObject(
                  handle, class_name, "getOrientation", "()I", "",
                  &host_orientation, &orientation_error)) {
            int32_t orientation = 0;
            if (std::sscanf(
                    host_orientation.c_str(), "i:%d", &orientation) == 1) {
              dexvm::runtime::object_access::SetIField(
                  self, orientation_field->offset, orientation);
            }
          }
        }
      }
      host_result = "v:";
    } else if ((metadata->modifiers & 0x0008u) != 0) {
      host_ok = HostInvokeStaticObject(
          class_name, metadata->name, descriptor, encoded_args,
          &host_result, &error);
    } else {
      int64_t handle = GetHostObjectHandle(self);
      if (handle != 0) {
        host_ok = HostInvokeObject(
            handle, class_name, metadata->name, descriptor, encoded_args,
            &host_result, &error);
      } else {
        // 借用类只借壳，实现归 VM：对象没有宿主 handle 时不得调用宿主，也不得抛错。
        // 与已登记的桥接方法同一套默认语义（HostBridgeMethodDefault：按返回类型给默认值）。
        return HostBridgeMethodDefault(state, method, self, args, n, ok);
      }
    }
    if (!host_ok) {
      if (metadata->name != "<init>" && IsHostUnavailableError(error)) {
        // 宿主不可用：按默认语义返回（V=无操作 / 数值 0 / 引用 null），
        // 不再把宿主可用性变成 guest 的异常（曾让 DrawerLayout/RecyclerView/
        // ViewPager2 的构造整体失败）。
        *ok = true;
        return dexvm::runtime::Value{};
      }
      if (metadata->name == "<init>") {
        // 宿主建对象失败同样按 VM 侧构造处理：UI 由 VM 实现，不把宿主可用性
        // 变成 guest 的构造失败面（曾表现为 "host JavaVM unavailable"）。
        *ok = true;
        return {};
      }
      ThrowBridgeCallError(state, error);
      *ok = false;
      return {};
    }
    dexvm::runtime::Value bridged;
    if (!DecodeBridgeResult(
            state, metadata->return_type, host_result, &bridged)) {
      state.ThrowNew("Ljava/lang/IllegalStateException;",
                     "cannot decode bridge result for " + metadata->name);
      *ok = false;
      return {};
    }
    *ok = true;
    return bridged;
  }
  *ok = true;
  dexvm::runtime::Value value;
  const std::string& ret =
      metadata == nullptr ? method->return_type : metadata->return_type;
  if (!ret.empty() && ret[0] != 'V' && ret[0] != 'L' && ret[0] != '[') {
    value.l = 0;
  }
  return value;
}

// 借用类（host-backed）的方法表可能不全：类创建时机、has_guest_super_method 的
// 去重规则都会把宿主真实存在的方法裁掉。方法解析沿 super 链未命中时走到这里，
// 按方法引用（name + 参数 + 返回值）在桥接元数据里补一条桥接方法并返回，语义与
// 类创建时登记的桥接方法一致（有宿主 handle 时派发宿主实现）。
dexvm::runtime::VMethod* HostEnsureBridgeMethod(
    dexvm::runtime::ClassLinker* linker, dexvm::runtime::VClass* klass,
    const dexvm::runtime::VMethod& target) {
  using dexvm::runtime::VClass;
  using dexvm::runtime::VMethod;
  (void)linker;
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  auto bridge_log = [](const char*, const char*, const char*, int, int) {};
  for (VClass* cursor = klass; cursor != nullptr; cursor = cursor->super_class) {
    if (cursor->descriptor.empty()) continue;
    if (g_bridge_classes.find(cursor->descriptor) == g_bridge_classes.end()) {
      bridge_log("not-bridge %s target=%s", cursor->descriptor.c_str(),
                 target.name.c_str(), 0, 0);
      continue;
    }
    auto found = g_bridge_methods.find(cursor->descriptor);
    if (found == g_bridge_methods.end()) {
      bridge_log("bridge-no-metadata %s target=%s", cursor->descriptor.c_str(),
                 target.name.c_str(), 0, 0);
      continue;
    }
    bridge_log("bridge %s target=%s count=%d", cursor->descriptor.c_str(),
               target.name.c_str(), static_cast<int>(found->second.size()), 0);
    for (BridgeMethodMetadata* metadata : found->second) {
      if (metadata == nullptr) continue;
      if (metadata->name != target.name) continue;
      if (metadata->parameters != target.param_types) continue;
      if (metadata->return_type != target.return_type) continue;
      auto present = [&](const std::vector<VMethod>& list) {
        for (const auto& existing : list) {
          if (existing.name == metadata->name &&
              existing.param_types == metadata->parameters) {
            return true;
          }
        }
        return false;
      };
      if (present(cursor->direct_methods) || present(cursor->virtual_methods)) {
        return nullptr;  // 表里已有：交给上层重新解析
      }
      VMethod method;
      method.declaring = cursor;
      method.name = metadata->name;
      method.param_types = metadata->parameters;
      method.return_type = metadata->return_type;
      method.shorty.push_back(
          method.return_type.empty() ||
                  (method.return_type[0] != 'L' && method.return_type[0] != '[')
              ? (method.return_type.empty() ? 'V' : method.return_type[0])
              : 'L');
      for (const auto& parameter : method.param_types) {
        method.shorty.push_back(
            parameter.empty() ||
                    (parameter[0] != 'L' && parameter[0] != '[')
                ? (parameter.empty() ? 'V' : parameter[0])
                : 'L');
      }
      method.access_flags = metadata->modifiers;
      method.bridge_fn = reinterpret_cast<void*>(&HostBridgeMethodDefault);
      method.bridge_context = metadata;
      const bool direct = method.name == "<init>" ||
                          (method.access_flags & 0x0008u) != 0 ||
                          (method.access_flags & 0x0002u) != 0;
      if (direct) {
        cursor->direct_methods.push_back(std::move(method));
        return &cursor->direct_methods.back();
      }
      cursor->virtual_methods.push_back(std::move(method));
      return &cursor->virtual_methods.back();
    }
  }
  // 元数据里没有这一条（借用类面上的方法未被登记）：按默认实现补一条。语义与已登记
  // 的桥接方法一致——有宿主 handle 就派发宿主实现，没有则返回默认值
  // （HostBridgeMethodDefault 已判空 bridge_context）。
  for (VClass* cursor = klass; cursor != nullptr; cursor = cursor->super_class) {
    if (cursor->descriptor.empty()) continue;
    if (g_bridge_classes.find(cursor->descriptor) == g_bridge_classes.end()) {
      continue;
    }
    auto present = [&](const std::vector<VMethod>& list) {
      for (const auto& existing : list) {
        if (existing.name == target.name &&
            existing.param_types == target.param_types) {
          return true;
        }
      }
      return false;
    };
    if (present(cursor->direct_methods) || present(cursor->virtual_methods)) {
      return nullptr;
    }
    VMethod method;
    method.declaring = cursor;
    method.name = target.name;
    method.param_types = target.param_types;
    method.return_type = target.return_type;
    method.shorty.push_back(
        method.return_type.empty() ||
                (method.return_type[0] != 'L' && method.return_type[0] != '[')
            ? (method.return_type.empty() ? 'V' : method.return_type[0])
            : 'L');
    for (const auto& parameter : method.param_types) {
      method.shorty.push_back(
          parameter.empty() ||
                  (parameter[0] != 'L' && parameter[0] != '[')
              ? (parameter.empty() ? 'V' : parameter[0])
              : 'L');
    }
    method.access_flags = 0x0001u;
    method.bridge_fn = reinterpret_cast<void*>(&HostBridgeMethodDefault);
    method.bridge_context = nullptr;
    cursor->virtual_methods.push_back(std::move(method));
    return &cursor->virtual_methods.back();
  }
  return nullptr;
}

dexvm::runtime::VClass* HostBridgeResolveClass(
    dexvm::runtime::ClassLinker* linker, dexvm::runtime::VMState*,
    const std::string& descriptor) {
  using dexvm::runtime::ClassStatus;
  using dexvm::runtime::VClass;
  using dexvm::runtime::VField;
  // Concurrency semantics are VM-owned. Native OS primitives are exposed via
  // Vm* seams; java.util.concurrent classes must never execute on host ART.
  if (descriptor.rfind("Ljava/util/concurrent/", 0) == 0) {
    return nullptr;
  }
  {
    bool known = false;
    {
      std::lock_guard<std::mutex> lock(g_host_class_mu);
      known = g_bridge_classes.find(descriptor) != g_bridge_classes.end();
    }
    if (!known && !LoadBridgeMetadataForDescriptor(descriptor)) {
      return nullptr;
    }
  }
  BridgeClassMetadata metadata;
  std::vector<BridgeMethodMetadata*> methods;
  std::vector<BridgeFieldMetadata*> fields;
  {
    std::lock_guard<std::mutex> lock(g_host_class_mu);
    auto found = g_bridge_classes.find(descriptor);
    if (found == g_bridge_classes.end()) return nullptr;
    metadata = found->second;
    auto found_methods = g_bridge_methods.find(descriptor);
    if (found_methods != g_bridge_methods.end()) {
      methods = found_methods->second;
    }
    // 不再合成宿主类不存在的构造器（AOSP 里构造器就是类上真实存在的那些）。
    // 曾对非接口类无条件补 5 个签名（含 (Context, AttributeSet, int, int)），
    // 于是 ViewPager2 这类只有 (Context)/(Context,AttributeSet)/(...,int) 的类
    // 被 inflate 按不存在的 4 参签名去建，宿主 Constructor.newInstance 抛异常，
    // 表现成 "HostUiBridge.createObject threw / host UI bridge failure"。
    auto found_fields = g_bridge_fields.find(descriptor);
    if (found_fields != g_bridge_fields.end()) {
      fields = found_fields->second;
    }
#if defined(__ANDROID__)
    if (descriptor == "Landroid/app/ActivityThread;") {
      __android_log_print(ANDROID_LOG_INFO, "DexVmBridgeClass",
                          "resolve ActivityThread super=%s flags=%u",
                          metadata.super_descriptor.c_str(),
                          metadata.access_flags);
    }
#endif
  }

  VClass* superclass = nullptr;
  if (!metadata.super_descriptor.empty()) {
    superclass = linker->FindClass(metadata.super_descriptor);
  }
  if (superclass == nullptr && (metadata.access_flags & 0x0200u) != 0) {
    superclass = linker->FindClass("Ljava/lang/Object;");
  }
  if (superclass == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "DexVmBridgeClass",
                        "missing superclass=%s for %s",
                        metadata.super_descriptor.c_str(), descriptor.c_str());
#endif
    return nullptr;
  }

  std::vector<VClass*> interfaces;
  for (const auto& interface_descriptor : metadata.interfaces) {
    VClass* interface_class = linker->FindClass(interface_descriptor);
    if (interface_class == nullptr) return nullptr;
    interfaces.push_back(interface_class);
  }

  void* memory = linker->heap()->Alloc(sizeof(VClass), true);
  if (memory == nullptr) return nullptr;
  VClass* klass = new (memory) VClass();
  klass->descriptor = descriptor;
  klass->access_flags = metadata.access_flags;
  klass->super_class = superclass;
  klass->interfaces = std::move(interfaces);
  klass->klass = linker->FindClass("Ljava/lang/Class;");
  VField handle;
  handle.declaring = klass;
  handle.name = "__hostHandle";
  handle.type_descriptor = "J";
  handle.access_flags = 0x0002u;
  handle.offset = superclass->object_size - sizeof(dexvm::runtime::ObjHeader);
  handle.is_static = false;
  klass->instance_fields.push_back(std::move(handle));
  uint32_t next_instance_offset =
      superclass->object_size - sizeof(dexvm::runtime::ObjHeader)
      + sizeof(int64_t);
  for (BridgeFieldMetadata* field_metadata : fields) {
    if (field_metadata == nullptr) continue;
    VField bridged;
    bridged.declaring = klass;
    bridged.name = field_metadata->name;
    bridged.type_descriptor = field_metadata->type_descriptor;
    bridged.access_flags = field_metadata->modifiers;
    bridged.is_static = (field_metadata->modifiers & 0x0008u) != 0;
    bridged.bridge_fn = &HostBridgeFieldAccess;
    bridged.bridge_context = field_metadata;
    if (bridged.is_static) {
      bridged.offset =
          static_cast<uint32_t>(klass->static_storage.size());
      const bool has_value = field_metadata->has_value;
      const int64_t constant = field_metadata->value;
      const char type_code = field_metadata->type_descriptor.empty()
                                 ? 'V'
                                 : field_metadata->type_descriptor[0];
      const std::string text = field_metadata->string_value;
      klass->static_fields.push_back(std::move(bridged));
      klass->static_storage.emplace_back();
      if (has_value) {
        dexvm::runtime::Value& slot = klass->static_storage.back();
        if (type_code == 'F') {
          const int32_t bits = static_cast<int32_t>(constant);
          float parsed = 0.0f;
          std::memcpy(&parsed, &bits, sizeof(parsed));
          slot.f = parsed;
        } else if (type_code == 'D') {
          double parsed = 0.0;
          std::memcpy(&parsed, &constant, sizeof(parsed));
          slot.d = parsed;
        } else if (type_code != 'L') {
          // 字符串常量不在这里分配：建类阶段分配会触发 GC，而类尚未进入
          // class_table（未完成注册），GC 扫描到半成品类会破坏堆。
          // 字符串在首次读时按需分配并缓存在静态槽。
          slot.l = constant;
        }
      }
    } else {
      bridged.offset = next_instance_offset;
      next_instance_offset += sizeof(int64_t);
      klass->instance_fields.push_back(std::move(bridged));
    }
  }
  klass->object_size =
      sizeof(dexvm::runtime::ObjHeader) + next_instance_offset;
  klass->status = ClassStatus::kInitialized;
  auto has_guest_super_method = [&](const BridgeMethodMetadata* metadata) {
    if (metadata == nullptr || metadata->name == "<init>") return false;
    for (VClass* cursor = superclass; cursor != nullptr;
         cursor = cursor->super_class) {
      for (const auto& method : cursor->direct_methods) {
        if (method.name == metadata->name
            && method.param_types == metadata->parameters) {
          return true;
        }
      }
      for (const auto& method : cursor->virtual_methods) {
        if (method.name == metadata->name
            && method.param_types == metadata->parameters) {
          return true;
        }
      }
    }
    return false;
  };
  auto is_widget_rendering_method = [](const std::string& name) {
    return name == "onMeasure" || name == "onLayout" ||
           name == "onDraw" || name == "draw" ||
           name == "dispatchDraw" || name == "onTouchEvent" ||
           name == "onInterceptTouchEvent" ||
           name == "onGenericMotionEvent";
  };
  const bool guest_linear_layout_superclass =
      superclass != nullptr &&
      superclass->descriptor == "Landroid/widget/LinearLayout;";
  // 容量预留：补方法路径（HostEnsureBridgeMethod）会向同一向量追加，若此时扩容
  // 会让 DexCache 里已缓存的 VMethod* 悬空。
  klass->direct_methods.reserve(klass->direct_methods.size() + 256);
  klass->virtual_methods.reserve(klass->virtual_methods.size() + 1024);
  for (BridgeMethodMetadata* method_metadata : methods) {
    if (method_metadata == nullptr) continue;
    // Host inheritance may expose View/ViewGroup methods from the Android
    // context. Those methods already have a Guest implementation and must not
    // shadow it. Only platform-specific rendering callbacks remain host-backed.
    if (has_guest_super_method(method_metadata) &&
        (!is_widget_rendering_method(method_metadata->name) ||
         guest_linear_layout_superclass)) {
      continue;
    }
    bool duplicate = false;
    for (const auto& existing : klass->direct_methods) {
      if (existing.name == method_metadata->name
          && existing.param_types == method_metadata->parameters) {
        duplicate = true;
        break;
      }
    }
    if (duplicate) continue;
    dexvm::runtime::VMethod method;
    method.declaring = klass;
    method.name = method_metadata->name;
    method.param_types = method_metadata->parameters;
    method.return_type = method_metadata->return_type;
    method.shorty.push_back(
        method.return_type.empty() ||
                (method.return_type[0] != 'L' && method.return_type[0] != '[')
            ? (method.return_type.empty() ? 'V' : method.return_type[0])
            : 'L');
    for (const auto& parameter : method.param_types) {
      method.shorty.push_back(
          parameter.empty() ||
                  (parameter[0] != 'L' && parameter[0] != '[')
              ? (parameter.empty() ? 'V' : parameter[0])
              : 'L');
    }
    method.access_flags = method_metadata->modifiers;
    method.bridge_fn =
        reinterpret_cast<void*>(&HostBridgeMethodDefault);
    method.bridge_context = method_metadata;
    const bool direct = method.name == "<init>"
        || (method.access_flags & 0x0008u) != 0
        || (method.access_flags & 0x0002u) != 0;
    if (direct) {
      klass->direct_methods.push_back(std::move(method));
    } else {
      klass->virtual_methods.push_back(std::move(method));
    }
  }
  auto add_default_method =
      [&](const char* name, std::vector<std::string> params,
          const char* return_type) {
        for (const auto& existing : klass->virtual_methods) {
          if (existing.name == name && existing.param_types == params
              && existing.return_type == return_type) {
            return;
          }
        }
        for (const auto& existing : klass->direct_methods) {
          if (existing.name == name && existing.param_types == params
              && existing.return_type == return_type) {
            return;
          }
        }
        dexvm::runtime::VMethod method;
        method.declaring = klass;
        method.name = name;
        method.param_types = std::move(params);
        method.return_type = return_type;
        method.shorty.push_back(
            method.return_type[0] == 'L' || method.return_type[0] == '['
                ? 'L'
                : method.return_type[0]);
        for (const auto& parameter : method.param_types) {
          method.shorty.push_back(
              parameter[0] == 'L' || parameter[0] == '['
                  ? 'L'
                  : parameter[0]);
        }
        method.access_flags = 0x0001u;
        method.bridge_fn =
            reinterpret_cast<void*>(&HostBridgeMethodDefault);
        klass->virtual_methods.push_back(std::move(method));
      };
  if (descriptor == "Landroid/app/Activity;") {
    add_default_method(
        "attach",
        {"Landroid/content/Context;", "Landroid/app/ActivityThread;",
         "Landroid/app/Instrumentation;", "Landroid/content/Intent;"},
        "V");
    add_default_method("onCreate", {"Landroid/os/Bundle;"}, "V");
    add_default_method("onStart", {}, "V");
    add_default_method("onPostCreate", {"Landroid/os/Bundle;"}, "V");
    add_default_method("onResume", {}, "V");
    add_default_method("onPostResume", {}, "V");
    add_default_method("onPause", {}, "V");
    add_default_method("onStop", {}, "V");
    add_default_method("onDestroy", {}, "V");
    add_default_method("getLastNonConfigurationInstance", {},
                       "Ljava/lang/Object;");
    add_default_method("getLastCustomNonConfigurationInstance", {},
                       "Ljava/lang/Object;");
  }
  klass->vtable = superclass->vtable;
  for (auto& method : klass->virtual_methods) {
    klass->vtable.push_back(&method);
  }
  linker->RegisterBuiltinClass(klass);
  return klass;
}

bool HostInvokeText(int64_t handle, const std::string& text,
                    std::string* value, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) {
    *error = "HostViewBridge class not found";
    return false;
  }
  jmethodID set_method = env->functions->GetStaticMethodID(
      env, klass, "setText", "(JLjava/lang/String;)V");
  jmethodID get_method = env->functions->GetStaticMethodID(
      env, klass, "getText", "(J)Ljava/lang/String;");
  jstring input = env->functions->NewStringUTF(env, text.c_str());
  if (set_method == nullptr || get_method == nullptr || input == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge text methods not found";
    return false;
  }
  env->functions->CallStaticVoidMethod(env, klass, set_method, handle, input);
  env->functions->DeleteLocalRef(env, input);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.setText threw";
    return false;
  }
  jstring result = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(env, klass, get_method, handle));
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.getText threw";
    return false;
  }
  if (result == nullptr) {
    *error = "HostUiBridge.getText returned null";
    return false;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, result);
    *error = "HostUiBridge.getText result unreadable";
    return false;
  }
  *value = chars;
  env->functions->ReleaseStringUTFChars(env, result, chars);
  env->functions->DeleteLocalRef(env, result);
  return true;
}

void HostReleaseView(int64_t handle) {
  HostJavaEnv host;
  if (!host.Open()) return;
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) return;
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "releaseButton", "(J)V");
  if (method != nullptr) {
    env->functions->CallStaticVoidMethod(env, klass, method, handle);
  }
  env->functions->ExceptionClear(env);
  env->functions->DeleteLocalRef(env, klass);
}

dexvm::runtime::VMethod* FindHostBridgeMethod(
    dexvm::runtime::VClass* klass, const char* name, size_t arity) {
  for (auto& method : klass->direct_methods) {
    if (method.name == name && method.param_types.size() == arity) return &method;
  }
  return nullptr;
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

// 生命周期阶段 -> 进度行 + 单行 perf_snapshot JSON（NativeRunApkLifecycle /
// NativeRunExam 共用观测器）。JSON 输出每阶段增量与累计耗时，供启动 profiling
// 统一采集；不依赖任何应用身份或专用分支。
void AttachProgressObserver(dexvm::framework::LifecycleDriver& driver,
                            const dexvm::mem::Heap* heap = nullptr,
                            const dexvm::runtime::ClassLinker* linker = nullptr) {
  auto cumulative_us = std::make_shared<int64_t>(0);
  driver.set_observer([cumulative_us, heap, linker](
                          const std::string& phase, bool begin,
                          const dexvm::framework::PhaseRecord* rec) {
    if (begin || rec == nullptr) return;
    if (rec->ok) {
      ProgressAppend("phase " + phase + " ok (" + std::to_string(rec->elapsed_ms) + " ms)");
    } else {
      ProgressAppend("phase " + phase + " FAIL: " + rec->error);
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
              ",\"gc_freed_bytes\":" + std::to_string(heap->gc_freed_bytes());
    }
    if (linker != nullptr) {
      json += ",\"clinit_wait_count\":" + std::to_string(linker->clinit_wait_count()) +
              ",\"clinit_wait_ns\":" + std::to_string(linker->clinit_wait_nanos());
    }
    json += ",\"jit_execs\":" + std::to_string(dexvm::nativevm::A64JitExecutionCount()) +
            ",\"jit_insns\":" + std::to_string(dexvm::nativevm::A64JitInstructionCount()) +
            ",\"jit_blocks\":" + std::to_string(dexvm::nativevm::A64JitCompiledBlockCount()) +
            ",\"jit_fallbacks\":" + std::to_string(dexvm::nativevm::A64JitFallbackCount()) +
            ",\"jit_boundaries\":" + std::to_string(dexvm::nativevm::A64JitBoundaryCount()) +
            ",\"jit_fb_top\":\"" + dexvm::nativevm::A64JitFallbackTopString() + "\"}";
    ProgressAppend(json);
    if (phase == "firstFrame.marked") {
    }
  });
}

dexvm::session::SessionState& ActiveAppSessionState();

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
// 定义于本文件后段（JNI 入口附近）：启动期元数据 dump。
bool DumpBridgeMetadata(const char* apk_path, const char* base_path,
                        std::string* report, std::string* error);

std::string RunApkLifecycleImpl(const char* boot_path, const char* app_path) {
  std::string result;

  do {
    if (boot_path == nullptr || app_path == nullptr) {
      result = "FAIL null path argument";
      break;
    }
    ProgressClear();
    ProgressAppend("target: " + std::string(app_path));
    // 慢方法采样线程已移除：它未 attach 到 ART，却在 std::thread 里直接
    // __android_log_print，会进 ART 的 logger 适配器并崩在
    // __android_log_logd_logger（tombstone #00-#05 全在日志链）。
    // 需要采样时再以 attach 过的线程 + 显式开关重建，不再无条件启动。
    // 引导 VM（docs 03 章 §7；lifecycle_smoke 同款）
    dexvm::session::RuntimeContext runtime;
    dexvm::mem::Heap& heap = runtime.heap;
    dexvm::runtime::InternTable& intern = runtime.intern;
    dexvm::runtime::ClassLinker& linker = runtime.linker;
    std::vector<std::unique_ptr<dexvm::apk::Session>> sessions;
    // uses-library 共享库 jar 的字节所有权（DexFile 借用 Session dex blob 字节，
    // 需存活到 VM 销毁；独立容器避免改变 sessions.back() = 目标 App 的约定）。
    std::vector<std::unique_ptr<dexvm::apk::Session>> shared_lib_sessions;
    std::vector<std::unique_ptr<dexvm::dex::DexFile>> owned_dex;

    // 会话作用域必须在 RegisterFrameworkBuiltins 之前绑定：该函数会按
    // CurrentVMState() 清空本会话的 Resources/ApplicationInfo/PMS 缓存；
    // 若此时尚未绑定新 VMState，就会命中宿主线程残留/active 的旧会话，
    // 把后台驻留应用（例如知乎）的 Context 资源清空。绑定到新建 VMState
    // 后，初始化只作用于即将启动的会话，不影响其他 AppProcess。
    dexvm::runtime::VMState state;
    dexvm::runtime::scope::ScopedHostVMState host_session_scope(&state);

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
            dexvm::apk::Session::Open(legacy_path, &legacy_error);
        if (legacy_session != nullptr) {
          int added = 0;
          for (const auto& blob : legacy_session->dex_blobs()) {
            auto dex = dexvm::dex::DexFile::Open(
                blob.bytes.data(), blob.bytes.size(), &legacy_error);
            if (dex == nullptr) continue;
            linker.AddClassOverlayDexFile(
                dex.get(), {"Ljava/", "Ljavax/", "Lsun/", "Ljdk/"});
            owned_dex.push_back(std::move(dex));
            added++;
          }
          sessions.push_back(std::move(legacy_session));
          ProgressAppend("legacy jdk overlay dexes=" + std::to_string(added));
        } else {
          ProgressAppend("legacy jdk overlay skipped: " + legacy_error);
        }
      }
    }


    dexvm::runtime::RegisterBuiltins(&linker);
    // 对齐 builtin_classes.def 与 RegisterFrameworkBuiltins 的注册面期间，暂时
    // 打开 framework 内建注册：让 AssertBuiltinRegistration 打印完整差异清单。
    // 清单对齐并复验通过后再定稿这条判据。
    const bool bridge_only =
        std::string(boot_path).find("bridge-boot.dex") != std::string::npos;
    if (bridge_only) {
      dexvm::runtime::RegisterBridgeOnlySeams(&linker);
      dexvm::framework::RegisterRenderCanvasBootstrap(&linker);
    } else {
      dexvm::runtime::RegisterFrameworkBuiltins(&linker);
    }
    // 反射借用已停用（用户要求）：不再为缺失类构造宿主反射壳，也不再给借用
    // 方法挂 HostBridgeMethodDefault。类供给只剩 lib（android-base.apk）→
    // app dex 这两级，缺失即 NoClassDefFoundError（Android 单一 ClassLoader
    // 链的语义）。需要恢复借用时把下面两行注册回来即可。
    // linker.SetBridgeClassResolver(&HostBridgeResolveClass);
    // linker.SetBridgeMethodRefresher(&HostEnsureBridgeMethod);
    // 启动线程作用域已在本函数入口绑定到本会话：内部所有 framework/GC/bridge
    // 调用按本 VMState 解析会话数据（不依赖全局 active，避免与后台会话串扰）。
    dexvm::runtime::VMState* previous_active_state = nullptr;
    bool swapped_legacy_active = false;
    auto app_process = dexvm::session::CurrentAppProcess();
    if (app_process != nullptr) {
      dexvm::session::AppProcessManager::Instance().SetVmState(app_process->id, &state);
      state.guest.vm_process_id = app_process->native_pid;
      state.guest.vm_parent_process_id = app_process->virtual_parent_pid;
      state.guest.vm_uid = app_process->native_uid;
      state.guest.vm_child_process_id = app_process->native_pid;
    } else {
      // legacy 单会话（nativeRunApkSession）：宿主 UI 线程没有 TLS，用全局
      // active 兜底解析到本会话；退出时恢复原值。
      previous_active_state = dexvm::runtime::scope::g_active_vm_state.exchange(&state);
      swapped_legacy_active = true;
    }
    state.guest.host_process_id = static_cast<int32_t>(::getpid());
    struct AppProcessStateBinding {
      std::shared_ptr<dexvm::session::AppProcess> process;
      ~AppProcessStateBinding() {
        if (process != nullptr) {
          dexvm::session::AppProcessManager::Instance().SetVmState(process->id, nullptr);
        }
      }
    } app_process_binding{app_process};
    struct LegacyActiveStateRestore {
      dexvm::runtime::VMState* previous = nullptr;
      bool active = false;
      ~LegacyActiveStateRestore() {
        if (active) dexvm::runtime::scope::g_active_vm_state.store(previous);
      }
    } legacy_active_restore{previous_active_state, swapped_legacy_active};
    struct VmSessionDataGuard {
      dexvm::runtime::VMState* state = nullptr;
      ~VmSessionDataGuard() {
        if (state != nullptr) {
          dexvm::jni::UnregisterEnvForState(state);
          dexvm::gc::GcDetach(*state);
          dexvm::runtime::EraseSessionDataFor(state);
        }
      }
    } session_data_guard{&state};
    // 本会话的桥轨 mirror/scene baseline 与 App-mode 身份缓存复位（按当前
    // 会话数据解析，不影响其他后台 AppProcess）。
    dexvm::runtime::ResetGuestExecutionCancel();
    dexvm::bridge::ResetUiBridgeProtocol();
    dexvm::diagnostics::ResetAppModeDeviceContext();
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

    // 反射借用已停用（见上方 SetBridgeClassResolver 注释），启动期宿主类
    // 元数据 dump 不再被任何链接路径消费；此前它会同步解压并扫描整个目标
    // APK 的全部 dex，占据启动关键路径。仅在恢复反射借用解析器时再启用。
    // if (DumpBridgeMetadata(app_path, boot_path, &dump_report, &dump_error)) ...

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
    const std::string host_view_class_map = HostViewClassMapSnapshot();
    if (!host_view_class_map.empty()) {
      int mappings = 1;
      for (char ch : host_view_class_map) {
        if (ch == '\n') mappings++;
      }
      ProgressAppend("host view class map bindings=" +
                     std::to_string(mappings));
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
    // AOSP android:largeHeap：进程可用 Dalvik 堆上限从 heapgrowthlimit
    // (256MB) 提升到 heapmaxsize (512MB)。Guest 堆同时承载 Bitmap 像素等
    // 在 ART 里不计入 Java 堆的内存，按 manifest 声明应用同一预算语义。
    if (app_session->manifest().large_heap) {
      heap.SetCapacity(512ull * 1024 * 1024);
      ProgressAppend("heap largeHeap=1 capacity=512MB");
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
            ProgressAppend(std::string("shared library ") + lib.name +
                           (lib.required ? " missing (required)" : " missing (optional)"));
            continue;
          }
          std::string lib_error;
          auto lib_session = dexvm::apk::Session::Open(jar_path, &lib_error);
          if (lib_session == nullptr || lib_session->dex_blobs().empty()) {
            ProgressAppend(std::string("shared library ") + lib.name + " open failed: " +
                           (lib_session == nullptr ? lib_error : "no dex"));
            continue;
          }
          int lib_dexes = 0;
          for (const auto& blob : lib_session->dex_blobs()) {
            auto dex = dexvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(),
                                                 &error);
            if (dex == nullptr) {
              ProgressAppend(std::string("shared library ") + lib.name + " dex failed: " +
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
            ProgressAppend(std::string("shared library ") + lib.name + " -> " + jar_path +
                           " dexes=" + std::to_string(lib_dexes));
          }
        }
      }
    }

    dexvm::runtime::VObject* app_loader = nullptr;
    {
      dexvm::runtime::VClass* cl = linker.FindClass("Ldalvik/system/PathClassLoader;");
      if (cl == nullptr) cl = linker.FindClass("Ljava/lang/ClassLoader;");
      app_loader = cl != nullptr ? linker.AllocObject(cl) : nullptr;
      if (app_loader == nullptr) {
        result = "FAIL alloc app ClassLoader: " + linker.last_error();
        break;
      }
      linker.loaders().BindObject(app_loader, linker.loaders().default_app());
      dexvm::runtime::InitializeGuestAppClassLoader(state, app_loader, app_path,
                                                    DirName(app_path) + "/nativeLibDir");
      // M5 资源面：APK zip 为 app loader 资源源（META-INF/services 等 entry）
      linker.loaders().default_app()->resource_zips.push_back(app_path);
    }

    // Manifest -> 生命周期配置 -> 驱动全链（S5 失败即停）
    dexvm::framework::LifecycleConfig cfg =
        dexvm::framework::ConfigFromManifest(sessions.back()->manifest());
    g_current_guest_package = cfg.package_name;
    // AOSP ContextImpl 装配：app ApplicationInfo（sourceDir/packageName）与 app
    // Resources 在生命周期之前就位。缺失时 Context.getResources() 直接抛
    // "no Resources installed"，guest 侧 getResources().getDisplayMetrics()
    // 就是 receiver == null 的 NPE。
    if (dexvm::runtime::VClass* ai_cls =
            linker.FindClass("Landroid/content/pm/ApplicationInfo;")) {
      if (dexvm::runtime::VObject* app_info = linker.AllocObject(ai_cls)) {
        auto set_str = [&](const char* name, const std::string& value) {
          if (value.empty()) return;
          dexvm::runtime::VField* field =
              dexvm::runtime::object_access::FindInstanceField(ai_cls, name);
          if (field == nullptr) return;
          dexvm::runtime::VString* text = linker.AllocString(
              std::u16string(value.begin(), value.end()));
          if (text != nullptr) {
            dexvm::runtime::object_access::SetRefField(
                app_info, field->offset,
                reinterpret_cast<dexvm::runtime::ObjHeader*>(text));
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
        dexvm::runtime::SetContextApplicationInfo(app_info);
        dexvm::runtime::VObject* installed_resources =
            dexvm::runtime::AllocResources(state, app_path, cfg.package_name);
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_INFO, "DexVmContextInstall",
                            "appInfo=%p resources=%p apk=%s pkg=%s",
                            static_cast<void*>(app_info),
                            static_cast<void*>(installed_resources), app_path,
                            cfg.package_name.c_str());
#endif
        if (dexvm::runtime::VObject* app_resources = installed_resources) {
          dexvm::runtime::SetContextResources(app_resources);
          if (state.heap != nullptr) state.heap->Pin(app_resources);
        }
      }
    }
    dexvm::framework::LifecycleDriver driver(state, app_loader);
    AttachProgressObserver(driver, &heap, &linker);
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

// 宿主借用 Context（nativeCreateAppProcess 传入）——只存不用：宿主对象/宿主 API
// 需要真 android.content.Context 时有个锚点可借，但它绝不参与 guest 语义。guest 的
// Context 永远是 lib 的 ContextImpl/VmContext（见 lifecycle_driver 的 base context）。
jobject g_app_process_host_context = nullptr;

jint NativeCreateAppProcess(JNIEnv* env, jclass, jobject host_context,
                            jstring runtime_dex_path, jstring apk_path) {
  // 借用锚点：仅保管 global ref，不替换/不注入 guest 的任何 Context 语义。
  if (host_context != nullptr) {
    jobject global = static_cast<jobject>(
        env->functions->NewGlobalRef(env, host_context));
    if (global != nullptr) {
      if (g_app_process_host_context != nullptr) {
        env->functions->DeleteGlobalRef(env, g_app_process_host_context);
      }
      g_app_process_host_context = global;
    }
    // 借用能力接线：类元数据解析用这个 Context 的 ClassLoader。
    HostInstallBorrowClassLoader(env, host_context);
  }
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
    process->session.self_exited = false;
    process->session.relaunch_requested = false;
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

jboolean NativeAppProcessSelfExited(JNIEnv*, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return JNI_FALSE;
  std::lock_guard<std::mutex> lk(process->session.mu);
  return process->session.self_exited ? JNI_TRUE : JNI_FALSE;
}

jboolean NativeAppProcessRelaunchRequested(JNIEnv*, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return JNI_FALSE;
  std::lock_guard<std::mutex> lk(process->session.mu);
  return process->session.relaunch_requested ? JNI_TRUE : JNI_FALSE;
}

void NativeStopAppProcess(JNIEnv*, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return;
  if (process->vm_state != nullptr) {
    dexvm::runtime::RequestGuestExecutionCancelForState(process->vm_state);
  }
  std::lock_guard<std::mutex> lk(process->session.mu);
  process->session.stop_requested = true;
}

// 多会话后台驻留：切走时协作挂起该会话 guest 线程（保留全部 VM/UI 状态），
// 切回时恢复执行；不停止进程、不销毁 AppProcess。
void NativeSuspendAppProcess(JNIEnv*, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr || process->vm_state == nullptr) return;
  dexvm::runtime::GuestSessionSuspend(
      static_cast<dexvm::runtime::VMState*>(process->vm_state));
}

void NativeResumeAppProcess(JNIEnv*, jclass, jint id) {
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr || process->vm_state == nullptr) return;
  dexvm::runtime::GuestSessionResume(
      static_cast<dexvm::runtime::VMState*>(process->vm_state));
}

void NativeReleaseAppProcess(JNIEnv* env, jclass, jint id) {
  dexvm::runtime::ApplyPendingContextPermissionRevocations();
  dexvm::session::AppProcessManager::Instance().Release(id);
  // 借用锚点随进程释放（global ref 不留给已销毁的宿主 Activity）。
  if (g_app_process_host_context != nullptr) {
    env->functions->DeleteGlobalRef(env, g_app_process_host_context);
    g_app_process_host_context = nullptr;
  }
}

// 切换面板运行统计：[0]=ok, [1]=堆已用字节, [2]=堆上限字节,
// [3]=CPU 占用（0.1% 单位，例如 15 表示 1.5%）。CPU 由该 AppProcess 的
// guest OS 线程 CPU 时间（/proc/self/task/<tid>/stat utime+stime）差值采样。
jlongArray NativeGetAppProcessStats(JNIEnv* env, jclass, jint id) {
  uint64_t heap_used = 0;
  uint64_t heap_capacity = 0;
  int32_t cpu_deci_percent = 0;
  const bool ok = dexvm::session::AppProcessManager::Instance().QueryMetrics(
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
  auto process = dexvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return;
  std::lock_guard<std::mutex> lk(process->session.mu);
  // 切回该会话/窗口尺寸变化：丢弃队列里属于其他进程基线或旧尺寸的残留 patch，
  // 由 reset_ui 重新导出全量 Scene；否则宿主在 reset 帧到达前会先应用旧 patch。
  process->session.frames.clear();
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

// 启动期元数据 dump（宿主线程，HostJavaVM 已就绪）：扫描 app dex 的类/方法/字段
// 引用 -> 宿主反射读结构（Class.forName + getDeclared*）-> 写入全局元数据表。
// 之后 VM 线程构造借用类只查表，不再触达 JNI。
bool DumpBridgeMetadata(const char* apk_path, const char* base_path,
                        std::string* report, std::string* error) {
  BridgeDemand demand;
  if (!ScanBridgeDemand(apk_path, base_path, &demand, error)) return false;
  std::string class_names;
  for (const auto& name : demand.classes) {
    if (!class_names.empty()) class_names.push_back('\n');
    class_names += name;
  }
  std::string host_report;
  if (!HostResolveScannedClasses(class_names, &host_report, error)) {
    host_report = "host-resolution-failed=" + *error;
  }
  std::string metadata;
  if (HostDescribeScannedClasses(class_names, &metadata, error)) {
    ParseBridgeClassMetadata(metadata);
  } else {
    host_report += " metadata-failed=" + *error;
  }
  std::string method_references;
  for (const auto& reference : demand.method_references) {
    if (!method_references.empty()) method_references.push_back('\n');
    method_references += reference;
  }
  std::string method_metadata;
  if (HostDescribeScannedMethods(method_references, &method_metadata, error)) {
    ParseBridgeMethodMetadata(method_metadata);
  } else {
    host_report += " method-metadata-failed=" + *error;
  }
  std::string field_references;
  for (const auto& reference : demand.field_references) {
    if (!field_references.empty()) field_references.push_back('\n');
    field_references += reference;
  }
  std::string field_metadata;
  if (HostDescribeScannedFields(field_references, &field_metadata, error)) {
    ParseBridgeFieldMetadata(field_metadata);
    host_report += " fieldConstants=" +
                   std::to_string(BridgeStaticConstantCount());
  } else {
    host_report += " field-metadata-failed=" + *error;
  }
  *report = "OK bridge-demand classes=" + std::to_string(demand.classes.size()) +
            " methods=" + std::to_string(demand.methods) +
            " fields=" + std::to_string(demand.fields) +
            " metadata=" + std::to_string(g_bridge_classes.size()) +
            " methodMetadata=" + std::to_string(g_bridge_method_storage.size()) +
            " fieldMetadata=" + std::to_string(g_bridge_field_storage.size()) +
            " " + host_report;
  return true;
}

jstring NativeInspectBridgeDemand(JNIEnv* env, jclass, jstring apk_path,
                                  jstring base_path) {
  if (apk_path == nullptr || base_path == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL null APK path");
  }
  // 启动期 dump 在 nativeCreateAppProcess 之前执行，此时 HostJavaVM 尚未设置；
  // 这里自行取并登记，否则 describe 一律 host JavaVM unavailable。
  {
    JavaVM* host_vm = nullptr;
    env->functions->GetJavaVM(env, &host_vm);
    if (host_vm != nullptr) {
      dexvm::runtime::SetHostJavaVM(reinterpret_cast<void*>(host_vm));
    }
  }
  const char* path = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  const char* base = env->functions->GetStringUTFChars(env, base_path, nullptr);
  if (path == nullptr || base == nullptr) {
    if (path != nullptr) env->functions->ReleaseStringUTFChars(env, apk_path, path);
    if (base != nullptr) env->functions->ReleaseStringUTFChars(env, base_path, base);
    return env->functions->NewStringUTF(env, "FAIL unreadable APK path");
  }
  BridgeDemand demand;
  std::string error;
  const bool scanned = ScanBridgeDemand(path, base, &demand, &error);
  env->functions->ReleaseStringUTFChars(env, apk_path, path);
  env->functions->ReleaseStringUTFChars(env, base_path, base);
  if (!scanned) {
    std::string report = "FAIL bridge-demand " + error;
    ProgressAppend(report);
    return env->functions->NewStringUTF(env, report.c_str());
  }

  std::string class_names;
  for (const auto& name : demand.classes) {
    if (!class_names.empty()) class_names.push_back('\n');
    class_names += name;
  }
  std::string host_report;
  if (!HostResolveScannedClasses(class_names, &host_report, &error)) {
    host_report = "host-resolution-failed=" + error;
  }
  std::string metadata;
  if (HostDescribeScannedClasses(class_names, &metadata, &error)) {
    ParseBridgeClassMetadata(metadata);
  } else {
    host_report += " metadata-failed=" + error;
  }
  std::string method_references;
  for (const auto& reference : demand.method_references) {
    if (!method_references.empty()) method_references.push_back('\n');
    method_references += reference;
  }
  std::string method_metadata;
  if (HostDescribeScannedMethods(
          method_references, &method_metadata, &error)) {
    ParseBridgeMethodMetadata(method_metadata);
  } else {
    host_report += " method-metadata-failed=" + error;
  }
  std::string field_references;
  for (const auto& reference : demand.field_references) {
    if (!field_references.empty()) field_references.push_back('\n');
    field_references += reference;
  }
  std::string field_metadata;
  if (HostDescribeScannedFields(
          field_references, &field_metadata, &error)) {
    ParseBridgeFieldMetadata(field_metadata);
  } else {
    host_report += " field-metadata-failed=" + error;
  }
  std::string report =
      "OK bridge-demand classes=" + std::to_string(demand.classes.size()) +
      " methods=" + std::to_string(demand.methods) +
      " fields=" + std::to_string(demand.fields) +
      " metadata=" + std::to_string(g_bridge_classes.size()) +
      " methodMetadata=" + std::to_string(g_bridge_method_storage.size()) +
      " fieldMetadata=" + std::to_string(g_bridge_field_storage.size()) +
      " " + host_report;
  ProgressAppend(report);
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "DexVmBridgeDemand", "%s",
                      report.c_str());
#endif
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

void NativeSetHostViewClassMap(JNIEnv* env, jclass, jstring encoded) {
  std::string value;
  if (encoded != nullptr) {
    const char* chars = env->functions->GetStringUTFChars(env, encoded, nullptr);
    if (chars != nullptr) {
      value = chars;
      env->functions->ReleaseStringUTFChars(env, encoded, chars);
    }
  }
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  g_host_view_class_map = std::move(value);
}

const JNINativeMethod kMethods[] = {
    {"nativeVmVersion", "()Ljava/lang/String;",
     reinterpret_cast<void*>(dexvm::contract::NativeVmVersion)},
    {"nativeSetHostClassSource", "(Ljava/lang/String;Ljava/lang/String;)V",
     reinterpret_cast<void*>(NativeSetHostClassSource)},
    {"nativeInspectBridgeDemand",
     "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeInspectBridgeDemand)},
    {"nativeGetRunProgress", "()Ljava/lang/String;",
     reinterpret_cast<void*>(dexvm::contract::NativeGetRunProgress)},
    {"nativeClearRunProgress", "()V",
     reinterpret_cast<void*>(dexvm::contract::NativeClearRunProgress)},
    {"nativeSetHostValues", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(dexvm::contract::NativeSetHostValues)},
    {"nativeRunApkSession", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunApkSession)},
    {"nativeCreateAppProcess",
     "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)I",
     reinterpret_cast<void*>(NativeCreateAppProcess)},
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
     reinterpret_cast<void*>(dexvm::contract::NativePollAppProcessFrames)},
    {"nativeSessionPollFrames", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativeSessionPollFrames)},
    {"nativeFontNextRequest", "()J",
     reinterpret_cast<void*>(dexvm::contract::NativeFontNextRequest)},
    {"nativeFontOp", "(J)I",
     reinterpret_cast<void*>(dexvm::contract::NativeFontOp)},
    {"nativeFontStyle", "(J)I",
     reinterpret_cast<void*>(dexvm::contract::NativeFontStyle)},
    {"nativeFontSize", "(J)F",
     reinterpret_cast<void*>(dexvm::contract::NativeFontSize)},
    {"nativeFontBase", "(J)J",
     reinterpret_cast<void*>(dexvm::contract::NativeFontBase)},
    {"nativeFontString", "(J)Ljava/lang/String;",
     reinterpret_cast<void*>(dexvm::contract::NativeFontString)},
    {"nativeFontText", "(J)Ljava/lang/String;",
     reinterpret_cast<void*>(dexvm::contract::NativeFontText)},
    {"nativeFontComplete", "(JJF[IZ)V",
     reinterpret_cast<void*>(dexvm::contract::NativeFontComplete)},
    {"nativeFontColor", "(J)I",
     reinterpret_cast<void*>(dexvm::contract::NativeFontColor)},
    {"nativeFontAlign", "(J)I",
     reinterpret_cast<void*>(dexvm::contract::NativeFontAlign)},
    {"nativeFontX", "(J)F",
     reinterpret_cast<void*>(dexvm::contract::NativeFontX)},
    {"nativeFontY", "(J)F",
     reinterpret_cast<void*>(dexvm::contract::NativeFontY)},
    {"nativeFontWidth", "(J)I",
     reinterpret_cast<void*>(dexvm::contract::NativeFontWidth)},
    {"nativeFontHeight", "(J)I",
     reinterpret_cast<void*>(dexvm::contract::NativeFontHeight)},
    {"nativeFontScaleX", "(J)F",
     reinterpret_cast<void*>(dexvm::contract::NativeFontScaleX)},
    {"nativeFontCompletePixels", "(J[III)V",
     reinterpret_cast<void*>(dexvm::contract::NativeFontCompletePixels)},
    {"nativeSkiaPathNextRequest", "()J",
     reinterpret_cast<void*>(dexvm::contract::NativeSkiaPathNextRequest)},
    {"nativeSkiaPathRequest", "(J)[B",
     reinterpret_cast<void*>(dexvm::contract::NativeSkiaPathRequest)},
    {"nativeSkiaPathComplete", "(J[B)V",
     reinterpret_cast<void*>(dexvm::contract::NativeSkiaPathComplete)},
    {"nativeGetStartingWindow", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativeGetStartingWindow)},
    {"nativeSessionStop", "()V",
     reinterpret_cast<void*>(dexvm::contract::NativeSessionStop)},
    {"nativeSessionIsRunning", "()Z",
     reinterpret_cast<void*>(dexvm::contract::NativeSessionIsRunning)},
    {"nativeSetGuestTrace", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(dexvm::contract::NativeSetGuestTrace)},
    {"nativeSetGuestWindowSize", "(II)V",
     reinterpret_cast<void*>(dexvm::contract::NativeSetGuestWindowSize)},
    {"nativeTlsTake", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativeTlsTake)},
    {"nativeTlsReply", "(JIJ[B)V",
     reinterpret_cast<void*>(dexvm::contract::NativeTlsReply)},
    {"nativeSensorSetList", "(Ljava/lang/String;)V",
     reinterpret_cast<void*>(dexvm::contract::NativeSensorSetList)},
    {"nativeSensorPush", "(I[FJ)V",
     reinterpret_cast<void*>(dexvm::contract::NativeSensorPush)},
    {"nativeNotificationTake", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativeNotificationTake)},
    {"nativeToastTake", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativeToastTake)},
    {"nativeUiTake", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativeUiTake)},
    {"nativeUiApplied", "(IZ)V",
     reinterpret_cast<void*>(dexvm::contract::NativeUiApplied)},
    {"nativeDispatchTouch", "(IIJJ[F[F[IIII)V",
     reinterpret_cast<void*>(dexvm::contract::NativeDispatchTouch)},
    {"nativeTakeOverscroll", "()[I",
     reinterpret_cast<void*>(dexvm::contract::NativeTakeOverscroll)},
    {"nativeDispatchKeyEvent", "(IIIJJIIIII)V",
     reinterpret_cast<void*>(dexvm::contract::NativeDispatchKeyEvent)},
    {"nativeDispatchGenericMotion", "(IJJ[FIII)V",
     reinterpret_cast<void*>(dexvm::contract::NativeDispatchGenericMotion)},
    {"nativeDispatchWebViewEvent",
     "(IILjava/lang/String;Ljava/lang/String;Ljava/lang/String;I)V",
     reinterpret_cast<void*>(dexvm::contract::NativeDispatchWebViewEvent)},
    {"nativeDispatchImeText", "(ILjava/lang/String;III)V",
     reinterpret_cast<void*>(dexvm::contract::NativeDispatchImeText)},
    {"nativeDispatchImeAction", "(II)V",
     reinterpret_cast<void*>(dexvm::contract::NativeDispatchImeAction)},
    {"nativeRequestUiSnapshot", "()V",
     reinterpret_cast<void*>(dexvm::contract::NativeRequestUiSnapshot)},
    {"nativePopupTake", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativePopupTake)},
    {"nativeSqliteTake", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativeSqliteTake)},
    {"nativeSqliteComplete", "(J[B)V",
     reinterpret_cast<void*>(dexvm::contract::NativeSqliteComplete)},
    {"nativeRunTlsSelfTest", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunTlsSelfTest)},
    {"nativeRunExam", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(dexvm::contract::NativeRunExam)},
};

}  // namespace

namespace dexvm::runtime {

// ---- VmHostView 通道：lib View -> 宿主真 View ----
//
// 语义分工与旧实现一致：类、字段、公开语义都留在 guest 的 View/TextView；
// 这里只承载“必须存在一个真实宿主控件”的那部分（创建 / 设文本 / 读文本 / 释放）。

namespace {

std::u16string HostBridgeUtf8ToWide(const std::string& utf8) {
  std::u16string out;
  out.reserve(utf8.size());
  size_t i = 0;
  while (i < utf8.size()) {
    const unsigned char c = static_cast<unsigned char>(utf8[i]);
    uint32_t cp = 0;
    size_t extra = 0;
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F;
      extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F;
      extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07;
      extra = 3;
    } else {
      i++;
      continue;
    }
    if (i + extra >= utf8.size() + 1 && extra != 0) break;
    bool valid = true;
    for (size_t k = 1; k <= extra; k++) {
      if (i + k >= utf8.size()) {
        valid = false;
        break;
      }
      cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
    }
    if (!valid) break;
    i += extra + 1;
    if (cp <= 0xFFFF) {
      out.push_back(static_cast<char16_t>(cp));
    } else {
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
    }
  }
  return out;
}

}  // namespace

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
      __android_log_print(ANDROID_LOG_INFO, "DexVmHostView",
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
  std::string name = state.guest.current_process_name;
  if (name.empty()) name = g_current_guest_package;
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
    value = static_cast<dexvm::runtime::VString*>(args[2].ref)->ToModifiedUtf8();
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
          "com.dexvm.host.scene.WebViewDialogBridge", "resolveJsResult",
          "(IILjava/lang/String;)V", encoded, &result, &error)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "DexVmWebView",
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
          "com.dexvm.host.platform.HostUiBridge",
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
          "com.dexvm.host.platform.HostUiBridge",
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
    DEXVM_VERBOSE_LOGI("DexVmInflate",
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
        "com.dexvm.host.platform.HostUiBridge", "setTextStyle", "(JI)V",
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

}  // namespace dexvm::runtime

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

// Scrollable 语义回灌入队：宿主本地 viewport 手势/fling 结束后，把最终
// scrollTo(x,y) 写回 guest View（view.scrollOffset 的语义 owner）。
extern "C" __attribute__((visibility("default"))) bool DexVmSessionEnqueueScroll(
    uint32_t object_id, int32_t x, int32_t y) {
  if (object_id == 0) return false;
  std::lock_guard<std::mutex> lk(g_session_state.mu);
  if (!g_session_state.active) return false;
  g_session_state.pending_scroll_object = object_id;
  g_session_state.pending_scroll_x = x;
  g_session_state.pending_scroll_y = y;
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
      env, "com/dexvm/host/platform/HostUiBridge");
  if (ui_bridge != nullptr) {
    g_host_bridge_class = static_cast<jclass>(
        env->functions->NewGlobalRef(env, ui_bridge));
    env->functions->DeleteLocalRef(env, ui_bridge);
  } else {
    env->functions->ExceptionClear(env);
  }
  jclass object_bridge = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostObjectBridge");
  if (object_bridge == nullptr) return JNI_ERR;
  g_host_object_bridge_class = static_cast<jclass>(
      env->functions->NewGlobalRef(env, object_bridge));
  env->functions->DeleteLocalRef(env, object_bridge);
  if (g_host_object_bridge_class == nullptr) return JNI_ERR;
  jclass resolver = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostClassResolver");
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
