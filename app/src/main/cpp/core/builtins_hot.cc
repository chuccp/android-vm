// 运行库 Java 热路径的 native intrinsic（纯语义等价实现；仅替换执行载体）。
// ART 同样对 CRC32/BigInteger/AES 等做 intrinsic/优化编译；解释执行下这些
// 逐元素循环占据启动与 TLS 握手的 CPU 大头。

#include "core/builtins.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/object_access.h"
#include "core/vm_types.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace nestvm::runtime {
namespace {

inline int32_t* IntArrayData(VArray* a) {
  return reinterpret_cast<int32_t*>(a->data());
}
inline const int32_t* IntArrayData(const VArray* a) {
  return reinterpret_cast<const int32_t*>(a->data());
}

void ThrowNpe(VMState& state, const char* msg) {
  state.ThrowNew("Ljava/lang/NullPointerException;", msg);
}

// ---- java.util.zip.CRC32 ----
const uint32_t* Crc32Table() {
  static const uint32_t* table = [] {
    static uint32_t t[256];
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) {
        c = (c & 1u) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
      }
      t[i] = c;
    }
    return t;
  }();
  return table;
}

VField* Crc32ValueField(VObject* self) {
  return object_access::FindInstanceFieldLit(self->klass, "value");
}

inline uint32_t Crc32UpdateBytes(uint32_t crc, const uint8_t* p, size_t n) {
  const uint32_t* table = Crc32Table();
  for (size_t i = 0; i < n; i++) {
    crc = table[(crc ^ p[i]) & 0xffu] ^ (crc >> 8);
  }
  return crc;
}

Value Crc32UpdateInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (self == nullptr || n < 1 || ok == nullptr) return Value{};
  VField* f = Crc32ValueField(self);
  if (f == nullptr) { *ok = false; return Value{}; }
  uint32_t crc = static_cast<uint32_t>(object_access::GetIField(self, f->offset));
  crc ^= static_cast<uint32_t>(args[0].i) & 0xffu;
  const uint32_t* table = Crc32Table();
  for (int bit = 0; bit < 8; bit++) {
    crc = (crc & 1u) ? (0xedb88320u ^ (crc >> 1)) : (crc >> 1);
  }
  (void)table;
  object_access::SetIField(self, f->offset, static_cast<int32_t>(crc));
  return Value{};
}

Value Crc32UpdateBytesI(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (self == nullptr || n < 1 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "bytes == null");
    *ok = false;
    return Value{};
  }
  VArray* bytes = reinterpret_cast<VArray*>(args[0].ref);
  VField* f = Crc32ValueField(self);
  if (f == nullptr) { *ok = false; return Value{}; }
  uint32_t crc = static_cast<uint32_t>(object_access::GetIField(self, f->offset));
  crc = Crc32UpdateBytes(crc, bytes->data(), static_cast<size_t>(bytes->length));
  object_access::SetIField(self, f->offset, static_cast<int32_t>(crc));
  return Value{};
}

Value Crc32UpdateBytesRange(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  if (self == nullptr || n < 3 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "bytes == null");
    *ok = false;
    return Value{};
  }
  VArray* bytes = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t offset = args[1].i;
  const int32_t length = args[2].i;
  if (offset < 0 || length < 0 || offset > bytes->length - length) {
    state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;", "");
    *ok = false;
    return Value{};
  }
  VField* f = Crc32ValueField(self);
  if (f == nullptr) { *ok = false; return Value{}; }
  uint32_t crc = static_cast<uint32_t>(object_access::GetIField(self, f->offset));
  crc = Crc32UpdateBytes(crc, bytes->data() + offset, static_cast<size_t>(length));
  object_access::SetIField(self, f->offset, static_cast<int32_t>(crc));
  return Value{};
}

Value Crc32GetValue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)args; (void)n;
  if (self == nullptr || ok == nullptr) return Value{};
  VField* f = Crc32ValueField(self);
  if (f == nullptr) { *ok = false; return Value{}; }
  uint32_t crc = static_cast<uint32_t>(object_access::GetIField(self, f->offset));
  Value r{};
  r.l = static_cast<int64_t>(crc ^ 0xffffffffu);
  return r;
}

