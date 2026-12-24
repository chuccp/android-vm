// android.graphics.Bitmap 的 native 像素存储缝（堆外像素，见 core/bitmap_pixels）。
// Java 侧只保留 mWidth/mHeight/mPixels/mPixelCount 等元数据；批量像素操作在
// native 侧直接读写 malloc 像素缓冲区，不再分配 Guest int[] 数组。
#include "core/builtins_api/bitmapfactory.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>

#include "core/bitmap_pixels.h"
#include "core/exception.h"
#include "core/interpreter.h"
#include "core/object_access.h"

namespace nestvm::runtime {
namespace {

using object_access::GetIField;
using object_access::FindInstanceFieldLit;

int32_t BitmapWidth(VObject* bmp) { return bitmap_pixels::Width(bmp); }
int32_t BitmapHeight(VObject* bmp) { return bitmap_pixels::Height(bmp); }

bool BitmapRecycled(VObject* bmp) {
  if (bmp == nullptr) return true;
  VField* f = FindInstanceFieldLit(bmp->klass, "mRecycled");
  return f != nullptr && GetIField(bmp, f->offset) != 0;
}

int32_t* PixelData(VObject* bmp, int32_t* capacity) {
  if (capacity != nullptr) *capacity = bitmap_pixels::Capacity(bmp);
  return static_cast<int32_t*>(bitmap_pixels::Data(bmp));
}

}  // namespace

Value BitmapNativeAllocPixels(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1) return Value{};
  const int32_t count = args[0].i;
  if (count <= 0) {
    bitmap_pixels::Release(state, self);
    return Value{};
  }
  void* pixels = bitmap_pixels::Alloc(state, self, static_cast<size_t>(count));
  if (pixels == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Bitmap native pixels allocation");
  }
  return Value{};
}

Value BitmapNativeAdopt(VMState& state, VObject* self, const Value* args,
                        size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 2) return Value{};
  void* pixels = reinterpret_cast<void*>(
      static_cast<uintptr_t>(static_cast<uint64_t>(args[0].l)));
  bitmap_pixels::Adopt(state, self, pixels, static_cast<size_t>(args[1].i));
  return Value{};
}

Value BitmapNativeReleasePixels(VMState& state, VObject* self, const Value* args,
                                size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  bitmap_pixels::Release(state, self);
  return Value{};
}

Value BitmapNativeAdoptOrCopy(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 2) return Value{};
  void* pixels = reinterpret_cast<void*>(
      static_cast<uintptr_t>(static_cast<uint64_t>(args[0].l)));
  bitmap_pixels::AdoptOrCopy(state, self, pixels, static_cast<size_t>(args[1].i));
  return Value{};
}

Value BitmapNativeFreeRaw(VMState& state, VObject* self, const Value* args,
                          size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  if (n >= 1) {
    bitmap_pixels::RawFree(reinterpret_cast<void*>(
        static_cast<uintptr_t>(static_cast<uint64_t>(args[0].l))));
  }
  return Value{};
}

Value BitmapNativeCopyFrom(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (self == nullptr || n < 2 || args[0].ref == nullptr) return Value{};
  VObject* src = reinterpret_cast<VObject*>(args[0].ref);
  int32_t src_cap = 0;
  int32_t dst_cap = 0;
  int32_t* src_pixels = PixelData(src, &src_cap);
  int32_t* dst_pixels = PixelData(self, &dst_cap);
  if (src_pixels == nullptr || dst_pixels == nullptr) return Value{};
  const int32_t count = std::min({args[1].i, src_cap, dst_cap});
  if (count > 0) {
    std::memcpy(dst_pixels, src_pixels, static_cast<size_t>(count) * sizeof(int32_t));
  }
  return Value{};
}

