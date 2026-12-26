// org.json.JSONTokener 解析热路径 intrinsic。
// 说明：JSONTokener 的 nextValue/readObject/readArray/readLiteral/nextCleanInternal/
// nextToInternal/nextString 在 runtime.dex 中逐字符解释执行，启动期间配置/缓存/
// 网络 JSON 解析频繁命中。这里以 C++ 单遍解析，仍通过 guest 对象构造 JSONObject/
// JSONArray/Integer/Long/Double/Boolean，语义与 runtime-lib 版本对齐。

#include "core/builtins_runtime_hot.h"
#include "core/builtins_runtime_hot_internal.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/object_access.h"
#include "core/virtual_invoke.h"
#include "core/vm_types.h"

#include <cstdint>
#include <cmath>
#include <cstring>
#include <string>

namespace nestvm::runtime {
namespace {

using hot_internal::BindMethod;

inline int HexVal(uint16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return -1;
}

VMethod* FindStaticInChain(VClass* klass, const char* name, const char* p0, const char* ret) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (VMethod& m : k->direct_methods) {
      if (m.name != name || m.return_type != ret) continue;
      if (p0 == nullptr) {
        if (m.param_types.empty()) return &m;
      } else if (m.param_types.size() == 1 && m.param_types[0] == p0) {
        return &m;
      }
    }
  }
  return nullptr;
}

bool CallStaticString(VMState& state, const char* cls_desc, const char* method,
                      ObjHeader* arg, const char* ret, ObjHeader** out) {
  VClass* kl = state.linker->FindClass(cls_desc);
  if (kl == nullptr || !state.linker->InitializeClass(kl, &state)) return false;
  VMethod* m = FindStaticInChain(kl, method, "Ljava/lang/String;", ret);
  if (m == nullptr) return false;
  Value a{};
  a.ref = arg;
  Value r{};
  if (!InvokeMethod(state, m, &a, 1, &r)) return false;
  if (r.ref == nullptr) return false;
  *out = r.ref;
  return true;
}

bool BoxInt(VMState& state, int32_t v, const char* desc, const char* ptype, ObjHeader** out) {
  VClass* kl = state.linker->FindClass(desc);
  if (kl == nullptr || !state.linker->InitializeClass(kl, &state)) return false;
  VMethod* m = FindStaticInChain(kl, "valueOf", ptype, desc);
  if (m == nullptr) return false;
  Value a{};
  a.i = v;
  Value r{};
  if (!InvokeMethod(state, m, &a, 1, &r)) return false;
  if (r.ref == nullptr) return false;
  *out = r.ref;
  return true;
}

bool BoxLong(VMState& state, int64_t v, ObjHeader** out) {
  const char* desc = "Ljava/lang/Long;";
  VClass* kl = state.linker->FindClass(desc);
  if (kl == nullptr || !state.linker->InitializeClass(kl, &state)) return false;
  VMethod* m = FindStaticInChain(kl, "valueOf", "J", desc);
  if (m == nullptr) return false;
  Value a{};
  a.l = v;
  Value r{};
  if (!InvokeMethod(state, m, &a, 1, &r)) return false;
  if (r.ref == nullptr) return false;
  *out = r.ref;
  return true;
}

bool GetStaticObjField(VMState& state, const char* cls_desc, const char* field,
                       ObjHeader** out) {
  VClass* kl = state.linker->FindClass(cls_desc);
  if (kl == nullptr || !state.linker->InitializeClass(kl, &state)) return false;
  VField* f = object_access::FindStaticField(kl, field);
  if (f == nullptr || f->offset >= f->declaring->static_storage.size()) return false;
  *out = f->declaring->static_storage[f->offset].ref;
  return *out != nullptr;
}

bool ParseLongBase(const std::u16string& s, int base, int64_t* out) {
  if (s.empty()) return false;
  size_t i = 0;
  bool neg = false;
  if (s[i] == u'+' || s[i] == u'-') {
    neg = s[i] == u'-';
    ++i;
  }
  if (i >= s.size()) return false;
  uint64_t limit = neg ? 9223372036854775808ULL : 9223372036854775807ULL;
  uint64_t acc = 0;
  for (; i < s.size(); ++i) {
    int d = HexVal(s[i]);
    if (d < 0) {
      uint16_t c = s[i];
      if (c >= u'0' && c <= u'9') d = c - u'0';
      else return false;
    }
    if (d >= base) return false;
    uint64_t ud = static_cast<uint64_t>(d);
    if (acc > (limit - ud) / static_cast<uint64_t>(base)) return false;
    acc = acc * static_cast<uint64_t>(base) + ud;
  }
  if (neg) {
    *out = (acc == 9223372036854775808ULL) ? INT64_MIN : -static_cast<int64_t>(acc);
  } else {
    *out = static_cast<int64_t>(acc);
  }
  return true;
}

bool EqualsIgnoreCaseAscii(const std::u16string& s, const char* lit) {
  size_t n = std::strlen(lit);
  if (s.size() != n) return false;
  for (size_t i = 0; i < n; ++i) {
    uint16_t a = s[i];
    uint16_t b = static_cast<uint8_t>(lit[i]);
    if (a >= 'A' && a <= 'Z') a = static_cast<uint16_t>(a + 32);
    if (b >= 'A' && b <= 'Z') b = static_cast<uint16_t>(b + 32);
    if (a != b) return false;
  }
  return true;
}

struct Tok {
  VMState& state;
  VObject* self;
  VField* in_field;
  VField* pos_field;
  VString* in;
  int32_t pos;
  int32_t len;
  const uint16_t* chars;
  bool failed;

