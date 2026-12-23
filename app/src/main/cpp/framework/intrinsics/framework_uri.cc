// Uri and Uri.Builder value semantics.

#include "framework/intrinsics/framework_app_common.h"

namespace nestvm::runtime {
using namespace object_access;

// ---- android.content.Intent：lib 归位（§31.7 B 档 POJO→lib），内建面已删 ----

// ---- android.net.Uri ----

Value UriParse(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VClass* uri = state.linker->FindClass("Landroid/net/Uri;");
  if (uri == nullptr || n < 1) return r;
  VObject* u = state.linker->AllocObject(uri);
  if (u == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Uri.parse alloc failed");
    *ok = false;
    return r;
  }
  VField* f = FindInstanceField(uri, "mUriString");
  if (f != nullptr) SetRefField(u, f->offset, args[0].ref);
  r.ref = u;
  return r;
}

Value UriToString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mUriString");
  if (f != nullptr) {
    ObjHeader* s = GetRefField(self, f->offset);
    if (s != nullptr) {
      r.ref = s;
      return r;
    }
  }
  r.ref = state.linker->AllocString(u"");
  return r;
}

// =====================================================================
// android.net.Uri 查询面（§31.7 判定：数据面 = mUriString 留 builtin；
// 查询面逐方法 intrinsic，RFC 2396 解析口径 = AOSP StringUri 语义）。
// 纯函数解析 mUriString（无缓存字段）；解码 = '%'-escape UTF-8（AOSP
// Uri.decode：非法八位组以 U+FFFD 代入；'+' 不转空格）；编码 = 百分号
// 转义非白名单字符（alphanumerics + "_-!.~'()*" + allow，AOSP Uri.encode）。
// =====================================================================

std::u16string UriSelfString(VObject* uri) {
  if (uri == nullptr) return std::u16string();
  VField* f = FindInstanceField(uri->klass, "mUriString");
  VString* s = f != nullptr ? reinterpret_cast<VString*>(GetRefField(uri, f->offset)) : nullptr;
  if (s == nullptr) return std::u16string();
  return std::u16string(reinterpret_cast<const char16_t*>(s->chars()),
                        static_cast<size_t>(s->length));
}

// String 参数直读（VString 布局；与 UriSelfString 分立——非 Uri 对象无字段）。
std::u16string ArgU16(const Value& v) {
  if (v.ref == nullptr) return std::u16string();
  VString* s = reinterpret_cast<VString*>(const_cast<ObjHeader*>(v.ref));
  return std::u16string(reinterpret_cast<const char16_t*>(s->chars()),
                        static_cast<size_t>(s->length));
}

// MUTF-8 编码（VString::ToModifiedUtf8 同口径：逐 UTF-16 code unit）。
std::string U16ToMutf8(const std::u16string& s) {
  std::string out;
  out.reserve(s.size());
  for (char16_t c : s) {
    if (c != 0 && c < 0x80) {
      out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (c >> 6)));
      out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xE0 | (c >> 12)));
      out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
  }
  return out;
}

