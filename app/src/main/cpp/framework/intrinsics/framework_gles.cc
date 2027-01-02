#include "framework/intrinsics/framework_gles.h"
#include "framework/intrinsics/framework_api/misc.h"

#if defined(__ANDROID__)
#include <EGL/egl.h>
#include <GLES3/gl3.h>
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
inline const char *eglQueryString(EGLDisplay, EGLint) { return ""; }
inline EGLBoolean eglGetConfigAttrib(EGLDisplay, EGLConfig, EGLint, EGLint *) { return 0; }
inline EGLBoolean eglGetConfigs(EGLDisplay, EGLConfig *, EGLint, EGLint *) { return 0; }
inline EGLBoolean eglQuerySurface(EGLDisplay, EGLSurface, EGLint, EGLint *) { return 0; }
inline EGLContext eglGetCurrentContext() { return nullptr; }
inline EGLDisplay eglGetCurrentDisplay() { return nullptr; }
inline EGLSurface eglGetCurrentSurface(EGLint) { return nullptr; }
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
inline void glGetFloatv(GLenum, GLfloat *) {}
inline void glGetBooleanv(GLenum, GLboolean *) {}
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
using GLsync = void *;
using GLuint64 = unsigned long long;
inline void glReadBuffer(GLenum) {}
inline void glFinish() {}
inline GLsync glFenceSync(GLenum, GLbitfield) { return nullptr; }
inline void glWaitSync(GLsync, GLbitfield, GLuint64) {}
inline void glDeleteSync(GLsync) {}
inline GLenum glCheckFramebufferStatus(GLenum) { return 0; }
inline void glUniform4fv(GLint, GLsizei, const GLfloat *) {}
inline void glUniformMatrix3fv(GLint, GLsizei, GLboolean, const GLfloat *) {}
inline void glUniformMatrix4fv(GLint, GLsizei, GLboolean, const GLfloat *) {}
inline void glUniform4f(GLint, GLfloat, GLfloat, GLfloat, GLfloat) {}
inline void glUniform3f(GLint, GLfloat, GLfloat, GLfloat) {}
inline void glUniform2f(GLint, GLfloat, GLfloat) {}
inline void glUniform1f(GLint, GLfloat) {}
inline void glPixelStorei(GLenum, GLint) {}
inline void glBlendFunc(GLenum, GLenum) {}
inline void glDisable(GLenum) {}
inline void glEnable(GLenum) {}
inline void glFlush() {}
inline void glGenerateMipmap(GLenum) {}
inline void glBindRenderbuffer(GLenum, GLuint) {}
inline void glRenderbufferStorage(GLenum, GLenum, GLsizei, GLsizei) {}
inline void glGenRenderbuffers(GLsizei, GLuint *) {}
inline void glDeleteRenderbuffers(GLsizei, const GLuint *) {}
inline void glFramebufferRenderbuffer(GLenum, GLenum, GLenum, GLuint) {}
inline void glDrawElements(GLenum, GLsizei, GLenum, const void *) {}
inline void glBufferSubData(GLenum, long, long, const void *) {}
inline void glValidateProgram(GLuint) {}
inline void glUniform1fv(GLint, GLsizei, const GLfloat *) {}
inline void glUniform2fv(GLint, GLsizei, const GLfloat *) {}
inline void glUniform3fv(GLint, GLsizei, const GLfloat *) {}
#endif

#include <algorithm>
#include <cstring>
#include <unistd.h>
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
#include "core/surface_texture_bridge.h"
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

void WriteFloatArray(VArray *array, int32_t offset, float value) {
  if (array == nullptr || offset < 0 || offset >= array->length)
    return;
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  array->store_raw(offset, bits);
}

void WriteBooleanArray(VArray *array, int32_t offset, bool value) {
  if (array == nullptr || offset < 0 || offset >= array->length)
    return;
  array->store_raw(offset, value ? 1u : 0u);
}

float ReadFloatArray(VArray *array, int32_t index) {
  if (array == nullptr || index < 0 || index >= array->length) return 0.0f;
  uint32_t bits = array->load_raw(index);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

void *BufferAddress(VObject *buffer) {
  if (buffer == nullptr) return nullptr;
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
  return reinterpret_cast<void *>(address);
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
      args[6].ref == nullptr) {
    return result;
  }
  std::vector<EGLint> attributes =
      ReadEglAttributes(static_cast<VArray *>(args[1].ref), args[2].i);
  constexpr int32_t kMaxConfigs = 128;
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
  VArray *output = args[3].ref != nullptr ? static_cast<VArray *>(args[3].ref) : nullptr;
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
  // EGL spec: num_config 返回匹配配置总数，与本次是否写出数组无关；
  // 两段式调用先传 configs=null/config_size=0 探测总数，必须得到真实 count。
  WriteIntArray(static_cast<VArray *>(args[6].ref), args[7].i, count);
  return result;
}


