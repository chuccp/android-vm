#include "core/bitmap_pixels.h"

#include <cstdlib>
#include <cstring>

#include "core/interpreter.h"
#include "core/object_access.h"
#include "memory/heap.h"

namespace nestvm::runtime::bitmap_pixels {
namespace {

void ReleaseResource(void* resource) { std::free(resource); }

VField* Field(VObject* bitmap, const char* name) {
  return bitmap != nullptr ? object_access::FindInstanceFieldLit(bitmap->klass, name)
                           : nullptr;
}

}  // namespace

int32_t Width(VObject* bitmap) {
  VField* f = Field(bitmap, "mWidth");
  return f != nullptr ? object_access::GetIField(bitmap, f->offset) : 0;
}

int32_t Height(VObject* bitmap) {
  VField* f = Field(bitmap, "mHeight");
  return f != nullptr ? object_access::GetIField(bitmap, f->offset) : 0;
}

void* Data(VObject* bitmap) {
  VField* f = Field(bitmap, "mPixels");
  if (f == nullptr) return nullptr;
  return reinterpret_cast<void*>(static_cast<uintptr_t>(
      object_access::GetLField(bitmap, f->offset)));
}

int32_t Capacity(VObject* bitmap) {
  VField* f = Field(bitmap, "mPixelCount");
  return f != nullptr ? object_access::GetIField(bitmap, f->offset) : 0;
}

static void SetDataAndCapacity(VObject* bitmap, void* pixels, size_t count) {
  if (VField* f = Field(bitmap, "mPixels")) {
    object_access::SetLField(
        bitmap, f->offset,
        static_cast<int64_t>(static_cast<uintptr_t>(reinterpret_cast<uintptr_t>(pixels))));
  }
  if (VField* f = Field(bitmap, "mPixelCount")) {
    object_access::SetIField(bitmap, f->offset, static_cast<int32_t>(count));
  }
}

void* Alloc(VMState& state, VObject* owner, size_t count, bool zeroed) {
  if (owner == nullptr || state.heap == nullptr || count == 0 ||
      count > static_cast<size_t>(INT32_MAX) ||
      count > static_cast<size_t>(-1) / sizeof(uint32_t)) {
    return nullptr;
  }
  void* pixels = zeroed ? std::calloc(count, sizeof(uint32_t))
                        : std::malloc(count * sizeof(uint32_t));
  if (pixels == nullptr) return nullptr;
  state.heap->RegisterExternalResource(owner, pixels, &ReleaseResource);
  SetDataAndCapacity(owner, pixels, count);
  return pixels;
}

void Adopt(VMState& state, VObject* owner, void* pixels, size_t count) {
  if (owner == nullptr) {
    RawFree(pixels);
    return;
  }
  if (pixels == nullptr || count == 0 || state.heap == nullptr) {
    RawFree(pixels);
    Release(state, owner);
    return;
  }
  state.heap->RegisterExternalResource(owner, pixels, &ReleaseResource);
  SetDataAndCapacity(owner, pixels, count);
}

void Release(VMState& state, VObject* owner) {
  if (owner == nullptr) return;
  if (state.heap != nullptr) state.heap->ReleaseExternalResource(owner);
  SetDataAndCapacity(owner, nullptr, 0);
}

void AdoptOrCopy(VMState& state, VObject* owner, void* pixels, size_t count) {
  if (owner == nullptr || pixels == nullptr || count == 0) {
    RawFree(pixels);
    return;
  }
  void* old_pixels = Data(owner);
  const size_t old_capacity = static_cast<size_t>(Capacity(owner));
  if (old_pixels != nullptr && old_capacity >= count) {
    std::memcpy(old_pixels, pixels, count * sizeof(uint32_t));
    RawFree(pixels);
    return;
  }
  if (old_pixels != nullptr && state.heap != nullptr) {
    state.heap->ReleaseExternalResource(owner);
  }
  Adopt(state, owner, pixels, count);
}

void RawFree(void* pixels) { std::free(pixels); }

}  // namespace nestvm::runtime::bitmap_pixels
