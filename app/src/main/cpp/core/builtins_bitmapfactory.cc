#include "core/builtins_api/bitmapfactory.h"

#include "core/class_linker.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__ANDROID__)
#include <android/bitmap.h>
#include <android/imagedecoder.h>
#include <android/log.h>
#endif

namespace dexvm::runtime {
namespace {

bool ReadByteArray(VArray* arr, int32_t offset, int32_t length,
                   std::vector<uint8_t>* out) {
  if (arr == nullptr || offset < 0 || length < 0 || offset > arr->length - length) {
    return false;
  }
  out->resize(static_cast<size_t>(length));
  for (int32_t i = 0; i < length; ++i) {
    uint64_t slot = 0;
    std::memcpy(&slot, arr->data() + (static_cast<size_t>(offset) + i) * 8,
                sizeof(slot));
    (*out)[static_cast<size_t>(i)] = static_cast<uint8_t>(slot & 0xff);
  }
  return true;
}

void SetIntArray(VArray* arr, int32_t index, int32_t value) {
  if (arr == nullptr || index < 0 || index >= arr->length) return;
  uint64_t slot = static_cast<uint32_t>(value);
  std::memcpy(arr->data() + static_cast<size_t>(index) * 8, &slot, sizeof(slot));
}

} // namespace

Value BitmapFactoryDecodePixels(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self;
  *ok = true;
  Value none{};
  if (n < 6) return none;

  VArray* input = reinterpret_cast<VArray*>(args[0].ref);
  const int32_t offset = args[1].i;
  const int32_t length = args[2].i;
  const int32_t requested_sample = args[3].i;
  const bool just_bounds = args[4].i != 0;
  VArray* out_info = reinterpret_cast<VArray*>(args[5].ref);
  SetIntArray(out_info, 0, 0);
  SetIntArray(out_info, 1, 0);

  if (input == nullptr || length <= 0 || length > (128 << 20)) return none;

  std::vector<uint8_t> bytes;
  if (!ReadByteArray(input, offset, length, &bytes)) return none;

#if defined(__ANDROID__)
  AImageDecoder* decoder = nullptr;
  if (AImageDecoder_createFromBuffer(bytes.data(), bytes.size(), &decoder) != 0 ||
      decoder == nullptr) {
    return none;
  }

  const AImageDecoderHeaderInfo* header = AImageDecoder_getHeaderInfo(decoder);
  int32_t width = header != nullptr ? AImageDecoderHeaderInfo_getWidth(header) : 0;
  int32_t height = header != nullptr ? AImageDecoderHeaderInfo_getHeight(header) : 0;
  if (width <= 0 || height <= 0) {
    AImageDecoder_delete(decoder);
    return none;
  }

  if (just_bounds) {
    SetIntArray(out_info, 0, width);
    SetIntArray(out_info, 1, height);
    AImageDecoder_delete(decoder);
    return none;
  }

  const int32_t sample = std::max(1, requested_sample);
  int32_t out_width = width;
  int32_t out_height = height;
  if (sample > 1) {
    const int32_t target_width = std::max(1, width / sample);
    const int32_t target_height = std::max(1, height / sample);
    if (AImageDecoder_setTargetSize(decoder, target_width, target_height) == 0) {
      const AImageDecoderHeaderInfo* scaled = AImageDecoder_getHeaderInfo(decoder);
      if (scaled != nullptr) {
        out_width = AImageDecoderHeaderInfo_getWidth(scaled);
        out_height = AImageDecoderHeaderInfo_getHeight(scaled);
      }
    }
  }

  if (out_width <= 0 || out_height <= 0 ||
      static_cast<int64_t>(out_width) * out_height > 16'777'216) {
    AImageDecoder_delete(decoder);
    return none;
  }

  if (AImageDecoder_setAndroidBitmapFormat(decoder, ANDROID_BITMAP_FORMAT_RGBA_8888) != 0) {
    AImageDecoder_delete(decoder);
    return none;
  }

  const size_t stride = AImageDecoder_getMinimumStride(decoder);
  if (stride < static_cast<size_t>(out_width) * 4) {
    AImageDecoder_delete(decoder);
    return none;
  }
  const size_t bytes_in_pixels = stride * static_cast<size_t>(out_height);
  std::vector<uint8_t> rgba(bytes_in_pixels);
  if (AImageDecoder_decodeImage(decoder, rgba.data(), stride, rgba.size()) != 0) {
    __android_log_print(ANDROID_LOG_WARN, "DexVmImage",
                        "image decode failed size=%zu stride=%zu", rgba.size(), stride);
    AImageDecoder_delete(decoder);
    return none;
  }
  AImageDecoder_delete(decoder);

  VClass* int_array_class = state.linker != nullptr ? state.linker->FindClass("[I") : nullptr;
  if (int_array_class == nullptr) return none;
  const int32_t pixel_count = out_width * out_height;
  VArray* pixels = state.linker->AllocArray(int_array_class, pixel_count);
  if (pixels == nullptr) return none;

  for (int32_t y = 0; y < out_height; ++y) {
    const uint8_t* row = rgba.data() + static_cast<size_t>(y) * stride;
    for (int32_t x = 0; x < out_width; ++x) {
      const uint8_t* pixel = row + static_cast<size_t>(x) * 4;
      const int32_t argb = (static_cast<int32_t>(pixel[3]) << 24) |
                           (static_cast<int32_t>(pixel[0]) << 16) |
                           (static_cast<int32_t>(pixel[1]) << 8) |
                           static_cast<int32_t>(pixel[2]);
      uint64_t slot = static_cast<uint32_t>(argb);
      const int32_t index = y * out_width + x;
      std::memcpy(pixels->data() + static_cast<size_t>(index) * 8, &slot, sizeof(slot));
    }
  }

  SetIntArray(out_info, 0, out_width);
  SetIntArray(out_info, 1, out_height);
  Value result{};
  result.ref = reinterpret_cast<ObjHeader*>(pixels);
  return result;
#else
  return none;
#endif
}

} // namespace dexvm::runtime
