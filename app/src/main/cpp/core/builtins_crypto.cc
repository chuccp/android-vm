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


// BigInteger Montgomery / squaring native fast paths（JDK 同构实现）。
// runtime-lib BigInteger 的 oddModPow 在 RSA 解密/签名链路里频繁调用
// implMontgomeryMultiply / implMontgomerySquare / montReduce / squareToLen；
// 原实现在 guest 里解释执行，逐步拆成 C++ 后与 implMulAdd/multiplyToLen 一致。

inline int32_t BigIntMulAddRaw(int32_t* out, int out_len, const int32_t* in, int in_len,
                               int offset, int len, int32_t k) {
  if (len <= 0) return 0;
  uint64_t k_long = static_cast<uint32_t>(k);
  uint64_t carry = 0;
  int o = out_len - offset - 1;
  for (int j = len - 1; j >= 0; --j) {
    uint64_t product = static_cast<uint64_t>(static_cast<uint32_t>(in[j])) * k_long +
                       static_cast<uint32_t>(out[o]) + carry;
    out[o--] = static_cast<int32_t>(static_cast<uint32_t>(product));
    carry = product >> 32;
  }
  return static_cast<int32_t>(static_cast<uint32_t>(carry));
}

inline int32_t BigIntAddOneRaw(int32_t* a, int a_len, int offset, int mlen, int32_t carry) {
  int idx = a_len - 1 - mlen - offset;
  uint64_t t = static_cast<uint64_t>(static_cast<uint32_t>(a[idx])) +
               static_cast<uint32_t>(carry);
  a[idx] = static_cast<int32_t>(static_cast<uint32_t>(t));
  if ((t >> 32) == 0) return 0;
  while (--mlen >= 0) {
    if (--idx < 0) return 1;
    uint32_t v = static_cast<uint32_t>(a[idx]) + 1u;
    a[idx] = static_cast<int32_t>(v);
    if (v != 0) return 0;
  }
  return 1;
}

inline int32_t BigIntSubN(int32_t* a, const int32_t* b, int len) {
  int64_t sum = 0;
  while (--len >= 0) {
    sum = static_cast<int64_t>(static_cast<uint32_t>(a[len])) -
          static_cast<int64_t>(static_cast<uint32_t>(b[len])) + (sum >> 32);
    a[len] = static_cast<int32_t>(static_cast<uint32_t>(sum));
  }
  return static_cast<int32_t>(sum >> 32);
}

inline int BigIntCmpToLen(const int32_t* a, const int32_t* b, int len) {
  for (int i = 0; i < len; ++i) {
    uint32_t x = static_cast<uint32_t>(a[i]);
    uint32_t y = static_cast<uint32_t>(b[i]);
    if (x < y) return -1;
    if (x > y) return 1;
  }
  return 0;
}

void BigIntPrimitiveLeftShift(int32_t* a, int len, int n) {
  if (len == 0 || n == 0) return;
  int n2 = 32 - n;
  for (int i = 0, c = a[0], m = len - 1; i < m; ++i) {
    int b = c;
    c = a[i + 1];
    a[i] = static_cast<int32_t>((static_cast<uint32_t>(b) << n) |
                                (static_cast<uint32_t>(c) >> n2));
  }
  a[len - 1] = static_cast<int32_t>(static_cast<uint32_t>(a[len - 1]) << n);
}

VArray* BigIntAllocIntArray(VMState& state, int n) {
  if (state.linker == nullptr) return nullptr;
  VClass* arr_cls = state.linker->FindClass("[I");
  if (arr_cls == nullptr) return nullptr;
  return state.linker->AllocArray(arr_cls, n);
}

void BigIntSquareToLenRaw(int32_t* x, int len, int32_t* z, int zlen) {
  int32_t last = 0;
  for (int j = 0, i = 0; j < len; ++j) {
    uint64_t piece = static_cast<uint32_t>(x[j]);
    uint64_t product = piece * piece;
    z[i++] = static_cast<int32_t>((static_cast<uint32_t>(last) << 31) |
                                  static_cast<uint32_t>(product >> 33));
    z[i++] = static_cast<int32_t>(static_cast<uint32_t>(product >> 1));
    last = static_cast<int32_t>(static_cast<uint32_t>(product));
  }
  for (int i = len, offset = 1; i > 0; --i, offset += 2) {
    int32_t t = x[i - 1];
    int32_t carry = BigIntMulAddRaw(z, zlen, x, len, offset, i - 1, t);
    BigIntAddOneRaw(z, zlen, offset - 1, i, carry);
  }
  BigIntPrimitiveLeftShift(z, zlen, 1);
  z[zlen - 1] |= x[len - 1] & 1;
}

