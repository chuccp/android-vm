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

// ---- java.io.ByteArrayInputStream 热路径 ----
// 解析器（JSON/protobuf 等）逐字节读取时频繁调用 read()/read([BII)；原 Java
// 实现每次经解释器多帧。字段 buf/pos/count 直接快路径，语义与源码一致。
struct BaisShape {
  VClass* klass = nullptr;
  VField* buf = nullptr;
  VField* pos = nullptr;
  VField* count = nullptr;
};

const BaisShape* BaisShapeFor(VClass* klass) {
  static thread_local BaisShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* buf = object_access::FindInstanceFieldLit(klass, "buf");
  VField* pos = object_access::FindInstanceFieldLit(klass, "pos");
  VField* count = object_access::FindInstanceFieldLit(klass, "count");
  if (buf == nullptr || pos == nullptr || count == nullptr) return nullptr;
  BaisShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.buf = buf;
  slot.pos = pos;
  slot.count = count;
  return &slot;
}

Value BaisRead(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)args; (void)n;
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  const BaisShape* shape = BaisShapeFor(self->klass);
  if (shape == nullptr) { if (ok != nullptr) *ok = false; return Value{}; }
  const int32_t pos = object_access::GetIField(self, shape->pos->offset);
  const int32_t count = object_access::GetIField(self, shape->count->offset);
  VArray* buf = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->buf->offset));
  Value r{};
  if (pos < count && buf != nullptr && pos >= 0 && pos < buf->length) {
    const uint8_t* data = buf->data();
    r.i = static_cast<int32_t>(data[pos]) & 0xff;
    object_access::SetIField(self, shape->pos->offset, pos + 1);
  } else {
    r.i = -1;
  }
  return r;
}

Value BaisReadBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  if (n < 3) { if (ok != nullptr) *ok = false; return Value{}; }
  VArray* dst = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t off = args[1].i;
  int32_t len = args[2].i;
  if (dst == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "b == null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  if (off < 0 || len < 0 || off > dst->length || len > dst->length - off) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "ByteArrayInputStream.read");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  const BaisShape* shape = BaisShapeFor(self->klass);
  if (shape == nullptr) { if (ok != nullptr) *ok = false; return Value{}; }
  int32_t pos = object_access::GetIField(self, shape->pos->offset);
  const int32_t count = object_access::GetIField(self, shape->count->offset);
  Value r{};
  if (pos >= count) {
    r.i = -1;
    return r;
  }
  int32_t avail = count - pos;
  if (len > avail) len = avail;
  if (len <= 0) {
    r.i = 0;
    return r;
  }
  VArray* src = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->buf->offset));
  if (src == nullptr || pos < 0 || pos + len > src->length) {
    state.ThrowNew("Ljava/lang/InternalError;", "ByteArrayInputStream buffer");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  std::memcpy(dst->data() + off, src->data() + pos, static_cast<size_t>(len));
  object_access::SetIField(self, shape->pos->offset, pos + len);
  r.i = len;
  return r;
}

Value BaisAvailable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)args; (void)n;
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  const BaisShape* shape = BaisShapeFor(self->klass);
  if (shape == nullptr) { if (ok != nullptr) *ok = false; return Value{}; }
  Value r{};
  r.i = object_access::GetIField(self, shape->count->offset) -
        object_access::GetIField(self, shape->pos->offset);
  return r;
}

Value BaisSkip(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  if (ok != nullptr) *ok = true;
  if (self == nullptr || n < 1) return Value{};
  const BaisShape* shape = BaisShapeFor(self->klass);
  if (shape == nullptr) { if (ok != nullptr) *ok = false; return Value{}; }
  int64_t k = static_cast<int64_t>(object_access::GetIField(self, shape->count->offset)) -
              static_cast<int64_t>(object_access::GetIField(self, shape->pos->offset));
  const int64_t req = args[0].l;
  if (req < k) k = req < 0 ? 0 : req;
  const int32_t pos = object_access::GetIField(self, shape->pos->offset);
  object_access::SetIField(self, shape->pos->offset, static_cast<int32_t>(pos + k));
  Value r{};
  r.l = k;
  return r;
}

