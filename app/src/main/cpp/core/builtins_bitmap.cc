// android.graphics.Bitmap 的 native 像素存储缝（堆外像素，见 core/bitmap_pixels）。
// Java 侧只保留 mWidth/mHeight/mPixels/mPixelCount 等元数据；批量像素操作在
// native 侧直接读写 malloc 像素缓冲区，不再分配 Guest int[] 数组。
#include "core/builtins_api/bitmapfactory.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <vector>
#include <zlib.h>

#include "core/class_linker.h"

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


namespace {

uint32_t PngCrc32(const uint8_t* data, size_t len, uint32_t crc = 0) {
  static uint32_t table[256];
  static bool table_ready = false;
  if (!table_ready) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
      table[i] = c;
    }
    table_ready = true;
  }
  crc ^= 0xffffffffu;
  for (size_t i = 0; i < len; ++i) crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
  return crc ^ 0xffffffffu;
}

void PngPutBe32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(static_cast<uint8_t>(v >> 24));
  out.push_back(static_cast<uint8_t>(v >> 16));
  out.push_back(static_cast<uint8_t>(v >> 8));
  out.push_back(static_cast<uint8_t>(v));
}

void PngAppendChunk(std::vector<uint8_t>& out, const char type[4], const uint8_t* data,
                    size_t len) {
  PngPutBe32(out, static_cast<uint32_t>(len));
  size_t start = out.size();
  out.insert(out.end(), type, type + 4);
  if (len > 0) out.insert(out.end(), data, data + len);
  uint32_t crc = PngCrc32(out.data() + start, out.size() - start);
  PngPutBe32(out, crc);
}

bool EncodePngFromArgb(const int32_t* pixels, int32_t width, int32_t height, int32_t capacity,
                       std::vector<uint8_t>* out) {
  if (pixels == nullptr || width <= 0 || height <= 0) return false;
  if (static_cast<int64_t>(width) * height > capacity) return false;
  bool has_alpha = false;
  for (int64_t i = 0; i < static_cast<int64_t>(width) * height; ++i) {
    if ((static_cast<uint32_t>(pixels[i]) >> 24) != 0xff) {
      has_alpha = true;
      break;
    }
  }
  const int32_t channels = has_alpha ? 4 : 3;
  const size_t stride = static_cast<size_t>(width) * channels + 1;
  std::vector<uint8_t> raw(stride * static_cast<size_t>(height));
  for (int32_t y = 0; y < height; ++y) {
    uint8_t* row = raw.data() + static_cast<size_t>(y) * stride;
    row[0] = 0;
    const int32_t* src = pixels + static_cast<int64_t>(y) * width;
    for (int32_t x = 0; x < width; ++x) {
      const uint32_t px = static_cast<uint32_t>(src[x]);
      const uint8_t a = static_cast<uint8_t>(px >> 24);
      const uint8_t r = static_cast<uint8_t>(px >> 16);
      const uint8_t g = static_cast<uint8_t>(px >> 8);
      const uint8_t b = static_cast<uint8_t>(px);
      uint8_t* dst = row + 1 + static_cast<size_t>(x) * channels;
      dst[0] = r;
      dst[1] = g;
      dst[2] = b;
      if (has_alpha) dst[3] = a;
    }
  }
  uLongf comp_bound = compressBound(static_cast<uLong>(raw.size()));
  std::vector<uint8_t> comp(comp_bound);
  uLongf comp_len = comp_bound;
  if (compress2(comp.data(), &comp_len, raw.data(), static_cast<uLong>(raw.size()), 6) != Z_OK) {
    return false;
  }
  out->clear();
  static const uint8_t kSig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  out->insert(out->end(), kSig, kSig + 8);
  std::vector<uint8_t> ihdr;
  PngPutBe32(ihdr, static_cast<uint32_t>(width));
  PngPutBe32(ihdr, static_cast<uint32_t>(height));
  ihdr.push_back(8);
  ihdr.push_back(has_alpha ? 6 : 2);
  ihdr.push_back(0);
  ihdr.push_back(0);
  ihdr.push_back(0);
  PngAppendChunk(*out, "IHDR", ihdr.data(), ihdr.size());
  PngAppendChunk(*out, "IDAT", comp.data(), comp_len);
  PngAppendChunk(*out, "IEND", nullptr, 0);
  return true;
}

}  // namespace

Value BitmapNativeCompressToBytes(VMState& state, VObject* self, const Value* args,
                                  size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 2) return Value{};
  if (BitmapRecycled(self)) return Value{};
  const int32_t format = args[0].i;
  // CompressFormat: JPEG=0, PNG=1, WEBP=2. PNG 是图标缓存/截图链路必需路径。
  if (format != 1) return Value{};
  const int32_t width = BitmapWidth(self);
  const int32_t height = BitmapHeight(self);
  int32_t cap = 0;
  int32_t* pixels = PixelData(self, &cap);
  std::vector<uint8_t> encoded;
  if (!EncodePngFromArgb(pixels, width, height, cap, &encoded)) return Value{};
  if (state.linker == nullptr) return Value{};
  VClass* byte_arr = state.linker->FindClass("[B");
  if (byte_arr == nullptr) return Value{};
  VArray* arr = state.linker->AllocArray(byte_arr, static_cast<int32_t>(encoded.size()));
  if (arr == nullptr) return Value{};
  if (!encoded.empty()) std::memcpy(arr->data(), encoded.data(), encoded.size());
  Value result{};
  result.ref = reinterpret_cast<ObjHeader*>(arr);
  return result;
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

