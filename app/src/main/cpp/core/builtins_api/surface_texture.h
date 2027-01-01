#pragma once

#include "core/builtins.h"

namespace nestvm::runtime {

Value SurfaceTextureNativeRegisterTexture(VMState& state, VObject* self,
                                          const Value* args, size_t n, bool* ok);
Value SurfaceTextureNativeUpdateTexImage(VMState& state, VObject* self,
                                         const Value* args, size_t n, bool* ok);
Value SurfaceTextureNativeConsumeFramePending(VMState& state, VObject* self,
                                              const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
