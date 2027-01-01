#include <android/log.h>
#include "core/builtins_api/surface_texture.h"

#include "core/object_access.h"
#include "core/surface_texture_bridge.h"

namespace nestvm::runtime {

namespace {

int ReadTexName(VObject* self) {
  if (self == nullptr || self->klass == nullptr) return 0;
  VField* field = object_access::FindInstanceField(self->klass, "texName");
  return field == nullptr ? 0 : object_access::GetIField(self, field->offset);
}

VObject* ReadBitmap(VObject* self) {
  if (self == nullptr || self->klass == nullptr) return nullptr;
  VField* field = object_access::FindInstanceField(self->klass, "bitmap");
  if (field == nullptr) return nullptr;
  return reinterpret_cast<VObject*>(
      object_access::GetRefField(self, field->offset));
}

}  // namespace

Value SurfaceTextureNativeRegisterTexture(VMState&, VObject* self,
                                          const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  const int tex_name = ReadTexName(self);
  if (tex_name > 0) {
    RegisterSurfaceTextureBinding(tex_name, ReadBitmap(self));
  }
  return Value{};
}

Value SurfaceTextureNativeUpdateTexImage(VMState&, VObject* self,
                                         const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  const int tex_name = ReadTexName(self);
  if (tex_name > 0) {
    RegisterSurfaceTextureBinding(tex_name, ReadBitmap(self));
  }
  return Value{};
}

Value SurfaceTextureNativeConsumeFramePending(VMState&, VObject* self,
                                              const Value* args, size_t n,
                                              bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = ConsumeSurfaceTextureFramePending(self) ? 1 : 0;
  if (r.i != 0) {
    static int log_n = 0;
    if (log_n < 12) {
      ++log_n;
      __android_log_print(ANDROID_LOG_INFO, "NestVmSurfaceTx",
                          "frame_pending texture=%p", static_cast<void*>(self));
    }
  }
  return r;
}

}  // namespace nestvm::runtime
