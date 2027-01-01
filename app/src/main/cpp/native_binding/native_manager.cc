// Guest Native Library 管理 + native 登记/调用实现
//（docs 07 章 16.x；对照 java_vm_ext.cc:952-1170、jni_internal.cc:2701-2830）
#include "native_binding/native_manager.h"

#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <deque>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#include <malloc.h>
#include <sys/system_properties.h>
#include <unistd.h>
#endif

#include "core/builtins_api/thread.h"
#include "runtime_lib/diag_log.h"
#include "core/class_linker.h"
#include "core/exception.h"
#include "core/interpreter.h"
#include "core/thread_runtime.h"
#include "native_binding/native_jni_runtime.h"
#include "native_binding/native_search.h"
#include "vm_jni/jni_env.h"
#include "memory/clean_page_reclaimer.h"
#include "nativevm/elf_image.h"
#include "nativevm/a64_cpu.h"
#include "nativevm/library_paths.h"
#include "nativevm/native_runtime.h"
#include "bridge/scene_protocol.h"
#include "framework/view_snapshot.h"

#ifndef NESTVM_CALL_DIAGNOSTICS
#define NESTVM_CALL_DIAGNOSTICS 0
#endif

#ifndef NESTVM_ALLOW_HOST_ABI_GUEST
#define NESTVM_ALLOW_HOST_ABI_GUEST 0
#endif


extern "C" void NestVmGuestNativeBlockBegin();
extern "C" void NestVmGuestNativeBlockEnd();
namespace nestvm::nativevm { std::string NativeExternalTraceDump(); }
extern "C" void NestVmBlockTraceBegin();
extern "C" void NestVmBlockTraceEnd();
extern "C" void NestVmBlockTraceDump();
extern "C" void NestVmWatchSetBase(uint64_t base);

namespace {

// 共享只读镜像：把字节写进 memfd，宿主侧与 guest 侧各自映射同一份页缓存。
// guest 侧不读就不常驻——省掉一份完全常驻的匿名拷贝（多 dex 合计数十 MB）。
// memfd 不可用时返回 -1，调用方回落到匿名拷贝，语义不变。
int CreateSharedImageFd(const void* data, size_t size, std::string* error) {
#if defined(__ANDROID__)
  if (size == 0) return -1;
  const int fd = static_cast<int>(
      ::syscall(__NR_memfd_create, "nestvm-image", 1 /* MFD_CLOEXEC */));
  if (fd < 0) {
    if (error != nullptr) *error = "nativevm: memfd_create failed";
    return -1;
  }
  if (::ftruncate(fd, static_cast<off_t>(size)) != 0) {
    ::close(fd);
    if (error != nullptr) *error = "nativevm: memfd ftruncate failed";
    return -1;
  }
  if (data != nullptr) {
    const uint8_t* source = static_cast<const uint8_t*>(data);
    size_t written = 0;
    while (written < size) {
      const ssize_t chunk = ::write(fd, source + written, size - written);
      if (chunk < 0 && errno == EINTR) continue;
      if (chunk <= 0) {
        ::close(fd);
        if (error != nullptr) *error = "nativevm: memfd write failed";
        return -1;
      }
      written += static_cast<size_t>(chunk);
    }
  }
  return fd;
#else
  (void)data;
  (void)size;
  if (error != nullptr) *error = "nativevm: memfd unavailable";
  return -1;
#endif
}

// memfd 镜像 → guest 只读映射（页缓存共享，guest 不读不常驻）。
void* MapSharedImageIntoGuest(nestvm::nativevm::GuestAddressSpace& space,
                              const std::string& name, int fd, size_t size,
                              std::string* error) {
  constexpr size_t kPage = 4096;
  const size_t rounded = (size + kPage - 1) & ~(kPage - 1);
  void* base = ::mmap(nullptr, rounded, PROT_READ, MAP_PRIVATE, fd, 0);
  if (base == MAP_FAILED) {
    if (error != nullptr) *error = "nativevm: shared image mmap failed";
    return nullptr;
  }
  if (!space.Adopt(base, rounded, PROT_READ, name, error,
                   nestvm::nativevm::GuestMemoryKind::kGeneric, 0, kPage)) {
    ::munmap(base, rounded);
    return nullptr;
  }
  return base;
}

// 回落路径：匿名拷贝 + 只读保护（旧语义）。
void* MapCopiedImageIntoGuest(nestvm::nativevm::GuestAddressSpace& space,
                              const std::string& name, const void* data,
                              size_t size, std::string* error) {
  constexpr size_t kPage = 4096;
  const size_t rounded = (size + kPage - 1) & ~(kPage - 1);
  void* base = space.Reserve(rounded, PROT_READ | PROT_WRITE, name, error,
                             nestvm::nativevm::GuestMemoryKind::kGeneric, 0,
                             kPage);
  if (base == nullptr) return nullptr;
  if (data != nullptr) std::memcpy(base, data, size);
  std::string protect_error;
  space.Protect(reinterpret_cast<uintptr_t>(base), rounded, PROT_READ,
                &protect_error);
  return base;
}

}  // namespace

namespace nestvm::jni {
namespace {
}  // namespace
std::string DumpSecneoRing() { return std::string(); }
}  // namespace nestvm::jni
namespace nestvm::jni {

NativeManager::~NativeManager() {
  // 会话收尾立即释放场景/绘制规格句柄缓存（实测启动期整屏 40~70MB），
  // 不必等 8~32s 空闲周期；释放出的块交给空闲 purge 归还内核。
  {
    const size_t rel_spec = nestvm::framework::TrimDrawableSpecHandles(0);
    const size_t rel_res = nestvm::bridge::TrimSceneResourceHandles(0);
    if (rel_spec + rel_res >= (4u << 20)) {
      nestvm::memory::ReleaseQuarantinedLargeBlocksToOs(128ull << 20);
    }
  }
  for (PendingNamedMap& pending : pending_named_maps_) {
    if (pending.fd >= 0) ::close(pending.fd);
  }
  pending_named_maps_.clear();
  // 先停止 NativeRuntime 的 guest 原生线程；活跃 carrier 的 JNI 回调还会
  // 使用 guest_runtime_ 的 external fallback 表，不能先销毁它。
  native_runtime_.reset();
  guest_runtime_.reset();
}

namespace {

bool IsPlatformLibraryName(const std::string &path) {
  const size_t slash = path.find_last_of('/');
  const std::string name =
      slash == std::string::npos ? path : path.substr(slash + 1);
  return nestvm::nativevm::IsPlatformLibraryDependency(name);
}

}  // namespace

// ---- 通用 native 调用期诊断（默认构建空实现）----
// 仅由 NESTVM_CALL_DIAGNOSTICS 编译开关控制，对所有 guest native 一视同仁，
// 不按包名/类名筛选；预算上限兜底 logcat 体量。
#if defined(__ANDROID__) && NESTVM_CALL_DIAGNOSTICS
namespace {
thread_local int g_native_diag_depth = 0;
thread_local std::string g_native_diag_owner;
thread_local std::vector<std::string> g_native_any_stack;
thread_local std::deque<std::string> g_native_ring;
}  // namespace

bool NativeDiagBegin(runtime::VMethod* m) {
  if (m != nullptr && m->declaring != nullptr) {
    g_native_any_stack.push_back(m->declaring->descriptor + "." + m->name);
  }
  if (m == nullptr || m->declaring == nullptr) return false;
  ++g_native_diag_depth;
  if (g_native_diag_depth == 1) {
    g_native_diag_owner = m->declaring->descriptor + "." + m->name;
    static std::atomic<int> begin_logs{0};
    if (begin_logs.fetch_add(1) < 16) {
      Dl_info di{};
      const char* fname = "?";
      unsigned long long foff = 0;
      if (m->JniNativeFn() != nullptr && dladdr(m->JniNativeFn(), &di) != 0 &&
          di.dli_fbase != nullptr) {
        if (di.dli_fname != nullptr) fname = di.dli_fname;
        foff = static_cast<unsigned long long>(
            reinterpret_cast<uintptr_t>(m->JniNativeFn()) -
            reinterpret_cast<uintptr_t>(di.dli_fbase));
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni",
                          "enter %s.%s fn=%p guest=0x%llx %s+0x%llx",
                          m->declaring->descriptor.c_str(), m->name.c_str(),
                          m->JniNativeFn(),
                          static_cast<unsigned long long>(m->GuestNativePc()), fname, foff);
    }
  }
  return true;
}

void NativeDiagEnd(bool entered) {
  if (!g_native_any_stack.empty()) g_native_any_stack.pop_back();
  if (!entered) return;
  if (g_native_diag_depth > 0) {
    --g_native_diag_depth;
    if (g_native_diag_depth == 0) {
      if (!g_native_ring.empty()) {
        NativeDiagDumpRing(g_native_diag_owner.c_str());
        g_native_ring.clear();
      }
      g_native_diag_owner.clear();
    }
  }
}

bool NativeDiagActive() { return g_native_diag_depth > 0; }

int NativeDiagDepth() { return g_native_diag_depth; }

void NativeDiagRecord(const std::string& entry) {
  // cL 在解密循环前会完成方法枚举和反射调用；600 条会被后续字符串解密挤出。
  // 保留完整初始化尾段，确保能看到错误方法选择发生的起点。
  constexpr size_t kRingCapacity = 4096;
  if (g_native_ring.size() >= kRingCapacity) g_native_ring.pop_front();
  g_native_ring.push_back(entry);
}

void NativeDiagDumpRing(const char* why) {
  static std::atomic<int> dumps{0};
  if (dumps.fetch_add(1) >= 128) return;
  __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "ring dump (%s) entries=%zu", why,
                      g_native_ring.size());
  size_t i = 0;
  for (const auto& e : g_native_ring) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmRing", "%03zu %s", i++, e.c_str());
  }
}

std::string NativeDiagCurrentNative() {
  return g_native_any_stack.empty() ? std::string() : g_native_any_stack.back();
}

void NativeDiagLog(const char* fn, const std::string& detail) {
  if (!NativeDiagActive()) return;
  NativeDiagRecord(std::string(fn) + " " + detail);
}
#else
bool NativeDiagBegin(runtime::VMethod*) { return false; }
void NativeDiagEnd(bool) {}
std::string NativeDiagCurrentNative() { return std::string(); }
int NativeDiagDepth() { return 0; }
void NativeDiagRecord(const std::string&) {}
void NativeDiagDumpRing(const char*) {}
bool NativeDiagActive() { return false; }
void NativeDiagLog(const char*, const std::string&) {}
#endif

