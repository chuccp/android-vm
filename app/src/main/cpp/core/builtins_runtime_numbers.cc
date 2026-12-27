// java.lang.Integer / Long 热路径 intrinsic：十进制解析/格式化在 JSON、日志、
// 序列化中极高频；runtime-lib 版本在 VM 解释执行下逐位循环开销显著。

#include "core/builtins_runtime_hot.h"
#include "core/builtins_runtime_hot_internal.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/object_access.h"
#include "core/vm_types.h"

#include <cstdint>
#include <cstdio>
#include <string>
#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace nestvm::runtime {
namespace {

void LogBadNumberString(const uint16_t* chars, int32_t len) {
#if defined(__ANDROID__)
  static int bad_log_count = 0;
  if (bad_log_count >= 24) return;
  ++bad_log_count;
  char buf[160];
  int n = 0;
  for (int32_t i = 0; i < len && n + 8 < static_cast<int>(sizeof(buf)); ++i) {
    const uint16_t ch = chars[i];
    if (ch >= 0x20 && ch < 0x7f && ch != '\\') {
      buf[n++] = static_cast<char>(ch);
    } else {
      n += std::snprintf(buf + n, sizeof(buf) - n, "\\u%04x", ch);
    }
  }
  buf[n] = '\0';
  __android_log_print(ANDROID_LOG_INFO, "NestVmBadNumber",
                      "len=%d text=[%s]", len, buf);
#endif
}

using hot_internal::BindMethod;

VString* AllocAscii(VMState& state, const std::string& ascii) {
  if (state.linker == nullptr) return nullptr;
  std::u16string u;
  u.resize(ascii.size());
  for (size_t i = 0; i < ascii.size(); ++i) u[i] = static_cast<char16_t>(
      static_cast<unsigned char>(ascii[i]));
  return state.linker->AllocString(u);
}

VMethod* FindStaticMethodInChain(VClass* klass, const char* name,
                                 std::initializer_list<const char*> params, const char* ret) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (VMethod& m : k->direct_methods) {
      if (m.name != name || m.return_type != ret || m.param_types.size() != params.size()) continue;
      bool match = true;
      size_t i = 0;
      for (const char* p : params) {
        if (m.param_types[i++] != p) { match = false; break; }
      }
      if (match) return &m;
    }
  }
  return nullptr;
}

bool CallStaticCharDigit(VMState& state, int32_t ch, int32_t radix, int32_t* out,
                         bool* ok) {
  if (state.linker == nullptr) { *ok = false; return false; }
  VClass* kl = state.linker->FindClass("Ljava/lang/Character;");
  if (kl == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "Character class missing");
    *ok = false;
    return false;
  }
  VMethod* m = FindStaticMethodInChain(kl, "digit", {"I", "I"}, "I");
  if (m == nullptr) m = FindStaticMethodInChain(kl, "digit", {"C", "I"}, "I");
  if (m == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "Character.digit missing");
    *ok = false;
    return false;
  }
  Value args[2] = {};
  args[0].i = ch;
  args[1].i = radix;
  Value r{};
  if (!InvokeMethod(state, m, args, 2, &r)) { *ok = false; return false; }
  *out = r.i;
  return true;
}

inline int32_t AsciiDigit(char16_t ch, int32_t radix) {
  int32_t d;
  if (ch >= '0' && ch <= '9') d = ch - '0';
  else if (ch >= 'a' && ch <= 'z') d = ch - 'a' + 10;
  else if (ch >= 'A' && ch <= 'Z') d = ch - 'A' + 10;
  else return -1;
  return d < radix ? d : -1;
}

