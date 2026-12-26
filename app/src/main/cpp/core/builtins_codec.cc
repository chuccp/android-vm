#include "core/builtins_runtime_hot.h"
#include "core/builtins_runtime_hot_internal.h"
#include "core/builtins.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/object_access.h"
#include "core/virtual_invoke.h"
#include "core/class_linker.h"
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

// ---- android.util.Base64.decode(String, int) ----
// MIME/URL Base64 解码按 java.util.Base64.Decoder 的 outLength/decode0
// 状态机等价实现，直接解析 UTF-16 字符（ISO-8859-1 映射），避免
// getBytes + Decoder 多层解释执行与逐字符 byte[] 分配。
struct Base64Tables {
  int8_t mime[256];
  int8_t url[256];
};

const Base64Tables& GetBase64Tables() {
  static const Base64Tables tables = [] {
    Base64Tables t{};
    for (int i = 0; i < 256; i++) {
      t.mime[i] = -1;
      t.url[i] = -1;
    }
    const char* std_alpha =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const char* url_alpha =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    for (int i = 0; i < 64; i++) {
      t.mime[static_cast<uint8_t>(std_alpha[i])] = static_cast<int8_t>(i);
      t.url[static_cast<uint8_t>(url_alpha[i])] = static_cast<int8_t>(i);
    }
    t.mime[static_cast<uint8_t>('=')] = -2;
    t.url[static_cast<uint8_t>('=')] = -2;
    return t;
  }();
  return tables;
}

inline int32_t Base64SrcByte(VString* s, int32_t index) {
  const uint16_t ch = s->chars()[index];
  // String.getBytes(ISO_8859_1)：<=0xFF 保留低 8 位，其余替换为 '?'。
  return ch <= 0xff ? static_cast<int32_t>(ch) : 0x3f;
}

VArray* AllocByteArrayOrThrow(VMState& state, int32_t length, bool* ok) {
  VClass* cls = CachedByteArrayClass(state);
  VArray* arr = (cls != nullptr && state.linker != nullptr && length >= 0)
                    ? state.linker->AllocArray(cls, length)
                    : nullptr;
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Base64 decode");
    if (ok != nullptr) *ok = false;
  }
  return arr;
}

