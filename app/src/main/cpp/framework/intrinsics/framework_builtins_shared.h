// framework_builtins_shared.h —— framework_builtins.cc 拆分后的内部共享面
// （常量/类注册助手/跨 TU intrinsic 声明；仅供 framework/intrinsics TU 使用）。
#pragma once


#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_api/sqlite.h"
#include "framework/intrinsics/framework_service_resolver.h"
#include "model/view_diag.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include <unistd.h>

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <new>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "hostbridge/host_values.h"
#include "framework/input/ui_bridge_input.h"
#include "core/builtins.h"
#include "core/exception.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/lib_object_factory.h"
#include "core/skia_path_worker.h"
#include "nativevm/a64_cpu.h"
#include "framework/intrinsics/framework_api/app.h"
#include "framework/intrinsics/framework_api/view.h"
#include "framework/intrinsics/framework_api/os.h"
#include "framework/intrinsics/framework_api/resources.h"
#include "framework/intrinsics/framework_api/net.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_dialog.h"
#include "framework/intrinsics/framework_gles.h"
#include "hostbridge/toast_bridge.h"
#include "core/virtual_invoke.h"

#ifndef NESTVM_ALLOW_HOST_ABI_GUEST
#define NESTVM_ALLOW_HOST_ABI_GUEST 0
#endif
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/unsafe.h"

namespace nestvm::runtime {
using namespace object_access;

namespace fb_shared {
// kAcc* 访问标志来自 core/builtins_api/common.h（同一 nestvm::runtime 命名域）。
constexpr uint32_t kAccInterface = 0x200;

inline VClass* AllocClass(ClassLinker* linker) {
  void* mem = linker->heap()->Alloc(sizeof(VClass), true);
  if (mem == nullptr) return nullptr;
  VClass* k = new (mem) VClass();
  k->status = ClassStatus::kInitialized;
  return k;
}

// instance_bytes：实例字段区字节数（对象头之外）；klass 元指针随后统一填。
inline VClass* MakeClass(ClassLinker* linker, std::vector<VClass*>* all, const char* descriptor,
                  VClass* super, uint32_t instance_bytes, uint32_t access) {
  VClass* k = AllocClass(linker);
  if (k == nullptr) return nullptr;
  k->descriptor = descriptor;
  k->super_class = super;
  k->access_flags = access;
  uint32_t size = static_cast<uint32_t>(sizeof(ObjHeader)) + instance_bytes;
  // 与 builtins.cc MakeClass 同口径：子类实例区不得小于超类，否则继承字段
  // （如 Throwable.stackTrace/suppressed）会写到对象分配边界之外损坏相邻对象。
  if (super != nullptr && super->object_size > size) size = super->object_size;
  k->object_size = size;
  all->push_back(k);
  return k;
}

inline void AddMethodSkeleton(VClass* klass, const char* name, std::vector<std::string> param_types,
                       const char* return_type, uint32_t access) {
  VMethod m;
  m.declaring = klass;
  m.name = name;
  m.param_types = std::move(param_types);
  m.return_type = return_type;
  std::string shorty;
  shorty.push_back(return_type[0] == 'L' || return_type[0] == '[' ? 'L' : return_type[0]);
  for (const auto& p : m.param_types) {
    shorty.push_back(p[0] == 'L' || p[0] == '[' ? 'L' : p[0]);
  }
  m.access_flags = access;
  m.code = nullptr;
  klass->direct_methods.push_back(std::move(m));
}

inline void AddIntrinsicMethod(VClass* klass, const char* name, std::vector<std::string> param_types,
                        const char* return_type, uint32_t access, IntrinsicFn fn) {
  AddMethodSkeleton(klass, name, std::move(param_types), return_type, access);
  klass->direct_methods.back().SetNativeFn(ToIntrinsicSlot(fn));
}

inline VObject* IntrinsicViewArg(const Value* args, size_t n) {
  return n > 0 && args[0].ref != nullptr
             ? reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref))
             : nullptr;
}

// 实例字段（内置类不走 LinkClass：offset 手工布局，8 字节槽与链接器一致）。
inline void AddInstanceField(VClass* klass, const char* name, const char* type, uint32_t offset) {
  VField f;
  f.declaring = klass;
  f.name = name;
  f.type_descriptor = type;
  f.access_flags = kAccPrivate;
  f.offset = offset;
  f.is_static = false;
  klass->instance_fields.push_back(std::move(f));
}

