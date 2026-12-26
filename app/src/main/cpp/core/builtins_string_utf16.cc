// java.lang.StringUTF16 / StringLatin1 等运行库字符串热路径 intrinsic。
// runtime-lib 的 vendored JDK 字符串实现是逐字符 Java 循环；在 VM 解释执行下
// putChar/getChar/putCharsSB/newString 等逐字符调用占据启动/JSON/日志的大量
// CPU。这里按 StringUTF16.java 的字节布局（UTF-16LE 字节对）做等价 native 实现。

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
using hot_internal::CachedByteArrayClass;
using hot_internal::ThrowNpe;

inline VArray* AsArray(const Value& v) {
  return v.ref != nullptr ? reinterpret_cast<VArray*>(v.ref) : nullptr;
}

inline int32_t ByteChars(const VArray* a) {
  return a != nullptr ? (a->length >> 1) : 0;
}

inline uint16_t LoadU16(const VArray* a, int32_t idx) {
  const uint8_t* p = a->data() + static_cast<size_t>(idx) * 2;
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline void StoreU16(VArray* a, int32_t idx, uint16_t c) {
  uint8_t* p = a->data() + static_cast<size_t>(idx) * 2;
  p[0] = static_cast<uint8_t>(c & 0xFF);
  p[1] = static_cast<uint8_t>(c >> 8);
}

inline bool CheckByteIndex(VMState& state, const VArray* a, int64_t idx, bool* ok) {
  if (a == nullptr) {
    ThrowNpe(state, "StringUTF16 array is null");
    *ok = false;
    return false;
  }
  if (idx < 0 || idx >= ByteChars(a)) {
    state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;",
                   "index=" + std::to_string(idx) + ",length=" + std::to_string(ByteChars(a)));
    *ok = false;
    return false;
  }
  return true;
}

inline bool CheckBounds(VMState& state, int64_t begin, int64_t end, int64_t len, bool* ok) {
  if (begin < 0 || end < begin || end > len) {
    state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;",
                   "begin " + std::to_string(begin) + ", end " + std::to_string(end) +
                       ", length " + std::to_string(len));
    *ok = false;
    return false;
  }
  return true;
}

inline int32_t Utf16Len(const VArray* a) { return a != nullptr ? (a->length >> 1) : 0; }

inline VArray* NewByteArray(VMState& state, int32_t len) {
  VClass* bc = CachedByteArrayClass(state);
  if (bc == nullptr || state.linker == nullptr || len < 0) return nullptr;
  return state.linker->AllocArray(bc, len);
}

inline VArray* NewCharArray(VMState& state, int32_t len) {
  if (state.linker == nullptr || len < 0) return nullptr;
  static thread_local ClassLinker* cached_linker = nullptr;
  static thread_local VClass* cached_klass = nullptr;
  if (cached_linker != state.linker) {
    cached_linker = state.linker;
    cached_klass = state.linker->FindClass("[C");
  }
  if (cached_klass == nullptr) return nullptr;
  return state.linker->AllocArray(cached_klass, len);
}

Value Utf16PutChar(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 3 || !CheckByteIndex(state, AsArray(a[0]), a[1].i, ok)) return Value{};
  StoreU16(AsArray(a[0]), a[1].i, static_cast<uint16_t>(a[2].i));
  return Value{};
}

Value Utf16GetChar(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 2 || !CheckByteIndex(state, AsArray(a[0]), a[1].i, ok)) return Value{};
  Value r{};
  r.i = LoadU16(AsArray(a[0]), a[1].i);
  return r;
}

Value Utf16CharAt(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 2 || !CheckByteIndex(state, AsArray(a[0]), a[1].i, ok)) return Value{};
  Value r{};
  r.i = LoadU16(AsArray(a[0]), a[1].i);
  return r;
}

Value Utf16Length(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)state; (void)n; (void)ok;
  Value r{};
  r.i = ByteChars(AsArray(a[0]));
  return r;
}