// ---- java.io.FileReader 热路径 ----
// FileReader 作为文本资源/配置读取入口，read([CII) 原实现先整文件缓存再逐字节
// 转 char 的 Java 循环，解释执行下每字符多帧且字段频繁读写。这里按字段布局
// 直接批量转换；首次调用仍复用原 load() 以保持 FileInputStream/异常语义一致。
struct FileReaderShape {
  VClass* klass = nullptr;
  VField* bytes = nullptr;
  VField* position = nullptr;
};

const FileReaderShape* FileReaderShapeFor(VClass* klass) {
  static thread_local FileReaderShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* bytes = object_access::FindInstanceFieldLit(klass, "bytes");
  VField* position = object_access::FindInstanceFieldLit(klass, "position");
  if (bytes == nullptr || position == nullptr) return nullptr;
  FileReaderShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.bytes = bytes;
  slot.position = position;
  return &slot;
}

bool CallFileReaderLoad(VMState& state, VObject* self) {
  for (VClass* k = self->klass; k != nullptr; k = k->super_class) {
    for (VMethod& m : k->direct_methods) {
      if (m.name == "load" && m.return_type == "V" && m.param_types.empty()) {
        Value self_arg{};
        self_arg.ref = reinterpret_cast<ObjHeader*>(self);
        Value ignored{};
        return InvokeMethod(state, &m, &self_arg, 1, &ignored);
      }
    }
  }
  state.ThrowNew("Ljava/lang/InternalError;", "FileReader.load missing");
  return false;
}

Value FileReaderReadChars(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  const FileReaderShape* shape = FileReaderShapeFor(self->klass);
  if (shape == nullptr) { if (ok != nullptr) *ok = false; return Value{}; }
  if (object_access::GetRefField(self, shape->bytes->offset) == nullptr) {
    if (!CallFileReaderLoad(state, self)) {
      if (ok != nullptr) *ok = false;
      return Value{};
    }
  }
  VArray* target = n >= 1 ? reinterpret_cast<VArray*>(args[0].ref) : nullptr;
  const int32_t offset = n >= 2 ? args[1].i : 0;
  const int32_t length = n >= 3 ? args[2].i : 0;
  if (target == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "target == null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  if (offset < 0 || length < 0 || offset > target->length - length) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "FileReader.read");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VArray* bytes = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->bytes->offset));
  const int32_t position = object_access::GetIField(self, shape->position->offset);
  const int32_t total = bytes != nullptr ? bytes->length : 0;
  if (position >= total) {
    Value r{};
    r.i = -1;
    return r;
  }
  int32_t count = total - position;
  if (count > length) count = length;
  if (count > 0) {
    const uint8_t* src = bytes->data() + position;
    uint16_t* dst = reinterpret_cast<uint16_t*>(target->data()) + offset;
    for (int32_t i = 0; i < count; ++i) dst[i] = static_cast<uint16_t>(src[i]);
    object_access::SetIField(self, shape->position->offset, position + count);
  }
  Value r{};
  r.i = count;
  return r;
}

}  // namespace

bool BindRuntimeStreamIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/io/InputStreamReader;") {
    BindMethod(klass, "decodeUtf8", {}, "V", IsrDecodeUtf8);
    return true;
  }
  if (desc == "Ljava/io/FileReader;") {
    BindMethod(klass, "read", {"[C", "I", "I"}, "I", FileReaderReadChars);
    return true;
  }
  if (desc == "Ljava/io/ByteArrayOutputStream;") {
    BindMethod(klass, "write", {"I"}, "V", BaoWriteInt);
    BindMethod(klass, "write", {"[B", "I", "I"}, "V", BaoWriteBytes);
    return true;
  }
  if (desc == "Ljava/io/ByteArrayInputStream;") {
    BindMethod(klass, "read", {}, "I", BaisRead);
    BindMethod(klass, "read", {"[B", "I", "I"}, "I", BaisReadBytes);
    BindMethod(klass, "available", {}, "I", BaisAvailable);
    BindMethod(klass, "skip", {"J"}, "J", BaisSkip);
    return true;
  }
  return false;
}
}  // namespace nestvm::runtime