inline void AddStaticField(VClass* klass, const char* name, const char* type) {
  VField f;
  f.declaring = klass;
  f.name = name;
  f.type_descriptor = type;
  // 框架内建静态字段在 AOSP 中均为 public static（如 Build.VERSION.SDK_INT、
  // Context 常量），需可被 Class.getField / Kotlin 反射读取。
  f.access_flags = kAccPublic | kAccStatic;
  f.offset = static_cast<uint32_t>(klass->static_fields.size());
  f.is_static = true;
  klass->static_fields.push_back(std::move(f));
  // 全宽清零（Value{} 聚合初始化只清首成员 4 字节，ref 槽高位不可脏）
  Value zero;
  std::memset(&zero, 0, sizeof(zero));
  klass->static_storage.resize(klass->static_fields.size(), zero);
}

inline constexpr const char* kEglNativeField = "mNativeObject";
}  // namespace fb_shared
using namespace fb_shared;

// ---- 跨 TU 共享的 intrinsic 实现（framework_builtins_intrinsics.cc）----
Value NoOp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ReturnZeroLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ReturnZeroFloat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ReturnZeroDouble(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxReturnSelf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxCreateConfigurationContext(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok);
Value VmConfigCtxGetResources(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value ReturnZeroInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ReturnNull(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ToastShow(VMState& state, VObject* self, const Value*, size_t, bool* ok);
std::string ReadSystemProperty(const std::string& key);
Value SystemPropertiesGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SystemPropertiesGetInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SystemPropertiesGetLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SystemPropertiesGetBoolean(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value SystemPropertiesSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmBlockCacheSetEnabled(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value VmBlockCacheIsEnabled(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value VmBlockCacheExecutions(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value VmJitSetEnabled(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJitIsEnabled(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJitExecutions(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJitInstructions(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJitFallbacks(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJitBoundaries(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJitBlocks(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJitLastUnsupportedPc(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value VmJitLastUnsupportedInstruction(VMState& state, VObject* self, const Value* args,
                                      size_t n, bool* ok);
Value CtxStartService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxStartForegroundService(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value CtxBindService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxUnbindService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxStopService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ServiceStopSelf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ServiceStopSelfResult(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value ServiceStartForeground(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value ServiceStopForeground(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value ServiceIsForeground(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmServiceStopSelf(VMState& state, VObject*, const Value* args, size_t n, bool* ok);
Value VmServiceStopSelfWithId(VMState& state, VObject*, const Value* args, size_t n, bool* ok);
Value VmServiceStopSelfResult(VMState& state, VObject*, const Value* args, size_t n, bool* ok);
Value VmServiceStartForeground(VMState& state, VObject*, const Value* args, size_t n, bool* ok);
Value VmServiceStopForeground(VMState& state, VObject*, const Value* args, size_t n, bool* ok);
Value VmServiceIsForeground(VMState& state, VObject*, const Value* args, size_t n, bool* ok);

// ---- 视图事件派发（framework_builtins_view.cc）----
Value ViewDispatchTouchEvent(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value ViewDispatchKeyEvent(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
Value ViewDispatchGenericMotionEvent(VMState& state, VObject* self, const Value* args,
                                     size_t n, bool* ok);

VObject* ExtractContextClassLoaderObject(VObject* context);
Value CtxGetClassLoaderIntrinsic(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);

// ---- 内建类注册分片（framework_builtins_*.cc）----
void RegisterVmGl10Builtins(ClassLinker* linker, std::vector<VClass*>& all,
                            VClass* object, uint32_t pub, uint32_t stat);

void RegisterOsPlatformBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                                VClass* object, uint32_t ctor, uint32_t pub,
                                uint32_t stat, uint32_t pub_final,
                                VClass* view_group);
VClass* RegisterViewDomainBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                                   VClass* object, uint32_t ctor, uint32_t prot,
                                   uint32_t pub, uint32_t stat);
void RegisterContentResourcesBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                                      VClass* object, uint32_t ctor, uint32_t pub,
                                      uint32_t stat);
VClass* RegisterApplicationBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                                    VClass* object, uint32_t ctor, uint32_t prot,
                                    uint32_t pub, uint32_t stat);

}  // namespace nestvm::runtime
