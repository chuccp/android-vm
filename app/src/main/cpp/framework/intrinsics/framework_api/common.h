// framework/intrinsics/framework_api/common.h —— framework 族 TU 拆分共享面（纯移动重构
// 配套）。跨 TU 引用的 framework 内建面 / 共享助手 / VM 侧状态全局量声明；定义在
// framework/intrinsics/framework_*.cc。仅供 core/ 内部使用。（跨族助手 Mutf8Arg/CallVirtual/
// GetIField/SetIField 用 core/builtins_api/common.h 的共享定义。）
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "framework/intrinsics/framework_builtins.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/lib_object_factory.h"
#include "core/vm_types.h"
#include "core/object_access.h"

namespace nestvm::runtime {

// Shared framework types/constants; domain headers add declarations.

}  // namespace nestvm::runtime
