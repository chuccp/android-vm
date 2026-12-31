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


inline bool XmlIsWs(char16_t c) {
  return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r';
}

void XmlSkipWs(const std::u16string& s, size_t& i) {
  while (i < s.size() && XmlIsWs(s[i])) ++i;
}

std::u16string XmlTrim(const std::u16string& s, size_t b, size_t e) {
  while (b < e && XmlIsWs(s[b])) ++b;
  while (e > b && XmlIsWs(s[e - 1])) --e;
  return s.substr(b, e - b);
}

std::u16string XmlDecodeRange(const std::u16string& s, size_t b, size_t e) {
  bool has = false;
  for (size_t i = b; i < e; ++i) {
    if (s[i] == u'&') { has = true; break; }
  }
  if (!has) return s.substr(b, e - b);
  std::u16string out;
  out.reserve(e - b);
  size_t i = b;
  while (i < e) {
    char16_t c = s[i++];
    if (c != u'&') {
      out.push_back(c);
      continue;
    }
    size_t semi = s.find(u';', i);
    if (semi == std::u16string::npos || semi >= e || semi - i > 12) {
      out.push_back(u'&');
      continue;
    }
    std::u16string ent = s.substr(i, semi - i);
    i = semi + 1;
    if (ent == u"amp") out.push_back(u'&');
    else if (ent == u"lt") out.push_back(u'<');
    else if (ent == u"gt") out.push_back(u'>');
    else if (ent == u"quot") out.push_back(u'"');
    else if (ent == u"apos") out.push_back(u'\'');
    else if (!ent.empty() && ent[0] == u'#') {
      bool hex = ent.size() > 1 && (ent[1] == u'x' || ent[1] == u'X');
      uint32_t cp = 0;
      bool oknum = ent.size() > (hex ? 2u : 1u);
      for (size_t k = hex ? 2 : 1; oknum && k < ent.size(); ++k) {
        char16_t d = ent[k];
        int v = -1;
        if (d >= u'0' && d <= u'9') v = d - u'0';
        else if (hex && d >= u'a' && d <= u'f') v = d - u'a' + 10;
        else if (hex && d >= u'A' && d <= u'F') v = d - u'A' + 10;
        if (v < 0) { oknum = false; break; }
        cp = cp * (hex ? 16u : 10u) + static_cast<uint32_t>(v);
        if (cp > 0x10ffff) { oknum = false; break; }
      }
      if (oknum) {
        if (cp <= 0xffff) {
          out.push_back(static_cast<char16_t>(cp));
        } else {
          cp -= 0x10000;
          out.push_back(static_cast<char16_t>(0xd800 + (cp >> 10)));
          out.push_back(static_cast<char16_t>(0xdc00 + (cp & 0x3ff)));
        }
      } else {
        out.push_back(u'&');
        out.append(ent);
        out.push_back(u';');
      }
    } else {
      out.push_back(u'&');
      out.append(ent);
      out.push_back(u';');
    }
  }
  return out;
}

bool XmlGetAttr(const std::u16string& tag, const std::u16string& attr, std::u16string* out) {
  size_t from = 0;
  while (from < tag.size()) {
    size_t at = tag.find(attr, from);
    if (at == std::u16string::npos) return false;
    from = at + attr.size();
    if (at > 0 && !XmlIsWs(tag[at - 1])) continue;
    if (from >= tag.size() || !(XmlIsWs(tag[from]) || tag[from] == u'=')) continue;
    size_t i = from;
    XmlSkipWs(tag, i);
    if (i >= tag.size() || tag[i] != u'=') continue;
    ++i;
    XmlSkipWs(tag, i);
    if (i >= tag.size()) return false;
    char16_t q = tag[i++];
    if (q != u'"' && q != u'\'') continue;
    size_t end = tag.find(q, i);
    if (end == std::u16string::npos) return false;
    *out = XmlDecodeRange(tag, i, end);
    return true;
  }
  return false;
}

std::u16string XmlTagName(const std::u16string& tag) {
  size_t i = 0;
  XmlSkipWs(tag, i);
  size_t start = i;
  while (i < tag.size() && !XmlIsWs(tag[i]) && tag[i] != u'/') ++i;
  return tag.substr(start, i - start);
}

