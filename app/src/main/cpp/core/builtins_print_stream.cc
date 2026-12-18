#include "core/builtins_api/io.h"
#include "core/builtins_api/string.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace dexvm::runtime {
using namespace object_access;

Value PSInitNoOp(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

// ---- java.io.PrintStream 最小面（System.out/err 语义：宿主控制台）----
void PSWrite(VMState &state, VObject *self, const std::u16string &text,
             bool newline) {
  (void)state;
  FILE *out = stdout;
  VField *sf =
      FindInstanceField(self != nullptr ? self->klass : nullptr, "sink");
  int32_t sink = 1;
  if (sf != nullptr && self != nullptr) {
    std::memcpy(&sink, self->field_data() + sf->offset, sizeof(sink));
  }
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

} // namespace dexvm::runtime