namespace {

constexpr GLenum kGuestTextureExternalOes = 0x8D65u;

GLenum NormalizeGuestTextureTarget(GLenum target) {
  return target == kGuestTextureExternalOes ? static_cast<GLenum>(GL_TEXTURE_2D)
                                             : target;
}

std::string NormalizeExternalTextureShader(std::string source) {
  if (source.find("GL_OES_EGL_image_external") == std::string::npos &&
      source.find("samplerExternalOES") == std::string::npos) {
    return source;
  }
  std::string out;
  out.reserve(source.size());
  size_t pos = 0;
  while (pos < source.size()) {
    size_t line_end = source.find('\n', pos);
    if (line_end == std::string::npos) line_end = source.size();
    std::string line = source.substr(pos, line_end - pos);
    if (line.find("GL_OES_EGL_image_external") == std::string::npos) {
      out.append(line);
      if (line_end < source.size()) out.push_back('\n');
    } else if (line_end < source.size()) {
      out.push_back('\n');
    }
    pos = line_end + 1;
  }
  const std::string token = "samplerExternalOES";
  size_t at = 0;
  while ((at = out.find(token, at)) != std::string::npos) {
    out.replace(at, token.size(), "sampler2D");
    at += 9;
  }
  return out;
}

std::atomic<int> g_st_uploaded{0};

void UploadSurfaceTextureFrameIfDirty(GLuint tex_name) {
  static thread_local std::vector<uint32_t> argb;
  int width = 0;
  int height = 0;
  if (!nestvm::runtime::CopyDirtySurfaceTextureFrame(
          static_cast<int>(tex_name), &argb, &width, &height)) {
    return;
  }
  static thread_local std::vector<uint8_t> rgba;
  const size_t bytes = static_cast<size_t>(width) * height * 4;
  rgba.resize(bytes);
  // Bitmap 内存是 ARGB_8888 小端（B,G,R,A），GLES 纹理源按 RGBA 字节序上传。
  for (int32_t y = 0; y < height; ++y) {
    const uint32_t* src_row = argb.data() + static_cast<size_t>(y) * width;
    uint8_t* dst_row = rgba.data() + static_cast<size_t>(y) * width * 4;
    for (int32_t x = 0; x < width; ++x) {
      const uint32_t c = src_row[x];
      dst_row[x * 4 + 0] = static_cast<uint8_t>((c >> 16) & 0xFF);
      dst_row[x * 4 + 1] = static_cast<uint8_t>((c >> 8) & 0xFF);
      dst_row[x * 4 + 2] = static_cast<uint8_t>(c & 0xFF);
      dst_row[x * 4 + 3] = static_cast<uint8_t>((c >> 24) & 0xFF);
    }
  }
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, rgba.data());
  g_st_uploaded.store(1, std::memory_order_relaxed);
  {
    static std::atomic<int> udbg{0};
    const int seq = udbg.fetch_add(1);
    if ((seq % 100) == 0) {
      const uint8_t *p0 = rgba.data() + (static_cast<size_t>(height / 2) * width + width / 2) * 4;
      const uint8_t *p1 = rgba.data() + (static_cast<size_t>(height / 4) * width + width / 4) * 4;
      __android_log_print(ANDROID_LOG_INFO, "NestVmUpDbg",
                          "seq=%d tex=%u wh=%dx%d mid=%u,%u,%u,%u q=%u,%u,%u,%u",
                          seq, tex_name, width, height,
                          p0[0], p0[1], p0[2], p0[3], p1[0], p1[1], p1[2], p1[3]);
      if (true) {
        FILE *f = std::fopen("/data/data/com.bench.vmhost/files/uframe.rgba", "wb");
        if (f != nullptr) {
          std::fwrite(rgba.data(), 1, bytes, f);
          std::fclose(f);
        }
      }
    }
  }
}

}  // namespace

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
  // EGL10 旧路径传入 SurfaceHolder（SurfaceView.getHolder()）而非 Surface；
  // AOSP EGL 实现同样接受 SurfaceHolder 并落到其当前 Surface。先解包，
  // 否则拿不到 mSurfaceTexture/mBitmap，只能回落 1x1 pbuffer。
  if (FindInstanceField(guest_surface->klass, "mBitmap") == nullptr &&
      FindInstanceField(guest_surface->klass, "mSurfaceTexture") == nullptr) {
    Value surface_value{};
    nestvm::runtime::VirtualCallPolicy read_policy{
        false, nestvm::runtime::VirtualCallFailure::kReturnFalse};
    if (InvokeVirtualByName(state, guest_surface, "getSurface", {},
                            "Landroid/view/Surface;", nullptr, 0,
                            &surface_value, read_policy) &&
        surface_value.ref != nullptr) {
      guest_surface = reinterpret_cast<VObject *>(surface_value.ref);
    }
  }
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
    const uint32_t surface_texture_id =
        nestvm::framework::GuestStableObjectId(state, surface_texture);
    native_window = nestvm::bridge::FindExternalNativeWindow(surface_texture_id);
    if (native_window == nullptr) {
      // SurfaceView 的 surfaceCreated 异步派发，宿主侧按稳定 id 注册窗口可能
      // 稍晚到达；等待短暂窗口避免永久落到 1x1 pbuffer。
      native_window =
          nestvm::bridge::WaitExternalNativeWindow(surface_texture_id, 1500);
    }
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
  EGLDisplay display = reinterpret_cast<EGLDisplay>(
      EglNativeValue(static_cast<VObject *>(args[0].ref)));
  EGLSurface draw = reinterpret_cast<EGLSurface>(
      EglNativeValue(static_cast<VObject *>(args[1].ref)));
  EGLSurface read = reinterpret_cast<EGLSurface>(
      EglNativeValue(static_cast<VObject *>(args[2].ref)));
  EGLContext context = reinterpret_cast<EGLContext>(
      EglNativeValue(static_cast<VObject *>(args[3].ref)));
  result.i = eglMakeCurrent(display, draw, read, context);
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
      {
        static std::atomic<int> edbg{0};
        const int seq = edbg.fetch_add(1);
        if (seq < 8 || seq == 60) {
          GLint vp[4] = {0, 0, 0, 0};
          glGetIntegerv(GL_VIEWPORT, vp);
          const uint8_t *p0 = reinterpret_cast<const uint8_t *>(pixels + static_cast<size_t>(height / 2) * width + width / 2);
          const uint8_t *p1 = reinterpret_cast<const uint8_t *>(pixels + static_cast<size_t>(height / 4) * width + width / 4);
          __android_log_print(ANDROID_LOG_INFO, "NestVmEFrameDbg",
                              "seq=%d wh=%dx%d vp=%d,%d,%d,%d mid=%u,%u,%u,%u q=%u,%u,%u,%u",
                              seq, width, height, vp[0], vp[1], vp[2], vp[3],
                              p0[0], p0[1], p0[2], p0[3],
                              p1[0], p1[1], p1[2], p1[3]);
          if (seq == 60) {
            FILE *f = std::fopen("/data/data/com.bench.vmhost/files/eframe.argb", "wb");
            if (f != nullptr) {
              std::fwrite(pixels, 4, static_cast<size_t>(width) * height, f);
              std::fclose(f);
            }
          }
        }
      }
      RequestGuestLayout(state);
    }
  }
  return result;
}

Value GlesFlush(VMState &, VObject *, const Value *, size_t, bool *ok) {
  *ok = true;
  glFlush();
  return Value{};
}