// putChars(byte[] val, int index, char[] str, int off, int end)
Value Utf16PutChars(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 5) { *ok = false; return Value{}; }
  VArray* dst = AsArray(a[0]);
  VArray* src = AsArray(a[2]);
  if (dst == nullptr) { ThrowNpe(state, "dst"); *ok = false; return Value{}; }
  if (src == nullptr) { ThrowNpe(state, "src"); *ok = false; return Value{}; }
  const int32_t index = a[1].i, off = a[3].i, end = a[4].i;
  if (off < 0 || end < off || end > src->length) {
    state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;", "putChars range");
    *ok = false;
    return Value{};
  }
  const int32_t count = end - off;
  if (index < 0 || index + count > ByteChars(dst)) {
    state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;", "putChars dst");
    *ok = false;
    return Value{};
  }
  const uint16_t* s = reinterpret_cast<const uint16_t*>(src->data());
  for (int32_t i = 0; i < count; ++i) StoreU16(dst, index + i, s[off + i]);
  return Value{};
}

Value Utf16PutCharsSB(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 5) { *ok = false; return Value{}; }
  VArray* dst = AsArray(a[0]);
  if (dst == nullptr) { ThrowNpe(state, "dst"); *ok = false; return Value{}; }
  const int32_t index = a[1].i;
  VArray* src = AsArray(a[2]);
  if (src == nullptr) { ThrowNpe(state, "src"); *ok = false; return Value{}; }
  const int32_t off = a[3].i, end = a[4].i;
  if (!CheckBounds(state, off, end, src->length, ok)) return Value{};
  const int32_t count = end - off;
  if (!CheckBounds(state, index, index + count, ByteChars(dst), ok)) return Value{};
  const uint16_t* s = reinterpret_cast<const uint16_t*>(src->data());
  for (int32_t i = 0; i < count; ++i) StoreU16(dst, index + i, s[off + i]);
  return Value{};
}

Value Utf16PutCharsSBSeq(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 5) { *ok = false; return Value{}; }
  VArray* dst = AsArray(a[0]);
  if (dst == nullptr) { ThrowNpe(state, "dst"); *ok = false; return Value{}; }
  VObject* seq = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(a[2].ref));
  if (seq == nullptr) { ThrowNpe(state, "s"); *ok = false; return Value{}; }
  const int32_t index = a[1].i, off = a[3].i, end = a[4].i;
  int32_t seq_len = 0;
  VClass* str_cls = state.linker != nullptr ? state.linker->FindClass("Ljava/lang/String;") : nullptr;
  if (str_cls != nullptr && seq->klass == str_cls) {
    seq_len = reinterpret_cast<VString*>(seq)->length;
  } else {
    Value out{};
    Value no_args{};
    if (!CallVirtual(state, seq, "length", {}, "I", &no_args, 0, &out)) {
      *ok = false;
      return Value{};
    }
    seq_len = out.i;
  }
  if (!CheckBounds(state, off, end, seq_len, ok)) return Value{};
  if (!CheckBounds(state, index, index + (end - off), ByteChars(dst), ok)) return Value{};
  if (str_cls != nullptr && seq->klass == str_cls) {
    const uint16_t* chars = reinterpret_cast<const uint16_t*>(
        reinterpret_cast<VString*>(seq)->chars());
    for (int32_t i = off; i < end; ++i) StoreU16(dst, index + (i - off), chars[i]);
    return Value{};
  }
  for (int32_t i = off; i < end; ++i) {
    Value arg{};
    arg.i = i;
    Value out{};
    if (!CallVirtual(state, seq, "charAt", {"I"}, "C", &arg, 1, &out)) {
      *ok = false;
      return Value{};
    }
    StoreU16(dst, index + (i - off), static_cast<uint16_t>(out.i));
  }
  return Value{};
}