Value Crc32Reset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)args; (void)n;
  if (self == nullptr || ok == nullptr) return Value{};
  VField* f = Crc32ValueField(self);
  if (f == nullptr) { *ok = false; return Value{}; }
  object_access::SetIField(self, f->offset, -1);
  return Value{};
}

// ---- java.math.BigInteger ----
Value BigIntImplMulAdd(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 5 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr || args[1].ref == nullptr) {
    ThrowNpe(state, "null array");
    *ok = false;
    return Value{};
  }
  VArray* out = reinterpret_cast<VArray*>(args[0].ref);
  VArray* in = reinterpret_cast<VArray*>(args[1].ref);
  const int32_t offset_arg = args[2].i;
  const int32_t len = args[3].i;
  const int32_t k = args[4].i;
  if (len > in->length || offset_arg < 0 || offset_arg > out->length - 1 ||
      len > out->length - offset_arg) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "mulAdd bounds");
    *ok = false;
    return Value{};
  }
  const uint64_t k_long = static_cast<uint32_t>(k);
  uint64_t carry = 0;
  int32_t* outp = IntArrayData(out);
  const int32_t* inp = IntArrayData(in);
  int offset = out->length - offset_arg - 1;
  for (int32_t j = len - 1; j >= 0; j--) {
    uint64_t product = static_cast<uint64_t>(static_cast<uint32_t>(inp[j])) * k_long +
                       static_cast<uint32_t>(outp[offset]) + carry;
    outp[offset--] = static_cast<int32_t>(static_cast<uint32_t>(product));
    carry = product >> 32;
  }
  Value r{};
  r.i = static_cast<int32_t>(static_cast<uint32_t>(carry));
  return r;
}

Value BigIntImplMultiplyToLen(VMState& state, VObject*, const Value* args, size_t n,
                              bool* ok) {
  if (n < 5 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr || args[1].ref == nullptr) {
    ThrowNpe(state, "null array");
    *ok = false;
    return Value{};
  }
  VArray* x = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t xlen = args[1].i;
  VArray* y = reinterpret_cast<VArray*>(args[2].ref);
  const int32_t ylen = args[3].i;
  VArray* z = reinterpret_cast<VArray*>(args[4].ref);
  if (xlen < 0 || ylen < 0 || xlen > x->length || ylen > y->length) {
    state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;", "multiplyToLen");
    *ok = false;
    return Value{};
  }
  const int32_t need = xlen + ylen;
  if (z == nullptr || z->length < need) {
    VClass* arr_cls = state.linker != nullptr ? state.linker->FindClass("[I") : nullptr;
    z = arr_cls != nullptr && state.linker != nullptr ? state.linker->AllocArray(arr_cls, need)
                                                       : nullptr;
    if (z == nullptr) {
      ThrowOOM(state, "multiplyToLen");
      *ok = false;
      return Value{};
    }
  }
  if (xlen == 0 || ylen == 0) {
    Value r{};
    r.ref = reinterpret_cast<ObjHeader*>(z);
    return r;
  }
  const int32_t xstart = xlen - 1;
  const int32_t ystart = ylen - 1;
  int32_t* xp = IntArrayData(x);
  int32_t* yp = IntArrayData(y);
  int32_t* zp = IntArrayData(z);
  uint64_t carry = 0;
  for (int32_t j = ystart, k = ystart + 1 + xstart; j >= 0; j--, k--) {
    uint64_t product = static_cast<uint64_t>(static_cast<uint32_t>(yp[j])) *
                           static_cast<uint32_t>(xp[xstart]) +
                       carry;
    zp[k] = static_cast<int32_t>(static_cast<uint32_t>(product));
    carry = product >> 32;
  }
  zp[xstart] = static_cast<int32_t>(static_cast<uint32_t>(carry));
  for (int32_t i = xstart - 1; i >= 0; i--) {
    carry = 0;
    for (int32_t j = ystart, k = ystart + 1 + i; j >= 0; j--, k--) {
      uint64_t product = static_cast<uint64_t>(static_cast<uint32_t>(yp[j])) *
                             static_cast<uint32_t>(xp[i]) +
                         static_cast<uint32_t>(zp[k]) + carry;
      zp[k] = static_cast<int32_t>(static_cast<uint32_t>(product));
      carry = product >> 32;
    }
    zp[i] = static_cast<int32_t>(static_cast<uint32_t>(carry));
  }
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(z);
  return r;
}