namespace {

using nestvm::runtime::ClassStatus;
using nestvm::runtime::ObjHeader;
using nestvm::runtime::Value;
using nestvm::runtime::VClass;
using nestvm::runtime::VMethod;
using nestvm::runtime::VObject;
using nestvm::runtime::VMState;

std::string MethodSignature(const VMethod& m) {
  std::string s = "(";
  for (const auto& p : m.param_types) s += p;
  s += ")";
  s += m.return_type;
  return s;
}

// dex ACC_NATIVE（0x100）
inline bool IsNativeMethod(const VMethod& m) { return (m.access_flags & 0x100u) != 0; }

// 单类内查找（name+sig 精确匹配；static/instance 不区分——Java 禁止同签名异 static）
VMethod* FindMatch(VClass* klass, const std::string& name, const std::string& sig,
                   bool native_only) {
  if (klass == nullptr) return nullptr;
  for (std::vector<VMethod>* list : {&klass->direct_methods, &klass->virtual_methods}) {
    for (auto& m : *list) {
      if (m.name != name || MethodSignature(m) != sig) continue;
      if (native_only && !IsNativeMethod(m)) continue;
      return &m;
    }
  }
  return nullptr;
}

// JNI_OnLoad/OnUnload 版本校验（java_vm_ext.cc IsSupportedJniVersion）
bool IsSupportedJniVersion(jint version) {
  return version == JNI_VERSION_1_1 || version == JNI_VERSION_1_2 || version == JNI_VERSION_1_4 ||
         version == JNI_VERSION_1_6 || version == JNI_VERSION_1_8;
}

// ---- 形状调用（native trampoline ABI 面，docs 16.6）----
// 参数按类重排：GPR 类（int/long/引用）按声明序在前、FPR 类（float/double）按声明序
// 在后。SysV x86_64 与 AAPCS64 均按类分配寄存器，重排后每个参数恰好落入被调方
//（定型原型）期望的寄存器；env/self 固占前两个 GPR。
// 限制：GPR 形参 ≤6（env/self 另计，寄存器区 x0..x7），超出部分按 AAPCS64
// 放栈（aarch64 asm 桩支持 8 个栈槽）；FPR 参数 ≤8（v0..v7，超出仍后置）。
// 返回值按类取寄存器：int/long/引用 rax/x0、float s0/xmm0 低 32 位、double d0/xmm0。
#if defined(__ANDROID__) && defined(__aarch64__)
// ABI 硬墙（vm_jni/native_shield.S）：不可信 packer native 实测返回时改写调用者
// 被调用者保存寄存器（-O2 帧指针/TLS 缓存 → stack canary 误报）。aarch64 上
// native 一律经汇编桩调用：寄存器契约由桩保存/恢复，clobber_mask 记录违规项
//（bit0..9 = x19..x28，bit10 = x29），供 trampoline 诊断行归因。
struct NestvmJniShieldFrame {
  void* fn;               // 0x00
  uint64_t gpr[8];        // 0x08 x0..x7
  uint64_t fpr[8];        // 0x48 d0..d7
  uint64_t ret_x;         // 0x88
  uint64_t ret_d;         // 0x90
  uint64_t clobber_mask;  // 0x98
  uint64_t tp_before;     // 0xa0
  uint64_t tp_after;      // 0xa8
  // AAPCS64 栈传参（第 9 个及之后的整型字；实测 CloudIDHelper.encrypt
  // 7 个 String 参数 = env+self+7 GPR 字，超出寄存器区）。asm 在 blr 前把
  // 这些槽铺到 [sp]（被调方栈参起址），保存区上移 0x40。
  uint64_t stack_args[8]; // 0xb0
  uint64_t stack_count;   // 0xf0
};
static_assert(sizeof(NestvmJniShieldFrame) == 0xf8, "shield frame size");
static_assert(offsetof(NestvmJniShieldFrame, fpr) == 0x48, "shield frame fpr offset");
static_assert(offsetof(NestvmJniShieldFrame, clobber_mask) == 0x98, "shield frame mask offset");
static_assert(offsetof(NestvmJniShieldFrame, tp_after) == 0xa8, "shield frame tp offset");
static_assert(offsetof(NestvmJniShieldFrame, stack_args) == 0xb0, "shield frame stack offset");
static_assert(offsetof(NestvmJniShieldFrame, stack_count) == 0xf0, "shield frame count offset");
extern "C" void nestvm_jni_shield_call(NestvmJniShieldFrame* frame);

struct ShieldReport {
  void* fn = nullptr;
  uint64_t mask = 0;
  uint64_t tp_before = 0;
  uint64_t tp_after = 0;
};
thread_local ShieldReport g_last_shield_report;
#endif

template <typename Ret, size_t... Is, size_t... Js>
Ret CallShaped(void* fn, JNIEnv* env, void* self, const int64_t* g, const double* f,
               const uint64_t* stack, size_t nstack, std::index_sequence<Is...>,
               std::index_sequence<Js...>) {
#if defined(__ANDROID__) && defined(__aarch64__)
  NestvmJniShieldFrame frame{};
  frame.fn = fn;
  frame.gpr[0] = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(env));
  frame.gpr[1] = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(self));
  ((frame.gpr[Is + 2] = static_cast<uint64_t>(g[Is + 2])), ...);
  ((std::memcpy(&frame.fpr[Js], &f[Js], sizeof(double))), ...);
  for (size_t i = 0; i < nstack && i < 8; i++) frame.stack_args[i] = stack[i];
  frame.stack_count = nstack;
  nestvm_jni_shield_call(&frame);
  g_last_shield_report.fn = fn;
  g_last_shield_report.mask = frame.clobber_mask;
  g_last_shield_report.tp_before = frame.tp_before;
  g_last_shield_report.tp_after = frame.tp_after;
  if constexpr (std::is_void_v<Ret>) {
    return;
  } else if constexpr (std::is_floating_point_v<Ret> && sizeof(Ret) == 4) {
    uint32_t bits = static_cast<uint32_t>(frame.ret_d);
    jfloat v;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
  } else if constexpr (std::is_floating_point_v<Ret>) {
    jdouble v;
    std::memcpy(&v, &frame.ret_d, sizeof(v));
    return v;
  } else {
    return static_cast<Ret>(frame.ret_x);
  }
#else
  (void)stack;
  (void)nstack;
  using FnT = Ret (*)(JNIEnv*, void*, decltype((void)Is, int64_t{})...,
                      decltype((void)Js, double{})...);
  // g 前两槽是 env/self（已单独传入）；参数槽从 g[2] 起
  return reinterpret_cast<FnT>(fn)(env, self, g[Is + 2]..., f[Js]...);
#endif
}

template <typename Ret>
Ret CallGrid(void* fn, JNIEnv* env, void* self, const int64_t* g, int ng, const double* f, int nf,
             const uint64_t* stack, size_t nstack) {
  // g 含 env/self 前两槽；ng/nf 为纯参数数（GPR ≤6、FPR ≤8）；stack 为
  // AAPCS64 栈传参（按声明序的第 7 个及之后整型字）。
  switch (ng * 16 + nf) {
#define CELL(ni, nf_)                                                                 \
  case (ni) * 16 + (nf_):                                                             \
    return CallShaped<Ret>(fn, env, self, g, f, stack, nstack,                        \
                           std::make_index_sequence<(ni)>{},                          \
                           std::make_index_sequence<(nf_)>{});                        \
    break;
#define ROW9(ni)                                                                      \
  CELL(ni, 0)                                                                         \
  CELL(ni, 1)                                                                         \
  CELL(ni, 2)                                                                         \
  CELL(ni, 3)                                                                         \
  CELL(ni, 4)                                                                         \
  CELL(ni, 5)                                                                         \
  CELL(ni, 6)                                                                         \
  CELL(ni, 7)                                                                         \
  CELL(ni, 8)
    ROW9(0)
    ROW9(1)
    ROW9(2)
    ROW9(3)
    ROW9(4)
    ROW9(5)
    ROW9(6)
#undef ROW9
#undef CELL
    default:
      break;
  }
  // 参数过多（>6 GPR / >8 FPR）：M3 汇编 trampoline 后置
  if constexpr (!std::is_void_v<Ret>) {
    return Ret();
  }
}

// ---- VMState -> JNIEnvExt 登记（解释器派发面）----
// 多 Carrier 下 native 派发可能发生在任意 Carrier 线程：注册表必须进程级共享，
// 不能再 thread_local（否则另一个 Carrier 上的 native 派发查不到 Env）。
std::mutex& EnvRegistryMu() {
  static std::mutex mu;
  return mu;
}

std::map<VMState*, JNIEnvExt*>& EnvRegistry() {
  static std::map<VMState*, JNIEnvExt*> registry;
  return registry;
}

}  // namespace

JNIEnvExt* FindEnvForState(nestvm::runtime::VMState* state) {
  if (JNIEnvExt* cur = CurrentThreadJNIEnv()) {
    if (state == nullptr || cur->vmstate == state) return cur;
  }
  std::lock_guard<std::mutex> lock(EnvRegistryMu());
  auto it = EnvRegistry().find(state);
  return it == EnvRegistry().end() ? nullptr : it->second;
}

// =====================================================================
// RegisterNatives / UnregisterNatives（jni_internal.cc:2701-2830）
// =====================================================================

int32_t RegisterNativesImpl(JNIEnvExt* env, VClass* klass, const JNINativeMethod* methods,
                            int32_t method_count) {
  if (method_count < 0) {
    env->Warn("RegisterNatives: negative method count: " + std::to_string(method_count));
    return JNI_ERR;
  }
  if (klass == nullptr) {
    env->Warn("RegisterNatives: null class");
    return JNI_ERR;
  }
  if (method_count == 0) {
    // jni_internal.cc:2716-2719：warning + JNI_OK
    env->Warn("RegisterNativeMethods: attempt to register 0 native methods for " +
              klass->descriptor);
    return JNI_OK;
  }
  if (methods == nullptr) {
    env->Warn("RegisterNatives: null methods array");
    return JNI_ERR;
  }
  VMState* st = env->vmstate;
  for (int32_t i = 0; i < method_count; i++) {
    const char* name = methods[i].name;
    const char* sig = methods[i].signature;
    const void* fnPtr = methods[i].fnPtr;
    if (name == nullptr || sig == nullptr || fnPtr == nullptr) {
      // ART：ReportInvalidJNINativeMethod -> JniAbortF（abort）；M2 记 WARNING + JNI_ERR
      env->Warn("RegisterNatives: invalid JNINativeMethod triple at index " + std::to_string(i));
      return JNI_ERR;
    }
    bool is_fast = false;
    // '!' 前缀 = FastNative（jni_internal.cc:2775-2783）：签名剥 '!'，标记 FastNative
    if (*sig == '!') {
      is_fast = true;
      ++sig;
    }
    // 沿继承链逐类：先 native 同名同签名，再任意同名同签名（jni_internal.cc:2795-2815）
    VMethod* m = nullptr;
    for (VClass* cur = klass; cur != nullptr && m == nullptr; cur = cur->super_class) {
      m = FindMatch(cur, name, sig, /*native_only=*/true);
      if (m == nullptr) m = FindMatch(cur, name, sig, /*native_only=*/false);
    }
    if (m == nullptr) {
      if (st != nullptr) {
        st->ThrowNew("Ljava/lang/NoSuchMethodError;",
                     std::string(name) + sig + " static or non-static");
      }
      return JNI_ERR;
    }
    if (!IsNativeMethod(*m)) {
      // 找到非 native：NoSuchMethodError（jni_internal.cc:2824-2830）
      if (st != nullptr) {
        st->ThrowNew("Ljava/lang/NoSuchMethodError;", std::string(name) + sig + " native");
      }
      return JNI_ERR;
    }
    if (is_fast) m->access_flags |= kAccFastNative;
    // SetEntryPointFromJni 等价（ClassLinker::RegisterNative）：
    // @CriticalNative 且类未 visibly initialized -> 延迟设置（docs 16.3）
    if ((m->access_flags & kAccCriticalNative) != 0 && m->declaring != nullptr &&
        m->declaring->status != ClassStatus::kInitialized) {
      if (env->vm != nullptr) env->vm->natives.deferred.push_back({m, fnPtr});
      continue;
    }
    m->SetJniNativeFn(const_cast<void*>(fnPtr));
  }
  return JNI_OK;
}

int32_t UnregisterNativesImpl(JNIEnvExt* env, VClass* klass) {
  if (klass == nullptr) {
    env->Warn("UnregisterNatives: null class");
    return JNI_ERR;
  }
  // docs 16.8：卸载不清 RegisterNatives 项；显式 UnregisterNatives 清 declared native
  for (std::vector<VMethod>* list : {&klass->direct_methods, &klass->virtual_methods}) {
    for (auto& m : *list) {
      if (m.NativeFn() != nullptr) m.SetNativeFn(nullptr);
      if (m.JniNativeFn() != nullptr) m.SetJniNativeFn(nullptr);
    }
  }
  if (env->vm != nullptr) {
    auto& def = env->vm->natives.deferred;
    for (auto it = def.begin(); it != def.end();) {
      if (it->method != nullptr && it->method->declaring == klass) {
        it = def.erase(it);
      } else {
        ++it;
      }
    }
  }
  return JNI_OK;
}

void FlushDeferredNativeRegistrations(NativeManager* natives) {
  if (natives == nullptr) return;
  for (auto it = natives->deferred.begin(); it != natives->deferred.end();) {
    VMethod* m = it->method;
    if (m == nullptr || m->declaring == nullptr ||
        m->declaring->status == ClassStatus::kInitialized) {
      if (m != nullptr) m->SetJniNativeFn(const_cast<void*>(it->fn));
      it = natives->deferred.erase(it);
    } else {
      ++it;
    }
  }
}

// =====================================================================
// JNI 导出符号回落（art_jni_dlsym_lookup 等价；JNI 规范 §Resolving
// Native Method Names 两级命名）====
// =====================================================================

namespace {

// 名称转义（JNI 规范）：'.'/'/' -> '_'（类名包分隔）、'_' -> "_1"、
// '$' -> "_00024"、';' -> "_2"、'[' -> "_3"（非 ASCII _0xxxx 后置）。
std::string MangleForJni(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    switch (c) {
      case '.':
      case '/':
        out += '_';
        break;
      case '_':
        out += "_1";
        break;
      case '$':
        out += "_00024";
        break;
      case ';':
        out += "_2";
        break;
      case '[':
        out += "_3";
        break;
      default:
        out += c;
        break;
    }
  }
  return out;
}

// "Lcom/example/Foo;" -> "com_example_Foo"
std::string JniClassName(const std::string& descriptor) {
  std::string s = descriptor;
  if (!s.empty() && s.front() == 'L') s.erase(s.begin());
  if (!s.empty() && s.back() == ';') s.pop_back();
  return MangleForJni(s);
}

}  // namespace

bool ResolveNativeBySymbol(NativeManager* natives, VMethod* method) {
  if (natives == nullptr || method == nullptr) return false;
  if (method->JniNativeFn() != nullptr) return true;
  if (method->GuestNativePc() != 0) return true;
  if (natives->GuestNativeActive()) {
    const bool resolved = natives->ResolveGuestNative(method);
#if defined(__ANDROID__)
    if (!resolved) {
      __android_log_print(
          ANDROID_LOG_ERROR, "NestVmNative",
          "Guest symbol lookup failed for %s.%s%s",
          method->declaring != nullptr
              ? method->declaring->descriptor.c_str()
              : "?",
          method->name.c_str(), MethodSignature(*method).c_str());
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmRegNative",
          "resolve-fail method=%p decl=%p desc=%s name=%s gp=0x%llx jni=%p",
          static_cast<void*>(method),
          static_cast<void*>(method->declaring),
          method->declaring != nullptr ? method->declaring->descriptor.c_str()
                                       : "?",
          method->name.c_str(),
          static_cast<unsigned long long>(method->GuestNativePc()),
          method->JniNativeFn());
    }
#endif
    return resolved;
  }
  std::string cls =
      method->declaring != nullptr ? JniClassName(method->declaring->descriptor) : std::string();
  std::string name = MangleForJni(method->name);
  std::string short_name = "Java_" + cls + "_" + name;
  // 签名长名（重载区分；仅参数表转义，返回型不参与）
  std::string long_name = short_name + "__";
  for (const auto& p : method->param_types) long_name += MangleForJni(p);
  for (const auto& lib : natives->libraries()) {
    if (lib == nullptr || lib->handle == nullptr) continue;
    for (const std::string& sym : {short_name, long_name}) {
      void* fn = ::dlsym(lib->handle, sym.c_str());
      if (fn != nullptr) {
        method->SetJniNativeFn(fn);
        return true;
      }
    }
  }
  return false;
}