bool BigIntSquareToLenChecked(VMState& state, VArray* x, int len, VArray* z,
                              bool allow_alloc, VArray** out, bool* ok) {
  if (ok) *ok = true;
  if (x == nullptr) {
    ThrowNpe(state, "x == null");
    if (ok) *ok = false;
    return false;
  }
  if (len < 1 || len > x->length) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "invalid input length");
    if (ok) *ok = false;
    return false;
  }
  int zlen = len << 1;
  if ((z == nullptr || z->length < zlen) && allow_alloc) {
    z = BigIntAllocIntArray(state, zlen);
    if (z == nullptr) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "BigInteger square");
      if (ok) *ok = false;
      return false;
    }
  }
  if (z == nullptr || zlen > z->length) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "input length out of bound");
    if (ok) *ok = false;
    return false;
  }
  BigIntSquareToLenRaw(IntArrayData(x), len, IntArrayData(z), zlen);
  *out = z;
  return true;
}

Value BigIntSquareToLen(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (ok) *ok = true;
  if (n < 3) return Value{};
  VArray* x = args[0].ref != nullptr ? reinterpret_cast<VArray*>(args[0].ref) : nullptr;
  int len = args[1].i;
  VArray* z = args[2].ref != nullptr ? reinterpret_cast<VArray*>(args[2].ref) : nullptr;
  VArray* out = nullptr;
  if (!BigIntSquareToLenChecked(state, x, len, z, true, &out, ok)) return Value{};
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(out);
  return r;
}

Value BigIntImplSquareToLen(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (ok) *ok = true;
  if (n < 4) return Value{};
  VArray* x = args[0].ref != nullptr ? reinterpret_cast<VArray*>(args[0].ref) : nullptr;
  int len = args[1].i;
  VArray* z = args[2].ref != nullptr ? reinterpret_cast<VArray*>(args[2].ref) : nullptr;
  int zlen = args[3].i;
  if (x == nullptr || z == nullptr || len < 1 || len > x->length || zlen < len * 2 ||
      zlen > z->length) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "invalid input length");
    if (ok) *ok = false;
    return Value{};
  }
  BigIntSquareToLenRaw(IntArrayData(x), len, IntArrayData(z), zlen);
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(z);
  return r;
}

Value BigIntMontReduce(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  if (ok) *ok = true;
  if (n < 4) return Value{};
  if (args[0].ref == nullptr || args[1].ref == nullptr) {
    ThrowNpe(state, "BigInteger montReduce null");
    if (ok) *ok = false;
    return Value{};
  }
  VArray* nv = reinterpret_cast<VArray*>(args[0].ref);
  VArray* mod = reinterpret_cast<VArray*>(args[1].ref);
  int mlen = args[2].i;
  int32_t inv = args[3].i;
  if (mlen < 1 || mlen > mod->length || mlen > nv->length) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "montReduce length");
    if (ok) *ok = false;
    return Value{};
  }
  int32_t* np = IntArrayData(nv);
  const int32_t* mp = IntArrayData(mod);
  int32_t c = 0;
  int len = mlen;
  int offset = 0;
  do {
    int32_t nEnd = np[nv->length - 1 - offset];
    int32_t carry = BigIntMulAddRaw(np, nv->length, mp, mlen, offset, mlen,
                                    static_cast<int32_t>(static_cast<uint32_t>(inv) *
                                                         static_cast<uint32_t>(nEnd)));
    c += BigIntAddOneRaw(np, nv->length, offset, mlen, carry);
    ++offset;
  } while (--len > 0);
  while (c > 0) c += BigIntSubN(np, mp, mlen);
  while (BigIntCmpToLen(np, mp, mlen) >= 0) BigIntSubN(np, mp, mlen);
  Value r{};
  r.ref = args[0].ref;
  return r;
}

