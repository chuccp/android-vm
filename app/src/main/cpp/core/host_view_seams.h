#pragma once

#include "core/intrinsic.h"

namespace nestvm::runtime {

struct VClass;

// BindVmViewHostMethods 已下线（lib 无 android/view/VmViewHost 类）。
// VmHostView：lib View -> 宿主真 View 的窄 facade（bind/setText/getText/release）。
// 类归 lib，宿主句柄由 runtime_contract 的 HostUiBridge 通道承接。
void BindVmHostViewMethods(VClass* klass);

// 宿主真 View 面（VmHostView 的实现体；由 runtime_contract.cpp 提供）。
bool HostBridgeCreateView(const std::string& class_name, int64_t* handle,
                          std::string* error);
bool HostBridgeSetText(int64_t handle, const std::string& text, std::string* error);
bool HostBridgeGetText(int64_t handle, std::string* value, std::string* error);
void HostBridgeReleaseView(int64_t handle);
// C14：Context/Resources 窄 facade（android/content/VmContext）：
// VM 侧装配 + 宿主提供的资源解析与 display 密度。
void BindVmContextMethods(VClass* klass);


}  // namespace nestvm::runtime
