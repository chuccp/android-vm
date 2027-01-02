#include "framework/render.h"

#include "core/font_worker.h"
#include "core/skia_path_worker.h"

#include <algorithm>
#include <atomic>
#include <android/log.h>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace nestvm::framework {

void Canvas::InitClip() {
  clip_l_ = 0;
  clip_t_ = 0;
  clip_r_ = Width();
  clip_b_ = Height();
}

void Canvas::SetExternalPixels(uint32_t *px, int32_t w, int32_t h) {
  ext_pixels_ = px;
  ext_w_ = w;
  ext_h_ = h;
  clip_mask_.reset();
  InitClip();
}

void Canvas::ClipPathMask(const std::vector<float> &commands, int32_t fill_type) {
  if (ext_pixels_ == nullptr || ext_w_ <= 0 || ext_h_ <= 0 || commands.empty()) return;
  float min_x = 1e30f, min_y = 1e30f, max_x = -1e30f, max_y = -1e30f;
  size_t cursor = 0;
  while (cursor < commands.size()) {
    int32_t verb = static_cast<int32_t>(commands[cursor++]);
    int32_t points = verb == 0 || verb == 1 ? 1 : verb == 2 ? 2 : verb == 3 ? 3 : 0;
    if (cursor + static_cast<size_t>(points) * 2 > commands.size()) break;
    for (int32_t i = 0; i < points; ++i) {
      float x = commands[cursor++];
      float y = commands[cursor++];
      min_x = std::min(min_x, x); min_y = std::min(min_y, y);
      max_x = std::max(max_x, x); max_y = std::max(max_y, y);
    }
  }
  if (min_x > max_x || min_y > max_y) return;
  const int32_t left = static_cast<int32_t>(std::floor(min_x)) - 1;
  const int32_t top = static_cast<int32_t>(std::floor(min_y)) - 1;
  const int32_t width = static_cast<int32_t>(std::ceil(max_x)) + 1 - left;
  const int32_t height = static_cast<int32_t>(std::ceil(max_y)) + 1 - top;
  if (width <= 0 || height <= 0 || static_cast<int64_t>(width) * height > 16 * 1024 * 1024) return;
  std::vector<int32_t> raster;
  nestvm::runtime::SkiaShaderSpec empty_shader;
  if (!nestvm::runtime::RequestSkiaPathRaster(commands, fill_type, left, top,
                                               width, height, 0xFFFFFFFFu, 0.0f,
                                               0, 0, 0, true, &raster, &empty_shader) ||
      raster.size() < static_cast<size_t>(width) * height) {
    return;
  }
  const size_t total = static_cast<size_t>(ext_w_) * ext_h_;
  auto next = clip_mask_ != nullptr
      ? std::make_shared<std::vector<uint8_t>>(*clip_mask_)
      : std::make_shared<std::vector<uint8_t>>(total, 1);
  const float a = m_[0], b = m_[1], c = m_[2], d = m_[3], e = m_[4], f = m_[5];
  const float det = a * d - b * c;
  if (std::fabs(det) < 1e-6f) return;
  for (int32_t dy = 0; dy < ext_h_; dy++) {
    for (int32_t dx = 0; dx < ext_w_; dx++) {
      size_t idx = static_cast<size_t>(dy) * ext_w_ + dx;
      if ((*next)[idx] == 0) continue;
      float qx = static_cast<float>(dx) + 0.5f - e;
      float qy = static_cast<float>(dy) + 0.5f - f;
      float lx = (d * qx - c * qy) / det;
      float ly = (-b * qx + a * qy) / det;
      int32_t rx = static_cast<int32_t>(std::floor(lx)) - left;
      int32_t ry = static_cast<int32_t>(std::floor(ly)) - top;
      if (rx < 0 || ry < 0 || rx >= width || ry >= height) {
        (*next)[idx] = 0;
        continue;
      }
      uint32_t alpha = static_cast<uint32_t>(raster[static_cast<size_t>(ry) * width + rx]) >> 24;
      if (alpha < 128) (*next)[idx] = 0;
    }
  }
  clip_mask_ = next;
}

int32_t Canvas::Width() const {
  if (ext_pixels_ != nullptr)
    return ext_w_;
  return vp_w_;
}

int32_t Canvas::Height() const {
  if (ext_pixels_ != nullptr)
    return ext_h_;
  return vp_h_;
}

