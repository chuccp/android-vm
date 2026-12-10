#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "render_contract/render_output.h"

namespace dexvm::render {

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
};

struct DrawCommand {
  DrawOp op = DrawOp::kSave;
  float f[4] = {};
  int32_t i[8] = {};
  uint32_t color = 0;
  std::u16string text;
  std::vector<uint32_t> bits;
};

// Records framework draw calls as pure DTOs. Protocol serialization remains in
// the bridge module, so framework only depends on render_contract.
class DrawCommandRecorder final : public DrawSink {
 public:
  void OnFrameBegin() override {
    stream_.clear();
    DrawCommand command;
    command.op = DrawOp::kFrameBegin;
    stream_.push_back(command);
  }

  void OnSave() override {
    DrawCommand command;
    command.op = DrawOp::kSave;
    stream_.push_back(command);
  }

  void OnRestore() override {
    DrawCommand command;
    command.op = DrawOp::kRestore;
    stream_.push_back(command);
  }

  void OnRestoreToCount(int32_t count) override {
    DrawCommand command;
    command.op = DrawOp::kRestoreToCount;
    command.i[0] = count;
    stream_.push_back(command);
  }

  void OnTranslate(float dx, float dy) override {
    DrawCommand command;
    command.op = DrawOp::kTranslate;
    command.f[0] = dx;
    command.f[1] = dy;
    stream_.push_back(command);
  }

  void OnConcatMatrix(const float matrix[6]) override {
    DrawCommand command;
    command.op = DrawOp::kConcatMatrix;
    for (int i = 0; i < 4; ++i) command.f[i] = matrix[i];
    command.i[0] = static_cast<int32_t>(matrix[4] * 4096.0f);
    command.i[1] = static_cast<int32_t>(matrix[5] * 4096.0f);
    stream_.push_back(command);
  }

  void OnSetMatrix(const float matrix[6]) override {
    DrawCommand command;
    command.op = DrawOp::kSetMatrix;
    for (int i = 0; i < 4; ++i) command.f[i] = matrix[i];
    command.i[0] = static_cast<int32_t>(matrix[4] * 4096.0f);
    command.i[1] = static_cast<int32_t>(matrix[5] * 4096.0f);
    stream_.push_back(command);
  }

  void OnClipRect(float left, float top, float right, float bottom) override {
    DrawCommand command;
    command.op = DrawOp::kClipRect;
    command.f[0] = left;
    command.f[1] = top;
    command.f[2] = right;
    command.f[3] = bottom;
    stream_.push_back(command);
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
    stream_.push_back(std::move(command));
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
    stream_.push_back(command);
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
    stream_.push_back(command);
  }

  void OnDrawText(const uint16_t* chars, int32_t length, int32_t x, int32_t y,
                  float text_size, uint32_t argb) override {
    OnDrawTextStyled(chars, length, x, y, text_size, argb, 0, 0.0f);
  }

  void OnDrawTextStyled(const uint16_t* chars, int32_t length, int32_t x,
                        int32_t y, float text_size, uint32_t argb,
                        int32_t align, float letter_spacing) override {
    DrawCommand command;
    command.op = DrawOp::kDrawText;
    command.i[0] = x;
    command.i[1] = y;
    command.i[2] = align;
    command.i[3] = static_cast<int32_t>(letter_spacing * 4096.0f);
    command.f[0] = text_size;
    command.color = argb;
    if (chars != nullptr && length > 0) {
      command.text.assign(reinterpret_cast<const char16_t*>(chars),
                          static_cast<size_t>(length));
    }
    stream_.push_back(std::move(command));
  }

  void OnDrawBitmap(int32_t source_width, int32_t source_height,
                    int32_t source_left, int32_t source_top,
                    int32_t source_right, int32_t source_bottom,
                    float dest_left, float dest_top, float dest_right,
                    float dest_bottom, const int32_t* pixels) override {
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
    if (pixels != nullptr && source_width > 0 && source_height > 0) {
      const size_t count = static_cast<size_t>(source_width) *
                           static_cast<size_t>(source_height);
      command.bits.resize(count);
      for (size_t index = 0; index < count; ++index) {
        uint32_t pixel = 0;
        std::memcpy(&pixel,
                    reinterpret_cast<const uint8_t*>(pixels) + index * 8,
                    sizeof(pixel));
        command.bits[index] = pixel;
      }
    }
    stream_.push_back(std::move(command));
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
    stream_.push_back(command);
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
    stream_.push_back(command);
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
    stream_.push_back(command);
  }

  const std::vector<DrawCommand>& stream() const { return stream_; }
  void Clear() { stream_.clear(); }

 private:
  std::vector<DrawCommand> stream_;
};

}  // namespace dexvm::render
