// Guest Native Library 管理 + native 方法登记/调用（docs 07 章 16.x；
// 对照 java_vm_ext.cc:952-1170 LoadNativeLibrary、jni_internal.cc:2701-2830 RegisterNatives）
//
// 职责：
//   - SharedLibrary 登记（path、dlopen handle、weak class_loader、JNI_OnLoad state）
//   - Runtime.nativeLoad 等价入口 LoadNativeLibrary（dlopen -> JNI_OnLoad ->
//     SetClassLoaderOverride 包裹 -> 版本校验 -> SetResult；同 path/allocator 幂等、
//     冲突拒绝；M2 单线程：pending JNI_OnLoad 直接执行，不走条件等待）
//   - JNI_OnUnload/dlclose 卸载路径（docs 16.8：不清理 RegisterNatives 项）
//   - RegisterNatives/UnregisterNatives（'!' FastNative、@CriticalNative 延迟设置）
//   - native trampoline（generic JNI stub 调用面：SetEntryPointFromJni 等价，
//     VMethod::native_fn 登记后的 ABI 调用桩）
#pragma once

#include <cstddef>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "core/vm_types.h"
#include "native_binding/native_jni_runtime.h"
#include "nativevm/native_runtime.h"

namespace nestvm::runtime {
struct VMState;
}  // namespace nestvm::runtime

// RegisterNatives 三元组（定义见 vm_jni/jni_env.h，真实 jni.h 同型；此处仅前置声明）
struct JNINativeMethod;

namespace nestvm::jni {

struct JNIEnvExt;

// VMethod.access_flags 内部标记（annotations 解析前由 VM/测试设置；M3 由
// dex 注解 @FastNative/@CriticalNative 解析写入）：
//   '!' 前缀签名（jni_internal.cc RegisterNatives）等价 @FastNative
inline constexpr uint32_t kAccFastNative = 0x40000;
inline constexpr uint32_t kAccCriticalNative = 0x80000;

// ---- SharedLibrary（docs 16.2）----
struct SharedLibrary {
  std::string path;
  void* handle = nullptr;                    // dlopen handle
  runtime::VObject* class_loader = nullptr;  // weak（M2：显式卸载，无 GC 联动）
  void* class_loader_allocator = nullptr;    // M2：loader 指针身份（allocator 语义）
  bool on_load_called = false;
  bool on_load_ok = false;
  std::string on_load_error;
  int32_t on_load_version = 0;
  bool guest_native = false;
  uint64_t guest_module_base = 0;
  uint32_t guest_module_generation = 0;
};

class NativeManager {
 public:
  ~NativeManager();
  // Runtime.nativeLoad(path, class_loader, caller_class) 等价入口。
  // class_loader/caller_class 为已解码对象（nullptr = boot）。
  // 成功返回 true；失败返回 false 并写 error_msg（java_vm_ext.cc 语义）。
  bool LoadNativeLibrary(JNIEnvExt* env, const std::string& path,
                         runtime::VObject* class_loader, runtime::VClass* caller_class,
                         std::string* error_msg);
  bool LoadGuestNativeLibrary(JNIEnvExt* env, const std::string& path,
                              runtime::VObject* class_loader,
                              std::string* error_msg);
  bool ResolveGuestNative(runtime::VMethod* method);
  bool InvokeGuestNative(JNIEnvExt* env, runtime::VMethod* method,
                         runtime::ObjHeader* self, const runtime::Value* args,
                         size_t arg_count, runtime::Value* result,
                         std::string* error);

  // JNI_OnUnload + dlclose（docs 16.8）
  bool UnloadNativeLibrary(JNIEnvExt* env, const std::string& path, std::string* error_msg);

  // ART 语义：内存加载的 dex 在进程地址空间有一份命名映射（如
  // "apk@classes.dex"），/proc/self/maps 可见且可读。返回 guest 地址，失败 0。
  uint64_t MapGuestNamedMemory(const std::string& name, const void* data,
                               size_t size);

