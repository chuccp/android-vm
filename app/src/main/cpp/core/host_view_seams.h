#pragma once

#include "core/intrinsic.h"

namespace dexvm::runtime {

struct VClass;

void BindVmViewHostMethods(VClass* klass);
// C14：Context/Resources 窄 facade（android/content/VmContext）：
// VM 侧装配 + 宿主提供的资源解析与 display 密度。
void BindVmContextMethods(VClass* klass);

}  // namespace dexvm::runtime