Value BitmapNativeCropFrom(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (self == nullptr || n < 5 || args[0].ref == nullptr) return Value{};
  VObject* src = reinterpret_cast<VObject*>(args[0].ref);
  const int32_t x = args[1].i;
  const int32_t y = args[2].i;
  const int32_t width = args[3].i;
  const int32_t height = args[4].i;
  int32_t src_w = BitmapWidth(src);
  int32_t src_h = BitmapHeight(src);
  int32_t src_cap = 0;
  int32_t dst_cap = 0;
  int32_t* src_pixels = PixelData(src, &src_cap);
  int32_t* dst_pixels = PixelData(self, &dst_cap);
  if (src_pixels == nullptr || dst_pixels == nullptr || BitmapRecycled(src)) {
    return Value{};
  }
  const int32_t dst_w = BitmapWidth(self);
  const int32_t dst_h = BitmapHeight(self);
  if (width <= 0 || height <= 0 || dst_w <= 0 || dst_h <= 0) return Value{};
  for (int32_t row = 0; row < height; ++row) {
    for (int32_t col = 0; col < width; ++col) {
      const int32_t sx = x + col;
      const int32_t sy = y + row;
      const int32_t dst_index = row * dst_w + col;
      if (dst_index >= 0 && dst_index < dst_cap &&
          sx >= 0 && sx < src_w && sy >= 0 && sy < src_h) {
        const int64_t src_index =
            static_cast<int64_t>(sy) * src_w + sx;
        if (src_index >= 0 && src_index < src_cap) {
          dst_pixels[dst_index] = src_pixels[src_index];
        }
      }
    }
  }
  return Value{};
}

Value BitmapNativeScaledFrom(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (self == nullptr || n < 3 || args[0].ref == nullptr) return Value{};
  VObject* src = reinterpret_cast<VObject*>(args[0].ref);
  const int32_t dst_w = args[1].i;
  const int32_t dst_h = args[2].i;
  int32_t src_cap = 0;
  int32_t dst_cap = 0;
  int32_t* src_pixels = PixelData(src, &src_cap);
  int32_t* dst_pixels = PixelData(self, &dst_cap);
  if (src_pixels == nullptr || dst_pixels == nullptr || BitmapRecycled(src)) {
    return Value{};
  }
  const int32_t src_w = BitmapWidth(src);
  const int32_t src_h = BitmapHeight(src);
  if (dst_w <= 0 || dst_h <= 0) return Value{};
  for (int32_t y = 0; y < dst_h; ++y) {
    const int32_t sy = src_h == 0 ? 0 : y * src_h / dst_h;
    for (int32_t x = 0; x < dst_w; ++x) {
      const int32_t sx = src_w == 0 ? 0 : x * src_w / dst_w;
      const int64_t dst_index = static_cast<int64_t>(y) * dst_w + x;
      if (dst_index >= 0 && dst_index < dst_cap && sy < src_h && sx < src_w) {
        const int64_t src_index = static_cast<int64_t>(sy) * src_w + sx;
        if (src_index >= 0 && src_index < src_cap) {
          dst_pixels[dst_index] = src_pixels[src_index];
        }
      }
    }
  }
  return Value{};
}

Value BitmapNativeFillColor(VMState& state, VObject* self, const Value* args,
                            size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (self == nullptr || n < 2) return Value{};
  int32_t cap = 0;
  int32_t* pixels = PixelData(self, &cap);
  if (pixels == nullptr || cap <= 0) return Value{};
  const int32_t color = args[0].i;
  const int32_t count = std::min(args[1].i, cap);
  for (int32_t i = 0; i < count; ++i) pixels[i] = color;
  return Value{};
}

Value BitmapNativeWriteLinear(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (self == nullptr || n < 2) return Value{};
  VArray* colors = reinterpret_cast<VArray*>(args[0].ref);
  if (colors == nullptr) return Value{};
  int32_t cap = 0;
  int32_t* pixels = PixelData(self, &cap);
  if (pixels == nullptr || cap <= 0) return Value{};
  const int32_t count = std::min({args[1].i, colors->length, cap});
  if (count <= 0) return Value{};
  const int32_t* src = reinterpret_cast<const int32_t*>(colors->data());
  std::memcpy(pixels, src, static_cast<size_t>(count) * sizeof(int32_t));
  return Value{};
}

