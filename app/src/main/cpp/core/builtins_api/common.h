// core/builtins_api/common.h —— builtins 族 TU 拆分共享面（纯移动重构配套）。
// 跨 TU 引用的内建 intrinsic / 共享助手 / 访问标志常量声明；定义在各
// core/builtins*.cc（registrar 与各语义面 TU）。仅供 core/ 内部使用。
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/builtins.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/vm_types.h"
#include "model/object_access.h"

namespace dexvm::runtime {



// ---- Java 访问标志（constexpr：各 TU 内部副本，与原 builtins.cc 同值）----
constexpr uint32_t kAccPublic = 0x1;
constexpr uint32_t kAccPrivate = 0x2;
constexpr uint32_t kAccProtected = 0x4;
constexpr uint32_t kAccFinal = 0x10;
constexpr uint32_t kAccStatic = 0x8;
constexpr uint32_t kAccAbstract = 0x400;
constexpr uint32_t kAccConstructor = 0x10000;
extern thread_local LibraryLoader g_library_loader;
extern thread_local MessagePump g_message_pump;
Value FieldGetTypedImpl(VMState& state, VObject* self, const Value* args,
                        size_t n, bool* ok, char want);
Value FieldSetTypedImpl(VMState& state, VObject* self, const Value* args,
                        size_t n, bool* ok, char want);

// ---- 跨 TU 模板（原 core/builtins.cc 模板体；实例化方 TU 需可见）----
template <char kType>
Value FieldGetTyped(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return FieldGetTypedImpl(state, self, args, n, ok, kType);
}

template <char kType>
Value FieldSetTyped(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return FieldSetTypedImpl(state, self, args, n, ok, kType);
}



}  // namespace dexvm::runtime