bool ParseLongCommon(VMState& state, VObject* str_obj, int32_t radix,
                     int64_t* out, bool* ok) {
  if (str_obj == nullptr) {
    state.ThrowNew("Ljava/lang/NumberFormatException;", "null");
    *ok = false;
    return false;
  }
  if (radix < 2 || radix > 36) {
    state.ThrowNew("Ljava/lang/NumberFormatException;", "radix out of range");
    *ok = false;
    return false;
  }
  VString* s = reinterpret_cast<VString*>(str_obj);
  const int32_t len = s->length;
  if (len <= 0) {
    state.ThrowNew("Ljava/lang/NumberFormatException;", "");
    *ok = false;
    return false;
  }
  const uint16_t* chars = s->chars();
  int32_t i = 0;
  bool negative = false;
  int64_t limit = -INT64_MAX;
  uint16_t first = chars[0];
  if (first < '0') {
    if (first == '-') {
      negative = true;
      limit = INT64_MIN;
    } else if (first != '+') {
      state.ThrowNew("Ljava/lang/NumberFormatException;", "Invalid long");
      *ok = false;
      return false;
    }
    if (len == 1) {
      state.ThrowNew("Ljava/lang/NumberFormatException;", "Invalid long");
      *ok = false;
      return false;
    }
    i = 1;
  }
  const int64_t multmin = limit / radix;
  int64_t result = 0;
  while (i < len) {
    const char16_t ch = static_cast<char16_t>(chars[i++]);
    int32_t digit = ch < 0x80 ? AsciiDigit(ch, radix) : -1;
    if (ch >= 0x80) {
      if (!CallStaticCharDigit(state, ch, radix, &digit, ok)) return false;
    }
    if (digit < 0 || result < multmin) {
      LogBadNumberString(chars, len);
      state.ThrowNew("Ljava/lang/NumberFormatException;", "Invalid long");
      *ok = false;
      return false;
    }
    result *= radix;
    if (result < limit + digit) {
      state.ThrowNew("Ljava/lang/NumberFormatException;", "Invalid long");
      *ok = false;
      return false;
    }
    result -= digit;
  }
  *out = negative ? result : -result;
  return true;
}

Value LongParseLong(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  int64_t out = 0;
  VObject* s = n >= 1 ? reinterpret_cast<VObject*>(a[0].ref) : nullptr;
  int32_t radix = n >= 2 ? a[1].i : 10;
  if (!ParseLongCommon(state, s, radix, &out, ok)) return Value{};
  Value r{};
  r.l = out;
  return r;
}

Value IntParseInt(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  int64_t out = 0;
  VObject* s = n >= 1 ? reinterpret_cast<VObject*>(a[0].ref) : nullptr;
  int32_t radix = n >= 2 ? a[1].i : 10;
  if (!ParseLongCommon(state, s, radix, &out, ok)) return Value{};
  if (out < INT32_MIN || out > INT32_MAX) {
    state.ThrowNew("Ljava/lang/NumberFormatException;", "Value out of range for int");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = static_cast<int32_t>(out);
  return r;
}

Value LongToString(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)n; (void)ok;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(AllocAscii(state, std::to_string(a[0].l)));
  return r;
}

Value IntToString(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)n; (void)ok;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(AllocAscii(state, std::to_string(a[0].i)));
  return r;
}

Value LongStringSize(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)state; (void)n; (void)ok;
  const int64_t x = a[0].l;
  Value r{};
  if (x == INT64_MIN) { r.i = 20; return r; }
  uint64_t v = x < 0 ? static_cast<uint64_t>(-x) : static_cast<uint64_t>(x);
  int32_t d = 1;
  while (v >= 10) { v /= 10; ++d; }
  r.i = d + (x < 0 ? 1 : 0);
  return r;
}

Value IntStringSize(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)state; (void)n; (void)ok;
  const int64_t x = a[0].i;
  Value r{};
  uint64_t v = x < 0 ? static_cast<uint64_t>(-x) : static_cast<uint64_t>(x);
  int32_t d = 1;
  while (v >= 10) { v /= 10; ++d; }
  r.i = d + (x < 0 ? 1 : 0);
  return r;
}