// =====================================================================
// native trampoline（SetEntryPointFromJni 等价物的调用桩；docs 16.6）
// =====================================================================

bool InvokeNativeTrampoline(JNIEnvExt* env, VMethod* m, ObjHeader* self, const Value* args,
                            size_t arg_count, Value* result) {
  Value local_result{};
  if (result == nullptr) result = &local_result;
  result->l = 0;
  if (m == nullptr) {
    if (env->vmstate != nullptr) {
      env->vmstate->ThrowNew("Ljava/lang/NoSuchMethodError;", "null methodID");
    }
    return false;
  }
  // VM intrinsic（VMethod::native_fn）优先：内建 seam 方法（如
  // Landroid/content/VmIdentity;.packageName）在 guest .so 经 JNI 回调时同样必须走
  // intrinsic 派发，不能落到 JNI 导出符号查找（否则误报 UnsatisfiedLinkError）。
  // 与 core/interpreter.cc InvokeMethod 的 intrinsic 分支同口径：args 不含 self，
  // 这里补回 receiver 后整体交给 InvokeMethod，复用其返回值卫生与异常面。
  if (m->NativeFn() != nullptr && m->JniNativeFn() == nullptr &&
      m->GuestNativePc() == 0 && env->vmstate != nullptr) {
    const size_t total = arg_count + (m->IsStatic() ? 0u : 1u);
    Value full_small[9];
    std::vector<Value> full_heap;
    Value* full = full_small;
    if (total > 9) {
      full_heap.resize(total);
      full = full_heap.data();
    }
    size_t filled = 0;
    if (!m->IsStatic()) full[filled++].ref = self;
    for (size_t i = 0; i < arg_count; ++i) full[filled++] = args[i];
    return nestvm::runtime::InvokeMethod(*env->vmstate, m, full, total, result);
  }
  if (m->JniNativeFn() == nullptr && m->GuestNativePc() == 0 &&
      env->vm != nullptr) {
    // @CriticalNative 延迟项兜底：类已初始化则此处生效
    FlushDeferredNativeRegistrations(&env->vm->natives);
    // JNI 导出符号回落（art_jni_dlsym_lookup 等价）：未 RegisterNatives
    // 绑定的 native 按 Java_* 导出符号在已加载库中查找绑定
    if (m->JniNativeFn() == nullptr && m->GuestNativePc() == 0) {
      ResolveNativeBySymbol(&env->vm->natives, m);
    }
  }
  if (m->GuestNativePc() != 0 && env->vm != nullptr) {
    NativeCallScope scope(env);
    std::string error;
    bool ok = env->vm->natives.InvokeGuestNative(
        env, m, self, args, arg_count, result, &error);
    if (!ok) {
      if (env->vmstate != nullptr) {
        env->vmstate->ThrowNew("Ljava/lang/UnsatisfiedLinkError;", error);
      }
      return false;
    }
    if (env->vmstate != nullptr && env->vmstate->HasPendingException()) {
      return false;
    }
    return true;
  }
  if (m->JniNativeFn() == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(
        ANDROID_LOG_ERROR, "NestVmNative",
        "Unresolved native method %s.%s%s (intrinsic=%d flags=0x%x dex=%d)",
        m->declaring != nullptr ? m->declaring->descriptor.c_str() : "?",
        m->name.c_str(), MethodSignature(*m).c_str(),
        m->NativeFn() != nullptr ? 1 : 0, m->access_flags,
        (m->declaring != nullptr && m->declaring->dex_file != nullptr) ? 1 : 0);
#endif
    if (env->vmstate != nullptr) {
      env->vmstate->ThrowNew("Ljava/lang/UnsatisfiedLinkError;",
                             m->declaring != nullptr
                                 ? (m->declaring->descriptor + "." + m->name)
                                 : std::string(m->name));
    }
    return false;
  }
  VMState* st = env->vmstate;

  // generic JNI stub：PushLocalFrame -> native -> PopLocalFrame（docs 16.6）
  NativeCallScope scope(env);

  jobject self_ref = nullptr;
  if (m->IsStatic()) {
    self_ref = EncodeJObject(env, reinterpret_cast<ObjHeader*>(m->declaring));
  } else {
    if (self == nullptr) {
      if (st != nullptr) nestvm::runtime::ThrowNullPointerException(*st, "JNI native call on null");
      return false;
    }
    self_ref = EncodeJObject(env, self);
  }

  // 铺参：GPR 类（含 env/self）在前、FPR 类在后。寄存器区 = env/self + 6 个
  // GPR 字；超出的 GPR 字按声明序走 AAPCS64 栈传参（实测 CloudIDHelper.encrypt
  // 7 个 String = env+self+7，第 7 个参数必须上栈；旧实现直接失败且不挂异常，
  // 解释器兜底 InternalError → cloudid 账户请求中止、feed 无账户）。
  // 注意：必须先判界再写（第 9 个 GPR 会先越界写一个槽——-O2 栈布局下直接踩
  // stack canary，SIGABRT "stack corruption detected"）。
  int64_t g[8];
  double fp[8];
  uint64_t stack_args[8];
  size_t nstack = 0;
  int ng = 2;
  int nf = 0;
  bool arg_overflow = false;
  g[0] = static_cast<int64_t>(reinterpret_cast<intptr_t>(static_cast<JNIEnv*>(env)));
  g[1] = static_cast<int64_t>(reinterpret_cast<intptr_t>(self_ref));
  auto push_g = [&](int64_t bits) {
    if (ng < 8) {
      g[ng++] = bits;
      return;
    }
    if (nstack < 8) {
      stack_args[nstack++] = static_cast<uint64_t>(bits);
      return;
    }
    arg_overflow = true;
  };
  auto push_f = [&](double d) {
    if (nf >= 8) {
      arg_overflow = true;
      return;
    }
    fp[nf++] = d;
  };
  size_t ai = 0;
  for (const auto& p : m->param_types) {
    if (ai >= arg_count) break;
    const Value& v = args[ai++];
    switch (p[0]) {
      case 'F': {
        uint64_t u = static_cast<uint32_t>(v.l);  // float 位型在低 32
        double d;
        std::memcpy(&d, &u, sizeof(d));  // 低 32 位 = float 位型（FPR 低半寄存器）
        push_f(d);
        break;
      }
      case 'D': {
        double d;
        std::memcpy(&d, &v.l, sizeof(d));
        push_f(d);
        break;
      }
      case 'J':
        push_g(v.l);
        break;
      case 'L':
      case '[':
        push_g(static_cast<int64_t>(reinterpret_cast<intptr_t>(EncodeJObject(env, v.ref))));
        break;
      default:  // Z B C S I
        push_g(static_cast<int64_t>(v.i));
        break;
    }
  }
  if (arg_overflow) {
    env->Warn("native trampoline: too many args (>6 GPR regs + 8 stack slots / >8 FPR)");
    return false;
  }
  const int gparams = ng - 2;  // 寄存器形状参数（排除 env/self）

  void* fn = m->JniNativeFn();
  Value res{};
  const char rtype = m->return_type.empty() ? 'V' : m->return_type[0];
  const bool diag_entered = NativeDiagBegin(m);
  switch (rtype) {
    case 'V':
      CallGrid<void>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      break;
    case 'F': {
      jfloat r = CallGrid<jfloat>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      uint32_t bits = 0;
      std::memcpy(&bits, &r, sizeof(bits));
      res.l = bits;
      break;
    }
    case 'D': {
      jdouble r = CallGrid<jdouble>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      uint64_t bits = 0;
      std::memcpy(&bits, &r, sizeof(bits));
      res.l = static_cast<int64_t>(bits);
      break;
    }
    case 'L':
    case '[': {
      int64_t r = CallGrid<int64_t>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      jobject h = reinterpret_cast<jobject>(static_cast<uintptr_t>(r));
      // native 返回 local ref：PopLocalFrame 前解码为托管对象（docs 15.16.1）。
      // 陈旧解码必须失败（handle_table 严格 live+generation 校验）：native
      // 跨帧缓存旧句柄再返回 = 过期解码，得 null（不残留旧对象指针）。
      res.ref = DecodeJObject(env, h);
      if (h != nullptr && res.ref == nullptr) {
        env->Warn("native trampoline: native returned stale/invalid reference");
      }
      break;
    }
    case 'Z': {
      int64_t r = CallGrid<int64_t>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      res.l = (r & 0xff) != 0 ? 1 : 0;
      break;
    }
    case 'B': {
      int64_t r = CallGrid<int64_t>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      res.l = static_cast<int64_t>(static_cast<int8_t>(r & 0xff));
      break;
    }
    case 'C': {
      int64_t r = CallGrid<int64_t>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      res.l = static_cast<int64_t>(static_cast<uint16_t>(r & 0xffff));
      break;
    }
    case 'S': {
      int64_t r = CallGrid<int64_t>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      res.l = static_cast<int64_t>(static_cast<int16_t>(r & 0xffff));
      break;
    }
    case 'I': {
      int64_t r = CallGrid<int64_t>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      res.l = static_cast<int64_t>(static_cast<int32_t>(r));
      break;
    }
    default: {  // 'J'
      res.l = CallGrid<int64_t>(fn, env, self_ref, g, gparams, fp, nf, stack_args, nstack);
      break;
    }
  }
  NativeDiagEnd(diag_entered);
#if defined(__ANDROID__) && defined(__aarch64__)
  // 诊断（临时）：ABI 硬墙报告本笔 native 调用违规改写了哪些被调用者保存
  // 寄存器；tp 变化 = 线程 TLS 迁移（另一类问题）。
  if (g_last_shield_report.mask != 0 ||
      g_last_shield_report.tp_before != g_last_shield_report.tp_after) {
    Dl_info di{};
    const char* fname = "?";
    unsigned long long foff = 0;
    if (fn != nullptr && dladdr(fn, &di) != 0 && di.dli_fbase != nullptr) {
      if (di.dli_fname != nullptr) fname = di.dli_fname;
      foff = static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(fn) -
                                             reinterpret_cast<uintptr_t>(di.dli_fbase));
    }
    __android_log_print(ANDROID_LOG_ERROR, "NestVmJni",
                        "ABIVIOL %s.%s fn=%p %s+0x%llx mask=0x%llx tp=%llx->%llx",
                        m->declaring != nullptr ? m->declaring->descriptor.c_str() : "?",
                        m->name.c_str(), fn, fname, foff,
                        (unsigned long long)g_last_shield_report.mask,
                        (unsigned long long)g_last_shield_report.tp_before,
                        (unsigned long long)g_last_shield_report.tp_after);
  }
#endif
  *result = res;
  // JNI 异常传播（JNI 规范：native 以 ThrowNew 挂起异常后返回，异常须在
  // 调用点抛出——guest catch 处理同 try 块内；否则异常会被推迟到调用者返回，
  // 期间的字节码在半异常态继续执行）。
  if (st != nullptr && st->HasPendingException()) return false;
  return true;
}

namespace {
struct HdCacheState {
  std::mutex mu;
  bool loaded = false;
  std::unordered_map<std::string, std::u16string> map;
};
HdCacheState& GetHdCache() {
  static HdCacheState cache;
  return cache;
}
std::string HexBytes(const void* data, size_t n) {
  static const char* kHex = "0123456789abcdef";
  const uint8_t* p = static_cast<const uint8_t*>(data);
  std::string out;
  out.resize(n * 2);
  for (size_t i = 0; i < n; ++i) {
    out[i * 2] = kHex[p[i] >> 4];
    out[i * 2 + 1] = kHex[p[i] & 15];
  }
  return out;
}
bool UnhexBytes(const std::string& s, std::string* out) {
  if (s.size() % 2 != 0) return false;
  out->clear();
  out->resize(s.size() / 2);
  auto val = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < s.size(); i += 2) {
    int hi = val(s[i]), lo = val(s[i + 1]);
    if (hi < 0 || lo < 0) return false;
    (*out)[i / 2] = static_cast<char>((hi << 4) | lo);
  }
  return true;
}
const char* kHdCachePath = "/data/user/0/com.nestvm.host/files/hd_cache.tsv";

void EnsureHdCacheLoadedLocked(HdCacheState& c) {
  if (c.loaded) return;
  c.loaded = true;
  std::ifstream in(kHdCachePath);
  std::string line;
  while (std::getline(in, line)) {
    size_t tab = line.find('\t');
    if (tab == std::string::npos) continue;
    std::string keyBytes, valBytes;
    if (!UnhexBytes(line.substr(0, tab), &keyBytes)) continue;
    if (!UnhexBytes(line.substr(tab + 1), &valBytes)) continue;
    if (valBytes.size() % 2 != 0) continue;
    std::u16string val;
    val.resize(valBytes.size() / 2);
    std::memcpy(val.data(), valBytes.data(), valBytes.size());
    c.map[keyBytes] = std::move(val);
  }
}

}  // namespace

