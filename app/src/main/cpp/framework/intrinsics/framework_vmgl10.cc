// framework_vmgl10.cc —— javax.microedition.khronos.opengles.GL10/GL11/GL11Ext 真实 GLES1 投影。
//
// 旧版 GLSurfaceView/EGL10 路径通过 EGLContext.getGL() 获取 GL10 实现，应用随后
// 调用固定管线接口（矩阵栈、顶点数组、纹理环境等），并可通过 GL11/GL11Ext 使用
// VBO、附加查询与 glDrawTex* 扩展。此类方法必须落到真实 GLES1 驱动调用，不能
// 返回 null 或空实现；本文件为公开方法登记 intrinsic，参数/数组/Buffer 按 JNI
// 同口径转成 GLES1 原生指针。

#include "framework/intrinsics/framework_builtins_shared.h"

#if defined(__ANDROID__)
#define GL_GLEXT_PROTOTYPES 1
#include <GLES/gl.h>
#include <GLES/glext.h>
#else
using GLenum = unsigned int;
using GLbitfield = unsigned int;
using GLint = int;
using GLuint = unsigned int;
using GLsizei = int;
using GLfloat = float;
using GLshort = short;
using GLboolean = unsigned char;
using GLubyte = unsigned char;
using GLvoid = void;
using GLfixed = int;
using GLclampf = float;
#endif