Value BigIntImplMontgomeryMultiply(VMState& state, VObject* self, const Value* args,
                                   size_t n, bool* ok) {
  if (ok) *ok = true;
  if (n < 6) return Value{};
  VArray* a = args[0].ref != nullptr ? reinterpret_cast<VArray*>(args[0].ref) : nullptr;
  VArray* b = args[1].ref != nullptr ? reinterpret_cast<VArray*>(args[1].ref) : nullptr;
  VArray* mod = args[2].ref != nullptr ? reinterpret_cast<VArray*>(args[2].ref) : nullptr;
  int len = args[3].i;
  int32_t inv = static_cast<int32_t>(static_cast<uint32_t>(args[4].l));
  VArray* product = args[5].ref != nullptr ? reinterpret_cast<VArray*>(args[5].ref) : nullptr;
  if (a == nullptr || b == nullptr || mod == nullptr || len < 1) {
    ThrowNpe(state, "BigInteger montgomery null");
    if (ok) *ok = false;
    return Value{};
  }
  Value margs[5];
  margs[0].ref = args[0].ref;
  margs[1].i = len;
  margs[2].ref = args[1].ref;
  margs[3].i = len;
  margs[4].ref = args[5].ref;
  Value prod = BigIntImplMultiplyToLen(state, nullptr, margs, 5, ok);
  if (ok != nullptr && !*ok) return Value{};
  if (prod.ref == nullptr) {
    ThrowNpe(state, "BigInteger montgomery product null");
    if (ok) *ok = false;
    return Value{};
  }
  Value red_args[4];
  red_args[0] = prod;
  red_args[1].ref = args[2].ref;
  red_args[2].i = len;
  red_args[3].i = inv;
  return BigIntMontReduce(state, nullptr, red_args, 4, ok);
}

Value BigIntImplMontgomerySquare(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok) {
  if (ok) *ok = true;
  if (n < 5) return Value{};
  VArray* a = args[0].ref != nullptr ? reinterpret_cast<VArray*>(args[0].ref) : nullptr;
  VArray* mod = args[1].ref != nullptr ? reinterpret_cast<VArray*>(args[1].ref) : nullptr;
  int len = args[2].i;
  int32_t inv = static_cast<int32_t>(static_cast<uint32_t>(args[3].l));
  VArray* product = args[4].ref != nullptr ? reinterpret_cast<VArray*>(args[4].ref) : nullptr;
  if (a == nullptr || mod == nullptr || len < 1) {
    ThrowNpe(state, "BigInteger montgomery square null");
    if (ok) *ok = false;
    return Value{};
  }
  VArray* out = nullptr;
  if (!BigIntSquareToLenChecked(state, a, len, product, true, &out, ok)) {
    return Value{};
  }
  Value red_args[4];
  red_args[0].ref = reinterpret_cast<ObjHeader*>(out);
  red_args[1].ref = args[1].ref;
  red_args[2].i = len;
  red_args[3].i = inv;
  return BigIntMontReduce(state, nullptr, red_args, 4, ok);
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

inline uint8_t AesXtime(uint8_t a) {
  return static_cast<uint8_t>((a << 1) ^ ((a & 0x80u) ? 0x1bu : 0u));
}
inline uint8_t AesSlowMul(uint8_t a, uint8_t b) {
  uint8_t r = 0;
  while (b != 0) {
    if (b & 1u) r ^= a;
    a = AesXtime(a);
    b >>= 1;
  }
  return r;
}

struct AesTables {
  uint8_t inv_sbox[256];
  uint8_t mul2[256];
  uint8_t mul3[256];
  uint8_t mul9[256];
  uint8_t mul11[256];
  uint8_t mul13[256];
  uint8_t mul14[256];
};

const AesTables& AesT() {
  static const AesTables t = [] {
    AesTables v{};
    for (int i = 0; i < 256; i++) {
      v.inv_sbox[kAesSbox[i]] = static_cast<uint8_t>(i);
      const uint8_t a = static_cast<uint8_t>(i);
      v.mul2[i] = AesSlowMul(a, 2);
      v.mul3[i] = AesSlowMul(a, 3);
      v.mul9[i] = AesSlowMul(a, 9);
      v.mul11[i] = AesSlowMul(a, 11);
      v.mul13[i] = AesSlowMul(a, 13);
      v.mul14[i] = AesSlowMul(a, 14);
    }
    return v;
  }();
  return t;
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

struct AesShape {
  VClass* klass = nullptr;
  VField* round_keys = nullptr;
  VField* rounds = nullptr;
  VField* mode = nullptr;
  VField* padding = nullptr;
  VField* iv = nullptr;
};

const AesShape* AesShapeFor(VClass* klass) {
  static thread_local AesShape cache[4];
  static size_t cursor = 0;
  for (auto& e : cache) if (e.klass == klass) return &e;
  VField* rk = object_access::FindInstanceFieldLit(klass, "roundKeys");
  VField* rnd = object_access::FindInstanceFieldLit(klass, "rounds");
  VField* mode = object_access::FindInstanceFieldLit(klass, "mode");
  VField* padding = object_access::FindInstanceFieldLit(klass, "padding");
  VField* iv = object_access::FindInstanceFieldLit(klass, "iv");
  if (rk == nullptr || rnd == nullptr || mode == nullptr || padding == nullptr ||
      iv == nullptr) {
    return nullptr;
  }
  AesShape& slot = cache[cursor++ % 4];
  slot = AesShape{klass, rk, rnd, mode, padding, iv};
  return &slot;
}

bool AesReadCipher(VMState& state, VObject* self, const AesShape** out_shape,
                   const int32_t** out_rk, int32_t* out_rounds, bool* ok) {
  if (self == nullptr || self->klass == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "AES cipher null");
    if (ok) *ok = false;
    return false;
  }
  const AesShape* shape = AesShapeFor(self->klass);
  if (shape == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "AES layout");
    if (ok) *ok = false;
    return false;
  }
  ObjHeader* rk_ref = object_access::GetRefField(self, shape->round_keys->offset);
  if (rk_ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "AES roundKeys null");
    if (ok) *ok = false;
    return false;
  }
  *out_shape = shape;
  *out_rk = IntArrayData(reinterpret_cast<VArray*>(rk_ref));
  *out_rounds = object_access::GetIField(self, shape->rounds->offset);
  return true;
}

