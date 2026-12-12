// JNI contract：libdexvm.so 对 App 唯一导出面（docs 01 章 §3）
//
// 注意：本 TU 用 "guest_jni/jni_env.h"（guest JNI 全面）替代系统 <jni.h>
// （jni_env.h 与 <jni.h> 同 TU 互斥）。ABI 面与真实 jni.h 完整布局兼容：
// 宿主 ART 传入的真实 JNIEnv*/JavaVM* 按 _JNIEnv/_JavaVM 首成员 functions
// 指针位型对接（tools/jni_full_tests.sh 槽位校验），故宿主 contract 面与
// guest JNI 面可在同一 TU 共存；C 调用风格 env->functions->X(env, ...)。
#include <dlfcn.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/ucontext.h>  // ucontext_t/寄存器位型（<ucontext.h> 在 macOS 需 _XOPEN_SOURCE）
#include <unistd.h>        // access/unlink（设备验证探针 marker）

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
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
#include "core/framework_builtins.h"
#include "core/framework_dialog.h"
#include "core/gc.h"
#include "core/guest_metrics.h"
#include "core/guest_view_text.h"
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
    if (vm->functions->AttachCurrentThread(vm, &env, nullptr) != JNI_OK) {
      env = nullptr;
      return false;
    }
    attached = true;
    return env != nullptr;
  }

  ~HostJavaEnv() {
    if (attached && vm != nullptr) vm->functions->DetachCurrentThread(vm);
  }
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
  jclass klass = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostUiBridge");
  if (klass == nullptr) {
    env->functions->ExceptionClear(env);
    return false;
  }
  *out = klass;
  return true;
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
  jclass klass = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostObjectBridge");
  if (klass == nullptr) {
    env->functions->ExceptionClear(env);
    return false;
  }
  *out = klass;
  return true;
}


bool HostCreateView(const std::string& guest_name, int64_t* handle,
                    std::string* error) {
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
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "createView", "(Ljava/lang/String;)J");
  jstring name = env->functions->NewStringUTF(env, guest_name.c_str());
  if (method == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    if (name != nullptr) env->functions->DeleteLocalRef(env, name);
    *error = "HostUiBridge.createView not found";
    return false;
  }
  if (name == nullptr) {
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.createView class name unavailable";
    return false;
  }
  jlong value = env->functions->CallStaticLongMethod(env, klass, method, name);
  env->functions->DeleteLocalRef(env, name);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.createView threw";
    return false;
  }
  if (value == 0) {
    *error = "HostViewBridge.createView returned null handle";
    return false;
  }
  *handle = static_cast<int64_t>(value);
  return true;
}

bool HostBindActivity(const std::string& guest_name, int64_t* handle,
                      std::string* error) {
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
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "bindActivity", "()J");
  if (method == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.bindActivity not found";
    return false;
  }
  jlong value = env->functions->CallStaticLongMethod(env, klass, method);
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.bindActivity threw";
    return false;
  }
  if (value == 0) {
    *error = "HostViewBridge.bindActivity returned null handle";
    return false;
  }
  *handle = static_cast<int64_t>(value);
  return true;
}

bool HostInvokeActivity(int64_t handle, const std::string& method_name,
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
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "activityClassName", "(J)Ljava/lang/String;");
  if (method == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, klass);
    *error = "HostUiBridge.activityClassName not found";
    return false;
  }
  jstring result = static_cast<jstring>(
      env->functions->CallStaticObjectMethod(env, klass, method, handle));
  env->functions->DeleteLocalRef(env, klass);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    *error = "HostUiBridge.activityClassName threw";
    return false;
  }
  if (result == nullptr) {
    *error = "HostViewBridge.invokeActivity returned null";
    return false;
  }
  const char* chars = env->functions->GetStringUTFChars(env, result, nullptr);
  if (chars == nullptr) {
    env->functions->ExceptionClear(env);
    env->functions->DeleteLocalRef(env, result);
    *error = "HostViewBridge.invokeActivity result unreadable";
    return false;
  }
  *value = chars;
  env->functions->ReleaseStringUTFChars(env, result, chars);
  env->functions->DeleteLocalRef(env, result);
  return true;
}

void HostReleaseActivity(int64_t handle) {
  HostJavaEnv host;
  if (!host.Open()) return;
  JNIEnv* env = host.env;
  jclass klass = nullptr;
  if (!HostBridgeClass(env, &klass)) return;
  jmethodID method = env->functions->GetStaticMethodID(
      env, klass, "releaseActivity", "(J)V");
  if (method != nullptr) {
    env->functions->CallStaticVoidMethod(env, klass, method, handle);
  }
  env->functions->ExceptionClear(env);
  env->functions->DeleteLocalRef(env, klass);
}

