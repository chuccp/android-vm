#include "framework/intrinsics/framework_gles.h"
#include "framework/intrinsics/framework_api/misc.h"

#if defined(__ANDROID__)
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/log.h>
#else
using EGLBoolean = int;
using EGLConfig = void *;
using EGLContext = void *;
using EGLDisplay = void *;
using EGLNativeDisplayType = void *;
using EGLNativeWindowType = void *;
using EGLSurface = void *;
using EGLint = int;
constexpr EGLContext EGL_NO_CONTEXT = nullptr;
constexpr EGLSurface EGL_NO_SURFACE = nullptr;
constexpr EGLint EGL_NONE = 0x3038;
constexpr EGLint EGL_WIDTH = 0x3057;
constexpr EGLint EGL_HEIGHT = 0x3056;
constexpr EGLint EGL_SUCCESS = 0x3000;
constexpr unsigned GL_RGBA = 0x1908;
constexpr unsigned GL_UNSIGNED_BYTE = 0x1401;
inline EGLDisplay eglGetDisplay(EGLNativeDisplayType) { return nullptr; }
inline EGLBoolean eglInitialize(EGLDisplay, EGLint *, EGLint *) { return 0; }
inline EGLBoolean eglChooseConfig(EGLDisplay, const EGLint *, EGLConfig *,
                                  EGLint, EGLint *) {
  return 0;
}
inline EGLSurface eglCreatePbufferSurface(EGLDisplay, EGLConfig,
                                          const EGLint *) {
  return nullptr;
}
inline EGLSurface eglCreateWindowSurface(EGLDisplay, EGLConfig,
                                         EGLNativeWindowType, const EGLint *) {
  return nullptr;
}
inline EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext,
                                   const EGLint *) {
  return nullptr;
}
inline EGLBoolean eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface,
                                 EGLContext) {
  return 0;
}
inline EGLBoolean eglDestroyContext(EGLDisplay, EGLContext) { return 0; }
inline EGLBoolean eglDestroySurface(EGLDisplay, EGLSurface) { return 0; }
inline EGLBoolean eglTerminate(EGLDisplay) { return 0; }
inline EGLint eglGetError() { return EGL_SUCCESS; }
inline EGLBoolean eglReleaseThread() { return 1; }
inline EGLBoolean eglSwapBuffers(EGLDisplay, EGLSurface) { return 0; }
using GLenum = unsigned;
using GLbitfield = unsigned;
using GLint = int;
using GLuint = unsigned;
using GLubyte = unsigned char;
inline GLenum glGetError() { return 0; }
inline const GLubyte *glGetString(GLenum) { return nullptr; }
inline void glClearColor(float, float, float, float) {}
inline void glClear(GLbitfield) {}
inline void glViewport(int, int, int, int) {}
inline GLuint glCreateShader(GLenum) { return 0; }
inline void glShaderSource(GLuint, int, const char *const *, const GLint *) {}
inline void glCompileShader(GLuint) {}
inline void glGetShaderiv(GLuint, GLenum, GLint *) {}
inline GLuint glCreateProgram() { return 0; }
inline void glAttachShader(GLuint, GLuint) {}
inline void glLinkProgram(GLuint) {}
inline void glGetProgramiv(GLuint, GLenum, GLint *) {}
inline void glUseProgram(GLuint) {}
inline void glReadPixels(int, int, int, int, GLenum, GLenum, void *) {}
using GLboolean = unsigned char;
using GLsizei = int;
using GLfloat = float;
inline void glGenTextures(GLsizei, GLuint *) {}
inline void glDeleteTextures(GLsizei, const GLuint *) {}
inline void glBindTexture(GLenum, GLuint) {}
inline void glActiveTexture(GLenum) {}
inline void glTexParameteri(GLenum, GLenum, GLint) {}
inline void glTexImage2D(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *) {}
inline void glTexSubImage2D(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *) {}
inline void glGetIntegerv(GLenum, GLint *) {}
inline void glBindFramebuffer(GLenum, GLuint) {}
inline void glFramebufferTexture2D(GLenum, GLenum, GLenum, GLuint, GLint) {}
inline void glGenFramebuffers(GLsizei, GLuint *) {}
inline void glDeleteFramebuffers(GLsizei, const GLuint *) {}
inline void glGenBuffers(GLsizei, GLuint *) {}
inline void glDeleteBuffers(GLsizei, const GLuint *) {}
inline void glBindBuffer(GLenum, GLuint) {}
inline void glBufferData(GLenum, long, const void *, GLenum) {}
inline void glVertexAttribPointer(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *) {}
inline void glEnableVertexAttribArray(GLuint) {}
inline void glDisableVertexAttribArray(GLuint) {}
inline GLint glGetAttribLocation(GLuint, const char *) { return -1; }
inline GLint glGetUniformLocation(GLuint, const char *) { return -1; }
inline void glUniform1i(GLint, GLint) {}
inline void glGetShaderInfoLog(GLuint, GLsizei, GLsizei *, char *) {}
inline void glGetProgramInfoLog(GLuint, GLsizei, GLsizei *, char *) {}
inline void glDeleteShader(GLuint) {}
inline void glDeleteProgram(GLuint) {}
inline void glDrawArrays(GLenum, GLint, GLsizei) {}
#endif

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include "framework/input/ui_bridge_input.h"
#include "framework/view_snapshot.h"
#include "core/class_linker.h"
#include "core/bitmap_pixels.h"
#include "core/object_access.h"
#include "core/runtime_state.h"
#include "core/virtual_invoke.h"