// ---- java.lang.CharacterDataLatin1 ----
Value CharRangeLookup(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 3 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "table null");
    *ok = false;
    return Value{};
  }
  VArray* t = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t ch = args[1].i;
  const int32_t dflt = args[2].i;
  const int32_t* p = IntArrayData(t);
  int32_t lo = 0, hi = t->length / 3 - 1;
  while (lo <= hi) {
    const int32_t mid = static_cast<int32_t>((static_cast<uint32_t>(lo) + static_cast<uint32_t>(hi)) >> 1);
    const int32_t s = p[mid * 3], e = p[mid * 3 + 1];
    if (ch < s) hi = mid - 1;
    else if (ch > e) lo = mid + 1;
    else { Value r{}; r.i = p[mid * 3 + 2]; return r; }
  }
  Value r{}; r.i = dflt; return r;
}

Value CharMapLookup(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 2 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "table null");
    *ok = false;
    return Value{};
  }
  VArray* t = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t ch = args[1].i;
  const int32_t* p = IntArrayData(t);
  int32_t lo = 0, hi = t->length / 2 - 1;
  while (lo <= hi) {
    const int32_t mid = static_cast<int32_t>((static_cast<uint32_t>(lo) + static_cast<uint32_t>(hi)) >> 1);
    const int32_t s = p[mid * 2];
    if (ch < s) hi = mid - 1;
    else if (ch > s) lo = mid + 1;
    else { Value r{}; r.i = p[mid * 2 + 1]; return r; }
  }
  Value r{}; r.i = -1; return r;
}

Value CharBoolLookup(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (n < 2 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "table null");
    *ok = false;
    return Value{};
  }
  VArray* t = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t ch = args[1].i;
  const int32_t* p = IntArrayData(t);
  int32_t lo = 0, hi = t->length / 2 - 1;
  while (lo <= hi) {
    const int32_t mid = static_cast<int32_t>((static_cast<uint32_t>(lo) + static_cast<uint32_t>(hi)) >> 1);
    const int32_t s = p[mid * 2], e = p[mid * 2 + 1];
    if (ch < s) hi = mid - 1;
    else if (ch > e) lo = mid + 1;
    else { Value r{}; r.i = 1; return r; }
  }
  Value r{}; r.i = 0; return r;
}

// ---- java.nio.DirectByteBuffer ----
VField* NioField(VObject* self, const char* name) {
  return object_access::FindInstanceFieldLit(self->klass, name);
}

inline int8_t* NioAddress(VObject* self) {
  VField* af = NioField(self, "address");
  if (af == nullptr) return nullptr;
  return reinterpret_cast<int8_t*>(static_cast<uintptr_t>(object_access::GetLField(self, af->offset)));
}

Value DirectBufGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  if (self == nullptr || ok == nullptr) return Value{};
  VField* pf = NioField(self, "position");
  VField* lf = NioField(self, "limit");
  int8_t* addr = NioAddress(self);
  if (pf == nullptr || lf == nullptr || addr == nullptr) { *ok = false; return Value{}; }
  int32_t pos = object_access::GetIField(self, pf->offset);
  const int32_t lim = object_access::GetIField(self, lf->offset);
  if (pos < 0 || pos >= lim) {
    state.ThrowNew("Ljava/nio/BufferUnderflowException;", "");
    *ok = false;
    return Value{};
  }
  object_access::SetIField(self, pf->offset, pos + 1);
  Value r{};
  r.i = static_cast<int32_t>(addr[pos]);
  return r;
}