size_t XmlFindClose(const std::u16string& raw, size_t from, const std::u16string& name) {
  size_t i = from;
  while (true) {
    size_t lt = raw.find(u'<', i);
    if (lt == std::u16string::npos) return std::u16string::npos;
    size_t p = lt + 1;
    XmlSkipWs(raw, p);
    if (p < raw.size() && raw[p] == u'/') {
      ++p;
      XmlSkipWs(raw, p);
      if (raw.compare(p, name.size(), name) == 0) {
        size_t q = p + name.size();
        XmlSkipWs(raw, q);
        if (q < raw.size() && raw[q] == u'>') return lt;
      }
    }
    i = lt + 1;
  }
}

ObjHeader* PrefStringValue(VMState& state, const std::u16string& v) {
  return AllocU16(state, v);
}

ObjHeader* PrefIntValue(VMState& state, const std::u16string& text) {
  int32_t v = 0;
  if (!ParseInt32(XmlTrim(text, 0, text.size()), &v)) return nullptr;
  Value a{};
  a.i = v;
  ObjHeader* out = nullptr;
  return BoxValue(state, "Ljava/lang/Integer;", "I", a, &out) ? out : nullptr;
}

ObjHeader* PrefLongValue(VMState& state, const std::u16string& text) {
  int64_t v = 0;
  if (!ParseSigned64(XmlTrim(text, 0, text.size()), &v)) return nullptr;
  Value a{};
  a.l = v;
  ObjHeader* out = nullptr;
  return BoxValue(state, "Ljava/lang/Long;", "J", a, &out) ? out : nullptr;
}

ObjHeader* PrefFloatValue(VMState& state, const std::u16string& text) {
  float v = 0.0f;
  if (!ParseFloat32(XmlTrim(text, 0, text.size()), &v)) return nullptr;
  Value a{};
  a.f = v;
  ObjHeader* out = nullptr;
  return BoxValue(state, "Ljava/lang/Float;", "F", a, &out) ? out : nullptr;
}

ObjHeader* PrefBoolValue(VMState& state, const std::u16string& text) {
  std::u16string t = XmlTrim(text, 0, text.size());
  bool v = (t == u"true" || t == u"1");
  Value a{};
  a.i = v ? 1 : 0;
  ObjHeader* out = nullptr;
  return BoxValue(state, "Ljava/lang/Boolean;", "Z", a, &out) ? out : nullptr;
}

void PutPrefEntry(VMState& state, ObjHeader* map_h, const std::u16string& key,
                  ObjHeader* val) {
  if (val == nullptr) return;
  ObjHeader* key_obj = AllocU16(state, key);
  if (key_obj == nullptr) return;
  if (!MapPut(state, map_h, key_obj, val) && state.HasPendingException()) {
    state.ClearException();
  }
}

