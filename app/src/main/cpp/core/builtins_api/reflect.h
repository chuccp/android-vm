#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

Value AOAIsAccessible(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AOASetAccessible(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ITEGetTargetException(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AOAIsAnnotationPresent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AOAGetAnnotations(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AOAGetDeclaredAnnotations(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AOAGetAnnotation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
ObjHeader* ArrRef(const VArray* a, int32_t i);
Value ArrayGetBoxed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ArrayGetLength(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ArrayGetRaw(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ArrayMultiNewArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ArrayNewArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ArraySetBoxed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ArraySetRaw(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClassGetAnnotation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClassGetAnnotations(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClassGetName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClassGetProtectionDomain(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value ClassGetPrimitiveClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// java.lang.VmPrimitiveTypes.type(char)：基元 Class 入口（避开 javac 把
// int.class 降级成 sget-object Integer.TYPE 造成的自引用）。
Value VmPrimitiveTypeOf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClassIsAnnotationPresent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClassToString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsCast(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsAsSubclass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsDesiredAssertionStatus(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsForName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetClassLoader(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetComponentType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetConstructor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetDeclaredConstructor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetDeclaredConstructors(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetDeclaredField(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetDeclaredFields(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetFields(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetConstructors(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetDeclaredMethod(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetDeclaredMethods(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetMethods(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetDeclaringClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetEnclosingClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetEnclosingMethod(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetEnumConstants(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetField(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetGenericInterfaces(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetGenericSuperclass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetInterfaces(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetDeclaredClasses(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetClasses(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetMethod(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetModifiers(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetModule(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetCanonicalName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetPackageName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetPackage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetSimpleName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetSuperclass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsGetTypeParameters(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsAnonymousClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsAssignableFrom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsEnum(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsAnnotation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsInstance(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsInterface(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsLocalClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsMemberClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsPrimitive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsRecord(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsIsSynthetic(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClsNewInstance(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtorNewInstance(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmNewSerializationConstructor(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok);
Value FieldGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FieldGetDeclaringClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FieldGetModifiers(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FieldGetName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FieldGetType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FieldGetGenericType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FieldIsEnumConstant(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FieldIsSynthetic(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FieldSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
VField* FindInstField(VClass* klass, const char* name);
VMethod* LookupDeclaredMethod(VClass* klass, const std::string& name, const std::vector<std::string>& params, bool public_only);
VField* LookupField(VClass* klass, const std::string& name, bool public_only);
Value MemberGetDeclaringClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MemberGetAnnotation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MemberGetDeclaredAnnotations(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
Value MemberIsAnnotationPresent(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value MemberGetModifiers(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MemberGetName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MethodGetExceptionTypes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MethodGetGenericParameterTypes(VMState& state, VObject* self, const Value* args, size_t n,
                                     bool* ok);
Value MethodGetGenericExceptionTypes(VMState& state, VObject* self, const Value* args, size_t n,
                                     bool* ok);
Value MethodGetGenericReturnType(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value MethodGetTypeParameters(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value MethodGetDefaultValue(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value MethodGetParameterTypes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MethodGetParameterAnnotations(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok);
Value MethodGetReturnType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MethodGetParameterCount(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value MethodIsBridge(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MethodIsVarArgs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MethodIsSynthetic(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MethodIsDefault(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MethodInvoke(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
VField* MirrorField(VObject* o);
Value ProxyDefine0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProxyIsProxy0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