  VClass* jo_cls = nullptr;
  VClass* ja_cls = nullptr;

  explicit Tok(VMState& s)
      : state(s), self(nullptr), in_field(nullptr), pos_field(nullptr), in(nullptr),
        pos(0), len(0), chars(nullptr), failed(false) {}

  void Sync() {
    object_access::SetIField(self, pos_field->offset, pos);
  }

  bool Fail(const std::string& msg) {
    Sync();
    std::string full = msg;
    full += " at character ";
    full += std::to_string(pos);
    full += " of ";
    full += in != nullptr ? in->ToModifiedUtf8() : "null";
    state.ThrowNew("Lorg/json/JSONException;", full);
    failed = true;
    return false;
  }

  bool EnsureObjectClass() {
    if (jo_cls != nullptr) return true;
    jo_cls = state.linker->FindClass("Lorg/json/JSONObject;");
    if (jo_cls == nullptr || !state.linker->InitializeClass(jo_cls, &state)) {
      failed = true;
      return false;
    }
    return true;
  }

  bool EnsureArrayClass() {
    if (ja_cls != nullptr) return true;
    ja_cls = state.linker->FindClass("Lorg/json/JSONArray;");
    if (ja_cls == nullptr || !state.linker->InitializeClass(ja_cls, &state)) {
      failed = true;
      return false;
    }
    return true;
  }

  VObject* NewInstance(VClass* kl) {
    if (kl == nullptr) return nullptr;
    VObject* obj = state.linker->AllocObject(kl);
    if (obj == nullptr) return nullptr;
    Value ignored{};
    if (!InvokeVirtualByName(state, obj, "<init>", {}, "V", nullptr, 0, &ignored)) {
      failed = true;
      return nullptr;
    }
    return obj;
  }

  // 与 JSONTokener.nextCleanInternal() 一致：消费下一个非空白/非注释字符。
  int32_t Clean() {
    while (pos < len) {
      uint16_t c = chars[pos++];
      if (c == u'\t' || c == u' ' || c == u'\n' || c == u'\r') continue;
      if (c == u'/') {
        if (pos == len) return c;
        uint16_t peek = chars[pos];
        if (peek == u'*') {
          ++pos;
          bool closed = false;
          while (pos + 1 < len) {
            if (chars[pos] == u'*' && chars[pos + 1] == u'/') {
              pos += 2;
              closed = true;
              break;
            }
            ++pos;
          }
          if (!closed) {
            pos = len;
            Fail("Unterminated comment");
            return -2;
          }
          continue;
        }
        if (peek == u'/') {
          ++pos;
          while (pos < len) {
            uint16_t eol = chars[pos++];
            if (eol == u'\r' || eol == u'\n') break;
          }
          continue;
        }
        return c;
      }
      if (c == u'#') {
        while (pos < len) {
          uint16_t eol = chars[pos++];
          if (eol == u'\r' || eol == u'\n') break;
        }
        continue;
      }
      return c;
    }
    return -1;
  }

  std::u16string NextToInternal(const std::u16string& excluded) {
    int32_t start = pos;
    while (pos < len) {
      uint16_t c = chars[pos];
      if (c == u'\r' || c == u'\n') break;
      bool hit = false;
      for (size_t j = 0; j < excluded.size(); ++j) {
        if (excluded[j] == c) { hit = true; break; }
      }
      if (hit) break;
      ++pos;
    }
    return std::u16string(reinterpret_cast<const char16_t*>(chars) + start,
                          static_cast<size_t>(pos - start));
  }

  ObjHeader* NextString(uint16_t quote) {
    int32_t i = pos;
    int32_t seg = i;
    std::u16string out;
    bool has_esc = false;
    while (i < len) {
      uint16_t c = chars[i++];
      if (c == quote) {
        if (!has_esc) {
          pos = i;
          VString* s = state.linker->AllocString(
              std::u16string_view(reinterpret_cast<const char16_t*>(chars) + seg,
                                  static_cast<size_t>(i - 1 - seg)));
          return reinterpret_cast<ObjHeader*>(s);
        }
        out.append(reinterpret_cast<const char16_t*>(chars) + seg,
                   static_cast<size_t>(i - 1 - seg));
        pos = i;
        VString* s = state.linker->AllocString(std::u16string_view(out));
        return reinterpret_cast<ObjHeader*>(s);
      }
      if (c != u'\\') continue;
      has_esc = true;
      out.append(reinterpret_cast<const char16_t*>(chars) + seg,
                 static_cast<size_t>((i - 1) - seg));
      if (i >= len) {
        pos = i;
        Fail("Unterminated escape sequence");
        return nullptr;
      }
      uint16_t e = chars[i++];
      if (e == u'u') {
        if (i + 4 > len) {
          pos = i;
          Fail("Unterminated escape sequence");
          return nullptr;
        }
        std::u16string hex;
        hex.reserve(4);
        for (int k = 0; k < 4; ++k) hex.push_back(static_cast<char16_t>(chars[i + k]));
        i += 4;
        int v = 0;
        bool bad = false;
        for (int k = 0; k < 4; ++k) {
          int d = HexVal(hex[static_cast<size_t>(k)]);
          if (d < 0) { bad = true; break; }
          v = (v << 4) | d;
        }
        if (bad) {
          pos = i;
          std::string hm(hex.begin(), hex.end());
          Fail("Invalid escape sequence: " + hm);
          return nullptr;
        }
        out.push_back(static_cast<char16_t>(v));
      } else {
        switch (e) {
          case u't': out.push_back(u'\t'); break;
          case u'b': out.push_back(u'\b'); break;
          case u'n': out.push_back(u'\n'); break;
          case u'r': out.push_back(u'\r'); break;
          case u'f': out.push_back(u'\f'); break;
          default: out.push_back(static_cast<char16_t>(e)); break;
        }
      }
      seg = i;
    }
    pos = len;
    Fail("Unterminated string");
    return nullptr;
  }

