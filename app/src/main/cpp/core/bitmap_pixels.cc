#include "core/bitmap_pixels.h"

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include <android/log.h>

#include "core/interpreter.h"
#include "core/object_access.h"
#include "memory/heap.h"

namespace nestvm::runtime::bitmap_pixels {
namespace {

namespace {
// 诊断计数：host 侧所有通过 bitmap_pixels 管理的像素缓冲总字节/块数。
std::mutex g_bmp_mu;
std::unordered_map<void*, size_t> g_bmp_sizes;
std::atomic<int64_t> g_bmp_live_bytes{0};
std::atomic<int64_t> g_bmp_peak_bytes{0};
std::atomic<int64_t> g_bmp_live_count{0};
std::atomic<int64_t> g_bmp_last_log_bytes{-1};
void TrackAlloc(void* p, size_t bytes) {
  if (p == nullptr) return;
  {
    std::lock_guard<std::mutex> lk(g_bmp_mu);
    g_bmp_sizes[p] = bytes;
  }
  const int64_t live = g_bmp_live_bytes.fetch_add(static_cast<int64_t>(bytes),
                                                  std::memory_order_relaxed) +
                       static_cast<int64_t>(bytes);
  g_bmp_live_count.fetch_add(1, std::memory_order_relaxed);
  int64_t peak = g_bmp_peak_bytes.load(std::memory_order_relaxed);
  while (live > peak &&
         !g_bmp_peak_bytes.compare_exchange_weak(peak, live)) {}
  int64_t last = g_bmp_last_log_bytes.load(std::memory_order_relaxed);
  if (std::llabs(live - last) >= 8ll * 1024 * 1024 &&
      g_bmp_last_log_bytes.compare_exchange_strong(last, live)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmBmpMem",
                        "live_mb=%.1f peak_mb=%.1f count=%lld",
                        live / 1048576.0,
                        g_bmp_peak_bytes.load(std::memory_order_relaxed) / 1048576.0,
                        static_cast<long long>(g_bmp_live_count.load(std::memory_order_relaxed)));
  }
}
void TrackFree(void* p) {
  if (p == nullptr) return;
  size_t bytes = 0;
  {
    std::lock_guard<std::mutex> lk(g_bmp_mu);
    auto it = g_bmp_sizes.find(p);
    if (it != g_bmp_sizes.end()) {
      bytes = it->second;
      g_bmp_sizes.erase(it);
    }
  }
  if (bytes != 0) {
    g_bmp_live_bytes.fetch_sub(static_cast<int64_t>(bytes), std::memory_order_relaxed);
    g_bmp_live_count.fetch_sub(1, std::memory_order_relaxed);
  }
}
}  // namespace

void ReleaseResource(void* resource) {
  TrackFree(resource);
  std::free(resource);
}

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
  TrackAlloc(pixels, count * sizeof(uint32_t));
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
  TrackAlloc(pixels, count * sizeof(uint32_t));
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

void RawFree(void* pixels) {
  TrackFree(pixels);
  std::free(pixels);
}

}  // namespace nestvm::runtime::bitmap_pixels