Value DirectBufGetIndex(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (self == nullptr || n < 1 || ok == nullptr) return Value{};
  VField* lf = NioField(self, "limit");
  int8_t* addr = NioAddress(self);
  if (lf == nullptr || addr == nullptr) { *ok = false; return Value{}; }
  const int32_t idx = args[0].i;
  const int32_t lim = object_access::GetIField(self, lf->offset);
  if (idx < 0 || idx >= lim) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = static_cast<int32_t>(addr[idx]);
  return r;
}

Value DirectBufPut(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (self == nullptr || n < 1 || ok == nullptr) return Value{};
  VField* pf = NioField(self, "position");
  VField* lf = NioField(self, "limit");
  int8_t* addr = NioAddress(self);
  if (pf == nullptr || lf == nullptr || addr == nullptr) { *ok = false; return Value{}; }
  const int32_t pos = object_access::GetIField(self, pf->offset);
  const int32_t lim = object_access::GetIField(self, lf->offset);
  if (pos < 0 || pos >= lim) {
    state.ThrowNew("Ljava/nio/BufferOverflowException;", "");
    *ok = false;
    return Value{};
  }
  addr[pos] = static_cast<int8_t>(args[0].i);
  object_access::SetIField(self, pf->offset, pos + 1);
  Value r{}; r.ref = reinterpret_cast<ObjHeader*>(self);
  return r;
}

Value DirectBufPutIndex(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (self == nullptr || n < 2 || ok == nullptr) return Value{};
  VField* lf = NioField(self, "limit");
  int8_t* addr = NioAddress(self);
  if (lf == nullptr || addr == nullptr) { *ok = false; return Value{}; }
  const int32_t idx = args[0].i;
  const int32_t lim = object_access::GetIField(self, lf->offset);
  if (idx < 0 || idx >= lim) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "");
    *ok = false;
    return Value{};
  }
  addr[idx] = static_cast<int8_t>(args[1].i);
  Value r{}; r.ref = reinterpret_cast<ObjHeader*>(self);
  return r;
}

Value DirectBufGetBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (self == nullptr || n < 3 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "dst == null");
    *ok = false;
    return Value{};
  }
  VArray* dst = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t offset = args[1].i;
  const int32_t length = args[2].i;
  if (offset < 0 || length < 0 || offset > dst->length - length) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "");
    *ok = false;
    return Value{};
  }
  VField* pf = NioField(self, "position");
  VField* lf = NioField(self, "limit");
  int8_t* addr = NioAddress(self);
  if (pf == nullptr || lf == nullptr || addr == nullptr) { *ok = false; return Value{}; }
  const int32_t pos = object_access::GetIField(self, pf->offset);
  const int32_t lim = object_access::GetIField(self, lf->offset);
  if (pos < 0 || length > lim - pos) {
    state.ThrowNew("Ljava/nio/BufferUnderflowException;", "");
    *ok = false;
    return Value{};
  }
  if (length > 0) std::memcpy(dst->data() + offset, addr + pos, static_cast<size_t>(length));
  object_access::SetIField(self, pf->offset, pos + length);
  Value r{}; r.ref = reinterpret_cast<ObjHeader*>(self);
  return r;
}

Value DirectBufPutBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (self == nullptr || n < 3 || ok == nullptr) return Value{};
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "src == null");
    *ok = false;
    return Value{};
  }
  VArray* src = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t offset = args[1].i;
  const int32_t length = args[2].i;
  if (offset < 0 || length < 0 || offset > src->length - length) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "");
    *ok = false;
    return Value{};
  }
  VField* pf = NioField(self, "position");
  VField* lf = NioField(self, "limit");
  int8_t* addr = NioAddress(self);
  if (pf == nullptr || lf == nullptr || addr == nullptr) { *ok = false; return Value{}; }
  const int32_t pos = object_access::GetIField(self, pf->offset);
  const int32_t lim = object_access::GetIField(self, lf->offset);
  if (pos < 0 || length > lim - pos) {
    state.ThrowNew("Ljava/nio/BufferOverflowException;", "");
    *ok = false;
    return Value{};
  }
  if (length > 0) std::memcpy(addr + pos, src->data() + offset, static_cast<size_t>(length));
  object_access::SetIField(self, pf->offset, pos + length);
  Value r{}; r.ref = reinterpret_cast<ObjHeader*>(self);
  return r;
}