  ObjHeader* ReadObject();
  ObjHeader* ReadArray();
  ObjHeader* ReadLiteral();
  ObjHeader* ParseValue();
};

ObjHeader* Tok::ReadLiteral() {
  static const std::u16string excluded = u"{}[]/\\:,=;# \t\f";
  std::u16string literal = NextToInternal(excluded);
  if (literal.empty()) {
    Fail("Expected literal value");
    return nullptr;
  }
  if (EqualsIgnoreCaseAscii(literal, "null")) {
    ObjHeader* null_obj = nullptr;
    if (!GetStaticObjField(state, "Lorg/json/JSONObject;", "NULL", &null_obj)) {
      failed = true;
      return nullptr;
    }
    return null_obj;
  }
  if (EqualsIgnoreCaseAscii(literal, "true") || EqualsIgnoreCaseAscii(literal, "false")) {
    ObjHeader* bool_obj = nullptr;
    if (!GetStaticObjField(state, "Ljava/lang/Boolean;",
                          EqualsIgnoreCaseAscii(literal, "true") ? "TRUE" : "FALSE",
                          &bool_obj)) {
      failed = true;
      return nullptr;
    }
    return bool_obj;
  }
  if (literal.find(u'.') == std::u16string::npos) {
    int base = 10;
    std::u16string number = literal;
    if (number.size() >= 2 &&
        ((number[0] == u'0' && number[1] == u'x') ||
         (number[0] == u'0' && number[1] == u'X'))) {
      number = number.substr(2);
      base = 16;
    } else if (number.size() > 1 && number[0] == u'0') {
      number = number.substr(1);
      base = 8;
    }
    int64_t lv = 0;
    if (ParseLongBase(number, base, &lv)) {
      ObjHeader* boxed = nullptr;
      bool ok;
      if (lv <= INT32_MAX && lv >= INT32_MIN) {
        ok = BoxInt(state, static_cast<int32_t>(lv), "Ljava/lang/Integer;", "I", &boxed);
      } else {
        ok = BoxLong(state, lv, &boxed);
      }
      if (!ok) { failed = true; return nullptr; }
      return boxed;
    }
  }
  VString* lit_s = state.linker->AllocString(std::u16string_view(literal));
  ObjHeader* lit_h = reinterpret_cast<ObjHeader*>(lit_s);
  ObjHeader* dbl = nullptr;
  if (CallStaticString(state, "Ljava/lang/Double;", "valueOf", lit_h,
                       "Ljava/lang/Double;", &dbl)) {
    return dbl;
  }
  // Double.valueOf 抛 NumberFormatException：按 Java 语义返回未加引号的字符串。
  if (state.HasPendingException()) state.ClearException();
  return lit_h;
}

ObjHeader* Tok::ReadObject() {
  if (!EnsureObjectClass()) return nullptr;
  VObject* result = NewInstance(jo_cls);
  if (result == nullptr) return nullptr;
  int32_t first = Clean();
  if (failed) return nullptr;
  if (first == u'}') return reinterpret_cast<ObjHeader*>(result);
  if (first != -1) --pos;
  while (true) {
    ObjHeader* name_h = ParseValue();
    if (failed) return nullptr;
    if (name_h == nullptr || name_h->klass != state.linker->StringClass()) {
      if (name_h == nullptr) {
        Fail("Names cannot be null");
      } else {
        Fail("Names must be strings");
      }
      return nullptr;
    }
    int32_t sep = Clean();
    if (failed) return nullptr;
    if (sep != u':' && sep != u'=') {
      Fail("Expected ':' after " + static_cast<VString*>(name_h)->ToModifiedUtf8());
      return nullptr;
    }
    if (pos < len && chars[pos] == u'>') ++pos;
    ObjHeader* val_h = ParseValue();
    if (failed) return nullptr;
    Value pa[2] = {};
    pa[0].ref = name_h;
    pa[1].ref = val_h;
    Value ignored{};
    if (!InvokeVirtualByName(state, result, "put", {"Ljava/lang/String;", "Ljava/lang/Object;"},
                             "Lorg/json/JSONObject;", pa, 2, &ignored)) {
      failed = true;
      return nullptr;
    }
    int32_t end = Clean();
    if (failed) return nullptr;
    if (end == u'}') return reinterpret_cast<ObjHeader*>(result);
    if (end == u';' || end == u',') continue;
    Fail("Unterminated object");
    return nullptr;
  }
}