void AesEncryptRaw(const uint8_t* inp, uint8_t* outp, const int32_t* rk, int rounds) {
  const AesTables& T = AesT();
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
        st[i] = T.mul2[a0] ^ T.mul3[a1] ^ a2 ^ a3;
        st[i + 1] = a0 ^ T.mul2[a1] ^ T.mul3[a2] ^ a3;
        st[i + 2] = a0 ^ a1 ^ T.mul2[a2] ^ T.mul3[a3];
        st[i + 3] = T.mul3[a0] ^ a1 ^ a2 ^ T.mul2[a3];
      }
    }
    AesAddRoundKey(st, rk, round);
  }
  for (int i = 0; i < 16; i++) outp[i] = st[i];
}

void AesDecryptRaw(const uint8_t* inp, uint8_t* outp, const int32_t* rk, int rounds) {
  const AesTables& T = AesT();
  uint8_t st[16];
  for (int i = 0; i < 16; i++) st[i] = inp[i];
  AesAddRoundKey(st, rk, rounds);
  for (int round = rounds - 1; round >= 0; round--) {
    uint8_t t = st[13]; st[13] = st[9]; st[9] = st[5]; st[5] = st[1]; st[1] = t;
    t = st[2]; st[2] = st[10]; st[10] = t;
    t = st[6]; st[6] = st[14]; st[14] = t;
    t = st[3]; st[3] = st[7]; st[7] = st[11]; st[11] = st[15]; st[15] = t;
    for (int i = 0; i < 16; i++) st[i] = T.inv_sbox[st[i]];
    AesAddRoundKey(st, rk, round);
    if (round != 0) {
      for (int c = 0; c < 4; c++) {
        const int i = 4 * c;
        const uint8_t a0 = st[i], a1 = st[i + 1], a2 = st[i + 2], a3 = st[i + 3];
        st[i] = T.mul14[a0] ^ T.mul11[a1] ^ T.mul13[a2] ^ T.mul9[a3];
        st[i + 1] = T.mul9[a0] ^ T.mul14[a1] ^ T.mul11[a2] ^ T.mul13[a3];
        st[i + 2] = T.mul13[a0] ^ T.mul9[a1] ^ T.mul14[a2] ^ T.mul11[a3];
        st[i + 3] = T.mul11[a0] ^ T.mul13[a1] ^ T.mul9[a2] ^ T.mul14[a3];
      }
    }
  }
  for (int i = 0; i < 16; i++) outp[i] = st[i];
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
  const AesShape* shape = nullptr;
  const int32_t* rk_data = nullptr;
  int32_t rnd = 0;
  if (!AesReadCipher(state, self, &shape, &rk_data, &rnd, ok)) return false;
  ObjHeader* rk_ref = object_access::GetRefField(self, shape->round_keys->offset);
  *rk = reinterpret_cast<VArray*>(rk_ref);
  *rounds = rnd;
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
  AesEncryptRaw(in->data() + off, out->data() + out_off, IntArrayData(rk_arr), rounds);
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
  AesDecryptRaw(in->data() + off, out->data() + out_off, IntArrayData(rk_arr), rounds);
  return Value{};
}