// AOSP StringUri 拆解：scheme = 首个 ':'（其前无 '/'、'?'、'#'）；
// fragment = '#' 后；opaque = 有 scheme 且 ssp 不以 '/' 起；
// hierarchical：'//' 后至 '/','?','#' 为 authority，'?' 前为 path。
void ParseUriString(const std::u16string& u, UriParts* p) {
  size_t scheme_sep = std::u16string::npos;
  for (size_t i = 0; i < u.size(); i++) {
    char16_t c = u[i];
    if (c == u':') {
      scheme_sep = i;
      break;
    }
    if (c == u'/' || c == u'?' || c == u'#') break;
  }
  size_t main_begin = 0;
  if (scheme_sep != std::u16string::npos) {
    p->has_scheme = true;
    p->scheme = u.substr(0, scheme_sep);
    main_begin = scheme_sep + 1;
  }
  size_t hash = u.find(u'#', main_begin);
  std::u16string main =
      hash == std::u16string::npos ? u.substr(main_begin) : u.substr(main_begin, hash - main_begin);
  if (hash != std::u16string::npos) {
    p->has_fragment = true;
    p->fragment = u.substr(hash + 1);
  }
  p->ssp_raw = main;
  p->hierarchical = !p->has_scheme || (!main.empty() && main[0] == u'/');
  if (!p->hierarchical) return;
  size_t pos = 0;
  if (main.size() >= 2 && main[0] == u'/' && main[1] == u'/') {
    size_t auth_end = 2;
    while (auth_end < main.size() && main[auth_end] != u'/' && main[auth_end] != u'?' &&
           main[auth_end] != u'#') {
      auth_end++;
    }
    p->has_authority = true;
    p->authority_raw = main.substr(2, auth_end - 2);
    pos = auth_end;
  }
  std::u16string rest = main.substr(pos);
  size_t qmark = rest.find(u'?');
  p->has_path = true;
  p->path_raw = qmark == std::u16string::npos ? rest : rest.substr(0, qmark);
  if (qmark != std::u16string::npos) {
    p->has_query = true;
    p->query_raw = rest.substr(qmark + 1);
  }
}

void CpToUtf8(uint32_t cp, std::string* out) {
  if (cp < 0x80) {
    out->push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

// 严格 UTF-8 步进；非法序列返回 false（调用方以 U+FFFD 代入并前进 1 字节）。
bool Utf8Next(const std::string& in, size_t* i, uint32_t* cp) {
  const unsigned char c = static_cast<unsigned char>(in[*i]);
  size_t len = 1;
  uint32_t acc = 0;
  if (c < 0x80) {
    acc = c;
  } else if ((c & 0xE0) == 0xC0) {
    acc = c & 0x1F;
    len = 2;
  } else if ((c & 0xF0) == 0xE0) {
    acc = c & 0x0F;
    len = 3;
  } else if ((c & 0xF8) == 0xF0) {
    acc = c & 0x07;
    len = 4;
  } else {
    return false;
  }
  if (*i + len > in.size()) return false;
  for (size_t k = 1; k < len; k++) {
    const unsigned char cc = static_cast<unsigned char>(in[*i + k]);
    if ((cc & 0xC0) != 0x80) return false;
    acc = (acc << 6) | (cc & 0x3Fu);
  }
  if (len > 1 && acc < (len == 2 ? 0x80u : len == 3 ? 0x800u : 0x10000u)) return false;
  if (acc >= 0xD800 && acc <= 0xDFFF) return false;
  if (acc > 0x10FFFF) return false;
  *cp = acc;
  *i += len;
  return true;
}

int HexVal(char16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return -1;
}

// AOSP Uri.decode 口径：'%'-escape 八位组按 UTF-8 汇聚解码，非法八位组/序列
// 以 U+FFFD 代入；截断 '%' 与非 hex 转义按字面保留。
std::u16string PercentDecode(const std::u16string& s) {
  std::u16string out;
  std::string run;  // 待解码 %XX 字节串
  auto flush = [&]() {
    size_t i = 0;
    while (i < run.size()) {
      uint32_t cp = 0;
      if (!Utf8Next(run, &i, &cp)) {
        out.push_back(0xFFFD);
        i += 1;
      } else if (cp < 0x10000) {
        out.push_back(static_cast<char16_t>(cp));
      } else {
        cp -= 0x10000;
        out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
        out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
      }
    }
    run.clear();
  };
  for (size_t i = 0; i < s.size(); i++) {
    char16_t c = s[i];
    if (c == u'%' && i + 2 < s.size()) {
      int hi = HexVal(s[i + 1]);
      int lo = HexVal(s[i + 2]);
      if (hi >= 0 && lo >= 0) {
        run.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    flush();
    out.push_back(c);
  }
  flush();
  return out;
}

// AOSP Uri.encode 口径：白名单（alphanumerics + "_-!.~'()*" + allow）原样，
// 其余按 UTF-8 八位组 %XX（大写 hex）。
std::u16string PercentEncode(const std::u16string& s, const std::u16string* allow) {
  static const char* kHex = "0123456789ABCDEF";
  std::u16string out;
  auto allowed = [&](char16_t c) {
    if ((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9')) return true;
    static const char16_t kSpecial[] = u"_-!.~'()*";
    for (const char16_t* p = kSpecial; *p; p++)
      if (*p == c) return true;
    if (allow != nullptr && allow->find(c) != std::u16string::npos) return true;
    return false;
  };
  for (size_t i = 0; i < s.size(); i++) {
    uint32_t cp = s[i];
    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 &&
        s[i + 1] <= 0xDFFF) {
      cp = 0x10000 + ((cp - 0xD800) << 10) + (s[i + 1] - 0xDC00);
      i++;
    }
    if (cp < 0x80 && allowed(static_cast<char16_t>(cp))) {
      out.push_back(static_cast<char16_t>(cp));
      continue;
    }
    std::string bytes;
    CpToUtf8(cp, &bytes);
    for (unsigned char b : bytes) {
      out.push_back(u'%');
      out.push_back(static_cast<char16_t>(kHex[b >> 4]));
      out.push_back(static_cast<char16_t>(kHex[b & 0xF]));
    }
  }
  return out;
}

Value UriMakeStr(VMState& state, const std::u16string& s) {
  Value r{};
  r.ref = state.linker->AllocString(s);
  return r;
}

Value UriMakeMaybeStr(VMState& state, bool present, const std::u16string& s) {
  if (!present) return Value{};  // null（AOSP：缺分量返回 null）
  return UriMakeStr(state, s);
}

VObject* UriAlloc(VMState& state, const std::u16string& s) {
  VClass* uri = state.linker->FindClass("Landroid/net/Uri;");
  if (uri == nullptr) return nullptr;
  VObject* u = state.linker->AllocObject(uri);
  if (u == nullptr) return nullptr;
  VField* f = FindInstanceField(uri, "mUriString");
  if (f != nullptr) SetRefField(u, f->offset, reinterpret_cast<ObjHeader*>(state.linker->AllocString(s)));
  return u;
}

Value UriGetScheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_scheme, p.scheme);
}

Value UriGetSchemeSpecificPart(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeStr(state, PercentDecode(p.ssp_raw));
}

Value UriGetAuthority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_authority, PercentDecode(p.authority_raw));
}

Value UriGetEncodedAuthority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_authority, p.authority_raw);
}