ObjHeader* Tok::ReadArray() {
  if (!EnsureArrayClass()) return nullptr;
  VObject* result = NewInstance(ja_cls);
  if (result == nullptr) return nullptr;
  bool has_trailing_separator = false;
  auto put = [&](ObjHeader* v) -> bool {
    Value pa{};
    pa.ref = v;
    Value ignored{};
    if (!InvokeVirtualByName(state, result, "put", {"Ljava/lang/Object;"},
                             "Lorg/json/JSONArray;", &pa, 1, &ignored)) {
      failed = true;
      return false;
    }
    return true;
  };
  while (true) {
    int32_t c = Clean();
    if (failed) return nullptr;
    if (c == -1) {
      Fail("Unterminated array");
      return nullptr;
    }
    if (c == u']') {
      if (has_trailing_separator && !put(nullptr)) return nullptr;
      return reinterpret_cast<ObjHeader*>(result);
    }
    if (c == u',' || c == u';') {
      if (!put(nullptr)) return nullptr;
      has_trailing_separator = true;
      continue;
    }
    --pos;
    ObjHeader* v = ParseValue();
    if (failed) return nullptr;
    if (!put(v)) return nullptr;
    int32_t c2 = Clean();
    if (failed) return nullptr;
    if (c2 == u']') return reinterpret_cast<ObjHeader*>(result);
    if (c2 == u',' || c2 == u';') {
      has_trailing_separator = true;
      continue;
    }
    Fail("Unterminated array");
    return nullptr;
  }
}

ObjHeader* Tok::ParseValue() {
  int32_t c = Clean();
  if (failed) return nullptr;
  if (c == -1) {
    Fail("End of input");
    return nullptr;
  }
  if (c == u'{') return ReadObject();
  if (c == u'[') return ReadArray();
  if (c == u'\'' || c == u'"') return NextString(static_cast<uint16_t>(c));
  --pos;
  return ReadLiteral();
}

bool LoadTok(VMState& state, VObject* self, Tok* tok) {
  if (self == nullptr || state.linker == nullptr) {
    if (state.linker != nullptr) state.ThrowNew("Ljava/lang/NullPointerException;", "JSONTokener");
    return false;
  }
  VField* in_f = object_access::FindInstanceFieldLit(self->klass, "in");
  VField* pos_f = object_access::FindInstanceFieldLit(self->klass, "pos");
  if (in_f == nullptr || pos_f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "JSONTokener fields missing");
    return false;
  }
  ObjHeader* in_h = nullptr;
  std::memcpy(&in_h, self->field_data() + in_f->offset, sizeof(in_h));
  if (in_h == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "JSONTokener.in == null");
    return false;
  }
  VString* in = static_cast<VString*>(in_h);
  tok->self = self;
  tok->in_field = in_f;
  tok->pos_field = pos_f;
  tok->in = in;
  tok->pos = object_access::GetIField(self, pos_f->offset);
  tok->len = in->length;
  tok->chars = in->chars();
  tok->failed = false;
  return true;
}

Value JsonTokNextCleanInternal(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Tok tok{state};
  if (!LoadTok(state, self, &tok)) { *ok = false; return Value{}; }
  int32_t c = tok.Clean();
  tok.Sync();
  if (tok.failed) { *ok = false; return Value{}; }
  Value r{};
  r.i = c;
  return r;
}

Value JsonTokNextValue(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Tok tok{state};
  if (!LoadTok(state, self, &tok)) { *ok = false; return Value{}; }
  ObjHeader* v = tok.ParseValue();
  tok.Sync();
  if (tok.failed || v == nullptr) { *ok = false; return Value{}; }
  Value r{};
  r.ref = v;
  return r;
}

Value JsonTokReadObject(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Tok tok{state};
  if (!LoadTok(state, self, &tok)) { *ok = false; return Value{}; }
  ObjHeader* v = tok.ReadObject();
  tok.Sync();
  if (tok.failed || v == nullptr) { *ok = false; return Value{}; }
  Value r{};
  r.ref = v;
  return r;
}

Value JsonTokReadArray(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Tok tok{state};
  if (!LoadTok(state, self, &tok)) { *ok = false; return Value{}; }
  ObjHeader* v = tok.ReadArray();
  tok.Sync();
  if (tok.failed || v == nullptr) { *ok = false; return Value{}; }
  Value r{};
  r.ref = v;
  return r;
}

Value JsonTokReadLiteral(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Tok tok{state};
  if (!LoadTok(state, self, &tok)) { *ok = false; return Value{}; }
  ObjHeader* v = tok.ReadLiteral();
  tok.Sync();
  if (tok.failed || v == nullptr) { *ok = false; return Value{}; }
  Value r{};
  r.ref = v;
  return r;
}

Value JsonTokNextToInternal(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  Tok tok{state};
  if (!LoadTok(state, self, &tok)) { *ok = false; return Value{}; }
  if (n < 1 || a[0].ref == nullptr) {
    tok.Fail("excluded is null");
    *ok = false;
    return Value{};
  }
  const VString* ex = static_cast<const VString*>(a[0].ref);
  std::u16string excluded(reinterpret_cast<const char16_t*>(ex->chars()),
                          static_cast<size_t>(ex->length));
  std::u16string s = tok.NextToInternal(excluded);
  tok.Sync();
  VString* out = state.linker->AllocString(std::u16string_view(s));
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(out);
  return r;
}

Value JsonTokNextString(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  Tok tok{state};
  if (!LoadTok(state, self, &tok)) { *ok = false; return Value{}; }
  uint16_t quote = static_cast<uint16_t>(n >= 1 ? a[0].i : 0);
  ObjHeader* s = tok.NextString(quote);
  tok.Sync();
  if (tok.failed || s == nullptr) { *ok = false; return Value{}; }
  Value r{};
  r.ref = s;
  return r;
}


bool IsInstanceOfClassChain(ObjHeader* obj, const char* desc) {
  if (obj == nullptr || obj->klass == nullptr) return false;
  for (VClass* k = obj->klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == desc) return true;
  }
  return false;
}