// ---- sun.security.provider.AesCipherSpi ----
const uint8_t kAesSbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16};

const uint8_t* AesInvSbox() {
  static const uint8_t* inv = [] {
    static uint8_t t[256];
    for (int i = 0; i < 256; i++) t[kAesSbox[i]] = static_cast<uint8_t>(i);
    return t;
  }();
  return inv;
}

inline uint8_t AesXtime(uint8_t a) {
  return static_cast<uint8_t>((a << 1) ^ ((a & 0x80u) ? 0x1bu : 0u));
}
inline uint8_t AesMul(uint8_t a, uint8_t b) {
  uint8_t r = 0;
  while (b != 0) {
    if (b & 1u) r ^= a;
    a = AesXtime(a);
    b >>= 1;
  }
  return r;
}

inline void AesAddRoundKey(uint8_t* st, const int32_t* rk, int round) {
  const int base = round * 4;
  for (int c = 0; c < 4; c++) {
    const uint32_t k = static_cast<uint32_t>(rk[base + c]);
    st[4 * c] ^= static_cast<uint8_t>((k >> 24) & 0xffu);
    st[4 * c + 1] ^= static_cast<uint8_t>((k >> 16) & 0xffu);
    st[4 * c + 2] ^= static_cast<uint8_t>((k >> 8) & 0xffu);
    st[4 * c + 3] ^= static_cast<uint8_t>(k & 0xffu);
  }
}

bool AesBlockArgs(VMState& state, VObject* self, const Value* args, size_t n,
                  VArray** in, int32_t* off, VArray** out, int32_t* out_off,
                  VArray** rk, int32_t* rounds, bool* ok) {
  if (self == nullptr || n < 4 || ok == nullptr) return false;
  if (args[0].ref == nullptr || args[2].ref == nullptr) {
    ThrowNpe(state, "AES block array null");
    *ok = false;
    return false;
  }
  *in = reinterpret_cast<VArray*>(args[0].ref);
  *off = args[1].i;
  *out = reinterpret_cast<VArray*>(args[2].ref);
  *out_off = args[3].i;
  if (*off < 0 || *off > (*in)->length - 16 || *out_off < 0 ||
      *out_off > (*out)->length - 16) {
    state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;", "AES block bounds");
    *ok = false;
    return false;
  }
  VField* rkf = object_access::FindInstanceFieldLit(self->klass, "roundKeys");
  VField* rndf = object_access::FindInstanceFieldLit(self->klass, "rounds");
  if (rkf == nullptr || rndf == nullptr) {
    *ok = false;
    return false;
  }
  ObjHeader* rk_ref = object_access::GetRefField(self, rkf->offset);
  if (rk_ref == nullptr) {
    ThrowNpe(state, "AES roundKeys null");
    *ok = false;
    return false;
  }
  *rk = reinterpret_cast<VArray*>(rk_ref);
  *rounds = object_access::GetIField(self, rndf->offset);
  return true;
}

