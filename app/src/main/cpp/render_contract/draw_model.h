#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "render_contract/render_output.h"
#include "render_contract/bitmap_payload.h"

namespace nestvm::render {

enum class DrawOp : uint8_t {
  kSave = 1,
  kRestore = 2,
  kRestoreToCount = 3,
  kTranslate = 4,
  kConcatMatrix = 5,
  kSetMatrix = 6,
  kClipRect = 7,
  kFillRect = 8,
  kDrawText = 9,
  kDrawBitmap = 10,
  kDrawLine = 11,
  kDrawCircle = 12,
  kFrameBegin = 13,
  kDrawRoundRect = 14,
  kSaveLayerAlpha = 15,
  kClipPath = 16,
  // 渐变填充矩形（Paint.shader + localMatrix + xfermode）。payload 见 bits：
  // 前 4 个 u32 是 shader params 的 float 位形，随后 6 个是 local matrix
  // {a,b,c,d,e,f} 的 float 位形，再后面依次是 stop_count 个 colors 与
  // stop_count 个 positions（float 位形）。
  kFillRectGradient = 17,
  // 嵌套 RenderNode 引用（AOSP HWUI DisplayList 中的 drawRenderNode 节点）：
  // 回放时按子节点当前 alpha/transform/clip 实时展开，避免把录制时刻的
  // 子节点属性烘焙进父显示列表。
  kDrawRenderNode = 18,
  // 位图引用绘制：像素数据提升到 SceneFrame 资源表（kImagePixels）去重，
  // 命令本身只携带 resource_id（i[6]），避免每帧/每条重放流重复搬运整张位图。
  kDrawImageResource = 19,
  kDrawArc = 20,
  // 矢量路径绘制：i[0]=style i[1]=stroke*4096 i[2]=cap i[3]=join i[4]=antialias
  // i[5]=fill_type i[6]=blur_style i[7]=PorterDuff ordinal(-1=SRC_OVER)，
  // f[0]=BlurMaskFilter radius；bits 为路径动词流（float 位形）。
  kDrawPath = 21,
  // 矢量路径 + Paint BitmapShader（圆角图片等）：
  // f[0]=位图宽 f[1]=位图高 f[2]=tileModeX f[3]=tileModeY，
  // i[0..5] 同 kDrawPath，i[6]=位图资源（image_bits token -> resource_id），
  // i[7]=路径动词流字数；bits = 路径动词流 + 6 个 shader 局部矩阵 float 位形。
  kDrawPathShader = 22,
};

struct DrawCommand {
  DrawOp op = DrawOp::kSave;
  float f[4] = {};
  int32_t i[8] = {};
  uint32_t color = 0;
  std::u16string text;
  std::vector<uint32_t> bits;
  // kDrawBitmap 的共享像素缓冲（AOSP 位图引用语义）；非空时 bits 为空。
  std::shared_ptr<const BitmapPayload> image_bits;
  void* render_node = nullptr;
};

// Records framework draw calls as pure DTOs. Protocol serialization remains in
// the bridge module, so framework only depends on render_contract.
class DrawCommandRecorder final : public DrawSink {
 public:
  void OnFrameBegin() override {
    stream_.clear();
    DrawCommand command;
    command.op = DrawOp::kFrameBegin;
    AppendStream(command);
  }

  void OnSave() override {
    DrawCommand command;
    command.op = DrawOp::kSave;
    AppendStream(command);
  }

  void OnRestore() override {
    DrawCommand command;
    command.op = DrawOp::kRestore;
    AppendStream(command);
  }

  void OnRestoreToCount(int32_t count) override {
    DrawCommand command;
    command.op = DrawOp::kRestoreToCount;
    command.i[0] = count;
    AppendStream(command);
  }

  void OnTranslate(float dx, float dy) override {
    DrawCommand command;
    command.op = DrawOp::kTranslate;
    command.f[0] = dx;
    command.f[1] = dy;
    AppendStream(command);
  }

