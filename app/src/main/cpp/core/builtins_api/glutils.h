#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

// android.opengl.GLUtils.texImage2D(target, level, internalformat,
//                                  bitmap, type, border)
Value GlUtilsTexImage2D(VMState& state, VObject* self, const Value* args,
                        size_t n, bool* ok);

// android.opengl.GLUtils.texSubImage2D(target, level, xoffset, yoffset,
//                                     bitmap, format, type)
Value GlUtilsTexSubImage2D(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok);

}  // namespace nestvm::runtime
