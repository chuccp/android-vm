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

}  // namespace

bool BindRuntimeBufferIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/nio/DirectByteBuffer;") {
    BindMethod(klass, "get", {}, "B", DirectBufGet);
    BindMethod(klass, "get", {"I"}, "B", DirectBufGetIndex);
    BindMethod(klass, "put", {"B"}, "Ljava/nio/ByteBuffer;", DirectBufPut);
    BindMethod(klass, "put", {"I", "B"}, "Ljava/nio/ByteBuffer;", DirectBufPutIndex);
    AddSyntheticVirtualMethod(klass, "get", {"[B", "I", "I"}, "Ljava/nio/ByteBuffer;", "LLII",
                               DirectBufGetBytes);
    AddSyntheticVirtualMethod(klass, "put", {"[B", "I", "I"}, "Ljava/nio/ByteBuffer;", "LLII",
                               DirectBufPutBytes);
    return true;
  }
  return false;
}
}  // namespace nestvm::runtime