Value BitmapNativeGetPixelValue(VMState& state, VObject* self, const Value* args,
                                size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value result{};
  if (self == nullptr || n < 1) return result;
  int32_t cap = 0;
  int32_t* pixels = PixelData(self, &cap);
  const int32_t index = args[0].i;
  if (pixels == nullptr || index < 0 || index >= cap) return result;
  result.i = pixels[index];
  return result;
}

Value BitmapNativeSetPixelValue(VMState& state, VObject* self, const Value* args,
                                size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (self == nullptr || n < 2) return Value{};
  int32_t cap = 0;
  int32_t* pixels = PixelData(self, &cap);
  const int32_t index = args[0].i;
  if (pixels == nullptr || index < 0 || index >= cap) return Value{};
  pixels[index] = args[1].i;
  return Value{};
}

Value BitmapNativeReadPixels(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 7) return Value{};
  VArray* dst = reinterpret_cast<VArray*>(args[0].ref);
  if (dst == nullptr) return Value{};
  const int32_t offset = args[1].i;
  const int32_t stride = args[2].i;
  const int32_t x = args[3].i;
  const int32_t y = args[4].i;
  const int32_t width = args[5].i;
  const int32_t height = args[6].i;
  int32_t cap = 0;
  int32_t* pixels = PixelData(self, &cap);
  if (pixels == nullptr || width <= 0 || height <= 0) return Value{};
  const int32_t bmp_w = BitmapWidth(self);
  int32_t* dst_data = reinterpret_cast<int32_t*>(dst->data());
  for (int32_t row = 0; row < height; ++row) {
    const int64_t src_base = static_cast<int64_t>(y + row) * bmp_w + x;
    const int64_t dst_base = static_cast<int64_t>(offset) + static_cast<int64_t>(row) * stride;
    if (src_base < 0 || src_base + width > cap) {
      ThrowArrayIndexOutOfBoundsException(state, static_cast<int32_t>(src_base), cap);
      return Value{};
    }
    if (dst_base < 0 || dst_base + width > dst->length) {
      ThrowArrayIndexOutOfBoundsException(state, static_cast<int32_t>(dst_base), dst->length);
      return Value{};
    }
    std::memcpy(dst_data + dst_base, pixels + src_base,
                static_cast<size_t>(width) * sizeof(int32_t));
  }
  return Value{};
}

Value BitmapNativeWritePixels(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 7) return Value{};
  VArray* src = reinterpret_cast<VArray*>(args[0].ref);
  if (src == nullptr) return Value{};
  const int32_t offset = args[1].i;
  const int32_t stride = args[2].i;
  const int32_t x = args[3].i;
  const int32_t y = args[4].i;
  const int32_t width = args[5].i;
  const int32_t height = args[6].i;
  int32_t cap = 0;
  int32_t* pixels = PixelData(self, &cap);
  if (pixels == nullptr || width <= 0 || height <= 0) return Value{};
  const int32_t bmp_w = BitmapWidth(self);
  const int32_t* src_data = reinterpret_cast<const int32_t*>(src->data());
  for (int32_t row = 0; row < height; ++row) {
    const int64_t dst_base = static_cast<int64_t>(y + row) * bmp_w + x;
    const int64_t src_base = static_cast<int64_t>(offset) + static_cast<int64_t>(row) * stride;
    if (src_base < 0 || src_base + width > src->length) {
      ThrowArrayIndexOutOfBoundsException(state, static_cast<int32_t>(src_base), src->length);
      return Value{};
    }
    if (dst_base < 0 || dst_base + width > cap) {
      ThrowArrayIndexOutOfBoundsException(state, static_cast<int32_t>(dst_base), cap);
      return Value{};
    }
    std::memcpy(pixels + dst_base, src_data + src_base,
                static_cast<size_t>(width) * sizeof(int32_t));
  }
  return Value{};
}

}  // namespace nestvm::runtime
