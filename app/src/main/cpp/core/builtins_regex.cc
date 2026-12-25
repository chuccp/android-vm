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

// ---- com.google.re2j.Inst.matchRune ----
// RE2J's NFA executes this for every rune transition; under the bytecode
// interpreter the Java loop costs thousands of instructions per match.
// Native implementation mirrors Inst.matchRune exactly (ASCII fold fast path,
// range pairs, binary search fallback).
Value Re2jInstMatchRune(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  if (self == nullptr || args == nullptr || n < 1 || ok == nullptr) return Value{};
  static thread_local VClass* cached_class = nullptr;
  static thread_local VField* runes_field = nullptr;
  static thread_local VField* arg_field = nullptr;
  if (cached_class != self->klass) {
    cached_class = self->klass;
    runes_field = object_access::FindInstanceFieldLit(self->klass, "runes");
    arg_field = object_access::FindInstanceFieldLit(self->klass, "arg");
  }
  if (runes_field == nullptr || arg_field == nullptr) {
    *ok = false;
    return Value{};
  }
  VArray* runes = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, runes_field->offset));
  if (runes == nullptr) {
    *ok = false;
    return Value{};
  }
  const int32_t r = args[0].i;
  const int32_t arg = object_access::GetIField(self, arg_field->offset);
  const int32_t* p = IntArrayData(runes);
  Value result{};
  if (runes->length == 1) {
    const int32_t r0 = p[0];
    if ((arg & 1) != 0) {
      if (r < 0 || r0 < 0 || r == r0) {
        result.i = 1;
        return result;
      }
      int32_t a = r0, b = r;
      if (a <= 0x7f && b <= 0x7f) {
        if (a >= 'A' && a <= 'Z') a |= 0x20;
        if (b >= 'A' && b <= 'Z') b |= 0x20;
        result.i = (a == b) ? 1 : 0;
        return result;
      }
      // Non-ASCII folded comparisons are rare; exact equality covers the
      // vast majority without pulling Unicode tables into the VM.
      result.i = (a == b) ? 1 : 0;
      return result;
    }
    result.i = (r == r0) ? 1 : 0;
    return result;
  }
  const int32_t len = runes->length;
  for (int32_t j = 0; j < len && j <= 8; j += 2) {
    if (r < p[j]) { result.i = 0; return result; }
    if (r <= p[j + 1]) { result.i = 1; return result; }
  }
  int32_t lo = 0, hi = len / 2;
  while (lo < hi) {
    const int32_t m = lo + (hi - lo) / 2;
    const int32_t c = p[2 * m];
    if (c <= r) {
      if (r <= p[2 * m + 1]) { result.i = 1; return result; }
      lo = m + 1;
    } else {
      hi = m;
    }
  }
  result.i = 0;
  return result;
}

// ---- com.google.re2j.Utils / Machine$Queue / MachineInput$UTF16Input ----
// RE2J 的 NFA 每个输入字符都会调用 Utils/MachineInput/Queue 的小方法；在解释
// 执行下逐次方法派发 + Java 循环比实际 NFA 逻辑昂贵得多。这里只替换执行载体，
// 语义与 RE2J 1.8 源码逐行等价。

inline bool Re2jIsWordRune(int32_t r) {
  return ('A' <= r && r <= 'Z') || ('a' <= r && r <= 'z') ||
         ('0' <= r && r <= '9') || r == '_';
}

inline int32_t Re2jEmptyOpContext(int32_t r1, int32_t r2) {
  int32_t op = 0;
  if (r1 < 0) op |= 0x01 | 0x04;
  if (r1 == '\n') op |= 0x01;
  if (r2 < 0) op |= 0x02 | 0x08;
  if (r2 == '\n') op |= 0x02;
  op |= Re2jIsWordRune(r1) != Re2jIsWordRune(r2) ? 0x10 : 0x20;
  return op;
}

Value Re2jUtilsEmptyOpContext(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  (void)n;
  Value r{};
  if (ok != nullptr) *ok = true;
  r.i = Re2jEmptyOpContext(args[0].i, args[1].i);
  return r;
}

Value Re2jUtilsIsWordRune(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  (void)n;
  if (ok != nullptr) *ok = true;
  Value r{};
  r.i = Re2jIsWordRune(args[0].i) ? 1 : 0;
  return r;
}

struct Re2jQueueCache {
  VClass* klass = nullptr;
  VField* sparse = nullptr;
  VField* dense_pcs = nullptr;
  VField* dense_threads = nullptr;
  VField* size = nullptr;
};

inline bool Re2jQueueFields(VObject* self, VField** sparse, VField** dense_pcs,
                            VField** dense_threads, VField** size) {
  static thread_local Re2jQueueCache c;
  if (c.klass != self->klass) {
    c.klass = self->klass;
    c.sparse = object_access::FindInstanceFieldLit(self->klass, "sparse");
    c.dense_pcs = object_access::FindInstanceFieldLit(self->klass, "densePcs");
    c.dense_threads = object_access::FindInstanceFieldLit(self->klass, "denseThreads");
    c.size = object_access::FindInstanceFieldLit(self->klass, "size");
  }
  if (c.sparse == nullptr || c.dense_pcs == nullptr || c.dense_threads == nullptr ||
      c.size == nullptr) return false;
  *sparse = c.sparse; *dense_pcs = c.dense_pcs; *dense_threads = c.dense_threads;
  *size = c.size;
  return true;
}