Value GlesUniform1fv(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4 || args[1].ref == nullptr) return Value{};
  VArray *value = static_cast<VArray *>(args[1].ref);
  const int32_t count = args[2].i;
  const int32_t offset = args[3].i;
  std::vector<GLfloat> values(static_cast<size_t>(std::max(0, count)));
  for (int32_t i = 0; i < count; i++) values[static_cast<size_t>(i)] = ReadFloatArray(value, offset + i);
  glUniform1fv(args[0].i, count, values.data());
  return Value{};
}

Value GlesUniform2fv(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4 || args[1].ref == nullptr) return Value{};
  VArray *value = static_cast<VArray *>(args[1].ref);
  const int32_t count = args[2].i;
  const int32_t offset = args[3].i;
  std::vector<GLfloat> values(static_cast<size_t>(std::max(0, count)) * 2);
  for (int32_t i = 0; i < count * 2; i++) values[static_cast<size_t>(i)] = ReadFloatArray(value, offset + i);
  glUniform2fv(args[0].i, count, values.data());
  return Value{};
}

Value GlesUniform3fv(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4 || args[1].ref == nullptr) return Value{};
  VArray *value = static_cast<VArray *>(args[1].ref);
  const int32_t count = args[2].i;
  const int32_t offset = args[3].i;
  std::vector<GLfloat> values(static_cast<size_t>(std::max(0, count)) * 3);
  for (int32_t i = 0; i < count * 3; i++) values[static_cast<size_t>(i)] = ReadFloatArray(value, offset + i);
  glUniform3fv(args[0].i, count, values.data());
  return Value{};
}

Value GlesGenerateMipmap(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) glGenerateMipmap(static_cast<GLenum>(args[0].i));
  return Value{};
}

Value GlesBindRenderbuffer(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 2) glBindRenderbuffer(static_cast<GLenum>(args[0].i), static_cast<GLuint>(args[1].i));
  return Value{};
}

Value GlesRenderbufferStorage(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 4)
    glRenderbufferStorage(static_cast<GLenum>(args[0].i), static_cast<GLenum>(args[1].i),
                          args[2].i, args[3].i);
  return Value{};
}

Value GlesGenRenderbuffers(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) return Value{};
  const int32_t count = args[0].i;
  if (count <= 0 || count > 1024) return Value{};
  std::vector<GLuint> ids(static_cast<size_t>(count), 0);
  glGenRenderbuffers(count, ids.data());
  VArray *array = static_cast<VArray *>(args[1].ref);
  for (int32_t i = 0; i < count; i++) WriteIntArray(array, args[2].i + i, static_cast<int32_t>(ids[i]));
  return Value{};
}

Value GlesDeleteRenderbuffers(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) return Value{};
  const int32_t count = args[0].i;
  VArray *array = static_cast<VArray *>(args[1].ref);
  if (count <= 0 || count > 1024 || args[2].i < 0 || args[2].i + count > array->length)
    return Value{};
  std::vector<GLuint> ids(static_cast<size_t>(count), 0);
  for (int32_t i = 0; i < count; i++)
    ids[static_cast<size_t>(i)] = static_cast<GLuint>(array->load_raw(args[2].i + i));
  glDeleteRenderbuffers(count, ids.data());
  return Value{};
}

Value GlesFramebufferRenderbuffer(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 4)
    glFramebufferRenderbuffer(static_cast<GLenum>(args[0].i), static_cast<GLenum>(args[1].i),
                              static_cast<GLenum>(args[2].i), static_cast<GLuint>(args[3].i));
  return Value{};
}

Value GlesDrawElements(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4) return Value{};
  VObject *indices = args[3].ref != nullptr ? reinterpret_cast<VObject *>(args[3].ref) : nullptr;
  glDrawElements(static_cast<GLenum>(args[0].i), args[1].i, static_cast<GLenum>(args[2].i),
                 BufferAddress(indices));
  return Value{};
}

Value GlesDrawElementsOffset(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4) return Value{};
  glDrawElements(static_cast<GLenum>(args[0].i), args[1].i, static_cast<GLenum>(args[2].i),
                 reinterpret_cast<void *>(static_cast<uintptr_t>(static_cast<uint32_t>(args[3].i))));
  return Value{};
}

Value GlesBufferSubDataInt(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4) return Value{};
  VObject *buffer = args[3].ref != nullptr ? reinterpret_cast<VObject *>(args[3].ref) : nullptr;
  glBufferSubData(static_cast<GLenum>(args[0].i), static_cast<GLintptr>(args[1].i),
                  static_cast<GLsizeiptr>(args[2].i), BufferAddress(buffer));
  return Value{};
}

Value GlesVertexAttribPointerOffset(VMState &, VObject *, const Value *args, size_t n,
                                    bool *ok) {
  *ok = true;
  if (n < 6) return Value{};
  glVertexAttribPointer(static_cast<GLuint>(args[0].i), args[1].i,
                        static_cast<GLenum>(args[2].i), args[3].i != 0,
                        args[4].i,
                        reinterpret_cast<void *>(static_cast<uintptr_t>(
                            static_cast<uint32_t>(args[5].i))));
  return Value{};
}

Value GlesBufferSubData(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4) return Value{};
  VObject *buffer = args[3].ref != nullptr ? reinterpret_cast<VObject *>(args[3].ref) : nullptr;
  glBufferSubData(static_cast<GLenum>(args[0].i), static_cast<GLintptr>(args[1].l),
                  static_cast<GLsizeiptr>(args[2].l), BufferAddress(buffer));
  return Value{};
}

Value GlesValidateProgram(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) glValidateProgram(static_cast<GLuint>(args[0].i));
  return Value{};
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
  if (n >= 1) {
    result.i = glCreateShader(static_cast<GLenum>(args[0].i));
  }
  return result;
}

