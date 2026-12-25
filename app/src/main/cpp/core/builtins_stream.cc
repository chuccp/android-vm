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

// ---- java.io.InputStreamReader.decodeUtf8 ----
// runtime-lib 的 InputStreamReader 原来在 Java 中逐字节、逐字符调用 append()，
// 解释执行下 JSON/HTML 响应解码每秒只能处理几十 KB，且长期占满后台线程并
// 抢占单核 UI 线程。此处按原 decodeUtf8 状态机做等价 native 批量解码（含
// 跨 read 的半个多字节序列、非法序列替换 U+FFFD、字符缓冲翻倍增长语义）。
struct IsrCache {
  VClass* klass = nullptr;
  VField* bytes = nullptr;
  VField* byte_offset = nullptr;
  VField* byte_limit = nullptr;
  VField* characters = nullptr;
  VField* character_limit = nullptr;
  VField* eof = nullptr;
};

inline bool IsrFields(VObject* self, IsrCache** out) {
  static thread_local IsrCache c;
  if (c.klass != self->klass) {
    c.klass = self->klass;
    c.bytes = object_access::FindInstanceFieldLit(self->klass, "bytes");
    c.byte_offset = object_access::FindInstanceFieldLit(self->klass, "byteOffset");
    c.byte_limit = object_access::FindInstanceFieldLit(self->klass, "byteLimit");
    c.characters = object_access::FindInstanceFieldLit(self->klass, "characters");
    c.character_limit = object_access::FindInstanceFieldLit(self->klass, "characterLimit");
    c.eof = object_access::FindInstanceFieldLit(self->klass, "eof");
  }
  if (c.bytes == nullptr || c.byte_offset == nullptr || c.byte_limit == nullptr ||
      c.characters == nullptr || c.character_limit == nullptr || c.eof == nullptr) {
    return false;
  }
  *out = &c;
  return true;
}

