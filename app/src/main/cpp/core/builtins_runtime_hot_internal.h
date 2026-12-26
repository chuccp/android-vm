#pragma once

#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/object_access.h"
#include "core/vm_types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace nestvm::runtime {
namespace hot_internal {

inline int32_t* IntArrayData(VArray* a) {
  return reinterpret_cast<int32_t*>(a->data());
}
inline const int32_t* IntArrayData(const VArray* a) {
  return reinterpret_cast<const int32_t*>(a->data());
}

inline void ThrowNpe(VMState& state, const char* msg) {
  state.ThrowNew("Ljava/lang/NullPointerException;", msg);
}

// 直接向 lib HashMap 实例插入键值（走同一 HashMap.put native 快路径）。
bool HashMapPutRef(VMState& state, ObjHeader* map, ObjHeader* key, ObjHeader* value);

// FindClass 每次要拿类表读锁并做哈希查找；缓存当前 ClassLinker 的 [B 类指针。
inline VClass* CachedByteArrayClass(VMState& state) {
  static thread_local ClassLinker* cached_linker = nullptr;
  static thread_local VClass* cached_klass = nullptr;
  if (state.linker != cached_linker) {
    cached_linker = state.linker;
    cached_klass = state.linker != nullptr ? state.linker->FindClass("[B") : nullptr;
  }
  return cached_klass;
}

inline bool MethodMatches(const VMethod& m, const char* name, const std::vector<std::string>& params,
                   const char* ret) {
  return m.name == name && m.return_type == ret && m.param_types == params;
}

inline void AddSyntheticVirtualMethod(VClass* klass, const char* name,
                               const std::vector<std::string>& params, const char* ret,
                               const char* shorty, IntrinsicFn fn) {
  for (VMethod& m : klass->virtual_methods) {
    if (m.name == name && m.return_type == ret && m.param_types == params) {
      if (m.native_fn == nullptr) m.native_fn = ToIntrinsicSlot(fn);
      return;
    }
  }
  VMethod m;
  m.declaring = klass;
  m.name = name;
  m.shorty = shorty;
  m.param_types = params;
  m.return_type = ret;
  m.access_flags = 0x0001;  // public
  m.native_fn = ToIntrinsicSlot(fn);
  klass->virtual_methods.push_back(std::move(m));
}

inline void BindMethod(VClass* klass, const char* name, const std::vector<std::string>& params,
                const char* ret, IntrinsicFn fn) {
  if (klass == nullptr) return;
  auto bind = [&](VMethod& m) {
    if (m.native_fn != nullptr) return;
    if (!MethodMatches(m, name, params, ret)) return;
    m.native_fn = ToIntrinsicSlot(fn);
  };
  for (VMethod& m : klass->direct_methods) bind(m);
  for (VMethod& m : klass->virtual_methods) bind(m);
}

}  // namespace hot_internal
}  // namespace nestvm::runtime