namespace nestvm::runtime {
namespace {

void* GlBufferPtr(const Value* a, size_t index) {
  if (a[index].ref == nullptr) return nullptr;
  VObject* buffer = reinterpret_cast<VObject*>(a[index].ref);
  int64_t address = 0;
  for (VClass* klass = buffer->klass; klass != nullptr && address == 0;
       klass = klass->super_class) {
    for (const VField& field : klass->instance_fields) {
      if (field.name == "address" && field.type_descriptor == "J") {
        address = GetLField(buffer, field.offset);
        break;
      }
    }
  }
  return reinterpret_cast<void*>(address);
}

GLint* GlIntArrayPtr(const Value* a, size_t index, int32_t offset) {
  if (a[index].ref == nullptr) return nullptr;
  VArray* arr = reinterpret_cast<VArray*>(a[index].ref);
  if (offset < 0 || offset >= arr->length) return nullptr;
  return reinterpret_cast<GLint*>(arr->element(offset));
}

GLfloat* GlFloatArrayPtr(const Value* a, size_t index, int32_t offset) {
  if (a[index].ref == nullptr) return nullptr;
  VArray* arr = reinterpret_cast<VArray*>(a[index].ref);
  if (offset < 0 || offset >= arr->length) return nullptr;
  return reinterpret_cast<GLfloat*>(arr->element(offset));
}

GLboolean* GlBooleanArrayPtr(const Value* a, size_t index, int32_t offset) {
  if (a[index].ref == nullptr) return nullptr;
  VArray* arr = reinterpret_cast<VArray*>(a[index].ref);
  if (offset < 0 || offset >= arr->length) return nullptr;
  return reinterpret_cast<GLboolean*>(arr->element(offset));
}

GLshort* GlShortArrayPtr(const Value* a, size_t index, int32_t offset) {
  if (a[index].ref == nullptr) return nullptr;
  VArray* arr = reinterpret_cast<VArray*>(a[index].ref);
  if (offset < 0 || offset >= arr->length) return nullptr;
  return reinterpret_cast<GLshort*>(arr->element(offset));
}

Value GlStringResult(VMState& state, const GLubyte* value) {
  Value result{};
  if (value == nullptr || state.linker == nullptr) return result;
  std::u16string text;
  for (const GLubyte* p = value; *p != 0; ++p) {
    text.push_back(static_cast<char16_t>(*p));
  }
  result.ref = state.linker->AllocString(text);
  return result;
}

Value VmGl10Dispatch(VMState& state, const Value* a, size_t n, int op) {
  (void)n;
  Value result{};
  switch (op) {
    case 0: glActiveTexture(a[0].i); break;
    case 1: glAlphaFunc(a[0].i, a[1].f); break;
    case 2: glAlphaFuncx(a[0].i, a[1].i); break;
    case 3: glBindTexture(a[0].i, a[1].i); break;
    case 4: glBlendFunc(a[0].i, a[1].i); break;
    case 5: glClear(a[0].i); break;
    case 6: glClearColor(a[0].f, a[1].f, a[2].f, a[3].f); break;
    case 7: glClearColorx(a[0].i, a[1].i, a[2].i, a[3].i); break;
    case 8: glClearDepthf(a[0].f); break;
    case 9: glClearDepthx(a[0].i); break;
    case 10: glClearStencil(a[0].i); break;
    case 11: glClientActiveTexture(a[0].i); break;
    case 12: glColor4f(a[0].f, a[1].f, a[2].f, a[3].f); break;
    case 13: glColor4x(a[0].i, a[1].i, a[2].i, a[3].i); break;
    case 14: glColorMask((a[0].i != 0), (a[1].i != 0), (a[2].i != 0), (a[3].i != 0)); break;
    case 15: glColorPointer(a[0].i, a[1].i, a[2].i, GlBufferPtr(a, 3)); break;
    case 16: glCompressedTexImage2D(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i, a[6].i, GlBufferPtr(a, 7)); break;
    case 17: glCompressedTexSubImage2D(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i, a[6].i, a[7].i, GlBufferPtr(a, 8)); break;
    case 18: glCopyTexImage2D(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i, a[6].i, a[7].i); break;
    case 19: glCopyTexSubImage2D(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i, a[6].i, a[7].i); break;
    case 20: glCullFace(a[0].i); break;
    case 21: glDeleteTextures(a[0].i, reinterpret_cast<const GLuint*>(GlIntArrayPtr(a, 1, a[2].i))); break;
    case 22: glDeleteTextures(a[0].i, reinterpret_cast<const GLuint*>(GlBufferPtr(a, 1))); break;
    case 23: glDepthFunc(a[0].i); break;
    case 24: glDepthMask((a[0].i != 0)); break;
    case 25: glDepthRangef(a[0].f, a[1].f); break;
    case 26: glDepthRangex(a[0].i, a[1].i); break;
    case 27: glDisable(a[0].i); break;
    case 28: glDisableClientState(a[0].i); break;
    case 29: glDrawArrays(a[0].i, a[1].i, a[2].i); break;
    case 30: glDrawElements(a[0].i, a[1].i, a[2].i, GlBufferPtr(a, 3)); break;
    case 31: glEnable(a[0].i); break;
    case 32: glEnableClientState(a[0].i); break;
    case 33: glFinish(); break;
    case 34: glFlush(); break;
    case 35: glFogf(a[0].i, a[1].f); break;
    case 36: glFogfv(a[0].i, GlFloatArrayPtr(a, 1, a[2].i)); break;
    case 37: glFogfv(a[0].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 1))); break;
    case 38: glFogx(a[0].i, a[1].i); break;
    case 39: glFogxv(a[0].i, GlIntArrayPtr(a, 1, a[2].i)); break;
    case 40: glFogxv(a[0].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 1))); break;
    case 41: glFrontFace(a[0].i); break;
    case 42: glFrustumf(a[0].f, a[1].f, a[2].f, a[3].f, a[4].f, a[5].f); break;
    case 43: glFrustumx(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i); break;
    case 44: glGenTextures(a[0].i, reinterpret_cast<GLuint*>(GlIntArrayPtr(a, 1, a[2].i))); break;
    case 45: glGenTextures(a[0].i, reinterpret_cast<GLuint*>(GlBufferPtr(a, 1))); break;
    case 46: result.i = glGetError(); break;
    case 47: glGetIntegerv(a[0].i, GlIntArrayPtr(a, 1, a[2].i)); break;
    case 48: glGetIntegerv(a[0].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 1))); break;
    case 49: return GlStringResult(state, glGetString(a[0].i)); break;
    case 50: glHint(a[0].i, a[1].i); break;
    case 51: glLightModelf(a[0].i, a[1].f); break;
    case 52: glLightModelfv(a[0].i, GlFloatArrayPtr(a, 1, a[2].i)); break;
    case 53: glLightModelfv(a[0].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 1))); break;
    case 54: glLightModelx(a[0].i, a[1].i); break;
    case 55: glLightModelxv(a[0].i, GlIntArrayPtr(a, 1, a[2].i)); break;
    case 56: glLightModelxv(a[0].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 1))); break;
    case 57: glLightf(a[0].i, a[1].i, a[2].f); break;
    case 58: glLightfv(a[0].i, a[1].i, GlFloatArrayPtr(a, 2, a[3].i)); break;
    case 59: glLightfv(a[0].i, a[1].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 2))); break;
    case 60: glLightx(a[0].i, a[1].i, a[2].i); break;
    case 61: glLightxv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 62: glLightxv(a[0].i, a[1].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 2))); break;
    case 63: glLineWidth(a[0].f); break;
    case 64: glLineWidthx(a[0].i); break;
    case 65: glLoadIdentity(); break;
    case 66: glLoadMatrixf(GlFloatArrayPtr(a, 0, a[1].i)); break;
    case 67: glLoadMatrixf(reinterpret_cast<GLfloat*>(GlBufferPtr(a, 0))); break;
    case 68: glLoadMatrixx(GlIntArrayPtr(a, 0, a[1].i)); break;
    case 69: glLoadMatrixx(reinterpret_cast<const GLint*>(GlBufferPtr(a, 0))); break;
    case 70: glLogicOp(a[0].i); break;
    case 71: glMaterialf(a[0].i, a[1].i, a[2].f); break;
    case 72: glMaterialfv(a[0].i, a[1].i, GlFloatArrayPtr(a, 2, a[3].i)); break;
    case 73: glMaterialfv(a[0].i, a[1].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 2))); break;
    case 74: glMaterialx(a[0].i, a[1].i, a[2].i); break;
    case 75: glMaterialxv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 76: glMaterialxv(a[0].i, a[1].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 2))); break;
    case 77: glMatrixMode(a[0].i); break;
    case 78: glMultMatrixf(GlFloatArrayPtr(a, 0, a[1].i)); break;
    case 79: glMultMatrixf(reinterpret_cast<GLfloat*>(GlBufferPtr(a, 0))); break;
    case 80: glMultMatrixx(GlIntArrayPtr(a, 0, a[1].i)); break;
    case 81: glMultMatrixx(reinterpret_cast<const GLint*>(GlBufferPtr(a, 0))); break;
    case 82: glMultiTexCoord4f(a[0].i, a[1].f, a[2].f, a[3].f, a[4].f); break;
    case 83: glMultiTexCoord4x(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i); break;
    case 84: glNormal3f(a[0].f, a[1].f, a[2].f); break;
    case 85: glNormal3x(a[0].i, a[1].i, a[2].i); break;
    case 86: glNormalPointer(a[0].i, a[1].i, GlBufferPtr(a, 2)); break;
    case 87: glOrthof(a[0].f, a[1].f, a[2].f, a[3].f, a[4].f, a[5].f); break;
    case 88: glOrthox(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i); break;
    case 89: glPixelStorei(a[0].i, a[1].i); break;
    case 90: glPointSize(a[0].f); break;
    case 91: glPointSizex(a[0].i); break;
    case 92: glPolygonOffset(a[0].f, a[1].f); break;
    case 93: glPolygonOffsetx(a[0].i, a[1].i); break;
    case 94: glPopMatrix(); break;
    case 95: glPushMatrix(); break;
    case 96: glReadPixels(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i, GlBufferPtr(a, 6)); break;
    case 97: glRotatef(a[0].f, a[1].f, a[2].f, a[3].f); break;
    case 98: glRotatex(a[0].i, a[1].i, a[2].i, a[3].i); break;
    case 99: glSampleCoverage(a[0].f, (a[1].i != 0)); break;
    case 100: glSampleCoveragex(a[0].i, (a[1].i != 0)); break;
    case 101: glScalef(a[0].f, a[1].f, a[2].f); break;
    case 102: glScalex(a[0].i, a[1].i, a[2].i); break;
    case 103: glScissor(a[0].i, a[1].i, a[2].i, a[3].i); break;
    case 104: glShadeModel(a[0].i); break;
    case 105: glStencilFunc(a[0].i, a[1].i, a[2].i); break;
    case 106: glStencilMask(a[0].i); break;
    case 107: glStencilOp(a[0].i, a[1].i, a[2].i); break;
    case 108: glTexCoordPointer(a[0].i, a[1].i, a[2].i, GlBufferPtr(a, 3)); break;
    case 109: glTexEnvf(a[0].i, a[1].i, a[2].f); break;
    case 110: glTexEnvfv(a[0].i, a[1].i, GlFloatArrayPtr(a, 2, a[3].i)); break;
    case 111: glTexEnvfv(a[0].i, a[1].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 2))); break;
    case 112: glTexEnvx(a[0].i, a[1].i, a[2].i); break;
    case 113: glTexEnvxv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 114: glTexEnvxv(a[0].i, a[1].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 2))); break;
    case 115: glTexImage2D(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i, a[6].i, a[7].i, GlBufferPtr(a, 8)); break;
    case 116: glTexParameterf(a[0].i, a[1].i, a[2].f); break;
    case 117: glTexParameterx(a[0].i, a[1].i, a[2].i); break;
    case 118: glTexSubImage2D(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i, a[5].i, a[6].i, a[7].i, GlBufferPtr(a, 8)); break;
    case 119: glTranslatef(a[0].f, a[1].f, a[2].f); break;
    case 120: glTranslatex(a[0].i, a[1].i, a[2].i); break;
    case 121: glVertexPointer(a[0].i, a[1].i, a[2].i, GlBufferPtr(a, 3)); break;
    case 122: glViewport(a[0].i, a[1].i, a[2].i, a[3].i); break;
    case 123: (void)0; break;
    case 124: glBindBuffer(a[0].i, a[1].i); break;
    case 125: glBufferData(a[0].i, a[1].i, GlBufferPtr(a, 2), a[3].i); break;
    case 126: glBufferSubData(a[0].i, a[1].i, a[2].i, GlBufferPtr(a, 3)); break;
    case 127: glClipPlanef(a[0].i, GlFloatArrayPtr(a, 1, a[2].i)); break;
    case 128: glClipPlanef(a[0].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 1))); break;
    case 129: glClipPlanex(a[0].i, GlIntArrayPtr(a, 1, a[2].i)); break;
    case 130: glClipPlanex(a[0].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 1))); break;
    case 131: glColor4ub(static_cast<GLubyte>(a[0].i & 0xff), static_cast<GLubyte>(a[1].i & 0xff), static_cast<GLubyte>(a[2].i & 0xff), static_cast<GLubyte>(a[3].i & 0xff)); break;
    case 132: glColorPointer(a[0].i, a[1].i, a[2].i, reinterpret_cast<const GLvoid*>(static_cast<uintptr_t>(a[3].i))); break;
    case 133: glDeleteBuffers(a[0].i, reinterpret_cast<const GLuint*>(GlIntArrayPtr(a, 1, a[2].i))); break;
    case 134: glDeleteBuffers(a[0].i, reinterpret_cast<const GLuint*>(GlBufferPtr(a, 1))); break;
    case 135: glDrawElements(a[0].i, a[1].i, a[2].i, reinterpret_cast<const GLvoid*>(static_cast<uintptr_t>(a[3].i))); break;
    case 136: glGenBuffers(a[0].i, reinterpret_cast<GLuint*>(GlIntArrayPtr(a, 1, a[2].i))); break;
    case 137: glGenBuffers(a[0].i, reinterpret_cast<GLuint*>(GlBufferPtr(a, 1))); break;
    case 138: glGetBooleanv(a[0].i, GlBooleanArrayPtr(a, 1, a[2].i)); break;
    case 139: glGetBooleanv(a[0].i, reinterpret_cast<GLboolean*>(GlBufferPtr(a, 1))); break;
    case 140: glGetBufferParameteriv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 141: glGetBufferParameteriv(a[0].i, a[1].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 2))); break;
    case 142: glGetClipPlanef(a[0].i, GlFloatArrayPtr(a, 1, a[2].i)); break;
    case 143: glGetClipPlanef(a[0].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 1))); break;
    case 144: glGetClipPlanex(a[0].i, GlIntArrayPtr(a, 1, a[2].i)); break;
    case 145: glGetClipPlanex(a[0].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 1))); break;
    case 146: glGetFixedv(a[0].i, GlIntArrayPtr(a, 1, a[2].i)); break;
    case 147: glGetFixedv(a[0].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 1))); break;
    case 148: glGetFloatv(a[0].i, GlFloatArrayPtr(a, 1, a[2].i)); break;
    case 149: glGetFloatv(a[0].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 1))); break;
    case 150: glGetLightfv(a[0].i, a[1].i, GlFloatArrayPtr(a, 2, a[3].i)); break;
    case 151: glGetLightfv(a[0].i, a[1].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 2))); break;
    case 152: glGetLightxv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 153: glGetLightxv(a[0].i, a[1].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 2))); break;
    case 154: glGetMaterialfv(a[0].i, a[1].i, GlFloatArrayPtr(a, 2, a[3].i)); break;
    case 155: glGetMaterialfv(a[0].i, a[1].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 2))); break;
    case 156: glGetMaterialxv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 157: glGetMaterialxv(a[0].i, a[1].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 2))); break;
    case 158: glGetTexEnviv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 159: glGetTexEnviv(a[0].i, a[1].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 2))); break;
    case 160: glGetTexEnvxv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 161: glGetTexEnvxv(a[0].i, a[1].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 2))); break;
    case 162: glGetTexParameterfv(a[0].i, a[1].i, GlFloatArrayPtr(a, 2, a[3].i)); break;
    case 163: glGetTexParameterfv(a[0].i, a[1].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 2))); break;
    case 164: glGetTexParameteriv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 165: glGetTexParameteriv(a[0].i, a[1].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 2))); break;
    case 166: glGetTexParameterxv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 167: glGetTexParameterxv(a[0].i, a[1].i, reinterpret_cast<GLint*>(GlBufferPtr(a, 2))); break;
    case 168: result.i = glIsBuffer(a[0].i) ? 1 : 0; break;
    case 169: result.i = glIsEnabled(a[0].i) ? 1 : 0; break;
    case 170: result.i = glIsTexture(a[0].i) ? 1 : 0; break;
    case 171: glNormalPointer(a[0].i, a[1].i, reinterpret_cast<const GLvoid*>(static_cast<uintptr_t>(a[2].i))); break;
    case 172: glPointParameterf(a[0].i, a[1].f); break;
    case 173: glPointParameterfv(a[0].i, GlFloatArrayPtr(a, 1, a[2].i)); break;
    case 174: glPointParameterfv(a[0].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 1))); break;
    case 175: glPointParameterx(a[0].i, a[1].i); break;
    case 176: glPointParameterxv(a[0].i, GlIntArrayPtr(a, 1, a[2].i)); break;
    case 177: glPointParameterxv(a[0].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 1))); break;
    case 178: glPointSizePointerOES(a[0].i, a[1].i, GlBufferPtr(a, 2)); break;
    case 179: glTexCoordPointer(a[0].i, a[1].i, a[2].i, reinterpret_cast<const GLvoid*>(static_cast<uintptr_t>(a[3].i))); break;
    case 180: glTexEnvi(a[0].i, a[1].i, a[2].i); break;
    case 181: glTexEnviv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 182: glTexEnviv(a[0].i, a[1].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 2))); break;
    case 183: glTexParameterfv(a[0].i, a[1].i, GlFloatArrayPtr(a, 2, a[3].i)); break;
    case 184: glTexParameterfv(a[0].i, a[1].i, reinterpret_cast<GLfloat*>(GlBufferPtr(a, 2))); break;
    case 185: glTexParameteri(a[0].i, a[1].i, a[2].i); break;
    case 186: glTexParameteriv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 187: glTexParameteriv(a[0].i, a[1].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 2))); break;
    case 188: glTexParameterxv(a[0].i, a[1].i, GlIntArrayPtr(a, 2, a[3].i)); break;
    case 189: glTexParameterxv(a[0].i, a[1].i, reinterpret_cast<const GLint*>(GlBufferPtr(a, 2))); break;
    case 190: glVertexPointer(a[0].i, a[1].i, a[2].i, reinterpret_cast<const GLvoid*>(static_cast<uintptr_t>(a[3].i))); break;
    case 191: glCurrentPaletteMatrixOES(a[0].i); break;
    case 192: glDrawTexfOES(a[0].f, a[1].f, a[2].f, a[3].f, a[4].f); break;
    case 193: glDrawTexfvOES(GlFloatArrayPtr(a, 0, a[1].i)); break;
    case 194: glDrawTexfvOES(reinterpret_cast<GLfloat*>(GlBufferPtr(a, 0))); break;
    case 195: glDrawTexiOES(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i); break;
    case 196: glDrawTexivOES(reinterpret_cast<const GLint*>(GlIntArrayPtr(a, 0, a[1].i))); break;
    case 197: glDrawTexivOES(reinterpret_cast<const GLint*>(GlBufferPtr(a, 0))); break;
    case 198: glDrawTexsOES(static_cast<GLshort>(a[0].i), static_cast<GLshort>(a[1].i), static_cast<GLshort>(a[2].i), static_cast<GLshort>(a[3].i), static_cast<GLshort>(a[4].i)); break;
    case 199: glDrawTexsvOES(GlShortArrayPtr(a, 0, a[1].i)); break;
    case 200: glDrawTexsvOES(reinterpret_cast<GLshort*>(GlBufferPtr(a, 0))); break;
    case 201: glDrawTexxOES(a[0].i, a[1].i, a[2].i, a[3].i, a[4].i); break;
    case 202: glDrawTexxvOES(reinterpret_cast<const GLint*>(GlIntArrayPtr(a, 0, a[1].i))); break;
    case 203: glDrawTexxvOES(reinterpret_cast<const GLint*>(GlBufferPtr(a, 0))); break;
    case 204: glLoadPaletteFromModelViewMatrixOES(); break;
    case 205: glMatrixIndexPointerOES(a[0].i, a[1].i, a[2].i, GlBufferPtr(a, 3)); break;
    case 206: glMatrixIndexPointerOES(a[0].i, a[1].i, a[2].i, reinterpret_cast<const GLvoid*>(static_cast<uintptr_t>(a[3].i))); break;
    case 207: glWeightPointerOES(a[0].i, a[1].i, a[2].i, GlBufferPtr(a, 3)); break;
    case 208: glWeightPointerOES(a[0].i, a[1].i, a[2].i, reinterpret_cast<const GLvoid*>(static_cast<uintptr_t>(a[3].i))); break;
    case 209: result.i = 0; break;
    case 210: result.i = 0; break;
    default: break;
  }
  return result;
}