Value IsrDecodeUtf8(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  IsrCache* f = nullptr;
  if (self == nullptr || !IsrFields(self, &f)) {
    if (ok) *ok = false;
    return Value{};
  }
  VArray* bytes_arr =
      reinterpret_cast<VArray*>(object_access::GetRefField(self, f->bytes->offset));
  VArray* out_arr =
      reinterpret_cast<VArray*>(object_access::GetRefField(self, f->characters->offset));
  if (bytes_arr == nullptr) {
    if (ok) *ok = false;
    return Value{};
  }
  int32_t byte_offset = object_access::GetIField(self, f->byte_offset->offset);
  const int32_t byte_limit = object_access::GetIField(self, f->byte_limit->offset);
  int32_t out_len = object_access::GetIField(self, f->character_limit->offset);
  const bool eof = object_access::GetIField(self, f->eof->offset) != 0;
  const uint8_t* bp = reinterpret_cast<const uint8_t*>(bytes_arr->data());
  int32_t out_cap = out_arr != nullptr ? out_arr->length : 0;
  if (out_arr == nullptr) {
    VClass* arr_cls = state.linker != nullptr && state.linker->PrimitiveClass('C') != nullptr
                          ? state.linker->FindArrayClass(state.linker->PrimitiveClass('C'))
                          : nullptr;
    out_arr = state.linker != nullptr ? state.linker->AllocArray(arr_cls, 256) : nullptr;
    if (out_arr == nullptr) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "InputStreamReader decode");
      if (ok) *ok = false;
      return Value{};
    }
    out_cap = out_arr->length;
    object_access::SetRefField(self, f->characters->offset,
                               reinterpret_cast<ObjHeader*>(out_arr));
  }
  uint16_t* out = reinterpret_cast<uint16_t*>(out_arr->data());

  auto grow = [&]() -> bool {
    VClass* arr_cls = state.linker != nullptr && state.linker->PrimitiveClass('C') != nullptr
                          ? state.linker->FindArrayClass(state.linker->PrimitiveClass('C'))
                          : nullptr;
    VArray* grown = state.linker != nullptr
                        ? state.linker->AllocArray(arr_cls, out_cap * 2)
                        : nullptr;
    if (grown == nullptr) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "InputStreamReader growth");
      return false;
    }
    if (out_len > 0) std::memcpy(grown->data(), out, static_cast<size_t>(out_len) * 2);
    out_arr = grown;
    out_cap = grown->length;
    out = reinterpret_cast<uint16_t*>(grown->data());
    object_access::SetRefField(self, f->characters->offset,
                               reinterpret_cast<ObjHeader*>(grown));
    return true;
  };
  auto append = [&](int32_t ch) -> bool {
    if (out_len == out_cap) {
      if (!grow()) return false;
    }
    out[out_len++] = static_cast<uint16_t>(ch);
    return true;
  };
  auto sync = [&]() {
    object_access::SetIField(self, f->byte_offset->offset, byte_offset);
    object_access::SetIField(self, f->character_limit->offset, out_len);
  };

  bool failed = false;
  while (byte_offset < byte_limit) {
    const int32_t first = bp[byte_offset];
    if (first < 0x80) {
      byte_offset++;
      if (!append(first)) { failed = true; break; }
      continue;
    }
    int32_t width;
    int32_t cp;
    if (first >= 0xc2 && first <= 0xdf) {
      width = 2;
      cp = first & 0x1f;
    } else if (first >= 0xe0 && first <= 0xef) {
      width = 3;
      cp = first & 0x0f;
    } else if (first >= 0xf0 && first <= 0xf4) {
      width = 4;
      cp = first & 0x07;
    } else {
      byte_offset++;
      if (!append(0xfffd)) { failed = true; break; }
      continue;
    }
    if (byte_offset + width > byte_limit) {
      if (!eof) {
        sync();
        return Value{};
      }
      byte_offset = byte_limit;
      if (!append(0xfffd)) failed = true;
      break;
    }
    bool valid = true;
    for (int32_t index = 1; index < width; index++) {
      const int32_t next = bp[byte_offset + index];
      if ((next & 0xc0) != 0x80) { valid = false; break; }
      cp = (cp << 6) | (next & 0x3f);
    }
    if (valid) {
      const int32_t second = bp[byte_offset + 1];
      valid = (width != 3 || first != 0xe0 || second >= 0xa0) &&
              (width != 3 || first != 0xed || second <= 0x9f) &&
              (width != 4 || first != 0xf0 || second >= 0x90) &&
              (width != 4 || first != 0xf4 || second <= 0x8f);
    }
    if (!valid) {
      byte_offset++;
      if (!append(0xfffd)) { failed = true; break; }
    } else {
      byte_offset += width;
      if (cp <= 0xffff) {
        if (!append(cp)) { failed = true; break; }
      } else {
        const int32_t adjusted = cp - 0x10000;
        if (!append(0xd800 + (adjusted >> 10))) { failed = true; break; }
        if (!append(0xdc00 + (adjusted & 0x3ff))) { failed = true; break; }
      }
    }
  }
  sync();
  if (failed && ok != nullptr) *ok = false;
  return Value{};
}

// ---- java.io.ByteArrayOutputStream.write ----
// TLS/证书/JSON 组装时逐字节 write(int) 走解释执行，每次还要调用
// ensureCapacity/grow 多层 Java 方法；按原字段布局与扩容规则 native 实现。
struct BaoShape {
  VClass* klass = nullptr;
  VField* buf = nullptr;
  VField* count = nullptr;
};

const BaoShape* BaoShapeFor(VClass* klass) {
  static thread_local BaoShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* buf = object_access::FindInstanceFieldLit(klass, "buf");
  VField* count = object_access::FindInstanceFieldLit(klass, "count");
  if (buf == nullptr || count == nullptr) return nullptr;
  BaoShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.buf = buf;
  slot.count = count;
  return &slot;
}