Value Utf16PutCharSB(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 3 || !CheckByteIndex(state, AsArray(a[0]), a[1].i, ok)) return Value{};
  StoreU16(AsArray(a[0]), a[1].i, static_cast<uint16_t>(a[2].i));
  return Value{};
}

Value Utf16PutCharsAt4(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 6 || !CheckByteIndex(state, AsArray(a[0]), a[1].i, ok)) return Value{};
  VArray* dst = AsArray(a[0]);
  const int32_t i = a[1].i;
  if (i + 4 > ByteChars(dst)) {
    state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;", "putCharsAt");
    *ok = false;
    return Value{};
  }
  StoreU16(dst, i, static_cast<uint16_t>(a[2].i));
  StoreU16(dst, i + 1, static_cast<uint16_t>(a[3].i));
  StoreU16(dst, i + 2, static_cast<uint16_t>(a[4].i));
  StoreU16(dst, i + 3, static_cast<uint16_t>(a[5].i));
  Value r{};
  r.i = i + 4;
  return r;
}

Value Utf16PutCharsAt5(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 7 || !CheckByteIndex(state, AsArray(a[0]), a[1].i, ok)) return Value{};
  VArray* dst = AsArray(a[0]);
  const int32_t i = a[1].i;
  if (i + 5 > ByteChars(dst)) {
    state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;", "putCharsAt");
    *ok = false;
    return Value{};
  }
  for (int k = 0; k < 5; ++k) StoreU16(dst, i + k, static_cast<uint16_t>(a[2 + k].i));
  Value r{};
  r.i = i + 5;
  return r;
}

Value Utf16GetChars(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 5) { *ok = false; return Value{}; }
  VArray* src = AsArray(a[0]);
  VArray* dst = AsArray(a[3]);
  if (src == nullptr || dst == nullptr) { ThrowNpe(state, "array"); *ok = false; return Value{}; }
  const int32_t srcBegin = a[1].i, srcEnd = a[2].i, dstBegin = a[4].i;
  if (!CheckBounds(state, srcBegin, srcEnd, ByteChars(src), ok)) return Value{};
  const int32_t count = srcEnd - srcBegin;
  if (!CheckBounds(state, dstBegin, dstBegin + count, dst->length, ok)) return Value{};
  uint16_t* out = reinterpret_cast<uint16_t*>(dst->data());
  for (int32_t i = 0; i < count; ++i) out[dstBegin + i] = LoadU16(src, srcBegin + i);
  return Value{};
}

Value Utf16NewString(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 3) { *ok = false; return Value{}; }
  VArray* src = AsArray(a[0]);
  if (src == nullptr) { ThrowNpe(state, "val"); *ok = false; return Value{}; }
  const int32_t index = a[1].i, len = a[2].i;
  if (!CheckBounds(state, index, index + len, ByteChars(src), ok)) return Value{};
  std::u16string chars;
  chars.resize(static_cast<size_t>(len));
  for (int32_t i = 0; i < len; ++i) chars[i] = static_cast<char16_t>(LoadU16(src, index + i));
  VString* s = state.linker != nullptr ? state.linker->AllocString(chars) : nullptr;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(s);
  return r;
}

Value Utf16FillNull(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 3) { *ok = false; return Value{}; }
  VArray* dst = AsArray(a[0]);
  const int32_t index = a[1].i, end = a[2].i;
  if (dst == nullptr || !CheckBounds(state, index, end, ByteChars(dst), ok)) return Value{};
  if (end > index) {
    std::memset(dst->data() + static_cast<size_t>(index) * 2, 0,
                static_cast<size_t>(end - index) * 2);
  }
  return Value{};
}

Value Utf16NewBytesFor(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 1) { *ok = false; return Value{}; }
  const int32_t len = a[0].i;
  if (len < 0) {
    state.ThrowNew("Ljava/lang/NegativeArraySizeException;", "");
    *ok = false;
    return Value{};
  }
  VArray* arr = NewByteArray(state, len << 1);
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(arr);
  return r;
}

