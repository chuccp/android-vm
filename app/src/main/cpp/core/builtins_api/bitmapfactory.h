#pragma once

#include "core/builtins_api/common.h"

namespace dexvm::runtime {

Value BitmapFactoryDecodePixels(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);

} // namespace dexvm::runtime