Value GlesShaderSource(VMState &state, VObject *, const Value *args, size_t n,
                       bool *ok) {
  *ok = true;
  if (n < 2 || args[1].ref == nullptr)
    return Value{};
  const std::string source =
      NormalizeExternalTextureShader(Mutf8Arg(args[1]));
  const char *text = source.c_str();
  const GLint length = static_cast<GLint>(source.size());
  glShaderSource(static_cast<GLuint>(args[0].i), 1, &text, &length);
  {
    static std::mutex sm;
    static int sn = 0;
    std::lock_guard<std::mutex> lk(sm);
    if (sn < 40) {
      ++sn;
      FILE *f = std::fopen("/data/data/com.bench.vmhost/files/shaders.txt", "a");
      if (f) { std::fprintf(f, "=== shader %d id=%d type=%d ===\n%s\n", sn, args[0].i, args[1].i, text); std::fclose(f); }
    }
  }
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
  {
    static std::atomic<int> ldbg{0};
    if (ldbg.fetch_add(1) < 30) {
      GLuint prog = static_cast<GLuint>(args[0].i);
      GLint linked = 0, na = 0, nu = 0;
      glGetProgramiv(prog, 0x8B82, &linked);
      glGetProgramiv(prog, 0x8B89, &na);
      glGetProgramiv(prog, 0x8B86, &nu);
      FILE *f = std::fopen("/data/data/com.bench.vmhost/files/programs.txt", "a");
      if (f) {
        std::fprintf(f, "=== program %u linked=%d attrs=%d uniforms=%d ===\n", prog, linked, na, nu);
        for (GLint i = 0; i < na; i++) {
          char nb[128] = {0}; GLsizei len = 0; GLint sz = 0; GLenum ty = 0;
          glGetActiveAttrib(prog, i, sizeof(nb), &len, &sz, &ty, nb);
          std::fprintf(f, "  attr %s loc=%d size=%d type=0x%x\n", nb, glGetAttribLocation(prog, nb), sz, ty);
        }
        for (GLint i = 0; i < nu; i++) {
          char nb[128] = {0}; GLsizei len = 0; GLint sz = 0; GLenum ty = 0;
          glGetActiveUniform(prog, i, sizeof(nb), &len, &sz, &ty, nb);
          std::fprintf(f, "  unif %s loc=%d size=%d type=0x%x\n", nb, glGetUniformLocation(prog, nb), sz, ty);
        }
        GLint nsh = 0; GLuint sh[4] = {0};
        glGetAttachedShaders(prog, 4, &nsh, sh);
        for (GLint i = 0; i < nsh && i < 4; i++) {
          int slen = 0; glGetShaderiv(sh[i], 0x8B84, &slen);
          std::string src(static_cast<size_t>(std::max(0, slen)) + 1, '\0');
          GLsizei got = 0;
          glGetShaderSource(sh[i], static_cast<GLsizei>(src.size()), &got, src.data());
          src.resize(static_cast<size_t>(std::max(0, got)));
          std::fprintf(f, "--- shader %u len=%d ---\n%s\n", sh[i], slen, src.c_str());
        }
        std::fclose(f);
      }
    }
  }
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
  if (g_st_uploaded.load(std::memory_order_relaxed)) {
    static std::atomic<int> udbg{0};
    if (udbg.fetch_add(1) < 20) __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg", "useProgram %d", args[0].i);
  }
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
  if (n >= 2) {
    const GLenum target =
        NormalizeGuestTextureTarget(static_cast<GLenum>(args[0].i));
    const GLuint texture = static_cast<GLuint>(args[1].i);
    glBindTexture(target, texture);
    if (g_st_uploaded.load(std::memory_order_relaxed)) {
      static std::atomic<int> bdbg{0};
      if (bdbg.fetch_add(1) < 24) __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg", "bindTex unitTarget=0x%x -> tex=%u", args[0].i, texture);
    }
    if (target == GL_TEXTURE_2D) {
      UploadSurfaceTextureFrameIfDirty(texture);
    }
  }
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
  if (n >= 3) {
    glTexParameteri(NormalizeGuestTextureTarget(static_cast<GLenum>(args[0].i)),
                    static_cast<GLenum>(args[1].i), args[2].i);
    if (g_st_uploaded.load(std::memory_order_relaxed)) {
      static std::atomic<int> tpdbg{0};
      if (tpdbg.fetch_add(1) < 24)
        __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg", "texParam target=0x%x pname=0x%x param=0x%x", args[0].i, args[1].i, args[2].i);
    }
  }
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
  if (result.i != 0) {
    static std::atomic<int> err_log_n{0};
    if (err_log_n.fetch_add(1) < 24) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmGlErr",
                          "glGetError=0x%x tid=%d", result.i,
                          static_cast<int>(::gettid()));
    }
  }
  return result;
}

Value GlesReadBuffer(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) glReadBuffer(static_cast<GLenum>(args[0].i));
  return Value{};
}

Value GlesFinish(VMState &, VObject *, const Value *, size_t, bool *ok) {
  *ok = true;
  glFinish();
  return Value{};
}

Value GlesFenceSync(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  Value result{};
  if (n >= 2) {
    GLsync sync = glFenceSync(static_cast<GLenum>(args[0].i),
                              static_cast<GLbitfield>(args[1].i));
    result.l = static_cast<int64_t>(reinterpret_cast<uintptr_t>(sync));
  }
  return result;
}

Value GlesWaitSync(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 3) {
    glWaitSync(reinterpret_cast<GLsync>(static_cast<uintptr_t>(args[0].l)),
               static_cast<GLbitfield>(args[1].i),
               static_cast<GLuint64>(args[2].l));
  }
  return Value{};
}

Value GlesDeleteSync(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) {
    glDeleteSync(reinterpret_cast<GLsync>(static_cast<uintptr_t>(args[0].l)));
  }
  return Value{};
}

Value GlesBufferDataInt(VMState &, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  if (n < 4) return Value{};
  VObject *buffer = args[2].ref != nullptr
                        ? reinterpret_cast<VObject *>(args[2].ref) : nullptr;
  glBufferData(static_cast<GLenum>(args[0].i),
               static_cast<GLsizeiptr>(args[1].i), BufferAddress(buffer),
               static_cast<GLenum>(args[3].i));
  return Value{};
}

Value GlesReadPixelsOffset(VMState &, VObject *, const Value *args, size_t n,
                           bool *ok) {
  *ok = true;
  if (n < 7) return Value{};
  glReadPixels(args[0].i, args[1].i, args[2].i, args[3].i,
               static_cast<GLenum>(args[4].i), static_cast<GLenum>(args[5].i),
               reinterpret_cast<void *>(static_cast<intptr_t>(args[6].i)));
  return Value{};
}

Value GlesMapBufferRange(VMState &, VObject *, const Value *, size_t, bool *ok) {
  *ok = true;
  return Value{};
}

