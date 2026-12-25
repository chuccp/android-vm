#pragma once

#include <cstddef>

#include "core/vm_types.h"

namespace nestvm::runtime {

struct VMState;
struct VObject;

Value EglGetDisplay(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value EglInitialize(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value EglChooseConfig(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value EglCreatePbufferSurface(VMState &state, VObject *self, const Value *args,
                              size_t count, bool *ok);
Value EglCreateWindowSurface(VMState &state, VObject *self, const Value *args,
                             size_t count, bool *ok);
Value EglCreateContext(VMState &state, VObject *self, const Value *args,
                       size_t count, bool *ok);
Value EglMakeCurrent(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value EglDestroyContext(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value EglDestroySurface(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value EglTerminate(VMState &state, VObject *self, const Value *args,
                   size_t count, bool *ok);
Value EglReleaseThread(VMState &state, VObject *self, const Value *args,
                       size_t count, bool *ok);
Value EglGetError(VMState &state, VObject *self, const Value *args,
                  size_t count, bool *ok);
Value EglSwapBuffers(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);

Value GlesClearColor(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesClear(VMState &state, VObject *self, const Value *args, size_t count,
                bool *ok);
Value GlesViewport(VMState &state, VObject *self, const Value *args,
                   size_t count, bool *ok);
Value GlesCreateShader(VMState &state, VObject *self, const Value *args,
                       size_t count, bool *ok);
Value GlesShaderSource(VMState &state, VObject *self, const Value *args,
                       size_t count, bool *ok);
Value GlesCompileShader(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value GlesGetShaderiv(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value GlesCreateProgram(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value GlesAttachShader(VMState &state, VObject *self, const Value *args,
                       size_t count, bool *ok);
Value GlesLinkProgram(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value GlesGetProgramiv(VMState &state, VObject *self, const Value *args,
                       size_t count, bool *ok);
Value GlesUseProgram(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesReadPixels(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesGetError(VMState &state, VObject *self, const Value *args,
                   size_t count, bool *ok);
Value GlesGetString(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesGenTextures(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value GlesDeleteTextures(VMState &state, VObject *self, const Value *args,
                         size_t count, bool *ok);
Value GlesBindTexture(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value GlesActiveTexture(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value GlesTexParameteri(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value GlesTexImage2D(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesTexSubImage2D(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value GlesGetIntegerv(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value GlesBindFramebuffer(VMState &state, VObject *self, const Value *args,
                          size_t count, bool *ok);
Value GlesFramebufferTexture2D(VMState &state, VObject *self, const Value *args,
                               size_t count, bool *ok);
Value GlesGetShaderInfoLog(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value GlesGetProgramInfoLog(VMState &state, VObject *self, const Value *args,
                            size_t count, bool *ok);
Value GlesDeleteShader(VMState &state, VObject *self, const Value *args,
                       size_t count, bool *ok);
Value GlesDeleteProgram(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);

} // namespace nestvm::runtime