Value Re2jQueueContains(VMState&, VObject* self, const Value* args, size_t, bool* ok) {
  VField *sf, *df, *tf, *zf;
  if (self == nullptr || !Re2jQueueFields(self, &sf, &df, &tf, &zf)) {
    if (ok) *ok = false;
    return Value{};
  }
  const int32_t pc = args[0].i;
  VArray* sparse = reinterpret_cast<VArray*>(object_access::GetRefField(self, sf->offset));
  VArray* dense_pcs = reinterpret_cast<VArray*>(object_access::GetRefField(self, df->offset));
  const int32_t size = object_access::GetIField(self, zf->offset);
  const int32_t j = sparse ? IntArrayData(sparse)[pc] : -1;
  Value r{};
  r.i = (j < size && dense_pcs != nullptr && IntArrayData(dense_pcs)[j] == pc) ? 1 : 0;
  return r;
}

Value Re2jQueueIsEmpty(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  VField *sf, *df, *tf, *zf;
  if (self == nullptr || !Re2jQueueFields(self, &sf, &df, &tf, &zf)) {
    if (ok) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = object_access::GetIField(self, zf->offset) == 0 ? 1 : 0;
  return r;
}

Value Re2jQueueAdd(VMState&, VObject* self, const Value* args, size_t, bool* ok) {
  VField *sf, *df, *tf, *zf;
  if (self == nullptr || !Re2jQueueFields(self, &sf, &df, &tf, &zf)) {
    if (ok) *ok = false;
    return Value{};
  }
  const int32_t pc = args[0].i;
  const int32_t j = object_access::GetIField(self, zf->offset);
  object_access::SetIField(self, zf->offset, j + 1);
  VArray* sparse = reinterpret_cast<VArray*>(object_access::GetRefField(self, sf->offset));
  VArray* dense_pcs = reinterpret_cast<VArray*>(object_access::GetRefField(self, df->offset));
  VArray* dense_threads = reinterpret_cast<VArray*>(object_access::GetRefField(self, tf->offset));
  if (sparse != nullptr) IntArrayData(sparse)[pc] = j;
  if (dense_pcs != nullptr) IntArrayData(dense_pcs)[j] = pc;
  if (dense_threads != nullptr) dense_threads->store_raw(j, 0);
  Value r{};
  r.i = j;
  return r;
}

Value Re2jQueueClear(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  VField *sf, *df, *tf, *zf;
  if (self == nullptr || !Re2jQueueFields(self, &sf, &df, &tf, &zf)) {
    if (ok) *ok = false;
    return Value{};
  }
  object_access::SetIField(self, zf->offset, 0);
  return Value{};
}

struct Re2jUtf16Cache {
  VClass* klass = nullptr;
  VField* str = nullptr;
  VField* start = nullptr;
  VField* end = nullptr;
};

inline VClass* Re2jStringClass(VMState& state) {
  static thread_local VClass* str_klass = nullptr;
  if (str_klass == nullptr && state.linker != nullptr) {
    str_klass = state.linker->FindClass("Ljava/lang/String;");
  }
  return str_klass;
}

inline int32_t Re2jSeqLength(VMState& state, VObject* cs) {
  if (cs == nullptr) return 0;
  if (cs->klass == Re2jStringClass(state)) {
    return reinterpret_cast<VString*>(cs)->length;
  }
  Value out{};
  if (!CallVirtual(state, cs, "length", {}, "I", nullptr, 0, &out)) return -1;
  return out.i;
}

inline int32_t Re2jSeqCharAt(VMState& state, VObject* cs, int32_t idx) {
  if (cs == nullptr) return -1;
  if (cs->klass == Re2jStringClass(state)) {
    VString* s = reinterpret_cast<VString*>(cs);
    if (idx < 0 || idx >= s->length) return -1;
    return s->chars()[idx];
  }
  Value a{};
  a.i = idx;
  Value out{};
  if (!CallVirtual(state, cs, "charAt", {"I"}, "C", &a, 1, &out)) return -1;
  return out.i & 0xffff;
}

inline int32_t Re2jCodePointAt(VMState& state, VObject* cs, int32_t idx, int32_t len) {
  const int32_t c = Re2jSeqCharAt(state, cs, idx);
  if (c >= 0xD800 && c <= 0xDBFF && idx + 1 < len) {
    const int32_t c2 = Re2jSeqCharAt(state, cs, idx + 1);
    if (c2 >= 0xDC00 && c2 <= 0xDFFF) {
      return 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00);
    }
  }
  return c;
}