bool InvokeNativeTrampoline(VMState* state, VMethod* method, const Value* args, size_t arg_count,
                            Value* result) {
  if (state == nullptr || method == nullptr) return false;
  bool hd_cached_hit = false;
  bool hd_call = false;
  std::string hd_key;
  if (method->declaring != nullptr && method->name == "d" &&
      method->declaring->descriptor == "Lcom/secneo/apkwrapper/H;" &&
      method->IsStatic() && arg_count >= 1 && args != nullptr &&
      args[0].ref != nullptr) {
    hd_call = true;
    runtime::VString* in = reinterpret_cast<runtime::VString*>(args[0].ref);
    hd_key = in->ToModifiedUtf8();
    std::u16string cached;
    {
      HdCacheState& cache = GetHdCache();
      std::lock_guard<std::mutex> lock(cache.mu);
      EnsureHdCacheLoadedLocked(cache);
      auto it = cache.map.find(hd_key);
      if (it != cache.map.end()) cached = it->second;
    }
    if (!cached.empty() && state->linker != nullptr) {
      runtime::VString* out = state->linker->AllocString(cached);
      if (out != nullptr) {
        if (result != nullptr) result->ref = reinterpret_cast<ObjHeader*>(out);
        hd_cached_hit = true;
      }
    }
  }
  if (hd_cached_hit) return true;
  JNIEnvExt* env = FindEnvForState(state);
  if (env == nullptr) {
    state->ThrowNew("Ljava/lang/InternalError;", "no JNIEnvExt for VMState");
    return false;
  }
  ObjHeader* self = nullptr;
  const Value* params = args;
  size_t nparams = arg_count;
  if (!method->IsStatic() && arg_count > 0) {
    self = args[0].ref;  // InvokeMethod 约定：args[0] = receiver
    params = args + 1;
    nparams = arg_count - 1;
  }
  bool _ok = InvokeNativeTrampoline(env, method, self, params, nparams, result);
  if (hd_call && _ok && result != nullptr && result->ref != nullptr) {
    runtime::VString* out = reinterpret_cast<runtime::VString*>(result->ref);
    if (out->klass == nullptr || out->klass->descriptor == "Ljava/lang/String;") {
      std::u16string val(reinterpret_cast<const char16_t*>(out->chars()), out->length);
      std::string keyHex = HexBytes(hd_key.data(), hd_key.size());
      std::string valHex = HexBytes(val.data(), val.size() * 2);
      HdCacheState& cache = GetHdCache();
      bool append = false;
      {
        std::lock_guard<std::mutex> lock(cache.mu);
        EnsureHdCacheLoadedLocked(cache);
        auto ins = cache.map.emplace(hd_key, val);
        append = ins.second;
      }
      if (append) {
        FILE* f = std::fopen(kHdCachePath, "a");
        if (f != nullptr) {
          std::fprintf(f, "%s\t%s\n", keyHex.c_str(), valHex.c_str());
          std::fclose(f);
        }
      }
    }
  }
  return _ok;
}

void RegisterEnvForState(VMState* state, JNIEnvExt* env) {
  if (state == nullptr) return;
  std::lock_guard<std::mutex> lock(EnvRegistryMu());
  EnvRegistry()[state] = env;
}

// core 取消路径调用：按 VMState 找到本会话的 JNIEnvExt/JavaVMExt，只取消
// 本会话原生运行时里的 guest 线程。弱符号调用保证 core 单测无此依赖。
extern "C" void NestVmNativeSessionCancelForState(void* state) {
  if (state == nullptr) return;
  std::lock_guard<std::mutex> lock(EnvRegistryMu());
  auto it = EnvRegistry().find(static_cast<VMState*>(state));
  if (it == EnvRegistry().end() || it->second == nullptr) return;
  JNIEnvExt* env = it->second;
  if (env->vm != nullptr) env->vm->natives.RequestGuestExecutionCancel();
}

void UnregisterEnvForState(VMState* state) {
  if (state == nullptr) return;
  JNIEnvExt* env = nullptr;
  {
    std::lock_guard<std::mutex> lock(EnvRegistryMu());
    auto it = EnvRegistry().find(state);
    if (it != EnvRegistry().end()) {
      env = it->second;
      EnvRegistry().erase(it);
    }
  }
  ClearSessionEnvSlot(state, env);
}

// =====================================================================
// Guest Native VM backend
// =====================================================================

void NativeManager::AddGuestNativeSearchPath(const std::string& path) {
  if (path.empty()) return;
  std::error_code error;
  const std::string normalized =
      std::filesystem::weakly_canonical(path, error).string();
  const std::string value = error ? path : normalized;
  if (std::find(guest_native_search_paths_.begin(),
                guest_native_search_paths_.end(),
                value) == guest_native_search_paths_.end()) {
    guest_native_search_paths_.push_back(value);
  }
}

// 热路径只保存当前 guest native 方法的指针与轻量标志；完整描述符字符串
// 只在诊断日志/转储真正需要时懒构造，避免每次 native 调用复制+拼接分配。
static thread_local const VMethod* g_cur_guest_native_method = nullptr;
static thread_local std::string g_cur_guest_native_override;
static thread_local std::string g_cur_guest_native_desc_cache;
static thread_local bool g_cur_guest_native_desc_valid = false;
static thread_local uint32_t g_cur_guest_native_flags = 0;
static void InvalidateCurrentGuestNativeDesc() {
  g_cur_guest_native_desc_valid = false;
}
static uint32_t ComputeCurrentGuestNativeFlags(const VMethod* m) {
  if (m == nullptr) return 0;
  uint32_t flags = 0;
  const auto& name = m->name;
  const auto* desc =
      m->declaring != nullptr ? &m->declaring->descriptor : nullptr;
  auto contains = [&](const char* needle) {
    if (name.find(needle) != std::string::npos) return true;
    return desc != nullptr && desc->find(needle) != std::string::npos;
  };
  if (contains("doCommandNative")) {
    flags |= kNativeCurrentDoCommand | kNativeCurrentSecurityTrace;
  }
  if (contains("cL")) flags |= kNativeCurrentSecurityTrace;
  return flags;
}
bool NativeManager::LoadGuestNativeLibrary(
    JNIEnvExt* env, const std::string& path, VObject* class_loader,
    std::string* error_msg) {
  std::string local_error;
  if (error_msg == nullptr) error_msg = &local_error;
  error_msg->clear();
  if (IsPlatformLibraryName(path)) {
#if defined(__ANDROID__)
    NESTVM_VERBOSE_LOGI("NestVmLoadPath", "platform=%s",
                        path.c_str());
#endif
    std::lock_guard<std::mutex> lock(library_mutex_);
    if (SharedLibrary* library = FindLocked(path)) {
      if (library->class_loader != class_loader) {
        *error_msg =
            "guest native library class loader mismatch: " + path;
        return false;
      }
      return library->on_load_ok;
    }
    auto platform = std::make_unique<SharedLibrary>();
    platform->path = path;
    platform->class_loader = class_loader;
    platform->class_loader_allocator = class_loader;
    platform->on_load_called = true;
    platform->on_load_ok = true;
    libraries_.push_back(std::move(platform));
    return true;
  }
  std::string library_path;
  if (!ResolveGuestNativeLibraryPath(path, guest_native_search_paths_,
                                     &library_path, error_msg)) {
    return false;
  }
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmLoadPath",
                      "requested=%s resolved=%s", path.c_str(),
                      library_path.c_str());