Value Utf16ToBytes(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 3) { *ok = false; return Value{}; }
  VArray* src = AsArray(a[0]);
  if (src == nullptr) { ThrowNpe(state, "src"); *ok = false; return Value{}; }
  const int32_t off = a[1].i, len = a[2].i;
  if (!CheckBounds(state, off, off + len, src->length, ok)) return Value{};
  VArray* dst = NewByteArray(state, len << 1);
  if (dst == nullptr) { *ok = false; return Value{}; }
  const uint16_t* s = reinterpret_cast<const uint16_t*>(src->data());
  for (int32_t i = 0; i < len; ++i) StoreU16(dst, i, s[off + i]);
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(dst);
  return r;
}

Value Utf16ToChars(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 1) { *ok = false; return Value{}; }
  VArray* src = AsArray(a[0]);
  if (src == nullptr) { ThrowNpe(state, "value"); *ok = false; return Value{}; }
  const int32_t len = ByteChars(src);
  VArray* dst = NewCharArray(state, len);
  if (dst == nullptr) { *ok = false; return Value{}; }
  uint16_t* out = reinterpret_cast<uint16_t*>(dst->data());
  for (int32_t i = 0; i < len; ++i) out[i] = LoadU16(src, i);
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(dst);
  return r;
}

Value Utf16HashCode(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)state; (void)n; (void)ok;
  VArray* v = AsArray(a[0]);
  uint32_t h = 0;
  const int32_t len = ByteChars(v);
  for (int32_t i = 0; i < len; ++i) h = h * 31u + LoadU16(v, i);
  Value r{};
  r.i = static_cast<int32_t>(h);
  return r;
}

Value Utf16EqualsBytes(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)state; (void)n; (void)ok;
  VArray* v1 = AsArray(a[0]);
  VArray* v2 = AsArray(a[1]);
  bool eq = false;
  if (v1 == nullptr || v2 == nullptr) {
    eq = v1 == v2;
  } else if (v1->length == v2->length) {
    eq = v1->length == 0 || std::memcmp(v1->data(), v2->data(), v1->length) == 0;
  }
  Value r{};
  r.i = eq ? 1 : 0;
  return r;
}

Value Utf16IndexOfChar(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)state; (void)n; (void)ok;
  VArray* v = AsArray(a[0]);
  int32_t ch = a[1].i;
  int32_t from = a[2].i;
  Value r{};
  const int32_t max = ByteChars(v);
  if (from < 0) from = 0;
  if (from >= max) { r.i = -1; return r; }
  if (ch >= 0x10000) {
    if (ch > 0x10FFFF) { r.i = -1; return r; }
    const uint16_t hi = static_cast<uint16_t>(0xD800 + ((ch - 0x10000) >> 10));
    const uint16_t lo = static_cast<uint16_t>(0xDC00 + ((ch - 0x10000) & 0x3FF));
    for (int32_t i = from; i + 1 < max; ++i) {
      if (LoadU16(v, i) == hi && LoadU16(v, i + 1) == lo) { r.i = i; return r; }
    }
    r.i = -1;
    return r;
  }
  const uint16_t target = static_cast<uint16_t>(ch);
  for (int32_t i = from; i < max; ++i) {
    if (LoadU16(v, i) == target) { r.i = i; return r; }
  }
  r.i = -1;
  return r;
}

Value Utf16IndexOfBytes(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)state; (void)n; (void)ok;
  VArray* value = AsArray(a[0]);
  VArray* str = AsArray(a[1]);
  Value r{};
  if (str == nullptr || str->length == 0) { r.i = 0; return r; }
  if (value == nullptr || value->length < str->length) { r.i = -1; return r; }
  const int32_t vc = ByteChars(value), sc = ByteChars(str);
  const uint16_t first = LoadU16(str, 0);
  const int32_t max = vc - sc;
  for (int32_t i = 0; i <= max; ++i) {
    if (LoadU16(value, i) != first) continue;
    bool match = true;
    for (int32_t k = 1; k < sc; ++k) {
      if (LoadU16(value, i + k) != LoadU16(str, k)) { match = false; break; }
    }
    if (match) { r.i = i; return r; }
  }
  r.i = -1;
  return r;
}

