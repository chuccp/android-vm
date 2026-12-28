// 共享位图载荷：一份 [int32 width][int32 height][ARGB pixels] 缓冲同时服务
// ViewSnapshot 的 imagePixels 属性、DrawCommand 位图引用和 Scene 资源 token，
// 避免同一张解码位图在框架/协议层各拷一份（大图 485x363 可省数 MB/张）。
#ifndef NESTVM_RENDER_CONTRACT_BITMAP_PAYLOAD_H_
#define NESTVM_RENDER_CONTRACT_BITMAP_PAYLOAD_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace nestvm::render {

struct BitmapPayload {
  // 布局：[width int32 LE][height int32 LE][width*height 个 ARGB uint32 LE]。
  std::shared_ptr<const std::vector<uint8_t>> bytes;
  int32_t width = 0;
  int32_t height = 0;

  size_t pixel_count() const {
    return static_cast<size_t>(width) * static_cast<size_t>(height);
  }
  const uint32_t* pixels() const {
    if (bytes == nullptr || bytes->size() < 8) return nullptr;
    return reinterpret_cast<const uint32_t*>(bytes->data() + 8);
  }
};

}  // namespace nestvm::render

#endif  // NESTVM_RENDER_CONTRACT_BITMAP_PAYLOAD_H_
