#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {


// ---- 跨 TU 共享助手与内建面（定义见各 builtins*.cc）----
Value ACDoPrivileged(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ACNoContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void ArrSetRef(VArray* a, int32_t i, ObjHeader* o);
Value DoubleDoubleToRawLongBits(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DoubleLongBitsToDouble(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumClone(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumCompareToEnum(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumEquals(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumGetDeclaringClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumHashCode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumOrdinal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumToString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EnumValueOf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FloatFloatToRawIntBits(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FloatIntBitsToFloat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathAcos(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathAsin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathAtan(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathAtan2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathCos(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathCosh(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathExp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathExpm1(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathIEEERemainder(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathLog(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathLog10(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathLog1p(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathSin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathSinh(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathSqrt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathTan(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MathTanh(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeAvailableProcessors(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeFreeMemory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeExec(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeGc(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeGetRuntime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeAddShutdownHook(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value RuntimeRemoveShutdownHook(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
void RunRuntimeShutdownHooks(VMState& state);
Value RuntimeLoad(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeLoadLibrary(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeMaxMemory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeTotalMemory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RuntimeVersion(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionCompareTo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionEquals(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionFeature(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionHashCode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionMajor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionMinor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionParse(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionSecurity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VersionToString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysArraycopy(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysClearProperty(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysCurrentTimeMillis(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysGc(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysExit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysGetProperty(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysGetProperties(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysGetSecurityManager(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysGetenvName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysGetenvAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysIdentityHashCode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysLineSeparator(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysLoad(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysLoadLibrary(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysMapLibraryName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysNanoTime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysSetProperty(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysSetIn(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysSetOut(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SysSetErr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VMRuntimeGetRuntime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VMRuntimeGetTargetHeapUtilization(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VMRuntimeSetHiddenApiAccessLogSampling(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VMRuntimeSetHiddenApiExemptions(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VMRuntimeSetTargetHeapUtilization(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