// 解析标准 Android SharedPreferences XML（<map> 子节点：string/int/long/float/
// boolean/set/null；兼容属性值形态与文本内容形态）。
void ParseXmlPrefs(VMState& state, const std::u16string& raw, ObjHeader* map_h) {
  size_t pos = 0;
  size_t len = raw.size();
  if (len > 0 && raw[0] == 0xfeff) pos = 1;
  size_t map_lt = raw.find(u"<map", pos);
  if (map_lt == std::u16string::npos) return;
  size_t map_gt = raw.find(u'>', map_lt);
  if (map_gt == std::u16string::npos) return;
  std::u16string map_tag = raw.substr(map_lt + 1, map_gt - map_lt - 1);
  size_t map_tail = map_tag.find_last_not_of(u" \t\r\n");
  if (map_tail != std::u16string::npos && map_tag[map_tail] == u'/') return;
  pos = map_gt + 1;
  while (pos < len) {
    size_t lt = raw.find(u'<', pos);
    if (lt == std::u16string::npos) break;
    // 跳过注释/处理指令/DOCTYPE
    if (lt + 1 < len && (raw[lt + 1] == u'!' || raw[lt + 1] == u'?')) {
      size_t end = raw.find(u'>', lt + 1);
      if (end == std::u16string::npos) break;
      pos = end + 1;
      continue;
    }
    size_t gt = raw.find(u'>', lt + 1);
    if (gt == std::u16string::npos) break;
    std::u16string tag = raw.substr(lt + 1, gt - lt - 1);
    pos = gt + 1;
    size_t b = 0;
    XmlSkipWs(tag, b);
    size_t e = tag.size();
    while (e > b && XmlIsWs(tag[e - 1])) --e;
    if (b >= e || tag[b] == u'/') continue;
    bool self_close = tag[e - 1] == u'/';
    if (self_close) {
      --e;
      while (e > b && XmlIsWs(tag[e - 1])) --e;
    }
    std::u16string body = tag.substr(b, e - b);
    std::u16string name = XmlTagName(body);
    if (name == u"map") continue;
    std::u16string key;
    if (!XmlGetAttr(body, u"name", &key)) continue;
    if (name == u"null") continue;
    if (name == u"set") {
      size_t inner_begin = pos;
      size_t inner_end = pos;
      if (!self_close) {
        inner_end = XmlFindClose(raw, pos, u"set");
        if (inner_end == std::u16string::npos) break;
        size_t close_gt = raw.find(u'>', inner_end);
        pos = (close_gt == std::u16string::npos) ? len : close_gt + 1;
      }
      size_t count = 0;
      size_t scan = inner_begin;
      while (scan < inner_end) {
        size_t s_lt = raw.find(u"<string", scan);
        if (s_lt == std::u16string::npos || s_lt >= inner_end) break;
        ++count;
        scan = s_lt + 7;
      }
      ObjHeader* set = nullptr;
      ObjHeader* set_map = nullptr;
      ObjHeader* present = nullptr;
      if (!MakeHashSetSized(state, count, &set, &set_map, &present)) return;
      size_t from = inner_begin;
      while (from < inner_end) {
        size_t a = raw.find(u"<string", from);
        if (a == std::u16string::npos || a >= inner_end) break;
        size_t ab = raw.find(u'>', a + 7);
        if (ab == std::u16string::npos || ab >= inner_end) break;
        std::u16string stag = raw.substr(a + 1, ab - a - 1);
        size_t se = stag.size();
        while (se > 0 && XmlIsWs(stag[se - 1])) --se;
        bool sself = se > 0 && stag[se - 1] == u'/';
        std::u16string item;
        if (sself) {
          from = ab + 1;
        } else {
          size_t ce = XmlFindClose(raw, ab + 1, u"string");
          if (ce == std::u16string::npos || ce > inner_end) break;
          item = XmlDecodeRange(raw, ab + 1, ce);
          size_t cgt = raw.find(u'>', ce);
          from = (cgt == std::u16string::npos) ? inner_end : cgt + 1;
        }
        ObjHeader* is = AllocU16(state, item);
        if (is != nullptr && !HashMapPutRef(state, set_map, is, present)) {
          if (state.HasPendingException()) state.ClearException();
        }
      }
      PutPrefEntry(state, map_h, key, set);
      continue;
    }
    if (name != u"string" && name != u"int" && name != u"long" &&
        name != u"float" && name != u"boolean") {
      continue;
    }
    std::u16string text;
    if (name == u"string") {
      if (!self_close) {
        size_t close = XmlFindClose(raw, pos, u"string");
        if (close == std::u16string::npos) break;
        text = XmlDecodeRange(raw, pos, close);
        size_t cgt = raw.find(u'>', close);
        pos = (cgt == std::u16string::npos) ? len : cgt + 1;
      }
    } else {
      if (!XmlGetAttr(body, u"value", &text)) {
        if (self_close) continue;
        size_t close = XmlFindClose(raw, pos, name);
        if (close == std::u16string::npos) break;
        text = XmlDecodeRange(raw, pos, close);
        size_t cgt = raw.find(u'>', close);
        pos = (cgt == std::u16string::npos) ? len : cgt + 1;
      }
    }
    ObjHeader* val = nullptr;
    if (name == u"string") val = PrefStringValue(state, text);
    else if (name == u"int") val = PrefIntValue(state, text);
    else if (name == u"long") val = PrefLongValue(state, text);
    else if (name == u"float") val = PrefFloatValue(state, text);
    else if (name == u"boolean") val = PrefBoolValue(state, text);
    PutPrefEntry(state, map_h, key, val);
  }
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
  if (raw.find(u"<map") != std::u16string::npos ||
      raw.find(u"<?xml") != std::u16string::npos) {
    ParseXmlPrefs(state, raw, map_h);
    return Value{};
  }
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