Value GlesUnmapBuffer(VMState &, VObject *, const Value *, size_t, bool *ok) {
  *ok = true;
  Value result{};
  result.i = 1;
  return result;
}

Value GlesGetAttribLocation(VMState &, VObject *, const Value *args, size_t n,
                           bool *ok) {
  *ok = true;
  Value result{};
  if (n < 2 || args[1].ref == nullptr) return result;
  const std::string name = Mutf8Arg(args[1]);
  result.i = glGetAttribLocation(static_cast<GLuint>(args[0].i), name.c_str());
  return result;
}

Value GlesGetUniformLocation(VMState &, VObject *, const Value *args, size_t n,
                             bool *ok) {
  *ok = true;
  Value result{};
  if (n < 2 || args[1].ref == nullptr) return result;
  const std::string name = Mutf8Arg(args[1]);
  result.i = glGetUniformLocation(static_cast<GLuint>(args[0].i), name.c_str());
  return result;
}

Value GlesUniform1i(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 2) glUniform1i(args[0].i, args[1].i);
  if (g_st_uploaded.load(std::memory_order_relaxed)) {
    static std::atomic<int> idbg{0};
    if (idbg.fetch_add(1) < 20) __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg", "uniform1i loc=%d v=%d", n>=2?args[0].i:-1, n>=2?args[1].i:-1);
  }
  return Value{};
}

Value GlesUniform1f(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 2) glUniform1f(args[0].i, args[1].f);
  return Value{};
}

Value GlesUniform2f(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 3) glUniform2f(args[0].i, args[1].f, args[2].f);
  return Value{};
}

Value GlesUniform3f(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 4) glUniform3f(args[0].i, args[1].f, args[2].f, args[3].f);
  return Value{};
}

Value GlesUniform4f(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 5) glUniform4f(args[0].i, args[1].f, args[2].f, args[3].f, args[4].f);
  return Value{};
}

Value GlesUniform4fv(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4 || args[1].ref == nullptr) return Value{};
  VArray *value = static_cast<VArray *>(args[1].ref);
  const int32_t count = args[2].i;
  const int32_t offset = args[3].i;
  std::vector<GLfloat> values(static_cast<size_t>(std::max(0, count)) * 4);
  for (int32_t i = 0; i < count * 4; i++) {
    values[static_cast<size_t>(i)] = ReadFloatArray(value, offset + i);
  }
  glUniform4fv(args[0].i, count, values.data());
  return Value{};
}

Value GlesUniformMatrix4fv(VMState &, VObject *, const Value *args, size_t n,
                           bool *ok) {
  *ok = true;
  if (n < 5 || args[3].ref == nullptr) return Value{};
  VArray *value = static_cast<VArray *>(args[3].ref);
  const int32_t count = args[1].i;
  const int32_t offset = args[4].i;
  std::vector<GLfloat> values(static_cast<size_t>(std::max(0, count)) * 16);
  for (int32_t i = 0; i < count * 16; i++) {
    values[static_cast<size_t>(i)] = ReadFloatArray(value, offset + i);
  }
  if (g_st_uploaded.load(std::memory_order_relaxed)) {
    static std::atomic<int> mdbg{0};
    if (mdbg.fetch_add(1) < 20 && values.size() >= 16) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg",
                          "mat4 loc=%d cnt=%d tr=%d v=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
                          args[0].i, count, args[2].i,
                          values[0],values[1],values[2],values[3],values[4],values[5],values[6],values[7],
                          values[8],values[9],values[10],values[11],values[12],values[13],values[14],values[15]);
    }
  }
  glUniformMatrix4fv(args[0].i, count, args[2].i != 0 ? GL_TRUE : GL_FALSE,
                     values.data());
  return Value{};
}

Value GlesUniformMatrix3fv(VMState &, VObject *, const Value *args, size_t n,
                           bool *ok) {
  *ok = true;
  if (n < 5 || args[3].ref == nullptr) return Value{};
  VArray *value = static_cast<VArray *>(args[3].ref);
  const int32_t count = args[1].i;
  const int32_t offset = args[4].i;
  std::vector<GLfloat> values(static_cast<size_t>(std::max(0, count)) * 9);
  for (int32_t i = 0; i < count * 9; i++) {
    values[static_cast<size_t>(i)] = ReadFloatArray(value, offset + i);
  }
  glUniformMatrix3fv(args[0].i, count, args[2].i != 0 ? GL_TRUE : GL_FALSE,
                     values.data());
  return Value{};
}

Value GlesEnable(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) glEnable(static_cast<GLenum>(args[0].i));
  return Value{};
}

Value GlesDisable(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) glDisable(static_cast<GLenum>(args[0].i));
  return Value{};
}

Value GlesBlendFunc(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 2)
    glBlendFunc(static_cast<GLenum>(args[0].i), static_cast<GLenum>(args[1].i));
  return Value{};
}

Value GlesPixelStorei(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 2) glPixelStorei(static_cast<GLenum>(args[0].i), args[1].i);
  return Value{};
}

Value GlesVertexAttribPointer(VMState &, VObject *, const Value *args, size_t n,
                              bool *ok) {
  *ok = true;
  if (n < 6) return Value{};
  VObject *buffer = args[5].ref != nullptr
                        ? reinterpret_cast<VObject *>(args[5].ref) : nullptr;
  void *ptr = BufferAddress(buffer);
  if (ptr == nullptr && args[5].ref != nullptr && n >= 7) {
    // FloatBuffer/Buffer 也有 position/limit 状态；老实现用整数值型地址参数时兼容
    ptr = reinterpret_cast<void *>(static_cast<uintptr_t>(args[5].i));
  }
  if (g_st_uploaded.load(std::memory_order_relaxed)) {
    static std::atomic<int> adbg{0};
    if (adbg.fetch_add(1) < 20) {
      int pos = -1;
      if (buffer != nullptr && buffer->klass) {
        if (VField *pf = FindInstanceField(buffer->klass, "position")) pos = GetIField(buffer, pf->offset);
      }
      float fv[8] = {0};
      if (ptr != nullptr) std::memcpy(fv, ptr, sizeof(fv));
      GLint prog = 0; glGetIntegerv(0x8B8D, &prog);
      __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg",
                          "attr idx=%d size=%d type=0x%x stride=%d ptr=%p cls=%s pos=%d prog=%d f=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
                          args[0].i, args[1].i, args[2].i, args[4].i, ptr,
                          buffer && buffer->klass ? buffer->klass->descriptor.c_str() : "null", pos, (int)prog,
                          fv[0], fv[1], fv[2], fv[3], fv[4], fv[5], fv[6], fv[7]);
    }
  }
  glVertexAttribPointer(static_cast<GLuint>(args[0].i), args[1].i,
                        static_cast<GLenum>(args[2].i),
                        args[3].i != 0 ? GL_TRUE : GL_FALSE, args[4].i, ptr);
  return Value{};
}