  SharedLibrary* Find(const std::string& path);
  // 按 guest System.loadLibrary 相同的解析规则查询是否已加载（幂等短路用）。
  SharedLibrary* FindLoadedGuestLibrary(const std::string& path);
  const std::vector<std::unique_ptr<SharedLibrary>>& libraries() const { return libraries_; }
  bool GuestNativeActive() const { return guest_runtime_ != nullptr; }
  void SetGuestProcessIdentity(const std::string& package_name,
                               const std::string& data_root,
                               uint32_t process_pid,
                               uint32_t parent_process_pid,
                               uint32_t process_uid,
                               nativevm::NativeRuntime::GuestChildPidAllocator
                                   child_pid_allocator,
                               void* child_pid_allocator_ctx,
                               const std::string& apk_path = {}) {
    guest_process_package_ = package_name;
    guest_process_data_root_ = data_root;
    guest_process_apk_path_ = apk_path;
    guest_process_pid_ = process_pid;
    guest_process_parent_pid_ = parent_process_pid;
    guest_process_uid_ = process_uid;
    guest_child_pid_allocator_ = child_pid_allocator;
    guest_child_pid_allocator_ctx_ = child_pid_allocator_ctx;
    if (!data_root.empty()) {
      AddGuestNativeSearchPath(data_root + "/nativeLibDir");
    }
    if (native_runtime_ != nullptr) {
      native_runtime_->SetProcessIdentity(
          package_name, data_root, process_pid, parent_process_pid,
          process_uid, child_pid_allocator, child_pid_allocator_ctx,
          guest_process_apk_path_);
    }
  }
  void AddGuestNativeSearchPath(const std::string& path);

  // Java 线程 ↔ guest native GuestThread 绑定（core lifecycle hooks 调用）。
  bool NativeRuntimeActive() const { return native_runtime_ != nullptr; }
  // 单会话停止/取消：取消本会话所有 guest 原生线程（不影响其它会话）。
  void RequestGuestExecutionCancel() {
    if (native_runtime_ != nullptr) native_runtime_->RequestSessionCancel();
  }
  bool AttachJavaThread(uint64_t peer, bool is_main, const std::string& name,
                        std::string* error) {
    if (native_runtime_ == nullptr) return true;
    return native_runtime_->AttachJavaThread(peer, is_main, name, error);
  }
  void BindJavaThreadPeer(uint64_t peer) {
    if (native_runtime_ != nullptr) native_runtime_->BindCurrentJavaPeer(peer);
  }
  void DetachJavaThread() {
    if (native_runtime_ != nullptr) native_runtime_->DetachJavaThread();
  }

  // @CriticalNative 延迟设置缓冲（docs 16.3：类未 visibly initialized 时延迟）
  struct DeferredNative {
    runtime::VMethod* method = nullptr;
    const void* fn = nullptr;
  };
  std::vector<DeferredNative> deferred;

