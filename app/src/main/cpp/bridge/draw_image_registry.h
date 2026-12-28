#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "render_contract/bitmap_payload.h"

namespace nestvm::bridge {

// AOSP DisplayList 位图引用语义的宿主侧共享负载：
// bytes = 8 字节 LE width/height + ARGB 像素，hash 只算一次，可跨帧复用。
struct DrawImagePayload {
  std::shared_ptr<const std::vector<uint8_t>> bytes;
  uint64_t hash = 0;
};

// 把共享只读像素缓冲登记为稳定的 draw 图像 token（同一 shared_ptr 每次同一 token）。
uint32_t RegisterDrawImage(
    const std::shared_ptr<const nestvm::render::BitmapPayload>& pixels,
    int32_t width, int32_t height);
uint32_t RegisterDrawImageRaw(const uint32_t* pixels, int32_t width, int32_t height);
DrawImagePayload LookupDrawImagePayload(uint32_t token);
// Raw 位图 token 由对应的 draw 流模板持有：模板释放后 token 负载才可回收。
void BindDrawImageTokenOwner(
    uint32_t token, const std::shared_ptr<const std::vector<uint8_t>>& owner);
// 在场景帧构建完成后调用，清理模板已释放的 raw 图像负载。
void PruneExpiredDrawImages();
void ResetDrawImageRegistryForTests();

}  // namespace nestvm::bridge
