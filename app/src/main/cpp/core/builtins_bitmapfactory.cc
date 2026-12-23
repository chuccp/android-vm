#include "core/builtins_api/bitmapfactory.h"

#include "core/class_linker.h"
#include "core/skia_path_worker.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__ANDROID__)
#include <android/bitmap.h>
#include <android/imagedecoder.h>
#include <android/log.h>
#endif

namespace nestvm::runtime {
namespace {

bool ReadByteArray(VArray* arr, int32_t offset, int32_t length,
                   std::vector<uint8_t>* out) {
  if (arr == nullptr || offset < 0 || length < 0 || offset > arr->length - length) {
    return false;
  }
  out->resize(static_cast<size_t>(length));
  if (length > 0) {
    std::memcpy(out->data(), arr->data() + static_cast<size_t>(offset),
                static_cast<size_t>(length));
  }
  return true;
}

void SetIntArray(VArray* arr, int32_t index, int32_t value) {
  if (arr == nullptr || index < 0 || index >= arr->length) return;
  arr->store_raw(index, static_cast<uint32_t>(value));
}

VArray* BuildPixelArray(VMState& state, const std::vector<int32_t>& argb) {
  if (state.linker == nullptr || argb.empty()) return nullptr;
  VClass* int_array_class = state.linker->FindClass("[I");
  if (int_array_class == nullptr) return nullptr;
  VArray* pixels = state.linker->AllocArray(int_array_class, static_cast<int32_t>(argb.size()));
  if (pixels == nullptr) return nullptr;
  for (size_t i = 0; i < argb.size(); ++i) {
    pixels->store_raw(static_cast<int32_t>(i), static_cast<uint32_t>(argb[i]));
  }
  return pixels;
}

// 主机平台编解码回落：NDK AImageDecoder 不支持的格式（如 HEIF/HEIC）交给
// 宿主 android.graphics.BitmapFactory（与直装 Android 的 BitmapFactory 同源）。
bool DecodeWithHostPlatform(VMState& state, const std::vector<uint8_t>& bytes,
                            int sample, bool just_bounds, VArray* out_info,
                            Value* out, bool* ok) {
  int host_w = 0;
  int host_h = 0;
  std::vector<int32_t> host_pixels;
  if (!RequestHostImageDecode(bytes, sample, just_bounds, &host_w, &host_h,
                              &host_pixels, 8000)) {
    return false;
  }
  if (host_w <= 0 || host_h <= 0) return false;
  SetIntArray(out_info, 0, host_w);
  SetIntArray(out_info, 1, host_h);
  if (just_bounds) {
    *out = Value{};
    *ok = true;
    return true;
  }
  if (host_pixels.empty()) return false;
  VArray* pixels = BuildPixelArray(state, host_pixels);
  if (pixels == nullptr) return false;
  out->ref = reinterpret_cast<ObjHeader*>(pixels);
  *ok = true;
  return true;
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
  // 首选 NDK AImageDecoder（支持 JPEG/PNG/WebP/GIF/BMP 等）。
  AImageDecoder* decoder = nullptr;
  bool a_decoder_ok = AImageDecoder_createFromBuffer(bytes.data(), bytes.size(), &decoder) == 0 &&
                      decoder != nullptr;
  if (a_decoder_ok) {
    // Bitmap.mBuffer 在 VM 内按 AOSP Java Bitmap 公开语义保存非预乘 ARGB；
    // AImageDecoder 默认输出预乘 RGBA，这里统一要求非预乘，避免白底 alpha 渐变图
    // 的 RGB 被压缩成 alpha 值后再被宿主 setPixels/draw 当成深灰绘制。
    AImageDecoder_setUnpremultipliedRequired(decoder, true);
    const AImageDecoderHeaderInfo* header = AImageDecoder_getHeaderInfo(decoder);
    int32_t width = header != nullptr ? AImageDecoderHeaderInfo_getWidth(header) : 0;
    int32_t height = header != nullptr ? AImageDecoderHeaderInfo_getHeight(header) : 0;
    if (width <= 0 || height <= 0) {
      AImageDecoder_delete(decoder);
      a_decoder_ok = false;
    } else if (just_bounds) {
      SetIntArray(out_info, 0, width);
      SetIntArray(out_info, 1, height);
      AImageDecoder_delete(decoder);
      return none;
    } else {
      const int32_t sample = std::max(1, requested_sample);
      int32_t out_width = width;
      int32_t out_height = height;
      if (sample > 1) {
        const int32_t target_width = std::max(1, width / sample);
        const int32_t target_height = std::max(1, height / sample);
        if (AImageDecoder_setTargetSize(decoder, target_width, target_height) == 0) {
          out_width = target_width;
          out_height = target_height;
        }
      }
      if (out_width <= 0 || out_height <= 0 ||
          static_cast<int64_t>(out_width) * out_height > 16'777'216) {
        AImageDecoder_delete(decoder);
        a_decoder_ok = false;
      } else if (AImageDecoder_setAndroidBitmapFormat(
                     decoder, ANDROID_BITMAP_FORMAT_RGBA_8888) != 0) {
        AImageDecoder_delete(decoder);
        a_decoder_ok = false;
      } else {
        const size_t stride = AImageDecoder_getMinimumStride(decoder);
        if (stride < static_cast<size_t>(out_width) * 4) {
          AImageDecoder_delete(decoder);
          a_decoder_ok = false;
        } else {
          const size_t bytes_in_pixels = stride * static_cast<size_t>(out_height);
          std::vector<uint8_t> rgba(bytes_in_pixels);
          if (AImageDecoder_decodeImage(decoder, rgba.data(), stride, rgba.size()) == 0) {
            AImageDecoder_delete(decoder);
            std::vector<int32_t> argb(static_cast<size_t>(out_width) * out_height);
            for (int32_t y = 0; y < out_height; ++y) {
              const uint8_t* row = rgba.data() + static_cast<size_t>(y) * stride;
              for (int32_t x = 0; x < out_width; ++x) {
                const uint8_t* pixel = row + static_cast<size_t>(x) * 4;
                argb[static_cast<size_t>(y) * out_width + x] =
                    (static_cast<int32_t>(pixel[3]) << 24) |
                    (static_cast<int32_t>(pixel[0]) << 16) |
                    (static_cast<int32_t>(pixel[1]) << 8) |
                    static_cast<int32_t>(pixel[2]);
              }
            }
            SetIntArray(out_info, 0, out_width);
            SetIntArray(out_info, 1, out_height);
            Value result{};
            result.ref = reinterpret_cast<ObjHeader*>(BuildPixelArray(state, argb));
            return result;
          }
          __android_log_print(ANDROID_LOG_WARN, "NestVmImage",
                              "image decode failed size=%zu stride=%zu", rgba.size(), stride);
          AImageDecoder_delete(decoder);
          a_decoder_ok = false;
        }
      }
    }
  }
  if (!a_decoder_ok) {
    // AImageDecoder 无法识别（例如 image/heic）：桥接宿主平台 BitmapFactory。
    Value fallback{};
    if (DecodeWithHostPlatform(state, bytes, std::max(1, requested_sample),
                               just_bounds, out_info, &fallback, ok)) {
      return fallback;
    }
  }
#else
  (void)state;
#endif
  return none;
}

} // namespace nestvm::runtime