Value UriGetPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_path, PercentDecode(p.path_raw));
}

Value UriGetEncodedPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_path, p.path_raw);
}

Value UriGetQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_query, PercentDecode(p.query_raw));
}

Value UriGetEncodedQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_query, p.query_raw);
}

Value UriGetFragment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_fragment, PercentDecode(p.fragment));
}

Value UriGetEncodedFragment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  return UriMakeMaybeStr(state, p.has_fragment, p.fragment);
}

Value UriIsHierarchical(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  Value r{};
  r.i = p.hierarchical ? 1 : 0;
  return r;
}

Value UriIsOpaque(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  Value r{};
  r.i = p.hierarchical ? 0 : 1;
  return r;
}

Value UriIsAbsolute(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  Value r{};
  r.i = p.has_scheme ? 1 : 0;
  return r;
}

Value UriIsRelative(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  Value r{};
  r.i = p.has_scheme ? 0 : 1;
  return r;
}

// authority 拆解（AOSP AbstractHierarchicalUri）：末 '@' 前 = userInfo；
// 括号外末 ':' 后纯数字 = port；host = 余下（decode；IPv6 括号保留）。
namespace {
void SplitAuthority(const std::u16string& auth, std::u16string* user_info, bool* has_user,
                    std::u16string* host, bool* has_host, int32_t* port) {
  *has_user = false;
  *has_host = false;
  *port = -1;
  std::u16string hostport = auth;
  size_t at = auth.rfind(u'@');
  if (at != std::u16string::npos) {
    *has_user = true;
    *user_info = auth.substr(0, at);
    hostport = auth.substr(at + 1);
  }
  if (hostport.empty()) return;
  size_t port_sep = std::u16string::npos;
  size_t bracket = hostport.find(u'[');
  if (bracket != std::u16string::npos) {
    size_t close = hostport.find(u']', bracket);
    if (close != std::u16string::npos) port_sep = hostport.find(u':', close);
  } else {
    port_sep = hostport.rfind(u':');
  }
  std::u16string host_part =
      port_sep == std::u16string::npos ? hostport : hostport.substr(0, port_sep);
  if (port_sep != std::u16string::npos) {
    std::u16string port_part = hostport.substr(port_sep + 1);
    if (!port_part.empty()) {
      bool digits = true;
      for (char16_t c : port_part)
        if (c < u'0' || c > u'9') digits = false;
      if (digits) {
        int64_t v = 0;
        for (char16_t c : port_part) v = v * 10 + (c - u'0');
        *port = v > 0x7FFFFFFF ? -1 : static_cast<int32_t>(v);
      }
    }
  }
  if (host_part.empty()) return;
  *has_host = true;
  *host = host_part;
}

}  // namespace
Value UriGetUserInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  if (!p.has_authority) return Value{};
  std::u16string user, host;
  bool has_user = false, has_host = false;
  int32_t port = -1;
  SplitAuthority(p.authority_raw, &user, &has_user, &host, &has_host, &port);
  return UriMakeMaybeStr(state, has_user, PercentDecode(user));
}