Value Base64DecodeString(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "str == null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VString* src = reinterpret_cast<VString*>(args[0].ref);
  const bool is_url = (args[1].i & 8) != 0;
  const bool is_mime = !is_url;
  const Base64Tables& tables = GetBase64Tables();
  const int8_t* table = is_url ? tables.url : tables.mime;
  const int32_t sl = src->length;
  int32_t sp = 0;

  int32_t length = sl;
  if (length == 0) {
    VArray* empty = AllocByteArrayOrThrow(state, 0, ok);
    Value r{};
    r.ref = reinterpret_cast<ObjHeader*>(empty);
    return r;
  }
  if (length < 2) {
    if (is_mime && table[0] == -1) {
      VArray* empty = AllocByteArrayOrThrow(state, 0, ok);
      Value r{};
      r.ref = reinterpret_cast<ObjHeader*>(empty);
      return r;
    }
    state.ThrowNew("Ljava/lang/IllegalArgumentException;",
                   "Input byte[] should at least have 2 bytes for base64 bytes");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  int32_t paddings = 0;
  if (is_mime) {
    int32_t ignored = 0;
    while (sp < sl) {
      const int32_t b = Base64SrcByte(src, sp++);
      if (b == '=') {
        length -= (sl - sp + 1);
        break;
      }
      if (table[b] == -1) ignored++;
    }
    length -= ignored;
  } else {
    if (Base64SrcByte(src, sl - 1) == '=') {
      paddings++;
      if (Base64SrcByte(src, sl - 2) == '=') paddings++;
    }
  }
  if (paddings == 0 && (length & 3) != 0) {
    paddings = 4 - (length & 3);
  }
  const int32_t out_len = 3 * ((length + 3) / 4) - paddings;
  if (out_len < 0) {
    state.ThrowNew("Ljava/lang/NegativeArraySizeException;", "");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VArray* dst = AllocByteArrayOrThrow(state, out_len, ok);
  if (dst == nullptr) return Value{};
  uint8_t* out = reinterpret_cast<uint8_t*>(dst->data());

  sp = 0;
  int32_t dp = 0;
  int32_t bits = 0;
  int32_t shiftto = 18;
  bool failed = false;
  const char* fail_msg = nullptr;
  while (sp < sl) {
    if (shiftto == 18 && sp + 4 < sl) {
      const int32_t sl0 = sp + ((sl - sp) & ~3);
      while (sp < sl0) {
        const int32_t b1 = table[Base64SrcByte(src, sp++)];
        const int32_t b2 = table[Base64SrcByte(src, sp++)];
        const int32_t b3 = table[Base64SrcByte(src, sp++)];
        const int32_t b4 = table[Base64SrcByte(src, sp++)];
        if ((b1 | b2 | b3 | b4) < 0) {
          sp -= 4;
          break;
        }
        const int32_t bits0 = (b1 << 18) | (b2 << 12) | (b3 << 6) | b4;
        if (dp + 3 > out_len) { failed = true; fail_msg = "Input byte array has wrong 4-byte ending unit"; break; }
        out[dp++] = static_cast<uint8_t>(bits0 >> 16);
        out[dp++] = static_cast<uint8_t>(bits0 >> 8);
        out[dp++] = static_cast<uint8_t>(bits0);
      }
      if (failed) break;
      if (sp >= sl) break;
    }
    const int32_t raw = Base64SrcByte(src, sp++);
    const int32_t b = table[raw];
    if (b < 0) {
      if (b == -2) {
        bool wrong = false;
        if (shiftto == 6) {
          if (sp == sl) {
            wrong = true;
          } else if (Base64SrcByte(src, sp++) != '=') {
            wrong = true;
          }
        } else if (shiftto == 18) {
          wrong = true;
        }
        if (wrong) {
          failed = true;
          fail_msg = "Input byte array has wrong 4-byte ending unit";
          break;
        }
        break;
      }
      if (is_mime) continue;
      failed = true;
      fail_msg = "Illegal base64 character";
      break;
    }
    bits |= b << shiftto;
    shiftto -= 6;
    if (shiftto < 0) {
      if (dp + 3 > out_len) { failed = true; fail_msg = "Input byte array has wrong 4-byte ending unit"; break; }
      out[dp++] = static_cast<uint8_t>(bits >> 16);
      out[dp++] = static_cast<uint8_t>(bits >> 8);
      out[dp++] = static_cast<uint8_t>(bits);
      shiftto = 18;
      bits = 0;
    }
  }
  if (!failed) {
    if (shiftto == 6) {
      if (dp + 1 > out_len) { failed = true; fail_msg = "Input byte array has wrong 4-byte ending unit"; }
      else out[dp++] = static_cast<uint8_t>(bits >> 16);
    } else if (shiftto == 0) {
      if (dp + 2 > out_len) { failed = true; fail_msg = "Input byte array has wrong 4-byte ending unit"; }
      else {
        out[dp++] = static_cast<uint8_t>(bits >> 16);
        out[dp++] = static_cast<uint8_t>(bits >> 8);
      }
    } else if (shiftto == 12) {
      failed = true;
      fail_msg = "Last unit does not have enough valid bits";
    }
  }
  if (!failed) {
    while (sp < sl) {
      const int32_t b = table[Base64SrcByte(src, sp++)];
      if (is_mime && b < 0) continue;
      failed = true;
      fail_msg = "Input byte array has incorrect ending byte";
      break;
    }
  }
  if (failed) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", fail_msg != nullptr ? fail_msg : "bad base64");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  if (dp != out_len) {
    VArray* trimmed = AllocByteArrayOrThrow(state, dp, ok);
    if (trimmed == nullptr) return Value{};
    if (dp > 0) std::memcpy(trimmed->data(), out, static_cast<size_t>(dp));
    r.ref = reinterpret_cast<ObjHeader*>(trimmed);
  } else {
    r.ref = reinterpret_cast<ObjHeader*>(dst);
  }
  return r;
}

// ---- org.json.JSONStringer.string(String) 原生转义 ----
// JSON 序列化启动期高频：原实现逐字符 append 多次经解释器。这里一次构造
// 转义后的 UTF-16 字符串并调用 StringBuilder.append(String) intrinsic。
struct JsonStringerShape {
  VClass* klass = nullptr;
  VField* out = nullptr;
};

const JsonStringerShape* JsonStringerShapeFor(VClass* klass) {
  static thread_local JsonStringerShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* out = object_access::FindInstanceFieldLit(klass, "out");
  if (out == nullptr) return nullptr;
  JsonStringerShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.out = out;
  return &slot;
}

Value JsonStringerString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || n < 1) return Value{};
  VObject* value = reinterpret_cast<VObject*>(args[0].ref);
  if (value == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "JSONStringer.string null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VClass* string_klass = state.linker != nullptr ? state.linker->StringClass() : nullptr;
  if (string_klass == nullptr || value->klass != string_klass) {
    state.ThrowNew("Ljava/lang/ClassCastException;", "not a String");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VString* src = reinterpret_cast<VString*>(value);
  const int32_t len = src->length;
  const uint16_t* chars = src->chars();
  std::u16string escaped;
  escaped.reserve(static_cast<size_t>(len) + 10);
  escaped.push_back(u'"');
  for (int32_t i = 0; i < len; ++i) {
    const uint16_t c = chars[i];
    switch (c) {
      case '"': escaped += u"\\\""; break;
      case '\\': escaped += u"\\\\"; break;
      case '/': escaped += u"\\/"; break;
      case '\t': escaped += u"\\t"; break;
      case '\b': escaped += u"\\b"; break;
      case '\n': escaped += u"\\n"; break;
      case '\r': escaped += u"\\r"; break;
      case '\f': escaped += u"\\f"; break;
      default:
        if (c <= 0x1f) {
          static const char16_t kHex[] = u"0123456789abcdef";
          escaped += u"\\u00";
          escaped += kHex[(c >> 4) & 0xf];
          escaped += kHex[c & 0xf];
        } else {
          escaped += static_cast<char16_t>(c);
        }
        break;
    }
  }
  escaped.push_back(u'"');
  const JsonStringerShape* shape = JsonStringerShapeFor(self->klass);
  if (shape == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "JSONStringer.out missing");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VObject* out = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, shape->out->offset));
  if (out == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "JSONStringer.out null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VString* piece = state.linker->AllocString(escaped);
  if (piece == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "JSONStringer string");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader*>(piece);
  Value result{};
  if (!InvokeVirtualByName(state, out, "append", {"Ljava/lang/String;"},
                           "Ljava/lang/StringBuilder;", &arg, 1, &result)) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  return Value{};
}

}  // namespace

bool BindRuntimeCodecIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Landroid/util/Base64;") {
    BindMethod(klass, "decode", {"Ljava/lang/String;", "I"}, "[B", Base64DecodeString);
    return true;
  }
  if (desc == "Lorg/json/JSONStringer;") {
    BindMethod(klass, "string", {"Ljava/lang/String;"}, "V", JsonStringerString);
    return true;
  }
  return false;
}
}  // namespace nestvm::runtime