bool AesStrEqualsCI(VString* s, const char* lit) {
  if (s == nullptr || lit == nullptr) return lit == nullptr;
  const size_t n = std::strlen(lit);
  if (static_cast<size_t>(s->length) != n) return false;
  const uint16_t* ch = s->chars();
  for (size_t i = 0; i < n; i++) {
    uint16_t c = ch[i];
    if (c >= 'A' && c <= 'Z') c = static_cast<uint16_t>(c - 'A' + 'a');
    char l = lit[i];
    if (l >= 'A' && l <= 'Z') l = static_cast<char>(l - 'A' + 'a');
    if (c != static_cast<uint16_t>(static_cast<unsigned char>(l))) return false;
  }
  return true;
}

VArray* AesAllocBytes(VMState& state, int32_t length) {
  VClass* cls = CachedByteArrayClass(state);
  if (cls == nullptr || state.linker == nullptr || length < 0) return nullptr;
  return state.linker->AllocArray(cls, length);
}

bool AesUnpadPkcs(VMState& state, VArray* out, int32_t* out_len, bool* ok) {
  const int32_t len = out->length;
  if (len == 0) {
    state.ThrowNew("Ljavax/crypto/BadPaddingException;", "bad PKCS5 padding");
    if (ok) *ok = false;
    return false;
  }
  const uint8_t* p = out->data();
  const int32_t pad = p[len - 1];
  if (pad < 1 || pad > 16 || pad > len) {
    state.ThrowNew("Ljavax/crypto/BadPaddingException;", "bad PKCS5 padding");
    if (ok) *ok = false;
    return false;
  }
  for (int32_t i = len - pad; i < len; i++) {
    if (p[i] != pad) {
      state.ThrowNew("Ljavax/crypto/BadPaddingException;", "bad PKCS5 padding");
      if (ok) *ok = false;
      return false;
    }
  }
  *out_len = len - pad;
  return true;
}