void Canvas::PushViewport(int32_t w, int32_t h) {
  viewport_stack_.push_back({vp_w_, vp_h_, clip_l_, clip_t_, clip_r_, clip_b_});
  // Canvas(Bitmap) 的外置像素面保持位图口径（getWidth/getHeight = 位图尺寸）。
  if (ext_pixels_ != nullptr) return;
  vp_w_ = std::max(0, w);
  vp_h_ = std::max(0, h);
  // 局部 [0,w]x[0,h] 经当前矩阵映射到设备坐标后与现有 clip 求交（静默裁剪，
  // 不向 DrawSink 记录与宿主节点局部投影重复的 clip 命令）。
  float x0f, y0f, x1f, y1f;
  MapPoint(0.0f, 0.0f, &x0f, &y0f);
  MapPoint(static_cast<float>(w), static_cast<float>(h), &x1f, &y1f);
  int32_t x0 = static_cast<int32_t>(std::floor(std::min(x0f, x1f)));
  int32_t y0 = static_cast<int32_t>(std::floor(std::min(y0f, y1f)));
  int32_t x1 = static_cast<int32_t>(std::ceil(std::max(x0f, x1f)));
  int32_t y1 = static_cast<int32_t>(std::ceil(std::max(y0f, y1f)));
  clip_l_ = std::max(clip_l_, x0);
  clip_t_ = std::max(clip_t_, y0);
  clip_r_ = std::min(clip_r_, x1);
  clip_b_ = std::min(clip_b_, y1);
}

void Canvas::PopViewport() {
  if (viewport_stack_.empty()) return;
  ViewportState st = viewport_stack_.back();
  viewport_stack_.pop_back();
  vp_w_ = st.w;
  vp_h_ = st.h;
  clip_l_ = st.cl;
  clip_t_ = st.ct;
  clip_r_ = st.cr;
  clip_b_ = st.cb;
}

bool Canvas::GetClipBounds(int32_t out[4]) const {
  out[0] = clip_l_;
  out[1] = clip_t_;
  out[2] = clip_r_;
  out[3] = clip_b_;
  return clip_r_ > clip_l_ && clip_b_ > clip_t_;
}

void Canvas::MapPoint(float x, float y, float *ox, float *oy) const {
  *ox = m_[0] * x + m_[2] * y + m_[4];
  *oy = m_[1] * x + m_[3] * y + m_[5];
}

uint32_t *Canvas::RowPtr(int32_t y) {
  // 自绘位图轨已退役：像素直写只剩 Canvas(Bitmap) 外置像素面。
  if (ext_pixels_ == nullptr)
    return nullptr;
  // Guest int[] 为紧凑 4 字节/元素（ARGB 像素）。
  return ext_pixels_ + static_cast<size_t>(y) * ext_w_;
}

void Canvas::FillDevice(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                        uint32_t argb) {
  x0 = std::max(x0, clip_l_);
  y0 = std::max(y0, clip_t_);
  x1 = std::min(x1, clip_r_);
  y1 = std::min(y1, clip_b_);
  for (int32_t y = y0; y < y1; y++) {
    uint32_t *row = RowPtr(y);
    if (row == nullptr)
      return;
    for (int32_t x = x0; x < x1; x++) {
      if (!PixelAllowed(x, y)) continue;
      row[static_cast<size_t>(x)] = argb;
    }
  }
}

void Canvas::FillRect(int32_t l, int32_t t, int32_t r, int32_t b,
                      uint32_t argb) {
  FillRectF(static_cast<float>(l), static_cast<float>(t), static_cast<float>(r),
            static_cast<float>(b), argb);
}

void Canvas::FillRectF(float l, float t, float r, float b, uint32_t argb) {
  // 缝A：命令记录（自绘像素轨退役后与像素面解耦）。
  if (sink_ != nullptr && !record_suppress_)
    sink_->OnFillRect(l, t, r, b, argb);
  if (ext_pixels_ == nullptr)
    return; // 像素直写只剩 Canvas(Bitmap) 外置面
  float x0f, y0f, x1f, y1f;
  MapPoint(l, t, &x0f, &y0f);
  MapPoint(r, b, &x1f, &y1f);
  int32_t x0 = static_cast<int32_t>(std::floor(std::min(x0f, x1f)));
  int32_t y0 = static_cast<int32_t>(std::floor(std::min(y0f, y1f)));
  int32_t x1 = static_cast<int32_t>(std::ceil(std::max(x0f, x1f)));
  int32_t y1 = static_cast<int32_t>(std::ceil(std::max(y0f, y1f)));
  FillDevice(x0, y0, x1, y1, argb);
}

void Canvas::DrawText(const uint16_t *chars, int32_t len, int32_t x, int32_t y,
                      float text_size, uint32_t argb) {
  if (chars == nullptr || len <= 0)
    return;
  // 缝A：drawText 进协议流（8x8 字体光栅化已退役，不产像素）。
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnDrawText(chars, len, x, y, text_size, argb);
  }
}