Value UriGetHost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  if (!p.has_authority) return Value{};
  std::u16string user, host;
  bool has_user = false, has_host = false;
  int32_t port = -1;
  SplitAuthority(p.authority_raw, &user, &has_user, &host, &has_host, &port);
  return UriMakeMaybeStr(state, has_host, PercentDecode(host));
}

Value UriGetPort(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  int32_t port = -1;
  if (p.has_authority) {
    std::u16string user, host;
    bool has_user = false, has_host = false;
    SplitAuthority(p.authority_raw, &user, &has_user, &host, &has_host, &port);
  }
  Value r{};
  r.i = port;
  return r;
}

// getPathSegments：解码路径按 '/' 切分、空段省略（AOSP PathPart.splitSegments）。
Value UriGetPathSegments(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  bool tok = true;
  VObject* list = NewLibObject(state, "Ljava/util/ArrayList;", {}, nullptr, 0, &tok);
  if (!tok || list == nullptr) {
    *ok = false;
    return Value{};
  }
  if (p.has_path) {
    std::u16string path = PercentDecode(p.path_raw);
    size_t start = 0;
    while (start < path.size()) {
      size_t slash = path.find(u'/', start);
      size_t end = slash == std::u16string::npos ? path.size() : slash;
      if (start < end) {
        Value seg = UriMakeStr(state, path.substr(start, end - start));
        Value ignored{};
        if (!CallVirtual(state, list, "add", {"Ljava/lang/Object;"}, "Z", &seg, 1, &ignored)) {
          *ok = false;
          return Value{};
        }
      }
      if (slash == std::u16string::npos) break;
      start = slash + 1;
    }
  }
  r.ref = list;
  return r;
}

Value UriGetLastPathSegment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  if (!p.has_path) return Value{};
  std::u16string path = PercentDecode(p.path_raw);
  size_t end = path.size();
  while (end > 0 && path[end - 1] == u'/') end--;  // 尾 '/' 不成段
  if (end == 0) return Value{};
  size_t slash = path.rfind(u'/', end - 1);
  size_t begin = slash == std::u16string::npos ? 0 : slash + 1;
  if (begin >= end) return Value{};
  return UriMakeStr(state, path.substr(begin, end - begin));
}