Value AesCrypt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (n < 2) { if (ok) *ok = false; return Value{}; }
  if (args[0].ref == nullptr) {
    ThrowNpe(state, "input == null");
    if (ok) *ok = false;
    return Value{};
  }
  VArray* input = reinterpret_cast<VArray*>(args[0].ref);
  const bool encrypt = args[1].i != 0;
  const AesShape* shape = nullptr;
  const int32_t* rk = nullptr;
  int32_t rounds = 0;
  if (!AesReadCipher(state, self, &shape, &rk, &rounds, ok)) return Value{};

  VString* mode_s = static_cast<VString*>(object_access::GetRefField(self, shape->mode->offset));
  VString* pad_s = static_cast<VString*>(object_access::GetRefField(self, shape->padding->offset));
  const bool pkcs = !AesStrEqualsCI(pad_s, "NoPadding");
  const bool cfb = AesStrEqualsCI(mode_s, "CFB") || AesStrEqualsCI(mode_s, "CFB8");
  const bool cfb8 = AesStrEqualsCI(mode_s, "CFB8");
  const bool cbc = AesStrEqualsCI(mode_s, "CBC");

  VArray* iv_arr = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->iv->offset));
  const int32_t in_len = input->length;

  // CFB/CFB8 分支（与 cryptCfb 等价）
  if (cfb) {
    if (!encrypt && pkcs && (in_len == 0 || (in_len % 16) != 0)) {
      state.ThrowNew("Ljava/lang/IllegalBlockSizeException;", "input not block aligned");
      if (ok) *ok = false;
      return Value{};
    }
    if (iv_arr == nullptr || iv_arr->length != 16) {
      state.ThrowNew("Ljava/lang/IllegalStateException;", "CFB IV missing");
      if (ok) *ok = false;
      return Value{};
    }
    int32_t data_len = in_len;
    VArray* data = input;
    if (encrypt && pkcs) {
      const int32_t pad = 16 - (in_len % 16);
      data_len = in_len + pad;
      data = AesAllocBytes(state, data_len);
      if (data == nullptr) {
        state.ThrowNew("Ljava/lang/OutOfMemoryError;", "AES crypt");
        if (ok) *ok = false;
        return Value{};
      }
      if (in_len > 0) std::memcpy(data->data(), input->data(), static_cast<size_t>(in_len));
      std::memset(data->data() + in_len, pad, static_cast<size_t>(pad));
    }
    VArray* out_arr = AesAllocBytes(state, data_len);
    if (out_arr == nullptr) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "AES crypt");
      if (ok) *ok = false;
      return Value{};
    }
    uint8_t reg[16];
    std::memcpy(reg, iv_arr->data(), 16);
    const uint8_t* dp = data->data();
    uint8_t* op = out_arr->data();
    const int seg = cfb8 ? 1 : 16;
    int32_t off = 0;
    while (off < data_len) {
      uint8_t ks[16];
      AesEncryptRaw(reg, ks, rk, rounds);
      int m = data_len - off;
      if (m > seg) m = seg;
      if (encrypt) {
        for (int i = 0; i < m; i++) op[off + i] = static_cast<uint8_t>(dp[off + i] ^ ks[i]);
        if (m >= 16) {
          std::memcpy(reg, op + off, 16);
        } else {
          std::memmove(reg, reg + m, static_cast<size_t>(16 - m));
          std::memcpy(reg + (16 - m), op + off, static_cast<size_t>(m));
        }
      } else {
        for (int i = 0; i < m; i++) op[off + i] = static_cast<uint8_t>(dp[off + i] ^ ks[i]);
        if (m >= 16) {
          std::memcpy(reg, dp + off, 16);
        } else {
          std::memmove(reg, reg + m, static_cast<size_t>(16 - m));
          std::memcpy(reg + (16 - m), dp + off, static_cast<size_t>(m));
        }
      }
      off += m;
    }
    int32_t out_len = data_len;
    if (!encrypt && pkcs) {
      if (!AesUnpadPkcs(state, out_arr, &out_len, ok)) return Value{};
      if (out_len != data_len) {
        VArray* trimmed = AesAllocBytes(state, out_len);
        if (trimmed == nullptr) {
          state.ThrowNew("Ljava/lang/OutOfMemoryError;", "AES crypt");
          if (ok) *ok = false;
          return Value{};
        }
        if (out_len > 0) std::memcpy(trimmed->data(), out_arr->data(), static_cast<size_t>(out_len));
        out_arr = trimmed;
      }
    }
    Value r{};
    r.ref = reinterpret_cast<ObjHeader*>(out_arr);
    return r;
  }

  // ECB / CBC 分支
  VArray* data = input;
  int32_t data_len = in_len;
  if (encrypt) {
    if (pkcs) {
      const int32_t pad = 16 - (in_len % 16);
      data_len = in_len + pad;
      data = AesAllocBytes(state, data_len);
      if (data == nullptr) {
        state.ThrowNew("Ljava/lang/OutOfMemoryError;", "AES crypt");
        if (ok) *ok = false;
        return Value{};
      }
      if (in_len > 0) std::memcpy(data->data(), input->data(), static_cast<size_t>(in_len));
      std::memset(data->data() + in_len, pad, static_cast<size_t>(pad));
    } else if ((in_len % 16) != 0) {
      state.ThrowNew("Ljava/lang/IllegalBlockSizeException;", "input not block aligned");
      if (ok) *ok = false;
      return Value{};
    }
  } else {
    if (in_len == 0 || (in_len % 16) != 0) {
      state.ThrowNew("Ljava/lang/IllegalBlockSizeException;", "input not block aligned");
      if (ok) *ok = false;
      return Value{};
    }
  }
  uint8_t chain[16] = {};
  if (cbc) {
    if (iv_arr == nullptr || iv_arr->length != 16) {
      state.ThrowNew("Ljava/lang/IllegalStateException;", "CBC IV missing");
      if (ok) *ok = false;
      return Value{};
    }
    std::memcpy(chain, iv_arr->data(), 16);
  }
  VArray* out_arr = AesAllocBytes(state, data_len);
  if (out_arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "AES crypt");
    if (ok) *ok = false;
    return Value{};
  }
  const uint8_t* dp = data->data();
  uint8_t* op = out_arr->data();
  for (int32_t off = 0; off < data_len; off += 16) {
    if (encrypt) {
      uint8_t block[16];
      if (cbc) {
        for (int i = 0; i < 16; i++) block[i] = static_cast<uint8_t>(dp[off + i] ^ chain[i]);
      } else {
        std::memcpy(block, dp + off, 16);
      }
      AesEncryptRaw(block, op + off, rk, rounds);
      if (cbc) std::memcpy(chain, op + off, 16);
    } else {
      uint8_t ct[16], block[16];
      std::memcpy(ct, dp + off, 16);
      AesDecryptRaw(ct, block, rk, rounds);
      if (cbc) {
        for (int i = 0; i < 16; i++) op[off + i] = static_cast<uint8_t>(block[i] ^ chain[i]);
        std::memcpy(chain, ct, 16);
      } else {
        std::memcpy(op + off, block, 16);
      }
    }
  }
  int32_t out_len = data_len;
  if (!encrypt && pkcs) {
    if (!AesUnpadPkcs(state, out_arr, &out_len, ok)) return Value{};
    if (out_len != data_len) {
      VArray* trimmed = AesAllocBytes(state, out_len);
      if (trimmed == nullptr) {
        state.ThrowNew("Ljava/lang/OutOfMemoryError;", "AES crypt");
        if (ok) *ok = false;
        return Value{};
      }
      if (out_len > 0) std::memcpy(trimmed->data(), out_arr->data(), static_cast<size_t>(out_len));
      out_arr = trimmed;
    }
  }
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(out_arr);
  return r;
}

}  // namespace