namespace nestvm::runtime {
using namespace object_access;

namespace {
constexpr const char *kEglNativeField = "mNativeObject";

std::string Mutf8Arg(const Value &value) {
  if (value.ref == nullptr)
    return "";
  return static_cast<VString *>(value.ref)->ToModifiedUtf8();
}

uintptr_t EglNativeValue(VObject *object) {
  if (object == nullptr)
    return 0;
  VField *field = FindInstanceField(object->klass, kEglNativeField);
  return field == nullptr
             ? 0
             : static_cast<uintptr_t>(GetLField(object, field->offset));
}

void SetEglNativeValue(VObject *object, uintptr_t value) {
  if (object == nullptr)
    return;
  VField *field = FindInstanceField(object->klass, kEglNativeField);
  if (field != nullptr)
    SetLField(object, field->offset, static_cast<int64_t>(value));
}

Value WrapEglNative(VMState &state, const char *descriptor, uintptr_t value) {
  Value result{};
  if (value == 0 || state.linker == nullptr)
    return result;
  VClass *klass = state.linker->FindClass(descriptor);
  VObject *object =
      klass != nullptr ? state.linker->AllocObject(klass) : nullptr;
  if (object == nullptr)
    return result;
  SetEglNativeValue(object, value);
  result.ref = reinterpret_cast<ObjHeader *>(object);
  return result;
}

void WriteIntArray(VArray *array, int32_t offset, int32_t value) {
  if (array == nullptr || offset < 0 || offset >= array->length)
    return;
  array->store_raw(offset, static_cast<uint32_t>(value));
}

std::vector<EGLint> ReadEglAttributes(VArray *array, int32_t offset) {
  std::vector<EGLint> attributes;
  if (array == nullptr || offset < 0 || offset >= array->length)
    return attributes;
  // EGL 属性表是 (key, value) 对，终止符 EGL_NONE 只在 key 位生效；
  // value 位出现同值（如 EGL_CONFIG_CAVEAT=EGL_NONE）不能提前截断。
  bool terminated = false;
  for (int32_t index = offset; index < array->length; index += 2) {
    EGLint key = static_cast<int32_t>(array->load_raw(index));
    if (key == EGL_NONE) {
      attributes.push_back(EGL_NONE);
      terminated = true;
      break;
    }
    if (index + 1 >= array->length)
      break;
    EGLint value = static_cast<int32_t>(array->load_raw(index + 1));
    attributes.push_back(key);
    attributes.push_back(value);
  }
  if (!terminated)
    attributes.push_back(EGL_NONE);
  return attributes;
}

std::string FormatEglAttrs(const std::vector<EGLint> &attrs) {
  std::string out;
  char buf[32];
  for (size_t i = 0; i + 1 < attrs.size() && i < 32; i += 2) {
    std::snprintf(buf, sizeof(buf), "%s0x%x=0x%x", out.empty() ? "" : ",",
                  attrs[i], attrs[i + 1]);
    out += buf;
  }
  return out;
}

} // namespace

Value EglGetDisplay(VMState &state, VObject *, const Value *args, size_t n,
                    bool *ok) {
  *ok = true;
  const int display_id = n > 0 ? args[0].i : 0;
  EGLDisplay display = eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(
      static_cast<intptr_t>(display_id)));
  return WrapEglNative(state, "Landroid/opengl/EGLDisplay;",
                       reinterpret_cast<uintptr_t>(display));
}