VObject* GetMapField(VMState& state, VObject* self, const char* field) {
  if (self == nullptr || self->klass == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "json receiver null");
    return nullptr;
  }
  VField* f = object_access::FindInstanceFieldLit(self->klass, field);
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "json field missing");
    return nullptr;
  }
  ObjHeader* ref = object_access::GetRefField(self, f->offset);
  if (ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "json backing collection null");
    return nullptr;
  }
  return static_cast<VObject*>(ref);
}

ObjHeader* AllocBackingCollection(VMState& state, const char* desc) {
  if (state.linker == nullptr) return nullptr;
  VClass* kl = state.linker->FindClass(desc);
  if (kl == nullptr || !state.linker->InitializeClass(kl, &state)) return nullptr;
  VObject* obj = state.linker->AllocObject(kl);
  if (obj == nullptr) return nullptr;
  Value ignored{};
  if (!InvokeVirtualByName(state, obj, "<init>", {}, "V", nullptr, 0, &ignored)) {
    return nullptr;
  }
  return reinterpret_cast<ObjHeader*>(obj);
}

Value JsonObjectInit(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  if (self == nullptr) return Value{};
  ObjHeader* map = AllocBackingCollection(state, "Ljava/util/LinkedHashMap;");
  if (map == nullptr) { *ok = false; return Value{}; }
  VField* f = object_access::FindInstanceFieldLit(self->klass, "nameValuePairs");
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "JSONObject.nameValuePairs missing");
    *ok = false;
    return Value{};
  }
  object_access::SetRefField(self, f->offset, map);
  return Value{};
}

Value JsonObjectPutObject(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) return Value{};
  VObject* map = GetMapField(state, self, "nameValuePairs");
  if (map == nullptr) { *ok = false; return Value{}; }
  ObjHeader* key = a[0].ref;
  ObjHeader* val = a[1].ref;
  if (val == nullptr) {
    Value margs[1] = {a[0]};
    Value out{};
    if (!InvokeVirtualByName(state, map, "remove", {"Ljava/lang/Object;"},
                             "Ljava/lang/Object;", margs, 1, &out)) {
      *ok = false;
      return Value{};
    }
    Value r{};
    r.ref = reinterpret_cast<ObjHeader*>(self);
    return r;
  }
  if (key == nullptr) {
    state.ThrowNew("Lorg/json/JSONException;", "Names must be non-null");
    *ok = false;
    return Value{};
  }
  if (IsInstanceOfClassChain(val, "Ljava/lang/Number;")) {
    Value dargs[0] = {};
    (void)dargs;
    Value dv{};
    Value vv{};
    vv.ref = val;
    if (!InvokeVirtualByName(state, static_cast<VObject*>(val), "doubleValue", {}, "D",
                             nullptr, 0, &dv)) {
      *ok = false;
      return Value{};
    }
    if (!std::isfinite(dv.d)) {
      state.ThrowNew("Lorg/json/JSONException;", "Forbidden numeric value");
      *ok = false;
      return Value{};
    }
  }
  Value margs[2] = {};
  margs[0].ref = key;
  margs[1].ref = val;
  Value out{};
  if (!InvokeVirtualByName(state, map, "put", {"Ljava/lang/Object;", "Ljava/lang/Object;"},
                           "Ljava/lang/Object;", margs, 2, &out)) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(self);
  return r;
}

Value JsonObjectOpt(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  VObject* map = GetMapField(state, self, "nameValuePairs");
  if (map == nullptr) { *ok = false; return Value{}; }
  Value out{};
  if (!InvokeVirtualByName(state, map, "get", {"Ljava/lang/Object;"}, "Ljava/lang/Object;",
                           a, 1, &out)) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = out.ref;
  return r;
}

Value JsonObjectGet(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  VObject* map = GetMapField(state, self, "nameValuePairs");
  if (map == nullptr) { *ok = false; return Value{}; }
  Value out{};
  if (!InvokeVirtualByName(state, map, "get", {"Ljava/lang/Object;"}, "Ljava/lang/Object;",
                           a, 1, &out)) {
    *ok = false;
    return Value{};
  }
  if (out.ref == nullptr) {
    std::string msg = "No value for ";
    if (a[0].ref != nullptr) msg += static_cast<VString*>(a[0].ref)->ToModifiedUtf8();
    else msg += "null";
    state.ThrowNew("Lorg/json/JSONException;", msg);
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = out.ref;
  return r;
}

Value JsonObjectHas(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  VObject* map = GetMapField(state, self, "nameValuePairs");
  if (map == nullptr) { *ok = false; return Value{}; }
  Value out{};
  if (!InvokeVirtualByName(state, map, "containsKey", {"Ljava/lang/Object;"}, "Z", a, 1,
                           &out)) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = out.i ? 1 : 0;
  return r;
}

Value JsonObjectLength(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  VObject* map = GetMapField(state, self, "nameValuePairs");
  if (map == nullptr) { *ok = false; return Value{}; }
  Value out{};
  if (!InvokeVirtualByName(state, map, "size", {}, "I", nullptr, 0, &out)) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = out.i;
  return r;
}

Value JsonArrayInit(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  if (self == nullptr) return Value{};
  ObjHeader* list = AllocBackingCollection(state, "Ljava/util/ArrayList;");
  if (list == nullptr) { *ok = false; return Value{}; }
  VField* f = object_access::FindInstanceFieldLit(self->klass, "values");
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "JSONArray.values missing");
    *ok = false;
    return Value{};
  }
  object_access::SetRefField(self, f->offset, list);
  return Value{};
}

