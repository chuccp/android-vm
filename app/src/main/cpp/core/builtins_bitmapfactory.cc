#include "core/builtins_api/bitmapfactory.h"

#include "core/bitmap_pixels.h"
#include "core/class_linker.h"
#include "core/skia_path_worker.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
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

// 主机平台编解码回落：NDK AImageDecoder 不支持的格式（如 HEIF/HEIC）交给
// 宿主 android.graphics.BitmapFactory（与直装 Android 的 BitmapFactory 同源）。
bool DecodeWithHostPlatform(const std::vector<uint8_t>& bytes, int sample,
                            bool just_bounds, VArray* out_info, int64_t* out_pixels,
                            bool* out_ok) {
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
    *out_pixels = 0;
    *out_ok = true;
    return true;
  }
  if (host_pixels.empty()) return false;
  const size_t bytes_count = host_pixels.size() * sizeof(int32_t);
  void* pixels = std::malloc(bytes_count);
  if (pixels == nullptr) return false;
  std::memcpy(pixels, host_pixels.data(), bytes_count);
  *out_pixels = static_cast<int64_t>(static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(pixels)));
  *out_ok = true;
  return true;
}

}  // namespace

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
  __android_log_print(ANDROID_LOG_INFO, "NestVmBmpDec",
                      "decode len=%d sample=%d bounds=%d hdr=%02x%02x%02x%02x", length,
                      requested_sample, (int)just_bounds, bytes.empty() ? 0 : bytes[0],
                      bytes.size() < 2 ? 0 : bytes[1], bytes.size() < 3 ? 0 : bytes[2],
                      bytes.size() < 4 ? 0 : bytes[3]);

#if defined(__ANDROID__)
  // 首选 NDK AImageDecoder（支持 JPEG/PNG/WebP/GIF/BMP 等）。
  AImageDecoder* decoder = nullptr;
  bool a_decoder_ok = AImageDecoder_createFromBuffer(bytes.data(), bytes.size(), &decoder) == 0 &&
                      decoder != nullptr;
  if (a_decoder_ok) {
    // 像素在 VM 内按 AOSP Java Bitmap 公开语义保存非预乘 ARGB；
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
      __android_log_print(ANDROID_LOG_INFO, "NestVmBmpDec", "bounds %dx%d", width, height);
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
          const size_t pixel_count = static_cast<size_t>(out_width) * out_height;
          const size_t bytes_in_pixels = stride * static_cast<size_t>(out_height);
          bool decoded = false;
          void* pixel_buffer = nullptr;
          if (stride == static_cast<size_t>(out_width) * 4) {
            // 直接解码进堆外像素缓冲区，再原地 RGBA→ARGB 字节交换，避免额外
            // 10MB 级中转缓冲与 Guest int[] 拷贝。
            pixel_buffer = std::malloc(pixel_count * sizeof(uint32_t));
            if (pixel_buffer != nullptr &&
                AImageDecoder_decodeImage(decoder, pixel_buffer, stride,
                                          bytes_in_pixels) == 0) {
              uint8_t* raw = static_cast<uint8_t*>(pixel_buffer);
              for (size_t i = 0; i < pixel_count; ++i) {
                const uint8_t r = raw[i * 4];
                raw[i * 4] = raw[i * 4 + 2];
                raw[i * 4 + 2] = r;
              }
              decoded = true;
            }
          } else {
            std::vector<uint8_t> rgba(bytes_in_pixels);
            if (AImageDecoder_decodeImage(decoder, rgba.data(), stride, rgba.size()) == 0) {
              pixel_buffer = std::malloc(pixel_count * sizeof(uint32_t));
              if (pixel_buffer != nullptr) {
                int32_t* argb = static_cast<int32_t*>(pixel_buffer);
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
                decoded = true;
              }
            }
          }
          AImageDecoder_delete(decoder);
          if (decoded) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmBmpDec", "decoded %dx%d sample=%d",
                                out_width, out_height, sample);
            SetIntArray(out_info, 0, out_width);
            SetIntArray(out_info, 1, out_height);
            Value result{};
            result.l = static_cast<int64_t>(static_cast<uint64_t>(
                reinterpret_cast<uintptr_t>(pixel_buffer)));
            return result;
          }
          if (pixel_buffer != nullptr) std::free(pixel_buffer);
          __android_log_print(ANDROID_LOG_WARN, "NestVmImage",
                              "image decode failed size=%dx%d stride=%zu", out_width,
                              out_height, stride);
          a_decoder_ok = false;
        }
      }
    }
  }
  if (!a_decoder_ok) {
    // AImageDecoder 无法识别（例如 image/heic）：桥接宿主平台 BitmapFactory。
    __android_log_print(ANDROID_LOG_INFO, "NestVmBmpDec", "fallback host len=%zu",
                        bytes.size());
    int64_t host_pixels = 0;
    if (DecodeWithHostPlatform(bytes, std::max(1, requested_sample),
                               just_bounds, out_info, &host_pixels, ok)) {
      Value result{};
      result.l = host_pixels;
      return result;
    }
  }
#else
  (void)state;
#endif
  __android_log_print(ANDROID_LOG_WARN, "NestVmBmpDec", "decode failed len=%zu", bytes.size());
  return none;
}

}  // namespace nestvm::runtime