bool HostResolveScannedClasses(const std::string& class_names,
                               std::string* report, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostClassResolver");
  if (klass == nullptr) {
    env->functions->ExceptionClear(env);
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

bool HostDescribeScannedClasses(const std::string& class_names,
                                std::string* report, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostClassResolver");
  if (klass == nullptr) {
    env->functions->ExceptionClear(env);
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

bool HostClassResolverStringCall(const char* method_name,
                                 const std::string& input,
                                 std::string* out, std::string* error) {
  HostJavaEnv host;
  if (!host.Open()) {
    *error = "host JavaVM unavailable";
    return false;
  }
  JNIEnv* env = host.env;
  jclass klass = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostClassResolver");
  if (klass == nullptr) {
    env->functions->ExceptionClear(env);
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
  jclass klass = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostClassResolver");
  if (klass == nullptr) {
    env->functions->ExceptionClear(env);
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
  jclass klass = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostClassResolver");
  if (klass == nullptr) {
    env->functions->ExceptionClear(env);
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

struct HostThreadTask {
  std::function<bool()> fn;
  bool result = false;
};

void* HostThreadEntry(void* raw) {
  auto* task = static_cast<HostThreadTask*>(raw);
  task->result = task->fn();
  return nullptr;
}

bool RunOnHostThread(std::function<bool()> fn) {
  HostThreadTask task{std::move(fn), false};
  pthread_attr_t attributes;
  if (pthread_attr_init(&attributes) != 0) return false;
  pthread_attr_setstacksize(&attributes, 16u * 1024u * 1024u);
  pthread_t thread;
  const int created =
      pthread_create(&thread, &attributes, HostThreadEntry, &task);
  pthread_attr_destroy(&attributes);
  if (created != 0) return false;
  pthread_join(thread, nullptr);
  return task.result;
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
    env->functions->ExceptionClear(env);
    *error = "HostViewBridge.invokeObject threw";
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
          int32_t value = 0;
          if (array != nullptr && index >= 0 && index < array->length) {
            std::memcpy(&value,
                        array->data() + static_cast<size_t>(index) * 8,
                        sizeof(value));
          }
          return value;
        };
        auto float_slot = [](dexvm::runtime::VArray* array, int32_t index) {
          float value = 0.0f;
          if (array != nullptr && index >= 0 && index < array->length) {
            std::memcpy(&value,
                        array->data() + static_cast<size_t>(index) * 8,
                        sizeof(value));
          }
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
          const uint8_t* slot =
              array->data() + static_cast<size_t>(index) * 8;
          switch (type[1]) {
            case 'Z': {
              bool value = false;
              std::memcpy(&value, slot, sizeof(value));
              element = value ? "z:true" : "z:false";
              break;
            }
            case 'B': {
              int8_t value = 0;
              std::memcpy(&value, slot, sizeof(value));
              element = "b:" + std::to_string(value);
              break;
            }
            case 'C': {
              uint16_t value = 0;
              std::memcpy(&value, slot, sizeof(value));
              element = "c:" + std::to_string(value);
              break;
            }
            case 'S': {
              int16_t value = 0;
              std::memcpy(&value, slot, sizeof(value));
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
        *encoded +=
            static_cast<dexvm::runtime::VString*>(args[i].ref)->ToModifiedUtf8();
      } else if (args[i].ref->klass != nullptr &&
                 args[i].ref->klass->descriptor == "Ljava/lang/String;") {
        // A Guest String remains a String when passed through a wider
        // Object/CharSequence parameter. Project it at the host boundary
        // instead of degrading it to an opaque Guest-object proxy.
        *encoded += "s:";
        *encoded +=
            static_cast<dexvm::runtime::VString*>(args[i].ref)->ToModifiedUtf8();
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

bool ClassNameEndsWith(const std::string& name, const char* suffix) {
  const size_t suffix_len = std::strlen(suffix);
  return name.size() >= suffix_len &&
         name.compare(name.size() - suffix_len, suffix_len, suffix) == 0;
}

// 只有输入（IME）与视频/表面节点允许创建宿主真 View；其余 View 节点不再创建。
bool IsHostViewCreationAllowed(const std::string& class_name) {
  return ClassNameEndsWith(class_name, "EditText") ||
         ClassNameEndsWith(class_name, "TextInputEditText") ||
         ClassNameEndsWith(class_name, "AutoCompleteTextView") ||
         ClassNameEndsWith(class_name, "SurfaceView") ||
         ClassNameEndsWith(class_name, "TextureView") ||
         ClassNameEndsWith(class_name, "VideoView");
}

bool IsGuestViewObject(dexvm::runtime::VObject* object) {
  if (object == nullptr) return false;
  for (dexvm::runtime::VClass* cursor = object->klass; cursor != nullptr;
       cursor = cursor->super_class) {
    if (cursor->descriptor == "Landroid/view/View;") return true;
  }
  return false;
}

// 反射仍是通用原生类加载设施：非 View 类照旧创建宿主对象。
bool ShouldCreateHostObject(dexvm::runtime::VObject* self,
                            const std::string& class_name) {
  if (!IsGuestViewObject(self)) return true;
  return IsHostViewCreationAllowed(class_name);
}

// 无宿主对象时，桥接字段回落 guest 侧槽位，避免抛异常并保留 guest 可见状态。
bool GuestFieldAccessFallback(dexvm::runtime::VObject* receiver,
                              dexvm::runtime::VField* field, bool is_get,
                              dexvm::runtime::Value* value) {
  if (receiver == nullptr || field == nullptr || value == nullptr) return false;
  const std::string& type = field->type_descriptor;
  if (type.empty()) return false;
  const uint32_t offset = field->offset;
  const char prefix = type[0];
  if (is_get) {
    switch (prefix) {
      case 'Z':
      case 'B':
      case 'C':
      case 'S':
      case 'I':
        value->l = static_cast<int64_t>(
            dexvm::runtime::object_access::GetIField(receiver, offset));
        return true;
      case 'J':
        value->l = dexvm::runtime::object_access::GetLField(receiver, offset);
        return true;
      case 'F':
        value->l = 0;
        value->f = dexvm::runtime::object_access::GetFField(receiver, offset);
        return true;
      case 'D': {
        double stored = 0.0;
        std::memcpy(&stored, receiver->field_data() + offset, sizeof(stored));
        value->d = stored;
        return true;
      }
      case 'L':
      case '[':
        value->ref =
            dexvm::runtime::object_access::GetRefField(receiver, offset);
        return true;
      default:
        return false;
    }
  }
  switch (prefix) {
    case 'Z':
    case 'B':
    case 'C':
    case 'S':
    case 'I':
      dexvm::runtime::object_access::SetIField(receiver, offset, value->i);
      return true;
    case 'J':
      dexvm::runtime::object_access::SetLField(receiver, offset, value->l);
      return true;
    case 'F':
      dexvm::runtime::object_access::SetFField(receiver, offset, value->f);
      return true;
    case 'D':
      std::memcpy(receiver->field_data() + offset, &value->d, sizeof(double));
      return true;
    case 'L':
    case '[':
      dexvm::runtime::object_access::SetRefField(receiver, offset, value->ref);
      return true;
    default:
      return false;
  }
}

// ---- guest 侧影子文本状态（停建宿主 View 后的文本来源）----
struct GuestViewTextState {
  std::u16string text;
  bool has_text = false;
  float text_size = 0.0f;
  bool has_text_size = false;
  int32_t text_color = 0;
  bool has_text_color = false;
  std::u16string title;
  bool has_title = false;
  std::u16string subtitle;
  bool has_subtitle = false;
};

std::unordered_map<dexvm::runtime::VObject*, GuestViewTextState> g_guest_view_text;
std::mutex g_guest_view_text_mu;

GuestViewTextState LoadGuestViewText(dexvm::runtime::VObject* view) {
  GuestViewTextState state;
  if (view == nullptr) return state;
  std::lock_guard<std::mutex> lock(g_guest_view_text_mu);
  auto found = g_guest_view_text.find(view);
  if (found != g_guest_view_text.end()) state = found->second;
  return state;
}

template <typename Mutate>
void MutateGuestViewText(dexvm::runtime::VObject* view, Mutate&& mutate) {
  if (view == nullptr) return;
  std::lock_guard<std::mutex> lock(g_guest_view_text_mu);
  mutate(g_guest_view_text[view]);
}

std::string GuestUtf16ToUtf8(const std::u16string& text) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    uint32_t code = text[i];
    if (code >= 0xD800 && code <= 0xDBFF && i + 1 < text.size()) {
      const uint32_t low = text[i + 1];
      if (low >= 0xDC00 && low <= 0xDFFF) {
        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        ++i;
      }
    }
    if (code < 0x80) {
      out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (code >> 6)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (code >> 12)));
      out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (code >> 18)));
      out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
  }
  return out;
}

std::u16string GuestCharSequenceToUtf16(dexvm::runtime::VMState& state,
                                        dexvm::runtime::ObjHeader* ref) {
  if (ref == nullptr) return {};
  if (ref->klass != nullptr && ref->klass->descriptor == "Ljava/lang/String;") {
    auto* text = static_cast<dexvm::runtime::VString*>(ref);
    return std::u16string(reinterpret_cast<const char16_t*>(text->chars()), static_cast<size_t>(text->length));
  }
  // 非 String 的 CharSequence：调 guest toString()，失败按空串处理且不外抛。
  for (dexvm::runtime::VClass* cursor = ref->klass; cursor != nullptr;
       cursor = cursor->super_class) {
    for (auto& candidate : cursor->direct_methods) {
      if (candidate.name != "toString" || !candidate.param_types.empty() ||
          candidate.code == nullptr || candidate.IsStatic()) {
        continue;
      }
      dexvm::runtime::ObjHeader* saved = state.pending_exception;
      state.pending_exception = nullptr;
      dexvm::runtime::Value receiver{};
      receiver.ref = ref;
      dexvm::runtime::Value result{};
      const bool invoked = dexvm::runtime::InvokeMethod(
          state, &candidate, &receiver, 1, &result);
      state.pending_exception = saved;
      if (invoked && result.ref != nullptr && result.ref->klass != nullptr &&
          result.ref->klass->descriptor == "Ljava/lang/String;") {
        auto* text = static_cast<dexvm::runtime::VString*>(result.ref);
        return std::u16string(reinterpret_cast<const char16_t*>(text->chars()), static_cast<size_t>(text->length));
      }
      return {};
    }
  }
  return {};
}

int32_t GuestViewPadding(dexvm::runtime::VObject* view, const char* name) {
  if (view == nullptr) return 0;
  dexvm::runtime::VField* field =
      dexvm::runtime::object_access::FindInstanceField(view->klass, name);
  return field == nullptr
             ? 0
             : dexvm::runtime::object_access::GetIField(view, field->offset);
}

void GuestSetMeasuredDimension(dexvm::runtime::VObject* view, int32_t width,
                               int32_t height) {
  if (view == nullptr) return;
  if (dexvm::runtime::VField* field =
          dexvm::runtime::object_access::FindInstanceField(view->klass,
                                                           "mMeasuredWidth")) {
    dexvm::runtime::object_access::SetIField(view, field->offset, width);
  }
  if (dexvm::runtime::VField* field =
          dexvm::runtime::object_access::FindInstanceField(view->klass,
                                                           "mMeasuredHeight")) {
    dexvm::runtime::object_access::SetIField(view, field->offset, height);
  }
}

int32_t GuestResolveMeasureSpec(int32_t desired, int32_t spec) {
  constexpr int32_t kExactly = static_cast<int32_t>(0x40000000u);
  constexpr int32_t kAtMost = static_cast<int32_t>(0x80000000u);
  const int32_t mode = spec & static_cast<int32_t>(0xc0000000u);
  const int32_t size = spec & 0x3fffffff;
  // 停建宿主 View 后，上游容器常给出 EXACTLY/AT_MOST 0；照搬 0 会让整条文本链塌成
  // 0 高度。约束尺寸为 0 时按自然尺寸处理。
  if (size <= 0) return desired;
  if (mode == kExactly) return size;                    // EXACTLY
  if (mode == kAtMost) return std::min(desired, size);  // AT_MOST
  return desired;                                         // UNSPECIFIED
}

// 反射文本 widget 的 guest 侧 onMeasure：宿主真字体度量 + guest padding + MeasureSpec。
void GuestMeasureText(dexvm::runtime::VObject* view, const std::u16string& text,
                      float text_size, int32_t width_spec, int32_t height_spec) {
  if (view == nullptr) return;
  const float size = text_size > 0.0f
                         ? text_size
                         : dexvm::runtime::GuestViewDefaultTextSizePx();
  float max_width = 0.0f;
  int32_t lines = 0;
  size_t begin = 0;
  while (begin <= text.size()) {
    size_t end = text.find(u'\n', begin);
    if (end == std::u16string::npos) end = text.size();
    const size_t length = end - begin;
    float width = 0.0f;
    if (length > 0) {
      if (!dexvm::runtime::HostMeasureTextUtf16(
              reinterpret_cast<const uint16_t*>(text.data() + begin),
              static_cast<int32_t>(length), size, &width)) {
        width = static_cast<float>(length) * size * 0.5f;  // 桥不可用：网格近似
      }
    }
    max_width = std::max(max_width, width);
    ++lines;
    if (end == text.size()) break;
    begin = end + 1;
  }
  if (lines == 0) lines = 1;
  int32_t metrics[5] = {0, 0, 0, 0, 0};
  int32_t line_height = static_cast<int32_t>(size * 1.2f + 0.5f);
  if (dexvm::runtime::HostFontMetricsInt(size, metrics)) {
    const int32_t span = metrics[3] - metrics[0] + metrics[4];  // bottom-top+leading
    if (span > 0) line_height = span;
  }
  const int32_t desired_width = static_cast<int32_t>(max_width + 0.5f) +
                                GuestViewPadding(view, "mPaddingLeft") +
                                GuestViewPadding(view, "mPaddingRight");
  const int32_t desired_height = lines * line_height +
                                 GuestViewPadding(view, "mPaddingTop") +
                                 GuestViewPadding(view, "mPaddingBottom");
  GuestSetMeasuredDimension(
      view, GuestResolveMeasureSpec(desired_width, width_spec),
      GuestResolveMeasureSpec(desired_height, height_spec));
}

// 无宿主对象时的默认返回值：基本类型 0 / void；字符串与 CharSequence 给空串；
// 其余引用型给一个可用的空 guest 对象（无宿主句柄），避免 guest 调用方 NPE 中断 UI 搭建。
dexvm::runtime::Value GuestDefaultBridgeResult(dexvm::runtime::VMState& state,
                                              const std::string& return_type) {
  dexvm::runtime::Value value{};
  if (return_type.empty()) return value;
  const char prefix = return_type[0];
  if (prefix == 'L') {
    if (return_type == "Ljava/lang/String;" ||
        return_type == "Ljava/lang/CharSequence;") {
      value.ref = state.linker->AllocString(std::u16string());
      return value;
    }
    dexvm::runtime::VClass* klass = state.linker->FindClass(return_type);
    if (klass != nullptr) value.ref = state.linker->AllocObject(klass);
    return value;
  }
  if (prefix == '[') {
    dexvm::runtime::VClass* array_class = state.linker->FindClass(return_type);
    if (array_class != nullptr) {
      value.ref = reinterpret_cast<dexvm::runtime::ObjHeader*>(
          state.linker->AllocArray(array_class, 0));
    }
    return value;
  }
  return value;
}

// 任一维度为 0 即视为「未测出尺寸」，需要子视图兜底。
bool GuestMeasuredDimensionMissing(dexvm::runtime::VObject* view) {
  if (view == nullptr) return true;
  int32_t width = 0;
  int32_t height = 0;
  if (dexvm::runtime::VField* field =
          dexvm::runtime::object_access::FindInstanceField(view->klass,
                                                           "mMeasuredWidth")) {
    width = dexvm::runtime::object_access::GetIField(view, field->offset);
  }
  if (dexvm::runtime::VField* field =
          dexvm::runtime::object_access::FindInstanceField(view->klass,
                                                           "mMeasuredHeight")) {
    height = dexvm::runtime::object_access::GetIField(view, field->offset);
  }
  return width <= 0 || height <= 0;
}

int32_t GuestChildMeasureSpec(int32_t parent_spec, int32_t padding) {
  const int32_t mode = parent_spec & 0xc0000000;
  if (mode == 0) return 0;  // UNSPECIFIED
  const int32_t available = (parent_spec & 0x3fffffff) - padding;
  // 父约束为 0 时按子视图自然尺寸测量，否则整条链会塌成 0。
  if (available <= 0) return 0;
  return 0x80000000 | available;  // AT_MOST
}

// 调用 guest 自身实现的无参实例方法（bridge_fn 为空才算 guest 实现）；失败不外抛。
void GuestInvokeVoidNoArgs(dexvm::runtime::VMState& state,
                           dexvm::runtime::VObject* self, const char* name) {
  if (self == nullptr || name == nullptr) return;
  for (dexvm::runtime::VClass* cursor = self->klass; cursor != nullptr;
       cursor = cursor->super_class) {
    for (int pass = 0; pass < 2; ++pass) {
      auto& methods = pass == 0 ? cursor->direct_methods : cursor->virtual_methods;
      for (auto& candidate : methods) {
        if (candidate.name != name || !candidate.param_types.empty() ||
            candidate.bridge_fn != nullptr || candidate.code == nullptr) {
          continue;
        }
        dexvm::runtime::ObjHeader* saved = state.pending_exception;
        state.pending_exception = nullptr;
        dexvm::runtime::Value receiver{};
        receiver.ref = self;
        dexvm::runtime::Value ignored{};
        dexvm::runtime::InvokeMethod(state, &candidate, &receiver, 1, &ignored);
        state.pending_exception = saved;
        return;
      }
    }
  }
}

// 容器兜底 onMeasure：测量子视图并按方向（mOrientation）合成尺寸。
bool GuestMeasureChildren(dexvm::runtime::VMState& state,
                          dexvm::runtime::VObject* self, int32_t width_spec,
                          int32_t height_spec) {
  if (self == nullptr) return false;
  dexvm::runtime::VField* children_field =
      dexvm::runtime::object_access::FindInstanceField(self->klass, "mChildren");
  if (children_field == nullptr) return false;
  auto* array = reinterpret_cast<dexvm::runtime::VArray*>(
      dexvm::runtime::object_access::GetRefField(self, children_field->offset));
  if (array == nullptr || array->length <= 0) return false;

  const int32_t pad_left = GuestViewPadding(self, "mPaddingLeft");
  const int32_t pad_right = GuestViewPadding(self, "mPaddingRight");
  const int32_t pad_top = GuestViewPadding(self, "mPaddingTop");
  const int32_t pad_bottom = GuestViewPadding(self, "mPaddingBottom");
  const int32_t child_width_spec =
      GuestChildMeasureSpec(width_spec, pad_left + pad_right);
  const int32_t child_height_spec =
      GuestChildMeasureSpec(height_spec, pad_top + pad_bottom);

  int32_t orientation = -1;
  if (dexvm::runtime::VField* field =
          dexvm::runtime::object_access::FindInstanceField(self->klass,
                                                           "mOrientation")) {
    orientation = dexvm::runtime::object_access::GetIField(self, field->offset);
  }

  int32_t max_width = 0;
  int32_t max_height = 0;
  int32_t sum_width = 0;
  int32_t sum_height = 0;
  for (int32_t i = 0; i < array->length; ++i) {
    auto* child = reinterpret_cast<dexvm::runtime::VObject*>(
        dexvm::runtime::object_access::GetArrRef(array, i));
    if (child == nullptr) continue;
    dexvm::runtime::VMethod* measure = nullptr;
    for (dexvm::runtime::VClass* cursor = child->klass;
         cursor != nullptr && measure == nullptr; cursor = cursor->super_class) {
      for (int pass = 0; pass < 2 && measure == nullptr; ++pass) {
        auto& methods = pass == 0 ? cursor->direct_methods : cursor->virtual_methods;
        for (auto& candidate : methods) {
          if (candidate.name == "measure" && candidate.param_types.size() == 2 &&
              candidate.param_types[0] == "I" && candidate.param_types[1] == "I" &&
              candidate.bridge_fn == nullptr && candidate.code != nullptr) {
            measure = &candidate;
            break;
          }
        }
      }
    }
    if (measure == nullptr) continue;
    dexvm::runtime::Value call_args[3];
    call_args[0].ref = child;
    call_args[1].i = child_width_spec;
    call_args[2].i = child_height_spec;
    dexvm::runtime::ObjHeader* saved = state.pending_exception;
    state.pending_exception = nullptr;
    dexvm::runtime::Value ignored{};
    dexvm::runtime::InvokeMethod(state, measure, call_args, 3, &ignored);
    state.pending_exception = saved;
    int32_t child_width = 0;
    int32_t child_height = 0;
    if (dexvm::runtime::VField* field =
            dexvm::runtime::object_access::FindInstanceField(child->klass,
                                                             "mMeasuredWidth")) {
      child_width = dexvm::runtime::object_access::GetIField(child, field->offset);
    }
    if (dexvm::runtime::VField* field =
            dexvm::runtime::object_access::FindInstanceField(child->klass,
                                                             "mMeasuredHeight")) {
      child_height = dexvm::runtime::object_access::GetIField(child, field->offset);
    }
    max_width = std::max(max_width, child_width);
    max_height = std::max(max_height, child_height);
    sum_width += child_width;
    sum_height += child_height;
  }

  int32_t desired_width = max_width;
  int32_t desired_height = max_height;
  if (orientation == 0) {          // HORIZONTAL
    desired_width = sum_width;
  } else if (orientation == 1) {   // VERTICAL
    desired_height = sum_height;
  }
  desired_width += pad_left + pad_right;
  desired_height += pad_top + pad_bottom;
  GuestSetMeasuredDimension(
      self, GuestResolveMeasureSpec(desired_width, width_spec),
      GuestResolveMeasureSpec(desired_height, height_spec));
  return true;
}

void GuestLogMeasure(dexvm::runtime::VObject* view, int32_t width_spec,
                      int32_t height_spec, const char* path) {
#if defined(__ANDROID__)
  static std::atomic<int> logs{0};
  if (view == nullptr || logs.fetch_add(1, std::memory_order_relaxed) >= 120) {
    return;
  }
  int32_t width = 0;
  int32_t height = 0;
  if (dexvm::runtime::VField* field =
          dexvm::runtime::object_access::FindInstanceField(view->klass,
                                                           "mMeasuredWidth")) {
    width = dexvm::runtime::object_access::GetIField(view, field->offset);
  }
  if (dexvm::runtime::VField* field =
          dexvm::runtime::object_access::FindInstanceField(view->klass,
                                                           "mMeasuredHeight")) {
    height = dexvm::runtime::object_access::GetIField(view, field->offset);
  }
  __android_log_print(
      ANDROID_LOG_INFO, "DexVmGuestMeasure", "%s spec=%d,%d path=%s -> %dx%d",
      view->klass != nullptr ? view->klass->descriptor.c_str() : "?", width_spec,
      height_spec, path, width, height);
#else
  (void)view;
  (void)width_spec;
  (void)height_spec;
  (void)path;
#endif
}

bool IsWidgetRenderingMethodName(const std::string& name) {
  return name == "onMeasure" || name == "onLayout" || name == "onDraw" ||
         name == "draw" || name == "dispatchDraw" || name == "onTouchEvent" ||
         name == "onInterceptTouchEvent" || name == "onGenericMotionEvent";
}

// 只回落 guest 自身实现（dex code / intrinsic），不回落另一个宿主桥接方法。
bool FindGuestSuperMethod(dexvm::runtime::VMethod* method,
                          dexvm::runtime::VMethod** out) {
  if (method == nullptr || method->declaring == nullptr || out == nullptr) {
    return false;
  }
  for (dexvm::runtime::VClass* cursor = method->declaring->super_class;
       cursor != nullptr; cursor = cursor->super_class) {
    for (auto& candidate : cursor->direct_methods) {
      if (candidate.name == method->name &&
          candidate.param_types == method->param_types &&
          candidate.bridge_fn == nullptr &&
          (candidate.code != nullptr || candidate.native_fn != nullptr)) {
        *out = &candidate;
        return true;
      }
    }
    for (auto& candidate : cursor->virtual_methods) {
      if (candidate.name == method->name &&
          candidate.param_types == method->param_types &&
          candidate.bridge_fn == nullptr &&
          (candidate.code != nullptr || candidate.native_fn != nullptr)) {
        *out = &candidate;
        return true;
      }
    }
  }
  return false;
}

dexvm::runtime::Value InvokeGuestSuperMethod(
    dexvm::runtime::VMState& state, dexvm::runtime::VMethod* target,
    dexvm::runtime::VObject* self, const dexvm::runtime::Value* args, size_t n,
    bool* ok) {
  static thread_local std::vector<std::pair<const void*, const void*>> active;
  const std::pair<const void*, const void*> key{self, target};
  for (const auto& entry : active) {
    if (entry == key) {
      // 同一 (对象, 方法) 重入：按空操作收敛，避免自递归打爆原生栈。
      *ok = true;
      return {};
    }
  }
  std::vector<dexvm::runtime::Value> call_args;
  call_args.reserve(n + 1);
  dexvm::runtime::Value receiver{};
  receiver.ref = self;
  call_args.push_back(receiver);
  for (size_t i = 0; i < n; ++i) call_args.push_back(args[i]);
  active.push_back(key);
  dexvm::runtime::Value result{};
  const bool invoked = dexvm::runtime::InvokeMethod(
      state, target, call_args.data(), call_args.size(), &result);
  active.pop_back();
  *ok = invoked;
  return invoked ? result : dexvm::runtime::Value{};
}

// 无宿主对象时的实例方法：文本状态落 guest 影子表，渲染回调回落 guest 父类实现，
// 其余一律空操作并返回默认值（基本类型 0、引用 null），不再抛异常。
dexvm::runtime::Value GuestBridgeMethodFallback(
    dexvm::runtime::VMState& state, dexvm::runtime::VMethod* method,
    dexvm::runtime::VObject* self, const dexvm::runtime::Value* args, size_t n,
    bool* ok) {
  if (method == nullptr || self == nullptr) {
    *ok = true;
    return {};
  }
  const std::string& name = method->name;
  const std::vector<std::string>& params = method->param_types;

  if (name == "setText" || name == "setTitle" || name == "setSubtitle" ||
      name == "setHint") {
    std::u16string text;
    if (params.size() == 1 && params[0] == "I" && n >= 1) {
      std::string resolved;
      if (dexvm::runtime::ResolveGuestStringResource(state, self, args[0].i,
                                                     &resolved)) {
        text = std::u16string(resolved.begin(), resolved.end());
      }
    } else if (!params.empty() && n >= 1 &&
               (params[0] == "Ljava/lang/CharSequence;" ||
                params[0] == "Ljava/lang/String;")) {
      text = GuestCharSequenceToUtf16(state, args[0].ref);
    } else {
      *ok = true;
      return {};
    }
    MutateGuestViewText(self, [&](GuestViewTextState& stored) {
      if (name == "setTitle") {
        stored.title = text;
        stored.has_title = true;
      } else if (name == "setSubtitle") {
        stored.subtitle = text;
        stored.has_subtitle = true;
      } else if (name == "setText") {
        stored.text = text;
        stored.has_text = true;
      }
      // setHint 不进渲染协议：仅吸收调用，不产生状态。
    });
    // 文本变更后必须重新测量，否则后设文本的节点保持 0 高度。
    GuestInvokeVoidNoArgs(state, self, "requestLayout");
    GuestInvokeVoidNoArgs(state, self, "invalidate");
    *ok = true;
    return {};
  }

  if ((name == "getText" || name == "getTitle" || name == "getSubtitle") &&
      params.empty()) {
    const GuestViewTextState stored = LoadGuestViewText(self);
    const std::u16string& value = name == "getTitle"     ? stored.title
                                  : name == "getSubtitle" ? stored.subtitle
                                                          : stored.text;
    dexvm::runtime::Value result{};
    result.ref = state.linker->AllocString(value);
    *ok = result.ref != nullptr;
    return result;
  }

  if (name == "setTextSize") {
    float px = 0.0f;
    if (params.size() == 1 && params[0] == "F" && n >= 1) {
      px = args[0].f * dexvm::runtime::GuestScaledDensity();  // 单参 = SP
    } else if (params.size() == 2 && params[0] == "I" && params[1] == "F" &&
               n >= 2) {
      const int32_t unit = args[0].i;
      const float size = args[1].f;
      px = unit == 0 ? size
           : unit == 1 ? size * dexvm::runtime::GuestDensity()
                       : size * dexvm::runtime::GuestScaledDensity();
    } else {
      *ok = true;
      return {};
    }
    MutateGuestViewText(self, [&](GuestViewTextState& stored) {
      stored.text_size = px;
      stored.has_text_size = true;
    });
    GuestInvokeVoidNoArgs(state, self, "requestLayout");
    GuestInvokeVoidNoArgs(state, self, "invalidate");
    *ok = true;
    return {};
  }

  if (name == "setTextColor" && params.size() == 1 && params[0] == "I" &&
      n >= 1) {
    MutateGuestViewText(self, [&](GuestViewTextState& stored) {
      stored.text_color = args[0].i;
      stored.has_text_color = true;
    });
    GuestInvokeVoidNoArgs(state, self, "invalidate");
    *ok = true;
    return {};
  }

  if (name == "onMeasure" && params.size() == 2 && params[0] == "I" &&
      params[1] == "I" && n >= 2) {
    const GuestViewTextState stored = LoadGuestViewText(self);
    if (stored.has_text || stored.has_title) {
      const std::u16string& measured =
          stored.has_text ? stored.text : stored.title;
      GuestMeasureText(self, measured, stored.text_size, args[0].i, args[1].i);
      GuestLogMeasure(self, args[0].i, args[1].i, "text");
      *ok = true;
      return {};
    }
    dexvm::runtime::VMethod* super_measure = nullptr;
    if (FindGuestSuperMethod(method, &super_measure)) {
      dexvm::runtime::Value delegated =
          InvokeGuestSuperMethod(state, super_measure, self, args, n, ok);
      const char* path = "super";
      if (*ok && GuestMeasuredDimensionMissing(self)) {
        path = GuestMeasureChildren(state, self, args[0].i, args[1].i)
                   ? "super+children"
                   : "super+nochildren";
      }
      GuestLogMeasure(self, args[0].i, args[1].i, path);
      return delegated;
    }
    const bool handled = GuestMeasureChildren(state, self, args[0].i, args[1].i);
    GuestLogMeasure(self, args[0].i, args[1].i, handled ? "children" : "none");
    *ok = true;
    return {};
  }

  if (IsWidgetRenderingMethodName(name)) {
    dexvm::runtime::VMethod* super_method = nullptr;
    if (FindGuestSuperMethod(method, &super_method)) {
      return InvokeGuestSuperMethod(state, super_method, self, args, n, ok);
    }
  }

  *ok = true;
  return GuestDefaultBridgeResult(state, method->return_type);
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
      // 非输入/视频节点不再创建宿主对象：字段回落 guest 侧槽位。
      if (!GuestFieldAccessFallback(receiver, field, is_get, value)) {
        ThrowBridgeCallError(state, "no host object handle for field " + metadata->name);
        return false;
      }
      *ok = true;
      return true;
    }
    if (is_get) {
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
  const std::string class_name = BridgeClassName(descriptor);
  if (class_name.empty()) return false;
  std::string class_metadata;
  std::string method_metadata;
  std::string field_metadata;
  std::string error;
  if (!HostDescribeScannedClasses(
          class_name, &class_metadata, &error)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "DexVmBridgeClass",
                        "dynamic metadata failed %s: %s",
                        class_name.c_str(), error.c_str());
#endif
    return false;
  }
  ParseBridgeClassMetadata(class_metadata, /*replace=*/false);
  if (HostDescribeClassMethods(
          class_name, &method_metadata, &error) &&
      !method_metadata.empty()) {
    ParseBridgeMethodMetadata(method_metadata, /*replace=*/false);
  }
  if (HostDescribeClassFields(
          class_name, &field_metadata, &error) &&
      !field_metadata.empty()) {
    ParseBridgeFieldMetadata(field_metadata, /*replace=*/false);
  }
  std::lock_guard<std::mutex> lock(g_host_class_mu);
  return g_bridge_classes.find(descriptor) != g_bridge_classes.end();
}

dexvm::runtime::Value HostBridgeMethodDefault(
    dexvm::runtime::VMState& state, dexvm::runtime::VMethod* method,
    dexvm::runtime::VObject* self, const dexvm::runtime::Value* args, size_t n,
    bool* ok) {
  static std::mutex logged_mu;
  static std::unordered_set<std::string> logged;
  auto* metadata =
      static_cast<BridgeMethodMetadata*>(method->bridge_context);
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
  if (metadata != nullptr && self != nullptr &&
      metadata->name == "dispatchTouchEvent" &&
      metadata->parameters.size() == 1 &&
      metadata->parameters[0] == "Landroid/view/MotionEvent;") {
    // Reflected host widgets own their dispatchTouchEvent method. Route that
    // call back through the VM View touch state machine so guest click
    // listeners receive the same DOWN/UP sequence as lib-backed Views.
    return dexvm::runtime::DispatchGuestViewTouch(state, self, args, n, ok);
  }
  if (metadata != nullptr &&
      metadata->owner_descriptor == "Landroid/widget/TextView;" &&
      metadata->name == "setText" && n == 1 &&
      metadata->parameters.size() == 1 &&
      metadata->parameters[0] == "I") {
    std::string text;
    const int64_t handle = GetHostObjectHandle(self);
    if (handle != 0 &&
        ResolveGuestStringResource(state, self, args[0].i, &text)) {
      std::string ignored;
      std::string error;
      if (HostInvokeObject(
              handle, "android.widget.TextView", "setText",
              "(Ljava/lang/CharSequence;)V", "s:" + text,
              &ignored, &error)) {
        *ok = true;
        return {};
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
    if (metadata->name != "<init>" && (metadata->modifiers & 0x0008u) == 0 &&
        GetHostObjectHandle(self) == 0) {
      // 该对象没有宿主真 View：文本状态落 guest 影子表，渲染回调回落 guest 父类实现。
      return GuestBridgeMethodFallback(state, method, self, args, n, ok);
    }
    if (!EncodeBridgeArguments(state, method, args, n, &encoded_args)) {
      state.ThrowNew("Ljava/lang/IllegalStateException;",
                     "cannot encode bridge args for " + method->name);
      *ok = false;
      return {};
    }
    bool host_ok = false;
    if (metadata->name == "<init>") {
      int64_t handle = 0;
      // 非输入/视频的 View 节点不再创建宿主真 View；非 View 反射类照旧创建。
      const bool allow_host_object = ShouldCreateHostObject(self, class_name);
      const bool created =
          allow_host_object && HostCreateObject(class_name, descriptor,
                                                encoded_args, &handle, &error);
      if (allow_host_object && !created) {
        ThrowBridgeCallError(state, error);
        *ok = false;
        return {};
      }
#if defined(__ANDROID__)
      if (!allow_host_object) {
        static std::atomic<int> skip_logs{0};
        if (skip_logs.fetch_add(1, std::memory_order_relaxed) < 24) {
          __android_log_print(ANDROID_LOG_INFO, "DexVmHostView",
                              "skip host object for %s", class_name.c_str());
        }
      }
#endif
      if (created) {
        SetHostObjectHandle(self, handle);
        {
          std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
          g_host_handle_guest_objects[handle] = self;
        }
      }
      {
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
          if (created && HostInvokeObject(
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
      host_ok = true;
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
        error = "no host object handle for " + class_name + "." + metadata->name;
      }
    }
    if (!host_ok) {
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
    if ((metadata.access_flags & 0x0200u) == 0) {
      const std::vector<std::vector<std::string>> ctor_signatures = {
          {},
          {"Landroid/content/Context;", "Landroid/util/AttributeSet;"},
          {"Landroid/content/Context;", "Landroid/util/AttributeSet;", "I"},
          {"Landroid/content/Context;"},
          {"Landroid/content/Context;", "Landroid/util/AttributeSet;", "I", "I"},
      };
      for (const auto& signature : ctor_signatures) {
        bool exists = false;
        for (const auto* method : methods) {
          if (method != nullptr && method->name == "<init>"
              && method->parameters == signature) {
            exists = true;
            break;
          }
        }
        if (exists) continue;
        auto synthetic = std::make_unique<BridgeMethodMetadata>();
        synthetic->owner_descriptor = descriptor;
        synthetic->name = "<init>";
        synthetic->parameters = signature;
        synthetic->return_type = "V";
        synthetic->modifiers = 0x0001u | 0x10000u;
        BridgeMethodMetadata* raw = synthetic.get();
        g_bridge_method_storage.push_back(std::move(synthetic));
        g_bridge_methods[descriptor].push_back(raw);
        methods.push_back(raw);
      }
    }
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

  void* memory = linker->heap()->Alloc(sizeof(VClass));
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
      klass->static_fields.push_back(std::move(bridged));
      klass->static_storage.emplace_back();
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

dexvm::runtime::Value VmHostViewBindButton(
    dexvm::runtime::VMState& state, dexvm::runtime::VObject*,
    const dexvm::runtime::Value* args, size_t n, bool* ok) {
  *ok = false;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Button == null");
    return {};
  }
  std::string class_name(args[0].ref->klass->descriptor);
  if (class_name.size() > 2 && class_name.front() == 'L'
      && class_name.back() == ';') {
    class_name = class_name.substr(1, class_name.size() - 2);
    std::replace(class_name.begin(), class_name.end(), '/', '.');
  }
  auto* view = reinterpret_cast<dexvm::runtime::VObject*>(args[0].ref);
  if (!ShouldCreateHostObject(view, class_name)) {
    // 非输入/视频节点不再创建宿主真 View：bind 退化为空操作。
    *ok = true;
    return {};
  }
  int64_t handle = 0;
  std::string error;
  if (!HostCreateView(class_name, &handle, &error)) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", error);
    return {};
  }
  {
    std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
    g_guest_host_views[view] = handle;
  }
  *ok = true;
  return {};
}

dexvm::runtime::Value VmHostViewSetText(
    dexvm::runtime::VMState& state, dexvm::runtime::VObject*,
    const dexvm::runtime::Value* args, size_t n, bool* ok) {
  *ok = false;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "TextView == null");
    return {};
  }
  int64_t handle = 0;
  {
    std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
    auto found = g_guest_host_views.find(
        reinterpret_cast<dexvm::runtime::VObject*>(args[0].ref));
    if (found != g_guest_host_views.end()) handle = found->second;
  }
  if (handle == 0) {
    // 文本操作改空操作：未绑定宿主 View 时不再抛异常。
    *ok = true;
    return {};
  }
  std::string text =
      args[1].ref == nullptr
          ? ""
          : static_cast<dexvm::runtime::VString*>(args[1].ref)
                ->ToModifiedUtf8();
  std::string observed;
  std::string error;
  if (!HostInvokeText(handle, text, &observed, &error)) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", error);
    return {};
  }
  *ok = true;
  return {};
}

dexvm::runtime::Value VmHostViewGetText(
    dexvm::runtime::VMState& state, dexvm::runtime::VObject*,
    const dexvm::runtime::Value* args, size_t n, bool* ok) {
  *ok = false;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "TextView == null");
    return {};
  }
  int64_t handle = 0;
  {
    std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
    auto found = g_guest_host_views.find(
        reinterpret_cast<dexvm::runtime::VObject*>(args[0].ref));
    if (found != g_guest_host_views.end()) handle = found->second;
  }
  if (handle == 0) {
    // 文本操作改空操作：未绑定宿主 View 时返回空串。
    dexvm::runtime::Value empty;
    empty.ref = state.linker->AllocString(std::u16string());
    *ok = empty.ref != nullptr;
    return empty;
  }
  std::string text;
  HostJavaEnv host;
  if (!host.Open()) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "host JavaVM unavailable");
    return {};
  }
  jclass klass = nullptr;
  if (!HostBridgeClass(host.env, &klass)) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "HostUiBridge unavailable");
    return {};
  }
  jmethodID method = host.env->functions->GetStaticMethodID(
      host.env, klass, "getText", "(J)Ljava/lang/String;");
  if (method == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "HostUiBridge.getText missing");
    return {};
  }
  jstring result = static_cast<jstring>(
      host.env->functions->CallStaticObjectMethod(host.env, klass, method, handle));
  if (host.env->functions->ExceptionCheck(host.env)) {
    host.env->functions->ExceptionClear(host.env);
    host.env->functions->DeleteLocalRef(host.env, klass);
    state.ThrowNew("Ljava/lang/IllegalStateException;", "HostUiBridge.getText failed");
    return {};
  }
  const char* chars = result == nullptr
      ? nullptr
      : host.env->functions->GetStringUTFChars(host.env, result, nullptr);
  if (chars == nullptr) {
    if (result != nullptr) host.env->functions->DeleteLocalRef(host.env, result);
    host.env->functions->DeleteLocalRef(host.env, klass);
    state.ThrowNew("Ljava/lang/IllegalStateException;", "HostUiBridge.getText unreadable");
    return {};
  }
  text = chars;
  host.env->functions->ReleaseStringUTFChars(host.env, result, chars);
  host.env->functions->DeleteLocalRef(host.env, result);
  host.env->functions->DeleteLocalRef(host.env, klass);
  std::u16string utf16(text.begin(), text.end());
  dexvm::runtime::Value value;
  value.ref = state.linker->AllocString(utf16);
  *ok = value.ref != nullptr;
  return value;
}