Value EglInitialize(VMState &state, VObject *, const Value *args, size_t n,
                    bool *ok) {
  *ok = true;
  Value result{};
  if (n < 5 || args[0].ref == nullptr)
    return result;
  EGLint major = 0;
  EGLint minor = 0;
  result.i = eglInitialize(reinterpret_cast<EGLDisplay>(EglNativeValue(
                               static_cast<VObject *>(args[0].ref))),
                           &major, &minor);
  WriteIntArray(static_cast<VArray *>(args[1].ref), args[2].i, major);
  WriteIntArray(static_cast<VArray *>(args[3].ref), args[4].i, minor);
  return result;
}

Value EglChooseConfig(VMState &state, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  Value result{};
  if (n < 8 || args[0].ref == nullptr || args[1].ref == nullptr ||
      args[3].ref == nullptr || args[6].ref == nullptr) {
    return result;
  }
  std::vector<EGLint> attributes =
      ReadEglAttributes(static_cast<VArray *>(args[1].ref), args[2].i);
  constexpr int32_t kMaxConfigs = 32;
  EGLConfig configs[kMaxConfigs] = {};
  EGLint count = 0;
  result.i = eglChooseConfig(reinterpret_cast<EGLDisplay>(EglNativeValue(
                                 static_cast<VObject *>(args[0].ref))),
                             attributes.data(), configs, kMaxConfigs, &count);
  const EGLint choose_error = eglGetError();
#if defined(__ANDROID__)
  {
    std::string attrs = FormatEglAttrs(attributes);
    __android_log_print(ANDROID_LOG_INFO, "NestVmEgl",
                        "chooseConfig ok=%d count=%d err=0x%x attrs=[%s]",
                        result.i, count, choose_error, attrs.c_str());
  }
#else
  (void)choose_error;
#endif
  VArray *output = static_cast<VArray *>(args[3].ref);
  int32_t output_offset = args[4].i;
  int32_t requested = args[5].i;
  int32_t written = std::min(
      {count, requested, output != nullptr ? output->length : 0, kMaxConfigs});
  for (int32_t index = 0; index < written; ++index) {
    Value wrapped = WrapEglNative(state, "Landroid/opengl/EGLConfig;",
                                  reinterpret_cast<uintptr_t>(configs[index]));
    if (output_offset >= 0 && output_offset + index < output->length) {
      std::memcpy(output->data() + static_cast<size_t>(output_offset + index) *
                                       sizeof(ObjHeader *),
                  &wrapped.ref, sizeof(wrapped.ref));
    }
  }
  WriteIntArray(static_cast<VArray *>(args[6].ref), args[7].i, written);
  return result;
}

Value EglCreatePbufferSurface(VMState &state, VObject *, const Value *args,
                              size_t n, bool *ok) {
  *ok = true;
  if (n < 4 || args[0].ref == nullptr || args[1].ref == nullptr)
    return Value{};
  std::vector<EGLint> attributes =
      ReadEglAttributes(static_cast<VArray *>(args[2].ref), args[3].i);
  EGLSurface surface = eglCreatePbufferSurface(
      reinterpret_cast<EGLDisplay>(
          EglNativeValue(static_cast<VObject *>(args[0].ref))),
      reinterpret_cast<EGLConfig>(
          EglNativeValue(static_cast<VObject *>(args[1].ref))),
      attributes.data());
  return WrapEglNative(state, "Landroid/opengl/EGLSurface;",
                       reinterpret_cast<uintptr_t>(surface));
}

