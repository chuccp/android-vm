#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

Value BDCLFindLibrary(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value BDCLInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLFindClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLGetParent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLGetResource(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLGetResources(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLGetSystemClassLoader(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLGetResourceAsStream(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClassGetResource(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ClassGetResourceAsStream(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLGetSystemResource(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLGetSystemResources(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLGetSystemResourceAsStream(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok);
Value CLInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLLoadClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CLLoadClassWithResolve(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value DexCloseDexFile(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexDefineClassNative(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexGetClassNameList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexGetClassNameListObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexLoadClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexLoadDex(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexOpenDexFile(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexOpenNative(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexOpenNativeBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexPathListMakeDexElements(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexPathListMakePathElements(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DexPathListOptimizedPathFor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value IMCLInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
bool InvokeVirtualNamed(VMState& state, VObject* obj, const char* name, std::vector<std::string> params, const char* ret, const Value* args, size_t n, Value* out);
Value MakeURL(VMState& state, const classpath::ResourceHit& hit, bool* ok);
Value NoopClinit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ObjectStreamClassHasStaticInitializer(VMState& state, VObject* self,
                                            const Value* args, size_t n, bool* ok);
Value PCLInit1(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PCLInit2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SLModuleIteratorFor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SLParseConfig(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value URLToExternalForm(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
