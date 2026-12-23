#pragma once
// core 侧诊断入口：复用 model/view_diag.h，并声明解释器使用的 stub 判定。

#include "model/view_diag.h"

#if NESTVM_VIEW_DIAG
#include "core/intrinsic.h"
namespace nestvm::runtime {
bool IsDefaultReturnIntrinsic(IntrinsicFn fn);
}
#endif  // NESTVM_VIEW_DIAG