Value EglCreateWindowSurface(VMState &state, VObject *, const Value *args,
                             size_t n, bool *ok) {
  *ok = true;
  if (n < 5 || args[0].ref == nullptr || args[1].ref == nullptr ||
      args[2].ref == nullptr) {
    return Value{};
  }
  VObject *guest_surface = reinterpret_cast<VObject *>(args[2].ref);
  VField *bitmap_field = FindInstanceField(guest_surface->klass, "mBitmap");
  VObject *bitmap = bitmap_field == nullptr
                        ? nullptr
                        : reinterpret_cast<VObject *>(
                              GetRefField(guest_surface, bitmap_field->offset));
  int32_t width = 1;
  int32_t height = 1;
  if (bitmap != nullptr) {
    if (VField *wf = FindInstanceField(bitmap->klass, "mWidth")) {
      width = std::max(1, GetIField(bitmap, wf->offset));
    }
    if (VField *hf = FindInstanceField(bitmap->klass, "mHeight")) {
      height = std::max(1, GetIField(bitmap, hf->offset));
    }
  }
  std::vector<EGLint> attributes =
      ReadEglAttributes(static_cast<VArray *>(args[3].ref), args[4].i);
  EGLint requested_width = width;
  EGLint requested_height = height;
  for (size_t i = 0; i + 1 < attributes.size(); i += 2) {
    if (attributes[i] == EGL_WIDTH)
      requested_width = std::max(1, attributes[i + 1]);
    if (attributes[i] == EGL_HEIGHT)
      requested_height = std::max(1, attributes[i + 1]);
  }
  std::vector<EGLint> pbuffer_attributes = {
      EGL_WIDTH, requested_width, EGL_HEIGHT, requested_height, EGL_NONE};
  const EGLint window_attributes[] = {EGL_NONE};
  const uint32_t guest_surface_id =
      nestvm::framework::GuestStableObjectId(state, guest_surface);
  void *native_window =
      nestvm::bridge::FindExternalNativeWindow(guest_surface_id);
  VObject *surface_texture = nullptr;
  if (VField *texture_field =
          FindInstanceField(guest_surface->klass, "mSurfaceTexture")) {
    surface_texture = reinterpret_cast<VObject *>(
        GetRefField(guest_surface, texture_field->offset));
  }
  if (native_window == nullptr && surface_texture != nullptr) {
    native_window = nestvm::bridge::FindExternalNativeWindow(
        nestvm::framework::GuestStableObjectId(state, surface_texture));
  }
  EGLSurface surface =
      native_window == nullptr
          ? eglCreatePbufferSurface(reinterpret_cast<EGLDisplay>(EglNativeValue(
                                        static_cast<VObject *>(args[0].ref))),
                                    reinterpret_cast<EGLConfig>(EglNativeValue(
                                        static_cast<VObject *>(args[1].ref))),
                                    pbuffer_attributes.data())
          : eglCreateWindowSurface(
                reinterpret_cast<EGLDisplay>(
                    EglNativeValue(static_cast<VObject *>(args[0].ref))),
                reinterpret_cast<EGLConfig>(
                    EglNativeValue(static_cast<VObject *>(args[1].ref))),
                static_cast<EGLNativeWindowType>(native_window),
                window_attributes);
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmEgl",
                      "createSurface guest=%u win=%p w=%d h=%d surface=%p err=0x%x",
                      guest_surface_id, native_window, requested_width,
                      requested_height, surface, eglGetError());
#endif
  if (surface != EGL_NO_SURFACE) {
    state.guest.render.egl_window_surfaces[surface] = guest_surface;
    state.guest.render.egl_gpu_surfaces.insert(guest_surface);
    if (surface_texture != nullptr) {
      state.guest.render.egl_gpu_surfaces.insert(surface_texture);
    }
    if (native_window != nullptr) {
      state.guest.render.egl_external_surfaces.insert(surface);
      state.guest.render.egl_external_surface_objects.insert(guest_surface);
      if (surface_texture != nullptr) {
        state.guest.render.egl_external_surface_objects.insert(surface_texture);
      }
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_DEBUG, "NestVmGpu",
                          "external window active guest=%u", guest_surface_id);
#endif
    }
  }
  return WrapEglNative(state, "Landroid/opengl/EGLSurface;",
                       reinterpret_cast<uintptr_t>(surface));
}

Value EglCreateContext(VMState &state, VObject *, const Value *args, size_t n,
                       bool *ok) {
  *ok = true;
  if (n < 5 || args[0].ref == nullptr)
    return Value{};
  EGLContext share = reinterpret_cast<EGLContext>(
      EglNativeValue(static_cast<VObject *>(args[2].ref)));
  std::vector<EGLint> attributes =
      ReadEglAttributes(static_cast<VArray *>(args[3].ref), args[4].i);
  EGLContext context = eglCreateContext(
      reinterpret_cast<EGLDisplay>(
          EglNativeValue(static_cast<VObject *>(args[0].ref))),
      args[1].ref == nullptr ? nullptr
                             : reinterpret_cast<EGLConfig>(EglNativeValue(
                                   static_cast<VObject *>(args[1].ref))),
      share, attributes.data());
  const EGLint context_error = eglGetError();
#if defined(__ANDROID__)
  {
    std::string attrs = FormatEglAttrs(attributes);
    __android_log_print(ANDROID_LOG_INFO, "NestVmEgl",
                        "createContext ctx=%p config=%p err=0x%x attrs=[%s]",
                        context, static_cast<void *>(reinterpret_cast<EGLConfig>(
                                     args[1].ref == nullptr ? 0 : EglNativeValue(
                                         static_cast<VObject *>(args[1].ref)))),
                        context_error, attrs.c_str());
  }
#else
  (void)context_error;
#endif
  return WrapEglNative(state, "Landroid/opengl/EGLContext;",
                       reinterpret_cast<uintptr_t>(context));
}