dexvm::runtime::Value VmHostViewRelease(
    dexvm::runtime::VMState&, dexvm::runtime::VObject*,
    const dexvm::runtime::Value* args, size_t n, bool* ok) {
  if (n >= 1 && args[0].ref != nullptr) {
    int64_t handle = 0;
    {
      std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
      auto found = g_guest_host_views.find(
          reinterpret_cast<dexvm::runtime::VObject*>(args[0].ref));
      if (found != g_guest_host_views.end()) {
        handle = found->second;
        g_guest_host_views.erase(found);
      }
      if (handle != 0) g_host_handle_guest_objects.erase(handle);
    }
    if (handle != 0) HostReleaseView(handle);
  }
  *ok = true;
  return {};
}

dexvm::runtime::Value HostActivityBridgeBind(
    dexvm::runtime::VMState& state, dexvm::runtime::VObject*,
    const dexvm::runtime::Value* args, size_t n, bool* ok) {
  *ok = false;
  if (n < 1 || args[0].ref == nullptr) return {};
  std::string name = static_cast<dexvm::runtime::VString*>(args[0].ref)
                         ->ToModifiedUtf8();
  int64_t handle = 0;
  std::string error;
  if (!HostBindActivity(name, &handle, &error)) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", error);
    return {};
  }
  *ok = true;
  dexvm::runtime::Value result;
  result.l = handle;
  return result;
}