  void OnConcatMatrix(const float matrix[6]) override {
    DrawCommand command;
    command.op = DrawOp::kConcatMatrix;
    for (int i = 0; i < 4; ++i) command.f[i] = matrix[i];
    command.i[0] = static_cast<int32_t>(matrix[4] * 4096.0f);
    command.i[1] = static_cast<int32_t>(matrix[5] * 4096.0f);
    AppendStream(command);
  }

  void OnSetMatrix(const float matrix[6]) override {
    DrawCommand command;
    command.op = DrawOp::kSetMatrix;
    for (int i = 0; i < 4; ++i) command.f[i] = matrix[i];
    command.i[0] = static_cast<int32_t>(matrix[4] * 4096.0f);
    command.i[1] = static_cast<int32_t>(matrix[5] * 4096.0f);
    AppendStream(command);
  }

  void OnClipRect(float left, float top, float right, float bottom) override {
    DrawCommand command;
    command.op = DrawOp::kClipRect;
    command.f[0] = left;
    command.f[1] = top;
    command.f[2] = right;
    command.f[3] = bottom;
    AppendStream(command);
  }

  void OnClipPath(const float* commands, int32_t count,
                  int32_t fill_type) override {
    if (commands == nullptr || count <= 0) return;
    DrawCommand command;
    command.op = DrawOp::kClipPath;
    command.i[0] = fill_type;
    command.bits.resize(static_cast<size_t>(count));
    std::memcpy(command.bits.data(), commands,
                sizeof(float) * static_cast<size_t>(count));
    AppendStream(std::move(command));
  }

  void OnSaveLayerAlpha(float left, float top, float right, float bottom,
                        int32_t alpha) override {
    DrawCommand command;
    command.op = DrawOp::kSaveLayerAlpha;
    command.f[0] = left;
    command.f[1] = top;
    command.f[2] = right;
    command.f[3] = bottom;
    command.i[0] = alpha;
    AppendStream(command);
  }

  void OnDrawRenderNode(void* node) override {
    if (node == nullptr) return;
    DrawCommand command;
    command.op = DrawOp::kDrawRenderNode;
    command.render_node = node;
    AppendStream(command);
  }

  void OnFillRect(float left, float top, float right, float bottom,
                  uint32_t argb) override {
    DrawCommand command;
    command.op = DrawOp::kFillRect;
    command.f[0] = left;
    command.f[1] = top;
    command.f[2] = right;
    command.f[3] = bottom;
    command.color = argb;
    AppendStream(command);
  }

  void OnFillRectGradient(float left, float top, float right, float bottom,
                          int32_t gradient_type, const float shader_params[4],
                          const int32_t* colors, const float* positions,
                          int32_t stop_count, int32_t tile_mode,
                          const float local_matrix[6],
                          bool has_local_matrix, int32_t blend_mode) override {
    if (colors == nullptr || stop_count <= 0) return;
    if (stop_count > 64) stop_count = 64;
    DrawCommand command;
    command.op = DrawOp::kFillRectGradient;
    command.f[0] = left;
    command.f[1] = top;
    command.f[2] = right;
    command.f[3] = bottom;
    command.i[0] = gradient_type;
    command.i[1] = tile_mode;
    command.i[2] = blend_mode;
    command.i[3] = stop_count;
    command.i[4] = has_local_matrix ? 1 : 0;
    auto fbits = [](float value) {
      uint32_t bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      return bits;
    };
    const size_t total = 4 + 6 + static_cast<size_t>(stop_count) * 2;
    command.bits.resize(total, 0);
    for (int i = 0; i < 4; ++i) {
      command.bits[static_cast<size_t>(i)] =
          shader_params == nullptr ? 0 : fbits(shader_params[i]);
    }
    for (int i = 0; i < 6; ++i) {
      command.bits[4 + static_cast<size_t>(i)] =
          (has_local_matrix && local_matrix != nullptr)
              ? fbits(local_matrix[i]) : fbits(i % 3 == 2 ? 0.0f : 1.0f);
    }
    for (int i = 0; i < stop_count; ++i) {
      command.bits[10 + static_cast<size_t>(i)] =
          static_cast<uint32_t>(colors[i]);
      command.bits[10 + static_cast<size_t>(stop_count) +
                   static_cast<size_t>(i)] =
          positions == nullptr ? 0u
                               : fbits(positions[i]);
    }
    AppendStream(std::move(command));
  }