Value EglMakeCurrent(VMState &state, VObject *, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  *ok = true;
  Value result{};
  if (n < 4)
    return result;
  result.i =
      eglMakeCurrent(reinterpret_cast<EGLDisplay>(
                         EglNativeValue(static_cast<VObject *>(args[0].ref))),
                     reinterpret_cast<EGLSurface>(
                         EglNativeValue(static_cast<VObject *>(args[1].ref))),
                     reinterpret_cast<EGLSurface>(
                         EglNativeValue(static_cast<VObject *>(args[2].ref))),
                     reinterpret_cast<EGLContext>(
                         EglNativeValue(static_cast<VObject *>(args[3].ref))));
  return result;
}

Value EglDestroyContext(VMState &, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  Value result{};
  if (n < 2)
    return result;
  result.i = eglDestroyContext(reinterpret_cast<EGLDisplay>(EglNativeValue(
                                   static_cast<VObject *>(args[0].ref))),
                               reinterpret_cast<EGLContext>(EglNativeValue(
                                   static_cast<VObject *>(args[1].ref))));
  SetEglNativeValue(static_cast<VObject *>(args[1].ref), 0);
  return result;
}

Value EglDestroySurface(VMState &state, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  Value result{};
  if (n < 2)
    return result;
  EGLSurface surface = reinterpret_cast<EGLSurface>(
      EglNativeValue(static_cast<VObject *>(args[1].ref)));
  state.guest.render.egl_window_surfaces.erase(surface);
  state.guest.render.egl_external_surfaces.erase(surface);
  result.i = eglDestroySurface(reinterpret_cast<EGLDisplay>(EglNativeValue(
                                   static_cast<VObject *>(args[0].ref))),
                               surface);
  SetEglNativeValue(static_cast<VObject *>(args[1].ref), 0);
  return result;
}

Value EglReleaseThread(VMState &, VObject *, const Value *, size_t n, bool *ok) {
  (void)n;
  *ok = true;
  Value result{};
  result.i = eglReleaseThread() ? 1 : 0;
  return result;
}

Value EglTerminate(VMState &state, VObject *, const Value *args, size_t n,
                   bool *ok) {
  *ok = true;
  Value result{};
  if (n < 1 || args[0].ref == nullptr)
    return result;
  result.i = eglTerminate(reinterpret_cast<EGLDisplay>(
      EglNativeValue(static_cast<VObject *>(args[0].ref))));
  state.guest.render.egl_window_surfaces.clear();
  state.guest.render.egl_gpu_surfaces.clear();
  state.guest.render.egl_external_surfaces.clear();
  SetEglNativeValue(static_cast<VObject *>(args[0].ref), 0);
  return result;
}

Value EglGetError(VMState &, VObject *, const Value *, size_t, bool *ok) {
  *ok = true;
  Value result{};
  result.i = eglGetError();
  return result;
}

