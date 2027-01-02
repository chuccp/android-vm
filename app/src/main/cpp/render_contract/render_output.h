#pragma once

#include <cstdint>
#include <memory>
#include <vector>
#include "render_contract/bitmap_payload.h"

namespace nestvm::render {

enum FirstFrameCondition : uint32_t {
  kActivityResumed = 1u << 0,
  kWindowAttached = 1u << 1,
  kTraversalComplete = 1u << 2,
  kRenderSubmitted = 1u << 3,
  kFramePresented = 1u << 4,
  kFirstFrameAll = 0x1f,
};

class DrawSink {
 public:
  virtual ~DrawSink() = default;
  virtual void OnFrameBegin() {}
  virtual void OnSave() = 0;
  virtual void OnRestore() = 0;
  virtual void OnRestoreToCount(int32_t count) = 0;
  virtual void OnTranslate(float dx, float dy) = 0;
  virtual void OnConcatMatrix(const float matrix[6]) = 0;
  virtual void OnSetMatrix(const float matrix[6]) = 0;
  virtual void OnClipRect(float left, float top, float right, float bottom) = 0;
  virtual void OnClipPath(const float* commands, int32_t count,
                          int32_t fill_type) {
    (void)commands;
    (void)count;
    (void)fill_type;
  }
  virtual void OnSaveLayerAlpha(float left, float top, float right,
                                float bottom, int32_t alpha) {
    (void)left;
    (void)top;
    (void)right;
    (void)bottom;
    (void)alpha;
  }
  // 嵌套 RenderNode 绘制引用（AOSP DisplayList 语义）：只有录制型 sink
  // （RenderNode 自身显示列表）需要保留引用，物化/回放 sink 默认忽略。
  virtual void OnDrawRenderNode(void* node) { (void)node; }
  virtual void OnFillRect(float left, float top, float right, float bottom,
                          uint32_t argb) = 0;
  // 渐变填充矩形（AOSP Canvas.drawRect(rect, Paint) + Paint.shader /
  // Paint.xfermode 语义）：
  //   gradient_type: 1 = LinearGradient, 2 = RadialGradient
  //   shader_params: linear {x0,y0,x1,y1}；radial {cx,cy,r,0}
  //   colors/positions: stop_count 个（ARGB int / float 0..1）
  //   tile_mode: 0 CLAMP / 1 REPEAT / 2 MIRROR
  //   local_matrix: 3x2 {a,b,c,d,e,f}，x'=a*x+c*y+e, y'=b*x+d*y+f
  //   blend_mode: PorterDuff.Mode ordinal（-1 = SRC_OVER 默认）
  virtual void OnFillRectGradient(float left, float top, float right,
                                  float bottom, int32_t gradient_type,
                                  const float shader_params[4],
                                  const int32_t* colors, const float* positions,
                                  int32_t stop_count, int32_t tile_mode,
                                  const float local_matrix[6],
                                  bool has_local_matrix, int32_t blend_mode) {
    (void)left;
    (void)top;
    (void)right;
    (void)bottom;
    (void)gradient_type;
    (void)shader_params;
    (void)colors;
    (void)positions;
    (void)stop_count;
    (void)tile_mode;
    (void)local_matrix;
    (void)has_local_matrix;
    (void)blend_mode;
  }
  virtual void OnDrawText(const uint16_t* chars, int32_t length, int32_t x,
                          int32_t y, float text_size, uint32_t argb) = 0;
  virtual void OnDrawTextStyled(const uint16_t* chars, int32_t length,
                                int32_t x, int32_t y, float text_size,
                                uint32_t argb, int32_t align,
                                float letter_spacing,
                                int64_t font_handle = 0,
                                float scale_x = 1.0f) {
    (void)align;
    (void)letter_spacing;
    (void)font_handle;
    (void)scale_x;
    OnDrawText(chars, length, x, y, text_size, argb);
  }
  virtual void OnDrawBitmap(int32_t source_width, int32_t source_height,
                            int32_t source_left, int32_t source_top,
                            int32_t source_right, int32_t source_bottom,
                            float dest_left, float dest_top, float dest_right,
                            float dest_bottom, const int32_t* pixels) = 0;
  // AOSP DisplayList 语义：Canvas.drawBitmap 只记录位图引用而不复制像素。
  // 默认退化为像素指针回调，录制型 sink 可覆盖为共享只读像素缓冲。
  virtual void OnDrawBitmapShared(
      int32_t source_width, int32_t source_height, int32_t source_left,
      int32_t source_top, int32_t source_right, int32_t source_bottom,
      float dest_left, float dest_top, float dest_right, float dest_bottom,
      const std::shared_ptr<const BitmapPayload>& pixels,
      int32_t paint_alpha = 255, uint32_t color_filter = 0,
      int32_t filter_mode = -1, int32_t blend_mode = -1) {
    (void)paint_alpha;
    (void)color_filter;
    (void)filter_mode;
    (void)blend_mode;
    OnDrawBitmap(source_width, source_height, source_left, source_top,
                 source_right, source_bottom, dest_left, dest_top, dest_right,
                 dest_bottom,
                 pixels ? reinterpret_cast<const int32_t*>(pixels->pixels())
                        : nullptr);
  }
  virtual void OnDrawLine(float x0, float y0, float x1, float y1,
                          float stroke, uint32_t argb, int32_t cap) = 0;
  virtual void OnDrawCircle(float cx, float cy, float radius, bool fill,
                            float stroke, uint32_t argb, int32_t style) = 0;
  virtual void OnDrawRoundRect(float left, float top, float right,
                               float bottom, float rx, float ry, bool fill,
                               float stroke, uint32_t argb,
                               int32_t style) = 0;
  // AOSP Canvas.drawPath(Path, Paint)：矢量路径进显示列表（宿主用
  // android.graphics.Path 按命令流重放），不再在快照期 CPU 光栅化成位图。
  // commands 为路径动词流（verb 0 moveTo/1 lineTo/2 quadTo/3 cubicTo/4 close
  // 后跟 float 坐标，同 Paint/Path.getCommandData 编码）；style/fill_type
  // 与 Canvas 其它绘制命令同 ordinal；cap/join 为 Paint 枚举 ordinal。
  virtual void OnDrawPath(const float* commands, int32_t count,
                          int32_t fill_type, int32_t style, float stroke,
                          uint32_t argb, int32_t cap, int32_t join,
                          bool antialias) {
    (void)commands;
    (void)count;
    (void)fill_type;
    (void)style;
    (void)stroke;
    (void)argb;
    (void)cap;
    (void)join;
    (void)antialias;
  }
  // Canvas.drawPath + Paint.maskFilter(BlurMaskFilter) / xfermode(PorterDuff)：
  // blur_radius>0 时宿主需按 blur_style 模糊路径遮罩；blend_mode>=0 为
  // PorterDuff.Mode ordinal（-1 = SRC_OVER）。默认退化为不带样式。
  virtual void OnDrawPathStyled(const float* commands, int32_t count,
                                int32_t fill_type, int32_t style,
                                float stroke, uint32_t argb, int32_t cap,
                                int32_t join, bool antialias,
                                float blur_radius, int32_t blur_style,
                                int32_t blend_mode) {
    (void)blur_radius;
    (void)blur_style;
    (void)blend_mode;
    OnDrawPath(commands, count, fill_type, style, stroke, argb, cap, join,
               antialias);
  }
  // AOSP Canvas.drawPath + Paint.shader(BitmapShader)（圆角图片等）：
  // 与 OnDrawPath 同参，附带 BitmapShader 的位图引用/平铺/局部矩阵。
  // 默认退化为不带 shader 的 OnDrawPath（子类未实现时保持旧行为）。
  virtual void OnDrawPathShader(
      const float* commands, int32_t count, int32_t fill_type, int32_t style,
      float stroke, uint32_t argb, int32_t cap, int32_t join, bool antialias,
      const float shader_matrix[6], int32_t tile_mode_x, int32_t tile_mode_y,
      const std::shared_ptr<const BitmapPayload>& bitmap,
      int32_t bitmap_width, int32_t bitmap_height) {
    (void)shader_matrix;
    (void)tile_mode_x;
    (void)tile_mode_y;
    (void)bitmap;
    (void)bitmap_width;
    (void)bitmap_height;
    OnDrawPath(commands, count, fill_type, style, stroke, argb, cap, join,
               antialias);
  }
  // AOSP Canvas.drawArc(RectF, startAngle, sweepAngle, useCenter, Paint)。
  // 颜色/描边/样式/cap 随命令下发，宿主直接按 Canvas.drawArc 语义绘制。
  virtual void OnDrawArc(float left, float top, float right, float bottom,
                         float start_angle, float sweep_angle, bool use_center,
                         bool fill, float stroke, uint32_t argb, int32_t style,
                         int32_t cap) {
    (void)left;
    (void)top;
    (void)right;
    (void)bottom;
    (void)start_angle;
    (void)sweep_angle;
    (void)use_center;
    (void)fill;
    (void)stroke;
    (void)argb;
    (void)style;
    (void)cap;
  }
};

inline DrawSink*& GlobalDrawSink() {
  static DrawSink* sink = nullptr;
  return sink;
}

inline void SetGlobalDrawSink(DrawSink* sink) { GlobalDrawSink() = sink; }
inline DrawSink* GetDrawSink() { return GlobalDrawSink(); }

class RenderOutput {
 public:
  virtual ~RenderOutput() = default;
  virtual void MarkCondition(uint32_t conditions) = 0;
  virtual bool first_frame_marked() const = 0;
  virtual bool PresentViewTree(std::vector<uint8_t> envelope) = 0;
};

using ViewTreeExporterFn = bool (*)(void* state, void* content_view,
                                    int32_t width, int32_t height,
                                    RenderOutput* output);

inline ViewTreeExporterFn& GlobalViewTreeExporter() {
  static ViewTreeExporterFn exporter = nullptr;
  return exporter;
}

inline void SetViewTreeExporter(ViewTreeExporterFn exporter) {
  GlobalViewTreeExporter() = exporter;
}

inline ViewTreeExporterFn GetViewTreeExporter() {
  return GlobalViewTreeExporter();
}

}  // namespace nestvm::render
