// android.content.SharedPreferencesImpl.load() 的 native intrinsic。
// runtime.dex 中 load() 原本是逐行 Java 扫描 + substring + decode + 装箱循环，
// 冷启动时会被多次调用；这里用 C++ 单遍解析 v1/v2 线格式并直接填入 mMap，
// 语义与 SharedPreferencesImpl.load()/VmPrefsStore 保持一致。

#include "core/builtins_runtime_hot.h"
#include "core/builtins_runtime_hot_internal.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/object_access.h"
#include "core/virtual_invoke.h"
#include "core/vm_types.h"

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace nestvm::runtime {
namespace {

using hot_internal::BindMethod;
using hot_internal::HashMapPutRef;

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

inline int HexDigit(uint16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return 0;
}

std::u16string DecodeV2Range(const std::u16string& s, size_t begin, size_t end) {
  bool has_escape = false;
  for (size_t i = begin; i < end; ++i) {
    if (s[i] == u'\\') { has_escape = true; break; }
  }
  if (!has_escape) return s.substr(begin, end - begin);
  std::u16string out;
  out.reserve(end - begin);
  size_t i = begin;
  while (i < end) {
    uint16_t ch = s[i];
    if (ch != u'\\') {
      out.push_back(static_cast<char16_t>(ch));
      ++i;
      continue;
    }
    if (i + 1 < end) {
      uint16_t nxt = s[i + 1];
      if (nxt == u't') out.push_back(u'\t');
      else if (nxt == u'n') out.push_back(u'\n');
      else if (nxt == u'r') out.push_back(u'\r');
      else out.push_back(static_cast<char16_t>(nxt));
      i += 2;
    } else {
      out.push_back(u'\\');
      ++i;
    }
  }
  return out;
}

std::u16string DecodeV1Range(const std::u16string& s, size_t begin, size_t end) {
  size_t count = (end - begin) / 4;
  std::u16string out;
  out.resize(count);
  for (size_t i = 0; i < count; ++i) {
    const uint16_t* p = reinterpret_cast<const uint16_t*>(s.data()) + begin + i * 4;
    out[i] = static_cast<char16_t>((HexDigit(p[0]) << 12) | (HexDigit(p[1]) << 8) |
                                   (HexDigit(p[2]) << 4) | HexDigit(p[3]));
  }
  return out;
}

bool ParseSigned64(const std::u16string& s, int64_t* out) {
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
    uint16_t c = s[i];
    if (c < u'0' || c > u'9') return false;
    uint64_t d = static_cast<uint64_t>(c - u'0');
    if (acc > (limit - d) / 10) return false;
    acc = acc * 10 + d;
  }
  if (neg) {
    *out = (acc == 9223372036854775808ULL) ? INT64_MIN : -static_cast<int64_t>(acc);
  } else {
    *out = static_cast<int64_t>(acc);
  }
  return true;
}

bool ParseInt32(const std::u16string& s, int32_t* out) {
  int64_t v = 0;
  if (!ParseSigned64(s, &v)) return false;
  if (v < INT32_MIN || v > INT32_MAX) return false;
  *out = static_cast<int32_t>(v);
  return true;
}

bool ParseFloat32(const std::u16string& s, float* out) {
  size_t b = 0, e = s.size();
  while (b < e && s[b] <= u' ') ++b;
  while (e > b && s[e - 1] <= u' ') --e;
  if (b >= e) return false;
  std::string ascii;
  ascii.reserve(e - b);
  for (size_t i = b; i < e; ++i) {
    if (s[i] > 0x7f) return false;
    ascii.push_back(static_cast<char>(s[i]));
  }
  errno = 0;
  char* endp = nullptr;
  float v = std::strtof(ascii.c_str(), &endp);
  if (endp == ascii.c_str() || endp == nullptr || *endp != '\0') return false;
  if (errno == ERANGE && !std::isinf(v) && v != 0.0f) return false;
  *out = v;
  return true;
}

ObjHeader* AllocU16(VMState& state, const std::u16string& s) {
  VString* str = state.linker->AllocString(std::u16string_view(s));
  return reinterpret_cast<ObjHeader*>(str);
}

bool BoxValue(VMState& state, const char* cls_desc, const char* ptype, Value arg,
              ObjHeader** out) {
  VClass* kl = state.linker->FindClass(cls_desc);
  if (kl == nullptr || !state.linker->InitializeClass(kl, &state)) return false;
  VMethod* m = FindStaticInChain(kl, "valueOf", ptype, cls_desc);
  if (m == nullptr) return false;
  Value r{};
  if (!InvokeMethod(state, m, &arg, 1, &r)) return false;
  if (r.ref == nullptr) return false;
  *out = r.ref;
  return true;
}

size_t CountSetItems(const std::u16string& raw_val, bool v2) {
  if (raw_val.empty()) return 0;
  size_t count = 0;
  size_t start = 0;
  const size_t len = raw_val.size();
  for (size_t pos = 0; pos <= len; ++pos) {
    if (pos == len || raw_val[pos] == u',') {
      if (pos > start) ++count;
      start = pos + 1;
    } else if (v2 && raw_val[pos] == u'\\') {
      ++pos;
    }
  }
  return count;
}

// 预分配容量的 HashSet：直接取其内部 HashMap 与静态 PRESENT，逐项走
// HashMapPutRef 插入，跳过 HashSet.add 的逐项 guest 虚调用与多次 rehash。
// 大 prefs string-set（数万项）冷装载时这是主要耗时来源。
bool MakeHashSetSized(VMState& state, size_t item_count, ObjHeader** out_set,
                      ObjHeader** out_map, ObjHeader** out_present) {
  VClass* kl = state.linker->FindClass("Ljava/util/HashSet;");
  if (kl == nullptr || !state.linker->InitializeClass(kl, &state)) return false;
  VObject* obj = state.linker->AllocObject(kl);
  if (obj == nullptr) return false;
  size_t want = item_count + item_count / 3 + 8;
  if (want < 4) want = 4;
  if (want > 0x3fffffff) want = 0x3fffffff;
  Value arg{};
  arg.i = static_cast<int32_t>(want);
  Value ignored{};
  if (!InvokeVirtualByName(state, obj, "<init>", {"I"}, "V", &arg, 1, &ignored)) {
    return false;
  }
  VField* map_field = object_access::FindInstanceFieldLit(obj->klass, "map");
  if (map_field == nullptr) return false;
  ObjHeader* map = object_access::GetRefField(obj, map_field->offset);
  VField* present_field = object_access::FindStaticField(kl, "PRESENT");
  ObjHeader* present = nullptr;
  if (present_field != nullptr &&
      present_field->offset <
          static_cast<int32_t>(present_field->declaring->static_storage.size())) {
    present = present_field->declaring->static_storage[present_field->offset].ref;
  }
  if (map == nullptr || present == nullptr) return false;
  *out_set = reinterpret_cast<ObjHeader*>(obj);
  *out_map = map;
  *out_present = present;
  return true;
}

// 解析 type/value 为 Java 对象；解析失败或装箱失败返回 false（调用方忽略该行）。
bool BuildPrefValue(VMState& state, const std::u16string& type, const std::u16string& raw_val,
                    bool v2, ObjHeader** out) {
  if (type == u"s") {
    std::u16string sv = v2 ? DecodeV2Range(raw_val, 0, raw_val.size())
                           : DecodeV1Range(raw_val, 0, raw_val.size());
    *out = AllocU16(state, sv);
    return *out != nullptr;
  }
  if (type == u"i") {
    int32_t v = 0;
    if (!ParseInt32(raw_val, &v)) return false;
    Value a{};
    a.i = v;
    return BoxValue(state, "Ljava/lang/Integer;", "I", a, out);
  }
  if (type == u"l") {
    int64_t v = 0;
    if (!ParseSigned64(raw_val, &v)) return false;
    Value a{};
    a.l = v;
    return BoxValue(state, "Ljava/lang/Long;", "J", a, out);
  }
  if (type == u"f") {
    float v = 0.0f;
    if (!ParseFloat32(raw_val, &v)) return false;
    Value a{};
    a.f = v;
    return BoxValue(state, "Ljava/lang/Float;", "F", a, out);
  }
  if (type == u"b") {
    bool v = raw_val == u"1";
    Value a{};
    a.i = v ? 1 : 0;
    return BoxValue(state, "Ljava/lang/Boolean;", "Z", a, out);
  }
  if (type == u"S") {
    const size_t item_count = CountSetItems(raw_val, v2);
    ObjHeader* set = nullptr;
    ObjHeader* map = nullptr;
    ObjHeader* present = nullptr;
    if (!MakeHashSetSized(state, item_count, &set, &map, &present)) return false;
    if (item_count > 0) {
      if (v2) {
        size_t start = 0;
        size_t vlen = raw_val.size();
        for (size_t pos = 0; pos <= vlen; ++pos) {
          if (pos == vlen || raw_val[pos] == u',') {
            if (pos > start) {
              std::u16string item = DecodeV2Range(raw_val, start, pos);
              ObjHeader* s = AllocU16(state, item);
              if (s == nullptr || !HashMapPutRef(state, map, s, present)) return false;
            }
            start = pos + 1;
          } else if (raw_val[pos] == u'\\') {
            ++pos;
          }
        }
      } else {
        size_t start = 0;
        size_t vlen = raw_val.size();
        while (start <= vlen) {
          size_t comma = raw_val.find(u',', start);
          size_t end = comma == std::u16string::npos ? vlen : comma;
          if (end > start) {
            std::u16string item = DecodeV1Range(raw_val, start, end);
            ObjHeader* s = AllocU16(state, item);
            if (s == nullptr || !HashMapPutRef(state, map, s, present)) return false;
          }
          if (comma == std::u16string::npos) break;
          start = comma + 1;
        }
      }
    }
    *out = set;
    return true;
  }
  return false;
}

bool MapPut(VMState& state, ObjHeader* map, ObjHeader* key, ObjHeader* val) {
  return HashMapPutRef(state, map, key, val);
}

Value PrefsLoad(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  (void)a;
  (void)n;
  *ok = true;
  if (self == nullptr || state.linker == nullptr) return Value{};
  VField* map_field = object_access::FindInstanceFieldLit(self->klass, "mMap");
  VField* name_field = object_access::FindInstanceFieldLit(self->klass, "mName");
  if (map_field == nullptr || name_field == nullptr) return Value{};
  ObjHeader* map_h = nullptr;
  ObjHeader* name_h = nullptr;
  std::memcpy(&map_h, self->field_data() + map_field->offset, sizeof(map_h));
  std::memcpy(&name_h, self->field_data() + name_field->offset, sizeof(name_h));
  if (map_h == nullptr || name_h == nullptr) return Value{};

  VClass* store = state.linker->FindClass("Landroid/content/VmPrefsStore;");
  if (store == nullptr || !state.linker->InitializeClass(store, &state)) {
    state.ClearException();
    return Value{};
  }
  VMethod* read = FindStaticInChain(store, "read", "Ljava/lang/String;",
                                    "Ljava/lang/String;");
  if (read == nullptr) return Value{};
  Value rarg{};
  rarg.ref = name_h;
  Value rraw{};
  if (!InvokeMethod(state, read, &rarg, 1, &rraw)) {
    state.ClearException();
    return Value{};
  }
  if (rraw.ref == nullptr) return Value{};
  const VString* raw_s = static_cast<const VString*>(rraw.ref);
  if (raw_s->length <= 0) return Value{};
  std::u16string raw(reinterpret_cast<const char16_t*>(raw_s->chars()),
                     static_cast<size_t>(raw_s->length));
  const bool v2 = raw.size() >= 3 && raw.compare(0, 3, u"v2\n") == 0;
  size_t nl = raw.find(u'\n');
  if (nl == std::u16string::npos) return Value{};
  size_t line_start = nl + 1;
  const size_t len = raw.size();
  while (line_start < len) {
    size_t line_end = raw.find(u'\n', line_start);
    if (line_end == std::u16string::npos) line_end = len;
    if (line_end > line_start) {
      size_t t1 = raw.find(u'\t', line_start);
      if (t1 != std::u16string::npos && t1 > line_start && t1 < line_end) {
        size_t t2 = raw.find(u'\t', t1 + 1);
        if (t2 != std::u16string::npos && t2 > t1 && t2 < line_end) {
          std::u16string type = raw.substr(line_start, t1 - line_start);
          std::u16string key_enc = raw.substr(t1 + 1, t2 - t1 - 1);
          std::u16string val_enc = raw.substr(t2 + 1, line_end - t2 - 1);
          std::u16string key = v2 ? DecodeV2Range(key_enc, 0, key_enc.size())
                                  : DecodeV1Range(key_enc, 0, key_enc.size());
          ObjHeader* key_obj = AllocU16(state, key);
          ObjHeader* val_obj = nullptr;
          if (key_obj != nullptr &&
              BuildPrefValue(state, type, val_enc, v2, &val_obj) && val_obj != nullptr) {
            if (!MapPut(state, map_h, key_obj, val_obj)) {
              state.ClearException();
            }
          } else if (state.HasPendingException()) {
            state.ClearException();
          }
        }
      }
    }
    if (line_end == len) break;
    line_start = line_end + 1;
  }
  return Value{};
}

}  // namespace

bool BindRuntimePrefsIntrinsics(VClass* klass, const std::string& desc) {
  if (desc != "Landroid/content/SharedPreferencesImpl;") return false;
  BindMethod(klass, "load", {}, "V", PrefsLoad);
  return true;
}

}  // namespace nestvm::runtime