Value EglSwapBuffers(VMState &state, VObject *, const Value *args, size_t n,
                     bool *ok) {
  *ok = true;
  Value result{};
  if (n < 2)
    return result;
  EGLSurface surface = reinterpret_cast<EGLSurface>(
      EglNativeValue(static_cast<VObject *>(args[1].ref)));
  result.i = eglSwapBuffers(reinterpret_cast<EGLDisplay>(EglNativeValue(
                                static_cast<VObject *>(args[0].ref))),
                            surface);
  auto mapped = state.guest.render.egl_window_surfaces.find(surface);
  if (mapped != state.guest.render.egl_window_surfaces.end() &&
      mapped->second != nullptr) {
    VObject *guest_surface = mapped->second;
    if (state.guest.render.egl_external_surfaces.find(surface) !=
        state.guest.render.egl_external_surfaces.end()) {
      return result;
    }
    VField *bitmap_field = FindInstanceField(guest_surface->klass, "mBitmap");
    VObject *bitmap = bitmap_field == nullptr
                          ? nullptr
                          : reinterpret_cast<VObject *>(GetRefField(
                                guest_surface, bitmap_field->offset));
    int32_t width = 0;
    int32_t height = 0;
    int32_t* pixels = nullptr;
    int32_t pixel_capacity = 0;
    if (bitmap != nullptr) {
      width = bitmap_pixels::Width(bitmap);
      height = bitmap_pixels::Height(bitmap);
      pixels = static_cast<int32_t*>(bitmap_pixels::Data(bitmap));
      pixel_capacity = bitmap_pixels::Capacity(bitmap);
    }
    if (width > 0 && height > 0 && width * height <= 16'777'216 &&
        pixels != nullptr && pixel_capacity >= width * height) {
      // 线程本地复用读回缓冲：避免每次 eglSwapBuffers 分配/释放整屏 10MB。
      static thread_local std::vector<uint8_t> rgba;
      rgba.resize(static_cast<size_t>(width) * height * 4);
      glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
#if defined(__aarch64__)
      // NEON 融合上下翻转 + RGBA->ARGB：16 像素/轮，替换逐像素标量循环
      // （1080x2337 整屏约 250 万像素，原实现每次 swap 单线程转换 10ms+）。
      for (int32_t y = 0; y < height; ++y) {
        const uint8_t* src_row =
            rgba.data() + static_cast<size_t>(height - 1 - y) * width * 4;
        uint8_t* dst_row =
            reinterpret_cast<uint8_t*>(pixels) + static_cast<size_t>(y) * width * 4;
        int32_t x = 0;
        for (; x + 16 <= width; x += 16) {
          uint8x16x4_t in = vld4q_u8(src_row + static_cast<size_t>(x) * 4);
          uint8x16x4_t out;
          out.val[0] = in.val[2];
          out.val[1] = in.val[1];
          out.val[2] = in.val[0];
          out.val[3] = in.val[3];
          vst4q_u8(dst_row + static_cast<size_t>(x) * 4, out);
        }
        for (; x < width; ++x) {
          const size_t source = static_cast<size_t>(x) * 4;
          const int32_t argb =
              (static_cast<int32_t>(src_row[source + 3]) << 24) |
              (static_cast<int32_t>(src_row[source]) << 16) |
              (static_cast<int32_t>(src_row[source + 1]) << 8) |
              static_cast<int32_t>(src_row[source + 2]);
          pixels[static_cast<size_t>(y) * width + x] = argb;
        }
      }
#else
      for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
          const size_t source =
              (static_cast<size_t>(height - 1 - y) * width + x) * 4;
          const int32_t argb = (static_cast<int32_t>(rgba[source + 3]) << 24) |
                               (static_cast<int32_t>(rgba[source]) << 16) |
                               (static_cast<int32_t>(rgba[source + 1]) << 8) |
                               static_cast<int32_t>(rgba[source + 2]);
          pixels[static_cast<size_t>(y) * width + x] = argb;
        }
      }
#endif
      RequestGuestLayout(state);
    }
  }
  return result;
}

Value GlesClearColor(VMState &, VObject *, const Value *args, size_t n,
                     bool *ok) {
  *ok = true;
  if (n < 4)
    return Value{};
  glClearColor(args[0].f, args[1].f, args[2].f, args[3].f);
  return Value{};
}

Value GlesClear(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 1)
    glClear(static_cast<GLbitfield>(args[0].i));
  return Value{};
}

Value GlesViewport(VMState &, VObject *, const Value *args, size_t n,
                   bool *ok) {
  *ok = true;
  if (n >= 4)
    glViewport(args[0].i, args[1].i, args[2].i, args[3].i);
  return Value{};
}

Value GlesCreateShader(VMState &, VObject *, const Value *args, size_t n,
                       bool *ok) {
  *ok = true;
  Value result{};
  if (n >= 1)
    result.i = glCreateShader(static_cast<GLenum>(args[0].i));
  return result;
}

Value GlesShaderSource(VMState &state, VObject *, const Value *args, size_t n,
                       bool *ok) {
  *ok = true;
  if (n < 2 || args[1].ref == nullptr)
    return Value{};
  const std::string source = Mutf8Arg(args[1]);
  const char *text = source.c_str();
  const GLint length = static_cast<GLint>(source.size());
  glShaderSource(static_cast<GLuint>(args[0].i), 1, &text, &length);
  (void)state;
  return Value{};
}

Value GlesCompileShader(VMState &, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  if (n >= 1)
    glCompileShader(static_cast<GLuint>(args[0].i));
  return Value{};
}

Value GlesGetShaderiv(VMState &, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  if (n < 4)
    return Value{};
  GLint value = 0;
  glGetShaderiv(static_cast<GLuint>(args[0].i), static_cast<GLenum>(args[1].i),
                &value);
  if (args[2].ref != nullptr) {
    WriteIntArray(static_cast<VArray *>(args[2].ref), args[3].i, value);
  }
  return Value{};
}

Value GlesCreateProgram(VMState &, VObject *, const Value *, size_t, bool *ok) {
  *ok = true;
  Value result{};
  result.i = glCreateProgram();
  return result;
}