bool BaoEnsureCapacity(VMState& state, VObject* self, const BaoShape* shape,
                       int32_t min_capacity, VArray** buf_io, int32_t count,
                       bool* ok) {
  VArray* buf = *buf_io;
  const int32_t old_length = buf != nullptr ? buf->length : 0;
  if (min_capacity <= old_length) return true;
  int32_t new_capacity = static_cast<int32_t>(static_cast<uint32_t>(old_length) << 1);
  if (new_capacity < min_capacity) new_capacity = min_capacity;
  constexpr int32_t kMaxArraySize = 2147483639;  // Integer.MAX_VALUE - 8
  if (new_capacity > kMaxArraySize) {
    if (min_capacity < 0) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "");
      if (ok != nullptr) *ok = false;
      return false;
    }
    new_capacity = min_capacity > kMaxArraySize ? 2147483647 : kMaxArraySize;
  }
  VClass* byte_array_class = CachedByteArrayClass(state);
  VArray* grown = (byte_array_class != nullptr && state.linker != nullptr)
                      ? state.linker->AllocArray(byte_array_class, new_capacity)
                      : nullptr;
  if (grown == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "ByteArrayOutputStream");
    if (ok != nullptr) *ok = false;
    return false;
  }
  if (buf != nullptr && count > 0) {
    std::memcpy(grown->data(), buf->data(), static_cast<size_t>(count));
  }
  object_access::SetRefField(self, shape->buf->offset,
                             reinterpret_cast<ObjHeader*>(grown));
  *buf_io = grown;
  return true;
}

Value BaoWriteInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || n < 1) return Value{};
  const BaoShape* shape = BaoShapeFor(self->klass);
  if (shape == nullptr) return Value{};
  VArray* buf = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->buf->offset));
  const int32_t count = object_access::GetIField(self, shape->count->offset);
  const int32_t min_capacity =
      static_cast<int32_t>(static_cast<uint32_t>(count) + 1u);
  if (!BaoEnsureCapacity(state, self, shape, min_capacity, &buf, count, ok)) {
    return Value{};
  }
  reinterpret_cast<uint8_t*>(buf->data())[count] =
      static_cast<uint8_t>(static_cast<uint32_t>(args[0].i) & 0xffu);
  object_access::SetIField(self, shape->count->offset, count + 1);
  return Value{};
}

Value BaoWriteBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || n < 3) return Value{};
  VObject* src_obj = reinterpret_cast<VObject*>(args[0].ref);
  if (src_obj == nullptr) {
    ThrowNpe(state, "b == null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VArray* src = reinterpret_cast<VArray*>(src_obj);
  const int32_t off = args[1].i;
  const int32_t len = args[2].i;
  const int32_t src_len = src->length;
  if (off < 0 || len < 0 || static_cast<int64_t>(off) + len > src_len) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "Range out of bounds");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  const BaoShape* shape = BaoShapeFor(self->klass);
  if (shape == nullptr) return Value{};
  VArray* buf = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->buf->offset));
  const int32_t count = object_access::GetIField(self, shape->count->offset);
  const int32_t min_capacity =
      static_cast<int32_t>(static_cast<uint32_t>(count) + static_cast<uint32_t>(len));
  if (!BaoEnsureCapacity(state, self, shape, min_capacity, &buf, count, ok)) {
    return Value{};
  }
  if (len > 0) {
    std::memcpy(buf->data() + static_cast<size_t>(count),
                src->data() + static_cast<size_t>(off), static_cast<size_t>(len));
  }
  object_access::SetIField(self, shape->count->offset, count + len);
  return Value{};
}

}  // namespace

bool BindRuntimeStreamIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/io/InputStreamReader;") {
    BindMethod(klass, "decodeUtf8", {}, "V", IsrDecodeUtf8);
    return true;
  }
  if (desc == "Ljava/io/ByteArrayOutputStream;") {
    BindMethod(klass, "write", {"I"}, "V", BaoWriteInt);
    BindMethod(klass, "write", {"[B", "I", "I"}, "V", BaoWriteBytes);
    return true;
  }
  return false;
}
}  // namespace nestvm::runtime