// opaque 校验（AOSP getQueryParameter 家族：opaque 抛 UnsupportedOperationException）
namespace {
bool UriRequireHierarchical(VMState& state, const UriParts& p, bool* ok) {
  if (p.hierarchical) return true;
  state.ThrowNew("Ljava/lang/UnsupportedOperationException;", "This isn't a hierarchical URI.");
  *ok = false;
  return false;
}

// AOSP AbstractHierarchicalUri.getQueryParameter：encoded key 对 raw query
// 逐段 '&'/'=' 匹配（大小写敏感），命中返回解码值（无 '=' = 空串）。
}  // namespace
Value UriGetQueryParameter(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  if (!UriRequireHierarchical(state, p, ok)) return Value{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "key");
    *ok = false;
    return Value{};
  }
  std::u16string key = ArgU16(args[0]);
  std::u16string encoded_key = PercentEncode(key, nullptr);
  const std::u16string& query = p.query_raw;
  if (!p.has_query) return Value{};
  size_t length = query.size();
  size_t start = 0;
  do {
    size_t next_amp = query.find(u'&', start);
    size_t end = next_amp == std::u16string::npos ? length : next_amp;
    size_t sep = query.find(u'=', start);
    if (sep == std::u16string::npos || sep > end) sep = end;
    if (sep - start == encoded_key.size() &&
        query.compare(start, encoded_key.size(), encoded_key) == 0) {
      if (sep == end) return UriMakeStr(state, std::u16string());
      return UriMakeStr(state, PercentDecode(query.substr(sep + 1, end - sep - 1)));
    }
    start = end + 1;
  } while (start < length);
  return Value{};
}

// getQueryParameters(key)：全出现序解码值表（无 '=' = 空串）。
Value UriGetQueryParameters(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  if (!UriRequireHierarchical(state, p, ok)) return Value{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "key");
    *ok = false;
    return Value{};
  }
  Value r{};
  bool tok = true;
  VObject* list = NewLibObject(state, "Ljava/util/ArrayList;", {}, nullptr, 0, &tok);
  if (!tok || list == nullptr) {
    *ok = false;
    return Value{};
  }
  std::u16string key = ArgU16(args[0]);
  std::u16string encoded_key = PercentEncode(key, nullptr);
  const std::u16string& query = p.query_raw;
  if (p.has_query) {
    size_t length = query.size();
    size_t start = 0;
    while (start < length) {
      size_t next_amp = query.find(u'&', start);
      size_t end = next_amp == std::u16string::npos ? length : next_amp;
      size_t sep = query.find(u'=', start);
      if (sep == std::u16string::npos || sep > end) sep = end;
      if (sep - start == encoded_key.size() &&
          query.compare(start, encoded_key.size(), encoded_key) == 0) {
        Value v = sep == end ? UriMakeStr(state, std::u16string())
                             : UriMakeStr(state, PercentDecode(query.substr(sep + 1, end - sep - 1)));
        Value ignored{};
        if (!CallVirtual(state, list, "add", {"Ljava/lang/Object;"}, "Z", &v, 1, &ignored)) {
          *ok = false;
          return Value{};
        }
      }
      start = end + 1;
    }
  }
  r.ref = list;
  return r;
}

// getQueryParameterNames：出现序去重解码键集（AOSP LinkedHashSet 语义）。
Value UriGetQueryParameterNames(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  UriParts p;
  ParseUriString(UriSelfString(self), &p);
  if (!UriRequireHierarchical(state, p, ok)) return Value{};
  Value r{};
  bool tok = true;
  VObject* set = NewLibObject(state, "Ljava/util/LinkedHashSet;", {}, nullptr, 0, &tok);
  if (!tok || set == nullptr) {
    *ok = false;
    return Value{};
  }
  const std::u16string& query = p.query_raw;
  if (p.has_query) {
    size_t length = query.size();
    size_t start = 0;
    while (start < length) {
      size_t next_amp = query.find(u'&', start);
      size_t end = next_amp == std::u16string::npos ? length : next_amp;
      size_t sep = query.find(u'=', start);
      if (sep == std::u16string::npos || sep > end) sep = end;
      Value name = UriMakeStr(state, PercentDecode(query.substr(start, sep - start)));
      Value ignored{};
      if (!CallVirtual(state, set, "add", {"Ljava/lang/Object;"}, "Z", &name, 1, &ignored)) {
        *ok = false;
        return Value{};
      }
      start = end + 1;
    }
  }
  r.ref = set;
  return r;
}