 private:
  SharedLibrary* FindLocked(const std::string& path);
  // 同一 ClassLoader/命名空间内按 SONAME（文件名）复用已加载的 guest 库，
  // 对齐 Android linker：DT_NEEDED 命中已加载 SONAME 时不再从搜索路径重复
  // 加载另一份副本（例如通过 ClassLoader 原生搜索目录注入的替换版本）。
  SharedLibrary* FindLoadedGuestBySonameLocked(const std::string& soname,
                                                runtime::VObject* class_loader);
  struct LibraryLoadState {
    std::thread::id owner;
    bool done = false;
    bool ok = false;
    std::string error;
  };
  mutable std::mutex library_mutex_;
  std::condition_variable library_cv_;
  std::unordered_map<std::string, LibraryLoadState> library_loads_;
  std::vector<std::unique_ptr<SharedLibrary>> libraries_;
  // 析构顺序：先停 native_runtime_（等待/取消 guest 原生线程，期间
  // external fallback 仍会回调 GuestNativeJniRuntime），再销毁
  // guest_runtime_。成员按声明逆序析构，故把 guest_runtime_ 声明在前。
  std::unique_ptr<GuestNativeJniRuntime> guest_runtime_;
  std::unique_ptr<nativevm::NativeRuntime> native_runtime_;
  // 延迟映射项：名字 + 已承载字节的 memfd（NativeRuntime 就绪后再投影到 guest）。
  struct PendingNamedMap {
    std::string name;
    int fd = -1;
    size_t size = 0;
  };
  std::vector<PendingNamedMap> pending_named_maps_;
  std::string guest_process_package_;
  std::string guest_process_data_root_;
  std::string guest_process_apk_path_;
  uint32_t guest_process_pid_ = 0;
  uint32_t guest_process_parent_pid_ = 0;
  uint32_t guest_process_uid_ = 0;
  nativevm::NativeRuntime::GuestChildPidAllocator
      guest_child_pid_allocator_ = nullptr;
  void* guest_child_pid_allocator_ctx_ = nullptr;
  std::vector<std::string> guest_native_search_paths_;
};

// ---- RegisterNatives / UnregisterNatives（jni_internal.cc:2701-2830）----
// 返回 JNI_OK / JNI_ERR。失败按 ART 抛 NoSuchMethodError（非 native 目标/未命中）；
// 三元组非法（name/sig/fnPtr 缺失、count<0）ART 为 JniAbortF，M2 记 WARNING + JNI_ERR。
int32_t RegisterNativesImpl(JNIEnvExt* env, runtime::VClass* klass, const JNINativeMethod* methods,
                            int32_t method_count);
int32_t UnregisterNativesImpl(JNIEnvExt* env, runtime::VClass* klass);

// @CriticalNative 延迟项应用点：类初始化完成后调用（core/interpreter.cc
// InvokeMethod 派发 + ClassLinker::InitializeClass 收尾）。
void FlushDeferredNativeRegistrations(NativeManager* natives);

// JNI 导出符号回落（art_jni_dlsym_lookup 等价；JNI 规范两级命名）：
// native 方法未 RegisterNatives 绑定时，按 Java_<类>_<方法>[__<签名>] 导出
// 符号在已加载库（LoadNativeLibrary 登记集）中 dlsym 查找并绑定
// m->jni_native_fn（SetEntryPointFromJni 等价）。短名先试、签名长名后试；
// 名称转义按 JNI 规范（'_'->_1、'$'->_0、';'->_2、'['->_3、'.'/'/'->_）。
// 命中并绑定返回 true。
bool ResolveNativeBySymbol(NativeManager* natives, runtime::VMethod* method);

// ---- native trampoline（generic JNI stub 调用面）----
// SetEntryPointFromJni 等价物的调用桩：按 shorty 分类铺参（GPR 类参数在前、
// FPR 类参数在后——SysV x86_64 与 AAPCS64 按类分配寄存器，重排后每参落入被调方
// 期望寄存器；GPR 参数 ≤6、FPR 参数 ≤8，超出为 M3 汇编 trampoline 后置）。
// self：实例方法为 receiver，静态为 declaring class；会话内 Push/PopLocalFrame
// 包裹（docs 16.6 generic JNI trampoline）。
// 返回 false 表示 pending 异常（UnsatisfiedLinkError/参数问题）。
bool InvokeNativeTrampoline(JNIEnvExt* env, runtime::VMethod* method, runtime::ObjHeader* self,
                            const runtime::Value* args, size_t arg_count, runtime::Value* result);

// 解释器派发面：由 VMState 找回其 JNIEnvExt（InitJNIEnvExt 登记）。
// core/interpreter.cc InvokeMethod 对 !HasCode() && native_fn 的派发点：
//   if (method->native_fn != nullptr)
//     return jni::InvokeNativeTrampoline(state, method, args, arg_count, result);
bool InvokeNativeTrampoline(runtime::VMState* state, runtime::VMethod* method,
                            const runtime::Value* args, size_t arg_count, runtime::Value* result);

// VMState -> JNIEnvExt 登记（InitJNIEnvExt 调用）
void RegisterEnvForState(runtime::VMState* state, JNIEnvExt* env);
void UnregisterEnvForState(runtime::VMState* state);
// 按 VMState 取该会话的 JNIEnvExt（优先当前线程 env，再查登记表）。
JNIEnvExt* FindEnvForState(runtime::VMState* state);

// ---- 通用调用期诊断（-DNESTVM_CALL_DIAGNOSTICS=1 构建）----
// 记录「当前线程正在执行哪个 guest native 方法」以及该 native 经 JNIEnv 发起的
// 回调面（FindClass/Get*ID/Call*/ThrowNew），用于通用 native 调用诊断。
// 默认构建下全部为空实现，启用时覆盖所有 guest native，不按类名筛选。
// Begin 返回本次调用是否纳入诊断；End 需以该返回值配对。
bool NativeDiagBegin(runtime::VMethod* m);
void NativeDiagEnd(bool entered);
// 当前线程最内层 guest native 方法的描述符.name（无则空串；全量 native，不限加固）。
std::string NativeDiagCurrentNative();
const std::string& NativeCurrentGuestMethod();
// 当前 guest native 方法的轻量标志位（避免热路径构造/查找描述符字符串）。
inline constexpr uint32_t kNativeCurrentDoCommand = 1u << 0;
inline constexpr uint32_t kNativeCurrentSecurityTrace = 1u << 1;
inline constexpr uint32_t kNativeCurrentSgOnLoad = 1u << 2;
inline constexpr uint32_t kNativeCurrentOnLoad = 1u << 3;
uint32_t NativeCurrentGuestMethodFlags();
// 内存环形记录（不写 logcat，避免同步 I/O 拖慢 guest）；仅在失败点一次性转储。
int NativeDiagDepth();
void NativeDiagRecord(const std::string& entry);
void NativeDiagDumpRing(const char* why);
bool NativeDiagActive();
void NativeDiagLog(const char* fn, const std::string& detail);

}  // namespace nestvm::jni