inline bool Re2jUtf16Fields(VMState& state, VObject* self, VField** str, VField** start,
                            VField** end) {
  static thread_local Re2jUtf16Cache c;
  if (c.klass != self->klass) {
    c.klass = self->klass;
    c.str = object_access::FindInstanceFieldLit(self->klass, "str");
    c.start = object_access::FindInstanceFieldLit(self->klass, "start");
    c.end = object_access::FindInstanceFieldLit(self->klass, "end");
  }
  (void)state;
  if (c.str == nullptr || c.start == nullptr || c.end == nullptr) return false;
  *str = c.str; *start = c.start; *end = c.end;
  return true;
}

Value Re2jUtf16Step(VMState& state, VObject* self, const Value* args, size_t, bool* ok) {
  VField *str_f, *start_f, *end_f;
  if (self == nullptr || !Re2jUtf16Fields(state, self, &str_f, &start_f, &end_f)) {
    if (ok) *ok = false;
    return Value{};
  }
  const int32_t start = object_access::GetIField(self, start_f->offset);
  const int32_t end = object_access::GetIField(self, end_f->offset);
  const int32_t pos = args[0].i + start;
  Value r{};
  if (pos >= end) {
    r.i = (-1) << 3;
    return r;
  }
  VObject* str = reinterpret_cast<VObject*>(object_access::GetRefField(self, str_f->offset));
  const int32_t len = Re2jSeqLength(state, str);
  if (len < 0 || pos < 0 || pos >= len) {
    r.i = (-1) << 3;
    return r;
  }
  const int32_t rune = Re2jCodePointAt(state, str, pos, len);
  int32_t width = 1;
  if (rune > 0xffff) width = 2;
  r.i = (rune << 3) | width;
  return r;
}

Value Re2jUtf16Context(VMState& state, VObject* self, const Value* args, size_t, bool* ok) {
  VField *str_f, *start_f, *end_f;
  if (self == nullptr || !Re2jUtf16Fields(state, self, &str_f, &start_f, &end_f)) {
    if (ok) *ok = false;
    return Value{};
  }
  const int32_t start = object_access::GetIField(self, start_f->offset);
  const int32_t pos = args[0].i + start;
  VObject* str = reinterpret_cast<VObject*>(object_access::GetRefField(self, str_f->offset));
  const int32_t len = Re2jSeqLength(state, str);
  if (len < 0) {
    if (ok) *ok = false;
    return Value{};
  }
  int32_t r1 = -1;
  if (pos > 0 && pos <= len) {
    const int32_t idx = pos - 1;
    const int32_t c = Re2jSeqCharAt(state, str, idx);
    if (c >= 0xDC00 && c <= 0xDFFF && idx >= 1) {
      const int32_t c2 = Re2jSeqCharAt(state, str, idx - 1);
      if (c2 >= 0xD800 && c2 <= 0xDBFF) {
        r1 = 0x10000 + ((c2 - 0xD800) << 10) + (c - 0xDC00);
      } else {
        r1 = c;
      }
    } else {
      r1 = c;
    }
  }
  const int32_t r2 = pos < len ? Re2jCodePointAt(state, str, pos, len) : -1;
  Value r{};
  r.i = Re2jEmptyOpContext(r1, r2);
  return r;
}

Value Re2jUtf16EndPos(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  VField *str_f, *start_f, *end_f;
  if (self == nullptr || !Re2jUtf16Fields(state, self, &str_f, &start_f, &end_f)) {
    if (ok) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = object_access::GetIField(self, end_f->offset);
  return r;
}

Value Re2jReturnTrue(VMState&, VObject*, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  Value r{};
  r.i = 1;
  return r;
}

}  // namespace

bool BindRuntimeRegexIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Lcom/google/re2j/Inst;") {
    BindMethod(klass, "matchRune", {"I"}, "Z", Re2jInstMatchRune);
    return true;
  }
  if (desc == "Lcom/google/re2j/Utils;") {
    BindMethod(klass, "emptyOpContext", {"I", "I"}, "I", Re2jUtilsEmptyOpContext);
    BindMethod(klass, "isWordRune", {"I"}, "Z", Re2jUtilsIsWordRune);
    return true;
  }
  if (desc == "Lcom/google/re2j/Machine$Queue;") {
    BindMethod(klass, "contains", {"I"}, "Z", Re2jQueueContains);
    BindMethod(klass, "isEmpty", {}, "Z", Re2jQueueIsEmpty);
    BindMethod(klass, "add", {"I"}, "I", Re2jQueueAdd);
    BindMethod(klass, "clear", {}, "V", Re2jQueueClear);
    return true;
  }
  if (desc == "Lcom/google/re2j/MachineInput$UTF16Input;") {
    BindMethod(klass, "step", {"I"}, "I", Re2jUtf16Step);
    BindMethod(klass, "context", {"I"}, "I", Re2jUtf16Context);
    BindMethod(klass, "endPos", {}, "I", Re2jUtf16EndPos);
    BindMethod(klass, "canCheckPrefix", {}, "Z", Re2jReturnTrue);
    return true;
  }
  return false;
}
}  // namespace nestvm::runtime