Value Utf16IndexOfBytesRange(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 5) { *ok = false; return Value{}; }
  VArray* value = AsArray(a[0]);
  VArray* str = AsArray(a[2]);
  if (value == nullptr || str == nullptr) { ThrowNpe(state, "array"); *ok = false; return Value{}; }
  const int32_t valueCount = a[1].i, strCount = a[3].i, from = a[4].i;
  if (!CheckBounds(state, from, valueCount, ByteChars(value), ok)) return Value{};
  if (!CheckBounds(state, 0, strCount, ByteChars(str), ok)) return Value{};
  Value r{};
  if (strCount == 0) { r.i = from; return r; }
  const int32_t max = valueCount - strCount;
  const uint16_t first = LoadU16(str, 0);
  for (int32_t i = from; i <= max; ++i) {
    if (LoadU16(value, i) != first) continue;
    bool match = true;
    for (int32_t k = 1; k < strCount; ++k) {
      if (LoadU16(value, i + k) != LoadU16(str, k)) { match = false; break; }
    }
    if (match) { r.i = i; return r; }
  }
  r.i = -1;
  return r;
}

Value Utf16CompareTo(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  (void)state; (void)n; (void)ok;
  VArray* v1 = AsArray(a[0]);
  VArray* v2 = AsArray(a[1]);
  const int32_t l1 = ByteChars(v1), l2 = ByteChars(v2);
  const int32_t lim = l1 < l2 ? l1 : l2;
  for (int32_t i = 0; i < lim; ++i) {
    const uint16_t c1 = LoadU16(v1, i), c2 = LoadU16(v2, i);
    if (c1 != c2) { Value r{}; r.i = static_cast<int32_t>(c1) - static_cast<int32_t>(c2); return r; }
  }
  Value r{};
  r.i = l1 - l2;
  return r;
}

Value Utf16CompressChars(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 5) { *ok = false; return Value{}; }
  VArray* src = AsArray(a[0]);
  VArray* dst = AsArray(a[2]);
  if (src == nullptr || dst == nullptr) { ThrowNpe(state, "array"); *ok = false; return Value{}; }
  const int32_t srcOff = a[1].i, dstOff = a[3].i, len = a[4].i;
  if (!CheckBounds(state, srcOff, srcOff + len, src->length, ok)) return Value{};
  if (!CheckBounds(state, dstOff, dstOff + len, dst->length, ok)) return Value{};
  const uint16_t* s = reinterpret_cast<const uint16_t*>(src->data());
  uint8_t* d = dst->data();
  Value r{};
  for (int32_t i = 0; i < len; ++i) {
    const uint16_t c = s[srcOff + i];
    if (c > 0xFF) { r.i = 0; return r; }
    d[dstOff + i] = static_cast<uint8_t>(c);
  }
  r.i = len;
  return r;
}

Value Utf16CompressBytes(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 5) { *ok = false; return Value{}; }
  VArray* src = AsArray(a[0]);
  VArray* dst = AsArray(a[2]);
  if (src == nullptr || dst == nullptr) { ThrowNpe(state, "array"); *ok = false; return Value{}; }
  const int32_t srcOff = a[1].i, dstOff = a[3].i, len = a[4].i;
  if (!CheckBounds(state, srcOff, srcOff + len, ByteChars(src), ok)) return Value{};
  if (!CheckBounds(state, dstOff, dstOff + len, dst->length, ok)) return Value{};
  uint8_t* d = dst->data();
  Value r{};
  for (int32_t i = 0; i < len; ++i) {
    const uint16_t c = LoadU16(src, srcOff + i);
    if (c > 0xFF) { r.i = 0; return r; }
    d[dstOff + i] = static_cast<uint8_t>(c);
  }
  r.i = len;
  return r;
}

