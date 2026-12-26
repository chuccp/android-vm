// org.json native scanning helpers: keep JSONTokener per-char loops in C++.

#include "framework/intrinsics/framework_app_common.h"
#include <cstdint>

namespace nestvm::runtime {
using namespace object_access;

namespace {
inline Value PackScan(int32_t pos, uint32_t code) {
  Value r{};
  r.l = (static_cast<uint64_t>(static_cast<uint32_t>(pos)) << 32) |
        static_cast<uint64_t>(code);
  return r;
}
inline bool ScanArgStrings(const Value* args, size_t n, const VString** in,
                           const VString** excluded) {
  if (in != nullptr) {
    *in = nullptr;
    if (n < 1 || args[0].ref == nullptr) return false;
    *in = static_cast<const VString*>(args[0].ref);
    if (*in == nullptr) return false;
  }
  if (excluded != nullptr) {
    *excluded = nullptr;
    if (n < 3 || args[2].ref == nullptr) return false;
    *excluded = static_cast<const VString*>(args[2].ref);
    if (*excluded == nullptr) return false;
  }
  return true;
}
}  // namespace

Value VmJsonScanClean(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  const VString* src = nullptr;
  if (!ScanArgStrings(args, n, &src, nullptr)) return PackScan(0, 0xFFFFFFFFu);
  const int32_t len = src->length;
  const uint16_t* chars = src->chars();
  int32_t i = n >= 2 ? args[1].i : 0;
  if (i < 0) i = 0;
  if (i > len) i = len;
  while (i < len) {
    const uint16_t c = chars[i++];
    if (c == u'\t' || c == u' ' || c == u'\n' || c == u'\r') continue;
    if (c == u'/') {
      if (i == len) return PackScan(i, u'/');
      const uint16_t peek = chars[i];
      if (peek == u'*') {
        ++i;
        bool closed = false;
        while (i + 1 < len) {
          if (chars[i] == u'*' && chars[i + 1] == u'/') {
            i += 2;
            closed = true;
            break;
          }
          ++i;
        }
        if (!closed) return PackScan(i, 0xFFFFFFFEu);  // Java throws unterminated comment
        continue;
      }
      if (peek == u'/') {
        ++i;
        while (i < len) {
          const uint16_t eol = chars[i++];
          if (eol == u'\r' || eol == u'\n') break;
        }
        continue;
      }
      return PackScan(i, u'/');
    }
    if (c == u'#') {
      while (i < len) {
        const uint16_t eol = chars[i++];
        if (eol == u'\r' || eol == u'\n') break;
      }
      continue;
    }
    return PackScan(i, c);
  }
  // Matches local variable 'i' value in original nextCleanInternal: after charAt
  // consumption of whitespace/comments the position is in.length().
  return PackScan(i, 0xFFFFFFFFu);
}

int HexVal(uint16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return -1;
}

Value VmJsonScanString(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  const VString* src = nullptr;
  if (!ScanArgStrings(args, n, &src, nullptr)) return PackScan(0, 2u);
  const int32_t len = src->length;
  const uint16_t* chars = src->chars();
  int32_t i = n >= 2 ? args[1].i : 0;
  const uint16_t quote = static_cast<uint16_t>(n >= 3 ? args[2].i : 0);
  if (i < 0) i = 0;
  if (i > len) i = len;
  bool has_escape = false;
  while (i < len) {
    const uint16_t c = chars[i++];
    if (c == quote) return PackScan(i, has_escape ? 1u : 0u);
    if (c != u'\\') continue;
    has_escape = true;
    if (i >= len) return PackScan(len, 2u);  // unterminated escape -> Java error
    const uint16_t e = chars[i++];
    if (e == u'u') {
      if (i + 4 > len) return PackScan(len, 2u);
      for (int k = 0; k < 4; ++k) {
        if (HexVal(chars[i + k]) < 0) return PackScan(i + k, 2u);
      }
      i += 4;
    }
  }
  return PackScan(len, 2u);  // unterminated string -> Java fallback exception
}

Value VmJsonUnescapeString(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 3 || args[0].ref == nullptr) return r;
  const VString* src = static_cast<const VString*>(args[0].ref);
  const int32_t len = src->length;
  const uint16_t* chars = src->chars();
  int32_t i = args[1].i;
  int32_t end = args[2].i;
  if (i < 0) i = 0;
  if (end > len) end = len;
  if (end < i) end = i;
  std::u16string out;
  out.reserve(static_cast<size_t>(end - i));
  while (i < end) {
    const uint16_t c = chars[i++];
    if (c != u'\\') {
      out.push_back(static_cast<char16_t>(c));
      continue;
    }
    if (i >= end) break;
    const uint16_t e = chars[i++];
    switch (e) {
      case u't': out.push_back(u'\t'); break;
      case u'b': out.push_back(u'\b'); break;
      case u'n': out.push_back(u'\n'); break;
      case u'r': out.push_back(u'\r'); break;
      case u'f': out.push_back(u'\f'); break;
      case u'u': {
        if (i + 4 > end) {
          i = end;
          break;
        }
        int v = 0;
        for (int k = 0; k < 4; ++k) v = (v << 4) | (HexVal(chars[i + k]) & 0xF);
        i += 4;
        out.push_back(static_cast<char16_t>(v));
        break;
      }
      default:
        out.push_back(static_cast<char16_t>(e));
        break;
    }
  }
  if (state.linker != nullptr) {
    VString* created = state.linker->AllocString(std::u16string_view(out));
    r.ref = reinterpret_cast<ObjHeader*>(created);
  }
  return r;
}

Value VmJsonScanTo(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  const VString* src = nullptr;
  const VString* excluded = nullptr;
  if (!ScanArgStrings(args, n, &src, &excluded)) return Value{};
  const int32_t len = src->length;
  const uint16_t* chars = src->chars();
  const int32_t ex_len = excluded->length;
  const uint16_t* ex = excluded->chars();
  int32_t i = n >= 2 ? args[1].i : 0;
  if (i < 0) i = 0;
  if (i > len) i = len;
  while (i < len) {
    const uint16_t c = chars[i];
    if (c == u'\r' || c == u'\n') break;
    bool hit = false;
    for (int32_t j = 0; j < ex_len; ++j) {
      if (ex[j] == c) {
        hit = true;
        break;
      }
    }
    if (hit) break;
    ++i;
  }
  Value r{};
  r.i = i;
  return r;
}

}  // namespace nestvm::runtime
