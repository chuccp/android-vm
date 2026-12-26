#include "core/skia_path_worker.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace nestvm::runtime {
namespace {

struct PathRequest {
  uint64_t id = 0;
  SkiaPathRequestOp op = SkiaPathRequestOp::kBoolean;
  std::vector<float> path_a;
  std::vector<float> path_b;
  int fill_a = 0;
  int fill_b = 0;
  int path_op = 0;
  int left = 0;
  int top = 0;
  int width = 0;
  int height = 0;
  int color = 0;
  float stroke_width = 0.0f;
  int style = 0;
  int cap = 0;
  int join = 0;
  bool anti_alias = true;
  SkiaShaderSpec shader;
  bool done = false;
  bool success = false;
  std::vector<float> result_path;
  std::vector<int32_t> pixels;
  int sample = 1;
  int just_bounds = 0;
  int image_width = 0;
  int image_height = 0;
  std::vector<uint8_t> image_bytes;
};

std::mutex g_mu;
std::condition_variable g_cv;
std::deque<std::shared_ptr<PathRequest>> g_pending;
std::unordered_map<uint64_t, std::shared_ptr<PathRequest>> g_inflight;
uint64_t g_next_id = 1;

void PutI32(std::vector<uint8_t>* out, int32_t value) {
  uint32_t bits = static_cast<uint32_t>(value);
  out->push_back(static_cast<uint8_t>((bits >> 24) & 0xFF));
  out->push_back(static_cast<uint8_t>((bits >> 16) & 0xFF));
  out->push_back(static_cast<uint8_t>((bits >> 8) & 0xFF));
  out->push_back(static_cast<uint8_t>(bits & 0xFF));
}

void PutF32(std::vector<uint8_t>* out, float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  PutI32(out, static_cast<int32_t>(bits));
}

void PutFloats(std::vector<uint8_t>* out, const std::vector<float>& values) {
  PutI32(out, static_cast<int32_t>(values.size()));
  for (float value : values) PutF32(out, value);
}

int32_t ReadI32(const std::vector<uint8_t>& data, size_t* cursor) {
  if (*cursor + 4 > data.size()) return 0;
  uint32_t value = (static_cast<uint32_t>(data[*cursor]) << 24)
      | (static_cast<uint32_t>(data[*cursor + 1]) << 16)
      | (static_cast<uint32_t>(data[*cursor + 2]) << 8)
      | static_cast<uint32_t>(data[*cursor + 3]);
  *cursor += 4;
  return static_cast<int32_t>(value);
}

float ReadF32(const std::vector<uint8_t>& data, size_t* cursor) {
  if (*cursor + 4 > data.size()) return 0.0f;
  uint32_t bits = static_cast<uint32_t>(ReadI32(data, cursor));
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

std::shared_ptr<PathRequest> WaitForResult(uint64_t id, int timeout_ms) {
  std::unique_lock<std::mutex> lock(g_mu);
  auto found = g_inflight.find(id);
  if (found == g_inflight.end()) return nullptr;
  std::shared_ptr<PathRequest> request = found->second;
  if (!g_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                     [&] { return request->done; })) {
    g_inflight.erase(id);
    return nullptr;
  }
  g_inflight.erase(id);
  return request;
}

}  // namespace

bool RequestSkiaPathBoolean(const std::vector<float>& path_a, int fill_a,
                            const std::vector<float>& path_b, int fill_b,
                            int path_op, std::vector<float>* result,
                            int timeout_ms) {
  if (result == nullptr) return false;
  std::shared_ptr<PathRequest> request;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    request = std::make_shared<PathRequest>();
    request->id = g_next_id++;
    request->op = SkiaPathRequestOp::kBoolean;
    request->path_a = path_a;
    request->path_b = path_b;
    request->fill_a = fill_a;
    request->fill_b = fill_b;
    request->path_op = path_op;
    g_pending.push_back(request);
    g_inflight[request->id] = request;
  }
  g_cv.notify_all();
  request = WaitForResult(request->id, timeout_ms);
  if (request == nullptr || !request->success) return false;
  *result = request->result_path;
  return true;
}

bool RequestSkiaPathRaster(const std::vector<float>& path, int fill_type,
                           int left, int top, int width, int height, int color,
                           float stroke_width, int style, int cap, int join,
                           bool anti_alias, std::vector<int32_t>* pixels,
                           const SkiaShaderSpec* shader,
                           int timeout_ms) {
  if (pixels == nullptr || width <= 0 || height <= 0) return false;
  std::shared_ptr<PathRequest> request;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    request = std::make_shared<PathRequest>();
    request->id = g_next_id++;
    request->op = SkiaPathRequestOp::kRasterize;
    request->path_a = path;
    request->fill_a = fill_type;
    request->left = left;
    request->top = top;
    request->width = width;
    request->height = height;
    request->color = color;
    request->stroke_width = stroke_width;
    request->style = style;
    request->cap = cap;
    request->join = join;
    request->anti_alias = anti_alias;
    if (shader != nullptr) request->shader = *shader;
    g_pending.push_back(request);
    g_inflight[request->id] = request;
  }
  g_cv.notify_all();
  request = WaitForResult(request->id, timeout_ms);
  if (request == nullptr || !request->success) return false;
  *pixels = request->pixels;
  return true;
}