Value JsonArrayPutObject(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  VObject* list = GetMapField(state, self, "values");
  if (list == nullptr) { *ok = false; return Value{}; }
  Value out{};
  if (!InvokeVirtualByName(state, list, "add", {"Ljava/lang/Object;"}, "Z", a, 1, &out)) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(self);
  return r;
}

Value JsonArrayLength(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  VObject* list = GetMapField(state, self, "values");
  if (list == nullptr) { *ok = false; return Value{}; }
  Value out{};
  if (!InvokeVirtualByName(state, list, "size", {}, "I", nullptr, 0, &out)) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = out.i;
  return r;
}

Value JsonArrayOptInt(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  VObject* list = GetMapField(state, self, "values");
  if (list == nullptr) { *ok = false; return Value{}; }
  Value sz{};
  if (!InvokeVirtualByName(state, list, "size", {}, "I", nullptr, 0, &sz)) {
    *ok = false;
    return Value{};
  }
  int32_t idx = a[0].i;
  if (idx < 0 || idx >= sz.i) {
    return Value{};
  }
  Value ia{};
  ia.i = idx;
  Value out{};
  if (!InvokeVirtualByName(state, list, "get", {"I"}, "Ljava/lang/Object;", &ia, 1, &out)) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = out.ref;
  return r;
}