Value Utf16ContentEquals(VMState& state, VObject*, const Value* a, size_t n, bool* ok) {
  if (n < 3) { *ok = false; return Value{}; }
  VArray* v1 = AsArray(a[0]);
  VArray* v2 = AsArray(a[1]);
  const int32_t len = a[2].i;
  if (v1 == nullptr || v2 == nullptr || !CheckBounds(state, 0, len, ByteChars(v2), ok)) {
    return Value{};
  }
  Value r{};
  for (int32_t i = 0; i < len; ++i) {
    if (static_cast<uint16_t>(v1->data()[i] & 0xFF) != LoadU16(v2, i)) {
      r.i = 0;
      return r;
    }
  }
  r.i = 1;
  return r;
}

}  // namespace

bool BindRuntimeStringUtf16Intrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/lang/StringUTF16;") {
    BindMethod(klass, "putChar", {"[B", "I", "I"}, "V", Utf16PutChar);
    BindMethod(klass, "getChar", {"[B", "I"}, "C", Utf16GetChar);
    BindMethod(klass, "charAt", {"[B", "I"}, "C", Utf16CharAt);
    BindMethod(klass, "length", {"[B"}, "I", Utf16Length);
    BindMethod(klass, "putChars", {"[B", "I", "[C", "I", "I"}, "V", Utf16PutChars);
    BindMethod(klass, "putCharSB", {"[B", "I", "I"}, "V", Utf16PutCharSB);
    BindMethod(klass, "putCharsSB", {"[B", "I", "[C", "I", "I"}, "V", Utf16PutCharsSB);
    BindMethod(klass, "putCharsSB",
               {"[B", "I", "Ljava/lang/CharSequence;", "I", "I"}, "V",
               Utf16PutCharsSBSeq);
    BindMethod(klass, "putCharsAt", {"[B", "I", "C", "C", "C", "C"}, "I",
               Utf16PutCharsAt4);
    BindMethod(klass, "putCharsAt", {"[B", "I", "C", "C", "C", "C", "C"}, "I",
               Utf16PutCharsAt5);
    BindMethod(klass, "getChars", {"[B", "I", "I", "[C", "I"}, "V", Utf16GetChars);
    BindMethod(klass, "newString", {"[B", "I", "I"}, "Ljava/lang/String;", Utf16NewString);
    BindMethod(klass, "fillNull", {"[B", "I", "I"}, "V", Utf16FillNull);
    BindMethod(klass, "newBytesFor", {"I"}, "[B", Utf16NewBytesFor);
    BindMethod(klass, "toBytes", {"[C", "I", "I"}, "[B", Utf16ToBytes);
    BindMethod(klass, "toChars", {"[B"}, "[C", Utf16ToChars);
    BindMethod(klass, "hashCode", {"[B"}, "I", Utf16HashCode);
    BindMethod(klass, "equals", {"[B", "[B"}, "Z", Utf16EqualsBytes);
    BindMethod(klass, "indexOf", {"[B", "I", "I"}, "I", Utf16IndexOfChar);
    BindMethod(klass, "indexOf", {"[B", "[B"}, "I", Utf16IndexOfBytes);
    BindMethod(klass, "indexOf", {"[B", "I", "[B", "I", "I"}, "I",
               Utf16IndexOfBytesRange);
    BindMethod(klass, "compareTo", {"[B", "[B"}, "I", Utf16CompareTo);
    BindMethod(klass, "compress", {"[C", "I", "[B", "I", "I"}, "I",
               Utf16CompressChars);
    BindMethod(klass, "compress", {"[B", "I", "[B", "I", "I"}, "I",
               Utf16CompressBytes);
    BindMethod(klass, "contentEquals", {"[B", "[B", "I"}, "Z", Utf16ContentEquals);
    return true;
  }
  return false;
}

}  // namespace nestvm::runtime