Value GlesEnableVertexAttribArray(VMState &, VObject *, const Value *args,
                                  size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) glEnableVertexAttribArray(static_cast<GLuint>(args[0].i));
  return Value{};
}

Value GlesDisableVertexAttribArray(VMState &, VObject *, const Value *args,
                                   size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) glDisableVertexAttribArray(static_cast<GLuint>(args[0].i));
  return Value{};
}

Value GlesGenBuffers(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) return Value{};
  const int32_t count = args[0].i;
  if (count <= 0 || count > 1024) return Value{};
  std::vector<GLuint> ids(static_cast<size_t>(count), 0);
  glGenBuffers(count, ids.data());
  VArray *array = static_cast<VArray *>(args[1].ref);
  for (int32_t i = 0; i < count; i++) {
    WriteIntArray(array, args[2].i + i, static_cast<int32_t>(ids[i]));
  }
  return Value{};
}

Value GlesDeleteBuffers(VMState &, VObject *, const Value *args, size_t n,
                        bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) return Value{};
  const int32_t count = args[0].i;
  VArray *array = static_cast<VArray *>(args[1].ref);
  if (count <= 0 || count > 1024 || args[2].i < 0 ||
      args[2].i + count > array->length)
    return Value{};
  std::vector<GLuint> ids(static_cast<size_t>(count), 0);
  for (int32_t i = 0; i < count; i++) {
    ids[static_cast<size_t>(i)] =
        static_cast<GLuint>(array->load_raw(args[2].i + i));
  }
  glDeleteBuffers(count, ids.data());
  return Value{};
}

Value GlesBindBuffer(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 2)
    glBindBuffer(static_cast<GLenum>(args[0].i), static_cast<GLuint>(args[1].i));
  return Value{};
}

Value GlesBufferData(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n < 4) return Value{};
  VObject *buffer = args[2].ref != nullptr
                        ? reinterpret_cast<VObject *>(args[2].ref) : nullptr;
  glBufferData(static_cast<GLenum>(args[0].i),
               static_cast<GLsizeiptr>(args[1].l), BufferAddress(buffer),
               static_cast<GLenum>(args[3].i));
  return Value{};
}

Value GlesDrawArrays(VMState &, VObject *, const Value *args, size_t n, bool *ok) {
  *ok = true;
  if (n >= 3) {
    static std::atomic<int> pdbg{0};
    if (g_st_uploaded.load(std::memory_order_relaxed) && pdbg.fetch_add(1) < 8) {
      void *dp0 = nullptr, *dp1 = nullptr;
      glGetVertexAttribPointerv(0, 0x8645, &dp0);
      glGetVertexAttribPointerv(1, 0x8645, &dp1);
      float v0[8] = {0}, v1[8] = {0};
      if (dp0) std::memcpy(v0, dp0, sizeof(v0));
      if (dp1) std::memcpy(v1, dp1, sizeof(v1));
      GLint prog = 0; glGetIntegerv(0x8B8D, &prog);
      __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg",
                          "preDraw prog=%d a0=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f a1=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
                          (int)prog,
                          v0[0],v0[1],v0[2],v0[3],v0[4],v0[5],v0[6],v0[7],
                          v1[0],v1[1],v1[2],v1[3],v1[4],v1[5],v1[6],v1[7]);
    }
    glDrawArrays(static_cast<GLenum>(args[0].i), args[1].i, args[2].i);
  }
  if (g_st_uploaded.load(std::memory_order_relaxed)) {
    static std::atomic<int> ddbg{0};
    if (ddbg.fetch_add(1) < 20) {
      GLint prog = 0, fb = 0, vp[4] = {0,0,0,0}, tex = 0, active = 0, ws = 0, wt = 0, minf = 0, magf = 0;
      glGetIntegerv(0x8B8D, &prog); glGetIntegerv(0x8CA6, &fb); glGetIntegerv(0x0BA2, vp);
      glGetIntegerv(0x84E0, &active); glGetIntegerv(0x8069, &tex);
      glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, &ws);
      glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, &wt);
      glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &minf);
      glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &magf);
      if (g_st_uploaded.load(std::memory_order_relaxed)) {
        static std::atomic<int> wrapdbg{0};
        if (wrapdbg.fetch_add(1) < 6) __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg", "texState tex=%d wrapS=0x%x wrapT=0x%x min=0x%x mag=0x%x", (int)tex, (unsigned)ws, (unsigned)wt, (unsigned)minf, (unsigned)magf);
      }
      uint8_t px[12] = {0};
      if (vp[2] > 8 && vp[3] > 8) {
        for (int i = 0; i < 3; ++i)
          glReadPixels(vp[0] + vp[2]/3, vp[1] + vp[3]*(i+1)/4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px + i*4);
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg", "drawArrays mode=%d count=%d prog=%d fb=%d vp=%d,%d,%d,%d tex=%d active=0x%x p1=%u,%u,%u p2=%u,%u,%u p3=%u,%u,%u err=0x%x",
                          args[0].i, args[2].i, (int)prog, (int)fb, vp[0],vp[1],vp[2],vp[3], (int)tex, (unsigned)active,
                          px[0],px[1],px[2], px[4],px[5],px[6], px[8],px[9],px[10], glGetError());
      if (g_st_uploaded.load(std::memory_order_relaxed) && vp[2] > 8 && vp[3] > 8) {
        static std::atomic<int> fdumpn{0};
        const int fdn = fdumpn.fetch_add(1);
        if (fdn == 1 || fdn == 2 || fdn == 3) {
          std::vector<uint8_t> buf(static_cast<size_t>(vp[2]) * vp[3] * 4);
          glReadPixels(vp[0], vp[1], vp[2], vp[3], GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
          char name[128];
          std::snprintf(name, sizeof(name), "/data/data/com.bench.vmhost/files/dump_%d_%d_%dx%d.rgba", fdn, (int)prog, vp[2], vp[3]);
          FILE *f = std::fopen(name, "wb");
          if (f) { std::fwrite(buf.data(), 1, buf.size(), f); std::fclose(f); }
        }
      }
      if (prog == 18 && fb == 0 && vp[2] > 8 && vp[3] > 8) {
        static std::atomic<int> dumpn{0};
        const int dn = dumpn.fetch_add(1);
        if (dn < 4) {
          GLint en0=0,en1=0,sz0=0,sz1=0,ty0=0,ty1=0,st0=0,st1=0,b0=0,b1=0;
          void *ap0=nullptr,*ap1=nullptr;
          glGetVertexAttribiv(0, 0x8622, &en0); glGetVertexAttribiv(1, 0x8622, &en1);
          glGetVertexAttribiv(0, 0x8623, &sz0); glGetVertexAttribiv(1, 0x8623, &sz1);
          glGetVertexAttribiv(0, 0x8625, &ty0); glGetVertexAttribiv(1, 0x8625, &ty1);
          glGetVertexAttribiv(0, 0x8624, &st0); glGetVertexAttribiv(1, 0x8624, &st1);
          glGetVertexAttribiv(0, 0x889F, &b0); glGetVertexAttribiv(1, 0x889F, &b1);
          glGetVertexAttribPointerv(0, 0x8645, &ap0); glGetVertexAttribPointerv(1, 0x8645, &ap1);
          __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg",
                              "attribState a0[en=%d sz=%d ty=0x%x st=%d buf=%d ptr=%p] a1[en=%d sz=%d ty=0x%x st=%d buf=%d ptr=%p]",
                              en0,sz0,ty0,st0,b0,ap0,en1,sz1,ty1,st1,b1,ap1);
          const int sx = vp[0] + vp[2] / 3;
          uint8_t col[12] = {0};
          for (int i = 0; i < 3; ++i) {
            glReadPixels(sx, vp[1] + vp[3] * (i + 1) / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, col + i * 4);
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmVDbg", "fb0col n=%d p1=%u,%u,%u p2=%u,%u,%u p3=%u,%u,%u",
                              dn, col[0],col[1],col[2], col[4],col[5],col[6], col[8],col[9],col[10]);
        }
        if (dn == 10) {
          std::vector<uint8_t> buf(static_cast<size_t>(vp[2]) * vp[3] * 4);
          glReadPixels(vp[0], vp[1], vp[2], vp[3], GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
          FILE *f = std::fopen("/data/data/com.bench.vmhost/files/fb0.rgba", "wb");
          if (f) { std::fwrite(buf.data(), 1, buf.size(), f); std::fclose(f); }
        }
      }
    }
  }
  return Value{};
}

