// UI 桥接 JNI 面（设备侧桥轨取画/点击回灌通道）。
// 符号按 JNI 命名约定导出（Java_com_nestvm_host_NativeBridge_*）——不进
// runtime_contract 的 RegisterNatives 表（jni/ 不动），由 VM 标准 native 名
// 查找解析。编入 nestvm SHARED 目标（--exclude-libs 只放行 SHARED 直编单元，
// JNIEXPORT = default visibility）。
//
//   nativeGetViewSnapshot()   [B  —— 桥轨 last PresentedViewTree envelope
//                                  （View 快照/patch + draw 命令流，小端）
// 本 TU 同时锚定 bridge/ui_bridge_protocol.cc（RegisterUiBridgeProtocol）：
// 其加载自注册 SetViewTreeExporter/SetGlobalDrawSink 才会生效。
#include "bridge/bridge.h"
#include "framework/input/ui_bridge_input.h"
#include "bridge/ui_bridge_protocol.h"
#include "bridge/scene_protocol.h"
#include "framework/view_snapshot.h"
#include "runtime_session/app_process_manager.h"

#if defined(__ANDROID__)

#include <android/log.h>
#include <android/bitmap.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <malloc.h>
#include <atomic>

#include <chrono>
#include <condition_variable>
#include <cstring>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace {

// 锚定协议 TU + 模块加载即挂缝A/缝B（幂等）。
struct JniAnchor {
  JniAnchor() { nestvm::framework::RegisterUiBridgeProtocol(); }
} g_jni_anchor;

std::mutex g_external_window_mu;
std::condition_variable g_external_window_cv;
std::map<uint32_t, ANativeWindow*> g_external_windows;

}  // namespace

namespace nestvm::bridge {

void RegisterExternalNativeWindow(uint32_t guest_surface_id, void* native_window) {
  {
    std::lock_guard<std::mutex> lock(g_external_window_mu);
    g_external_windows[guest_surface_id] = static_cast<ANativeWindow*>(native_window);
  }
  g_external_window_cv.notify_all();
}

void UnregisterExternalNativeWindow(uint32_t guest_surface_id) {
  std::lock_guard<std::mutex> lock(g_external_window_mu);
  g_external_windows.erase(guest_surface_id);
}

void* FindExternalNativeWindow(uint32_t guest_surface_id) {
  std::lock_guard<std::mutex> lock(g_external_window_mu);
  auto found = g_external_windows.find(guest_surface_id);
  return found == g_external_windows.end() ? nullptr : found->second;
}

void* WaitExternalNativeWindow(uint32_t guest_surface_id, int timeout_ms) {
  std::unique_lock<std::mutex> lock(g_external_window_mu);
  g_external_window_cv.wait_for(
      lock, std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 0), [&] {
        return g_external_windows.find(guest_surface_id) !=
               g_external_windows.end();
      });
  auto found = g_external_windows.find(guest_surface_id);
  return found == g_external_windows.end() ? nullptr : found->second;
}

}  // namespace nestvm::bridge

extern "C" JNIEXPORT void JNICALL
Java_com_nestvm_host_NativeBridge_nativeRegisterExternalSurface(
    JNIEnv* env, jclass, jint guest_surface_id, jobject surface) {
  if (guest_surface_id <= 0 || surface == nullptr) return;
  ANativeWindow* window = ANativeWindow_fromSurface(env, surface);
  if (window == nullptr) return;
  ANativeWindow* previous = static_cast<ANativeWindow*>(
      nestvm::bridge::FindExternalNativeWindow(guest_surface_id));
  nestvm::bridge::RegisterExternalNativeWindow(guest_surface_id, window);
  if (previous != nullptr) ANativeWindow_release(previous);
}

extern "C" JNIEXPORT void JNICALL
Java_com_nestvm_host_NativeBridge_nativeUnregisterExternalSurface(
    JNIEnv*, jclass, jint guest_surface_id) {
  ANativeWindow* previous = static_cast<ANativeWindow*>(
      nestvm::bridge::FindExternalNativeWindow(guest_surface_id));
  nestvm::bridge::UnregisterExternalNativeWindow(guest_surface_id);
  if (previous != nullptr) ANativeWindow_release(previous);
}

