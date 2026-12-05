#pragma once

#include <cstdint>
#include <vector>

namespace dexvm::runtime {

enum class SkiaPathRequestOp : int {
  kBoolean = 1,
  kRasterize = 2,
};

bool RequestSkiaPathBoolean(const std::vector<float>& path_a, int fill_a,
                            const std::vector<float>& path_b, int fill_b,
                            int path_op, std::vector<float>* result,
                            int timeout_ms = 5000);

bool RequestSkiaPathRaster(const std::vector<float>& path, int fill_type,
                           int left, int top, int width, int height, int color,
                           float stroke_width, int style, int cap, int join,
                           bool anti_alias, std::vector<int32_t>* pixels,
                           int timeout_ms = 5000);

uint64_t HostSkiaPathNextRequest();
std::vector<uint8_t> HostSkiaPathRequestBytes(uint64_t id);
void HostSkiaPathComplete(uint64_t id, const std::vector<uint8_t>& response);

}  // namespace dexvm::runtime
