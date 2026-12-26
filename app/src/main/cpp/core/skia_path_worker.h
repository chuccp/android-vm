#pragma once

#include <cstdint>
#include <vector>

namespace nestvm::runtime {

enum class SkiaPathRequestOp : int {
  kBoolean = 1,
  kRasterize = 2,
  kDecodeImage = 3,
};

struct SkiaShaderSpec {
  enum class Type : int32_t {
    kNone = 0,
    kLinear = 1,
    kRadial = 2,
    kBitmap = 3,
  };
  Type type = Type::kNone;
  float params[4] = {};
  std::vector<int32_t> colors;
  std::vector<float> positions;
  int32_t tile_mode = 0;
  int32_t blend_mode = -1;
  int32_t filter_color = 0;
  int32_t filter_mode = -1;
  // BitmapShader：位图像素（ARGB int，行优先）、平铺模式、局部 3x2 矩阵
  // {a,b,c,d,e,f}（x'=a*x+c*y+e, y'=b*x+d*y+f）。
  int32_t bitmap_width = 0;
  int32_t bitmap_height = 0;
  std::vector<int32_t> bitmap_pixels;
  float bitmap_matrix[6] = {1, 0, 0, 1, 0, 0};
  int32_t tile_mode_x = 0;
  int32_t tile_mode_y = 0;
  // Shader.setLocalMatrix 的 3x2 {a,b,c,d,e,f}（linear/radial 通用）。
  float local_matrix[6] = {1, 0, 0, 1, 0, 0};
  bool has_local_matrix = false;
  // Paint.setMaskFilter(BlurMaskFilter)：radius 与 Blur 枚举序号。
  float mask_blur_radius = 0.0f;
  int32_t mask_blur_style = 0;
};

bool RequestSkiaPathBoolean(const std::vector<float>& path_a, int fill_a,
                            const std::vector<float>& path_b, int fill_b,
                            int path_op, std::vector<float>* result,
                            int timeout_ms = 5000);

bool RequestSkiaPathRaster(const std::vector<float>& path, int fill_type,
                           int left, int top, int width, int height, int color,
                           float stroke_width, int style, int cap, int join,
                           bool anti_alias, std::vector<int32_t>* pixels,
                           const SkiaShaderSpec* shader = nullptr,
                           int timeout_ms = 5000);

// Decode image bytes with the host platform codecs (android.graphics.
// BitmapFactory: HEIF/HEIC/AVIF/WebP/PNG/JPEG...). Used as a generic fallback
// when NDK AImageDecoder does not support a format present on the host.
bool RequestHostImageDecode(const std::vector<uint8_t>& data, int sample,
                            bool just_bounds, int* out_width, int* out_height,
                            std::vector<int32_t>* out_pixels,
                            int timeout_ms = 8000);

uint64_t HostSkiaPathNextRequest();
std::vector<uint8_t> HostSkiaPathRequestBytes(uint64_t id);
void HostSkiaPathComplete(uint64_t id, const std::vector<uint8_t>& response);

}  // namespace nestvm::runtime
