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

using hot_internal::AddSyntheticVirtualMethod;
using hot_internal::BindMethod;
using hot_internal::CachedByteArrayClass;
using hot_internal::IntArrayData;
using hot_internal::ThrowNpe;

// ---- java.lang.CharacterDataLatin1 ----
Value CharRangeLookup(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 3 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "table null");
    *ok = false;
    return Value{};
  }
  VArray* t = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t ch = args[1].i;
  const int32_t dflt = args[2].i;
  const int32_t* p = IntArrayData(t);
  int32_t lo = 0, hi = t->length / 3 - 1;
  while (lo <= hi) {
    const int32_t mid = static_cast<int32_t>((static_cast<uint32_t>(lo) + static_cast<uint32_t>(hi)) >> 1);
    const int32_t s = p[mid * 3], e = p[mid * 3 + 1];
    if (ch < s) hi = mid - 1;
    else if (ch > e) lo = mid + 1;
    else { Value r{}; r.i = p[mid * 3 + 2]; return r; }
  }
  Value r{}; r.i = dflt; return r;
}

Value CharMapLookup(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 2 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "table null");
    *ok = false;
    return Value{};
  }
  VArray* t = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t ch = args[1].i;
  const int32_t* p = IntArrayData(t);
  int32_t lo = 0, hi = t->length / 2 - 1;
  while (lo <= hi) {
    const int32_t mid = static_cast<int32_t>((static_cast<uint32_t>(lo) + static_cast<uint32_t>(hi)) >> 1);
    const int32_t s = p[mid * 2];
    if (ch < s) hi = mid - 1;
    else if (ch > s) lo = mid + 1;
    else { Value r{}; r.i = p[mid * 2 + 1]; return r; }
  }
  Value r{}; r.i = -1; return r;
}

Value CharBoolLookup(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 2 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "table null");
    *ok = false;
    return Value{};
  }
  VArray* t = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t ch = args[1].i;
  const int32_t* p = IntArrayData(t);
  int32_t lo = 0, hi = t->length / 2 - 1;
  while (lo <= hi) {
    const int32_t mid = static_cast<int32_t>((static_cast<uint32_t>(lo) + static_cast<uint32_t>(hi)) >> 1);
    const int32_t s = p[mid * 2], e = p[mid * 2 + 1];
    if (ch < s) hi = mid - 1;
    else if (ch > e) lo = mid + 1;
    else { Value r{}; r.i = 1; return r; }
  }
  Value r{}; r.i = 0; return r;
}

}  // namespace

bool BindRuntimeCharacterIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/lang/CharacterDataLatin1;") {
    BindMethod(klass, "rangeLookup", {"[I", "I", "I"}, "I", CharRangeLookup);
    BindMethod(klass, "mapLookup", {"[I", "I"}, "I", CharMapLookup);
    BindMethod(klass, "boolLookup", {"[I", "I"}, "Z", CharBoolLookup);
    return true;
  }
  return false;
}
}  // namespace nestvm::runtime
