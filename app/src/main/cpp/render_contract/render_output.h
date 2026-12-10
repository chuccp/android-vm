#pragma once

#include <cstdint>
#include <vector>

namespace dexvm::render {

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
  virtual void OnFillRect(float left, float top, float right, float bottom,
                          uint32_t argb) = 0;
  virtual void OnDrawText(const uint16_t* chars, int32_t length, int32_t x,
                          int32_t y, float text_size, uint32_t argb) = 0;
  virtual void OnDrawTextStyled(const uint16_t* chars, int32_t length,
                                int32_t x, int32_t y, float text_size,
                                uint32_t argb, int32_t align,
                                float letter_spacing) {
    (void)align;
    (void)letter_spacing;
    OnDrawText(chars, length, x, y, text_size, argb);
  }
  virtual void OnDrawBitmap(int32_t source_width, int32_t source_height,
                            int32_t source_left, int32_t source_top,
                            int32_t source_right, int32_t source_bottom,
                            float dest_left, float dest_top, float dest_right,
                            float dest_bottom, const int32_t* pixels) = 0;
  virtual void OnDrawLine(float x0, float y0, float x1, float y1,
                          float stroke, uint32_t argb, int32_t cap) = 0;
  virtual void OnDrawCircle(float cx, float cy, float radius, bool fill,
                            float stroke, uint32_t argb, int32_t style) = 0;
  virtual void OnDrawRoundRect(float left, float top, float right,
                               float bottom, float rx, float ry, bool fill,
                               float stroke, uint32_t argb,
                               int32_t style) = 0;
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

}  // namespace dexvm::render