void Canvas::DrawTextStyled(const uint16_t *chars, int32_t len, int32_t x,
                            int32_t y, float text_size, uint32_t argb,
                            int32_t align, float letter_spacing,
                            int64_t font_handle, float scale_x) {
  if (chars == nullptr || len <= 0)
    return;
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnDrawTextStyled(chars, len, x, y, text_size, argb, align,
                            letter_spacing, font_handle, scale_x);
  }
  if (ext_pixels_ == nullptr || ext_w_ <= 0 || ext_h_ <= 0)
    return;
  // Canvas(Bitmap).drawText：宿主真字体栈把文本光栅化为 ARGB 像素，
  // 再按当前矩阵映射到外置像素面做 source-over 合成（不覆盖已有内容）。
  std::u16string text(reinterpret_cast<const char16_t *>(chars),
                      static_cast<size_t>(len));
  std::vector<uint32_t> src(static_cast<size_t>(ext_w_) * ext_h_);
  const bool rh_ok = nestvm::runtime::RenderHostText(font_handle, text_size, scale_x, argb,
                                      align, static_cast<float>(x),
                                      static_cast<float>(y), ext_w_, ext_h_, text,
                                      src.data());
  {
    static std::atomic<int> eg_n{0};
    if (eg_n.fetch_add(1) < 40) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmGlyph",
                          "Bitmap.drawText ok=%d %dx%d len=%zu size=%.1f fh=%lld argb=%08x",
                          rh_ok ? 1 : 0, ext_w_, ext_h_, text.size(),
                          static_cast<double>(text_size),
                          (long long)font_handle, argb);
    }
  }
  if (!rh_ok) {
    return;
  }
  const float a = m_[0], b = m_[1], c = m_[2], d = m_[3], e = m_[4], f = m_[5];
  const float det = a * d - b * c;
  const bool identity = (a == 1.0f && b == 0.0f && c == 0.0f && d == 1.0f);
  float x0f, y0f, x1f, y1f;
  MapPoint(0.0f, 0.0f, &x0f, &y0f);
  MapPoint(static_cast<float>(ext_w_), static_cast<float>(ext_h_), &x1f, &y1f);
  int32_t x0 = std::max(clip_l_, static_cast<int32_t>(std::floor(std::min(x0f, x1f))));
  int32_t y0 = std::max(clip_t_, static_cast<int32_t>(std::floor(std::min(y0f, y1f))));
  int32_t x1 = std::min(clip_r_, static_cast<int32_t>(std::ceil(std::max(x0f, x1f))));
  int32_t y1 = std::min(clip_b_, static_cast<int32_t>(std::ceil(std::max(y0f, y1f))));
  if (!identity && std::fabs(det) < 1e-6f) return;
  for (int32_t dy = y0; dy < y1; dy++) {
    uint32_t *row = RowPtr(dy);
    if (row == nullptr) return;
    for (int32_t dx = x0; dx < x1; dx++) {
      if (!PixelAllowed(dx, dy)) continue;
      int32_t sx = dx - static_cast<int32_t>(e);
      int32_t sy = dy - static_cast<int32_t>(f);
      if (!identity) {
        float qx = static_cast<float>(dx) + 0.5f - e;
        float qy = static_cast<float>(dy) + 0.5f - f;
        sx = static_cast<int32_t>(std::floor((d * qx - c * qy) / det));
        sy = static_cast<int32_t>(std::floor((-b * qx + a * qy) / det));
      }
      if (sx < 0 || sy < 0 || sx >= ext_w_ || sy >= ext_h_) continue;
      uint32_t s = src[static_cast<size_t>(sy) * ext_w_ + sx];
      uint32_t sa = s >> 24;
      if (sa == 0) continue;
      if (sa == 255) {
        row[static_cast<size_t>(dx)] = s;
        continue;
      }
      uint32_t dst = row[static_cast<size_t>(dx)];
      uint32_t da = dst >> 24;
      uint32_t inv = 255 - sa;
      uint32_t out_a = sa + (da * inv + 127) / 255;
      if (out_a == 0) continue;
      auto blend = [&](uint32_t sc, uint32_t dc) -> uint32_t {
        uint32_t num = sc * sa * 255 + dc * da * inv;
        return (num / out_a + 127) / 255;
      };
      uint32_t r = blend((s >> 16) & 0xff, (dst >> 16) & 0xff);
      uint32_t g = blend((s >> 8) & 0xff, (dst >> 8) & 0xff);
      uint32_t bl = blend(s & 0xff, dst & 0xff);
      row[static_cast<size_t>(dx)] =
          (out_a << 24) | ((r & 0xff) << 16) | ((g & 0xff) << 8) | (bl & 0xff);
    }
  }
}