Value JsonArrayGetInt(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  VObject* list = GetMapField(state, self, "values");
  if (list == nullptr) { *ok = false; return Value{}; }
  Value sz{};
  if (!InvokeVirtualByName(state, list, "size", {}, "I", nullptr, 0, &sz)) {
    *ok = false;
    return Value{};
  }
  int32_t idx = a[0].i;
  if (idx < 0 || idx >= sz.i) {
    std::string msg = "Index " + std::to_string(idx) + " out of range [0.." +
                      std::to_string(sz.i) + ")";
    state.ThrowNew("Lorg/json/JSONException;", msg);
    *ok = false;
    return Value{};
  }
  Value ia{};
  ia.i = idx;
  Value out{};
  if (!InvokeVirtualByName(state, list, "get", {"I"}, "Ljava/lang/Object;", &ia, 1, &out)) {
    *ok = false;
    return Value{};
  }
  if (out.ref == nullptr) {
    state.ThrowNew("Lorg/json/JSONException;", "Value at " + std::to_string(idx) + " is null.");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = out.ref;
  return r;
}


// ---- org.json toString 原生序列化 ----
// JSONObject/JSONArray.toString() 在运行库中走 JSONStringer + StringBuilder +
// 逐项虚调用，网络 RPC/埋点日志（如 MsgPack/TransactionState）每次打包都会
// 触发。这里直接按 runtime-lib 的字段布局遍历 LinkedHashMap 的插入顺序链表与
// ArrayList 的 elementData，输出与 JSONStringer 完全一致的压缩 JSON；对
// Double/Float 等少见数字仍回落 JSONObject.numberToString 保持舍入/格式语义。

void AppendJsonQuoted(std::u16string& out, const uint16_t* chars, size_t len) {
  static const char kHex[] = "0123456789abcdef";
  out.push_back(u'"');
  for (size_t i = 0; i < len; ++i) {
    uint16_t c = chars[i];
    switch (c) {
      case u'"':
      case u'\\':
      case u'/':
        out.push_back(u'\\');
        out.push_back(static_cast<char16_t>(c));
        break;
      case u'\t': out.push_back(u'\\'); out.push_back(u't'); break;
      case u'\b': out.push_back(u'\\'); out.push_back(u'b'); break;
      case u'\n': out.push_back(u'\\'); out.push_back(u'n'); break;
      case u'\r': out.push_back(u'\\'); out.push_back(u'r'); break;
      case u'\f': out.push_back(u'\\'); out.push_back(u'f'); break;
      default:
        if (c <= 0x1f) {
          out.push_back(u'\\');
          out.push_back(u'u');
          out.push_back(u'0');
          out.push_back(u'0');
          out.push_back(static_cast<char16_t>(kHex[(c >> 4) & 0xf]));
          out.push_back(static_cast<char16_t>(kHex[c & 0xf]));
        } else {
          out.push_back(static_cast<char16_t>(c));
        }
        break;
    }
  }
  out.push_back(u'"');
}

struct JsonSerializer {
  VMState& state;
  std::u16string out;
  bool failed = false;
  int depth = 0;
  VClass* jo_cls = nullptr;
  VClass* ja_cls = nullptr;
  ObjHeader* null_sentinel = nullptr;
  bool sentinel_looked_up = false;

  explicit JsonSerializer(VMState& s) : state(s) {}

  bool EnsureClasses() {
    if (jo_cls == nullptr) {
      jo_cls = state.linker->FindClass("Lorg/json/JSONObject;");
      if (jo_cls == nullptr || !state.linker->InitializeClass(jo_cls, &state)) return false;
    }
    if (ja_cls == nullptr) {
      ja_cls = state.linker->FindClass("Lorg/json/JSONArray;");
      if (ja_cls == nullptr || !state.linker->InitializeClass(ja_cls, &state)) return false;
    }
    if (!sentinel_looked_up) {
      sentinel_looked_up = true;
      ObjHeader* s = nullptr;
      if (GetStaticObjField(state, "Lorg/json/JSONObject;", "NULL", &s)) {
        null_sentinel = s;
      }
    }
    return true;
  }

  bool AppendNumber(ObjHeader* obj) {
    VClass* k = obj->klass;
    if (k != nullptr) {
      const std::string& d = k->descriptor;
      if (d == "Ljava/lang/Integer;") {
        VField* f = object_access::FindInstanceFieldLit(k, "value");
        if (f != nullptr) {
          std::string n = std::to_string(object_access::GetIField(
              static_cast<VObject*>(obj), f->offset));
          for (char ch : n) out.push_back(static_cast<char16_t>(ch));
          return true;
        }
      } else if (d == "Ljava/lang/Long;") {
        VField* f = object_access::FindInstanceFieldLit(k, "value");
        if (f != nullptr) {
          int64_t v = object_access::GetLField(static_cast<VObject*>(obj), f->offset);
          std::string n = std::to_string(v);
          for (char ch : n) out.push_back(static_cast<char16_t>(ch));
          return true;
        }
      } else if (d == "Ljava/lang/Boolean;") {
        VField* f = object_access::FindInstanceFieldLit(k, "value");
        if (f != nullptr) {
          int32_t v = object_access::GetIField(static_cast<VObject*>(obj), f->offset);
          if (v != 0) out += u"true"; else out += u"false";
          return true;
        }
      }
    }
    // Double/Float/Short/Byte/BigDecimal 等：回落 JSONObject.numberToString(Number)
    // 保持 Java 的非有限值异常、-0 与最短十进制格式语义。
    VClass* jo = state.linker->FindClass("Lorg/json/JSONObject;");
    if (jo == nullptr || !state.linker->InitializeClass(jo, &state)) return false;
    VMethod* m = FindStaticInChain(jo, "numberToString", "Ljava/lang/Number;",
                                   "Ljava/lang/String;");
    if (m == nullptr) return false;
    Value arg{};
    arg.ref = obj;
    Value r{};
    if (!InvokeMethod(state, m, &arg, 1, &r)) return false;
    if (r.ref == nullptr) return false;
    VString* str = static_cast<VString*>(r.ref);
    out.append(reinterpret_cast<const char16_t*>(str->chars()),
               static_cast<size_t>(str->length));
    return true;
  }

  bool AppendStringObject(ObjHeader* obj) {
    VString* str = static_cast<VString*>(obj);
    AppendJsonQuoted(out, str->chars(), static_cast<size_t>(str->length));
    return true;
  }

  bool AppendValue(ObjHeader* obj) {
    if (failed) return false;
    if (obj == nullptr) {
      out += u"null";
      return true;
    }
    if (++depth > 256) {
      failed = true;
      return false;
    }
    bool ok = true;
    if (IsInstanceOfClassChain(obj, "Lorg/json/JSONObject;")) {
      ok = AppendObject(static_cast<VObject*>(obj));
    } else if (IsInstanceOfClassChain(obj, "Lorg/json/JSONArray;")) {
      ok = AppendArray(static_cast<VObject*>(obj));
    } else if ((sentinel_looked_up && null_sentinel != nullptr && obj == null_sentinel) ||
               IsInstanceOfClassChain(obj, "Lorg/json/JSONObject$1;")) {
      out += u"null";
    } else if (IsInstanceOfClassChain(obj, "Ljava/lang/String;")) {
      ok = AppendStringObject(obj);
    } else if (IsInstanceOfClassChain(obj, "Ljava/lang/Boolean;")) {
      VField* f = object_access::FindInstanceFieldLit(obj->klass, "value");
      if (f != nullptr) {
        int32_t v = object_access::GetIField(static_cast<VObject*>(obj), f->offset);
        out += v != 0 ? u"true" : u"false";
      } else {
        Value r{};
        if (!InvokeVirtualByName(state, static_cast<VObject*>(obj), "toString", {},
                                 "Ljava/lang/String;", nullptr, 0, &r) ||
            r.ref == nullptr) {
          ok = false;
        } else {
          ok = AppendStringObject(r.ref);
        }
      }
    } else if (IsInstanceOfClassChain(obj, "Ljava/lang/Number;")) {
      ok = AppendNumber(obj);
    } else {
      Value r{};
      if (!InvokeVirtualByName(state, static_cast<VObject*>(obj), "toString", {},
                               "Ljava/lang/String;", nullptr, 0, &r) ||
          r.ref == nullptr) {
        ok = false;
      } else {
        ok = AppendStringObject(r.ref);
      }
    }
    --depth;
    if (!ok) failed = true;
    return ok;
  }

  bool AppendObject(VObject* self) {
    out.push_back(u'{');
    VField* pairs_f = object_access::FindInstanceFieldLit(self->klass, "nameValuePairs");
    if (pairs_f == nullptr) return false;
    ObjHeader* map_h = object_access::GetRefField(self, pairs_f->offset);
    if (map_h == nullptr) { out.push_back(u'}'); return true; }
    VObject* map = static_cast<VObject*>(map_h);
    VField* head_f = object_access::FindInstanceFieldLit(map->klass, "head");
    if (head_f == nullptr) return false;
    ObjHeader* node_h = object_access::GetRefField(map, head_f->offset);
    bool first = true;
    while (node_h != nullptr) {
      VObject* node = static_cast<VObject*>(node_h);
      VField* key_f = object_access::FindInstanceFieldLit(node->klass, "key");
      VField* val_f = object_access::FindInstanceFieldLit(node->klass, "value");
      VField* after_f = object_access::FindInstanceFieldLit(node->klass, "after");
      if (key_f == nullptr || val_f == nullptr || after_f == nullptr) return false;
      if (!first) out.push_back(u',');
      first = false;
      ObjHeader* key = object_access::GetRefField(node, key_f->offset);
      if (key != nullptr && IsInstanceOfClassChain(key, "Ljava/lang/String;")) {
        ok_append_string(key);
      } else {
        Value r{};
        if (key == nullptr ||
            !InvokeVirtualByName(state, static_cast<VObject*>(key), "toString", {},
                                 "Ljava/lang/String;", nullptr, 0, &r) ||
            r.ref == nullptr) {
          return false;
        }
        ok_append_string(r.ref);
      }
      out.push_back(u':');
      ObjHeader* val = object_access::GetRefField(node, val_f->offset);
      if (!AppendValue(val)) return false;
      node_h = object_access::GetRefField(node, after_f->offset);
    }
    out.push_back(u'}');
    return true;
  }

  void ok_append_string(ObjHeader* obj) {
    VString* s = static_cast<VString*>(obj);
    AppendJsonQuoted(out, s->chars(), static_cast<size_t>(s->length));
  }

  bool AppendArray(VObject* self) {
    out.push_back(u'[');
    VField* values_f = object_access::FindInstanceFieldLit(self->klass, "values");
    if (values_f == nullptr) return false;
    ObjHeader* list_h = object_access::GetRefField(self, values_f->offset);
    if (list_h == nullptr) { out.push_back(u']'); return true; }
    VObject* list = static_cast<VObject*>(list_h);
    VField* elem_f = object_access::FindInstanceFieldLit(list->klass, "elementData");
    VField* size_f = object_access::FindInstanceFieldLit(list->klass, "size");
    if (elem_f == nullptr || size_f == nullptr) return false;
    int32_t size = object_access::GetIField(list, size_f->offset);
    ObjHeader* arr_h = object_access::GetRefField(list, elem_f->offset);
    if (arr_h == nullptr || size <= 0) { out.push_back(u']'); return true; }
    VArray* arr = static_cast<VArray*>(arr_h);
    if (size > arr->length) size = arr->length;
    for (int32_t i = 0; i < size; ++i) {
      if (i > 0) out.push_back(u',');
      uint64_t bits = arr->load_raw(i);
      ObjHeader* elem = reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(bits));
      if (!AppendValue(elem)) return false;
    }
    out.push_back(u']');
    return true;
  }
};