  void OnDrawText(const uint16_t* chars, int32_t length, int32_t x, int32_t y,
                  float text_size, uint32_t argb) override {
    OnDrawTextStyled(chars, length, x, y, text_size, argb, 0, 0.0f, 0, 1.0f);
  }

  void OnDrawTextStyled(const uint16_t* chars, int32_t length, int32_t x,
                        int32_t y, float text_size, uint32_t argb,
                        int32_t align, float letter_spacing,
                        int64_t font_handle, float scale_x) override {
    DrawCommand command;
    command.op = DrawOp::kDrawText;
    command.i[0] = x;
    command.i[1] = y;
    command.i[2] = align;
    command.i[3] = static_cast<int32_t>(letter_spacing * 4096.0f);
    // i[4..5] 存 Typeface 宿主字体句柄（低/高 32 位），f[1] 存 textScaleX；
    // 宿主回放据此给 Paint 绑定字体，保证 APK 图标字体（私有区码点）出字形。
    command.i[4] = static_cast<int32_t>(static_cast<uint32_t>(font_handle));
    command.i[5] = static_cast<int32_t>(
        static_cast<uint32_t>(static_cast<uint64_t>(font_handle) >> 32));
    command.f[0] = text_size;
    command.f[1] = scale_x > 0.0f ? scale_x : 1.0f;
    command.color = argb;
    if (chars != nullptr && length > 0) {
      command.text.assign(reinterpret_cast<const char16_t*>(chars),
                          static_cast<size_t>(length));
    }
    AppendStream(std::move(command));
  }

  void OnDrawBitmap(int32_t source_width, int32_t source_height,
                    int32_t source_left, int32_t source_top,
                    int32_t source_right, int32_t source_bottom,
                    float dest_left, float dest_top, float dest_right,
                    float dest_bottom, const int32_t* pixels) override {
    std::shared_ptr<const BitmapPayload> shared;
    if (pixels != nullptr && source_width > 0 && source_height > 0) {
      const size_t count = static_cast<size_t>(source_width) *
                           static_cast<size_t>(source_height);
      auto bytes = std::make_shared<std::vector<uint8_t>>(8 + count * 4);
      std::memcpy(bytes->data(), &source_width, 4);
      std::memcpy(bytes->data() + 4, &source_height, 4);
      std::memcpy(bytes->data() + 8, pixels, count * sizeof(uint32_t));
      auto payload = std::make_shared<BitmapPayload>();
      payload->bytes = std::move(bytes);
      payload->width = source_width;
      payload->height = source_height;
      shared = std::move(payload);
    }
    OnDrawBitmapShared(source_width, source_height, source_left, source_top,
                       source_right, source_bottom, dest_left, dest_top,
                       dest_right, dest_bottom, shared, 255, 0, -1, -1);
  }