void Canvas::TranslateF(float dx, float dy) {
  m_[4] += dx;
  m_[5] += dy;
  origin_x_ += static_cast<int32_t>(std::lround(dx));
  origin_y_ += static_cast<int32_t>(std::lround(dy));
  if (sink_ != nullptr && !record_suppress_)
    sink_->OnTranslate(dx, dy);
}

void Canvas::Rotate(float degrees) { Rotate(degrees, 0.0f, 0.0f); }

void Canvas::Rotate(float degrees, float px, float py) {
  float rad = degrees * 3.14159265358979323846f / 180.0f;
  float c = std::cos(rad);
  float s = std::sin(rad);
  // T(px,py) · R · T(-px,-py) 与当前矩阵复合（左乘）
  float r[6] = {c, s, -s, c, px - c * px + s * py, py - s * px - c * py};
  Concat(r);
}

void Canvas::Scale(float sx, float sy) { Scale(sx, sy, 0.0f, 0.0f); }

void Canvas::Scale(float sx, float sy, float px, float py) {
  float r[6] = {sx, 0, 0, sy, px - sx * px, py - sy * py};
  Concat(r);
}

void Canvas::Skew(float kx, float ky) {
  float r[6] = {1, ky, kx, 1, 0, 0};
  Concat(r);
}

void Canvas::Concat(const float m[6]) {
  // out = m × 当前（标准 preConcat：先经 m 再经当前？Android concat 语义 =
  // M' = M · M_cur（右乘）——按 AOSP：concat(M) 后 p 先过 M 再过原变换）。
  if (sink_ != nullptr && !record_suppress_)
    sink_->OnConcatMatrix(m);
  float a = m[0] * m_[0] + m[1] * m_[2];
  float b = m[0] * m_[1] + m[1] * m_[3];
  float c = m[2] * m_[0] + m[3] * m_[2];
  float d = m[2] * m_[1] + m[3] * m_[3];
  float e = m[4] * m_[0] + m[5] * m_[2] + m_[4];
  float f = m[4] * m_[1] + m[5] * m_[3] + m_[5];
  m_[0] = a;
  m_[1] = b;
  m_[2] = c;
  m_[3] = d;
  m_[4] = e;
  m_[5] = f;
}

void Canvas::GetMatrix6(float out[6]) const {
  for (int i = 0; i < 6; i++)
    out[i] = m_[i];
}

void Canvas::SetMatrix6(const float m[6]) {
  for (int i = 0; i < 6; i++)
    m_[i] = m[i];
  origin_x_ = static_cast<int32_t>(std::lround(m_[4]));
  origin_y_ = static_cast<int32_t>(std::lround(m_[5]));
  if (sink_ != nullptr && !record_suppress_)
    sink_->OnSetMatrix(m);
}

int32_t Canvas::Save() {
  if (sink_ != nullptr && !record_suppress_)
    sink_->OnSave();
  SavedState st;
  for (int i = 0; i < 6; i++)
    st.m[i] = m_[i];
  st.cl = clip_l_;
  st.ct = clip_t_;
  st.cr = clip_r_;
  st.cb = clip_b_;
  st.ox = origin_x_;
  st.oy = origin_y_;
  st.clip_mask = clip_mask_;
  const int32_t save_count = static_cast<int32_t>(stack_.size()) + 1;
  stack_.push_back(st);
  return save_count;
}

int32_t Canvas::SaveLayerAlpha(float left, float top, float right, float bottom,
                               int32_t alpha) {
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnSaveLayerAlpha(left, top, right, bottom, alpha);
  }
  SavedState st;
  for (int i = 0; i < 6; i++)
    st.m[i] = m_[i];
  st.cl = clip_l_;
  st.ct = clip_t_;
  st.cr = clip_r_;
  st.cb = clip_b_;
  st.ox = origin_x_;
  st.oy = origin_y_;
  st.clip_mask = clip_mask_;
  const int32_t save_count = static_cast<int32_t>(stack_.size()) + 1;
  stack_.push_back(st);
  return save_count;
}

void Canvas::Restore() {
  if (stack_.empty())
    return;
  // 缝A：restore 记 kRestore（内部 RestoreToCount 不重复记录）。
  bool suppress = record_suppress_;
  if (sink_ != nullptr && !suppress) {
    sink_->OnRestore();
    record_suppress_ = true;
  }
  RestoreToCount(static_cast<int32_t>(stack_.size()) - 1);
  record_suppress_ = suppress;
}

void Canvas::RestoreToCount(int32_t count) {
  if (sink_ != nullptr && !record_suppress_)
    sink_->OnRestoreToCount(count);
  while (!stack_.empty() && static_cast<int32_t>(stack_.size()) >= count) {
    const SavedState &st = stack_.back();
    for (int i = 0; i < 6; i++)
      m_[i] = st.m[i];
    clip_l_ = st.cl;
    clip_t_ = st.ct;
    clip_r_ = st.cr;
    clip_b_ = st.cb;
    origin_x_ = st.ox;
    origin_y_ = st.oy;
    clip_mask_ = st.clip_mask;
    stack_.pop_back();
  }
}