dexvm::runtime::Value HostActivityBridgeInvoke(
    dexvm::runtime::VMState& state, dexvm::runtime::VObject*,
    const dexvm::runtime::Value* args, size_t n, bool* ok) {
  *ok = false;
  if (n < 2 || args[1].ref == nullptr) return {};
  std::string method = static_cast<dexvm::runtime::VString*>(args[1].ref)
                           ->ToModifiedUtf8();
  std::string result;
  std::string error;
  if (!HostInvokeActivity(args[0].l, method, &result, &error)) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", error);
    return {};
  }
  std::u16string utf16(result.begin(), result.end());
  dexvm::runtime::Value value;
  value.ref = state.linker->AllocString(utf16);
  *ok = value.ref != nullptr;
  return value;
}

dexvm::runtime::Value HostActivityBridgeRelease(
    dexvm::runtime::VMState&, dexvm::runtime::VObject*,
    const dexvm::runtime::Value* args, size_t n, bool* ok) {
  if (n >= 1) HostReleaseActivity(args[0].l);
  *ok = true;
  return {};
}

void AddHostBridgeMethod(dexvm::runtime::VClass* klass, const char* name,
                         std::vector<std::string> params, const char* ret,
                         dexvm::runtime::IntrinsicFn fn) {
  dexvm::runtime::VMethod method;
  method.declaring = klass;
  method.name = name;
  method.param_types = std::move(params);
  method.return_type = ret;
  method.shorty.push_back(ret[0] == 'L' || ret[0] == '[' ? 'L' : ret[0]);
  for (const auto& param : method.param_types) {
    method.shorty.push_back(param[0] == 'L' || param[0] == '[' ? 'L' : param[0]);
  }
  method.access_flags = 0x0001u | 0x0008u;
  method.native_fn = dexvm::runtime::ToIntrinsicSlot(fn);
  klass->direct_methods.push_back(std::move(method));
}