Value AesEncryptBlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  VArray* in = nullptr;
  VArray* out = nullptr;
  VArray* rk_arr = nullptr;
  int32_t off = 0, out_off = 0, rounds = 0;
  if (!AesBlockArgs(state, self, args, n, &in, &off, &out, &out_off, &rk_arr, &rounds, ok)) {
    return Value{};
  }
  const uint8_t* inp = in->data() + off;
  uint8_t* outp = out->data() + out_off;
  const int32_t* rk = IntArrayData(rk_arr);
  uint8_t st[16];
  for (int i = 0; i < 16; i++) st[i] = inp[i];
  AesAddRoundKey(st, rk, 0);
  for (int round = 1; round <= rounds; round++) {
    for (int i = 0; i < 16; i++) st[i] = kAesSbox[st[i]];
    uint8_t t = st[1]; st[1] = st[5]; st[5] = st[9]; st[9] = st[13]; st[13] = t;
    t = st[2]; st[2] = st[10]; st[10] = t;
    t = st[6]; st[6] = st[14]; st[14] = t;
    t = st[15]; st[15] = st[11]; st[11] = st[7]; st[7] = st[3]; st[3] = t;
    if (round != rounds) {
      for (int c = 0; c < 4; c++) {
        const int i = 4 * c;
        const uint8_t a0 = st[i], a1 = st[i + 1], a2 = st[i + 2], a3 = st[i + 3];
        st[i] = AesMul(a0, 2) ^ AesMul(a1, 3) ^ a2 ^ a3;
        st[i + 1] = a0 ^ AesMul(a1, 2) ^ AesMul(a2, 3) ^ a3;
        st[i + 2] = a0 ^ a1 ^ AesMul(a2, 2) ^ AesMul(a3, 3);
        st[i + 3] = AesMul(a0, 3) ^ a1 ^ a2 ^ AesMul(a3, 2);
      }
    }
    AesAddRoundKey(st, rk, round);
  }
  for (int i = 0; i < 16; i++) outp[i] = st[i];
  return Value{};
}

Value AesDecryptBlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  VArray* in = nullptr;
  VArray* out = nullptr;
  VArray* rk_arr = nullptr;
  int32_t off = 0, out_off = 0, rounds = 0;
  if (!AesBlockArgs(state, self, args, n, &in, &off, &out, &out_off, &rk_arr, &rounds, ok)) {
    return Value{};
  }
  const uint8_t* inp = in->data() + off;
  uint8_t* outp = out->data() + out_off;
  const int32_t* rk = IntArrayData(rk_arr);
  const uint8_t* inv_sbox = AesInvSbox();
  uint8_t st[16];
  for (int i = 0; i < 16; i++) st[i] = inp[i];
  AesAddRoundKey(st, rk, rounds);
  for (int round = rounds - 1; round >= 0; round--) {
    uint8_t t = st[13]; st[13] = st[9]; st[9] = st[5]; st[5] = st[1]; st[1] = t;
    t = st[2]; st[2] = st[10]; st[10] = t;
    t = st[6]; st[6] = st[14]; st[14] = t;
    t = st[3]; st[3] = st[7]; st[7] = st[11]; st[11] = st[15]; st[15] = t;
    for (int i = 0; i < 16; i++) st[i] = inv_sbox[st[i]];
    AesAddRoundKey(st, rk, round);
    if (round != 0) {
      for (int c = 0; c < 4; c++) {
        const int i = 4 * c;
        const uint8_t a0 = st[i], a1 = st[i + 1], a2 = st[i + 2], a3 = st[i + 3];
        st[i] = AesMul(a0, 14) ^ AesMul(a1, 11) ^ AesMul(a2, 13) ^ AesMul(a3, 9);
        st[i + 1] = AesMul(a0, 9) ^ AesMul(a1, 14) ^ AesMul(a2, 11) ^ AesMul(a3, 13);
        st[i + 2] = AesMul(a0, 13) ^ AesMul(a1, 9) ^ AesMul(a2, 14) ^ AesMul(a3, 11);
        st[i + 3] = AesMul(a0, 11) ^ AesMul(a1, 13) ^ AesMul(a2, 9) ^ AesMul(a3, 14);
      }
    }
  }
  for (int i = 0; i < 16; i++) outp[i] = st[i];
  return Value{};
}

bool MethodMatches(const VMethod& m, const char* name, const std::vector<std::string>& params,
                   const char* ret) {
  return m.name == name && m.return_type == ret && m.param_types == params;
}