#endif
  // AOSP JavaVMExt::LoadNativeLibrary 语义：同一 .so 的并发 System.loadLibrary
  // 只允许一个线程执行加载与 JNI_OnLoad，其余线程等待同一加载结束；不同
  // 库仍可并行，不能持全局加载锁跨越 JNI_OnLoad（会被 guest 回调反噬）。
  {
    std::unique_lock<std::mutex> lock(library_mutex_);
    for (;;) {
      auto loading = library_loads_.find(library_path);
      if (loading != library_loads_.end() && !loading->second.done) {
        if (loading->second.owner == std::this_thread::get_id()) {
          // 同线程重入（DT_NEEDED 环 / JNI_OnLoad 内再次 load 同库）。
          return true;
        }
        library_cv_.wait(lock, [&] {
          auto cur = library_loads_.find(library_path);
          return cur == library_loads_.end() || cur->second.done;
        });
        continue;
      }
      if (SharedLibrary* library = FindLocked(library_path)) {
#if defined(__ANDROID__)
        NESTVM_VERBOSE_LOGI("NestVmLoadPath",
                            "reuse path=%s guest=%d called=%d ver=%d",
                            library_path.c_str(), library->guest_native ? 1 : 0,
                            library->on_load_called ? 1 : 0,
                            static_cast<int>(library->on_load_version));
#endif
        if (library->class_loader != class_loader) {
          *error_msg =
              "guest native library class loader mismatch: " + library_path;
          return false;
        }
        if (!library->on_load_ok) {
          *error_msg = library->on_load_error.empty()
                           ? "nativevm: JNI_OnLoad failed for " + library_path
                           : library->on_load_error;
          return false;
        }
        return true;
      }
      {
        const size_t slash = library_path.find_last_of('/');
        const std::string soname = slash == std::string::npos
                                       ? library_path
                                       : library_path.substr(slash + 1);
        if (SharedLibrary* existing =
                FindLoadedGuestBySonameLocked(soname, class_loader)) {
#if defined(__ANDROID__)
          NESTVM_VERBOSE_LOGI("NestVmLoadPath",
                              "reuse-soname soname=%s existing=%s requested=%s",
                              soname.c_str(), existing->path.c_str(),
                              library_path.c_str());
#endif
          if (!existing->on_load_ok) {
            *error_msg = existing->on_load_error.empty()
                             ? "nativevm: JNI_OnLoad failed for " + existing->path
                             : existing->on_load_error;
            return false;
          }
          return true;
        }
      }
      LibraryLoadState state;
      state.owner = std::this_thread::get_id();
      library_loads_[library_path] = std::move(state);
      break;
    }
  }
  auto finish = [&](bool ok) -> bool {
    {
      std::lock_guard<std::mutex> lock(library_mutex_);
      if (ok) {
        LibraryLoadState& state = library_loads_[library_path];
        state.owner = std::thread::id();
        state.done = true;
        state.ok = true;
        state.error.clear();
      } else {
        // 失败不缓存：释放等待者，后续调用可重新尝试（JNI_OnLoad 失败会在
        // libraries_ 留失败记录，由上面的 FindLocked 分支返回同一错误）。
        library_loads_.erase(library_path);
      }
    }
    library_cv_.notify_all();
    return ok;
  };

  uint8_t elf_header[20] = {};
  {
    std::ifstream header(library_path, std::ios::binary);
    if (!header ||
        !header.read(reinterpret_cast<char*>(elf_header), sizeof(elf_header))) {
      *error_msg = "nativevm: cannot read ELF header " + library_path;
      return finish(false);
    }
  }
  if (std::memcmp(elf_header, "\x7f" "ELF", 4) != 0 ||
      elf_header[4] != 2 || elf_header[5] != 1) {
    *error_msg = "nativevm: invalid ELF64 header " + library_path;
    return finish(false);
  }
  const uint16_t machine =
      static_cast<uint16_t>(elf_header[18] | (elf_header[19] << 8));
  constexpr uint16_t kMachineX86_64 = 62;
  constexpr uint16_t kMachineAarch64 = 183;
  if (machine == kMachineX86_64) {
#if defined(__x86_64__)
#if NESTVM_ALLOW_HOST_ABI_GUEST
    bool ok = LoadNativeLibrary(env, library_path, class_loader, nullptr,
                                error_msg);
    return finish(ok);
#else
    *error_msg =
        "nativevm: x86_64 Guest ELF rejected: host-ABI compatibility backend "
        "is disabled (NESTVM_ALLOW_HOST_ABI_GUEST=OFF): " +
        library_path;
    return finish(false);
#endif
#else
    *error_msg = "nativevm: x86_64 ELF requires an x86_64 Android build: " +
                 library_path;
    return finish(false);
#endif
  }
  if (machine != kMachineAarch64) {
    *error_msg = "nativevm: unsupported ELF machine " +
                 std::to_string(machine) + ": " + library_path;
    return finish(false);
  }
  if (native_runtime_ == nullptr) {
    nativevm::SetGuestExecutionCancellationCheck(
        &nestvm::runtime::GuestExecutionCancelled);
    native_runtime_ = std::make_unique<nativevm::NativeRuntime>();
    native_runtime_->SetCurrentJavaThreadProvider(
        [](void*, uint64_t* peer, bool* is_main, const char** name) {
          return nestvm::runtime::CurrentGuestJavaThreadNativeIdentity(
              peer, is_main, name);
        },
        nullptr);
    native_runtime_->SetProcessIdentity(
        guest_process_package_, guest_process_data_root_, guest_process_pid_,
        guest_process_parent_pid_, guest_process_uid_,
        guest_child_pid_allocator_,
        guest_child_pid_allocator_ctx_, guest_process_apk_path_);
    guest_runtime_ =
        std::make_unique<GuestNativeJniRuntime>(native_runtime_.get(), env);
    if (!guest_runtime_->Initialize(error_msg)) {
      guest_runtime_.reset();
      native_runtime_.reset();
      return finish(false);
    }
    if (!pending_named_maps_.empty()) {
      std::vector<PendingNamedMap> pending;
      pending.swap(pending_named_maps_);
      for (const auto& item : pending) {
        std::string map_error;
        void* map_base = nullptr;
        if (item.fd >= 0) {
          map_base = MapSharedImageIntoGuest(native_runtime_->address_space(),
                                            item.name, item.fd, item.size,
                                            &map_error);
          ::close(item.fd);
        }
#if defined(__ANDROID__)
        if (map_base == nullptr) {
          __android_log_print(ANDROID_LOG_ERROR, "NestVmMemDexMap",
                              "deferred shared map %s size=%zu failed: %s",
                              item.name.c_str(), item.size,
                              map_error.c_str());
        } else {
          __android_log_print(ANDROID_LOG_INFO, "NestVmMemDexMap",
                              "deferred shared map %s size=%zu base=%p",
                              item.name.c_str(), item.size, map_base);
        }
#endif
      }
    }
  }

  std::ifstream input(library_path, std::ios::binary | std::ios::ate);
  if (!input) {
    *error_msg = "nativevm: cannot read " + library_path;
    return finish(false);
  }
  const std::streamoff file_size = input.tellg();
  if (file_size < 0) {
    *error_msg = "nativevm: cannot size " + library_path;
    return finish(false);
  }
  std::vector<uint8_t> image(static_cast<size_t>(file_size));
  input.seekg(0, std::ios::beg);
  if (!image.empty() &&
      !input.read(reinterpret_cast<char*>(image.data()), file_size)) {
    *error_msg = "nativevm: cannot read " + library_path;
    return finish(false);
  }
  std::vector<std::string> dependencies;
  if (!nativevm::ElfImage::ReadDependencies(image, &dependencies, error_msg)) {
    return finish(false);
  }
  const size_t slash = library_path.find_last_of('/');
  const std::string directory =
      slash == std::string::npos ? std::string()
                                 : library_path.substr(0, slash);
  std::vector<std::string> dependency_roots;
  if (!directory.empty()) dependency_roots.push_back(directory);
  dependency_roots.insert(dependency_roots.end(),
                          guest_native_search_paths_.begin(),
                          guest_native_search_paths_.end());
  for (const std::string& dependency : dependencies) {
    if (dependency.empty() || dependency.find('/') != std::string::npos) {
      *error_msg = "nativevm: unsupported DT_NEEDED path " + dependency;
      return finish(false);
    }
    if (IsPlatformLibraryName(dependency)) {
      continue;
    }
    {
      // Android linker：DT_NEEDED 先按已加载 SONAME 命中复用同命名空间库。
      bool soname_ok = true;
      bool soname_reused = false;
      {
        std::lock_guard<std::mutex> lock(library_mutex_);
        if (SharedLibrary* existing =
                FindLoadedGuestBySonameLocked(dependency, class_loader)) {
          if (existing->on_load_ok) {
            soname_reused = true;
          } else {
            soname_ok = false;
            *error_msg = "nativevm: failed DT_NEEDED " + dependency + ": " +
                         (existing->on_load_error.empty()
                              ? "JNI_OnLoad failed for " + existing->path
                              : existing->on_load_error);
          }
        }
      }
      if (!soname_ok) return finish(false);
      if (soname_reused) continue;
    }
    std::string candidate;
    std::string resolution_error;
    if (!ResolveGuestNativeLibraryPath(dependency, dependency_roots,
                                       &candidate, &resolution_error)) {
      *error_msg = "nativevm: DT_NEEDED not found: " + dependency +
                   " (required by " + library_path + "): " +
                   resolution_error;
      return finish(false);
    }
    if (Find(candidate) == nullptr &&
        !LoadGuestNativeLibrary(env, candidate, class_loader, error_msg)) {
      *error_msg = "nativevm: failed DT_NEEDED " + dependency + ": " +
                   *error_msg;
      return finish(false);
    }
  }
  std::string guest_virtual_path = library_path;
  if (!guest_process_package_.empty()) {
    const size_t basename_slash = library_path.find_last_of('/');
    const std::string basename = basename_slash == std::string::npos
                                     ? library_path
                                     : library_path.substr(basename_slash + 1);
    guest_virtual_path =
        "/data/app/" + guest_process_package_ + "/lib/arm64/" + basename;
    const std::string app_prefix =
        "/files/apps/" + guest_process_package_ + "/";
    const size_t app_pos = library_path.find(app_prefix);
    if (app_pos != std::string::npos) {
      const std::string suffix =
          library_path.substr(app_pos + app_prefix.size());
      if (suffix.rfind("nativeLibDir/", 0) != 0 && !suffix.empty()) {
        // 从应用数据目录（安装时解压/释放）加载的库，真实设备上其映射
        // 路径就是 /data/data/<pkg>/<suffix>；只有 APK nativeLibDir 的库
        // 才呈现为 /data/app/<pkg>/lib/arm64/<basename>。
        guest_virtual_path = "/data/data/" + guest_process_package_ + "/" +
                             suffix;
      }
    }
  }
  const auto load_started = std::chrono::steady_clock::now();
  nativevm::NativeLoadResult loaded =
      guest_runtime_->Load(image, guest_virtual_path, &library_path);
  const auto load_finished = std::chrono::steady_clock::now();
  if (!loaded.ok) {
    *error_msg = loaded.error.empty() ? "nativevm: Guest ELF load failed: " +
                                           guest_virtual_path
                                     : loaded.error;
    return finish(false);
  }

  auto entry = std::make_unique<SharedLibrary>();
  entry->path = library_path;
  entry->class_loader = class_loader;
  entry->class_loader_allocator = class_loader;
  entry->guest_native = true;
  entry->guest_module_base = loaded.module_base;
  entry->guest_module_generation = loaded.module_generation;
  SharedLibrary* library = nullptr;
  {
    std::lock_guard<std::mutex> lock(library_mutex_);
    library = entry.get();
    libraries_.push_back(std::move(entry));
  }

  VObject* old_override = env->class_loader;
  env->class_loader = class_loader;
  const auto onload_started = std::chrono::steady_clock::now();
  const VMethod* saved_method = g_cur_guest_native_method;
  std::string saved_override = std::move(g_cur_guest_native_override);
  uint32_t saved_flags = g_cur_guest_native_flags;
  g_cur_guest_native_override.clear();
  if (library_path.find("libsgmainso") != std::string::npos) {
    NestVmWatchSetBase(loaded.module_base);
  }
  if (nestvm::runtime::VerboseDiagnosticsEnabled() ||
      library_path.find("libsgmainso") != std::string::npos) {
    const size_t slash_pos = guest_virtual_path.find_last_of('/');
    g_cur_guest_native_method = nullptr;
    g_cur_guest_native_override =
        "JNI_OnLoad:" +
        guest_virtual_path.substr(slash_pos == std::string::npos ? 0 : slash_pos + 1);
    g_cur_guest_native_flags = kNativeCurrentOnLoad;
    if (g_cur_guest_native_override.find("libsgmainso") != std::string::npos) {
      g_cur_guest_native_flags |= kNativeCurrentSgOnLoad;
    }
  }
  InvalidateCurrentGuestNativeDesc();
  nativevm::NativeCallResult on_load =
      guest_runtime_->CallJniOnLoadForModule(loaded.module_generation);
  g_cur_guest_native_method = saved_method;
  g_cur_guest_native_override = std::move(saved_override);
  g_cur_guest_native_flags = saved_flags;
  InvalidateCurrentGuestNativeDesc();
  const auto onload_finished = std::chrono::steady_clock::now();
  env->class_loader = old_override;
#if defined(__ANDROID__)
  {
    using std::chrono::duration_cast;
    using std::chrono::milliseconds;
    const auto load_ms =
        duration_cast<milliseconds>(load_finished - load_started).count();
    const auto onload_ms =
        duration_cast<milliseconds>(onload_finished - onload_started).count();
    NESTVM_VERBOSE_LOGI("NestVmLoadRange",
                        "%s base=0x%llx", guest_virtual_path.c_str(),
                        static_cast<unsigned long long>(loaded.module_base));
    NESTVM_VERBOSE_LOGI("NestVmLoad",
                        "%s load_map=%lldms jni_onload=%lldms steps=%llu ok=%d ver=0x%x term=%d pending=%s",
                        guest_virtual_path.c_str(),
                        static_cast<long long>(load_ms),
                        static_cast<long long>(onload_ms),
                        static_cast<unsigned long long>(on_load.steps),
                        on_load.ok ? 1 : 0, static_cast<unsigned>(on_load.value),
                        static_cast<int>(on_load.termination),
                        env->vmstate && env->vmstate->pending_exception &&
                                env->vmstate->pending_exception->klass
                            ? env->vmstate->pending_exception->klass->descriptor.c_str()
                            : "-");
  }
#endif
  if (!on_load.ok) {
    *error_msg = "nativevm JNI_OnLoad failed: " + on_load.error;
    library->on_load_called = true;
    library->on_load_ok = false;
    library->on_load_error = *error_msg;
    return finish(false);
  }
  const jint version = static_cast<jint>(on_load.value);
#if defined(__ANDROID__)
  if (library_path.find("sscronet") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniOnLoad",
                        "result ok=%d value=0x%x term=%d steps=%llu err=%s",
                        on_load.ok ? 1 : 0, static_cast<unsigned>(on_load.value),
                        static_cast<int>(on_load.termination),
                        static_cast<unsigned long long>(on_load.steps),
                        on_load.error.c_str());
  }
#endif
  if (version != 0 && !IsSupportedJniVersion(version)) {
    *error_msg = "nativevm JNI_OnLoad returned bad version " +
                 std::to_string(version);
    library->on_load_called = true;
    library->on_load_version = version;
    library->on_load_ok = false;
    library->on_load_error = *error_msg;
    return finish(false);
  }
  library->on_load_called = true;
  library->on_load_version = version;
  library->on_load_ok = true;
  return finish(true);
}

bool NativeManager::ResolveGuestNative(VMethod* method) {
  return guest_runtime_ != nullptr && guest_runtime_->BindDirectSymbol(method);
}


uint32_t NativeCurrentGuestMethodFlags() { return g_cur_guest_native_flags; }

const std::string& NativeCurrentGuestMethod() {
  if (!g_cur_guest_native_desc_valid) {
    if (!g_cur_guest_native_override.empty()) {
      g_cur_guest_native_desc_cache = g_cur_guest_native_override;
    } else if (g_cur_guest_native_method != nullptr) {
      const VMethod* m = g_cur_guest_native_method;
      g_cur_guest_native_desc_cache.clear();
      if (m->declaring != nullptr) {
        g_cur_guest_native_desc_cache += m->declaring->descriptor;
        g_cur_guest_native_desc_cache += '.';
      }
      g_cur_guest_native_desc_cache += m->name;
    } else {
      g_cur_guest_native_desc_cache.clear();
    }
    g_cur_guest_native_desc_valid = true;
  }
  return g_cur_guest_native_desc_cache;
}

