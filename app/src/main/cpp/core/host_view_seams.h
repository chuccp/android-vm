#pragma once

#include "core/intrinsic.h"

namespace dexvm::runtime {

struct VClass;

struct VmHostViewOps {
  IntrinsicFn bind = nullptr;
  IntrinsicFn set_text = nullptr;
  IntrinsicFn get_text = nullptr;
  IntrinsicFn release = nullptr;
};

void SetVmHostViewOps(const VmHostViewOps& ops);
void BindVmViewHostMethods(VClass* klass);
void BindVmHostViewMethods(VClass* klass);

}  // namespace dexvm::runtime