// radix 版本：覆盖常见 10 进制热路径，其它进制走通用循环（语义与 JDK 一致）。
std::string FormatSigned(int64_t x, int radix, bool is_long) {
  if (radix == 10) return std::to_string(is_long ? x : static_cast<int32_t>(x));
  if (x == 0) return "0";
  const char* digits = "0123456789abcdefghijklmnopqrstuvwxyz";
  bool neg = x < 0;
  uint64_t v;
  if (neg) {
    v = static_cast<uint64_t>(-(x + 1));
    ++v;
  } else {
    v = static_cast<uint64_t>(x);
  }
  char buf[72];
  int pos = 72;
  const uint64_t r = static_cast<uint64_t>(radix);
  while (v != 0) {
    buf[--pos] = digits[v % r];
    v /= r;
  }
  if (neg) buf[--pos] = '-';
  return std::string(buf + pos, 72 - pos);
}

Value LongToStringRadix(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)n; (void)ok;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(AllocAscii(state, FormatSigned(a[0].l, a[1].i, true)));
  return r;
}

Value IntToStringRadix(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)n; (void)ok;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(AllocAscii(state, FormatSigned(a[0].i, a[1].i, false)));
  return r;
}


// ---- 装箱缓存快路径：Integer.valueOf / Long.valueOf / Boolean.valueOf ----
struct BoxCacheShape {
  ClassLinker* linker = nullptr;
  uint64_t session = 0;
  VClass* box_cls = nullptr;
  VClass* cache_cls = nullptr;
  VField* cache_field = nullptr;
  VField* high_field = nullptr;
  VField* value_field = nullptr;
  VField* true_field = nullptr;
  VField* false_field = nullptr;
  bool valid = false;
};

const BoxCacheShape* BoxCacheFor(VMState& state, bool is_long, bool is_bool) {
  static thread_local BoxCacheShape cache[3];
  const int idx = is_bool ? 2 : (is_long ? 1 : 0);
  BoxCacheShape& slot = cache[idx];
  if (slot.valid && slot.linker == state.linker &&
      slot.session == state.session_generation) {
    return &slot;
  }
  slot = BoxCacheShape{};
  slot.linker = state.linker;
  slot.session = state.session_generation;
  if (state.linker == nullptr) return nullptr;
  const char* box_desc = is_bool ? "Ljava/lang/Boolean;"
                                  : (is_long ? "Ljava/lang/Long;" : "Ljava/lang/Integer;");
  VClass* box = state.linker->FindClass(box_desc);
  if (box == nullptr) return nullptr;
  if (!state.linker->InitializeClass(box, &state)) return nullptr;
  slot.box_cls = box;
  if (is_bool) {
    slot.true_field = object_access::FindStaticField(box, "TRUE");
    slot.false_field = object_access::FindStaticField(box, "FALSE");
    slot.valid = slot.true_field != nullptr && slot.false_field != nullptr;
    return slot.valid ? &slot : nullptr;
  }
  slot.value_field = object_access::FindInstanceFieldLit(box, "value");
  if (slot.value_field == nullptr) return nullptr;
  const char* cache_desc = is_long ? "Ljava/lang/Long$LongCache;"
                                     : "Ljava/lang/Integer$IntegerCache;";
  VClass* cc = state.linker->FindClass(cache_desc);
  if (cc == nullptr) return nullptr;
  if (!state.linker->InitializeClass(cc, &state)) return nullptr;
  slot.cache_cls = cc;
  slot.cache_field = object_access::FindStaticField(cc, "cache");
  if (slot.cache_field == nullptr) return nullptr;
  if (!is_long) {
    slot.high_field = object_access::FindStaticField(cc, "high");
    if (slot.high_field == nullptr) return nullptr;
  }
  slot.valid = true;
  return &slot;
}

