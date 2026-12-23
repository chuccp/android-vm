#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

Value BitmapFactoryDecodePixels(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);

} // namespace nestvm::runtime