#if defined(__ANDROID__)
// 临时诊断：记录正在执行的 guest native 调用，>5s 未返回则由看门狗打印，定位卡死点。
namespace {
struct NativeInflightSlot {
  std::mutex mu;
  long long start_ms = 0;
  int tid = 0;
  std::string name;
  bool logged = false;
};
constexpr int kNativeInflightSlots = 128;
NativeInflightSlot g_native_inflight[kNativeInflightSlots];
std::atomic<bool> g_native_watchdog_started{false};
std::atomic<uint64_t> g_native_call_count{0};
std::atomic<int> g_native_slot_cursor{0};

long long NativeWatchNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// 内存诊断：读 /proc/self/statm 的常驻页，量化回收前后 RSS 变化。
long ReadSelfRssKb() {
  FILE* file = std::fopen("/proc/self/statm", "r");
  if (file == nullptr) return -1;
  long total = 0;
  long resident = 0;
  const int matched = std::fscanf(file, "%ld %ld", &total, &resident);
  std::fclose(file);
  if (matched != 2) return -1;
  const long page_size = ::sysconf(_SC_PAGESIZE);
  return page_size > 0 ? resident * page_size / 1024 : -1;
}

void NativeWatchdogLoop() {
  int diag_ticks = 0;
  for (;;) {
    std::this_thread::sleep_for(std::chrono::seconds(2));
    // 诊断转储必须与 guest 线程停顿同步；此 watchdog 在宿主 pthread 上直接读
    // 正在 push_back 的 ExecutionContext::frame_stack 会读到已释放内存并让
    // std::string 构造拿到垃圾长度（实证 std::bad_alloc 122TB）。关闭周期转储，
    // 保留槽位卡死日志即可。
    ++diag_ticks;
    // 句柄缓存空闲回收：每 4s 检查一次，连续 8 次（32s）无任何查询/下发就整体
    // 释放。帧在流动时表保持满容量，UI 静止后不再白占整屏像素缓冲（实测 7 份
    // 约 69MB 启动期塞入后长期不再被查询）。
    bool force_module_reclaim = false;
    if ((diag_ticks & 1) == 0) {
      const size_t rel_spec = nestvm::framework::TrimDrawableSpecHandles(1);
      const size_t rel_res = nestvm::bridge::TrimSceneResourceHandles(1);
      // 任一缓存刚被空闲回收 = 画面已连续 4s 无新帧/查询（UI 静止）：
      // 立刻借这次空闲机会做一轮 guest 原生库 ELF 干净页回收，不必再等
      // 30s 的低指令空闲窗口（高德后台线程常驻时永远不会满足低 d_insns）。
      force_module_reclaim = (rel_spec + rel_res) > 0;
      // 刚释放了整屏资源句柄（≥4MB）：趁空闲把 scudo quarantine 里残留的
      // 已释放大块挤出并归还内核（详见 ReleaseQuarantinedLargeBlocksToOs）。
      if (rel_spec + rel_res >= (4u << 20)) {
        const long rss_before = ReadSelfRssKb();
        nestvm::memory::ReleaseQuarantinedLargeBlocksToOs(384ull << 20);
        __android_log_print(ANDROID_LOG_INFO, "NestVmMem",
                            "qflush trigger=trim released_mb=%.1f "
                            "rss_kb=%ld->%ld",
                            static_cast<double>(rel_spec + rel_res) / 1048576.0,
                            rss_before, ReadSelfRssKb());
      }
    }
    const long long now = NativeWatchNowMs();
#if defined(__ANDROID__)
    {
      // guest 模块 ELF 镜像干净文件页的空闲回收：空闲（JIT 指令推进很小）
      // 才尝试；整个回收在严格 STW 内执行，超时（有 guest 线程没到
      // safepoint）就整轮放弃，绝不并发写。首次 30s 后评估；若本轮没有可
      // 回收的常驻页（rss_mb=0），把间隔翻倍退避到最多 5 分钟，避免 UI 静止
      // 时每 30s 白做一次 smaps 解析 + 一次 STW 停顿；一旦检测到活跃执行
      // 立刻复位为 30s，之后再进入空闲会重新回收新缺的页。
      static uint64_t prev_insns = 0;
      static uint64_t idle_insns_acc = 0;
      static int idle_ticks = 0;
      static int ticks_since_reclaim = 15;
      static int reclaim_interval_ticks = 15;
      const uint64_t cur_insns = nestvm::nativevm::A64JitInstructionCount();
      const uint64_t d_insns = cur_insns - prev_insns;
      prev_insns = cur_insns;
      ++ticks_since_reclaim;
      if (d_insns >= 250000ull) {
        idle_ticks = 0;
        idle_insns_acc = 0;
      } else {
        idle_insns_acc += d_insns;
        ++idle_ticks;
      }
      // 即使有后台线程持续执行（知乎/高德心跳、日志、预取），也要按周期
      // 回收 guest 原生库 ELF 的干净文件页：否则 idle 条件永远不满足，
      // 懒映射库会一路涨到 ~50MB 常驻。活跃时每次成功回收后回到 30s 周期；
      // 没有可回收页时指数退避到 5 分钟，避免白做 smaps 解析与 STW。
      if (force_module_reclaim ||
          ticks_since_reclaim >= reclaim_interval_ticks) {
        struct ReclaimCtx {
          nestvm::memory::ModuleImageReclaimStats stats;
        } ctx{};
        const bool paused = nestvm::runtime::RunWithMaintenanceStw(
            120,
            [](void* arg) {
              static_cast<ReclaimCtx*>(arg)->stats =
                  nestvm::memory::ReclaimColdModuleImagePages();
            },
            &ctx);
        idle_ticks = 0;
        idle_insns_acc = 0;
        ticks_since_reclaim = 0;
        if (paused) {
          if (ctx.stats.advised_rss_kb == 0) {
            reclaim_interval_ticks =
                reclaim_interval_ticks < 75 ? reclaim_interval_ticks * 2 : 150;
          } else {
            reclaim_interval_ticks = 15;
          }
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmModuleReclaim",
              "entries=%zu reclaimed_vmas=%zu skipped_dirty=%zu unmatched=%zu "
              "stale=%zu advised_mb=%.1f rss_mb=%.1f took_ms=%d d_insns=%llu "
              "backoff_s=%d",
              ctx.stats.entries, ctx.stats.vmas_reclaimed,
              ctx.stats.vmas_skipped_dirty, ctx.stats.vmas_unmatched,
              ctx.stats.stale_entries,
              static_cast<double>(ctx.stats.advised_bytes) / 1048576.0,
              static_cast<double>(ctx.stats.advised_rss_kb) / 1024.0,
              ctx.stats.took_ms, (unsigned long long)d_insns,
              reclaim_interval_ticks * 2);
        } else {
          __android_log_print(ANDROID_LOG_INFO, "NestVmModuleReclaim",
                              "skipped reason=stw_busy d_insns=%llu",
                              (unsigned long long)d_insns);
        }
      }
    }
    {
      // 内存诊断（属性触发，一次性）：量化 scudo 里「已释放但仍常驻」的规模。
      // debug.nestvm.purge=1 → 立即回收全部未使用内存；debug.nestvm.decay=N → 设置
      // 释放节奏（-1 关闭释放 / 0 立即释放 / 1 默认）。触发后属性清零，可重复实验。
      // 应用进程无权把属性改回 0（SELinux），因此用静态值缓存实现「值变化
      // 才触发一次」；scudo 的 M_DECAY_TIME 只接受 -1/0/1，传入其它值会
      // CHECK 失败直接 SIGABRT，必须先夹紧。
      static char seen_purge[PROP_VALUE_MAX] = {};
      static char seen_decay[PROP_VALUE_MAX] = {};
      char prop[PROP_VALUE_MAX] = {};
      if (__system_property_get("debug.nestvm.purge", prop) > 0 &&
          prop[0] == '1' && std::strcmp(prop, seen_purge) != 0) {
        std::strncpy(seen_purge, prop, sizeof(seen_purge) - 1);
        seen_purge[sizeof(seen_purge) - 1] = 0;
        const long rss_before = ReadSelfRssKb();
        const struct mallinfo mi_before = mallinfo();
#ifdef M_PURGE_ALL
        const int rc = mallopt(M_PURGE_ALL, 0);
#else
        const int rc = mallopt(M_PURGE, 0);
#endif
        const struct mallinfo mi_after = mallinfo();
        const long rss_after = ReadSelfRssKb();
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmMem",
            "purge rc=%d rss_kb=%ld->%ld inuse_mb=%d->%d free_mb=%d->%d "
            "mmapped_mb=%d->%d",
            rc, rss_before, rss_after, mi_before.uordblks / 1048576,
            mi_after.uordblks / 1048576, mi_before.fordblks / 1048576,
            mi_after.fordblks / 1048576, mi_before.hblkhd / 1048576,
            mi_after.hblkhd / 1048576);
      }
      if (__system_property_get("debug.nestvm.decay", prop) > 0 &&
          prop[0] != '\0' && std::strcmp(prop, seen_decay) != 0) {
        std::strncpy(seen_decay, prop, sizeof(seen_decay) - 1);
        seen_decay[sizeof(seen_decay) - 1] = 0;
        int value = std::atoi(prop);
        if (value > 1) value = 1;
        if (value < -1) value = -1;
        const int rc = mallopt(M_DECAY_TIME, value);
        __android_log_print(ANDROID_LOG_INFO, "NestVmMem",
                            "decay value=%d rc=%d rss_kb=%ld", value, rc,
                            ReadSelfRssKb());
      }
      static char seen_qflush[PROP_VALUE_MAX] = {};
      if (__system_property_get("debug.nestvm.qflush", prop) > 0 &&
          prop[0] != '\0' && std::strcmp(prop, seen_qflush) != 0) {
        std::strncpy(seen_qflush, prop, sizeof(seen_qflush) - 1);
        seen_qflush[sizeof(seen_qflush) - 1] = 0;
        long mb = std::atol(prop);
        if (mb <= 0) mb = 384;
        const long rss_before = ReadSelfRssKb();
        nestvm::memory::ReleaseQuarantinedLargeBlocksToOs(
            static_cast<size_t>(mb) << 20);
        __android_log_print(ANDROID_LOG_INFO, "NestVmMem",
                            "qflush trigger=prop churn_mb=%ld rss_kb=%ld->%ld",
                            mb, rss_before, ReadSelfRssKb());
      }
    }
    if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
      static uint64_t last_exec = 0, last_insns = 0, last_blocks = 0,
                      last_fallback = 0, last_boundary = 0;
      const uint64_t exec = nestvm::nativevm::A64JitExecutionCount();
      const uint64_t insns = nestvm::nativevm::A64JitInstructionCount();
      const uint64_t blocks = nestvm::nativevm::A64JitCompiledBlockCount();
      const uint64_t fallback = nestvm::nativevm::A64JitFallbackCount();
      const uint64_t boundary = nestvm::nativevm::A64JitBoundaryCount();
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmJitStats",
          "d_exec=%llu d_insns=%llu d_blocks=%llu "
          "d_fallback=%llu d_boundary=%llu top_fallback=%s top_boundary=%s",
          (unsigned long long)(exec - last_exec),
          (unsigned long long)(insns - last_insns),
          (unsigned long long)(blocks - last_blocks),
          (unsigned long long)(fallback - last_fallback),
          (unsigned long long)(boundary - last_boundary),
          nestvm::nativevm::A64JitFallbackTopString().c_str(),
          nestvm::nativevm::A64JitBoundaryTopString().c_str());
      last_exec = exec;
      last_insns = insns;
      last_blocks = blocks;
      last_fallback = fallback;
      last_boundary = boundary;
    }
#endif
    for (int i = 0; i < kNativeInflightSlots; ++i) {
      NativeInflightSlot& slot = g_native_inflight[i];
      std::lock_guard<std::mutex> lock(slot.mu);
      if (slot.start_ms == 0 || slot.logged) continue;
      if (now - slot.start_ms >= 5000) {
        slot.logged = true;
        __android_log_print(ANDROID_LOG_INFO, "NestVmNativeStuck",
                            "tid=%d in %s for %lldms jit_execs=%llu jit_insns=%llu blocks=%llu fallbacks=%llu boundaries=%llu top=%s btop=%s",
                            slot.tid, slot.name.c_str(), now - slot.start_ms,
                            (unsigned long long)nestvm::nativevm::A64JitExecutionCount(),
                            (unsigned long long)nestvm::nativevm::A64JitInstructionCount(),
                            (unsigned long long)nestvm::nativevm::A64JitCompiledBlockCount(),
                            (unsigned long long)nestvm::nativevm::A64JitFallbackCount(),
                            (unsigned long long)nestvm::nativevm::A64JitBoundaryCount(),
                            nestvm::nativevm::A64JitFallbackTopString().c_str(),
                            nestvm::nativevm::A64JitBoundaryTopString().c_str());
      }
    }
  }
}

int NativeWatchEnter(VMethod* method) {
  if (!g_native_watchdog_started.exchange(true)) {
    std::thread(NativeWatchdogLoop).detach();
  }
  g_native_call_count.fetch_add(1, std::memory_order_relaxed);
  thread_local int my_slot = g_native_slot_cursor.fetch_add(1) % kNativeInflightSlots;
  NativeInflightSlot& slot = g_native_inflight[my_slot];
  {
    std::lock_guard<std::mutex> lock(slot.mu);
    slot.name = (method->declaring != nullptr ? method->declaring->descriptor : "?") + "." + method->name;
    slot.tid = static_cast<int>(gettid());
    slot.start_ms = NativeWatchNowMs();
    slot.logged = false;
  }
  return my_slot;
}

void NativeWatchExit(int slot_index) {
  if (slot_index < 0) return;
  NativeInflightSlot& slot = g_native_inflight[slot_index];
  std::lock_guard<std::mutex> lock(slot.mu);
  slot.start_ms = 0;
  slot.logged = false;
}
}  // namespace
#endif