bool Canvas::ClipRectF(float l, float t, float r, float b) {
  if (sink_ != nullptr && !record_suppress_)
    sink_->OnClipRect(l, t, r, b);
  float x0f, y0f, x1f, y1f;
  MapPoint(l, t, &x0f, &y0f);
  MapPoint(r, b, &x1f, &y1f);
  int32_t x0 = static_cast<int32_t>(std::floor(std::min(x0f, x1f)));
  int32_t y0 = static_cast<int32_t>(std::floor(std::min(y0f, y1f)));
  int32_t x1 = static_cast<int32_t>(std::ceil(std::max(x0f, x1f)));
  int32_t y1 = static_cast<int32_t>(std::ceil(std::max(y0f, y1f)));
  clip_l_ = std::max(clip_l_, x0);
  clip_t_ = std::max(clip_t_, y0);
  clip_r_ = std::min(clip_r_, x1);
  clip_b_ = std::min(clip_b_, y1);
  return clip_r_ > clip_l_ && clip_b_ > clip_t_;
}

bool Canvas::ClipRectOp(float l, float t, float r, float b, int32_t op) {
  // Region.Op 0=DIFFERENCE, 1=INTERSECT, 2=REPLACE, ...
  if (op == 0) {  // DIFFERENCE
    if (clip_r_ <= clip_l_ || clip_b_ <= clip_t_) return false;
    float x0f, y0f, x1f, y1f;
    MapPoint(l, t, &x0f, &y0f);
    MapPoint(r, b, &x1f, &y1f);
    const float dx0 = std::min(x0f, x1f);
    const float dx1 = std::max(x0f, x1f);
    const float dy0 = std::min(y0f, y1f);
    const float dy1 = std::max(y0f, y1f);
    if (dx1 <= dx0 || dy1 <= dy0) return true;  // 空差集 = 不改裁剪
    if (dx1 <= clip_l_ || dx0 >= clip_r_ || dy1 <= clip_t_ || dy0 >= clip_b_) {
      return true;  // 与当前裁剪无交叠
    }
    if (dx0 <= clip_l_ && dx1 >= clip_r_ && dy0 <= clip_t_ && dy1 >= clip_b_) {
      // 整个裁剪区被扣除：裁剪变空。
      if (sink_ != nullptr && !record_suppress_) sink_->OnClipRect(0, 0, 0, 0);
      clip_r_ = clip_l_;
      clip_b_ = clip_t_;
      return false;
    }
    const float a = m_[0], bm = m_[1], c = m_[2], d = m_[3], e = m_[4], f = m_[5];
    const float det = a * d - bm * c;
    if (std::fabs(det) < 1e-6f) return ClipRectF(l, t, r, b);
    auto to_local = [&](float x, float y, float* lx, float* ly) {
      const float px = x - e;
      const float py = y - f;
      *lx = (d * px - c * py) / det;
      *ly = (-bm * px + a * py) / det;
    };
    std::vector<float> cmds;
    cmds.reserve(22);
    auto add_rect = [&](float lx0, float ly0, float lx1, float ly1) {
      float p[8];
      to_local(lx0, ly0, &p[0], &p[1]);
      to_local(lx1, ly0, &p[2], &p[3]);
      to_local(lx1, ly1, &p[4], &p[5]);
      to_local(lx0, ly1, &p[6], &p[7]);
      cmds.push_back(0.0f);  // MOVE
      cmds.push_back(p[0]); cmds.push_back(p[1]);
      cmds.push_back(1.0f);  // LINE
      cmds.push_back(p[2]); cmds.push_back(p[3]);
      cmds.push_back(1.0f);
      cmds.push_back(p[4]); cmds.push_back(p[5]);
      cmds.push_back(1.0f);
      cmds.push_back(p[6]); cmds.push_back(p[7]);
      cmds.push_back(4.0f);  // CLOSE
    };
    add_rect(static_cast<float>(clip_l_), static_cast<float>(clip_t_),
             static_cast<float>(clip_r_), static_cast<float>(clip_b_));
    add_rect(dx0, dy0, dx1, dy1);
    if (sink_ != nullptr && !record_suppress_) {
      sink_->OnClipPath(cmds.data(), static_cast<int32_t>(cmds.size()), 1);
    }
    if (ext_pixels_ != nullptr) ClipPathMask(cmds, 1);
    return true;
  }
  if (op == 1 || op == 2) {  // INTERSECT / REPLACE（REPLACE 以交集近似）
    return ClipRectF(l, t, r, b);
  }
  // 其余布尔运算暂无矩形以外的区域状态，按交集处理。
  return ClipRectF(l, t, r, b);
}

