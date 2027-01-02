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
Value EglQueryString(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value EglGetConfigAttrib(VMState &state, VObject *self, const Value *args,
                         size_t count, bool *ok);
Value EglGetConfigs(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value EglQuerySurface(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value EglQueryContext(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value EglHandleGetNativeHandle(VMState &state, VObject *self, const Value *args,
                               size_t count, bool *ok);
Value EglHandleToString(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value EglGetCurrentContext(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value EglGetCurrentDisplay(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value EglGetCurrentSurface(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value GlesGetFloatv(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesGetBooleanv(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value GlesGetAttribLocation(VMState &state, VObject *self, const Value *args,
                            size_t count, bool *ok);
Value GlesGetUniformLocation(VMState &state, VObject *self, const Value *args,
                             size_t count, bool *ok);
Value GlesUniform1i(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesUniform1f(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesUniform2f(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesUniform3f(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesUniform4f(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesUniform4fv(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesUniformMatrix4fv(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value GlesUniformMatrix3fv(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value GlesEnable(VMState &state, VObject *self, const Value *args,
                 size_t count, bool *ok);
Value GlesDisable(VMState &state, VObject *self, const Value *args,
                  size_t count, bool *ok);
Value GlesBlendFunc(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesPixelStorei(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);
Value GlesVertexAttribPointer(VMState &state, VObject *self, const Value *args,
                              size_t count, bool *ok);
Value GlesEnableVertexAttribArray(VMState &state, VObject *self,
                                  const Value *args, size_t count, bool *ok);
Value GlesDisableVertexAttribArray(VMState &state, VObject *self,
                                   const Value *args, size_t count, bool *ok);
Value GlesGenBuffers(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesDeleteBuffers(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value GlesBindBuffer(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesBufferData(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesDrawArrays(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesGenFramebuffers(VMState &state, VObject *self, const Value *args,
                          size_t count, bool *ok);
Value GlesDeleteFramebuffers(VMState &state, VObject *self, const Value *args,
                             size_t count, bool *ok);
Value GlesCheckFramebufferStatus(VMState &state, VObject *self,
                                 const Value *args, size_t count, bool *ok);
Value GlesReadBuffer(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesFinish(VMState &state, VObject *self, const Value *args,
                 size_t count, bool *ok);
Value GlesFenceSync(VMState &state, VObject *self, const Value *args,
                    size_t count, bool *ok);
Value GlesWaitSync(VMState &state, VObject *self, const Value *args,
                   size_t count, bool *ok);
Value GlesDeleteSync(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesBufferDataInt(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value GlesReadPixelsOffset(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value GlesMapBufferRange(VMState &state, VObject *self, const Value *args,
                         size_t count, bool *ok);
Value GlesUnmapBuffer(VMState &state, VObject *self, const Value *args,
                      size_t count, bool *ok);

Value GlesFlush(VMState &state, VObject *self, const Value *args,
                size_t count, bool *ok);
Value GlesUniform1fv(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesUniform2fv(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesUniform3fv(VMState &state, VObject *self, const Value *args,
                     size_t count, bool *ok);
Value GlesGenerateMipmap(VMState &state, VObject *self, const Value *args,
                         size_t count, bool *ok);
Value GlesBindRenderbuffer(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value GlesRenderbufferStorage(VMState &state, VObject *self, const Value *args,
                              size_t count, bool *ok);
Value GlesGenRenderbuffers(VMState &state, VObject *self, const Value *args,
                           size_t count, bool *ok);
Value GlesDeleteRenderbuffers(VMState &state, VObject *self, const Value *args,
                              size_t count, bool *ok);
Value GlesFramebufferRenderbuffer(VMState &state, VObject *self,
                                  const Value *args, size_t count, bool *ok);
Value GlesDrawElementsOffset(VMState &state, VObject *self, const Value *args,
                             size_t n, bool *ok);
Value GlesBufferSubDataInt(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok);
Value GlesVertexAttribPointerOffset(VMState &state, VObject *self, const Value *args,
                                    size_t n, bool *ok);
Value GlesDrawElements(VMState &state, VObject *self, const Value *args,
                       size_t count, bool *ok);
Value GlesBufferSubData(VMState &state, VObject *self, const Value *args,
                        size_t count, bool *ok);
Value GlesValidateProgram(VMState &state, VObject *self, const Value *args,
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