bool BindRuntimeCryptoIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/util/zip/CRC32;") {
    BindMethod(klass, "update", {"I"}, "V", Crc32UpdateInt);
    BindMethod(klass, "update", {"[B"}, "V", Crc32UpdateBytesI);
    BindMethod(klass, "update", {"[B", "I", "I"}, "V", Crc32UpdateBytesRange);
    BindMethod(klass, "getValue", {}, "J", Crc32GetValue);
    BindMethod(klass, "reset", {}, "V", Crc32Reset);
    return true;
  }
  if (desc == "Ljava/math/BigInteger;") {
    BindMethod(klass, "implMulAdd", {"[I", "[I", "I", "I", "I"}, "I", BigIntImplMulAdd);
    BindMethod(klass, "implMultiplyToLen", {"[I", "I", "[I", "I", "[I"}, "[I",
               BigIntImplMultiplyToLen);
    BindMethod(klass, "squareToLen", {"[I", "I", "[I"}, "[I", BigIntSquareToLen);
    BindMethod(klass, "implSquareToLen", {"[I", "I", "[I", "I"}, "[I",
               BigIntImplSquareToLen);
    BindMethod(klass, "montReduce", {"[I", "[I", "I", "I"}, "[I", BigIntMontReduce);
    BindMethod(klass, "implMontgomeryMultiply", {"[I", "[I", "[I", "I", "J", "[I"}, "[I",
               BigIntImplMontgomeryMultiply);
    BindMethod(klass, "implMontgomerySquare", {"[I", "[I", "I", "J", "[I"}, "[I",
               BigIntImplMontgomerySquare);
    return true;
  }
  if (desc == "Lsun/security/provider/AesCipherSpi;") {
    BindMethod(klass, "encryptBlock", {"[B", "I", "[B", "I"}, "V", AesEncryptBlock);
    BindMethod(klass, "decryptBlock", {"[B", "I", "[B", "I"}, "V", AesDecryptBlock);
    BindMethod(klass, "crypt", {"[B", "Z"}, "[B", AesCrypt);
    return true;
  }
  return false;
}
}  // namespace nestvm::runtime
