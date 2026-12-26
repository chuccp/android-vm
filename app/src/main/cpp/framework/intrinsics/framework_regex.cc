// 宿主正则桥 builtin：java.util.regex.VmRegex.match 的 C++ 快速实现。
#include "framework/intrinsics/framework_app_common.h"
#include "hostbridge/host_regex.h"

#include <cstdint>
#include <string>

namespace nestvm::runtime {
using namespace object_access;

namespace {

VArray* AllocIntArray(VMState& state, const int32_t* values, int32_t count) {
  if (state.linker == nullptr) return nullptr;
  VClass* int_cls = state.linker->PrimitiveClass('I');
  VClass* arr_cls = int_cls != nullptr ? state.linker->FindArrayClass(int_cls) : nullptr;
  if (arr_cls == nullptr) return nullptr;
  VArray* arr = state.linker->AllocArray(arr_cls, count);
  if (arr == nullptr) return nullptr;
  int32_t* data = reinterpret_cast<int32_t*>(arr->data());
  for (int32_t i = 0; i < count; ++i) data[i] = values[i];
  return arr;
}

}  // namespace

Value VmRegexMatch(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  const Value none{};
  if (state.linker == nullptr || n < 6 || args[0].ref == nullptr ||
      args[2].ref == nullptr) {
    return none;
  }
  const VString* pattern = static_cast<const VString*>(args[0].ref);
  const VString* input = static_cast<const VString*>(args[2].ref);
  const std::u16string pattern_text(
      reinterpret_cast<const char16_t*>(pattern->chars()),
      static_cast<size_t>(pattern->length));
  const std::u16string input_text(
      reinterpret_cast<const char16_t*>(input->chars()),
      static_cast<size_t>(input->length));
  const int32_t flags = args[1].i;
  const int32_t mode = args[3].i;
  const int32_t region_start = args[4].i;
  const int32_t region_end = args[5].i;

  HostRegexMatchResult result;
  if (!HostRegexMatch(pattern_text, flags, input_text, mode, region_start,
                      region_end, &result)) {
    return none;  // 宿主桥不可用：Java 侧回退 RE2J
  }

  VClass* obj_cls = state.linker->FindClass("Ljava/lang/Object;");
  VClass* obj_arr_cls = obj_cls != nullptr ? state.linker->FindArrayClass(obj_cls) : nullptr;
  if (obj_arr_cls == nullptr) return none;
  VArray* packed = state.linker->AllocArray(obj_arr_cls, 4);
  if (packed == nullptr) return none;

  int32_t meta_value = result.group_count;
  VArray* meta = AllocIntArray(state, &meta_value, 1);
  if (meta == nullptr) return none;
  SetArrRef(packed, 3, reinterpret_cast<ObjHeader*>(meta));

  if (result.matched) {
    const int32_t count = result.group_count + 1;
    VClass* str_cls = state.linker->FindClass("Ljava/lang/String;");
    VClass* str_arr_cls = str_cls != nullptr ? state.linker->FindArrayClass(str_cls) : nullptr;
    if (str_arr_cls == nullptr) return none;
    VArray* groups = state.linker->AllocArray(str_arr_cls, count);
    if (groups == nullptr) return none;
    for (int32_t i = 0; i < count; ++i) {
      if (i < static_cast<int32_t>(result.present.size()) && result.present[i] != 0) {
        VString* text = state.linker->AllocString(
            std::u16string_view(result.groups[i]));
        SetArrRef(groups, i, reinterpret_cast<ObjHeader*>(text));
      } else {
        SetArrRef(groups, i, nullptr);
      }
    }
    VArray* starts = AllocIntArray(state, result.starts.data(), count);
    VArray* ends = AllocIntArray(state, result.ends.data(), count);
    if (starts == nullptr || ends == nullptr) return none;
    SetArrRef(packed, 0, reinterpret_cast<ObjHeader*>(groups));
    SetArrRef(packed, 1, reinterpret_cast<ObjHeader*>(starts));
    SetArrRef(packed, 2, reinterpret_cast<ObjHeader*>(ends));
  } else {
    SetArrRef(packed, 0, nullptr);
    SetArrRef(packed, 1, nullptr);
    SetArrRef(packed, 2, nullptr);
  }
  Value out{};
  out.ref = reinterpret_cast<ObjHeader*>(packed);
  return out;
}

Value VmRegexReplace(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  const Value none{};
  if (state.linker == nullptr || n < 5 || args[0].ref == nullptr ||
      args[2].ref == nullptr || args[3].ref == nullptr) {
    return none;
  }
  const VString* pattern = static_cast<const VString*>(args[0].ref);
  const VString* input = static_cast<const VString*>(args[2].ref);
  const VString* replacement = static_cast<const VString*>(args[3].ref);
  const std::u16string pattern_text(
      reinterpret_cast<const char16_t*>(pattern->chars()),
      static_cast<size_t>(pattern->length));
  const std::u16string input_text(
      reinterpret_cast<const char16_t*>(input->chars()),
      static_cast<size_t>(input->length));
  const std::u16string replacement_text(
      reinterpret_cast<const char16_t*>(replacement->chars()),
      static_cast<size_t>(replacement->length));
  std::u16string result_text;
  if (!HostRegexReplace(pattern_text, args[1].i, input_text, replacement_text,
                        args[4].i != 0, &result_text)) {
    return none;
  }
  VString* created = state.linker->AllocString(std::u16string_view(result_text));
  if (created == nullptr) return none;
  Value out{};
  out.ref = reinterpret_cast<ObjHeader*>(created);
  return out;
}

}  // namespace nestvm::runtime