Value IntegerValueOf(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  const int32_t v = n >= 1 ? a[0].i : 0;
  const BoxCacheShape* shape = BoxCacheFor(state, false, false);
  if (shape == nullptr || shape->cache_field == nullptr || shape->value_field == nullptr) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VField* cf = shape->cache_field;
  VObject* cache_arr = reinterpret_cast<VObject*>(cf->declaring->static_storage[cf->offset].ref);
  int32_t high = 127;
  if (shape->high_field != nullptr) {
    VField* hf = shape->high_field;
    high = hf->declaring->static_storage[hf->offset].i;
  }
  Value r{};
  if (cache_arr != nullptr && v >= -128 && v <= high) {
    VArray* arr = reinterpret_cast<VArray*>(cache_arr);
    const int32_t idx = v + 128;
    if (idx >= 0 && idx < arr->length) {
      r.ref = object_access::GetArrRef(arr, idx);
      return r;
    }
  }
  VObject* fresh = state.linker->AllocObject(shape->box_cls);
  if (fresh == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Integer");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  object_access::SetIField(fresh, shape->value_field->offset, v);
  r.ref = reinterpret_cast<ObjHeader*>(fresh);
  return r;
}

Value LongValueOf(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  const int64_t v = n >= 1 ? a[0].l : 0;
  const BoxCacheShape* shape = BoxCacheFor(state, true, false);
  if (shape == nullptr || shape->cache_field == nullptr || shape->value_field == nullptr) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  if (v >= -128 && v <= 127) {
    VField* cf = shape->cache_field;
    VObject* cache_arr = reinterpret_cast<VObject*>(cf->declaring->static_storage[cf->offset].ref);
    if (cache_arr != nullptr) {
      VArray* arr = reinterpret_cast<VArray*>(cache_arr);
      const int32_t idx = static_cast<int32_t>(v) + 128;
      if (idx >= 0 && idx < arr->length) {
        r.ref = object_access::GetArrRef(arr, idx);
        return r;
      }
    }
  }
  VObject* fresh = state.linker->AllocObject(shape->box_cls);
  if (fresh == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Long");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  object_access::SetLField(fresh, shape->value_field->offset, v);
  r.ref = reinterpret_cast<ObjHeader*>(fresh);
  return r;
}

Value BooleanValueOf(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  const bool v = n >= 1 && (a[0].i & 0xff) != 0;
  const BoxCacheShape* shape = BoxCacheFor(state, false, true);
  if (shape == nullptr) { if (ok != nullptr) *ok = false; return Value{}; }
  VField* f = v ? shape->true_field : shape->false_field;
  Value r{};
  r.ref = f->declaring->static_storage[f->offset].ref;
  return r;
}

}  // namespace

bool BindRuntimeNumberIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/lang/Long;") {
    BindMethod(klass, "toString", {"J"}, "Ljava/lang/String;", LongToString);
    BindMethod(klass, "toString", {"J", "I"}, "Ljava/lang/String;", LongToStringRadix);
    BindMethod(klass, "stringSize", {"J"}, "I", LongStringSize);
    BindMethod(klass, "valueOf", {"J"}, "Ljava/lang/Long;", LongValueOf);
    BindMethod(klass, "parseLong", {"Ljava/lang/String;"}, "J", LongParseLong);
    BindMethod(klass, "parseLong", {"Ljava/lang/String;", "I"}, "J", LongParseLong);
    return true;
  }
  if (desc == "Ljava/lang/Integer;") {
    BindMethod(klass, "toString", {"I"}, "Ljava/lang/String;", IntToString);
    BindMethod(klass, "toString", {"I", "I"}, "Ljava/lang/String;", IntToStringRadix);
    BindMethod(klass, "stringSize", {"I"}, "I", IntStringSize);
    BindMethod(klass, "valueOf", {"I"}, "Ljava/lang/Integer;", IntegerValueOf);
    BindMethod(klass, "parseInt", {"Ljava/lang/String;"}, "I", IntParseInt);
    BindMethod(klass, "parseInt", {"Ljava/lang/String;", "I"}, "I", IntParseInt);
    return true;
  }
  if (desc == "Ljava/lang/Boolean;") {
    BindMethod(klass, "valueOf", {"Z"}, "Ljava/lang/Boolean;", BooleanValueOf);
    return true;
  }
  return false;
}

}  // namespace nestvm::runtime