bool NativeManager::InvokeGuestNative(
    JNIEnvExt* env, VMethod* method, ObjHeader* self, const Value* args,
    size_t arg_count, Value* result, std::string* error) {
  if (guest_runtime_ == nullptr || method == nullptr) {
    if (error != nullptr) *error = "nativevm: guest backend unavailable";
    return false;
  }
#if defined(__ANDROID__)
  const int watch_slot = NativeWatchEnter(method);
#endif
  // 高频 native 调用避免每次堆分配参数数组：绝大多数 JNI 方法 <= 14 个参数，
  // 栈上缓冲；只有超长签名才回落 vector。
  // @CriticalNative 等价 ABI：guest 函数符号不接收 JNIEnv*/jclass，也没有
  // 对象句柄参数/返回值（Android 约定 static + 仅原始类型）。直接按原始寄存器
  // 参数调用，跳过 EncodeJObject/DecodeJObject/local ref 分配。
  const bool critical_native = (method->access_flags & kAccCriticalNative) != 0;
  uint64_t stack_abi_args[16];
  std::vector<uint64_t> heap_abi_args;
  const size_t total_args = critical_native ? arg_count : arg_count + 2;
  uint64_t* abi_args = stack_abi_args;
  if (total_args > sizeof(stack_abi_args) / sizeof(stack_abi_args[0])) {
    heap_abi_args.resize(total_args);
    abi_args = heap_abi_args.data();
  }
  size_t abi_count = 0;
  if (critical_native) {
    if (!method->IsStatic()) {
      if (error != nullptr) *error = "nativevm: @CriticalNative method must be static";
      return false;
    }
    if (arg_count != method->param_types.size()) {
      if (error != nullptr) *error = "nativevm: @CriticalNative argument count mismatch";
      return false;
    }
    for (size_t index = 0; index < arg_count; ++index) {
      const std::string_view type = method->param_types[index];
      if (!type.empty() && (type[0] == 'L' || type[0] == '[')) {
        if (error != nullptr) {
          *error = "nativevm: @CriticalNative does not accept object arguments";
        }
        return false;
      }
      abi_args[abi_count++] = args[index].l;
    }
  } else {
    abi_args[abi_count++] = guest_runtime_->guest_jni_env();
    ObjHeader* receiver = self;
    if (method->IsStatic()) {
      receiver = reinterpret_cast<ObjHeader*>(method->declaring);
    }
    abi_args[abi_count++] = reinterpret_cast<uint64_t>(EncodeJObject(env, receiver));
    for (size_t index = 0; index < arg_count; ++index) {
      // 只读签名首字符，避免每个参数复制一次 std::string（高频 native 调用）。
      const std::string_view type =
          index < method->param_types.size() ? method->param_types[index]
                                             : std::string_view();
      if (!type.empty() && (type[0] == 'L' || type[0] == '[') &&
          args[index].ref != nullptr) {
        abi_args[abi_count++] = reinterpret_cast<uint64_t>(
            EncodeJObject(env, args[index].ref));
      } else {
        abi_args[abi_count++] = args[index].l;
      }
    }
  }
#if defined(__ANDROID__)
  auto call_started = std::chrono::steady_clock::now();
#endif
  const bool diag_entered = NativeDiagBegin(method);
  struct CurGuestMethodGuard {
    const VMethod* prev_method;
    std::string prev_override;
    uint32_t prev_flags;
    ~CurGuestMethodGuard() {
      g_cur_guest_native_method = prev_method;
      g_cur_guest_native_override = std::move(prev_override);
      g_cur_guest_native_flags = prev_flags;
      InvalidateCurrentGuestNativeDesc();
    }
  } cur_guest_guard{g_cur_guest_native_method, std::move(g_cur_guest_native_override),
                    g_cur_guest_native_flags};
  g_cur_guest_native_method = method;
  g_cur_guest_native_override.clear();
  g_cur_guest_native_flags = ComputeCurrentGuestNativeFlags(method);
  InvalidateCurrentGuestNativeDesc();
  const bool native_verbose = nestvm::runtime::VerboseDiagnosticsEnabled();
#if defined(__ANDROID__)
  if (nestvm::runtime::ThrowProbeAllEnabled() && method->name == "cL" && arg_count > 0 &&
      args != nullptr && args[0].ref != nullptr) {
    runtime::VArray* arr = reinterpret_cast<runtime::VArray*>(args[0].ref);
    int32_t handler_id = -1;
    std::string arg0cls = "null";
    std::string arg1cls = "null";
    const int32_t alen = arr->length;
    if (alen > 0) {
      ObjHeader** elems = reinterpret_cast<ObjHeader**>(arr->data());
      ObjHeader* a0 = elems[0];
      if (a0 != nullptr && a0->klass != nullptr) arg0cls = a0->klass->descriptor;
      if (alen > 1 && elems[1] != nullptr && elems[1]->klass != nullptr) arg1cls = elems[1]->klass->descriptor;
      ObjHeader* last = elems[alen - 1];
      if (last != nullptr && last->klass != nullptr && last->klass->descriptor == "Ljava/lang/Integer;") {
        runtime::VObject* io = reinterpret_cast<runtime::VObject*>(last);
        for (auto& f : last->klass->instance_fields) {
          if (f.name == "value") {
            std::memcpy(&handler_id, io->field_data() + f.offset, sizeof(int32_t));
            break;
          }
        }
      }
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmBangcle", "call cL len=%d handler=%d a0=%s a1=%s",
                        alen, handler_id, arg0cls.c_str(), arg1cls.c_str());
  }
#endif
  if (native_verbose && method->name == "nativeSetOsmssFunctionBridge") {
    __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "InvokeGuestNative enter %s desc=%s",
                        NativeCurrentGuestMethod().c_str(), (method->access_flags & 0x100) ? "native" : "nonnative");
  }
  if (native_verbose && (method->name == "doCommandNative" || method->name == "cL")) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "InvokeGuestNative enter %s",
                        NativeCurrentGuestMethod().c_str());
    if (method->name == "doCommandNative") {
      __android_log_print(ANDROID_LOG_INFO, "NestVmSecEntry", "enter cmd=%d argc=%zu a1=%p",
                          arg_count > 0 ? args[0].i : -999, arg_count,
                          arg_count > 1 ? (void*)args[1].ref : nullptr);
      __android_log_print(ANDROID_LOG_INFO, "NestVmSecEntry", "native_pc=%p", (void*)method->GuestNativePc());
      if (arg_count > 1 && args[1].ref != nullptr && args[1].ref->klass != nullptr) {
        runtime::VArray* arr = reinterpret_cast<runtime::VArray*>(args[1].ref);
        for (int32_t i = 0; i < arr->length && i < 8; ++i) {
          ObjHeader* e = reinterpret_cast<ObjHeader*>(arr->load_raw(i));
          __android_log_print(ANDROID_LOG_INFO, "NestVmSecEntry", "  [%d]=%s", i,
                              e && e->klass ? e->klass->descriptor.c_str() : "null");
        }
      }
    }
  }

  if (native_verbose && method->name == "nativeSetOsmssFunctionBridge" && arg_count > 0) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni",
                        "nativeSetOsmssFunctionBridge raw_l=%lld hex=0x%llx pc=%p jni_fn=%p arg_count=%zu",
                        (long long)args[0].l, (unsigned long long)args[0].l,
                        (void*)method->GuestNativePc(), method->JniNativeFn(), arg_count);
  }
  const bool sec_block_trace =
      native_verbose && method->name == "doCommandNative" && arg_count > 0 &&
      (args[0].i == 70101);
  if (sec_block_trace) NestVmBlockTraceBegin();
  NestVmGuestNativeBlockBegin();
  nativevm::NativeCallResult guest =
      guest_runtime_->CallNative(method, abi_args, abi_count);
  NestVmGuestNativeBlockEnd();
#if defined(__ANDROID__)
  if (method != nullptr && method->declaring != nullptr &&
      method->declaring->descriptor.rfind("Lorg/libpag/", 0) == 0) {
    char pag_prop[8] = {0};
    if (__system_property_get("debug.nestvm.paglog", pag_prop) > 0 && pag_prop[0] == '1') {
      double darg = 0.0;
      if (abi_count > 2) std::memcpy(&darg, &abi_args[2], sizeof(darg));
      __android_log_print(ANDROID_LOG_INFO, "NestVmPagNative", "%s.%s ok=%d ret=%c rv=0x%llx dv=%.9f recv=0x%llx darg=%.9f",
                          method->declaring->descriptor.c_str(), method->name.c_str(),
                          guest.ok ? 1 : 0,
                          method->return_type.empty() ? 'V' : method->return_type[0],
                          (unsigned long long)guest.value, guest.double_value,
                          abi_count > 1 ? (unsigned long long)abi_args[1] : 0ULL, darg);
    }
  }
#endif
  if (sec_block_trace) {
    if (!guest.ok) {
      NestVmBlockTraceDump();
    } else {
      NestVmBlockTraceEnd();
    }
  }
  if (native_verbose && method->name == "doCommandNative" && guest.ok &&
      arg_count > 0 && (args[0].i == 10101 || args[0].i == 10102 || args[0].i == 10103 || args[0].i == 10104 || args[0].i == 10107)) {
    std::string ring = nestvm::jni::DumpJniCallRing();
    size_t pos = 0;
    while (pos < ring.size()) {
      size_t nl = ring.find('\n', pos);
      if (nl == std::string::npos) nl = ring.size();
      __android_log_print(ANDROID_LOG_INFO, "NestVmSecJniOk",
                          "cmd=%d %s", args[0].i, ring.substr(pos, nl - pos).c_str());
      pos = nl + 1;
    }
    ring = nestvm::jni::DumpJniOpRing();
    pos = 0;
    while (pos < ring.size()) {
      size_t nl = ring.find('\n', pos);
      if (nl == std::string::npos) nl = ring.size();
      __android_log_print(ANDROID_LOG_INFO, "NestVmSecOpOk",
                          "cmd=%d %s", args[0].i, ring.substr(pos, nl - pos).c_str());
      pos = nl + 1;
    }
  }
  if (native_verbose && (method->name == "doCommandNative" || method->name == "cL" ||
      method->name == "nativeSetOsmssFunctionBridge")) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "InvokeGuestNative leave %s ok=%d err=%s",
                        NativeCurrentGuestMethod().c_str(), guest.ok ? 1 : 0, guest.error.c_str());
  }
#if defined(__ANDROID__)
  NativeWatchExit(watch_slot);