Value GlesAttachShader(VMState &, VObject *, const Value *args, size_t n,
                       bool *ok) {
  *ok = true;
  if (n >= 2)
    glAttachShader(static_cast<GLuint>(args[0].i),
                   static_cast<GLuint>(args[1].i));
  return Value{};
}

Value GlesLinkProgram(VMState &, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  if (n >= 1)
    glLinkProgram(static_cast<GLuint>(args[0].i));
  return Value{};
}

Value GlesGetProgramiv(VMState &, VObject *, const Value *args, size_t n,
                       bool *ok) {
  *ok = true;
  if (n < 4)
    return Value{};
  GLint value = 0;
  glGetProgramiv(static_cast<GLuint>(args[0].i), static_cast<GLenum>(args[1].i),
                 &value);
  if (args[2].ref != nullptr) {
    WriteIntArray(static_cast<VArray *>(args[2].ref), args[3].i, value);
  }
  return Value{};
}

Value GlesUseProgram(VMState &, VObject *, const Value *args, size_t n,
                     bool *ok) {
  *ok = true;
  if (n >= 1)
    glUseProgram(static_cast<GLuint>(args[0].i));
  return Value{};
}

Value GlesReadPixels(VMState &, VObject *, const Value *args, size_t n,
                     bool *ok) {
  *ok = true;
  if (n < 7 || args[6].ref == nullptr)
    return Value{};
  VObject *buffer = static_cast<VObject *>(args[6].ref);
  int64_t address = 0;
  for (VClass *klass = buffer->klass; klass != nullptr && address == 0;
       klass = klass->super_class) {
    for (const VField &field : klass->instance_fields) {
      if (field.name == "address" && field.type_descriptor == "J") {
        address = GetLField(buffer, field.offset);
        break;
      }
    }
  }
  if (address == 0)
    return Value{};
  glReadPixels(args[0].i, args[1].i, args[2].i, args[3].i,
               static_cast<GLenum>(args[4].i), static_cast<GLenum>(args[5].i),
               reinterpret_cast<void *>(address));
  return Value{};
}

Value GlesGenTextures(VMState &, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr)
    return Value{};
  const int32_t count = args[0].i;
  if (count <= 0 || count > 1024)
    return Value{};
  std::vector<GLuint> ids(static_cast<size_t>(count), 0);
  glGenTextures(count, ids.data());
  VArray *array = static_cast<VArray *>(args[1].ref);
  for (int32_t i = 0; i < count; ++i) {
    WriteIntArray(array, args[2].i + i, static_cast<int32_t>(ids[i]));
  }
  return Value{};
}

Value GlesDeleteTextures(VMState &, VObject *, const Value *args, size_t n,
                         bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr)
    return Value{};
  const int32_t count = args[0].i;
  VArray *array = static_cast<VArray *>(args[1].ref);
  if (count <= 0 || count > 1024 || args[2].i < 0 ||
      args[2].i + count > array->length)
    return Value{};
  std::vector<GLuint> ids(static_cast<size_t>(count), 0);
  for (int32_t i = 0; i < count; ++i) {
    ids[static_cast<size_t>(i)] =
        static_cast<GLuint>(array->load_raw(args[2].i + i));
  }
  glDeleteTextures(count, ids.data());
  return Value{};
}

Value GlesBindTexture(VMState &, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  if (n >= 2)
    glBindTexture(static_cast<GLenum>(args[0].i),
                  static_cast<GLuint>(args[1].i));
  return Value{};
}

Value GlesActiveTexture(VMState &, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  if (n >= 1) glActiveTexture(static_cast<GLenum>(args[0].i));
  return Value{};
}

Value GlesTexParameteri(VMState &, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  if (n >= 3)
    glTexParameteri(static_cast<GLenum>(args[0].i),
                    static_cast<GLenum>(args[1].i), args[2].i);
  return Value{};
}

Value GlesTexImage2D(VMState &, VObject *, const Value *args, size_t n,
                     bool *ok) {
  *ok = true;
  if (n < 9)
    return Value{};
  void *pixels = nullptr;
  if (args[8].ref != nullptr) {
    VObject *buffer = reinterpret_cast<VObject *>(args[8].ref);
    int64_t address = 0;
    for (VClass *klass = buffer->klass; klass != nullptr && address == 0;
         klass = klass->super_class) {
      for (const VField &field : klass->instance_fields) {
        if (field.name == "address" && field.type_descriptor == "J") {
          address = GetLField(buffer, field.offset);
          break;
        }
      }
    }
    pixels = reinterpret_cast<void *>(address);
  }
  glTexImage2D(static_cast<GLenum>(args[0].i), args[1].i, args[2].i,
               args[3].i, args[4].i, args[5].i, static_cast<GLenum>(args[6].i),
               static_cast<GLenum>(args[7].i), pixels);
  return Value{};
}

