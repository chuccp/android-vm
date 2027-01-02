// android.opengl.GLUtils 的 native 纹理上传面。
//
// Guest Bitmap 的像素统一存放为堆外 ARGB_8888（每像素 32 位 host int，
// 内存字节序为 B,G,R,A）。GLUtils.texImage2D/texSubImage2D 按 AOSP 语义
// 把位图像素上传到当前 GL 上下文：这里把 ARGB 像素转换为目标
// internalformat/type 的紧密排列数据，再调用 GLES 的 glTexImage2D/
// glTexSubImage2D。这样旧版 GLES1 应用经 GLUtils 上传的纹理不再落空。

#include "core/builtins_api/glutils.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/bitmap_pixels.h"

#if defined(__ANDROID__)
#include <GLES/gl.h>
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GLES/glext.h>
#else
using GLenum = unsigned int;
using GLint = int;
using GLsizei = int;
using GLuint = unsigned int;
constexpr GLenum GL_ALPHA = 0x1906;
constexpr GLenum GL_RGB = 0x1907;
constexpr GLenum GL_RGBA = 0x1908;
constexpr GLenum GL_LUMINANCE = 0x1909;
constexpr GLenum GL_LUMINANCE_ALPHA = 0x190A;
constexpr GLenum GL_UNSIGNED_BYTE = 0x1401;
constexpr GLenum GL_UNSIGNED_SHORT_4_4_4_4 = 0x8033;
constexpr GLenum GL_UNSIGNED_SHORT_5_5_5_1 = 0x8034;
constexpr GLenum GL_UNSIGNED_SHORT_5_6_5 = 0x8363;
constexpr GLenum GL_UNPACK_ALIGNMENT = 0x0CF5;
inline void glPixelStorei(GLenum, GLint) {}
inline void glGetIntegerv(GLenum, GLint*) {}
inline void glTexImage2D(GLenum, GLint, GLint, GLsizei, GLsizei, GLint,
                         GLenum, GLenum, const void*) {}
inline void glTexSubImage2D(GLenum, GLint, GLint, GLint, GLsizei, GLsizei,
                            GLenum, GLenum, const void*) {}
#endif