// Bitmap.copyPixelsFromBuffer 的批量 native 实现。此前 Java 侧逐像素调用
// ByteBuffer.get() 四次 + nativeSetPixelValue 一次，在解释执行下每张图数秒 CPU；
// 这里直接按 ByteBuffer 的 hb/address + position/limit 读取并做同样的像素格式
// 转换，语义与旧 Java 循环一致（含 position 推进与缓冲区不足异常）。
Value BitmapNativeCopyPixelsFromBuffer(VMState& state, VObject* self, const Value* args,
                                       size_t n, bool* ok) {
  (void)n;
  *ok = true;
  if (self == nullptr || n < 2 || args[0].ref == nullptr) return Value{};
  VObject* bb = reinterpret_cast<VObject*>(args[0].ref);
  const int32_t mode = args[1].i;
  int32_t cap = 0;
  int32_t* dst = PixelData(self, &cap);
  VField* count_f = FindInstanceFieldLit(self->klass, "mPixelCount");
  const int32_t count = count_f != nullptr ? GetIField(self, count_f->offset) : 0;
  const int32_t bpp = mode == 0 ? 1 : (mode == 1 || mode == 2) ? 2 : 4;
  const int64_t required = static_cast<int64_t>(BitmapWidth(self)) *
                           static_cast<int64_t>(BitmapHeight(self)) * bpp;
  VField* pos_f = FindInstanceFieldLit(bb->klass, "position");
  VField* lim_f = FindInstanceFieldLit(bb->klass, "limit");
  VField* off_f = FindInstanceFieldLit(bb->klass, "offset");
  VField* hb_f = FindInstanceFieldLit(bb->klass, "hb");
  VField* addr_f = FindInstanceFieldLit(bb->klass, "address");
  if (pos_f == nullptr || lim_f == nullptr) {
    state.ThrowNew("Ljava/lang/RuntimeException;", "Buffer not large enough for pixels");
    return Value{};
  }
  const int32_t position = GetIField(bb, pos_f->offset);
  const int32_t limit = GetIField(bb, lim_f->offset);
  const int64_t remaining = static_cast<int64_t>(limit) - position;
  if (remaining < required) {
    state.ThrowNew("Ljava/lang/RuntimeException;", "Buffer not large enough for pixels");
    return Value{};
  }
  const uint8_t* src = nullptr;
  VArray* hb = hb_f != nullptr
                   ? reinterpret_cast<VArray*>(object_access::GetRefField(bb, hb_f->offset))
                   : nullptr;
  const int32_t bb_offset = off_f != nullptr ? GetIField(bb, off_f->offset) : 0;
  if (hb != nullptr) {
    const int64_t start = static_cast<int64_t>(bb_offset) + position;
    if (start < 0 || start > hb->length) {
      state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;", "ByteBuffer position out of bounds");
      return Value{};
    }
    src = hb->data() + start;
  } else {
    const int64_t address = addr_f != nullptr ? object_access::GetLField(bb, addr_f->offset) : 0;
    if (address == 0) {
      state.ThrowNew("Ljava/lang/NullPointerException;", "direct buffer address is null");
      return Value{};
    }
    src = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(address)) + position;
  }
  if (dst != nullptr && cap > 0 && count > 0) {
    const int32_t writable = std::min(count, cap);
    if (mode == 1) {
      for (int32_t i = 0; i < writable; ++i) {
        const int32_t lo = src[i * 2] & 0xff;
        const int32_t hi = src[i * 2 + 1] & 0xff;
        const int32_t v = lo | (hi << 8);
        int32_t r = (v >> 11) & 0x1f;
        int32_t g = (v >> 5) & 0x3f;
        int32_t b = v & 0x1f;
        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        dst[i] = 0xff000000 | (r << 16) | (g << 8) | b;
      }
    } else if (mode == 2) {
      for (int32_t i = 0; i < writable; ++i) {
        const int32_t lo = src[i * 2] & 0xff;
        const int32_t hi = src[i * 2 + 1] & 0xff;
        const int32_t v = lo | (hi << 8);
        int32_t a = (v >> 12) & 0xf;
        int32_t r = (v >> 8) & 0xf;
        int32_t g = (v >> 4) & 0xf;
        int32_t b = v & 0xf;
        a = (a << 4) | a;
        r = (r << 4) | r;
        g = (g << 4) | g;
        b = (b << 4) | b;
        dst[i] = (a << 24) | (r << 16) | (g << 8) | b;
      }
    } else if (mode == 0) {
      for (int32_t i = 0; i < writable; ++i) {
        dst[i] = static_cast<int32_t>(static_cast<uint32_t>(src[i]) << 24);
      }
    } else {
      for (int32_t i = 0; i < writable; ++i) {
        const uint32_t r = src[i * 4];
        const uint32_t g = src[i * 4 + 1];
        const uint32_t b = src[i * 4 + 2];
        const uint32_t a = src[i * 4 + 3];
        dst[i] = static_cast<int32_t>((a << 24) | (r << 16) | (g << 8) | b);
      }
    }
  }
  const int64_t consumed = static_cast<int64_t>(count) * bpp;
  object_access::SetIField(bb, pos_f->offset, static_cast<int32_t>(position + consumed));
  return Value{};
}

}  // namespace nestvm::runtime