extern "C" JNIEXPORT void JNICALL
Java_com_nestvm_host_NativeBridge_nativePurgeHostAllocator(JNIEnv*, jclass) {
#if defined(__ANDROID__) && defined(M_PURGE_ALL)
  ::mallopt(M_PURGE_ALL, 0);
#endif
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_nestvm_host_NativeBridge_nativeGetViewSnapshot(JNIEnv* env, jclass) {
  std::shared_ptr<const std::vector<uint8_t>> tree;
  std::vector<uint8_t> fallback;
  if (auto process = nestvm::session::AppProcessManager::Instance().Active()) {
    std::lock_guard<std::mutex> lock(process->snapshot_mu);
    tree = process->last_view_tree;
  } else {
    fallback = nestvm::bridge::CopyLastPresentedViewTree();
  }
  const uint8_t* data = tree != nullptr ? tree->data() : fallback.data();
  const size_t size = tree != nullptr ? tree->size() : fallback.size();
  if (size == 0) return nullptr;
  jbyteArray arr = env->functions->NewByteArray(env, static_cast<jsize>(size));
  if (arr != nullptr) {
    env->functions->SetByteArrayRegion(env, arr, 0, static_cast<jsize>(size),
                                       reinterpret_cast<const jbyte*>(data));
  }
  return arr;
}

// 整屏像素型 Drawable 规格按句柄回取（宿主首次见到 [kind=6][id] 时调用）。
extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_nestvm_host_NativeBridge_nativeGetDrawableSpec(JNIEnv* env, jclass,
                                                        jlong id) {
  auto spec = nestvm::framework::GetDrawableSpecByHandle(
      static_cast<uint64_t>(id));
  if (!spec || spec->empty()) return nullptr;
  jbyteArray arr =
      env->functions->NewByteArray(env, static_cast<jsize>(spec->size()));
  if (arr != nullptr) {
    env->functions->SetByteArrayRegion(env, arr, 0,
                                       static_cast<jsize>(spec->size()),
                                       reinterpret_cast<const jbyte*>(spec->data()));
  }
  return arr;
}

// 句柄型场景资源负载按句柄回取（宿主首次见到 payload_mode=1 的资源时调用）。
extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_nestvm_host_NativeBridge_nativeGetSceneResourcePayload(JNIEnv* env, jclass,
                                                                jlong handle) {
  auto payload = nestvm::bridge::GetSceneResourcePayloadByHandle(
      static_cast<uint64_t>(handle));
  if (!payload || payload->empty()) return nullptr;
  static std::atomic<uint64_t> dbg_fetches{0};
  static std::atomic<uint64_t> dbg_bytes{0};
  if (payload->size() > 500000) {
    const uint64_t n = dbg_fetches.fetch_add(1) + 1;
    const uint64_t b = dbg_bytes.fetch_add(payload->size()) + payload->size();
    if (n <= 60 || (n % 20) == 0) {
      __android_log_print(ANDROID_LOG_WARN, "NestVmBigBmp",
                          "jni-fetch n=%llu handle=%llu size=%zu total_mb=%.1f",
                          static_cast<unsigned long long>(n),
                          static_cast<unsigned long long>(handle), payload->size(),
                          b / 1048576.0);
    }
  }
  jbyteArray arr =
      env->functions->NewByteArray(env, static_cast<jsize>(payload->size()));
  if (arr != nullptr) {
    env->functions->SetByteArrayRegion(
        env, arr, 0, static_cast<jsize>(payload->size()),
        reinterpret_cast<const jbyte*>(payload->data()));
  }
  return arr;
}

// 句柄型 raw ARGB 资源直接解码成宿主 Bitmap：native 侧已持有 [w][h][ARGB] 载荷，
// 走 AndroidBitmap_lockPixels 一次 swizzle 写入 RGBA，避免 Java 堆里再分配
// 数 MB byte[] + int[]（ART large-object free list 会为此常驻几十 MB）。
extern "C" JNIEXPORT jobject JNICALL
Java_com_nestvm_host_NativeBridge_nativeDecodeSceneResourceBitmap(JNIEnv* env, jclass,
                                                                  jlong handle) {
  auto payload = nestvm::bridge::GetSceneResourcePayloadByHandle(
      static_cast<uint64_t>(handle));
  if (!payload || payload->size() < 8) return nullptr;
  int32_t width = 0;
  int32_t height = 0;
  std::memcpy(&width, payload->data(), sizeof(width));
  std::memcpy(&height, payload->data() + 4, sizeof(height));
  if (width <= 0 || height <= 0) return nullptr;
  const uint64_t count =
      static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
  if (count == 0 || count > (16ull << 20) ||
      payload->size() != 8 + static_cast<size_t>(count) * sizeof(uint32_t)) {
    return nullptr;
  }
  static std::mutex init_mu;
  static jclass bitmap_class = nullptr;
  static jmethodID create_bitmap = nullptr;
  static jobject config_argb8888 = nullptr;
  {
    std::lock_guard<std::mutex> lock(init_mu);
    if (bitmap_class == nullptr) {
      jclass local_bitmap = env->functions->FindClass(env, "android/graphics/Bitmap");
      jclass local_config =
          env->functions->FindClass(env, "android/graphics/Bitmap$Config");
      if (local_bitmap == nullptr || local_config == nullptr) return nullptr;
      jfieldID field = env->functions->GetStaticFieldID(
          env, local_config, "ARGB_8888", "Landroid/graphics/Bitmap$Config;");
      if (field == nullptr) return nullptr;
      jobject local_argb = env->functions->GetStaticObjectField(env, local_config, field);
      jmethodID mid = env->functions->GetStaticMethodID(
          env, local_bitmap, "createBitmap",
          "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
      if (local_argb == nullptr || mid == nullptr) return nullptr;
      bitmap_class = static_cast<jclass>(
          env->functions->NewGlobalRef(env, local_bitmap));
      config_argb8888 = env->functions->NewGlobalRef(env, local_argb);
      create_bitmap = mid;
      env->functions->DeleteLocalRef(env, local_bitmap);
      env->functions->DeleteLocalRef(env, local_config);
      env->functions->DeleteLocalRef(env, local_argb);
    }
  }
  jobject bitmap = env->functions->CallStaticObjectMethod(
      env, bitmap_class, create_bitmap, static_cast<jint>(width),
      static_cast<jint>(height), config_argb8888);
  if (bitmap == nullptr) return nullptr;
  AndroidBitmapInfo info{};
  if (AndroidBitmap_getInfo(env, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS) {
    return nullptr;
  }
  void* dst = nullptr;
  if (AndroidBitmap_lockPixels(env, bitmap, &dst) != ANDROID_BITMAP_RESULT_SUCCESS ||
      dst == nullptr) {
    return nullptr;
  }
  const uint32_t* src =
      reinterpret_cast<const uint32_t*>(payload->data() + 8);
  uint32_t* out = static_cast<uint32_t*>(dst);
  // Android ARGB_8888 位图内部要求 premultiplied alpha，内存字节序 R,G,B,A；
  // guest 侧像素为 straight alpha 的 Java int 0xAARRGGBB（小端 B,G,R,A）。
  // 交换 R/B 的同时按 alpha 预乘，否则透明的白色像素在宿主合成时会被当成
  // 未预乘的亮色叠加出来（白底/白边瑕疵）。
  for (uint64_t i = 0; i < count; ++i) {
    const uint32_t px = src[i];
    const uint32_t a = px >> 24;
    uint32_t r = (px >> 16) & 0xFFu;
    uint32_t g = (px >> 8) & 0xFFu;
    uint32_t b = px & 0xFFu;
    if (a != 255u) {
      r = (r * a + 127u) / 255u;
      g = (g * a + 127u) / 255u;
      b = (b * a + 127u) / 255u;
    }
    out[i] = (a << 24) | (b << 16) | (g << 8) | r;
  }
  AndroidBitmap_unlockPixels(env, bitmap);
  return bitmap;
}

// 把 [ARGB little-endian] 像素负载（payload->data()+offset）写入宿主 Bitmap。
static jobject DecodeArgbPayloadToHostBitmap(JNIEnv* env,
                                             const uint8_t* src_argb,
                                             int32_t width, int32_t height) {
  if (src_argb == nullptr || width <= 0 || height <= 0) return nullptr;
  const uint64_t count =
      static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
  if (count == 0 || count > (16ull << 20)) return nullptr;
  static std::mutex init_mu;
  static jclass bitmap_class = nullptr;
  static jmethodID create_bitmap = nullptr;
  static jobject config_argb8888 = nullptr;
  {
    std::lock_guard<std::mutex> lock(init_mu);
    if (bitmap_class == nullptr) {
      jclass local_bitmap = env->functions->FindClass(env, "android/graphics/Bitmap");
      jclass local_config =
          env->functions->FindClass(env, "android/graphics/Bitmap$Config");
      if (local_bitmap == nullptr || local_config == nullptr) return nullptr;
      jfieldID field = env->functions->GetStaticFieldID(
          env, local_config, "ARGB_8888", "Landroid/graphics/Bitmap$Config;");
      if (field == nullptr) return nullptr;
      jobject local_argb = env->functions->GetStaticObjectField(env, local_config, field);
      jmethodID mid = env->functions->GetStaticMethodID(
          env, local_bitmap, "createBitmap",
          "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
      if (local_argb == nullptr || mid == nullptr) return nullptr;
      bitmap_class = static_cast<jclass>(env->functions->NewGlobalRef(env, local_bitmap));
      config_argb8888 = env->functions->NewGlobalRef(env, local_argb);
      create_bitmap = mid;
      env->functions->DeleteLocalRef(env, local_bitmap);
      env->functions->DeleteLocalRef(env, local_config);
      env->functions->DeleteLocalRef(env, local_argb);
    }
  }
  jobject bitmap = env->functions->CallStaticObjectMethod(
      env, bitmap_class, create_bitmap, static_cast<jint>(width),
      static_cast<jint>(height), config_argb8888);
  if (bitmap == nullptr) return nullptr;
  AndroidBitmapInfo info{};
  if (AndroidBitmap_getInfo(env, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS) {
    return nullptr;
  }
  void* dst = nullptr;
  if (AndroidBitmap_lockPixels(env, bitmap, &dst) != ANDROID_BITMAP_RESULT_SUCCESS ||
      dst == nullptr) {
    return nullptr;
  }
  const size_t row_bytes = static_cast<size_t>(width) * 4;
  for (int32_t y = 0; y < height; ++y) {
    const uint8_t* src_row = src_argb + static_cast<size_t>(y) * row_bytes;
    uint8_t* dst_row = static_cast<uint8_t*>(dst) +
                        static_cast<size_t>(y) * info.stride;
    // 源为 straight ARGB（内存 B,G,R,A），宿主 Bitmap 需要 premul RGBA。
    for (int32_t x = 0; x < width; ++x) {
      const uint8_t* p = src_row + static_cast<size_t>(x) * 4;
      uint8_t* q = dst_row + static_cast<size_t>(x) * 4;
      const uint32_t a = p[3];
      if (a == 255u) {
        q[0] = p[2];  // R
        q[1] = p[1];  // G
        q[2] = p[0];  // B
        q[3] = 255u;
      } else if (a == 0u) {
        q[0] = 0u;
        q[1] = 0u;
        q[2] = 0u;
        q[3] = 0u;
      } else {
        q[0] = static_cast<uint8_t>((p[2] * a + 127u) / 255u);
        q[1] = static_cast<uint8_t>((p[1] * a + 127u) / 255u);
        q[2] = static_cast<uint8_t>((p[0] * a + 127u) / 255u);
        q[3] = static_cast<uint8_t>(a);
      }
    }
  }
  AndroidBitmap_unlockPixels(env, bitmap);
  return bitmap;
}

// 整屏像素型 Drawable 规格（[kind=5][w][h][ARGB]）直接由 native 解码成宿主
// Bitmap，绕过 Java byte[] 回取 + int[] 中转，消除 ART/bionic large-object
// 分配器的数十 MB 常驻空闲块与每规格 10MB 级拷贝。
extern "C" JNIEXPORT jobject JNICALL
Java_com_nestvm_host_NativeBridge_nativeDecodeDrawableSpecBitmap(
    JNIEnv* env, jclass, jlong id) {
  auto spec = nestvm::framework::GetDrawableSpecByHandle(static_cast<uint64_t>(id));
  if (!spec || spec->size() < 9 || spec->data()[0] != 5) return nullptr;
  int32_t width = 0;
  int32_t height = 0;
  std::memcpy(&width, spec->data() + 1, sizeof(width));
  std::memcpy(&height, spec->data() + 5, sizeof(height));
  if (width <= 0 || height <= 0) return nullptr;
  const uint64_t count =
      static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
  if (count == 0 || count > (16ull << 20) ||
      spec->size() != 9 + static_cast<size_t>(count) * sizeof(uint32_t)) {
    return nullptr;
  }
  return DecodeArgbPayloadToHostBitmap(env, spec->data() + 9, width, height);
}

// 常驻会话点击入队（runtime_contract.cpp：活会话内由会话线程派发 guest
// listener；返回 false = 无活会话）。
extern "C" bool NestVmSessionEnqueueObjectClick(uint32_t object_id);
extern "C" bool NestVmSessionEnqueueFocus(uint32_t object_id, int32_t focused);
extern "C" bool NestVmSessionEnqueueAdapterClick(uint32_t object_id, int32_t position,
                                                int64_t row_id);
extern "C" bool NestVmSessionEnqueueAdapterSelection(uint32_t object_id, int32_t position);

// 按快照 handle.object_id 的点击入队（宿主物化器推荐路径：guest View 身份
// 稳定，mId==0 的视图不会误命中其它无 id View）。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewObjectClick(JNIEnv* env, jclass,
                                                               jint object_id) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueObjectClick(id)) {
    status = "queued objectId=" + std::to_string(id);
  } else {
    status = nestvm::bridge::InjectGuestObjectClick(nullptr, id);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewFocus(JNIEnv* env, jclass,
                                                         jint object_id,
                                                         jboolean focused) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueFocus(id, focused == JNI_TRUE ? 1 : 0)) {
    status = "queued objectId=" + std::to_string(id) +
             " focus=" + (focused == JNI_TRUE ? "1" : "0");
  } else {
    status = nestvm::bridge::InjectGuestObjectFocus(nullptr, id, focused == JNI_TRUE);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewAdapter(JNIEnv* env, jclass,
                                                           jint object_id, jint position,
                                                           jlong row_id) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueAdapterClick(id, position, row_id)) {
    status = "queued objectId=" + std::to_string(id) + " adapter-position=" +
             std::to_string(position);
  } else {
    status = nestvm::bridge::InjectGuestObjectAdapterClick(nullptr, id, position, row_id);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewAdapterSelection(
    JNIEnv* env, jclass, jint object_id, jint position) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueAdapterSelection(id, position)) {
    status = "queued objectId=" + std::to_string(id) + " selection-position=" +
             std::to_string(position);
  } else {
    status = nestvm::bridge::InjectGuestObjectAdapterSelection(nullptr, id, position);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

extern "C" bool NestVmSessionEnqueueLongClick(uint32_t object_id);
extern "C" bool NestVmSessionEnqueueText(uint32_t object_id, const char* text, size_t len);
extern "C" bool NestVmSessionEnqueueSeek(uint32_t object_id, int32_t progress, int32_t phase);
extern "C" bool NestVmSessionEnqueueRating(uint32_t object_id, int32_t milli_rating);
extern "C" bool NestVmSessionEnqueueScroll(uint32_t object_id, int32_t x, int32_t y);
extern "C" bool NestVmSessionEnqueueDrawer(uint32_t object_id, int32_t open);
extern "C" bool NestVmSessionEnqueueMenuClick(uint32_t object_id, int32_t index);
extern "C" bool NestVmSessionEnqueueFields(uint32_t object_id, int32_t a, int32_t b, int32_t c);

// 长按回灌：host 长按 -> objectId -> guest performLongClick。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewLongClick(JNIEnv* env, jclass,
                                                             jint object_id) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueLongClick(id)) {
    status = "queued objectId=" + std::to_string(id);
  } else {
    status = nestvm::bridge::InjectGuestObjectLongClick(nullptr, id);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

// 文本输入回灌：host EditText 键入 -> objectId + UTF-8 文本 -> guest setText。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewText(JNIEnv* env, jclass, jint object_id,
                                                        jstring text) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string value;
  if (text != nullptr) {
    const char* utf = env->functions->GetStringUTFChars(env, text, nullptr);
    if (utf != nullptr) {
      value.assign(utf);
      env->functions->ReleaseStringUTFChars(env, text, utf);
    }
  }
  std::string status;
  if (NestVmSessionEnqueueText(id, value.data(), value.size())) {
    status = "queued objectId=" + std::to_string(id) + " text-len=" +
             std::to_string(value.size());
  } else {
    status = nestvm::bridge::InjectGuestObjectText(nullptr, id, value);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

// SeekBar 拖拽回灌：host SeekBar -> objectId + progress/phase -> guest listener。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewSeek(JNIEnv* env, jclass, jint object_id,
                                                        jint progress, jint phase) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueSeek(id, progress, phase)) {
    status = "queued objectId=" + std::to_string(id) + " seek-phase=" +
             std::to_string(phase) + " value=" + std::to_string(progress);
  } else {
    status = nestvm::bridge::InjectGuestObjectSeek(nullptr, id, progress, phase);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

// RatingBar 拖星回灌：host RatingBar -> objectId + milliRating -> guest listener。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewRating(JNIEnv* env, jclass, jint object_id,
                                                          jint milli_rating) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueRating(id, milli_rating)) {
    status = "queued objectId=" + std::to_string(id) + " rating-milli=" +
             std::to_string(milli_rating);
  } else {
    status = nestvm::bridge::InjectGuestObjectRating(nullptr, id, milli_rating);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

// Scrollable 回灌：host 本地 viewport -> objectId + 最终 scrollTo(x,y)。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewScroll(JNIEnv* env, jclass, jint object_id,
                                                          jint x, jint y) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueScroll(id, x, y)) {
    status = "queued objectId=" + std::to_string(id) + " scroll=" +
             std::to_string(x) + "," + std::to_string(y);
  } else {
    status = nestvm::bridge::InjectGuestObjectScroll(nullptr, id, x, y);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

// DrawerLayout 开合回灌：host 手势开合 -> objectId + open -> guest listener。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewDrawer(JNIEnv* env, jclass, jint object_id,
                                                          jboolean open) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueDrawer(id, open ? 1 : 0)) {
    status = "queued objectId=" + std::to_string(id) + " drawer-open=" +
             (open ? "1" : "0");
  } else {
    status = nestvm::bridge::InjectGuestObjectDrawer(nullptr, id, open == JNI_TRUE);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

// Toolbar 菜单项点击回灌：host 真 Toolbar 溢出菜单 -> objectId + index。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewMenuClick(JNIEnv* env, jclass,
                                                             jint object_id, jint index) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueMenuClick(id, index)) {
    status = "queued objectId=" + std::to_string(id) + " menu-index=" +
             std::to_string(index);
  } else {
    status = nestvm::bridge::InjectGuestObjectMenuClick(nullptr, id, index);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

// 选择器字段回灌：host 真 DatePicker/TimePicker -> objectId + (a,b,c)。
extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchViewFields(JNIEnv* env, jclass, jint object_id,
                                                          jint a, jint b, jint c) {
  uint32_t id = static_cast<uint32_t>(object_id);
  std::string status;
  if (NestVmSessionEnqueueFields(id, a, b, c)) {
    status = "queued objectId=" + std::to_string(id) + " fields=" + std::to_string(a) + "," +
             std::to_string(b) + "," + std::to_string(c);
  } else {
    status = nestvm::bridge::InjectGuestObjectFields(nullptr, id, a, b, c);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

// 弹层回灌（PopupMenu 菜单项点击 / PopupWindow 外点关闭）：token + kind + index。
extern "C" bool NestVmSessionEnqueuePopupEvent(uint32_t token, int32_t kind, int32_t index);

extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeDispatchPopupEvent(JNIEnv* env, jclass, jint token,
                                                          jint kind, jint index) {
  uint32_t t = static_cast<uint32_t>(token);
  std::string status;
  if (NestVmSessionEnqueuePopupEvent(t, kind, index)) {
    status = "queued token=" + std::to_string(t) + " kind=" + std::to_string(kind) +
             " index=" + std::to_string(index);
  } else {
    status = nestvm::bridge::InjectGuestObjectPopup(nullptr, t, kind, index);
  }
  return env->functions->NewStringUTF(env, status.c_str());
}

#else  // !__ANDROID__（宿主测试构建不编本 TU 的 JNI 段）

namespace nestvm::bridge {
// 占位锚（非 Android 构建只用协议面，无 JNI 消费者）。
void UiBridgeJniHostAnchor() { nestvm::framework::RegisterUiBridgeProtocol(); }
}  // namespace nestvm::bridge

#endif