Value GlesTexSubImage2D(VMState &, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  if (n < 9)
    return Value{};
  void *pixels = nullptr;
  if (args[8].ref != nullptr) {
    VObject *buffer = reinterpret_cast<VObject *>(args[8].ref);
    int64_t address = 0;
    for (VClass *klass = buffer->klass; klass != nullptr && address == 0;
         klass = klass->super_class) {
      for (const VField &field : klass->instance_fields) {
        if (field.name == "address" && field.type_descriptor == "J") {
          address = GetLField(buffer, field.offset);
          break;
        }
      }
    }
    pixels = reinterpret_cast<void *>(address);
  }
  glTexSubImage2D(static_cast<GLenum>(args[0].i), args[1].i, args[2].i,
                  args[3].i, args[4].i, args[5].i,
                  static_cast<GLenum>(args[6].i),
                  static_cast<GLenum>(args[7].i), pixels);
  return Value{};
}

Value GlesGetIntegerv(VMState &, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr)
    return Value{};
  GLint value = 0;
  glGetIntegerv(static_cast<GLenum>(args[0].i), &value);
  WriteIntArray(static_cast<VArray *>(args[1].ref), args[2].i, value);
  return Value{};
}

Value GlesBindFramebuffer(VMState &, VObject *, const Value *args, size_t n,
                          bool *ok) {
  *ok = true;
  if (n >= 2)
    glBindFramebuffer(static_cast<GLenum>(args[0].i),
                      static_cast<GLuint>(args[1].i));
  return Value{};
}

Value GlesFramebufferTexture2D(VMState &, VObject *, const Value *args,
                               size_t n, bool *ok) {
  *ok = true;
  if (n >= 5)
    glFramebufferTexture2D(static_cast<GLenum>(args[0].i),
                           static_cast<GLenum>(args[1].i),
                           static_cast<GLenum>(args[2].i),
                           static_cast<GLuint>(args[3].i), args[4].i);
  return Value{};
}

Value GlesGetShaderInfoLog(VMState &state, VObject *, const Value *args,
                           size_t n, bool *ok) {
  *ok = true;
  Value result{};
  if (n < 1) return result;
  char buffer[512] = {0};
  GLsizei length = 0;
  glGetShaderInfoLog(static_cast<GLuint>(args[0].i), sizeof(buffer), &length,
                     buffer);
  std::string value(buffer, static_cast<size_t>(std::max(0, static_cast<int>(length))));
  std::u16string utf16(value.begin(), value.end());
  result.ref = state.linker->AllocString(utf16);
  return result;
}

Value GlesGetProgramInfoLog(VMState &state, VObject *, const Value *args,
                            size_t n, bool *ok) {
  *ok = true;
  Value result{};
  if (n < 1) return result;
  char buffer[512] = {0};
  GLsizei length = 0;
  glGetProgramInfoLog(static_cast<GLuint>(args[0].i), sizeof(buffer), &length,
                      buffer);
  std::string value(buffer, static_cast<size_t>(std::max(0, static_cast<int>(length))));
  std::u16string utf16(value.begin(), value.end());
  result.ref = state.linker->AllocString(utf16);
  return result;
}

Value GlesDeleteShader(VMState &, VObject *, const Value *args, size_t n,
                       bool *ok) {
  *ok = true;
  if (n >= 1) glDeleteShader(static_cast<GLuint>(args[0].i));
  return Value{};
}

Value GlesDeleteProgram(VMState &, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  if (n >= 1) glDeleteProgram(static_cast<GLuint>(args[0].i));
  return Value{};
}

Value GlesGetError(VMState &, VObject *, const Value *, size_t, bool *ok) {
  *ok = true;
  Value result{};
  result.i = glGetError();
  return result;
}

Value GlesGetString(VMState &state, VObject *, const Value *args, size_t n,
                    bool *ok) {
  *ok = true;
  Value result{};
  if (n < 1)
    return result;
  const GLubyte *text = glGetString(static_cast<GLenum>(args[0].i));
  if (text == nullptr)
    return result;
  std::string value(reinterpret_cast<const char *>(text));
  std::u16string utf16(value.begin(), value.end());
  result.ref = state.linker->AllocString(utf16);
  return result;
}

} // namespace nestvm::runtime