#endif
  NativeDiagEnd(diag_entered);
  if (!guest.ok) {
    if (error != nullptr) *error = guest.error;
    return false;
  }
  if (result != nullptr) {
    const char return_type =
        method->return_type.empty() ? 'V' : method->return_type[0];
    if (!critical_native && (return_type == 'L' || return_type == '[')) {
      const jobject returned_handle =
          reinterpret_cast<jobject>(static_cast<uintptr_t>(guest.value));
      result->ref = DecodeJObject(
          env, returned_handle);
      if (native_verbose && method->name == "doCommandNative") {
        __android_log_print(ANDROID_LOG_INFO, "NestVmSecRet",
                            "cmd=%d handle=%p -> ref=%p cls=%s pending=%s",
                            arg_count > 0 ? args[0].i : -999, returned_handle,
                            (void*)result->ref,
                            (result->ref && result->ref->klass)
                                ? result->ref->klass->descriptor.c_str() : "null",
                            (env->vmstate && env->vmstate->pending_exception)
                                ? env->vmstate->pending_exception->klass->descriptor.c_str() : "none");
        if (result->ref && result->ref->klass &&
            result->ref->klass->descriptor == "Ljava/lang/Integer;") {
          for (auto& f : result->ref->klass->instance_fields) {
            if (f.name == "value") {
              int32_t iv = 0;
              std::memcpy(&iv, reinterpret_cast<runtime::VObject*>(result->ref)->field_data() + f.offset, 4);
              __android_log_print(ANDROID_LOG_INFO, "NestVmSecRet", "  cmd=%d Integer value=%d",
                                  arg_count > 0 ? args[0].i : -999, iv);
              break;
            }
          }
        }
        if (result->ref && result->ref->klass &&
            result->ref->klass->descriptor == "Ljava/lang/Long;") {
          for (auto& f : result->ref->klass->instance_fields) {
            if (f.name == "value") {
              int64_t lv = 0;
              std::memcpy(&lv, reinterpret_cast<runtime::VObject*>(result->ref)->field_data() + f.offset, 8);
              __android_log_print(ANDROID_LOG_INFO, "NestVmSecRet", "  cmd=%d Long value=%lld",
                                  arg_count > 0 ? args[0].i : -999, (long long)lv);
              break;
            }
          }
        }
      }
#if defined(__ANDROID__)
      if (native_verbose && result->ref == nullptr && env->vmstate != nullptr &&
          env->vmstate->pending_exception != nullptr &&
          env->vmstate->pending_exception->klass != nullptr) {
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmNative",
            "%s.%s returned null with pending %s",
            method->declaring != nullptr
                ? method->declaring->descriptor.c_str()
                : "?",
            method->name.c_str(),
            env->vmstate->pending_exception->klass->descriptor.c_str());
        if (env->vmstate->pending_exception->klass->descriptor ==
            "Lcom/alibaba/wireless/security/open/SecException;") {
          int32_t cmd = (arg_count > 0) ? args[0].i : -1;
          int32_t err_code = 0;
          runtime::VObject* ex_obj =
              reinterpret_cast<runtime::VObject*>(env->vmstate->pending_exception.get());
          if (ex_obj != nullptr) {
            for (const auto& f : ex_obj->klass->instance_fields) {
              if (f.name == "a" && f.type_descriptor == "I") {
                std::memcpy(&err_code, ex_obj->field_data() + f.offset, sizeof(int32_t));
                break;
              }
            }
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmSec",
                              "doCommandNative cmd=%d errorCode=%d argc=%zu", cmd, err_code,
                              arg_count);
          if (native_verbose && cmd == 70101) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmSecExt", "%s",
                                nestvm::nativevm::NativeExternalTraceDump().c_str());
          }
          if (native_verbose && cmd == 70101) {
            NestVmBlockTraceDump();
          }
          {
            std::string ring = nestvm::jni::DumpJniCallRing();
            size_t pos = 0;
            while (pos < ring.size()) {
              size_t nl = ring.find('\n', pos);
              if (nl == std::string::npos) nl = ring.size();
              __android_log_print(ANDROID_LOG_INFO, "NestVmSecJni", "%s",
                                  ring.substr(pos, nl - pos).c_str());
              pos = nl + 1;
            }
          }
          {
            std::string ring = nestvm::jni::DumpJniOpRing();
            size_t pos = 0;
            while (pos < ring.size()) {
              size_t nl = ring.find('\n', pos);
              if (nl == std::string::npos) nl = ring.size();
              __android_log_print(ANDROID_LOG_INFO, "NestVmSecOp", "%s",
                                  ring.substr(pos, nl - pos).c_str());
              pos = nl + 1;
            }
          }
          if (arg_count >= 2 && args[1].ref != nullptr) {
            runtime::VArray* arr = reinterpret_cast<runtime::VArray*>(args[1].ref);
            const int32_t len = arr->length;
            for (int32_t i = 0; i < len && i < 16; ++i) {
              runtime::ObjHeader* e =
                  reinterpret_cast<runtime::ObjHeader*>(arr->load_raw(i));
              if (e == nullptr) {
                __android_log_print(ANDROID_LOG_INFO, "NestVmSecArg", "[%d]=null", i);
                continue;
              }
              if (e->klass->descriptor == "Ljava/lang/String;") {
                std::string v = reinterpret_cast<runtime::VString*>(e)->ToModifiedUtf8();
                if (v.size() > 160) v.resize(160);
                __android_log_print(ANDROID_LOG_INFO, "NestVmSecArg", "[%d]=String(%s)", i,
                                    v.c_str());
              } else if (e->klass->descriptor == "Ljava/lang/Integer;") {
                int32_t iv = 0;
                runtime::VObject* io = reinterpret_cast<runtime::VObject*>(e);
                for (const auto& f : io->klass->instance_fields) {
                  if (f.name == "value") {
                    std::memcpy(&iv, io->field_data() + f.offset, sizeof(iv));
                    break;
                  }
                }
                __android_log_print(ANDROID_LOG_INFO, "NestVmSecArg", "[%d]=Integer(%d)", i, iv);
              } else {
                __android_log_print(ANDROID_LOG_INFO, "NestVmSecArg", "[%d]=%s", i,
                                    e->klass->descriptor.c_str());
                if (e->klass->descriptor == "Ljava/util/HashMap;") {
                  auto field_ref = [](runtime::ObjHeader* o, const char* nm) -> runtime::ObjHeader* {
                    if (o == nullptr || o->klass == nullptr) return nullptr;
                    for (const auto& f : o->klass->instance_fields) {
                      if (f.name == nm) {
                        runtime::ObjHeader* r = nullptr;
                        std::memcpy(&r, reinterpret_cast<runtime::VObject*>(o)->field_data() + f.offset,
                                    sizeof(r));
                        return r;
                      }
                    }
                    return nullptr;
                  };
                  auto fmt_val = [](runtime::ObjHeader* v) -> std::string {
                    if (v == nullptr) return "null";
                    const std::string& d = v->klass->descriptor;
                    if (d == "Ljava/lang/String;") {
                      std::string sv = reinterpret_cast<runtime::VString*>(v)->ToModifiedUtf8();
                      if (sv.size() > 120) sv.resize(120);
                      return "\"" + sv + "\"";
                    }
                    if (d == "Ljava/lang/Integer;" || d == "Ljava/lang/Long;" ||
                        d == "Ljava/lang/Boolean;") {
                      for (const auto& f : v->klass->instance_fields) {
                        if (f.name == "value") {
                          int64_t iv = 0;
                          std::memcpy(&iv, reinterpret_cast<runtime::VObject*>(v)->field_data() + f.offset,
                                      sizeof(iv));
                          return d + "(" + std::to_string(iv) + ")";
                        }
                      }
                    }
                    if (!d.empty() && d[0] == '[') {
                      runtime::VArray* va = reinterpret_cast<runtime::VArray*>(v);
                      std::string r = d + " len=" + std::to_string(va->length);
                      if (d == "[B") {
                        r += " hex=";
                        const char* hx = "0123456789abcdef";
                        int n = std::min<int>(va->length, 24);
                        for (int bi = 0; bi < n; ++bi) {
                          uint8_t b = static_cast<uint8_t>(va->load_raw(bi) & 0xff);
                          r.push_back(hx[b >> 4]);
                          r.push_back(hx[b & 15]);
                        }
                      }
                      return r;
                    }
                    return d;
                  };
                  runtime::ObjHeader* node = field_ref(e, "head");
                  int printed = 0;
                  while (node != nullptr && printed < 48) {
                    runtime::ObjHeader* k = field_ref(node, "key");
                    runtime::ObjHeader* v = field_ref(node, "value");
                    std::string ks = fmt_val(k), vs = fmt_val(v);
                    if (ks.size() > 100) ks.resize(100);
                    if (vs.size() > 160) vs.resize(160);
                    __android_log_print(ANDROID_LOG_INFO, "NestVmSecMap", "  [%d].%s = %s",
                                        i, ks.c_str(), vs.c_str());
                    node = field_ref(node, "next");
                    ++printed;
                  }
                }
              }
            }
          }
        }
      }
#endif
    } else if (return_type == 'F') {
      result->f = guest.float_value;
    } else if (return_type == 'D') {
      result->d = guest.double_value;
    } else if (critical_native && (return_type == 'L' || return_type == '[')) {
      if (error != nullptr) *error = "nativevm: @CriticalNative object return unsupported";
      return false;
    } else {
      result->l = guest.value;
      if (return_type == 'Z') result->i = result->i != 0;
      if (return_type == 'B') result->i = static_cast<int8_t>(result->i);
      if (return_type == 'C') result->i = static_cast<uint16_t>(result->i);
      if (return_type == 'S') result->i = static_cast<int16_t>(result->i);
    }
  }
  return true;
}

// =====================================================================
// SharedLibrary / host compatibility backend / UnloadNativeLibrary
//（java_vm_ext.cc:952-1170；docs 16.2/16.8）
// =====================================================================

SharedLibrary* NativeManager::FindLoadedGuestBySonameLocked(
    const std::string& soname, runtime::VObject* class_loader) {
  if (soname.empty()) return nullptr;
  for (const auto& lib : libraries_) {
    if (lib == nullptr || !lib->guest_native) continue;
    if (lib->class_loader != class_loader) continue;
    const size_t slash = lib->path.find_last_of('/');
    const std::string base =
        slash == std::string::npos ? lib->path : lib->path.substr(slash + 1);
    if (base == soname) return lib.get();
  }
  return nullptr;
}

SharedLibrary* NativeManager::FindLocked(const std::string& path) {
  for (auto& lib : libraries_) {
    if (lib->path == path) return lib.get();
  }
  return nullptr;
}

uint64_t NativeManager::MapGuestNamedMemory(const std::string& name,
                                             const void* data, size_t size) {
  if (size == 0) return 0;
  // 单份物理拷贝：字节写进 memfd，guest 侧只读映射同一份页缓存。guest 不读
  // 就不常驻（旧实现 memcpy 出一份完全常驻的匿名区，多 dex 合计数十 MB）。
  std::string image_error;
  const int fd = CreateSharedImageFd(data, size, &image_error);
  if (native_runtime_ == nullptr) {
    // NativeRuntime 在首个 guest .so 装载时才建立；先暂存，初始化完成后
    // 立即投影到 guest 地址空间，保证应用进程启动早期 maps 就可见。
    PendingNamedMap pending;
    pending.name = name;
    pending.fd = fd;
    pending.size = size;
    pending_named_maps_.push_back(std::move(pending));
    return 0;
  }
  std::string error;
  void* base = nullptr;
  if (fd >= 0) {
    base = MapSharedImageIntoGuest(native_runtime_->address_space(), name, fd,
                                   size, &error);
    ::close(fd);
  } else {
    base = MapCopiedImageIntoGuest(native_runtime_->address_space(), name, data,
                                   size, &error);
  }
  if (base == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_ERROR, "NestVmMemDexMap",
                        "map %s size=%zu failed: %s", name.c_str(), size,
                        error.c_str());
#endif
    return 0;
  }
  return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(base));
}

SharedLibrary* NativeManager::Find(const std::string& path) {
  std::lock_guard<std::mutex> lock(library_mutex_);
  return FindLocked(path);
}

SharedLibrary* NativeManager::FindLoadedGuestLibrary(const std::string& path) {
  if (IsPlatformLibraryName(path)) return Find(path);
  std::string library_path;
  std::string resolve_error;
  std::lock_guard<std::mutex> lock(library_mutex_);
  if (!ResolveGuestNativeLibraryPath(path, guest_native_search_paths_, &library_path,
                                     &resolve_error)) {
    return nullptr;
  }
  return FindLocked(library_path);
}

bool NativeManager::LoadNativeLibrary(JNIEnvExt* env, const std::string& path,
                                      VObject* class_loader, VClass* caller_class,
                                      std::string* error_msg) {
  std::string local_error;
  if (error_msg == nullptr) error_msg = &local_error;
  error_msg->clear();
  (void)caller_class;  // M2：caller_location 仅诊断用，后置

  // allocator 身份（java_vm_ext.cc:984-998）：M2 以 loader 指针为准
  void* allocator = class_loader;

  // 已加载：同 allocator 幂等 / 冲突拒绝（java_vm_ext.cc:999-1048）
  if (SharedLibrary* library = Find(path)) {
    if (library->class_loader_allocator != allocator) {
      char buf[160];
      std::snprintf(buf, sizeof(buf),
                    "Shared library \"%s\" already opened by ClassLoader %p; can't open in "
                    "ClassLoader %p",
                    path.c_str(), library->class_loader, class_loader);
      *error_msg = buf;
      env->Warn(*error_msg);
      return false;
    }
    if (library->on_load_called && !library->on_load_ok) {
      *error_msg = "JNI_OnLoad failed on a previous attempt to load \"" + path + "\"";
      return false;
    }
    return true;  // 幂等成功
  }

  // dlopen（android::OpenNativeLibrary 等价：POSIX 通用；docs 16.2 map/重定位交链接器）
  void* handle = ::dlopen(path.c_str(), RTLD_NOW);
  if (handle == nullptr) {
    const char* err = ::dlerror();
    *error_msg = std::string("dlopen failed: ") + (err != nullptr ? err : path);
    return false;
  }

  auto entry = std::make_unique<SharedLibrary>();
  entry->path = path;
  entry->handle = handle;
  entry->class_loader = class_loader;  // weak 语义（M2：显式卸载）
  entry->class_loader_allocator = allocator;
  SharedLibrary* library = nullptr;
  {
    std::lock_guard<std::mutex> lock(library_mutex_);
    library = entry.get();
    libraries_.push_back(std::move(entry));
  }

  // JNI_OnLoad（java_vm_ext.cc:1124-1170）
  void* sym = ::dlsym(handle, "JNI_OnLoad");
  if (sym == nullptr) {
    // 无 JNI_OnLoad：成功（java_vm_ext.cc:1128-1130）
    library->on_load_called = true;
    library->on_load_ok = true;
    return true;
  }

  // SetClassLoaderOverride(class_loader) 包裹（jni_internal.cc:393-420 GetClassLoader：
  // nativeLoad 期间 FindClass 用 override loader）
  VObject* old_override = env->class_loader;
  env->class_loader = class_loader;

  using JNI_OnLoadFn = jint(JNICALL*)(JavaVM*, void*);
  jint version = reinterpret_cast<JNI_OnLoadFn>(sym)(reinterpret_cast<JavaVM*>(env->vm), nullptr);

  env->class_loader = old_override;

  bool ok = true;
  if (version == JNI_ERR) {
    *error_msg = "JNI_ERR returned from JNI_OnLoad in \"" + path + "\"";
    ok = false;
  } else if (!IsSupportedJniVersion(version)) {
    *error_msg = "Bad JNI version returned from JNI_OnLoad in \"" + path + "\": " +
                 std::to_string(version);
    ok = false;
  }
  library->on_load_called = true;
  library->on_load_version = version;
  library->on_load_ok = ok;
  return ok;
}

bool NativeManager::UnloadNativeLibrary(JNIEnvExt* env, const std::string& path,
                                        std::string* error_msg) {
  std::string local_error;
  if (error_msg == nullptr) error_msg = &local_error;
  error_msg->clear();

  for (auto it = libraries_.begin(); it != libraries_.end(); ++it) {
    SharedLibrary* library = it->get();
    if (library->path != path) continue;

    if (library->guest_native) {
      if (native_runtime_ == nullptr) {
        *error_msg = "nativevm: guest backend unavailable";
        return false;
      }
      VObject* old_override = env->class_loader;
      env->class_loader = library->class_loader;
      bool unloaded =
          native_runtime_->UnloadGuestModule(library->guest_module_base, error_msg);
      env->class_loader = old_override;
      if (!unloaded) return false;
    } else if (library->handle != nullptr) {
      // JNI_OnUnload（docs 16.8：Find JNI_OnUnload -> call -> delete -> dlclose）
      void* sym = ::dlsym(library->handle, "JNI_OnUnload");
      if (sym != nullptr) {
        VObject* old_override = env->class_loader;
        env->class_loader = library->class_loader;
        using JNI_OnUnloadFn = void(JNICALL*)(JavaVM*, void*);
        reinterpret_cast<JNI_OnUnloadFn>(sym)(reinterpret_cast<JavaVM*>(env->vm), nullptr);
        env->class_loader = old_override;
      }
      ::dlclose(library->handle);
      library->handle = nullptr;
    }
    // 不清理 RegisterNatives 注册项（docs 16.8：dlclose 后函数指针由加载器语义兜底）
    libraries_.erase(it);
    return true;
  }
  *error_msg = "library not loaded: " + path;
  return false;
}

}  // namespace nestvm::jni