bool RequestHostImageDecode(const std::vector<uint8_t>& data, int sample,
                            bool just_bounds, int* out_width, int* out_height,
                            std::vector<int32_t>* out_pixels, int timeout_ms) {
  if (data.empty() || out_width == nullptr || out_height == nullptr) return false;
  std::shared_ptr<PathRequest> request;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    request = std::make_shared<PathRequest>();
    request->id = g_next_id++;
    request->op = SkiaPathRequestOp::kDecodeImage;
    request->sample = std::max(1, sample);
    request->just_bounds = just_bounds ? 1 : 0;
    request->image_bytes = data;
    g_pending.push_back(request);
    g_inflight[request->id] = request;
  }
  g_cv.notify_all();
  request = WaitForResult(request->id, timeout_ms);
  if (request == nullptr || !request->success) return false;
  *out_width = request->image_width;
  *out_height = request->image_height;
  if (out_pixels != nullptr) *out_pixels = request->pixels;
  return true;
}

uint64_t HostSkiaPathNextRequest() {
  std::unique_lock<std::mutex> lock(g_mu);
  g_cv.wait(lock, [] { return !g_pending.empty(); });
  std::shared_ptr<PathRequest> request = g_pending.front();
  g_pending.pop_front();
  return request->id;
}

std::vector<uint8_t> HostSkiaPathRequestBytes(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mu);
  auto found = g_inflight.find(id);
  if (found == g_inflight.end()) return {};
  const PathRequest& request = *found->second;
  std::vector<uint8_t> out;
  out.push_back(static_cast<uint8_t>(request.op));
  if (request.op == SkiaPathRequestOp::kDecodeImage) {
    PutI32(&out, request.sample);
    PutI32(&out, request.just_bounds);
    PutI32(&out, static_cast<int32_t>(request.image_bytes.size()));
    out.insert(out.end(), request.image_bytes.begin(), request.image_bytes.end());
    return out;
  }
  PutFloats(&out, request.path_a);
  PutI32(&out, request.fill_a);
  if (request.op == SkiaPathRequestOp::kBoolean) {
    PutFloats(&out, request.path_b);
    PutI32(&out, request.fill_b);
    PutI32(&out, request.path_op);
  } else {
    PutI32(&out, request.left);
    PutI32(&out, request.top);
    PutI32(&out, request.width);
    PutI32(&out, request.height);
    PutI32(&out, request.color);
    PutF32(&out, request.stroke_width);
    PutI32(&out, request.style);
    PutI32(&out, request.cap);
    PutI32(&out, request.join);
    PutI32(&out, request.anti_alias ? 1 : 0);
    PutI32(&out, static_cast<int32_t>(request.shader.type));
    for (float value : request.shader.params) PutF32(&out, value);
    PutI32(&out, static_cast<int32_t>(request.shader.colors.size()));
    for (int32_t color : request.shader.colors) PutI32(&out, color);
    PutFloats(&out, request.shader.positions);
    PutI32(&out, request.shader.tile_mode);
    PutI32(&out, request.shader.blend_mode);
    PutI32(&out, request.shader.filter_mode >= 0 ? 1 : 0);
    PutI32(&out, request.shader.filter_color);
    PutI32(&out, request.shader.filter_mode);
    PutI32(&out, request.shader.bitmap_width);
    PutI32(&out, request.shader.bitmap_height);
    for (float value : request.shader.bitmap_matrix) PutF32(&out, value);
    PutI32(&out, request.shader.tile_mode_x);
    PutI32(&out, request.shader.tile_mode_y);
    PutI32(&out, static_cast<int32_t>(request.shader.bitmap_pixels.size()));
    for (int32_t pixel : request.shader.bitmap_pixels) PutI32(&out, pixel);
    PutI32(&out, request.shader.has_local_matrix ? 1 : 0);
    for (float value : request.shader.local_matrix) PutF32(&out, value);
    PutF32(&out, request.shader.mask_blur_radius);
    PutI32(&out, request.shader.mask_blur_style);
  }
  return out;
}

void HostSkiaPathComplete(uint64_t id, const std::vector<uint8_t>& response) {
  std::lock_guard<std::mutex> lock(g_mu);
  auto found = g_inflight.find(id);
  if (found == g_inflight.end()) return;
  std::shared_ptr<PathRequest> request = found->second;
  size_t cursor = 0;
  request->success = cursor < response.size() && response[cursor++] != 0;
  if (request->op == SkiaPathRequestOp::kDecodeImage) {
    if (request->success && cursor + 8 <= response.size()) {
      request->image_width = ReadI32(response, &cursor);
      request->image_height = ReadI32(response, &cursor);
      ReadI32(response, &cursor);  // decoded pixel width
      ReadI32(response, &cursor);  // decoded pixel height
      const int pixels = ReadI32(response, &cursor);
      if (pixels > 0 && pixels <= 16777216) {
        request->pixels.reserve(static_cast<size_t>(pixels));
        for (int i = 0; i < pixels && cursor + 4 <= response.size(); i++) {
          request->pixels.push_back(ReadI32(response, &cursor));
        }
      }
    }
    request->done = true;
    g_cv.notify_all();
    return;
  }
  if (request->success) {
    int count = ReadI32(response, &cursor);
    request->result_path.reserve(static_cast<size_t>(std::max(0, count)));
    for (int i = 0; i < count; i++) {
      request->result_path.push_back(ReadF32(response, &cursor));
    }
    if (request->op == SkiaPathRequestOp::kRasterize) {
      ReadI32(response, &cursor);  // left
      ReadI32(response, &cursor);  // top
      ReadI32(response, &cursor);  // width
      ReadI32(response, &cursor);  // height
      int pixels = ReadI32(response, &cursor);
      request->pixels.reserve(static_cast<size_t>(std::max(0, pixels)));
      for (int i = 0; i < pixels; i++) {
        request->pixels.push_back(ReadI32(response, &cursor));
      }
    }
  }
  request->done = true;
  g_cv.notify_all();
}

}  // namespace nestvm::runtime
