#include "core/surface_texture_bridge.h"

#include <mutex>
#include <unordered_map>


#include "core/bitmap_pixels.h"
#include "core/object_access.h"
#include "vm_jni/jni_env.h"

namespace nestvm::runtime {
namespace {

using nestvm::jni::Handle;
using nestvm::jni::kNullHandle;
using nestvm::jni::JavaVMExt;
using nestvm::jni::JNIEnvExt;

struct SurfaceTextureBinding {
  Handle bitmap_handle = kNullHandle;
  bool dirty = false;
};

JavaVMExt* GlobalVm() {
  JNIEnvExt* env = nestvm::jni::CurrentJNIEnv();
  return env != nullptr ? env->vm : nullptr;
}

VObject* ResolveHandle(JavaVMExt* vm, Handle handle) {
  if (vm == nullptr || handle == kNullHandle) return nullptr;
  return reinterpret_cast<VObject*>(vm->globals.Get(handle));
}

std::mutex& BindingMutex() {
  static std::mutex mu;
  return mu;
}

std::unordered_map<int, SurfaceTextureBinding>& Bindings() {
  static std::unordered_map<int, SurfaceTextureBinding> map;
  return map;
}

std::vector<Handle>& PendingTextures() {
  static std::vector<Handle> pending;
  return pending;
}

}  // namespace

void RegisterSurfaceTextureBinding(int tex_name, VObject* bitmap) {
  if (tex_name <= 0) return;
  JavaVMExt* vm = GlobalVm();
  if (vm == nullptr) return;
  std::lock_guard<std::mutex> lock(BindingMutex());
  SurfaceTextureBinding& entry = Bindings()[tex_name];
  VObject* old = ResolveHandle(vm, entry.bitmap_handle);
  if (old == bitmap) return;
  if (entry.bitmap_handle != kNullHandle) {
    vm->globals.Remove(entry.bitmap_handle);
    entry.bitmap_handle = kNullHandle;
  }
  if (bitmap != nullptr) {
    entry.bitmap_handle = vm->globals.Add(reinterpret_cast<ObjHeader*>(bitmap));
    entry.dirty = entry.bitmap_handle != kNullHandle;
  } else {
    entry.dirty = false;
  }
}

void UnregisterSurfaceTextureBinding(int tex_name) {
  if (tex_name <= 0) return;
  JavaVMExt* vm = GlobalVm();
  std::lock_guard<std::mutex> lock(BindingMutex());
  auto found = Bindings().find(tex_name);
  if (found == Bindings().end()) return;
  if (vm != nullptr && found->second.bitmap_handle != kNullHandle) {
    vm->globals.Remove(found->second.bitmap_handle);
  }
  Bindings().erase(found);
}

void MarkSurfaceTextureFrameDirty(int tex_name) {
  if (tex_name <= 0) return;
  std::lock_guard<std::mutex> lock(BindingMutex());
  auto found = Bindings().find(tex_name);
  if (found != Bindings().end() && found->second.bitmap_handle != kNullHandle) {
    found->second.dirty = true;
  }
}

bool CopyDirtySurfaceTextureFrame(int tex_name, std::vector<uint32_t>* out_argb,
                                  int* out_width, int* out_height) {
  if (tex_name <= 0 || out_argb == nullptr) return false;
  std::lock_guard<std::mutex> lock(BindingMutex());
  auto found = Bindings().find(tex_name);
  if (found == Bindings().end() || !found->second.dirty) return false;
  found->second.dirty = false;
  JavaVMExt* vm = GlobalVm();
  VObject* bitmap = ResolveHandle(vm, found->second.bitmap_handle);
  if (bitmap == nullptr) return false;
  const int32_t width = bitmap_pixels::Width(bitmap);
  const int32_t height = bitmap_pixels::Height(bitmap);
  const int32_t capacity = bitmap_pixels::Capacity(bitmap);
  const void* raw = bitmap_pixels::Data(bitmap);
  if (width <= 0 || height <= 0 || raw == nullptr ||
      capacity < width * height) {
    return false;
  }
  const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
  out_argb->resize(count);
  std::memcpy(out_argb->data(), raw, count * sizeof(uint32_t));
  if (out_width != nullptr) *out_width = width;
  if (out_height != nullptr) *out_height = height;
  return true;
}

void MarkSurfaceTextureFramePending(VObject* texture) {
  if (texture == nullptr) return;
  JavaVMExt* vm = GlobalVm();
  if (vm == nullptr) return;
  std::lock_guard<std::mutex> lock(BindingMutex());
  for (Handle handle : PendingTextures()) {
    if (ResolveHandle(vm, handle) == texture) return;
  }
  Handle handle = vm->globals.Add(reinterpret_cast<ObjHeader*>(texture));
  if (handle != kNullHandle) PendingTextures().push_back(handle);
}

bool ConsumeSurfaceTextureFramePending(VObject* texture) {
  if (texture == nullptr) return false;
  JavaVMExt* vm = GlobalVm();
  if (vm == nullptr) return false;
  std::lock_guard<std::mutex> lock(BindingMutex());
  auto& pending = PendingTextures();
  for (auto it = pending.begin(); it != pending.end(); ++it) {
    Handle handle = *it;
    if (ResolveHandle(vm, handle) == texture) {
      pending.erase(it);
      vm->globals.Remove(handle);
      return true;
    }
  }
  return false;
}

}  // namespace nestvm::runtime
