#include "framework/intrinsics/framework_gles.h"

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
#endif

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "framework/input/ui_bridge_input.h"
#include "framework/view_snapshot.h"
#include "core/class_linker.h"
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
  for (int32_t index = offset; index < array->length; ++index) {
    EGLint value = static_cast<int32_t>(array->load_raw(index));
    attributes.push_back(value);
    if (value == EGL_NONE)
      break;
  }
  if (attributes.empty() || attributes.back() != EGL_NONE)
    attributes.push_back(EGL_NONE);
  return attributes;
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
    VArray *pixels = nullptr;
    if (bitmap != nullptr) {
      if (VField *wf = FindInstanceField(bitmap->klass, "mWidth")) {
        width = GetIField(bitmap, wf->offset);
      }
      if (VField *hf = FindInstanceField(bitmap->klass, "mHeight")) {
        height = GetIField(bitmap, hf->offset);
      }
      if (VField *bf = FindInstanceField(bitmap->klass, "mBuffer")) {
        pixels = reinterpret_cast<VArray *>(GetRefField(bitmap, bf->offset));
      }
    }
    if (width > 0 && height > 0 && width * height <= 16'777'216 &&
        pixels != nullptr && pixels->length >= width * height) {
      std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
      glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
      for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
          const size_t source =
              (static_cast<size_t>(height - 1 - y) * width + x) * 4;
          const int32_t argb = (static_cast<int32_t>(rgba[source + 3]) << 24) |
                               (static_cast<int32_t>(rgba[source]) << 16) |
                               (static_cast<int32_t>(rgba[source + 1]) << 8) |
                               static_cast<int32_t>(rgba[source + 2]);
          // Bitmap.mBuffer 是 int[]（ARGB_8888，元素 4 字节），步长必须按 4 走。
          std::memcpy(pixels->data() + (static_cast<size_t>(y) * width + x) * 4,
                      &argb, sizeof(argb));
        }
      }
      state.guest.view.layout_requested = true;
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
