#include "core/builtins_api/io.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/unsafe.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace nestvm::runtime {
using namespace object_access;

Value PSInitNoOp(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  (void)state;
  if (self != nullptr && n >= 1) {
    VField *out_f = FindInstanceField(self->klass, "out");
    if (out_f != nullptr) SetRefField(self, out_f->offset, args[0].ref);
  }
  *ok = true;
  return Value{};
}

namespace {
ObjHeader *PSUnderlying(VMState &state, VObject *self, bool clear_error) {
  (void)state;
  (void)clear_error;
  if (self == nullptr) return nullptr;
  VField *out_f = FindInstanceField(self->klass, "out");
  if (out_f == nullptr) return nullptr;
  return GetRefField(self, out_f->offset);
}
void PSSwallowError(VMState &state) {
  if (state.HasPendingException()) state.ClearException();
}
int32_t PSSink(VMState &state, VObject *self) {
  (void)state;
  VField *sf = FindInstanceField(self != nullptr ? self->klass : nullptr, "sink");
  int32_t sink = 1;
  if (sf != nullptr && self != nullptr) {
    std::memcpy(&sink, self->field_data() + sf->offset, sizeof(sink));
  }
  return sink;
}
std::string PSUtf8FromUtf16(const std::u16string &text) {
  std::string out;
  out.reserve(text.size() + 8);
  for (size_t i = 0; i < text.size(); ++i) {
    uint32_t cp = text[i];
    if (cp >= 0xd800 && cp <= 0xdbff && i + 1 < text.size()) {
      uint32_t low = text[i + 1];
      if (low >= 0xdc00 && low <= 0xdfff) {
        cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
        ++i;
      }
    }
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
      out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
  }
  return out;
}
}  // namespace

// ---- java.io.PrintStream 最小面（System.out/err 语义：宿主控制台）----
void PSWrite(VMState &state, VObject *self, const std::u16string &text,
             bool newline) {
  ObjHeader *under = PSUnderlying(state, self, false);
  if (under != nullptr && state.linker != nullptr) {
    std::string bytes = PSUtf8FromUtf16(text);
    if (newline) bytes.push_back('\n');
    VClass *arr_class =
        state.linker->FindArrayClass(state.linker->PrimitiveClass('B'));
    VArray *arr = arr_class != nullptr
                      ? state.linker->AllocArray(arr_class,
                                                 static_cast<int32_t>(bytes.size()))
                      : nullptr;
    if (arr != nullptr) {
      if (!bytes.empty()) std::memcpy(arr->data(), bytes.data(), bytes.size());
      Value args[3];
      args[0].ref = arr;
      args[1].i = 0;
      args[2].i = static_cast<int32_t>(bytes.size());
      Value r{};
      CallVirtual(state, static_cast<VObject *>(under), "write",
                  {"[B", "I", "I"}, "V", args, 3, &r);
      PSSwallowError(state);
      return;
    }
  }
  FILE *out = stdout;
  int32_t sink = PSSink(state, self);
  if (sink == 2)
    out = stderr;
  std::string mutf8;
  mutf8.reserve(text.size() + 1);
  for (char16_t c : text)
    mutf8.push_back(c < 0x80 ? static_cast<char>(c) : '?');
  std::fwrite(mutf8.data(), 1, mutf8.size(), out);
  if (newline)
    std::fputc('\n', out);
  std::fflush(out);
}
namespace {
std::u16string PSArgText(VMState &state, const Value &v, bool *ok) {
  std::u16string out;
  if (v.ref == nullptr) {
    AppendUtf16(&out, "null");
  } else if (v.ref->klass != nullptr &&
             v.ref->klass->descriptor == "Ljava/lang/String;") {
    VString *s = static_cast<VString *>(v.ref);
    out.assign(s->chars(), s->chars() + s->length);
  } else {
    ObjectToString(state, v.ref, &out);
    if (state.HasPendingException()) {
      state.ClearException();
      AppendUtf16(&out, v.ref->klass != nullptr
                            ? v.ref->klass->descriptor.c_str()
                            : "?");
    }
    (void)ok;
  }
  return out;
}
} // namespace
Value PSPrintlnNone(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)args;
  (void)n;
  (void)ok;
  PSWrite(state, self, u"", true);
  return Value{};
}
Value PSPrintlnStr(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  PSWrite(state, self, PSArgText(state, args[0], ok), true);
  return Value{};
}
Value PSPrintStr(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  PSWrite(state, self, PSArgText(state, args[0], ok), false);
  return Value{};
}
Value PSPrintlnInt(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  std::u16string out;
  AppendInt64(&out, args[0].i);
  PSWrite(state, self, out, true);
  (void)ok;
  return Value{};
}
Value PSPrintlnLong(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  std::u16string out;
  AppendInt64(&out, args[0].l);
  PSWrite(state, self, out, true);
  (void)ok;
  return Value{};
}
Value PSPrintlnBool(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  PSWrite(state, self, args[0].i != 0 ? u"true" : u"false", true);
  (void)ok;
  return Value{};
}
Value PSPrintlnChar(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  std::u16string out(1, static_cast<char16_t>(args[0].i & 0xffff));
  PSWrite(state, self, out, true);
  (void)ok;
  return Value{};
}
Value PSPrintlnDouble(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  std::u16string out;
  AppendJavaDouble(&out, args[0].d, false);
  PSWrite(state, self, out, true);
  (void)ok;
  return Value{};
}
Value PSPrintlnFloat(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  uint32_t bits = 0;
  std::memcpy(&bits, &args[0].i, 4);
  float f = 0;
  std::memcpy(&f, &bits, 4);
  std::u16string out;
  AppendJavaDouble(&out, f, true);
  PSWrite(state, self, out, true);
  (void)ok;
  return Value{};
}