dexvm::runtime::VClass* RegisterHostActivityBridgeClass(
    dexvm::runtime::ClassLinker* linker) {
  using namespace dexvm::runtime;
  VClass* object = linker->FindClass("Ljava/lang/Object;");
  VClass* class_class = linker->FindClass("Ljava/lang/Class;");
  if (object == nullptr || class_class == nullptr) return nullptr;
  void* memory = linker->heap()->Alloc(sizeof(VClass));
  if (memory == nullptr) return nullptr;
  VClass* klass = new (memory) VClass();
  klass->descriptor = "Landroid/view/VmHostActivityReflect;";
  klass->super_class = object;
  klass->klass = class_class;
  klass->status = ClassStatus::kInitialized;
  klass->object_size = sizeof(ObjHeader);
  AddHostBridgeMethod(klass, "bind", {"Ljava/lang/String;"}, "J",
                      HostActivityBridgeBind);
  AddHostBridgeMethod(klass, "invoke", {"J", "Ljava/lang/String;"},
                      "Ljava/lang/String;", HostActivityBridgeInvoke);
  AddHostBridgeMethod(klass, "release", {"J"}, "V",
                      HostActivityBridgeRelease);
  linker->RegisterBuiltinClass(klass);
  return klass;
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
    const bool bridge_only =
        std::string(boot_path).find("bridge-boot.dex") != std::string::npos ||
        std::string(boot_path).find("android-base.apk") != std::string::npos;
    if (bridge_only) {
      dexvm::runtime::RegisterBridgeOnlySeams(&linker);
      dexvm::framework::RegisterRenderCanvasBootstrap(&linker);
    } else {
      dexvm::runtime::RegisterFrameworkBuiltins(&linker);
    }
    // Host reflection is a general fallback in both bridge and normal runtime
    // modes. Guest-specific Thread/Looper owners are already found in boot DEX
    // before this fallback, while ordinary JDK/SDK classes resolve to host.
    linker.SetBridgeClassResolver(&HostBridgeResolveClass);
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
    g_current_guest_package = cfg.package_name;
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

jstring NativeRunHostViewBridgeProbe(JNIEnv* env, jclass) {
  using dexvm::runtime::InvokeMethod;
  using dexvm::runtime::VClass;
  using dexvm::runtime::VMState;
  using dexvm::runtime::Value;
  using dexvm::runtime::VString;
  JavaVM* host_vm = nullptr;
  env->functions->GetJavaVM(env, &host_vm);
  dexvm::runtime::SetHostJavaVM(reinterpret_cast<void*>(host_vm));

  dexvm::mem::Heap heap;
  dexvm::runtime::InternTable intern;
  dexvm::runtime::ClassLinker linker(&heap, &intern);
  dexvm::runtime::RegisterBuiltins(&linker);

  VMState state;
  state.heap = &heap;
  state.intern = &intern;
  state.linker = &linker;
  Value ignored;

  VClass* activity_bridge = RegisterHostActivityBridgeClass(&linker);
  if (activity_bridge == nullptr) {
    return env->functions->NewStringUTF(
        env, "FAIL register Landroid/view/VmHostActivityReflect;");
  }
  auto* bind_activity = FindHostBridgeMethod(activity_bridge, "bind", 1);
  auto* invoke_activity = FindHostBridgeMethod(activity_bridge, "invoke", 2);
  auto* release_activity = FindHostBridgeMethod(activity_bridge, "release", 1);
  if (bind_activity == nullptr || invoke_activity == nullptr
      || release_activity == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL host Activity bridge methods");
  }
  VString* activity_name = linker.AllocString(u"android.app.Activity");
  if (activity_name == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL allocate Activity class name");
  }
  Value bind_args[1];
  bind_args[0].ref = activity_name;
  Value activity_handle;
  if (!InvokeMethod(
          state, bind_activity, bind_args, 1, &activity_handle)) {
    return env->functions->NewStringUTF(env, "FAIL bridge bindActivity");
  }
  VString* method_name = linker.AllocString(u"getLocalClassName");
  if (method_name == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL allocate Activity method name");
  }
  Value invoke_args[2];
  invoke_args[0] = activity_handle;
  invoke_args[1].ref = method_name;
  Value activity_result;
  const bool activity_invoked = InvokeMethod(
      state, invoke_activity, invoke_args, 2, &activity_result);
  Value release_activity_args[1];
  release_activity_args[0] = activity_handle;
  InvokeMethod(state, release_activity,
               release_activity_args, 1, &ignored);
  if (!activity_invoked || activity_result.ref == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL bridge invokeActivity");
  }

  std::string report =
      "OK host-activity activity=" +
      static_cast<VString*>(activity_result.ref)->ToModifiedUtf8() +
      "; VmHostView owner=runtime-lib binding=BindWellKnownNatives";
  return env->functions->NewStringUTF(env, report.c_str());
}

jstring NativeInspectBridgeDemand(JNIEnv* env, jclass, jstring apk_path,
                                  jstring base_path) {
  if (apk_path == nullptr || base_path == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL null APK path");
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
    {"nativeRunHostViewBridgeProbe", "()Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunHostViewBridgeProbe)},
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
    {"nativeDispatchImeText", "(ILjava/lang/String;III)V",
     reinterpret_cast<void*>(dexvm::contract::NativeDispatchImeText)},
    {"nativeDispatchImeAction", "(II)V",
     reinterpret_cast<void*>(dexvm::contract::NativeDispatchImeAction)},
    {"nativeRequestUiSnapshot", "()V",
     reinterpret_cast<void*>(dexvm::contract::NativeRequestUiSnapshot)},
    {"nativePopupTake", "()[B",
     reinterpret_cast<void*>(dexvm::contract::NativePopupTake)},
    {"nativeRunTlsSelfTest", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(NativeRunTlsSelfTest)},
    {"nativeRunExam", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
     reinterpret_cast<void*>(dexvm::contract::NativeRunExam)},
};

}  // namespace

namespace dexvm::runtime {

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
  std::string descriptor;
  std::string error;
  if (!HostResolveViewTagDescriptor(tag, &descriptor, &error)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "DexVmInflate",
                        "host xml tag resolve failed %s: %s",
                        tag.c_str(), error.c_str());
#endif
    return "";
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

bool GetGuestViewTextState(VObject* view, GuestViewTextSnapshot* out) {
  if (view == nullptr || out == nullptr) return false;
  const GuestViewTextState stored = LoadGuestViewText(view);
  if (!stored.has_text && !stored.has_title && !stored.has_subtitle &&
      !stored.has_text_size && !stored.has_text_color) {
    return false;
  }
  out->has_text = stored.has_text;
  out->text = GuestUtf16ToUtf8(stored.text);
  out->has_text_size = stored.has_text_size;
  out->text_size = stored.text_size;
  out->has_text_color = stored.has_text_color;
  out->text_color = stored.text_color;
  out->has_title = stored.has_title;
  out->title = GuestUtf16ToUtf8(stored.title);
  out->has_subtitle = stored.has_subtitle;
  out->subtitle = GuestUtf16ToUtf8(stored.subtitle);
  return true;
}

float GuestViewDefaultTextSizePx() {
  return 14.0f * GuestScaledDensity();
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

Value HostViewRegistryFind(
    VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = false;
  if (n < 1) return {};
  int64_t handle = 0;
  RunOnHostThread([&] {
    handle = HostFindViewHandle(args[0].i);
    return true;
  });
  if (handle == 0) {
    *ok = true;
    return {};
  }
  std::lock_guard<std::mutex> lock(g_guest_host_views_mu);
  auto found = g_host_handle_guest_objects.find(handle);
  if (found == g_host_handle_guest_objects.end()) {
    *ok = true;
    return {};
  }
  Value result{};
  result.ref = reinterpret_cast<ObjHeader*>(found->second);
  *ok = true;
  return result;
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
  dexvm::runtime::SetVmHostViewOps(
      {VmHostViewBindButton, VmHostViewSetText, VmHostViewGetText, VmHostViewRelease});
  JNIEnv* env = nullptr;
  if (vm->functions->GetEnv(vm, reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
    return JNI_ERR;
  }
  jclass clazz = env->functions->FindClass(env, kClassName);
  if (clazz == nullptr) {
    return JNI_ERR;
  }
  jclass bridge = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostUiBridge");
  if (bridge == nullptr) {
    return JNI_ERR;
  }
  g_host_bridge_class = static_cast<jclass>(
      env->functions->NewGlobalRef(env, bridge));
  env->functions->DeleteLocalRef(env, bridge);
  if (g_host_bridge_class == nullptr) {
    return JNI_ERR;
  }
  jclass object_bridge = env->functions->FindClass(
      env, "com/dexvm/host/platform/HostObjectBridge");
  if (object_bridge == nullptr) return JNI_ERR;
  g_host_object_bridge_class = static_cast<jclass>(
      env->functions->NewGlobalRef(env, object_bridge));
  env->functions->DeleteLocalRef(env, object_bridge);
  if (g_host_object_bridge_class == nullptr) return JNI_ERR;
  if (env->functions->RegisterNatives(env, clazz, kMethods, std::size(kMethods)) != 0) {
    return JNI_ERR;
  }
  return JNI_VERSION_1_6;
}
