#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

Value AtomicArrCompareAndExchange(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicArrCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicArrGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicArrGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicArrSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicBoolCompareAndExchange(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicBoolCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicBoolGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicBoolGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicBoolSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicIntCompareAndExchange(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok);
Value AtomicIntCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicIntGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicIntGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicIntSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicLongCompareAndExchange(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
Value AtomicLongCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value AtomicLongGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicLongGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicLongSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicRefCompareAndExchange(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicRefCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicRefGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicRefGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AtomicRefSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
bool CallVirtual(VMState& state, VObject* obj, const char* name, std::vector<std::string> params, const char* ret, const Value* args, size_t n, Value* out);
// java.util.concurrent.atomic.*FieldUpdater（builtins_unsafe.cc；lib native 面）
Value UpdaterRefNew(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterIntNew(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterLongNew(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterRefGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterRefSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterRefCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value UpdaterIntGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterIntSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterIntCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value UpdaterIntGetAndAdd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterIntAddAndGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterIntGetAndIncrement(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value UpdaterIntIncrementAndGet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value UpdaterIntGetAndDecrement(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value UpdaterIntDecrementAndGet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value UpdaterLongGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterLongSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterLongCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value UpdaterLongGetAndAdd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterLongAddAndGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UpdaterLongGetAndIncrement(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value UpdaterLongIncrementAndGet(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value UpdaterLongGetAndDecrement(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value UpdaterLongDecrementAndGet(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
void ThrowOOM(VMState& state, std::string_view msg);
Value UnsafeAllocateInstance(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeArrayBaseOffset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeArrayIndexScale(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeCompareAndExchangeInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeCompareAndExchangeLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeCompareAndExchangeObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeCompareAndSetInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeCompareAndSetLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeCompareAndSetObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeEnsureClassInitialized(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeFence(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetAndAddInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetAndAddLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetAndSetInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetAndSetLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetAndSetObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetBoolean(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetByte(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetByteAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetShortAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutShortAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetCharAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutCharAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetIntAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutIntAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetLongAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutLongAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetFloatAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutFloatAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetDoubleAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutDoubleAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeAllocateMemory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeReallocateMemory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeFreeMemory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeSetMemoryAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeSetMemoryObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeCopyMemoryAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeCopyMemoryObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetChar(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetDouble(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetFloat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetShort(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeGetUnsafe(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeIsBigEndian(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeUnalignedAccess(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeUnalignedAccess0(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value UnsafeObjectFieldOffset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeObjectFieldOffsetF(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutBoolean(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutByte(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutByteAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutChar(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutDouble(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutFloat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePutShort(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeShouldBeInitialized(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeStaticFieldBase(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeStaticFieldOffset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeThrowException(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// ART Class/MethodHandle 元数据兼容层（MethodHandles.reflectAs intrinsic 使用）
bool ResolveMethodHandleMemberForArt(VObject* handle, VField** field, VMethod** method);
bool ResolveArtMemberTokenForReflect(uintptr_t token, VField** field, VMethod** method);
Value ReflectAsMember(VMState& state, VObject* expected_class, VObject* handle, bool* ok);

}  // namespace nestvm::runtime