void Canvas::DrawLineF(float x0, float y0, float x1, float y1, float stroke_w,
                       uint32_t argb, int32_t cap) {
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnDrawLine(x0, y0, x1, y1, stroke_w, argb, cap);
  }
  if (ext_pixels_ == nullptr)
    return; // 像素直写只剩 Canvas(Bitmap) 外置面
  float ax, ay, bx, by;
  MapPoint(x0, y0, &ax, &ay);
  MapPoint(x1, y1, &bx, &by);
  float half = stroke_w > 0 ? stroke_w * 0.5f : 0.5f;
  // 沿线段走点（步长 1px），画 2*half 见方的点块（轴对齐近似）。
  float dx = bx - ax;
  float dy = by - ay;
  int32_t steps =
      static_cast<int32_t>(std::max(std::fabs(dx), std::fabs(dy))) + 1;
  if (steps > 4096)
    steps = 4096;
  for (int32_t i = 0; i <= steps; i++) {
    float t = steps == 0 ? 0.0f : static_cast<float>(i) / steps;
    float px = ax + dx * t;
    float py = ay + dy * t;
    FillDevice(static_cast<int32_t>(std::floor(px - half)),
               static_cast<int32_t>(std::floor(py - half)),
               static_cast<int32_t>(std::ceil(px + half)),
               static_cast<int32_t>(std::ceil(py + half)), argb);
  }
}

void Canvas::DrawCircleF(float cx, float cy, float r, bool fill, float stroke_w,
                         uint32_t argb, int32_t style) {
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnDrawCircle(cx, cy, r, fill, stroke_w, argb, style);
  }
  if (ext_pixels_ == nullptr)
    return; // 像素直写只剩 Canvas(Bitmap) 外置面
  float mx, my;
  MapPoint(cx, cy, &mx, &my);
  // 半径按矩阵平均缩放折算
  float sx = std::sqrt(m_[0] * m_[0] + m_[1] * m_[1]);
  float sy = std::sqrt(m_[2] * m_[2] + m_[3] * m_[3]);
  float scale = (sx + sy) * 0.5f;
  float rr = r * scale;
  float half = stroke_w > 0 ? stroke_w * 0.5f * scale : 0.0f;
  int32_t x0 = static_cast<int32_t>(std::floor(mx - rr - half - 1));
  int32_t y0 = static_cast<int32_t>(std::floor(my - rr - half - 1));
  int32_t x1 = static_cast<int32_t>(std::ceil(mx + rr + half + 1));
  int32_t y1 = static_cast<int32_t>(std::ceil(my + rr + half + 1));
  x0 = std::max(x0, clip_l_);
  y0 = std::max(y0, clip_t_);
  x1 = std::min(x1, clip_r_);
  y1 = std::min(y1, clip_b_);
  float inner2 = fill ? 0.0f : (rr - half) * (rr - half);
  float outer2 = (rr + (fill ? 0.0f : half)) * (rr + (fill ? 0.0f : half));
  for (int32_t y = y0; y < y1; y++) {
    uint32_t *row = RowPtr(y);
    if (row == nullptr)
      return;
    for (int32_t x = x0; x < x1; x++) {
      float ddx = x + 0.5f - mx;
      float ddy = y + 0.5f - my;
      float d2 = ddx * ddx + ddy * ddy;
      if (fill ? d2 <= outer2 : (d2 >= inner2 && d2 <= outer2)) {
        if (!PixelAllowed(x, y)) continue;
        row[static_cast<size_t>(x)] = argb;
      }
    }
  }
}

void Canvas::DrawRoundRectF(float l, float t, float r, float b, float rx,
                            float ry, bool fill, float stroke_w, uint32_t argb,
                            int32_t style) {
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnDrawRoundRect(l, t, r, b, rx, ry, fill, stroke_w, argb, style);
  }
}

void Canvas::DrawArcF(float l, float t, float r, float b, float start_angle,
                      float sweep_angle, bool use_center, bool fill,
                      float stroke_w, uint32_t argb, int32_t style,
                      int32_t cap) {
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnDrawArc(l, t, r, b, start_angle, sweep_angle, use_center, fill,
                     stroke_w, argb, style, cap);
  }
}

void Canvas::DrawPathCommands(const float* commands, int32_t count,
                              int32_t fill_type, int32_t style,
                              float stroke_w, uint32_t argb, int32_t cap,
                              int32_t join, bool antialias, float blur_radius,
                              int32_t blur_style, int32_t blend_mode) {
  if (commands == nullptr || count <= 0) return;
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnDrawPathStyled(commands, count, fill_type, style, stroke_w, argb,
                            cap, join, antialias, blur_radius, blur_style,
                            blend_mode);
  }
}