namespace nestvm::runtime {
namespace {

int32_t BitmapWidth(VObject* bmp) { return nestvm::runtime::bitmap_pixels::Width(bmp); }
int32_t BitmapHeight(VObject* bmp) { return nestvm::runtime::bitmap_pixels::Height(bmp); }
uint32_t* BitmapPixels(VObject* bmp) {
  return static_cast<uint32_t*>(nestvm::runtime::bitmap_pixels::Data(bmp));
}

// 读取 Bitmap.mConfig 的枚举 ordinal（ALPHA_8=0, RGB_565=1, ARGB_4444=2,
// ARGB_8888=3）；读取失败时按 ARGB_8888 处理（与本 VM 解码输出一致）。
int BitmapConfigOrdinal(VObject* bmp) {
  if (bmp == nullptr || bmp->klass == nullptr) return 3;
  VField* cfg_field = object_access::FindInstanceFieldLit(bmp->klass, "mConfig");
  if (cfg_field == nullptr) return 3;
  ObjHeader* cfg = object_access::GetRefField(bmp, cfg_field->offset);
  if (cfg == nullptr) return 3;
  VObject* cfg_obj = reinterpret_cast<VObject*>(cfg);
  if (cfg_obj->klass == nullptr) return 3;
  VField* ord = object_access::FindInstanceFieldLit(cfg_obj->klass, "ordinal");
  if (ord == nullptr) return 3;
  return object_access::GetIField(cfg_obj, ord->offset);
}

inline uint8_t Channel(uint32_t argb, int shift) {
  return static_cast<uint8_t>((argb >> shift) & 0xFFu);
}

// 将 ARGB_8888 像素按 (format, type) 打包为紧密排列的 GL 上传数据。
// 返回 true 表示打包成功；out 在支持的情况下保持紧密行排列。
bool PackPixels(const uint32_t* src, int32_t width, int32_t height,
                int config_ordinal, GLenum format, GLenum type,
                std::vector<uint8_t>* out) {
  if (src == nullptr || width <= 0 || height <= 0 || out == nullptr) return false;
  const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
  out->clear();
  if (format == GL_RGBA && type == GL_UNSIGNED_BYTE) {
    out->resize(count * 4);
    uint8_t* dst = out->data();
    for (size_t i = 0; i < count; ++i) {
      const uint32_t p = src[i];
      dst[i * 4 + 0] = Channel(p, 16);
      dst[i * 4 + 1] = Channel(p, 8);
      dst[i * 4 + 2] = Channel(p, 0);
      dst[i * 4 + 3] = Channel(p, 24);
    }
    return true;
  }
  if (format == GL_RGB && type == GL_UNSIGNED_BYTE) {
    out->resize(count * 3);
    uint8_t* dst = out->data();
    for (size_t i = 0; i < count; ++i) {
      const uint32_t p = src[i];
      dst[i * 3 + 0] = Channel(p, 16);
      dst[i * 3 + 1] = Channel(p, 8);
      dst[i * 3 + 2] = Channel(p, 0);
    }
    return true;
  }
  if (format == GL_ALPHA && type == GL_UNSIGNED_BYTE) {
    out->resize(count);
    uint8_t* dst = out->data();
    for (size_t i = 0; i < count; ++i) {
      dst[i] = Channel(src[i], 24);
    }
    return true;
  }
  if (format == GL_LUMINANCE && type == GL_UNSIGNED_BYTE) {
    out->resize(count);
    uint8_t* dst = out->data();
    for (size_t i = 0; i < count; ++i) {
      const uint32_t p = src[i];
      const uint32_t r = Channel(p, 16), g = Channel(p, 8), b = Channel(p, 0);
      dst[i] = static_cast<uint8_t>((r * 77 + g * 150 + b * 29) >> 8);
    }
    return true;
  }
  if (format == GL_LUMINANCE_ALPHA && type == GL_UNSIGNED_BYTE) {
    out->resize(count * 2);
    uint8_t* dst = out->data();
    for (size_t i = 0; i < count; ++i) {
      const uint32_t p = src[i];
      const uint32_t r = Channel(p, 16), g = Channel(p, 8), b = Channel(p, 0);
      dst[i * 2 + 0] = static_cast<uint8_t>((r * 77 + g * 150 + b * 29) >> 8);
      dst[i * 2 + 1] = Channel(p, 24);
    }
    return true;
  }
  if (type == GL_UNSIGNED_SHORT_5_6_5 &&
      (format == GL_RGB || format == GL_RGBA || config_ordinal == 1)) {
    out->resize(count * 2);
    uint8_t* dst = out->data();
    for (size_t i = 0; i < count; ++i) {
      const uint32_t p = src[i];
      const uint16_t v = static_cast<uint16_t>(
          ((Channel(p, 16) >> 3) << 11) | ((Channel(p, 8) >> 2) << 5) |
          (Channel(p, 0) >> 3));
      dst[i * 2 + 0] = static_cast<uint8_t>(v & 0xFF);
      dst[i * 2 + 1] = static_cast<uint8_t>(v >> 8);
    }
    return true;
  }
  if (type == GL_UNSIGNED_SHORT_4_4_4_4) {
    out->resize(count * 2);
    uint8_t* dst = out->data();
    for (size_t i = 0; i < count; ++i) {
      const uint32_t p = src[i];
      const uint16_t v = static_cast<uint16_t>(
          ((Channel(p, 24) >> 4) << 12) | ((Channel(p, 16) >> 4) << 8) |
          ((Channel(p, 8) >> 4) << 4) | (Channel(p, 0) >> 4));
      dst[i * 2 + 0] = static_cast<uint8_t>(v & 0xFF);
      dst[i * 2 + 1] = static_cast<uint8_t>(v >> 8);
    }
    return true;
  }
  if (type == GL_UNSIGNED_SHORT_5_5_5_1) {
    out->resize(count * 2);
    uint8_t* dst = out->data();
    for (size_t i = 0; i < count; ++i) {
      const uint32_t p = src[i];
      const uint16_t v = static_cast<uint16_t>(
          ((Channel(p, 24) >> 7) << 15) | ((Channel(p, 16) >> 3) << 10) |
          ((Channel(p, 8) >> 3) << 5) | (Channel(p, 0) >> 3));
      dst[i * 2 + 0] = static_cast<uint8_t>(v & 0xFF);
      dst[i * 2 + 1] = static_cast<uint8_t>(v >> 8);
    }
    return true;
  }
  // 未知组合：回落 RGBA/UNSIGNED_BYTE，调用方按回落后的格式上传。
  out->resize(count * 4);
  uint8_t* dst = out->data();
  for (size_t i = 0; i < count; ++i) {
    const uint32_t p = src[i];
    dst[i * 4 + 0] = Channel(p, 16);
    dst[i * 4 + 1] = Channel(p, 8);
    dst[i * 4 + 2] = Channel(p, 0);
    dst[i * 4 + 3] = Channel(p, 24);
  }
  return true;
}

GLenum NormalizeFormat(GLenum format) {
  if (format == GL_RGBA || format == GL_RGB || format == GL_ALPHA ||
      format == GL_LUMINANCE || format == GL_LUMINANCE_ALPHA) {
    return format;
  }
  return GL_RGBA;
}

GLenum NormalizeType(GLenum type) {
  if (type == GL_UNSIGNED_BYTE || type == GL_UNSIGNED_SHORT_4_4_4_4 ||
      type == GL_UNSIGNED_SHORT_5_5_5_1 || type == GL_UNSIGNED_SHORT_5_6_5) {
    return type;
  }
  return GL_UNSIGNED_BYTE;
}

}  // namespace

Value GlUtilsTexImage2D(VMState& state, VObject*, const Value* args, size_t n,
                        bool* ok) {
  *ok = true;
  if (n < 6) return Value{};
  VObject* bmp = reinterpret_cast<VObject*>(args[3].ref);
  const int32_t width = bmp != nullptr ? BitmapWidth(bmp) : 0;
  const int32_t height = bmp != nullptr ? BitmapHeight(bmp) : 0;
  uint32_t* src = bmp != nullptr ? BitmapPixels(bmp) : nullptr;
  if (width <= 0 || height <= 0 || src == nullptr) return Value{};

  GLenum format = NormalizeFormat(
      static_cast<GLenum>(args[2].i));  // internalformat 同时作为像素格式
  GLenum type = NormalizeType(static_cast<GLenum>(args[4].i));
  const int config_ordinal = BitmapConfigOrdinal(bmp);
  std::vector<uint8_t> packed;
  if (!PackPixels(src, width, height, config_ordinal, format, type, &packed)) {
    return Value{};
  }
  if (format == GL_RGBA && type == GL_UNSIGNED_SHORT_5_6_5) {
    type = GL_UNSIGNED_BYTE;
  }
  GLint prev_alignment = 4;
  glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_alignment);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(static_cast<GLenum>(args[0].i), args[1].i, args[2].i, width,
               height, args[5].i, format, type, packed.data());
  glPixelStorei(GL_UNPACK_ALIGNMENT, prev_alignment);
  (void)state;
  return Value{};
}

