#include "core/builtins_runtime_hot.h"
#include "core/builtins_runtime_hot_internal.h"
#include "core/builtins.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/object_access.h"
#include "core/vm_types.h"
#include "core/builtins_api/unsafe.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace nestvm::runtime {
namespace {

using hot_internal::BindMethod;
using hot_internal::ThrowNpe;

// ---- java.util.Arrays.copyOf / fill ----
// 图像、网络、JSON 缓冲区频繁通过 Arrays.copyOf 做数组扩容/截断，解释执行
// 下要经过方法派发 + System.arraycopy 调用；这里按原语义直接分配目标数组并
// 按元素宽度批量拷贝。fill 覆盖常用基本类型与 Object[] 的整段/区间填充。
Value ArraysCopyOf(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (n < 2 || args[0].ref == nullptr) {
    ThrowNpe(state, "original == null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VArray* original = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t new_length = args[1].i;
  if (new_length < 0) {
    state.ThrowNew("Ljava/lang/NegativeArraySizeException;", "");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VArray* copy = state.linker != nullptr
                     ? state.linker->AllocArray(original->klass, new_length)
                     : nullptr;
  if (copy == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Arrays.copyOf");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  const int32_t count = original->length < new_length ? original->length : new_length;
  if (count > 0) {
    std::memcpy(copy->data(), original->data(),
                static_cast<size_t>(count) * original->elem_size);
  }
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(copy);
  return r;
}

template <typename T>
Value ArraysFillTyped(VMState& state, const Value* args, size_t n, T value, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    ThrowNpe(state, "a == null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VArray* arr = reinterpret_cast<VArray*>(args[0].ref);
  T* data = reinterpret_cast<T*>(arr->data());
  const int32_t len = arr->length;
  for (int32_t i = 0; i < len; i++) data[i] = value;
  return Value{};
}

Value ArraysFillByte(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<int8_t>(state, args, n, static_cast<int8_t>(args[1].i), ok);
}
Value ArraysFillShort(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<int16_t>(state, args, n, static_cast<int16_t>(args[1].i), ok);
}
Value ArraysFillChar(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<uint16_t>(state, args, n, static_cast<uint16_t>(args[1].i), ok);
}
Value ArraysFillInt(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<int32_t>(state, args, n, args[1].i, ok);
}
Value ArraysFillLong(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<int64_t>(state, args, n, args[1].l, ok);
}
Value ArraysFillFloat(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<float>(state, args, n, args[1].f, ok);
}
Value ArraysFillDouble(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<double>(state, args, n, args[1].d, ok);
}
Value ArraysFillBoolean(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<uint8_t>(state, args, n, args[1].i != 0 ? 1 : 0, ok);
}
Value ArraysFillObject(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  return ArraysFillTyped<ObjHeader*>(state, args, n, args[1].ref, ok);
}


}  // namespace

bool BindRuntimeArrayIntrinsics(VClass* klass, const std::string& desc) {
  if (desc != "Ljava/util/Arrays;") return false;
  BindMethod(klass, "copyOf", {"[B", "I"}, "[B", ArraysCopyOf);
  BindMethod(klass, "copyOf", {"[S", "I"}, "[S", ArraysCopyOf);
  BindMethod(klass, "copyOf", {"[C", "I"}, "[C", ArraysCopyOf);
  BindMethod(klass, "copyOf", {"[I", "I"}, "[I", ArraysCopyOf);
  BindMethod(klass, "copyOf", {"[J", "I"}, "[J", ArraysCopyOf);
  BindMethod(klass, "copyOf", {"[F", "I"}, "[F", ArraysCopyOf);
  BindMethod(klass, "copyOf", {"[D", "I"}, "[D", ArraysCopyOf);
  BindMethod(klass, "copyOf", {"[Z", "I"}, "[Z", ArraysCopyOf);
  BindMethod(klass, "copyOf", {"[Ljava/lang/Object;", "I"}, "[Ljava/lang/Object;",
             ArraysCopyOf);
  BindMethod(klass, "fill", {"[B", "B"}, "V", ArraysFillByte);
  BindMethod(klass, "fill", {"[S", "S"}, "V", ArraysFillShort);
  BindMethod(klass, "fill", {"[C", "C"}, "V", ArraysFillChar);
  BindMethod(klass, "fill", {"[I", "I"}, "V", ArraysFillInt);
  BindMethod(klass, "fill", {"[J", "J"}, "V", ArraysFillLong);
  BindMethod(klass, "fill", {"[F", "F"}, "V", ArraysFillFloat);
  BindMethod(klass, "fill", {"[D", "D"}, "V", ArraysFillDouble);
  BindMethod(klass, "fill", {"[Z", "Z"}, "V", ArraysFillBoolean);
  BindMethod(klass, "fill", {"[Ljava/lang/Object;", "Ljava/lang/Object;"}, "V",
             ArraysFillObject);
  return true;
}

}  // namespace nestvm::runtime