void Canvas::DrawPathCommandsShader(
    const float* commands, int32_t count, int32_t fill_type, int32_t style,
    float stroke_w, uint32_t argb, int32_t cap, int32_t join, bool antialias,
    const float shader_matrix[6], int32_t tile_mode_x, int32_t tile_mode_y,
    const std::shared_ptr<const nestvm::render::BitmapPayload>& bitmap,
    int32_t bitmap_width, int32_t bitmap_height) {
  if (commands == nullptr || count <= 0) return;
  if (sink_ != nullptr && !record_suppress_) {
    sink_->OnDrawPathShader(commands, count, fill_type, style, stroke_w, argb,
                            cap, join, antialias, shader_matrix, tile_mode_x,
                            tile_mode_y, bitmap, bitmap_width, bitmap_height);
  }
}

namespace {

// 非预乘 ARGB 的 PorterDuff 合成（0-11 为标准 Mode 序号；-1/SRC_OVER=3）。
uint32_t BlendArgbPorterDuff(uint32_t dst, uint32_t src, int32_t mode) {
  if (mode < 0) mode = 3;
  const uint32_t sa = (src >> 24) & 0xff;
  const uint32_t da = (dst >> 24) & 0xff;
  if (mode == 3) {  // SRC_OVER 快速路径
    if (sa == 255) return src;
    if (sa == 0) return dst;
    if (da == 0) return src;
    uint32_t inv = 255 - sa;
    uint32_t out_a = sa + (da * inv + 127) / 255;
    auto blend = [&](uint32_t sc, uint32_t dc) -> uint32_t {
      uint32_t num = sc * sa * 255 + dc * da * inv;
      return (num / out_a + 127) / 255;
    };
    uint32_t r = blend((src >> 16) & 0xff, (dst >> 16) & 0xff);
    uint32_t g = blend((src >> 8) & 0xff, (dst >> 8) & 0xff);
    uint32_t b = blend(src & 0xff, dst & 0xff);
    return (out_a << 24) | ((r & 0xff) << 16) | ((g & 0xff) << 8) | (b & 0xff);
  }
  if (mode == 1) return src;  // SRC
  if (mode == 2) return dst;  // DST
  if (mode == 0) return 0;    // CLEAR
  if (mode == 8) {            // DST_OUT：只按源 alpha 擦除目标
    if (sa == 0) return dst;
    if (sa == 255) return 0;
    uint32_t out_a = (da * (255 - sa) + 127) / 255;
    if (out_a == 0) return 0;
    return (out_a << 24) | (dst & 0x00ffffff);
  }
  const float s_a = sa / 255.0f;
  const float d_a = da / 255.0f;
  float sc[3] = {
      ((src >> 16) & 0xff) / 255.0f * s_a,
      ((src >> 8) & 0xff) / 255.0f * s_a,
      (src & 0xff) / 255.0f * s_a};
  float dc[3] = {
      ((dst >> 16) & 0xff) / 255.0f * d_a,
      ((dst >> 8) & 0xff) / 255.0f * d_a,
      (dst & 0xff) / 255.0f * d_a};
  float out_c[3] = {0, 0, 0};
  float out_a = 0.0f;
  for (int i = 0; i < 3; i++) {
    float v = 0.0f;
    switch (mode) {
      case 4:  // DST_OVER
        v = dc[i] + sc[i] * (1.0f - d_a);
        break;
      case 5:  // SRC_IN
        v = sc[i] * d_a;
        break;
      case 6:  // DST_IN
        v = dc[i] * s_a;
        break;
      case 7:  // SRC_OUT
        v = sc[i] * (1.0f - d_a);
        break;
      case 9:  // SRC_ATOP
        v = sc[i] * d_a + dc[i] * (1.0f - s_a);
        break;
      case 10:  // DST_ATOP
        v = dc[i] * s_a + sc[i] * (1.0f - d_a);
        break;
      case 11:  // XOR
        v = sc[i] * (1.0f - d_a) + dc[i] * (1.0f - s_a);
        break;
      case 16:  // ADD
        v = sc[i] + dc[i];
        break;
      default:
        v = sc[i] + dc[i] * (1.0f - s_a);
        break;
    }
    out_c[i] = std::max(0.0f, std::min(1.0f, v));
  }
  switch (mode) {
    case 4:
      out_a = d_a + s_a * (1.0f - d_a);
      break;
    case 5:
      out_a = s_a * d_a;
      break;
    case 6:
      out_a = d_a * s_a;
      break;
    case 7:
      out_a = s_a * (1.0f - d_a);
      break;
    case 9:
    case 10:
      out_a = s_a * d_a + d_a * s_a;
      if (out_a > 1.0f) out_a = 1.0f;
      break;
    case 11:
      out_a = s_a * (1.0f - d_a) + d_a * (1.0f - s_a);
      break;
    case 16:
      out_a = std::min(1.0f, s_a + d_a);
      break;
    default:
      out_a = s_a + d_a * (1.0f - s_a);
      break;
  }
  if (out_a <= 0.0f) return 0;
  auto ch = [&](int i) -> uint32_t {
    float v = out_c[i] / out_a;
    return static_cast<uint32_t>(std::max(0.0f, std::min(1.0f, v)) * 255.0f + 0.5f);
  };
  uint32_t oa = static_cast<uint32_t>(std::max(0.0f, std::min(1.0f, out_a)) * 255.0f + 0.5f);
  return (oa << 24) | ((ch(0) & 0xff) << 16) | ((ch(1) & 0xff) << 8) | (ch(2) & 0xff);
}

}  // namespace