void AddSyntheticVirtualMethod(VClass* klass, const char* name,
                               const std::vector<std::string>& params, const char* ret,
                               const char* shorty, IntrinsicFn fn) {
  for (VMethod& m : klass->virtual_methods) {
    if (m.name == name && m.return_type == ret && m.param_types == params) {
      if (m.native_fn == nullptr) m.native_fn = ToIntrinsicSlot(fn);
      return;
    }
  }
  VMethod m;
  m.declaring = klass;
  m.name = name;
  m.shorty = shorty;
  m.param_types = params;
  m.return_type = ret;
  m.access_flags = 0x0001;  // public
  m.native_fn = ToIntrinsicSlot(fn);
  klass->virtual_methods.push_back(std::move(m));
}

void BindMethod(VClass* klass, const char* name, const std::vector<std::string>& params,
                const char* ret, IntrinsicFn fn) {
  if (klass == nullptr) return;
  auto bind = [&](VMethod& m) {
    if (m.native_fn != nullptr) return;
    if (!MethodMatches(m, name, params, ret)) return;
    m.native_fn = ToIntrinsicSlot(fn);
  };
  for (VMethod& m : klass->direct_methods) bind(m);
  for (VMethod& m : klass->virtual_methods) bind(m);
}

}  // namespace

void BindRuntimeDexIntrinsicsForClass(VClass* klass) {
  if (klass == nullptr || klass->dex_file == nullptr) return;
  const std::string& desc = klass->descriptor;
  if (desc == "Ljava/util/zip/CRC32;") {
    BindMethod(klass, "update", {"I"}, "V", Crc32UpdateInt);
    BindMethod(klass, "update", {"[B"}, "V", Crc32UpdateBytesI);
    BindMethod(klass, "update", {"[B", "I", "I"}, "V", Crc32UpdateBytesRange);
    BindMethod(klass, "getValue", {}, "J", Crc32GetValue);
    BindMethod(klass, "reset", {}, "V", Crc32Reset);
  } else if (desc == "Ljava/math/BigInteger;") {
    BindMethod(klass, "implMulAdd", {"[I", "[I", "I", "I", "I"}, "I", BigIntImplMulAdd);
    BindMethod(klass, "implMultiplyToLen", {"[I", "I", "[I", "I", "[I"}, "[I",
               BigIntImplMultiplyToLen);
  } else if (desc == "Lsun/security/provider/AesCipherSpi;") {
    BindMethod(klass, "encryptBlock", {"[B", "I", "[B", "I"}, "V", AesEncryptBlock);
    BindMethod(klass, "decryptBlock", {"[B", "I", "[B", "I"}, "V", AesDecryptBlock);
  } else if (desc == "Ljava/lang/CharacterDataLatin1;") {
    BindMethod(klass, "rangeLookup", {"[I", "I", "I"}, "I", CharRangeLookup);
    BindMethod(klass, "mapLookup", {"[I", "I"}, "I", CharMapLookup);
    BindMethod(klass, "boolLookup", {"[I", "I"}, "Z", CharBoolLookup);
  } else if (desc == "Ljava/nio/DirectByteBuffer;") {
    BindMethod(klass, "get", {}, "B", DirectBufGet);
    BindMethod(klass, "get", {"I"}, "B", DirectBufGetIndex);
    BindMethod(klass, "put", {"B"}, "Ljava/nio/ByteBuffer;", DirectBufPut);
    BindMethod(klass, "put", {"I", "B"}, "Ljava/nio/ByteBuffer;", DirectBufPutIndex);
    AddSyntheticVirtualMethod(klass, "get", {"[B", "I", "I"}, "Ljava/nio/ByteBuffer;", "LLII",
                               DirectBufGetBytes);
    AddSyntheticVirtualMethod(klass, "put", {"[B", "I", "I"}, "Ljava/nio/ByteBuffer;", "LLII",
                               DirectBufPutBytes);
  }
}

}  // namespace nestvm::runtime