Value GlesGenFramebuffers(VMState &, VObject *, const Value *args, size_t n,
                          bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) return Value{};
  const int32_t count = args[0].i;
  if (count <= 0 || count > 1024) return Value{};
  std::vector<GLuint> ids(static_cast<size_t>(count), 0);
  glGenFramebuffers(count, ids.data());
  VArray *array = static_cast<VArray *>(args[1].ref);
  for (int32_t i = 0; i < count; i++) {
    WriteIntArray(array, args[2].i + i, static_cast<int32_t>(ids[i]));
  }
  return Value{};
}

Value GlesDeleteFramebuffers(VMState &, VObject *, const Value *args, size_t n,
                             bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) return Value{};
  const int32_t count = args[0].i;
  VArray *array = static_cast<VArray *>(args[1].ref);
  if (count <= 0 || count > 1024 || args[2].i < 0 ||
      args[2].i + count > array->length)
    return Value{};
  std::vector<GLuint> ids(static_cast<size_t>(count), 0);
  for (int32_t i = 0; i < count; i++) {
    ids[static_cast<size_t>(i)] =
        static_cast<GLuint>(array->load_raw(args[2].i + i));
  }
  glDeleteFramebuffers(count, ids.data());
  return Value{};
}

Value GlesCheckFramebufferStatus(VMState &, VObject *, const Value *args,
                                 size_t n, bool *ok) {
  *ok = true;
  Value result{};
  if (n >= 1) result.i = static_cast<int32_t>(glCheckFramebufferStatus(
      static_cast<GLenum>(args[0].i)));
  return result;
}

Value EglQueryString(VMState &state, VObject *, const Value *args, size_t n,
                    bool *ok) {
  *ok = true;
  Value result{};
  if (n < 2 || args[0].ref == nullptr) return result;
  const char *text = eglQueryString(
      reinterpret_cast<EGLDisplay>(EglNativeValue(
          static_cast<VObject *>(args[0].ref))),
      static_cast<EGLint>(args[1].i));
  if (text == nullptr) return result;
  std::string value(text);
  std::u16string utf16(value.begin(), value.end());
  result.ref = state.linker->AllocString(utf16);
  return result;
}

Value EglGetConfigAttrib(VMState &, VObject *, const Value *args, size_t n,
                         bool *ok) {
  *ok = true;
  Value result{};
  if (n < 5 || args[0].ref == nullptr || args[1].ref == nullptr ||
      args[3].ref == nullptr)
    return result;
  EGLint value = 0;
  EGLBoolean okv = eglGetConfigAttrib(
      reinterpret_cast<EGLDisplay>(EglNativeValue(
          static_cast<VObject *>(args[0].ref))),
      reinterpret_cast<EGLConfig>(EglNativeValue(
          static_cast<VObject *>(args[1].ref))),
      static_cast<EGLint>(args[2].i), &value);
  if (okv) WriteIntArray(static_cast<VArray *>(args[3].ref), args[4].i, value);
  result.i = okv ? 1 : 0;
  return result;
}