void Canvas::DrawBitmapBlock(const int32_t *src, int32_t sw, int32_t sh,
                             int32_t sl, int32_t st, int32_t sr, int32_t sb,
                             float dl, float dt, float dr, float db,
                             const std::shared_ptr<const nestvm::render::BitmapPayload>& shared_bits,
                             int32_t blend_mode, int32_t paint_alpha,
                             uint32_t color_filter, int32_t filter_mode) {
  if (src == nullptr && shared_bits == nullptr)
    return;
  if (sr <= sl || sb <= st || dr <= dl || db <= dt)
    return;
  // 缝A：drawBitmap 进协议流（AOSP DisplayList 语义：优先记录共享位图引用）。
  if (sink_ != nullptr && !record_suppress_) {
    if (shared_bits != nullptr) {
      sink_->OnDrawBitmapShared(sw, sh, sl, st, sr, sb, dl, dt, dr, db,
                                shared_bits, paint_alpha, color_filter,
                                filter_mode, blend_mode);
    } else {
      sink_->OnDrawBitmap(sw, sh, sl, st, sr, sb, dl, dt, dr, db, src);
    }
  }
  if (src == nullptr) return;
  if (ext_pixels_ == nullptr)
    return; // 像素直写只剩 Canvas(Bitmap) 外置面
  // src = VM int[] 数据面（紧凑 4 字节/元素）。
  auto src_px = [&](int32_t x, int32_t y) -> uint32_t {
    return static_cast<uint32_t>(src[static_cast<size_t>(y) * sw + x]);
  };
  float x0f, y0f, x1f, y1f;
  MapPoint(dl, dt, &x0f, &y0f);
  MapPoint(dr, db, &x1f, &y1f);
  int32_t x0 = static_cast<int32_t>(std::floor(std::min(x0f, x1f)));
  int32_t y0 = static_cast<int32_t>(std::floor(std::min(y0f, y1f)));
  int32_t x1 = static_cast<int32_t>(std::ceil(std::max(x0f, x1f)));
  int32_t y1 = static_cast<int32_t>(std::ceil(std::max(y0f, y1f)));
  int32_t cx0 = std::max(x0, clip_l_);
  int32_t cy0 = std::max(y0, clip_t_);
  int32_t cx1 = std::min(x1, clip_r_);
  int32_t cy1 = std::min(y1, clip_b_);
  if (x1 - x0 <= 0 || y1 - y0 <= 0)
    return;
  for (int32_t y = cy0; y < cy1; y++) {
    uint32_t *row = RowPtr(y);
    if (row == nullptr)
      return;
    int32_t sy = st + (y - y0) * (sb - st) / (y1 - y0);
    if (sy < 0)
      sy = 0;
    if (sy >= sh)
      sy = sh - 1;
    for (int32_t x = cx0; x < cx1; x++) {
      int32_t sx = sl + (x - x0) * (sr - sl) / (x1 - x0);
      if (sx < 0)
        sx = 0;
      if (sx >= sw)
        sx = sw - 1;
      uint32_t c = src_px(sx, sy);
      if (filter_mode >= 0 && (c >> 24) != 0) {
        c = BlendArgbPorterDuff(c, color_filter, filter_mode);
      }
      if (paint_alpha < 255) {
        uint32_t a = (((c >> 24) & 0xff) * static_cast<uint32_t>(paint_alpha) + 127) / 255;
        c = (c & 0x00ffffffu) | (a << 24);
      }
      if ((c >> 24) == 0 && (blend_mode < 0 || blend_mode == 3)) continue;
      if (!PixelAllowed(x, y)) continue;
      row[static_cast<size_t>(x)] =
          BlendArgbPorterDuff(row[static_cast<size_t>(x)], c, blend_mode);
    }
  }
}

// ---- 文字度量 ----

} // namespace nestvm::framework