Value JsonToStringImpl(VMState& state, VObject* self, bool* ok) {
  *ok = true;
  if (self == nullptr) return Value{};
  JsonSerializer ser(state);
  if (!ser.EnsureClasses() || !ser.AppendValue(reinterpret_cast<ObjHeader*>(self))) {
    if (state.HasPendingException()) state.ClearException();
    *ok = false;
    return Value{};
  }
  VString* out = state.linker->AllocString(std::u16string_view(ser.out));
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(out);
  return r;
}

Value JsonObjectToString(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  return JsonToStringImpl(state, self, ok);
}

Value JsonArrayToString(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  return JsonToStringImpl(state, self, ok);
}

}  // namespace

bool BindRuntimeJsonIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Lorg/json/JSONTokener;") {
    BindMethod(klass, "nextValue", {}, "Ljava/lang/Object;", JsonTokNextValue);
    BindMethod(klass, "readObject", {}, "Lorg/json/JSONObject;", JsonTokReadObject);
    BindMethod(klass, "readArray", {}, "Lorg/json/JSONArray;", JsonTokReadArray);
    BindMethod(klass, "readLiteral", {}, "Ljava/lang/Object;", JsonTokReadLiteral);
    BindMethod(klass, "nextCleanInternal", {}, "I", JsonTokNextCleanInternal);
    BindMethod(klass, "nextToInternal", {"Ljava/lang/String;"}, "Ljava/lang/String;",
               JsonTokNextToInternal);
    BindMethod(klass, "nextString", {"C"}, "Ljava/lang/String;", JsonTokNextString);
    return true;
  }
  if (desc == "Lorg/json/JSONObject;") {
    BindMethod(klass, "<init>", {}, "V", JsonObjectInit);
    BindMethod(klass, "put", {"Ljava/lang/String;", "Ljava/lang/Object;"},
               "Lorg/json/JSONObject;", JsonObjectPutObject);
    BindMethod(klass, "opt", {"Ljava/lang/String;"}, "Ljava/lang/Object;", JsonObjectOpt);
    BindMethod(klass, "get", {"Ljava/lang/String;"}, "Ljava/lang/Object;", JsonObjectGet);
    BindMethod(klass, "has", {"Ljava/lang/String;"}, "Z", JsonObjectHas);
    BindMethod(klass, "length", {}, "I", JsonObjectLength);
    BindMethod(klass, "toString", {}, "Ljava/lang/String;", JsonObjectToString);
    return true;
  }
  if (desc == "Lorg/json/JSONArray;") {
    BindMethod(klass, "<init>", {}, "V", JsonArrayInit);
    BindMethod(klass, "put", {"Ljava/lang/Object;"}, "Lorg/json/JSONArray;",
               JsonArrayPutObject);
    BindMethod(klass, "length", {}, "I", JsonArrayLength);
    BindMethod(klass, "opt", {"I"}, "Ljava/lang/Object;", JsonArrayOptInt);
    BindMethod(klass, "get", {"I"}, "Ljava/lang/Object;", JsonArrayGetInt);
    BindMethod(klass, "toString", {}, "Ljava/lang/String;", JsonArrayToString);
    return true;
  }
  return false;
}

}  // namespace nestvm::runtime
