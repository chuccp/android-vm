#pragma once

#include <string>

#include "core/vm_types.h"

namespace nestvm::diagnostics {

void InstallDeviceExamServices();
// Drop app-mode identity singletons (PackageManager summary objects) before a
// new guest VM/session starts. Their cached VObject* pointers belong to the
// previous Heap and must never survive a session restart.
void ResetAppModeDeviceContext();
// fork 子进程里复位 System.loadLibrary 串行锁，避免继承的持有者 tid 失效后死锁。
void ResetDeviceLibraryLoaderMutexAfterForkChild();
std::string RunDeviceExam(const std::string& runtime_dex_path,
                          const std::string& apk_path);
std::string DescribeGuestException(nestvm::runtime::ObjHeader* exception);
// Implicit service intent resolution against manifest <service><intent-filter>
// (AOSP PackageManager.resolveService semantics). Returns false when unresolved.
bool ResolveServiceComponentInfo(nestvm::runtime::VMState& state,
                                 nestvm::runtime::ObjHeader* intent,
                                 std::string* package_name,
                                 std::string* class_name);

}  // namespace nestvm::diagnostics