Value GlUtilsTexSubImage2D(VMState& state, VObject*, const Value* args,
                           size_t n, bool* ok) {
  *ok = true;
  if (n < 7) return Value{};
  VObject* bmp = reinterpret_cast<VObject*>(args[4].ref);
  const int32_t width = bmp != nullptr ? BitmapWidth(bmp) : 0;
  const int32_t height = bmp != nullptr ? BitmapHeight(bmp) : 0;
  uint32_t* src = bmp != nullptr ? BitmapPixels(bmp) : nullptr;
  if (width <= 0 || height <= 0 || src == nullptr) return Value{};
  GLenum format = NormalizeFormat(static_cast<GLenum>(args[5].i));
  GLenum type = NormalizeType(static_cast<GLenum>(args[6].i));
  const int config_ordinal = BitmapConfigOrdinal(bmp);
  std::vector<uint8_t> packed;
  if (!PackPixels(src, width, height, config_ordinal, format, type, &packed)) {
    return Value{};
  }
  if (format == GL_RGBA && type == GL_UNSIGNED_SHORT_5_6_5) {
    type = GL_UNSIGNED_BYTE;
  }
  GLint prev_alignment = 4;
  glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_alignment);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexSubImage2D(static_cast<GLenum>(args[0].i), args[1].i, args[2].i,
                  args[3].i, width, height, format, type, packed.data());
  glPixelStorei(GL_UNPACK_ALIGNMENT, prev_alignment);
  (void)state;
  return Value{};
}

}  // namespace nestvm::runtime
