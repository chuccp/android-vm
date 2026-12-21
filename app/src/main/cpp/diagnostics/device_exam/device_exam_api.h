#pragma once

#include <string>

#include "core/vm_types.h"

namespace dexvm::diagnostics {

void InstallDeviceExamServices();
// Drop app-mode identity singletons (PackageManager summary objects) before a
// new guest VM/session starts. Their cached VObject* pointers belong to the
// previous Heap and must never survive a session restart.
void ResetAppModeDeviceContext();
std::string RunDeviceExam(const std::string& runtime_dex_path,
                          const std::string& apk_path);
std::string DescribeGuestException(dexvm::runtime::ObjHeader* exception);
// Implicit service intent resolution against manifest <service><intent-filter>
// (AOSP PackageManager.resolveService semantics). Returns false when unresolved.
bool ResolveServiceComponentInfo(dexvm::runtime::VMState& state,
                                 dexvm::runtime::ObjHeader* intent,
                                 std::string* package_name,
                                 std::string* class_name);

}  // namespace dexvm::diagnostics