  void OnDrawBitmapShared(
      int32_t source_width, int32_t source_height, int32_t source_left,
      int32_t source_top, int32_t source_right, int32_t source_bottom,
      float dest_left, float dest_top, float dest_right, float dest_bottom,
      const std::shared_ptr<const BitmapPayload>& pixels,
      int32_t paint_alpha, uint32_t color_filter, int32_t filter_mode,
      int32_t blend_mode) override {
    DrawCommand command;
    command.op = DrawOp::kDrawBitmap;
    command.i[0] = source_width;
    command.i[1] = source_height;
    command.i[2] = source_left;
    command.i[3] = source_top;
    command.i[4] = source_right;
    command.i[5] = source_bottom;
    command.f[0] = dest_left;
    command.f[1] = dest_top;
    command.f[2] = dest_right;
    command.f[3] = dest_bottom;
    // i[6] 保留给 kDrawImageResource 化时的资源 token；i[7] 打包
    // Paint 对 drawBitmap 生效的 alpha / PorterDuffColorFilter / xfermode：
    // bit20=1 表示新编码，bits0..7=alpha，bits8..12=filterMode+1，
    // bits13..17=blendMode+1。
    const int32_t flags =
        0x100000 | (paint_alpha & 0xff) |
        (((filter_mode + 1) & 0x1f) << 8) |
        (((blend_mode + 1) & 0x1f) << 13);
    command.i[7] = flags;
    command.color = color_filter;
    command.image_bits = pixels;
    AppendStream(std::move(command));
  }

  void OnDrawLine(float x0, float y0, float x1, float y1, float stroke,
                  uint32_t argb, int32_t cap) override {
    DrawCommand command;
    command.op = DrawOp::kDrawLine;
    command.f[0] = x0;
    command.f[1] = y0;
    command.f[2] = x1;
    command.f[3] = y1;
    command.i[0] = static_cast<int32_t>(stroke * 4096.0f);
    command.color = argb;
    command.i[1] = cap;
    AppendStream(command);
  }

  void OnDrawCircle(float cx, float cy, float radius, bool fill, float stroke,
                    uint32_t argb, int32_t style) override {
    DrawCommand command;
    command.op = DrawOp::kDrawCircle;
    command.f[0] = cx;
    command.f[1] = cy;
    command.f[2] = radius;
    command.i[0] = fill ? 1 : 0;
    command.i[1] = static_cast<int32_t>(stroke * 4096.0f);
    command.i[2] = style;
    command.color = argb;
    AppendStream(command);
  }

  void OnDrawRoundRect(float left, float top, float right, float bottom,
                       float rx, float ry, bool fill, float stroke,
                       uint32_t argb, int32_t style) override {
    DrawCommand command;
    command.op = DrawOp::kDrawRoundRect;
    command.f[0] = left;
    command.f[1] = top;
    command.f[2] = right;
    command.f[3] = bottom;
    command.i[0] = static_cast<int32_t>(rx * 4096.0f);
    command.i[1] = static_cast<int32_t>(ry * 4096.0f);
    command.i[2] = fill ? 1 : 0;
    command.i[3] = static_cast<int32_t>(stroke * 4096.0f);
    command.i[4] = style;
    command.color = argb;
    AppendStream(command);
  }

  void OnDrawPath(const float* commands, int32_t count, int32_t fill_type,
                  int32_t style, float stroke, uint32_t argb, int32_t cap,
                  int32_t join, bool antialias) override {
    OnDrawPathStyled(commands, count, fill_type, style, stroke, argb, cap, join,
                     antialias, 0.0f, 0, -1);
  }

  void OnDrawPathStyled(const float* commands, int32_t count,
                        int32_t fill_type, int32_t style, float stroke,
                        uint32_t argb, int32_t cap, int32_t join,
                        bool antialias, float blur_radius,
                        int32_t blur_style, int32_t blend_mode) override {
    if (commands == nullptr || count <= 0) return;
    DrawCommand command;
    command.op = DrawOp::kDrawPath;
    command.f[0] = blur_radius;
    command.i[0] = style;
    command.i[1] = static_cast<int32_t>(stroke * 4096.0f);
    command.i[2] = cap;
    command.i[3] = join;
    command.i[4] = antialias ? 1 : 0;
    command.i[5] = fill_type;
    command.i[6] = blur_style;
    command.i[7] = blend_mode;
    command.color = argb;
    command.bits.resize(static_cast<size_t>(count));
    std::memcpy(command.bits.data(), commands,
                sizeof(float) * static_cast<size_t>(count));
    AppendStream(std::move(command));
  }

