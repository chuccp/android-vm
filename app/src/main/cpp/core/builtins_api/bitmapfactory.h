#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

Value BitmapFactoryDecodePixels(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);

Value BitmapNativeAllocPixels(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok);
Value BitmapNativeAdopt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value BitmapNativeReleasePixels(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value BitmapNativeAdoptOrCopy(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value BitmapNativeFreeRaw(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value BitmapNativeCopyFrom(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
Value BitmapNativeCropFrom(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
Value BitmapNativeScaledFrom(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value BitmapNativeFillColor(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value BitmapNativeWriteLinear(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value BitmapNativeGetPixelValue(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value BitmapNativeSetPixelValue(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value BitmapNativeCompressToBytes(VMState& state, VObject* self, const Value* args,
                                  size_t n, bool* ok);
Value BitmapNativeReadPixels(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value BitmapNativeWritePixels(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value BitmapNativeCopyPixelsFromBuffer(VMState& state, VObject* self, const Value* args,
                                       size_t n, bool* ok);

} // namespace nestvm::runtime