Value PSWriteByte(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)n;
  *ok = true;
  ObjHeader *under = PSUnderlying(state, self, true);
  if (under != nullptr) {
    Value a[1];
    a[0].i = args[0].i & 0xff;
    Value r{};
    CallVirtual(state, static_cast<VObject *>(under), "write", {"I"}, "V", a, 1, &r);
    PSSwallowError(state);
    return Value{};
  }
  FILE *out = PSSink(state, self) == 2 ? stderr : stdout;
  std::fputc(args[0].i & 0xff, out);
  std::fflush(out);
  return Value{};
}

Value PSWriteBytes(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)n;
  *ok = true;
  VArray *arr = reinterpret_cast<VArray *>(args[0].ref);
  int32_t len = arr != nullptr ? arr->length : 0;
  Value range[3];
  range[0] = args[0];
  range[1].i = 0;
  range[2].i = len;
  return PSWriteBytesRange(state, self, range, 3, ok);
}

Value PSWriteBytesRange(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)n;
  *ok = true;
  VArray *arr = reinterpret_cast<VArray *>(args[0].ref);
  if (arr == nullptr) return Value{};
  int32_t off = args[1].i;
  int32_t len = args[2].i;
  if (off < 0 || len < 0 || off > arr->length || len > arr->length - off) {
    return Value{};
  }
  ObjHeader *under = PSUnderlying(state, self, true);
  if (under != nullptr) {
    Value a[3];
    a[0].ref = arr;
    a[1].i = off;
    a[2].i = len;
    Value r{};
    CallVirtual(state, static_cast<VObject *>(under), "write",
                {"[B", "I", "I"}, "V", a, 3, &r);
    PSSwallowError(state);
    return Value{};
  }
  FILE *out = PSSink(state, self) == 2 ? stderr : stdout;
  if (len > 0) std::fwrite(arr->data() + off, 1, static_cast<size_t>(len), out);
  std::fflush(out);
  return Value{};
}

Value PSClose(VMState &state, VObject *self, const Value *args, size_t n,
              bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  ObjHeader *under = PSUnderlying(state, self, true);
  if (under != nullptr) {
    Value r{};
    CallVirtual(state, static_cast<VObject *>(under), "close", {}, "V", nullptr, 0, &r);
    PSSwallowError(state);
  }
  return Value{};
}

Value PSFlush(VMState &state, VObject *self, const Value *args, size_t n,
              bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  ObjHeader *under = PSUnderlying(state, self, true);
  if (under != nullptr) {
    Value r{};
    CallVirtual(state, static_cast<VObject *>(under), "flush", {}, "V", nullptr, 0, &r);
    PSSwallowError(state);
    return Value{};
  }
  std::fflush(PSSink(state, self) == 2 ? stderr : stdout);
  return Value{};
}

} // namespace nestvm::runtime