Value EglGetConfigs(VMState &state, VObject *, const Value *args, size_t n,
                    bool *ok) {
  *ok = true;
  Value result{};
  if (n < 6 || args[0].ref == nullptr || args[4].ref == nullptr)
    return result;
  VArray *out = static_cast<VArray *>(args[1].ref);
  const int32_t offset = args[2].i;
  const int32_t size = args[3].i;
  std::vector<EGLConfig> configs(static_cast<size_t>(std::max(0, size)));
  EGLint num = 0;
  EGLBoolean okv = eglGetConfigs(
      reinterpret_cast<EGLDisplay>(EglNativeValue(
          static_cast<VObject *>(args[0].ref))),
      configs.data(), size, &num);
  if (okv && out != nullptr && offset >= 0) {
    int32_t count = std::min<int32_t>(num, out->length - offset);
    for (int32_t i = 0; i < count; i++) {
      Value wrapped = WrapEglNative(state, "Landroid/opengl/EGLConfig;",
                                    reinterpret_cast<uintptr_t>(configs[i]));
      ObjHeader *ref = wrapped.ref;
      std::memcpy(out->data() + static_cast<size_t>(offset + i) * sizeof(void *),
                  &ref, sizeof(ref));
    }
  }
  WriteIntArray(static_cast<VArray *>(args[4].ref), args[5].i, num);
  result.i = okv ? 1 : 0;
  return result;
}

Value EglQuerySurface(VMState &, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  Value result{};
  if (n < 5 || args[0].ref == nullptr || args[1].ref == nullptr ||
      args[3].ref == nullptr)
    return result;
  EGLint value = 0;
  EGLBoolean okv = eglQuerySurface(
      reinterpret_cast<EGLDisplay>(EglNativeValue(
          static_cast<VObject *>(args[0].ref))),
      reinterpret_cast<EGLSurface>(EglNativeValue(
          static_cast<VObject *>(args[1].ref))),
      static_cast<EGLint>(args[2].i), &value);
  if (okv) WriteIntArray(static_cast<VArray *>(args[3].ref), args[4].i, value);
  result.i = okv ? 1 : 0;
  return result;
}

Value EglQueryContext(VMState &, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  Value result{};
  if (n < 5 || args[0].ref == nullptr || args[1].ref == nullptr ||
      args[3].ref == nullptr)
    return result;
  EGLint value = 0;
  EGLBoolean okv = eglQueryContext(
      reinterpret_cast<EGLDisplay>(EglNativeValue(
          static_cast<VObject *>(args[0].ref))),
      reinterpret_cast<EGLContext>(EglNativeValue(
          static_cast<VObject *>(args[1].ref))),
      static_cast<EGLint>(args[2].i), &value);
  if (okv) WriteIntArray(static_cast<VArray *>(args[3].ref), args[4].i, value);
  result.i = okv ? 1 : 0;
  return result;
}

Value EglHandleGetNativeHandle(VMState &state, VObject *self,
                               const Value *args, size_t n, bool *ok) {
  (void)args; (void)n;
  *ok = true;
  Value result{};
  result.i = static_cast<int32_t>(EglNativeValue(self));
  (void)state;
  return result;
}

Value EglHandleToString(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)args; (void)n;
  *ok = true;
  Value result{};
  if (self == nullptr || self->klass == nullptr || state.linker == nullptr)
    return result;
  char buffer[96];
  std::snprintf(buffer, sizeof(buffer), "%s@%llx",
                self->klass->descriptor.c_str(),
                static_cast<unsigned long long>(EglNativeValue(self)));
  std::string value(buffer);
  std::u16string utf16(value.begin(), value.end());
  result.ref = reinterpret_cast<ObjHeader *>(state.linker->AllocString(utf16));
  return result;
}

Value EglGetCurrentContext(VMState &state, VObject *, const Value *,
                           size_t, bool *ok) {
  *ok = true;
  EGLContext current = eglGetCurrentContext();
  return WrapEglNative(state, "Landroid/opengl/EGLContext;",
                       reinterpret_cast<uintptr_t>(current));
}

Value EglGetCurrentDisplay(VMState &state, VObject *, const Value *,
                           size_t, bool *ok) {
  *ok = true;
  return WrapEglNative(state, "Landroid/opengl/EGLDisplay;",
                       reinterpret_cast<uintptr_t>(eglGetCurrentDisplay()));
}

Value EglGetCurrentSurface(VMState &state, VObject *, const Value *args,
                           size_t n, bool *ok) {
  *ok = true;
  const EGLint readdraw = n > 0 ? args[0].i : 0x305A;
  return WrapEglNative(state, "Landroid/opengl/EGLSurface;",
                       reinterpret_cast<uintptr_t>(eglGetCurrentSurface(readdraw)));
}

Value GlesGetFloatv(VMState &, VObject *, const Value *args, size_t n,
                    bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) return Value{};
  const GLenum pname = static_cast<GLenum>(args[0].i);
  VArray *out = static_cast<VArray *>(args[1].ref);
  const int32_t offset = args[2].i;
  if (offset < 0 || offset >= out->length) return Value{};
  // GLES20 中 glGetFloatv 仅接受 1/2/4/16 个标量的查询；先取一个上限安全值。
  GLfloat values[16] = {};
  glGetFloatv(pname, values);
  const int32_t avail = out->length - offset;
  int32_t count = 1;
  switch (pname) {
    case 0x0D33:  // GL_MAX_TEXTURE_SIZE
    case 0x86A2:  // GL_NUM_COMPRESSED_TEXTURE_FORMATS
      count = 1;
      break;
    case 0x0D50:  // GL_SUBPIXEL_BITS
    case 0x0C10:
      count = 1;
      break;
    case 0x0D40:  // GL_MAX_VIEWPORT_DIMS
    case 0x1A56:  // GL_IMPLEMENTATION_COLOR_READ_FORMAT
    case 0x1A57:
      count = 2;
      break;
    case 0x0BA2:  // GL_VIEWPORT
      count = 4;
      break;
    default:
      count = 1;
      break;
  }
  if (count > avail) count = avail;
  for (int32_t i = 0; i < count; i++) {
    WriteFloatArray(out, offset + i, values[i]);
  }
  return Value{};
}

Value GlesGetBooleanv(VMState &, VObject *, const Value *args, size_t n,
                      bool *ok) {
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) return Value{};
  GLboolean value = 0;
  glGetBooleanv(static_cast<GLenum>(args[0].i), &value);
  VArray *out = static_cast<VArray *>(args[1].ref);
  const int32_t offset = args[2].i;
  if (offset >= 0 && offset < out->length) {
    WriteBooleanArray(out, offset, value != 0);
  }
  return Value{};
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