  void OnDrawPathShader(
      const float* commands, int32_t count, int32_t fill_type, int32_t style,
      float stroke, uint32_t argb, int32_t cap, int32_t join, bool antialias,
      const float shader_matrix[6], int32_t tile_mode_x, int32_t tile_mode_y,
      const std::shared_ptr<const BitmapPayload>& bitmap,
      int32_t bitmap_width, int32_t bitmap_height) override {
    if (commands == nullptr || count <= 0 || bitmap == nullptr ||
        bitmap_width <= 0 || bitmap_height <= 0) {
      OnDrawPath(commands, count, fill_type, style, stroke, argb, cap, join,
                 antialias);
      return;
    }
    DrawCommand command;
    command.op = DrawOp::kDrawPathShader;
    command.f[0] = static_cast<float>(bitmap_width);
    command.f[1] = static_cast<float>(bitmap_height);
    command.f[2] = static_cast<float>(tile_mode_x);
    command.f[3] = static_cast<float>(tile_mode_y);
    command.i[0] = style;
    command.i[1] = static_cast<int32_t>(stroke * 4096.0f);
    command.i[2] = cap;
    command.i[3] = join;
    command.i[4] = antialias ? 1 : 0;
    command.i[5] = fill_type;
    command.i[6] = 0;
    command.i[7] = count;
    command.color = argb;
    command.bits.resize(static_cast<size_t>(count) + 6);
    std::memcpy(command.bits.data(), commands,
                sizeof(float) * static_cast<size_t>(count));
    for (int i = 0; i < 6; ++i) {
      float value = shader_matrix == nullptr ? (i % 3 == 2 ? 0.0f : 1.0f)
                                             : shader_matrix[i];
      uint32_t bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      command.bits[static_cast<size_t>(count) + static_cast<size_t>(i)] = bits;
    }
    command.image_bits = bitmap;
    AppendStream(std::move(command));
  }

  void OnDrawArc(float left, float top, float right, float bottom,
                 float start_angle, float sweep_angle, bool use_center,
                 bool fill, float stroke, uint32_t argb, int32_t style,
                 int32_t cap) override {
    DrawCommand command;
    command.op = DrawOp::kDrawArc;
    command.f[0] = left;
    command.f[1] = top;
    command.f[2] = right;
    command.f[3] = bottom;
    uint32_t start_bits = 0;
    uint32_t sweep_bits = 0;
    std::memcpy(&start_bits, &start_angle, sizeof(start_bits));
    std::memcpy(&sweep_bits, &sweep_angle, sizeof(sweep_bits));
    command.i[0] = static_cast<int32_t>(start_bits);
    command.i[1] = static_cast<int32_t>(sweep_bits);
    command.i[2] = use_center ? 1 : 0;
    command.i[3] = fill ? 1 : 0;
    command.i[4] = static_cast<int32_t>(stroke * 4096.0f);
    command.i[5] = style;
    command.i[6] = cap;
    command.color = argb;
    AppendStream(command);
  }

  // 同一个渲染节点/画布可能被不同线程并发绘制（例如离屏位图文字
  // 光栅化线程与 UI 线程），命令表必须串行写入，否则 vector 扩容时
  // 会并发释放同一块旧缓冲并破坏宿主分配器元数据。
  std::vector<DrawCommand> stream() const {
    std::lock_guard<std::mutex> lock(stream_mutex_);
    return stream_;
  }
  void Clear() {
    std::lock_guard<std::mutex> lock(stream_mutex_);
    stream_.clear();
  }

 private:
  void AppendStream(DrawCommand command) {
    std::lock_guard<std::mutex> lock(stream_mutex_);
    stream_.push_back(std::move(command));
  }
  mutable std::mutex stream_mutex_;
  std::vector<DrawCommand> stream_;
};

}  // namespace nestvm::render