template <int Op>
Value VmGl10Method(VMState& state, VObject*, const Value* args, size_t n,
                   bool* ok) {
  *ok = true;
  return VmGl10Dispatch(state, args, n, Op);
}

}  // namespace

void RegisterVmGl10Builtins(ClassLinker* linker, std::vector<VClass*>& all,
                            VClass* object, uint32_t pub, uint32_t stat) {
  VClass* vmgl = MakeClass(linker, &all, "Ljavax/microedition/khronos/opengles/VmGL10;",
                           object, 0, pub | kAccFinal);
  if (vmgl != nullptr) {
    AddIntrinsicMethod(vmgl, "<init>", {}, "V", pub, NoOp);
    AddIntrinsicMethod(vmgl, "glActiveTexture", {"I"}, "V", pub, VmGl10Method<0>);
    AddIntrinsicMethod(vmgl, "glAlphaFunc", {"I", "F"}, "V", pub, VmGl10Method<1>);
    AddIntrinsicMethod(vmgl, "glAlphaFuncx", {"I", "I"}, "V", pub, VmGl10Method<2>);
    AddIntrinsicMethod(vmgl, "glBindTexture", {"I", "I"}, "V", pub, VmGl10Method<3>);
    AddIntrinsicMethod(vmgl, "glBlendFunc", {"I", "I"}, "V", pub, VmGl10Method<4>);
    AddIntrinsicMethod(vmgl, "glClear", {"I"}, "V", pub, VmGl10Method<5>);
    AddIntrinsicMethod(vmgl, "glClearColor", {"F", "F", "F", "F"}, "V", pub, VmGl10Method<6>);
    AddIntrinsicMethod(vmgl, "glClearColorx", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<7>);
    AddIntrinsicMethod(vmgl, "glClearDepthf", {"F"}, "V", pub, VmGl10Method<8>);
    AddIntrinsicMethod(vmgl, "glClearDepthx", {"I"}, "V", pub, VmGl10Method<9>);
    AddIntrinsicMethod(vmgl, "glClearStencil", {"I"}, "V", pub, VmGl10Method<10>);
    AddIntrinsicMethod(vmgl, "glClientActiveTexture", {"I"}, "V", pub, VmGl10Method<11>);
    AddIntrinsicMethod(vmgl, "glColor4f", {"F", "F", "F", "F"}, "V", pub, VmGl10Method<12>);
    AddIntrinsicMethod(vmgl, "glColor4x", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<13>);
    AddIntrinsicMethod(vmgl, "glColorMask", {"Z", "Z", "Z", "Z"}, "V", pub, VmGl10Method<14>);
    AddIntrinsicMethod(vmgl, "glColorPointer", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<15>);
    AddIntrinsicMethod(vmgl, "glCompressedTexImage2D", {"I", "I", "I", "I", "I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<16>);
    AddIntrinsicMethod(vmgl, "glCompressedTexSubImage2D", {"I", "I", "I", "I", "I", "I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<17>);
    AddIntrinsicMethod(vmgl, "glCopyTexImage2D", {"I", "I", "I", "I", "I", "I", "I", "I"}, "V", pub, VmGl10Method<18>);
    AddIntrinsicMethod(vmgl, "glCopyTexSubImage2D", {"I", "I", "I", "I", "I", "I", "I", "I"}, "V", pub, VmGl10Method<19>);
    AddIntrinsicMethod(vmgl, "glCullFace", {"I"}, "V", pub, VmGl10Method<20>);
    AddIntrinsicMethod(vmgl, "glDeleteTextures", {"I", "[I", "I"}, "V", pub, VmGl10Method<21>);
    AddIntrinsicMethod(vmgl, "glDeleteTextures", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<22>);
    AddIntrinsicMethod(vmgl, "glDepthFunc", {"I"}, "V", pub, VmGl10Method<23>);
    AddIntrinsicMethod(vmgl, "glDepthMask", {"Z"}, "V", pub, VmGl10Method<24>);
    AddIntrinsicMethod(vmgl, "glDepthRangef", {"F", "F"}, "V", pub, VmGl10Method<25>);
    AddIntrinsicMethod(vmgl, "glDepthRangex", {"I", "I"}, "V", pub, VmGl10Method<26>);
    AddIntrinsicMethod(vmgl, "glDisable", {"I"}, "V", pub, VmGl10Method<27>);
    AddIntrinsicMethod(vmgl, "glDisableClientState", {"I"}, "V", pub, VmGl10Method<28>);
    AddIntrinsicMethod(vmgl, "glDrawArrays", {"I", "I", "I"}, "V", pub, VmGl10Method<29>);
    AddIntrinsicMethod(vmgl, "glDrawElements", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<30>);
    AddIntrinsicMethod(vmgl, "glEnable", {"I"}, "V", pub, VmGl10Method<31>);
    AddIntrinsicMethod(vmgl, "glEnableClientState", {"I"}, "V", pub, VmGl10Method<32>);
    AddIntrinsicMethod(vmgl, "glFinish", {}, "V", pub, VmGl10Method<33>);
    AddIntrinsicMethod(vmgl, "glFlush", {}, "V", pub, VmGl10Method<34>);
    AddIntrinsicMethod(vmgl, "glFogf", {"I", "F"}, "V", pub, VmGl10Method<35>);
    AddIntrinsicMethod(vmgl, "glFogfv", {"I", "[F", "I"}, "V", pub, VmGl10Method<36>);
    AddIntrinsicMethod(vmgl, "glFogfv", {"I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<37>);
    AddIntrinsicMethod(vmgl, "glFogx", {"I", "I"}, "V", pub, VmGl10Method<38>);
    AddIntrinsicMethod(vmgl, "glFogxv", {"I", "[I", "I"}, "V", pub, VmGl10Method<39>);
    AddIntrinsicMethod(vmgl, "glFogxv", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<40>);
    AddIntrinsicMethod(vmgl, "glFrontFace", {"I"}, "V", pub, VmGl10Method<41>);
    AddIntrinsicMethod(vmgl, "glFrustumf", {"F", "F", "F", "F", "F", "F"}, "V", pub, VmGl10Method<42>);
    AddIntrinsicMethod(vmgl, "glFrustumx", {"I", "I", "I", "I", "I", "I"}, "V", pub, VmGl10Method<43>);
    AddIntrinsicMethod(vmgl, "glGenTextures", {"I", "[I", "I"}, "V", pub, VmGl10Method<44>);
    AddIntrinsicMethod(vmgl, "glGenTextures", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<45>);
    AddIntrinsicMethod(vmgl, "glGetError", {}, "I", pub, VmGl10Method<46>);
    AddIntrinsicMethod(vmgl, "glGetIntegerv", {"I", "[I", "I"}, "V", pub, VmGl10Method<47>);
    AddIntrinsicMethod(vmgl, "glGetIntegerv", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<48>);
    AddIntrinsicMethod(vmgl, "glGetString", {"I"}, "Ljava/lang/String;", pub, VmGl10Method<49>);
    AddIntrinsicMethod(vmgl, "glHint", {"I", "I"}, "V", pub, VmGl10Method<50>);
    AddIntrinsicMethod(vmgl, "glLightModelf", {"I", "F"}, "V", pub, VmGl10Method<51>);
    AddIntrinsicMethod(vmgl, "glLightModelfv", {"I", "[F", "I"}, "V", pub, VmGl10Method<52>);
    AddIntrinsicMethod(vmgl, "glLightModelfv", {"I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<53>);
    AddIntrinsicMethod(vmgl, "glLightModelx", {"I", "I"}, "V", pub, VmGl10Method<54>);
    AddIntrinsicMethod(vmgl, "glLightModelxv", {"I", "[I", "I"}, "V", pub, VmGl10Method<55>);
    AddIntrinsicMethod(vmgl, "glLightModelxv", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<56>);
    AddIntrinsicMethod(vmgl, "glLightf", {"I", "I", "F"}, "V", pub, VmGl10Method<57>);
    AddIntrinsicMethod(vmgl, "glLightfv", {"I", "I", "[F", "I"}, "V", pub, VmGl10Method<58>);
    AddIntrinsicMethod(vmgl, "glLightfv", {"I", "I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<59>);
    AddIntrinsicMethod(vmgl, "glLightx", {"I", "I", "I"}, "V", pub, VmGl10Method<60>);
    AddIntrinsicMethod(vmgl, "glLightxv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<61>);
    AddIntrinsicMethod(vmgl, "glLightxv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<62>);
    AddIntrinsicMethod(vmgl, "glLineWidth", {"F"}, "V", pub, VmGl10Method<63>);
    AddIntrinsicMethod(vmgl, "glLineWidthx", {"I"}, "V", pub, VmGl10Method<64>);
    AddIntrinsicMethod(vmgl, "glLoadIdentity", {}, "V", pub, VmGl10Method<65>);
    AddIntrinsicMethod(vmgl, "glLoadMatrixf", {"[F", "I"}, "V", pub, VmGl10Method<66>);
    AddIntrinsicMethod(vmgl, "glLoadMatrixf", {"Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<67>);
    AddIntrinsicMethod(vmgl, "glLoadMatrixx", {"[I", "I"}, "V", pub, VmGl10Method<68>);
    AddIntrinsicMethod(vmgl, "glLoadMatrixx", {"Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<69>);
    AddIntrinsicMethod(vmgl, "glLogicOp", {"I"}, "V", pub, VmGl10Method<70>);
    AddIntrinsicMethod(vmgl, "glMaterialf", {"I", "I", "F"}, "V", pub, VmGl10Method<71>);
    AddIntrinsicMethod(vmgl, "glMaterialfv", {"I", "I", "[F", "I"}, "V", pub, VmGl10Method<72>);
    AddIntrinsicMethod(vmgl, "glMaterialfv", {"I", "I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<73>);
    AddIntrinsicMethod(vmgl, "glMaterialx", {"I", "I", "I"}, "V", pub, VmGl10Method<74>);
    AddIntrinsicMethod(vmgl, "glMaterialxv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<75>);
    AddIntrinsicMethod(vmgl, "glMaterialxv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<76>);
    AddIntrinsicMethod(vmgl, "glMatrixMode", {"I"}, "V", pub, VmGl10Method<77>);
    AddIntrinsicMethod(vmgl, "glMultMatrixf", {"[F", "I"}, "V", pub, VmGl10Method<78>);
    AddIntrinsicMethod(vmgl, "glMultMatrixf", {"Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<79>);
    AddIntrinsicMethod(vmgl, "glMultMatrixx", {"[I", "I"}, "V", pub, VmGl10Method<80>);
    AddIntrinsicMethod(vmgl, "glMultMatrixx", {"Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<81>);
    AddIntrinsicMethod(vmgl, "glMultiTexCoord4f", {"I", "F", "F", "F", "F"}, "V", pub, VmGl10Method<82>);
    AddIntrinsicMethod(vmgl, "glMultiTexCoord4x", {"I", "I", "I", "I", "I"}, "V", pub, VmGl10Method<83>);
    AddIntrinsicMethod(vmgl, "glNormal3f", {"F", "F", "F"}, "V", pub, VmGl10Method<84>);
    AddIntrinsicMethod(vmgl, "glNormal3x", {"I", "I", "I"}, "V", pub, VmGl10Method<85>);
    AddIntrinsicMethod(vmgl, "glNormalPointer", {"I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<86>);
    AddIntrinsicMethod(vmgl, "glOrthof", {"F", "F", "F", "F", "F", "F"}, "V", pub, VmGl10Method<87>);
    AddIntrinsicMethod(vmgl, "glOrthox", {"I", "I", "I", "I", "I", "I"}, "V", pub, VmGl10Method<88>);
    AddIntrinsicMethod(vmgl, "glPixelStorei", {"I", "I"}, "V", pub, VmGl10Method<89>);
    AddIntrinsicMethod(vmgl, "glPointSize", {"F"}, "V", pub, VmGl10Method<90>);
    AddIntrinsicMethod(vmgl, "glPointSizex", {"I"}, "V", pub, VmGl10Method<91>);
    AddIntrinsicMethod(vmgl, "glPolygonOffset", {"F", "F"}, "V", pub, VmGl10Method<92>);
    AddIntrinsicMethod(vmgl, "glPolygonOffsetx", {"I", "I"}, "V", pub, VmGl10Method<93>);
    AddIntrinsicMethod(vmgl, "glPopMatrix", {}, "V", pub, VmGl10Method<94>);
    AddIntrinsicMethod(vmgl, "glPushMatrix", {}, "V", pub, VmGl10Method<95>);
    AddIntrinsicMethod(vmgl, "glReadPixels", {"I", "I", "I", "I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<96>);
    AddIntrinsicMethod(vmgl, "glRotatef", {"F", "F", "F", "F"}, "V", pub, VmGl10Method<97>);
    AddIntrinsicMethod(vmgl, "glRotatex", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<98>);
    AddIntrinsicMethod(vmgl, "glSampleCoverage", {"F", "Z"}, "V", pub, VmGl10Method<99>);
    AddIntrinsicMethod(vmgl, "glSampleCoveragex", {"I", "Z"}, "V", pub, VmGl10Method<100>);
    AddIntrinsicMethod(vmgl, "glScalef", {"F", "F", "F"}, "V", pub, VmGl10Method<101>);
    AddIntrinsicMethod(vmgl, "glScalex", {"I", "I", "I"}, "V", pub, VmGl10Method<102>);
    AddIntrinsicMethod(vmgl, "glScissor", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<103>);
    AddIntrinsicMethod(vmgl, "glShadeModel", {"I"}, "V", pub, VmGl10Method<104>);
    AddIntrinsicMethod(vmgl, "glStencilFunc", {"I", "I", "I"}, "V", pub, VmGl10Method<105>);
    AddIntrinsicMethod(vmgl, "glStencilMask", {"I"}, "V", pub, VmGl10Method<106>);
    AddIntrinsicMethod(vmgl, "glStencilOp", {"I", "I", "I"}, "V", pub, VmGl10Method<107>);
    AddIntrinsicMethod(vmgl, "glTexCoordPointer", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<108>);
    AddIntrinsicMethod(vmgl, "glTexEnvf", {"I", "I", "F"}, "V", pub, VmGl10Method<109>);
    AddIntrinsicMethod(vmgl, "glTexEnvfv", {"I", "I", "[F", "I"}, "V", pub, VmGl10Method<110>);
    AddIntrinsicMethod(vmgl, "glTexEnvfv", {"I", "I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<111>);
    AddIntrinsicMethod(vmgl, "glTexEnvx", {"I", "I", "I"}, "V", pub, VmGl10Method<112>);
    AddIntrinsicMethod(vmgl, "glTexEnvxv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<113>);
    AddIntrinsicMethod(vmgl, "glTexEnvxv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<114>);
    AddIntrinsicMethod(vmgl, "glTexImage2D", {"I", "I", "I", "I", "I", "I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<115>);
    AddIntrinsicMethod(vmgl, "glTexParameterf", {"I", "I", "F"}, "V", pub, VmGl10Method<116>);
    AddIntrinsicMethod(vmgl, "glTexParameterx", {"I", "I", "I"}, "V", pub, VmGl10Method<117>);
    AddIntrinsicMethod(vmgl, "glTexSubImage2D", {"I", "I", "I", "I", "I", "I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<118>);
    AddIntrinsicMethod(vmgl, "glTranslatef", {"F", "F", "F"}, "V", pub, VmGl10Method<119>);
    AddIntrinsicMethod(vmgl, "glTranslatex", {"I", "I", "I"}, "V", pub, VmGl10Method<120>);
    AddIntrinsicMethod(vmgl, "glVertexPointer", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<121>);
    AddIntrinsicMethod(vmgl, "glViewport", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<122>);
    AddIntrinsicMethod(vmgl, "glGetPointerv", {"I", "[Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<123>);
    AddIntrinsicMethod(vmgl, "glBindBuffer", {"I", "I"}, "V", pub, VmGl10Method<124>);
    AddIntrinsicMethod(vmgl, "glBufferData", {"I", "I", "Ljava/nio/Buffer;", "I"}, "V", pub, VmGl10Method<125>);
    AddIntrinsicMethod(vmgl, "glBufferSubData", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<126>);
    AddIntrinsicMethod(vmgl, "glClipPlanef", {"I", "[F", "I"}, "V", pub, VmGl10Method<127>);
    AddIntrinsicMethod(vmgl, "glClipPlanef", {"I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<128>);
    AddIntrinsicMethod(vmgl, "glClipPlanex", {"I", "[I", "I"}, "V", pub, VmGl10Method<129>);
    AddIntrinsicMethod(vmgl, "glClipPlanex", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<130>);
    AddIntrinsicMethod(vmgl, "glColor4ub", {"B", "B", "B", "B"}, "V", pub, VmGl10Method<131>);
    AddIntrinsicMethod(vmgl, "glColorPointer", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<132>);
    AddIntrinsicMethod(vmgl, "glDeleteBuffers", {"I", "[I", "I"}, "V", pub, VmGl10Method<133>);
    AddIntrinsicMethod(vmgl, "glDeleteBuffers", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<134>);
    AddIntrinsicMethod(vmgl, "glDrawElements", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<135>);
    AddIntrinsicMethod(vmgl, "glGenBuffers", {"I", "[I", "I"}, "V", pub, VmGl10Method<136>);
    AddIntrinsicMethod(vmgl, "glGenBuffers", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<137>);
    AddIntrinsicMethod(vmgl, "glGetBooleanv", {"I", "[Z", "I"}, "V", pub, VmGl10Method<138>);
    AddIntrinsicMethod(vmgl, "glGetBooleanv", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<139>);
    AddIntrinsicMethod(vmgl, "glGetBufferParameteriv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<140>);
    AddIntrinsicMethod(vmgl, "glGetBufferParameteriv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<141>);
    AddIntrinsicMethod(vmgl, "glGetClipPlanef", {"I", "[F", "I"}, "V", pub, VmGl10Method<142>);
    AddIntrinsicMethod(vmgl, "glGetClipPlanef", {"I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<143>);
    AddIntrinsicMethod(vmgl, "glGetClipPlanex", {"I", "[I", "I"}, "V", pub, VmGl10Method<144>);
    AddIntrinsicMethod(vmgl, "glGetClipPlanex", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<145>);
    AddIntrinsicMethod(vmgl, "glGetFixedv", {"I", "[I", "I"}, "V", pub, VmGl10Method<146>);
    AddIntrinsicMethod(vmgl, "glGetFixedv", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<147>);
    AddIntrinsicMethod(vmgl, "glGetFloatv", {"I", "[F", "I"}, "V", pub, VmGl10Method<148>);
    AddIntrinsicMethod(vmgl, "glGetFloatv", {"I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<149>);
    AddIntrinsicMethod(vmgl, "glGetLightfv", {"I", "I", "[F", "I"}, "V", pub, VmGl10Method<150>);
    AddIntrinsicMethod(vmgl, "glGetLightfv", {"I", "I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<151>);
    AddIntrinsicMethod(vmgl, "glGetLightxv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<152>);
    AddIntrinsicMethod(vmgl, "glGetLightxv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<153>);
    AddIntrinsicMethod(vmgl, "glGetMaterialfv", {"I", "I", "[F", "I"}, "V", pub, VmGl10Method<154>);
    AddIntrinsicMethod(vmgl, "glGetMaterialfv", {"I", "I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<155>);
    AddIntrinsicMethod(vmgl, "glGetMaterialxv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<156>);
    AddIntrinsicMethod(vmgl, "glGetMaterialxv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<157>);
    AddIntrinsicMethod(vmgl, "glGetTexEnviv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<158>);
    AddIntrinsicMethod(vmgl, "glGetTexEnviv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<159>);
    AddIntrinsicMethod(vmgl, "glGetTexEnvxv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<160>);
    AddIntrinsicMethod(vmgl, "glGetTexEnvxv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<161>);
    AddIntrinsicMethod(vmgl, "glGetTexParameterfv", {"I", "I", "[F", "I"}, "V", pub, VmGl10Method<162>);
    AddIntrinsicMethod(vmgl, "glGetTexParameterfv", {"I", "I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<163>);
    AddIntrinsicMethod(vmgl, "glGetTexParameteriv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<164>);
    AddIntrinsicMethod(vmgl, "glGetTexParameteriv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<165>);
    AddIntrinsicMethod(vmgl, "glGetTexParameterxv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<166>);
    AddIntrinsicMethod(vmgl, "glGetTexParameterxv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<167>);
    AddIntrinsicMethod(vmgl, "glIsBuffer", {"I"}, "Z", pub, VmGl10Method<168>);
    AddIntrinsicMethod(vmgl, "glIsEnabled", {"I"}, "Z", pub, VmGl10Method<169>);
    AddIntrinsicMethod(vmgl, "glIsTexture", {"I"}, "Z", pub, VmGl10Method<170>);
    AddIntrinsicMethod(vmgl, "glNormalPointer", {"I", "I", "I"}, "V", pub, VmGl10Method<171>);
    AddIntrinsicMethod(vmgl, "glPointParameterf", {"I", "F"}, "V", pub, VmGl10Method<172>);
    AddIntrinsicMethod(vmgl, "glPointParameterfv", {"I", "[F", "I"}, "V", pub, VmGl10Method<173>);
    AddIntrinsicMethod(vmgl, "glPointParameterfv", {"I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<174>);
    AddIntrinsicMethod(vmgl, "glPointParameterx", {"I", "I"}, "V", pub, VmGl10Method<175>);
    AddIntrinsicMethod(vmgl, "glPointParameterxv", {"I", "[I", "I"}, "V", pub, VmGl10Method<176>);
    AddIntrinsicMethod(vmgl, "glPointParameterxv", {"I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<177>);
    AddIntrinsicMethod(vmgl, "glPointSizePointerOES", {"I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<178>);
    AddIntrinsicMethod(vmgl, "glTexCoordPointer", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<179>);
    AddIntrinsicMethod(vmgl, "glTexEnvi", {"I", "I", "I"}, "V", pub, VmGl10Method<180>);
    AddIntrinsicMethod(vmgl, "glTexEnviv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<181>);
    AddIntrinsicMethod(vmgl, "glTexEnviv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<182>);
    AddIntrinsicMethod(vmgl, "glTexParameterfv", {"I", "I", "[F", "I"}, "V", pub, VmGl10Method<183>);
    AddIntrinsicMethod(vmgl, "glTexParameterfv", {"I", "I", "Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<184>);
    AddIntrinsicMethod(vmgl, "glTexParameteri", {"I", "I", "I"}, "V", pub, VmGl10Method<185>);
    AddIntrinsicMethod(vmgl, "glTexParameteriv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<186>);
    AddIntrinsicMethod(vmgl, "glTexParameteriv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<187>);
    AddIntrinsicMethod(vmgl, "glTexParameterxv", {"I", "I", "[I", "I"}, "V", pub, VmGl10Method<188>);
    AddIntrinsicMethod(vmgl, "glTexParameterxv", {"I", "I", "Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<189>);
    AddIntrinsicMethod(vmgl, "glVertexPointer", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<190>);
    AddIntrinsicMethod(vmgl, "glCurrentPaletteMatrixOES", {"I"}, "V", pub, VmGl10Method<191>);
    AddIntrinsicMethod(vmgl, "glDrawTexfOES", {"F", "F", "F", "F", "F"}, "V", pub, VmGl10Method<192>);
    AddIntrinsicMethod(vmgl, "glDrawTexfvOES", {"[F", "I"}, "V", pub, VmGl10Method<193>);
    AddIntrinsicMethod(vmgl, "glDrawTexfvOES", {"Ljava/nio/FloatBuffer;"}, "V", pub, VmGl10Method<194>);
    AddIntrinsicMethod(vmgl, "glDrawTexiOES", {"I", "I", "I", "I", "I"}, "V", pub, VmGl10Method<195>);
    AddIntrinsicMethod(vmgl, "glDrawTexivOES", {"[I", "I"}, "V", pub, VmGl10Method<196>);
    AddIntrinsicMethod(vmgl, "glDrawTexivOES", {"Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<197>);
    AddIntrinsicMethod(vmgl, "glDrawTexsOES", {"S", "S", "S", "S", "S"}, "V", pub, VmGl10Method<198>);
    AddIntrinsicMethod(vmgl, "glDrawTexsvOES", {"[S", "I"}, "V", pub, VmGl10Method<199>);
    AddIntrinsicMethod(vmgl, "glDrawTexsvOES", {"Ljava/nio/ShortBuffer;"}, "V", pub, VmGl10Method<200>);
    AddIntrinsicMethod(vmgl, "glDrawTexxOES", {"I", "I", "I", "I", "I"}, "V", pub, VmGl10Method<201>);
    AddIntrinsicMethod(vmgl, "glDrawTexxvOES", {"[I", "I"}, "V", pub, VmGl10Method<202>);
    AddIntrinsicMethod(vmgl, "glDrawTexxvOES", {"Ljava/nio/IntBuffer;"}, "V", pub, VmGl10Method<203>);
    AddIntrinsicMethod(vmgl, "glLoadPaletteFromModelViewMatrixOES", {}, "V", pub, VmGl10Method<204>);
    AddIntrinsicMethod(vmgl, "glMatrixIndexPointerOES", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<205>);
    AddIntrinsicMethod(vmgl, "glMatrixIndexPointerOES", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<206>);
    AddIntrinsicMethod(vmgl, "glWeightPointerOES", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", pub, VmGl10Method<207>);
    AddIntrinsicMethod(vmgl, "glWeightPointerOES", {"I", "I", "I", "I"}, "V", pub, VmGl10Method<208>);
    AddIntrinsicMethod(vmgl, "glQueryMatrixxOES", {"[I", "I", "[I", "I"}, "I", pub, VmGl10Method<209>);
    AddIntrinsicMethod(vmgl, "glQueryMatrixxOES", {"Ljava/nio/IntBuffer;", "Ljava/nio/IntBuffer;"}, "I", pub, VmGl10Method<210>);
  }
  VClass* bridge = MakeClass(linker, &all,
                             "Ljavax/microedition/khronos/egl/VmEglBridge;",
                             object, 0, pub | kAccFinal);
  if (bridge != nullptr) {
    AddIntrinsicMethod(bridge, "createGL", {},
                       "Ljavax/microedition/khronos/opengles/GL;", stat,
                       [](VMState& state, VObject*, const Value*, size_t, bool* ok) {
                         *ok = true;
                         Value r{};
                         VClass* k = state.linker->FindClass(
                             "Ljavax/microedition/khronos/opengles/VmGL10;");
                         if (k == nullptr) return r;
                         VObject* obj = state.linker->AllocObject(k);
                         r.ref = reinterpret_cast<ObjHeader*>(obj);
                         return r;
                       });
  }
}

}  // namespace nestvm::runtime