// equals：AOSP Uri.equals——uri 字符串相等即等（toString 口径）。
Value UriEquals(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)n;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  VObject* other = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  bool is_uri = false;
  for (VClass* k = other->klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == "Landroid/net/Uri;") {
      is_uri = true;
      break;
    }
  }
  if (!is_uri) return r;
  r.i = UriSelfString(self) == UriSelfString(other) ? 1 : 0;
  return r;
}

// hashCode：AOSP String.hashCode 同法（31 进制滚动）。
Value UriHashCode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  std::u16string s = UriSelfString(self);
  int32_t h = 0;
  for (char16_t c : s) h = 31 * h + c;
  Value r{};
  r.i = h;
  return r;
}

// normalizeScheme：scheme 小写（ASCII）重构；无 scheme 原样返回（AOSP）。
Value UriNormalizeScheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  UriParts p;
  std::u16string raw = UriSelfString(self);
  ParseUriString(raw, &p);
  if (!p.has_scheme) {
    r.ref = self;
    return r;
  }
  std::u16string scheme = p.scheme;
  for (char16_t& c : scheme)
    if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c - u'A' + u'a');
  std::u16string rebuilt = scheme + u":" + p.ssp_raw;
  if (p.has_fragment) rebuilt += u"#" + p.fragment;
  VObject* u = UriAlloc(state, rebuilt);
  if (u == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "normalizeScheme alloc failed");
    *ok = false;
    return Value{};
  }
  r.ref = u;
  return r;
}

// ---- 静态面 ----

Value UriDecode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  return UriMakeStr(state, PercentDecode(ArgU16(args[0])));
}

Value UriEncode1(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  return UriMakeStr(state, PercentEncode(ArgU16(args[0]), nullptr));
}

Value UriEncode2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  std::u16string allow;
  if (n >= 2 && args[1].ref != nullptr) {
    allow = ArgU16(args[1]);
  }
  return UriMakeStr(state, PercentEncode(
                              ArgU16(args[0]),
                              n >= 2 ? &allow : nullptr));
}

// fromParts(scheme, ssp, fragment)：AOSP——scheme/ssp 非空（NPE），拼串解析。
Value UriFromParts(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "scheme and ssp");
    *ok = false;
    return r;
  }
  std::u16string s = ArgU16(args[0]);
  s += u":";
  s += ArgU16(args[1]);
  if (n >= 3 && args[2].ref != nullptr) {
    s += u"#";
    s += ArgU16(args[2]);
  }
  VObject* u = UriAlloc(state, s);
  if (u == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "fromParts alloc failed");
    *ok = false;
    return r;
  }
  r.ref = u;
  return r;
}

// withAppendedPath(base, segment)：AOSP Builder.appendPath 口径——段经
// Uri.encode 后拼接（base + "/" + encode(segment)）。
Value UriWithAppendedPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "baseUri");
    *ok = false;
    return r;
  }
  std::u16string s =
      UriSelfString(reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref)));
  s += u"/";
  if (args[1].ref != nullptr) {
    s += PercentEncode(ArgU16(args[1]), nullptr);
  }
  VObject* u = UriAlloc(state, s);
  if (u == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "withAppendedPath alloc failed");
    *ok = false;
    return r;
  }
  r.ref = u;
  return r;
}

// ---- android.os.Bundle：已按 §31.7 B 档 POJO→lib 归位（runtime-libs
// android/os/Bundle.java 随 runtime.dex 打包；内存 HashMap 数据载体）。----

}  // namespace nestvm::runtime
