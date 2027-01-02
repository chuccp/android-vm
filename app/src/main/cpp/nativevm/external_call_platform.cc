// External ABI dispatch: DispatchPlatformRuntime.
#include "nativevm/external_call.h"
#include "apk_resources/session.h"
#include "runtime_lib/diag_log.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <net/if.h>
#include <netinet/in.h>
#include <fnmatch.h>
#include <regex.h>
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <sys/time.h>
#include <sys/times.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>
#include <map>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <sys/socket.h>
#if defined(__ANDROID__)
#include <sys/system_properties.h>
#include <sys/eventfd.h>
#include <pwd.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/choreographer.h>
#include <EGL/egl.h>
#include <dlfcn.h>
#include "core/object_access.h"
#include "core/bitmap_pixels.h"
#include "core/surface_texture_bridge.h"
#include "core/runtime_state.h"
#include "core/scope_state.h"
#include "framework/input/ui_bridge_input.h"
#include "memory/heap.h"
#include "vm_jni/jni_env.h"
#define NESTVM_ZLOG(...) NESTVM_VERBOSE_LOGI("NestVmZlib", __VA_ARGS__)
#else
#define NESTVM_ZLOG(...) ((void)0)
#endif

namespace nestvm::nativevm {
namespace {

// Bionic's guest ABI values.  In particular, AF_INET6 is 10 on Android while
// macOS uses 30, and the guest EAI_* values are the positive Bionic values.
constexpr int kGuestAfInet6 = 10;
constexpr uint32_t kGuestAiPassive = 0x00000001u;
constexpr uint32_t kGuestAiCanonname = 0x00000002u;
constexpr uint32_t kGuestAiNumerichost = 0x00000004u;
constexpr uint32_t kGuestAiNumericserv = 0x00000008u;
constexpr uint32_t kGuestAiAll = 0x00000100u;
constexpr uint32_t kGuestAiAddrconfig = 0x00000400u;
constexpr uint32_t kGuestAiV4mapped = 0x00000800u;
constexpr uint32_t kGuestAiMask = kGuestAiPassive | kGuestAiCanonname |
                                  kGuestAiNumerichost | kGuestAiNumericserv |
                                  kGuestAiAll | kGuestAiAddrconfig |
                                  kGuestAiV4mapped;

constexpr int kGuestEaiAddrfamily = 1;
constexpr int kGuestEaiAgain = 2;
constexpr int kGuestEaiBadflags = 3;
constexpr int kGuestEaiFail = 4;
constexpr int kGuestEaiFamily = 5;
constexpr int kGuestEaiMemory = 6;
constexpr int kGuestEaiNodata = 7;
constexpr int kGuestEaiNoname = 8;
constexpr int kGuestEaiService = 9;
constexpr int kGuestEaiSocktype = 10;
constexpr int kGuestEaiSystem = 11;
constexpr int kGuestEaiBadhints = 12;
constexpr int kGuestEaiProtocol = 13;
constexpr int kGuestEaiOverflow = 14;

constexpr uint64_t kGuestAddrinfoSize = 48;
constexpr uint64_t kGuestAddrinfoCanonname = 24;
constexpr uint64_t kGuestAddrinfoAddr = 32;
constexpr uint64_t kGuestAddrinfoNext = 40;

int TranslateGuestFamilyToHost(int family) {
  return family == kGuestAfInet6 ? AF_INET6 : family;
}

int TranslateHostFamilyToGuest(int family) {
  return family == AF_INET6 ? kGuestAfInet6 : family;
}

// 判断当前宿主进程所在网络是否有可用的 IPv6 出口路由。
// Android 模拟器（QEMU SLIRP）只有 fec0::/64 本地地址、没有 IPv6 默认路由，
// 但 DNS 仍会返回 AAAA 记录；部分 native 网络库（如 XcdnEngine）会先拿到
// 一串 AAAA 并在用尽重试次数后直接放弃，不会回落到同一结果里的 A 记录，
// 导致资源/登录接口在模拟器上永远失败。这里用一次无报文 UDP connect 做
// 路由探测（ENETUNREACH/EHOSTUNREACH 即视为无 IPv6 出口），AF_UNSPEC 查询
// 在无 IPv6 出口时优先只返回 IPv4，行为等同真实无 IPv6 的 Android 网络。
bool HostIPv6RouteAvailable() {
#if defined(__ANDROID__)
  static std::atomic<int64_t> probe_sec{-1};
  static std::atomic<bool> probe_ok{false};
  const int64_t now = static_cast<int64_t>(::time(nullptr));
  const int64_t last = probe_sec.load(std::memory_order_relaxed);
  if (last >= 0 && now - last >= 0 && now - last < 10) {
    return probe_ok.load(std::memory_order_relaxed);
  }
  int fd = ::socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  bool ok = false;
  if (fd >= 0) {
    struct sockaddr_in6 dst {};
    dst.sin6_family = AF_INET6;
    dst.sin6_port = htons(53);
    ::inet_pton(AF_INET6, "2001:4860:4860::8888", &dst.sin6_addr);
    if (::connect(fd, reinterpret_cast<const struct sockaddr*>(&dst),
                  sizeof(dst)) == 0) {
      ok = true;
    } else {
      const int e = errno;
      // 无路由/地址不可用：明确无 IPv6 出口；其他错误（如权限）保守当作可用，
      // 避免误删 IPv6 结果影响可正常 IPv6 联网的设备。
      ok = (e != ENETUNREACH && e != EHOSTUNREACH && e != EADDRNOTAVAIL);
    }
    ::close(fd);
  } else {
    ok = true;
  }
  probe_ok.store(ok, std::memory_order_relaxed);
  probe_sec.store(now, std::memory_order_relaxed);
  return ok;
#else
  return true;
#endif
}

int TranslateGuestGaiFlags(uint32_t flags) {
  if ((flags & ~kGuestAiMask) != 0) return -1;
  int host_flags = 0;
  if (flags & kGuestAiPassive) host_flags |= AI_PASSIVE;
  if (flags & kGuestAiCanonname) host_flags |= AI_CANONNAME;
  if (flags & kGuestAiNumerichost) host_flags |= AI_NUMERICHOST;
  if (flags & kGuestAiNumericserv) host_flags |= AI_NUMERICSERV;
  if (flags & kGuestAiAll) host_flags |= AI_ALL;
  if (flags & kGuestAiAddrconfig) host_flags |= AI_ADDRCONFIG;
  if (flags & kGuestAiV4mapped) host_flags |= AI_V4MAPPED;
  return host_flags;
}

int TranslateHostGaiError(int error) {
  if (error == EAI_AGAIN) return kGuestEaiAgain;
  if (error == EAI_BADFLAGS) return kGuestEaiBadflags;
  if (error == EAI_FAIL) return kGuestEaiFail;
  if (error == EAI_FAMILY) return kGuestEaiFamily;
  if (error == EAI_MEMORY) return kGuestEaiMemory;
  if (error == EAI_NONAME) return kGuestEaiNoname;
  if (error == EAI_SERVICE) return kGuestEaiService;
  if (error == EAI_SOCKTYPE) return kGuestEaiSocktype;
  if (error == EAI_SYSTEM) return kGuestEaiSystem;
#ifdef EAI_ADDRFAMILY
  if (error == EAI_ADDRFAMILY) return kGuestEaiAddrfamily;
#endif
#ifdef EAI_NODATA
  if (error == EAI_NODATA) return kGuestEaiNodata;
#endif
#ifdef EAI_BADHINTS
  if (error == EAI_BADHINTS) return kGuestEaiBadhints;
#endif
#ifdef EAI_PROTOCOL
  if (error == EAI_PROTOCOL) return kGuestEaiProtocol;
#endif
#ifdef EAI_OVERFLOW
  if (error == EAI_OVERFLOW) return kGuestEaiOverflow;
#endif
  return kGuestEaiFail;
}

constexpr uint64_t kAssetManagerToken = 0x41410001ull;

struct AssetEntry {
  std::vector<uint8_t> bytes;          // deflate/回退路径：整条目堆拷贝
  std::shared_ptr<const void> holder;  // 零拷贝路径：保活 APK 只读映射
  const uint8_t* data = nullptr;       // 统一读取面（view 优先，回落 bytes）
  size_t size = 0;
  size_t offset = 0;
  uint64_t guest_buffer = 0;
  size_t guest_buffer_size = 0;
  std::string name;                    // 诊断：资产名
  uint64_t total_read = 0;             // 诊断：累计读出字节
  uint64_t read_calls = 0;             // 诊断：读调用次数
};

std::mutex& AssetTableMutex() {
  static std::mutex mutex;
  return mutex;
}

std::unordered_map<uint64_t, AssetEntry>& AssetTable() {
  static std::unordered_map<uint64_t, AssetEntry> table;
  return table;
}

uint64_t NextAssetHandle() {
  static uint64_t next = 0x41420000ull;
  std::lock_guard<std::mutex> lock(AssetTableMutex());
  return next++;
}


// Android NDK libmediandk 宿主桥接：AMediaFormat / AMediaCodec。
// 句柄用 VM 内部 ID 表示，宿主对象地址不出现在 guest 地址空间。
struct GuestMediaCodecEntry {
  void *host = nullptr;
  uint64_t guest_buffer = 0;
  size_t guest_buffer_size = 0;
  uint64_t output_buffer = 0;
  size_t output_buffer_size = 0;
  std::unordered_map<uint64_t, std::pair<void *, size_t>> input_buffers;
};

struct HostMediaApi {
  void *lib = nullptr;
  void *(*format_new)() = nullptr;
  void (*format_delete)(void *) = nullptr;
  void (*format_setString)(void *, const char *, const char *) = nullptr;
  void (*format_setInt32)(void *, const char *, int32_t) = nullptr;
  void (*format_setInt64)(void *, const char *, int64_t) = nullptr;
  void (*format_setFloat)(void *, const char *, float) = nullptr;
  void (*format_setBuffer)(void *, const char *, const void *, size_t) = nullptr;
  void *(*codec_createDecoderByType)(const char *) = nullptr;
  void *(*codec_createEncoderByType)(const char *) = nullptr;
  int (*codec_configure)(void *, void *, void *, void *, uint32_t) = nullptr;
  int (*codec_start)(void *) = nullptr;
  int (*codec_stop)(void *) = nullptr;
  int (*codec_flush)(void *) = nullptr;
  int (*codec_delete)(void *) = nullptr;
  void *(*codec_getInputBuffer)(void *, uint64_t, uint64_t *) = nullptr;
  int (*codec_queueInputBuffer)(void *, uint64_t, int64_t, uint64_t, uint64_t,
                                uint32_t) = nullptr;
  int64_t (*codec_dequeueInputBuffer)(void *, int64_t) = nullptr;
  int64_t (*codec_dequeueOutputBuffer)(void *, void *, int64_t) = nullptr;
  int (*codec_releaseOutputBuffer)(void *, uint64_t, uint32_t) = nullptr;
  uint8_t *(*codec_getOutputBuffer)(void *, uint64_t, size_t *) = nullptr;
  void *(*codec_getOutputFormat)(void *) = nullptr;
  bool (*format_getInt32)(void *, const char *, int32_t *) = nullptr;
  bool (*format_getString)(void *, const char *, const char **) = nullptr;
  void *(*extractor_new)() = nullptr;
  int (*extractor_delete)(void *) = nullptr;
  int (*extractor_setDataSourceFd)(void *, int, int64_t, int64_t) = nullptr;
  uint64_t (*extractor_getTrackCount)(void *) = nullptr;
  void *(*extractor_getTrackFormat)(void *, uint64_t) = nullptr;
  int (*extractor_selectTrack)(void *, uint64_t) = nullptr;
  int64_t (*extractor_readSampleData)(void *, uint8_t *, uint64_t) = nullptr;
  int64_t (*extractor_getSampleTime)(void *) = nullptr;
  bool (*extractor_advance)(void *) = nullptr;
};

HostMediaApi &HostMedia() {
  static HostMediaApi api = [] {
    HostMediaApi a;
    void *lib = ::dlopen("libmediandk.so", RTLD_NOW | RTLD_LOCAL);
    if (lib == nullptr) return a;
    a.lib = lib;
#define NESTVM_LOAD_MEDIA(field, symbol) \
  a.field = reinterpret_cast<decltype(a.field)>(::dlsym(lib, symbol))
    NESTVM_LOAD_MEDIA(format_new, "AMediaFormat_new");
    NESTVM_LOAD_MEDIA(format_delete, "AMediaFormat_delete");
    NESTVM_LOAD_MEDIA(format_setString, "AMediaFormat_setString");
    NESTVM_LOAD_MEDIA(format_setInt32, "AMediaFormat_setInt32");
    NESTVM_LOAD_MEDIA(format_setInt64, "AMediaFormat_setInt64");
    NESTVM_LOAD_MEDIA(format_setFloat, "AMediaFormat_setFloat");
    NESTVM_LOAD_MEDIA(format_setBuffer, "AMediaFormat_setBuffer");
    NESTVM_LOAD_MEDIA(codec_createDecoderByType,
                     "AMediaCodec_createDecoderByType");
    NESTVM_LOAD_MEDIA(codec_createEncoderByType,
                     "AMediaCodec_createEncoderByType");
    NESTVM_LOAD_MEDIA(codec_configure, "AMediaCodec_configure");
    NESTVM_LOAD_MEDIA(codec_start, "AMediaCodec_start");
    NESTVM_LOAD_MEDIA(codec_stop, "AMediaCodec_stop");
    NESTVM_LOAD_MEDIA(codec_flush, "AMediaCodec_flush");
    NESTVM_LOAD_MEDIA(codec_delete, "AMediaCodec_delete");
    NESTVM_LOAD_MEDIA(codec_getInputBuffer, "AMediaCodec_getInputBuffer");
    NESTVM_LOAD_MEDIA(codec_queueInputBuffer, "AMediaCodec_queueInputBuffer");
    NESTVM_LOAD_MEDIA(codec_dequeueInputBuffer,
                     "AMediaCodec_dequeueInputBuffer");
    NESTVM_LOAD_MEDIA(codec_dequeueOutputBuffer,
                     "AMediaCodec_dequeueOutputBuffer");
    NESTVM_LOAD_MEDIA(codec_releaseOutputBuffer,
                     "AMediaCodec_releaseOutputBuffer");
    NESTVM_LOAD_MEDIA(codec_getOutputBuffer, "AMediaCodec_getOutputBuffer");
    NESTVM_LOAD_MEDIA(codec_getOutputFormat, "AMediaCodec_getOutputFormat");
    NESTVM_LOAD_MEDIA(format_getInt32, "AMediaFormat_getInt32");
    NESTVM_LOAD_MEDIA(format_getString, "AMediaFormat_getString");
    NESTVM_LOAD_MEDIA(extractor_new, "AMediaExtractor_new");
    NESTVM_LOAD_MEDIA(extractor_delete, "AMediaExtractor_delete");
    NESTVM_LOAD_MEDIA(extractor_setDataSourceFd,
                     "AMediaExtractor_setDataSourceFd");
    NESTVM_LOAD_MEDIA(extractor_getTrackCount,
                     "AMediaExtractor_getTrackCount");
    NESTVM_LOAD_MEDIA(extractor_getTrackFormat,
                     "AMediaExtractor_getTrackFormat");
    NESTVM_LOAD_MEDIA(extractor_selectTrack, "AMediaExtractor_selectTrack");
    NESTVM_LOAD_MEDIA(extractor_readSampleData,
                     "AMediaExtractor_readSampleData");
    NESTVM_LOAD_MEDIA(extractor_getSampleTime,
                     "AMediaExtractor_getSampleTime");
    NESTVM_LOAD_MEDIA(extractor_advance, "AMediaExtractor_advance");
#undef NESTVM_LOAD_MEDIA
    return a;
  }();
  return api;
}

std::mutex &MediaNdkMutex() {
  static std::mutex mutex;
  return mutex;
}

std::unordered_map<uint64_t, void *> &GuestMediaFormats() {
  static std::unordered_map<uint64_t, void *> formats;
  return formats;
}

std::unordered_map<uint64_t, GuestMediaCodecEntry> &GuestMediaCodecs() {
  static std::unordered_map<uint64_t, GuestMediaCodecEntry> codecs;
  return codecs;
}

std::unordered_map<uint64_t, void *> &GuestMediaExtractors() {
  static std::unordered_map<uint64_t, void *> extractors;
  return extractors;
}

uint64_t &NextMediaHandle() {
  static uint64_t next = 0x4d45444130000001ull;
  return next;
}

#if defined(__ANDROID__)
// 与 framework/view_snapshot.cc 的 StableViewId 保持一致：Surface/SurfaceTexture
// 的稳定 id 是 Guest 快照与宿主 SurfaceHostView 注册 ANativeWindow 的键。
uint32_t StableGuestObjectId(nestvm::runtime::VMState *state,
                             nestvm::runtime::VObject *object) {
  if (object == nullptr) return 0;
  if (state != nullptr && state->heap != nullptr) {
    uint32_t identity = state->heap->ObjectIdentity(object);
    if (identity != 0u) return identity;
  }
  uint64_t h = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(object)) >> 4;
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdULL;
  h ^= h >> 33;
  h *= 0xc4ceb9fe1a85ec53ULL;
  h ^= h >> 33;
  uint32_t id = static_cast<uint32_t>(h);
  if (id == 0u || id == 0xFFFFFFFFu) id ^= 0xa5a5a5a5u;
  return id;
}

nestvm::jni::JNIEnvExt *HostJniEnv() {
  nestvm::jni::JNIEnvExt *env = nestvm::jni::CurrentThreadJNIEnv();
  if (env == nullptr) env = nestvm::jni::CurrentJNIEnv();
  return env;
}

nestvm::runtime::VObject *GuestFieldObject(
    nestvm::runtime::VObject *object, const char *name) {
  if (object == nullptr || object->klass == nullptr) return nullptr;
  nestvm::runtime::VField *field =
      nestvm::runtime::object_access::FindInstanceField(object->klass, name);
  if (field == nullptr) return nullptr;
  return reinterpret_cast<nestvm::runtime::VObject *>(
      nestvm::runtime::object_access::GetRefField(object, field->offset));
}

// 合成窗口状态：guest 自行创建的 Surface/SurfaceTexture 没有宿主 SurfaceHostView
// 注册的真实 ANativeWindow 时，提供一个由 EGL pbuffer 承载的窗口句柄，避免
// 原生渲染端因 ANativeWindow_fromSurface 返回空而进入不可恢复的错误路径。
struct GuestSyntheticWindow {
  uint32_t stable_id = 0;
  int width = 1;
  int height = 1;
  int format = 1;
  int buffer_width = 0;
  int buffer_height = 0;
  int refs = 1;
  uint64_t bits = 0;
  size_t bits_size = 0;
  int pbuffer_width = 0;
  int pbuffer_height = 0;
  nestvm::runtime::VObject* guest_surface = nullptr;
  nestvm::runtime::VObject* guest_texture = nullptr;
};

std::mutex &SyntheticWindowMutex() {
  static std::mutex mu;
  return mu;
}
std::unordered_map<uint32_t, std::unique_ptr<GuestSyntheticWindow>> &
SyntheticWindowsById() {
  static std::unordered_map<uint32_t, std::unique_ptr<GuestSyntheticWindow>> map;
  return map;
}
std::unordered_map<const void *, GuestSyntheticWindow *> &
SyntheticWindowsByToken() {
  static std::unordered_map<const void *, GuestSyntheticWindow *> map;
  return map;
}

std::unordered_map<const void *, GuestSyntheticWindow *> &
SyntheticWindowsByEglSurface() {
  static std::unordered_map<const void *, GuestSyntheticWindow *> map;
  return map;
}

void BindSyntheticEglSurface(const void *egl_surface, GuestSyntheticWindow *window) {
  if (egl_surface == nullptr || window == nullptr) return;
  std::lock_guard<std::mutex> lock(SyntheticWindowMutex());
  SyntheticWindowsByEglSurface()[egl_surface] = window;
}

GuestSyntheticWindow *FindSyntheticEglSurface(const void *egl_surface) {
  if (egl_surface == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(SyntheticWindowMutex());
  auto found = SyntheticWindowsByEglSurface().find(egl_surface);
  return found == SyntheticWindowsByEglSurface().end() ? nullptr : found->second;
}

void UnbindSyntheticEglSurface(const void *egl_surface) {
  if (egl_surface == nullptr) return;
  std::lock_guard<std::mutex> lock(SyntheticWindowMutex());
  SyntheticWindowsByEglSurface().erase(egl_surface);
}

bool IsSyntheticNativeWindow(const void *window) {
  if (window == nullptr) return false;
  std::lock_guard<std::mutex> lock(SyntheticWindowMutex());
  return SyntheticWindowsByToken().find(window) !=
         SyntheticWindowsByToken().end();
}

GuestSyntheticWindow *FindSyntheticWindow(const void *window) {
  std::lock_guard<std::mutex> lock(SyntheticWindowMutex());
  auto found = SyntheticWindowsByToken().find(window);
  return found == SyntheticWindowsByToken().end() ? nullptr : found->second;
}

int GuestViewIntField(nestvm::runtime::VObject *object, const char *name,
                      int fallback) {
  if (object == nullptr || object->klass == nullptr) return fallback;
  nestvm::runtime::VField *field =
      nestvm::runtime::object_access::FindInstanceField(object->klass, name);
  if (field == nullptr) return fallback;
  return nestvm::runtime::object_access::GetIField(object, field->offset);
}

void ReadGuestSurfaceSize(nestvm::runtime::VObject *surface,
                          nestvm::runtime::VObject *texture, int *width,
                          int *height) {
  int w = 1;
  int h = 1;
  if (surface != nullptr && surface->klass != nullptr &&
      surface->klass->descriptor == "Landroid/view/Surface;") {
    nestvm::runtime::VObject *bitmap =
        GuestFieldObject(surface, "mBitmap");
    if (bitmap != nullptr) {
      int bw = GuestViewIntField(bitmap, "mWidth", 0);
      int bh = GuestViewIntField(bitmap, "mHeight", 0);
      if (bw > 0) w = bw;
      if (bh > 0) h = bh;
    }
  }
  if (texture != nullptr) {
    int tw = GuestViewIntField(texture, "bufferWidth", 0);
    int th = GuestViewIntField(texture, "bufferHeight", 0);
    if (tw > 0 && (w <= 1 || tw != 1)) w = tw;
    if (th > 0 && (h <= 1 || th != 1)) h = th;
  }
  *width = w > 0 ? w : 1;
  *height = h > 0 ? h : 1;
}

ANativeWindow *ResolveSyntheticWindowFromGuestSurface(
    nestvm::runtime::VMState *state, nestvm::runtime::VObject *object,
    const std::string &desc) {
  if (state == nullptr || object == nullptr) return nullptr;
  const uint32_t id = StableGuestObjectId(state, object);
  nestvm::runtime::VObject *texture = nullptr;
  if (desc == "Landroid/view/Surface;") {
    texture = GuestFieldObject(object, "mSurfaceTexture");
  } else if (desc == "Landroid/graphics/SurfaceTexture;") {
    texture = object;
  }
  int width = 1;
  int height = 1;
  ReadGuestSurfaceSize(desc == "Landroid/view/Surface;" ? object : nullptr,
                       texture, &width, &height);
  std::lock_guard<std::mutex> lock(SyntheticWindowMutex());
  auto &slot = SyntheticWindowsById()[id];
  if (!slot) {
    slot = std::make_unique<GuestSyntheticWindow>();
    slot->stable_id = id;
    slot->width = width;
    slot->height = height;
    slot->refs = 0;
    SyntheticWindowsByToken()[slot.get()] = slot.get();
  } else {
    if (width > 1 || slot->width <= 1) slot->width = width;
    if (height > 1 || slot->height <= 1) slot->height = height;
  }
  if (texture != nullptr) slot->guest_texture = texture;
  if (desc == "Landroid/view/Surface;" && object != nullptr) {
    slot->guest_surface = object;
  }
  GuestSyntheticWindow *window = slot.get();
  ++window->refs;
  return reinterpret_cast<ANativeWindow *>(window);
}

// ANativeWindow_fromSurface 桥接：guest Surface/SurfaceTexture 稳定 id 对齐
// 宿主 SurfaceHostView 注册的真实 ANativeWindow；成功后标记 external active，
// 让快照把宿主 TextureView 的内容 alpha 从 0 切到 1。
ANativeWindow *ResolveHostWindowFromGuestSurface(jobject surface_ref) {
  nestvm::jni::JNIEnvExt *env = HostJniEnv();
  if (env == nullptr || surface_ref == nullptr) return nullptr;
  nestvm::runtime::VMState *state = env->vmstate;
  if (state == nullptr && env->vm != nullptr) state = env->vm->vmstate;
  if (state == nullptr) state = nestvm::runtime::scope::CurrentVMState();
  if (state == nullptr) return nullptr;
  nestvm::runtime::ObjHeader *header =
      nestvm::jni::DecodeJObject(env, surface_ref);
  if (header == nullptr || header->klass == nullptr) return nullptr;
  nestvm::runtime::VObject *object =
      reinterpret_cast<nestvm::runtime::VObject *>(header);
  const std::string &desc = header->klass->descriptor;
  ANativeWindow *window = nullptr;
  nestvm::runtime::VObject *texture = nullptr;
  if (desc == "Landroid/view/Surface;") {
    const uint32_t surface_id = StableGuestObjectId(state, object);
    window = static_cast<ANativeWindow *>(
        nestvm::bridge::FindExternalNativeWindow(surface_id));
    texture = GuestFieldObject(object, "mSurfaceTexture");
    __android_log_print(ANDROID_LOG_INFO, "NestVmGfxWin",
                        "fromSurface obj=%p id=%u tex=%p win=%p",
                        (void*)object, surface_id, (void*)texture, window);
    if (window == nullptr && texture != nullptr) {
      const uint32_t texture_id = StableGuestObjectId(state, texture);
      window = static_cast<ANativeWindow *>(
          nestvm::bridge::FindExternalNativeWindow(texture_id));
      if (window == nullptr) {
        window = static_cast<ANativeWindow *>(
            nestvm::bridge::WaitExternalNativeWindow(texture_id, 350));
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmGfxWin",
                          "fromSurface texture id=%u win=%p", texture_id, window);
    }
    if (window == nullptr) {
      window = static_cast<ANativeWindow *>(
          nestvm::bridge::WaitExternalNativeWindow(surface_id, 350));
    }
  } else if (desc == "Landroid/graphics/SurfaceTexture;") {
    const uint32_t texture_id = StableGuestObjectId(state, object);
    window = static_cast<ANativeWindow *>(
        nestvm::bridge::FindExternalNativeWindow(texture_id));
    if (window == nullptr) {
      window = static_cast<ANativeWindow *>(
          nestvm::bridge::WaitExternalNativeWindow(texture_id, 350));
    }
  }
  if (window == nullptr) {
    if (desc == "Landroid/view/Surface;" ||
        desc == "Landroid/graphics/SurfaceTexture;") {
      uint32_t dbg_obj_id = StableGuestObjectId(state, object);
      uint32_t dbg_tex_id = texture != nullptr ? StableGuestObjectId(state, texture) : 0;
      window = ResolveSyntheticWindowFromGuestSurface(state, object, desc);
      if (window != nullptr) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxWin",
                            "resolve synthetic desc=%s obj=%u tex=%u window=%p",
                            desc.c_str(), dbg_obj_id, dbg_tex_id, (void*)window);
        state->guest.render.egl_external_surface_objects.insert(object);
        if (texture != nullptr) {
          state->guest.render.egl_external_surface_objects.insert(texture);
        }
        return window;
      }
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmGfxWin",
                        "resolve fail desc=%s env=%p state=%p surface_ref=%p",
                        desc.c_str(), (void*)env, (void*)state,
                        (void*)surface_ref);
    return nullptr;
  }
  NESTVM_DEBUG_LOGI("NestVmGfxWin",
      "resolve ok desc=%s window=%p", desc.c_str(), (void*)window);
  state->guest.render.egl_external_surface_objects.insert(object);
  if (texture != nullptr) {
    state->guest.render.egl_external_surface_objects.insert(texture);
  }
  return window;
}

void *ResolveHostGraphicsSymbol(const std::string &name) {
  static std::mutex mutex;
  static std::unordered_map<std::string, void *> cache;
  std::lock_guard<std::mutex> lock(mutex);
  auto found = cache.find(name);
  if (found != cache.end()) return found->second;
  static void *const gles3 =
      ::dlopen("libGLESv3.so", RTLD_NOW | RTLD_LOCAL);
  static void *const gles2 =
      ::dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);
  static void *const egl =
      ::dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
  static void *const nativewindow =
      ::dlopen("libnativewindow.so", RTLD_NOW | RTLD_LOCAL);
  void *fn = ::dlsym(RTLD_DEFAULT, name.c_str());
  if (fn == nullptr && gles3 != nullptr) fn = ::dlsym(gles3, name.c_str());
  if (fn == nullptr && gles2 != nullptr) fn = ::dlsym(gles2, name.c_str());
  if (fn == nullptr && egl != nullptr) fn = ::dlsym(egl, name.c_str());
  if (fn == nullptr && nativewindow != nullptr)
    fn = ::dlsym(nativewindow, name.c_str());
  if (fn == nullptr) {
    fn = reinterpret_cast<void *>(
        reinterpret_cast<uintptr_t>(::eglGetProcAddress(name.c_str())));
  }
  cache.emplace(name, fn);
  return fn;
}

// GLES buffer mapping bridge:
// Host GL drivers return pointers into driver-owned memory for glMapBuffer[Range],
// which are not inside the guest A64 address space (guest native code writes to
// them through the guest memory model). Emulate mapped buffers with a guest
// allocation and upload the written bytes on glUnmapBuffer/glFlushMappedBufferRange.
struct GuestGlBufferMapping {
  uint32_t target = 0;
  int64_t offset = 0;
  size_t length = 0;
  uint64_t guest_address = 0;
  uint32_t access = 0;
};

std::mutex &GuestGlMapMutex() {
  static std::mutex mu;
  return mu;
}

struct GfxFlowTrack {
  uint32_t active_unit = 0;
  uint32_t tex[16] = {};
  uint32_t prog = 0;
  uint32_t array_buf = 0;
  uint32_t elem_buf = 0;
  uint32_t uniform_buf = 0;
};
GfxFlowTrack &ThreadGfxFlow() {
  thread_local GfxFlowTrack t;
  return t;
}
bool GfxFlowOn() {
  static const bool on = []() {
    char p[8] = {0};
    return __system_property_get("debug.nestvm.gfxflow", p) > 0 && p[0] == '1';
  }();
  return on;
}
bool GfxLogOn() {
  static const bool on = []() {
    char p[8] = {0};
    return __system_property_get("debug.nestvm.gfxlog", p) > 0 && p[0] == '1';
  }();
  return on;
}
std::map<std::pair<uintptr_t, uint32_t>, uint32_t> &GuestGlBoundBuffers() {
  static std::map<std::pair<uintptr_t, uint32_t>, uint32_t> bound;
  return bound;
}
std::map<std::pair<uintptr_t, uint32_t>, GuestGlBufferMapping> &
GuestGlBufferMappings() {
  static std::map<std::pair<uintptr_t, uint32_t>, GuestGlBufferMapping> maps;
  return maps;
}

uintptr_t CurrentHostEgLContext() {
  using GetCurrentFn = void *(*)();
  auto fn = reinterpret_cast<GetCurrentFn>(
      ResolveHostGraphicsSymbol("eglGetCurrentContext"));
  return fn == nullptr ? 0 : reinterpret_cast<uintptr_t>(fn());
}

void UploadGuestGlMapping(const GuestGlBufferMapping &mapping) {
  if (mapping.guest_address == 0 || mapping.length == 0) return;
  // Skip read-only mappings (GL_MAP_READ_BIT only / GL_READ_ONLY).
  if (mapping.access == 0x88B8u || (mapping.access & 0x2u) == 0) return;
  using BufferSubDataFn = void (*)(uint32_t, intptr_t, intptr_t, const void *);
  auto fn = reinterpret_cast<BufferSubDataFn>(
      ResolveHostGraphicsSymbol("glBufferSubData"));
  if (fn == nullptr) return;
  fn(mapping.target, static_cast<intptr_t>(mapping.offset),
     static_cast<intptr_t>(mapping.length),
     reinterpret_cast<const void *>(static_cast<uintptr_t>(mapping.guest_address)));
}

float ReadVectorFloat(nestvm::nativevm::A64Cpu &cpu, int reg) {
  float value = 0.0f;
  std::memcpy(&value, cpu.context().vector[reg], sizeof(value));
  return value;
}

// 宿主 GL/EGL 返回的字符串指针位于宿主地址空间，guest 代码（经 A64 地址空间
// 访问内存）无法直接解引用；把字符串镜像到 guest 可读的常驻页中再返回 guest
// 地址。每页按调用顺序分配槽位，地址空间耗尽时回绕复用。
uint64_t CopyHostStringToGuest(nestvm::nativevm::GuestAddressSpace &space,
                               const char *text) {
  if (text == nullptr) return 0;
  const size_t len = std::strlen(text) + 1;
  if (len > 16384) return 0;
  struct Scratch {
    uintptr_t base = 0;
    size_t used = 0;
  };
  static std::mutex mutex;
  static std::unordered_map<void *, Scratch> scratches;
  std::lock_guard<std::mutex> lock(mutex);
  Scratch &scratch = scratches[&space];
  if (scratch.base == 0) {
    std::string error;
    void *page = space.Reserve(65536, PROT_READ | PROT_WRITE,
                               "gl-string-scratch", &error);
    if (page == nullptr) return 0;
    scratch.base = reinterpret_cast<uintptr_t>(page);
    scratch.used = 0;
  }
  const size_t aligned = (len + 15u) & ~static_cast<size_t>(15u);
  if (scratch.used + aligned > 65536) scratch.used = 0;
  const uintptr_t address = scratch.base + scratch.used;
  if (!space.Write(address, text, len)) return 0;
  scratch.used += aligned;
  return address;
}
#endif

} // namespace

bool HostGraphicsSymbolAvailable(const std::string &name) {
#if defined(__ANDROID__)
  return ResolveHostGraphicsSymbol(name) != nullptr;
#else
  (void)name;
  return false;
#endif
}

struct GuestALooperReg {
  ALooper *looper;
  int guest_fd;
  int host_fd;
  ALooper_callbackFunc guest_cb;
  void *guest_data;
};

std::mutex g_guest_alooper_mutex;
std::map<std::pair<uintptr_t, int>, GuestALooperReg *> g_guest_alooper_regs;

int GuestALooperTrampoline(int host_fd, int events, void *data) {
  GuestALooperReg *reg = static_cast<GuestALooperReg *>(data);
  if (reg == nullptr) return 0;
  int result = 0;
  if (reg->guest_cb != nullptr) {
    // 宿主 ALooper 回调可能从直执行兼容桥（此时宿主 TPIDR_EL0/栈生效）内
    // 同步触发，不能把 guest 函数地址当作宿主 C 函数直接调用。通过当前
    // guest 线程的嵌套调用入口切换 guest 寄存器/栈/TLS 后执行回调，返回时
    // 恢复调用方状态。
    GuestThread *thread = CurrentGuestThread();
    if (thread != nullptr) {
      A64CallResult call = thread->cpu().CallNested(
          reinterpret_cast<uint64_t>(reg->guest_cb),
          {static_cast<uint64_t>(static_cast<uint32_t>(reg->guest_fd)),
           static_cast<uint64_t>(static_cast<uint32_t>(events)),
           reinterpret_cast<uint64_t>(reg->guest_data)});
      if (call.ok && call.termination == A64CallTermination::kReturned) {
        result = static_cast<int>(call.value);
      }
    }
  }
  if (result == 0) {
    std::lock_guard<std::mutex> lock(g_guest_alooper_mutex);
    auto key = std::make_pair(reinterpret_cast<uintptr_t>(reg->looper),
                              reg->guest_fd);
    auto it = g_guest_alooper_regs.find(key);
    if (it != g_guest_alooper_regs.end() && it->second == reg) {
      g_guest_alooper_regs.erase(it);
    }
    delete reg;
  }
  return result;
}

bool NativeRuntime::ExternalCallContext::DispatchPlatformRuntime(
    bool *handled) {
  *handled = false;
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
  if (name == "_Unwind_Resume" || name == "_Unwind_DeleteException" ||
      name == "_Unwind_SetGR" || name == "_Unwind_SetIP" ||
      name == "_Unwind_GetIP" || name == "_Unwind_GetRegionStart" ||
      name == "_Unwind_GetLanguageSpecificData" || name == "_Unwind_GetCFA" ||
      name == "_Unwind_Backtrace") {
    // Guest C++ 运行时异常展开钩子：正常控制流不应触发；保持动态链接可解析。
    return finish(set_result(0));
  }
  if (name == "_Unwind_RaiseException") {
    return finish(set_result(5 /* _URC_END_OF_STACK */));
  }
  if (name.rfind("vk", 0) == 0) {
#if defined(__ANDROID__)
    static void* vk_handle = []() -> void* {
      void* h = ::dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
      return h;
    }();
    void* sym = vk_handle != nullptr ? ::dlsym(vk_handle, name.c_str()) : nullptr;
    if (sym != nullptr) {
      using VkGenericFn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
      auto fn = reinterpret_cast<VkGenericFn>(sym);
      const uint64_t result = fn(cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2),
                                 cpu.ReadX(3), cpu.ReadX(4), cpu.ReadX(5),
                                 cpu.ReadX(6), cpu.ReadX(7));
      return finish(set_result(result));
    }
#endif
    // 宿主无 Vulkan 驱动：vkCreateInstance 等返回 VK_ERROR_INCOMPATIBLE_DRIVER。
    return finish(set_result(static_cast<uint64_t>(static_cast<int64_t>(-9))));
  }
  auto release_guest_addrinfo = [&](uint64_t chain) {
    while (chain != 0) {
      uint64_t next = 0;
      uint64_t canonname = 0;
      uint64_t address = 0;
      if (!address_space_.ReadU64(chain + kGuestAddrinfoNext, &next)) break;
      address_space_.ReadU64(chain + kGuestAddrinfoCanonname, &canonname);
      address_space_.ReadU64(chain + kGuestAddrinfoAddr, &address);
      if (address != 0) ReleaseGuestAllocation(address);
      if (canonname != 0) ReleaseGuestAllocation(canonname);
      ReleaseGuestAllocation(chain);
      chain = next;
    }
  };
  if (name == "getpagesize") {
    return finish(set_result(syscalls_->guest_page_size()));
  }
  if (name == "clock") {
    return finish(set_result(static_cast<uint64_t>(::clock())));
  }
  if (name == "tzset") {
    return finish(set_result(0));
  }
  if (name == "div") {
    const int32_t numerator = static_cast<int32_t>(cpu.ReadX(0));
    const int32_t denominator = static_cast<int32_t>(cpu.ReadX(1));
    int32_t quotient = 0;
    int32_t remainder = 0;
    if (denominator != 0) {
      quotient = numerator / denominator;
      remainder = numerator % denominator;
    }
    const uint64_t packed =
        static_cast<uint64_t>(static_cast<uint32_t>(quotient)) |
        (static_cast<uint64_t>(static_cast<uint32_t>(remainder)) << 32);
    return finish(set_result(packed));
  }
  if (name == "OPENSSL_memory_alloc") {
    const uint64_t size = cpu.ReadX(0);
    if (size == 0 || size > (1ull << 32)) return finish(set_result(0));
    // 必须从 guest heap 分配：宿主 ::malloc 返回宿主地址空间指针，guest
    // 原生代码（JIT/解释器）访问 guest 地址空间外的地址会触发 fault。
    // 之前 libttcrypto 的 OPENSSL_malloc 经此 hook 拿到宿主指针，首个
    // CRYPTO_get_ex_new_index 的 stp 就 crash，Cronet 网络线程随之死亡。
    std::string alloc_error;
    const uint64_t address = owner.guest_heap_->Allocate(
        static_cast<size_t>(size), 16, &alloc_error);
    return finish(set_result(address));
  }
  if (name == "OPENSSL_memory_free") {
    const uint64_t pointer = cpu.ReadX(0);
    if (pointer != 0) owner.guest_heap_->Free(pointer);
    return finish(set_result(0));
  }
  if (name == "OPENSSL_memory_get_size") {
    const uint64_t pointer = cpu.ReadX(0);
    return finish(set_result(static_cast<uint64_t>(
        owner.guest_heap_->UsableSize(pointer))));
  }
  if (name == "sdallocx") {
    const uint64_t pointer = cpu.ReadX(0);
    if (pointer != 0) owner.guest_heap_->Free(pointer);
    return finish(set_result(0));
  }
  if (name == "ZSTD_trace_compress_begin" ||
      name == "ZSTD_trace_compress_end" ||
      name == "ZSTD_trace_decompress_begin" ||
      name == "ZSTD_trace_decompress_end") {
    return finish(set_result(0));
  }
  if (name == "getpriority") {
    errno = 0;
    const int value = ::getpriority(static_cast<int>(cpu.ReadX(0)),
                                    static_cast<id_t>(cpu.ReadX(1)));
    if (value == -1 && errno != 0) return finish(set_syscall_error(errno));
    return finish(set_result(static_cast<uint64_t>(
        static_cast<int64_t>(value))));
  }
  if (name == "setpriority") {
    // guest 的 tid 与宿主 tid 不同，不能直接改宿主线程调度策略；bionic 语义上
    // setpriority 成功返回 0。播放/解码线程会用它调整自身优先级，缺失会让整个
    // guest pthread 以 external call failed 退出。
    return finish(set_result(0));
  }
  if (name == "nice") {
    // 不修改宿主线程优先级：guest 的 nice 只做成功返回（bionic 返回新 nice 值）。
    return finish(set_result(0));
  }
  if (name == "setrlimit") {
    return finish(set_result(0));
  }
  if (name == "mlock" || name == "munlock") {
    return finish(set_result(0));
  }
  if (name == "mincore") {
    const uint64_t address = cpu.ReadX(0);
    const uint64_t length = cpu.ReadX(1);
    const uint64_t vector = cpu.ReadX(2);
    const uint64_t page_size = syscalls_->guest_page_size();
    if (page_size == 0) return finish(set_syscall_error(EINVAL));
    const uint64_t pages = (length + page_size - 1) / page_size;
    if (pages != 0) {
      if (!address_space_.IsWritable(vector, pages))
        return finish(set_syscall_error(EFAULT));
      std::vector<uint8_t> resident(static_cast<size_t>(pages), 1);
      if (!address_space_.Write(vector, resident.data(), resident.size()))
        return finish(set_syscall_error(EFAULT));
    }
    (void)address;
    return finish(set_result(0));
  }
  if (name == "splice") {
    return finish(set_syscall_error(ENOSYS));
  }
  if (name == "utime") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, false, &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
    const uint64_t guest_times = cpu.ReadX(1);
    struct timeval host_times[2] = {};
    if (guest_times != 0) {
      if (!address_space_.IsReadable(guest_times, 16))
        return finish(set_syscall_error(EFAULT));
      uint64_t actime = 0;
      uint64_t modtime = 0;
      if (!address_space_.ReadU64(guest_times, &actime) ||
          !address_space_.ReadU64(guest_times + 8, &modtime)) {
        return finish(set_syscall_error(EFAULT));
      }
      host_times[0].tv_sec = static_cast<time_t>(actime);
      host_times[0].tv_usec = 0;
      host_times[1].tv_sec = static_cast<time_t>(modtime);
      host_times[1].tv_usec = 0;
    }
    const int result =
        ::utimes(host_path.c_str(), guest_times != 0 ? host_times : nullptr);
    if (result != 0) return finish(set_syscall_error(errno));
    return finish(set_result(0));
  }
  if (name == "utimes") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, false, &host_path);
    if (path_error != 0) return finish(set_syscall_error(path_error));
    const uint64_t guest_times = cpu.ReadX(1);
    struct timeval host_times[2] = {};
    if (guest_times != 0) {
      if (!address_space_.IsReadable(guest_times, 32))
        return finish(set_syscall_error(EFAULT));
      for (size_t index = 0; index < 2; ++index) {
        uint64_t seconds = 0;
        uint64_t microseconds = 0;
        if (!address_space_.ReadU64(guest_times + index * 16, &seconds) ||
            !address_space_.ReadU64(guest_times + index * 16 + 8,
                                    &microseconds)) {
          return finish(set_syscall_error(EFAULT));
        }
        host_times[index].tv_sec = static_cast<time_t>(seconds);
        host_times[index].tv_usec = static_cast<suseconds_t>(microseconds);
      }
    }
    const int result =
        ::utimes(host_path.c_str(), guest_times != 0 ? host_times : nullptr);
    if (result != 0) return finish(set_syscall_error(errno));
    return finish(set_result(0));
  }
  if (name == "getifaddrs") {
    if (cpu.ReadX(0) != 0 && address_space_.IsWritable(cpu.ReadX(0), 8))
      address_space_.WriteU64(cpu.ReadX(0), 0);
    return finish(set_syscall_error(ENOSYS));
  }
  if (name == "freeifaddrs") {
    return finish(set_result(0));
  }
  // NDK Asset API（AAssetManager/AAsset/AAssetDir）桥接：guest 原生库通过
  // AAssetManager_fromJava 拿到宿主 Android AssetManager 句柄后按名读取
  // APK assets（libzcachecore 等对 assets 模板/配置做原生缓存）。资产字节
  // 从当前 guest 应用的宿主 APK 读取（与 Java AssetManager.open 同源）。
  // NDK Sensor API：宿主无通用 sensor 桥接时按“设备无传感器”语义返回，
  // 与真实 Android 设备可能返回 null/0 个 sensor 的行为一致。
  if (name == "ASensorManager_getInstance" ||
      name == "ASensorManager_getInstanceForPackage") {
    return finish(set_result(0x7a0000101ull));
  }
  if (name == "ASensorManager_getDefaultSensor") {
    return finish(set_result(0));
  }
  if (name == "ASensorManager_getSensorList") {
    const uint64_t list = cpu.ReadX(1);
    if (list != 0 && address_space_.IsWritable(list, 8)) {
      address_space_.WriteU64(list, 0);
    }
    return finish(set_result(0));
  }
  if (name == "ASensorManager_createEventQueue") {
    return finish(set_result(0x7a0000102ull));
  }
  if (name == "ASensorManager_destroyEventQueue") {
    return finish(set_result(0));
  }
  if (name == "ASensorEventQueue_enableSensor" ||
      name == "ASensorEventQueue_disableSensor" ||
      name == "ASensorEventQueue_setEventRate") {
    return finish(set_result(0));
  }
  if (name == "ASensorEventQueue_getEvents") {
    return finish(set_result(0));
  }
  if (name == "ASensor_getName" || name == "ASensor_getVendor") {
    return finish(set_result(0));
  }
  if (name == "ASensor_getType") {
    return finish(set_result(0));
  }
  if (name == "AAssetManager_fromJava") {
    return finish(set_result(kAssetManagerToken));
  }
  if (name == "AAssetManager_open") {
    auto finish_asset_open = [&]() {
      const uint64_t filename_addr = cpu.ReadX(1);
      std::string asset_name = read_string(filename_addr);
      while (!asset_name.empty() && asset_name.front() == '/') {
        asset_name.erase(asset_name.begin());
      }
      const std::string apk_path = owner.process_host_apk_path_;
      if (apk_path.empty() || asset_name.empty()) return finish(set_result(0));
      const uint64_t handle = NextAssetHandle();
      {
        std::lock_guard<std::mutex> lock(AssetTableMutex());
        AssetEntry entry;
        std::string asset_error;
        // stored entry 走零拷贝视图（真实 AAsset 同样是 mmap 语义）；deflate 等
        // 压缩方式回落整条目解压进堆。
        nestvm::apk::AssetView view;
        bool from_view = false;
        if (nestvm::apk::OpenAssetView(apk_path, asset_name, &view, &asset_error)) {
          entry.holder = std::move(view.holder);
          entry.data = view.data;
          entry.size = view.size;
          from_view = true;
        } else {
          std::vector<uint8_t> bytes;
          if (!nestvm::apk::ReadAssetFile(apk_path, asset_name, &bytes, &asset_error)) {
            if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmAsset",
                                  "open FAIL asset='%s' err='%s'",
                                  asset_name.c_str(), asset_error.c_str());
            }
            return finish(set_result(0));
          }
          entry.bytes = std::move(bytes);
          entry.data = entry.bytes.data();
          entry.size = entry.bytes.size();
        }
        if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
          __android_log_print(ANDROID_LOG_INFO, "NestVmAsset",
                              "open asset='%s' handle=%llu size=%zu view=%d apk=%s",
                              asset_name.c_str(), (unsigned long long)handle,
                              entry.size, from_view ? 1 : 0, apk_path.c_str());
        }
        entry.guest_buffer = 0;
        entry.guest_buffer_size = 0;
        entry.name = asset_name;
        AssetTable()[handle] = std::move(entry);
      }
      return finish(set_result(handle));
    };
    return finish_asset_open();
  }
  if (name == "AAssetManager_openDir") {
    const std::string dir_name = read_string(cpu.ReadX(1));
    if (owner.process_host_apk_path_.empty()) return finish(set_result(0));
    const uint64_t handle = NextAssetHandle();
    return finish(set_result(handle));
  }
  if (name == "AAssetDir_close") {
    return finish(set_result(0));
  }
  if (name == "AAsset_openFileDescriptor") {
    // NDK 声明 int AAsset_openFileDescriptor(AAsset*, off64_t* outStart,
    // off64_t* outLength)。在 VM 中资产字节来自宿主导入的 APK，没有可直接
    // 复用的 zip fd；用 memfd 承载同样的字节区间并登记为 guest fd，使上层
    // 通过 pread/lseek/dup 访问资产时语义不变。
#if defined(__ANDROID__)
    const uint64_t handle = cpu.ReadX(0);
    const uint64_t out_start = cpu.ReadX(1);
    const uint64_t out_length = cpu.ReadX(2);
    std::vector<uint8_t> bytes;
    {
      std::lock_guard<std::mutex> lock(AssetTableMutex());
      auto it = AssetTable().find(handle);
      if (it == AssetTable().end()) return finish(set_syscall_error(EBADF));
      if (it->second.data != nullptr && it->second.size != 0) {
        bytes.assign(it->second.data, it->second.data + it->second.size);
      }
    }
    const int fd = ::memfd_create("nestvm_asset", MFD_CLOEXEC);
    if (fd < 0) return finish(set_syscall_error(errno));
    size_t written = 0;
    while (written < bytes.size()) {
      const ssize_t n = ::write(fd, bytes.data() + written, bytes.size() - written);
      if (n < 0) {
        if (errno == EINTR) continue;
        const int saved = errno;
        ::close(fd);
        return finish(set_syscall_error(saved));
      }
      written += static_cast<size_t>(n);
    }
    if (::lseek(fd, 0, SEEK_SET) < 0) {
      const int saved = errno;
      ::close(fd);
      return finish(set_syscall_error(saved));
    }
    if ((out_start != 0 && !address_space_.WriteU64(out_start, 0)) ||
        (out_length != 0 && !address_space_.WriteU64(out_length, bytes.size()))) {
      ::close(fd);
      return finish(set_syscall_error(EFAULT));
    }
    const uint64_t guest_fd = syscalls_->RegisterGuestFd(fd, true, "", 0);
    return finish(set_result(guest_fd));
#else
    return finish(set_syscall_error(ENOSYS));
#endif
  }
  if (name == "AAsset_close") {
    const uint64_t handle = cpu.ReadX(0);
    uint64_t guest_buffer = 0;
    std::string closed_name;
    size_t closed_size = 0;
    uint64_t closed_read = 0;
    uint64_t closed_calls = 0;
    {
      std::lock_guard<std::mutex> lock(AssetTableMutex());
      auto it = AssetTable().find(handle);
      if (it != AssetTable().end()) {
        guest_buffer = it->second.guest_buffer;
        closed_name = it->second.name;
        closed_size = it->second.size;
        closed_read = it->second.total_read;
        closed_calls = it->second.read_calls;
        AssetTable().erase(it);
      }
    }
    if (guest_buffer != 0) ReleaseGuestAllocation(guest_buffer);
    if (nestvm::runtime::VerboseDiagnosticsEnabled() &&
        closed_name.find("bundles.oajx") != std::string::npos) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmAsset",
                          "close asset='%s' read=%llu calls=%llu size=%zu",
                          closed_name.c_str(), (unsigned long long)closed_read,
                          (unsigned long long)closed_calls, closed_size);
    }
    return finish(set_result(0));
  }
  if (name == "AAsset_getLength" || name == "AAsset_getLength64") {
    const uint64_t handle = cpu.ReadX(0);
    std::lock_guard<std::mutex> lock(AssetTableMutex());
    auto it = AssetTable().find(handle);
    return finish(set_result(it == AssetTable().end() ? 0 : it->second.size));
  }
  if (name == "AAsset_getRemainingLength" ||
      name == "AAsset_getRemainingLength64") {
    const uint64_t handle = cpu.ReadX(0);
    std::lock_guard<std::mutex> lock(AssetTableMutex());
    auto it = AssetTable().find(handle);
    if (it == AssetTable().end()) return finish(set_result(0));
    const size_t size = it->second.size;
    return finish(set_result(it->second.offset >= size ? 0 : size - it->second.offset));
  }
  if (name == "AAsset_getBuffer") {
    const uint64_t handle = cpu.ReadX(0);
    std::lock_guard<std::mutex> lock(AssetTableMutex());
    auto it = AssetTable().find(handle);
    if (it == AssetTable().end()) return finish(set_result(0));
    AssetEntry& entry = it->second;
    if (entry.guest_buffer == 0) {
      if (entry.data == nullptr || entry.size == 0) return finish(set_result(0));
      std::string alloc_error;
      uint64_t guest_buffer = AllocateGuest(entry.size, 8, &alloc_error);
      if (guest_buffer == 0 ||
          !address_space_.Write(guest_buffer, entry.data, entry.size)) {
        if (guest_buffer != 0) ReleaseGuestAllocation(guest_buffer);
        return finish(set_result(0));
      }
      entry.guest_buffer = guest_buffer;
      entry.guest_buffer_size = entry.size;
    }
    return finish(set_result(entry.guest_buffer));
  }
  if (name == "AAsset_read") {
    const uint64_t handle = cpu.ReadX(0);
    const uint64_t buffer = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    std::lock_guard<std::mutex> lock(AssetTableMutex());
    auto it = AssetTable().find(handle);
    if (it == AssetTable().end()) return finish(set_result(static_cast<uint64_t>(-1)));
    AssetEntry& entry = it->second;
    const size_t remaining =
        entry.offset >= entry.size ? 0 : entry.size - entry.offset;
    const size_t to_read = static_cast<size_t>(std::min<uint64_t>(count, remaining));
    const bool trace_asset =
        nestvm::runtime::VerboseDiagnosticsEnabled() &&
        entry.name.find("bundles.oajx") != std::string::npos;
    if (trace_asset && entry.read_calls < 8) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmAsset",
                          "read asset='%s' off=%zu count=%llu to_read=%zu", 
                          entry.name.c_str(), entry.offset,
                          (unsigned long long)count, to_read);
    }
    if (to_read != 0 &&
        !address_space_.Write(buffer, entry.data + entry.offset, to_read)) {
      if (trace_asset) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmAsset",
                            "read FAIL asset='%s' off=%zu to_read=%zu buf=%llu", 
                            entry.name.c_str(), entry.offset, to_read,
                            (unsigned long long)buffer);
      }
      return finish(set_result(static_cast<uint64_t>(-1)));
    }
    if (trace_asset) {
      const size_t before_off = entry.offset;
      const size_t after_off = entry.offset + to_read;
      if ((before_off >> 23) != (after_off >> 23) || after_off >= entry.size) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmAsset",
                            "read progress asset='%s' off=%zu size=%zu calls=%llu", 
                            entry.name.c_str(), after_off, entry.size,
                            (unsigned long long)(entry.read_calls + 1));
      }
    }
    entry.offset += to_read;
    entry.total_read += to_read;
    entry.read_calls++;
    return finish(set_result(to_read));
  }
  if (name == "AAsset_seek" || name == "AAsset_seek64") {
    const uint64_t handle = cpu.ReadX(0);
    const int64_t offset = static_cast<int64_t>(cpu.ReadX(1));
    const int whence = static_cast<int>(cpu.ReadX(2));
    std::lock_guard<std::mutex> lock(AssetTableMutex());
    auto it = AssetTable().find(handle);
    if (it == AssetTable().end()) return finish(set_result(static_cast<uint64_t>(-1)));
    AssetEntry& entry = it->second;
    int64_t base = 0;
    if (whence == 1) base = static_cast<int64_t>(entry.offset);
    else if (whence == 2) base = static_cast<int64_t>(entry.size);
    int64_t next = base + offset;
    if (next < 0) next = 0;
    entry.offset = static_cast<size_t>(next);
    return finish(set_result(static_cast<uint64_t>(next)));
  }
  if (name.rfind("AMediaFormat_", 0) == 0 ||
      name.rfind("AMediaCodec_", 0) == 0) {
    HostMediaApi &api = HostMedia();
    std::lock_guard<std::mutex> lock(MediaNdkMutex());
    if (name == "AMediaFormat_new") {
      uint64_t result = 0;
      if (api.format_new != nullptr) {
        void *format = api.format_new();
        if (format != nullptr) {
          result = NextMediaHandle()++;
          GuestMediaFormats()[result] = format;
        }
      }
      return finish(set_result(result));
    }
    if (name == "AMediaFormat_delete") {
      const uint64_t handle = cpu.ReadX(0);
      auto it = GuestMediaFormats().find(handle);
      if (it != GuestMediaFormats().end()) {
        if (api.format_delete != nullptr) api.format_delete(it->second);
        GuestMediaFormats().erase(it);
      }
      return finish(set_result(0));
    }
    if (name == "AMediaFormat_setString" ||
        name == "AMediaFormat_setInt32" ||
        name == "AMediaFormat_setInt64" ||
        name == "AMediaFormat_setFloat" ||
        name == "AMediaFormat_setBuffer") {
      auto it = GuestMediaFormats().find(cpu.ReadX(0));
      if (it == GuestMediaFormats().end()) return finish(set_result(0));
      void *format = it->second;
      const std::string key = read_string(cpu.ReadX(1));
      if (name == "AMediaFormat_setString") {
        const std::string value = read_string(cpu.ReadX(2));
        if (api.format_setString != nullptr)
          api.format_setString(format, key.c_str(), value.c_str());
      } else if (name == "AMediaFormat_setInt32") {
        if (api.format_setInt32 != nullptr)
          api.format_setInt32(format, key.c_str(),
                              static_cast<int32_t>(cpu.ReadX(2)));
      } else if (name == "AMediaFormat_setInt64") {
        if (api.format_setInt64 != nullptr)
          api.format_setInt64(format, key.c_str(),
                              static_cast<int64_t>(cpu.ReadX(2)));
      } else if (name == "AMediaFormat_setFloat") {
        const uint32_t bits = static_cast<uint32_t>(cpu.ReadX(2));
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof(value));
        if (api.format_setFloat != nullptr)
          api.format_setFloat(format, key.c_str(), value);
      } else {
        const uint64_t data = cpu.ReadX(2);
        const uint64_t size = cpu.ReadX(3);
        if (size > (1ull << 26)) return finish(set_result(0));
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        if (size != 0 &&
            !address_space_.Read(data, bytes.data(), bytes.size())) {
          return finish(set_result(0));
        }
        if (api.format_setBuffer != nullptr)
          api.format_setBuffer(format, key.c_str(),
                               size != 0 ? bytes.data() : nullptr,
                               static_cast<size_t>(size));
      }
      return finish(set_result(0));
    }
    if (name == "AMediaCodec_createDecoderByType" ||
        name == "AMediaCodec_createEncoderByType") {
      const std::string mime = read_string(cpu.ReadX(0));
      uint64_t result = 0;
      void *codec = nullptr;
      if (name == "AMediaCodec_createEncoderByType") {
        if (api.codec_createEncoderByType != nullptr)
          codec = api.codec_createEncoderByType(mime.c_str());
      } else if (api.codec_createDecoderByType != nullptr) {
        codec = api.codec_createDecoderByType(mime.c_str());
      }
      if (codec != nullptr) {
        result = NextMediaHandle()++;
        GuestMediaCodecEntry entry;
        entry.host = codec;
        GuestMediaCodecs()[result] = std::move(entry);
      }
      return finish(set_result(result));
    }
    if (name == "AMediaCodec_configure") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      auto format = GuestMediaFormats().find(cpu.ReadX(1));
      if (it == GuestMediaCodecs().end()) return finish(set_result(-1));
      void *host_format =
          format != GuestMediaFormats().end() ? format->second : nullptr;
      int status = -1;
      if (api.codec_configure != nullptr) {
        status = api.codec_configure(
            it->second.host, host_format,
            reinterpret_cast<void *>(cpu.ReadX(2)),
            reinterpret_cast<void *>(cpu.ReadX(3)),
            static_cast<uint32_t>(cpu.ReadX(4)));
      }
      return finish(
          set_result(static_cast<uint64_t>(static_cast<int64_t>(status))));
    }
    if (name == "AMediaCodec_start" || name == "AMediaCodec_stop" ||
        name == "AMediaCodec_flush") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      if (it == GuestMediaCodecs().end()) return finish(set_result(-1));
      int status = 0;
      if (name == "AMediaCodec_start" && api.codec_start != nullptr)
        status = api.codec_start(it->second.host);
      else if (name == "AMediaCodec_stop" && api.codec_stop != nullptr)
        status = api.codec_stop(it->second.host);
      else if (name == "AMediaCodec_flush" && api.codec_flush != nullptr)
        status = api.codec_flush(it->second.host);
      return finish(
          set_result(static_cast<uint64_t>(static_cast<int64_t>(status))));
    }
    if (name == "AMediaCodec_delete") {
      const uint64_t handle = cpu.ReadX(0);
      auto it = GuestMediaCodecs().find(handle);
      if (it != GuestMediaCodecs().end()) {
        if (it->second.guest_buffer != 0)
          ReleaseGuestAllocation(it->second.guest_buffer);
        if (it->second.output_buffer != 0)
          ReleaseGuestAllocation(it->second.output_buffer);
        if (api.codec_delete != nullptr) api.codec_delete(it->second.host);
        GuestMediaCodecs().erase(it);
      }
      return finish(set_result(0));
    }
    if (name == "AMediaCodec_getInputBuffer") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      const uint64_t index = cpu.ReadX(1);
      const uint64_t out_size_ptr = cpu.ReadX(2);
      if (it == GuestMediaCodecs().end() ||
          api.codec_getInputBuffer == nullptr) {
        if (out_size_ptr != 0) address_space_.WriteU64(out_size_ptr, 0);
        return finish(set_result(0));
      }
      uint64_t host_size = 0;
      void *host_buffer =
          api.codec_getInputBuffer(it->second.host, index, &host_size);
      if (host_buffer == nullptr || host_size == 0) {
        if (out_size_ptr != 0) address_space_.WriteU64(out_size_ptr, 0);
        return finish(set_result(0));
      }
      if (it->second.guest_buffer == 0 ||
          it->second.guest_buffer_size < host_size) {
        if (it->second.guest_buffer != 0)
          ReleaseGuestAllocation(it->second.guest_buffer);
        std::string alloc_error;
        const uint64_t buffer = AllocateGuest(
            static_cast<size_t>(host_size), 16, &alloc_error);
        if (buffer == 0) {
          if (out_size_ptr != 0) address_space_.WriteU64(out_size_ptr, 0);
          return finish(set_result(0));
        }
        it->second.guest_buffer = buffer;
        it->second.guest_buffer_size = static_cast<size_t>(host_size);
      }
      it->second.input_buffers[index] =
          std::make_pair(host_buffer, static_cast<size_t>(host_size));
      if (out_size_ptr != 0) address_space_.WriteU64(out_size_ptr, host_size);
      return finish(set_result(it->second.guest_buffer));
    }
    if (name == "AMediaCodec_queueInputBuffer") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      const uint64_t index = cpu.ReadX(1);
      const int64_t offset = static_cast<int64_t>(cpu.ReadX(2));
      const uint64_t size = cpu.ReadX(3);
      const uint64_t time = cpu.ReadX(4);
      const uint32_t flags = static_cast<uint32_t>(cpu.ReadX(5));
      if (it == GuestMediaCodecs().end() ||
          api.codec_queueInputBuffer == nullptr ||
          it->second.guest_buffer == 0) {
        return finish(set_result(static_cast<uint64_t>(-1)));
      }
      auto buffer_it = it->second.input_buffers.find(index);
      if (buffer_it == it->second.input_buffers.end() || offset < 0 ||
          static_cast<uint64_t>(offset) + size > buffer_it->second.second) {
        return finish(set_result(static_cast<uint64_t>(-1)));
      }
      if (size != 0) {
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        if (!address_space_.Read(it->second.guest_buffer +
                                     static_cast<uint64_t>(offset),
                                 bytes.data(), bytes.size())) {
          return finish(set_result(static_cast<uint64_t>(-1)));
        }
        std::memcpy(static_cast<uint8_t *>(buffer_it->second.first) + offset,
                    bytes.data(), bytes.size());
      }
      const int status = api.codec_queueInputBuffer(
          it->second.host, index, offset, size, time, flags);
      return finish(
          set_result(static_cast<uint64_t>(static_cast<int64_t>(status))));
    }
    if (name == "AMediaCodec_dequeueInputBuffer") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      if (it == GuestMediaCodecs().end() ||
          api.codec_dequeueInputBuffer == nullptr) {
        return finish(set_result(static_cast<uint64_t>(-1)));
      }
      const int64_t result = api.codec_dequeueInputBuffer(
          it->second.host, static_cast<int64_t>(cpu.ReadX(1)));
      return finish(set_result(static_cast<uint64_t>(result)));
    }
    if (name == "AMediaCodec_dequeueOutputBuffer") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      const uint64_t info_ptr = cpu.ReadX(1);
      if (it == GuestMediaCodecs().end() ||
          api.codec_dequeueOutputBuffer == nullptr) {
        return finish(set_result(static_cast<uint64_t>(-1)));
      }
      struct {
        int32_t offset;
        int32_t size;
        int64_t presentation_time_us;
        uint32_t flags;
      } info{};
      const int64_t result = api.codec_dequeueOutputBuffer(
          it->second.host, &info, static_cast<int64_t>(cpu.ReadX(2)));
      if (result >= 0 && info_ptr != 0) {
        uint8_t raw[24] = {};
        std::memcpy(raw, &info.offset, 4);
        std::memcpy(raw + 4, &info.size, 4);
        std::memcpy(raw + 8, &info.presentation_time_us, 8);
        std::memcpy(raw + 16, &info.flags, 4);
        address_space_.Write(info_ptr, raw, sizeof(raw));
      }
      return finish(set_result(static_cast<uint64_t>(result)));
    }
    if (name == "AMediaCodec_releaseOutputBuffer") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      if (it == GuestMediaCodecs().end() ||
          api.codec_releaseOutputBuffer == nullptr) {
        return finish(set_result(static_cast<uint64_t>(-1)));
      }
      const int status = api.codec_releaseOutputBuffer(
          it->second.host, cpu.ReadX(1), cpu.ReadX(2) != 0 ? 1u : 0u);
      return finish(
          set_result(static_cast<uint64_t>(static_cast<int64_t>(status))));
    }
    if (name == "AMediaFormat_getInt32") {
      auto it = GuestMediaFormats().find(cpu.ReadX(0));
      if (it == GuestMediaFormats().end() || api.format_getInt32 == nullptr)
        return finish(set_result(0));
      const std::string key = read_string(cpu.ReadX(1));
      int32_t value = 0;
      const bool ok = api.format_getInt32(it->second, key.c_str(), &value);
      if (ok && cpu.ReadX(2) != 0)
        address_space_.WriteU32(cpu.ReadX(2), static_cast<uint32_t>(value));
      return finish(set_result(ok ? 1 : 0));
    }
    if (name == "AMediaFormat_getString") {
      auto it = GuestMediaFormats().find(cpu.ReadX(0));
      if (it == GuestMediaFormats().end() || api.format_getString == nullptr)
        return finish(set_result(0));
      const std::string key = read_string(cpu.ReadX(1));
      const char *value = nullptr;
      const bool ok =
          api.format_getString(it->second, key.c_str(), &value) && value != nullptr;
      if (ok && cpu.ReadX(2) != 0) {
        std::string alloc_error;
        const uint64_t text = AllocateGuestString(value, &alloc_error);
        if (text != 0) address_space_.WriteU64(cpu.ReadX(2), text);
        else return finish(set_result(0));
      }
      return finish(set_result(ok ? 1 : 0));
    }
    if (name == "AMediaCodec_getOutputBuffer") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      const uint64_t index = cpu.ReadX(1);
      const uint64_t out_size_ptr = cpu.ReadX(2);
      if (it == GuestMediaCodecs().end() ||
          api.codec_getOutputBuffer == nullptr) {
        if (out_size_ptr != 0) address_space_.WriteU64(out_size_ptr, 0);
        return finish(set_result(0));
      }
      size_t host_size = 0;
      uint8_t *host_buffer =
          api.codec_getOutputBuffer(it->second.host, index, &host_size);
      if (host_buffer == nullptr || host_size == 0) {
        if (out_size_ptr != 0) address_space_.WriteU64(out_size_ptr, 0);
        return finish(set_result(0));
      }
      if (it->second.output_buffer == 0 ||
          it->second.output_buffer_size < host_size) {
        if (it->second.output_buffer != 0)
          ReleaseGuestAllocation(it->second.output_buffer);
        std::string alloc_error;
        const uint64_t buffer = AllocateGuest(host_size, 16, &alloc_error);
        if (buffer == 0) {
          if (out_size_ptr != 0) address_space_.WriteU64(out_size_ptr, 0);
          return finish(set_result(0));
        }
        it->second.output_buffer = buffer;
        it->second.output_buffer_size = host_size;
      }
      address_space_.Write(it->second.output_buffer, host_buffer, host_size);
      if (out_size_ptr != 0) address_space_.WriteU64(out_size_ptr, host_size);
      return finish(set_result(it->second.output_buffer));
    }
    if (name == "AMediaCodec_getOutputFormat") {
      auto it = GuestMediaCodecs().find(cpu.ReadX(0));
      uint64_t result = 0;
      if (it != GuestMediaCodecs().end() &&
          api.codec_getOutputFormat != nullptr) {
        void *format = api.codec_getOutputFormat(it->second.host);
        if (format != nullptr) {
          result = NextMediaHandle()++;
          GuestMediaFormats()[result] = format;
        }
      }
      return finish(set_result(result));
    }
    if (name == "AMediaExtractor_new") {
      uint64_t result = 0;
      if (api.extractor_new != nullptr) {
        void *extractor = api.extractor_new();
        if (extractor != nullptr) {
          result = NextMediaHandle()++;
          GuestMediaExtractors()[result] = extractor;
        }
      }
      return finish(set_result(result));
    }
    if (name == "AMediaExtractor_delete") {
      const uint64_t handle = cpu.ReadX(0);
      auto it = GuestMediaExtractors().find(handle);
      if (it != GuestMediaExtractors().end()) {
        if (api.extractor_delete != nullptr)
          api.extractor_delete(it->second);
        GuestMediaExtractors().erase(it);
      }
      return finish(set_result(0));
    }
    if (name == "AMediaExtractor_setDataSourceFd") {
      auto it = GuestMediaExtractors().find(cpu.ReadX(0));
      if (it == GuestMediaExtractors().end() ||
          api.extractor_setDataSourceFd == nullptr)
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      const GuestSyscallResult duplicate =
          syscalls_->DuplicateHostFd(cpu.ReadX(1));
      if (duplicate.error != 0)
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      const int host_fd = static_cast<int>(duplicate.value);
      const int status = api.extractor_setDataSourceFd(
          it->second, host_fd, static_cast<int64_t>(cpu.ReadX(2)),
          static_cast<int64_t>(cpu.ReadX(3)));
      ::close(host_fd);
      return finish(
          set_result(static_cast<uint64_t>(static_cast<int64_t>(status))));
    }
    if (name == "AMediaExtractor_getTrackCount") {
      auto it = GuestMediaExtractors().find(cpu.ReadX(0));
      if (it == GuestMediaExtractors().end() ||
          api.extractor_getTrackCount == nullptr)
        return finish(set_result(0));
      return finish(set_result(api.extractor_getTrackCount(it->second)));
    }
    if (name == "AMediaExtractor_getTrackFormat") {
      auto it = GuestMediaExtractors().find(cpu.ReadX(0));
      uint64_t result = 0;
      if (it != GuestMediaExtractors().end() &&
          api.extractor_getTrackFormat != nullptr) {
        void *format =
            api.extractor_getTrackFormat(it->second, cpu.ReadX(1));
        if (format != nullptr) {
          result = NextMediaHandle()++;
          GuestMediaFormats()[result] = format;
        }
      }
      return finish(set_result(result));
    }
    if (name == "AMediaExtractor_selectTrack") {
      auto it = GuestMediaExtractors().find(cpu.ReadX(0));
      if (it == GuestMediaExtractors().end() ||
          api.extractor_selectTrack == nullptr)
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      const int status =
          api.extractor_selectTrack(it->second, cpu.ReadX(1));
      return finish(
          set_result(static_cast<uint64_t>(static_cast<int64_t>(status))));
    }
    if (name == "AMediaExtractor_readSampleData") {
      auto it = GuestMediaExtractors().find(cpu.ReadX(0));
      const uint64_t guest_buffer = cpu.ReadX(1);
      const uint64_t capacity = cpu.ReadX(2);
      if (it == GuestMediaExtractors().end() ||
          api.extractor_readSampleData == nullptr ||
          capacity > (1ull << 26))
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      std::vector<uint8_t> temp(static_cast<size_t>(capacity));
      const int64_t read = api.extractor_readSampleData(
          it->second, temp.data(), capacity);
      if (read > 0 && guest_buffer != 0) {
        address_space_.Write(guest_buffer, temp.data(),
                             static_cast<size_t>(read));
      }
      return finish(
          set_result(static_cast<uint64_t>(static_cast<int64_t>(read))));
    }
    if (name == "AMediaExtractor_getSampleTime") {
      auto it = GuestMediaExtractors().find(cpu.ReadX(0));
      if (it == GuestMediaExtractors().end() ||
          api.extractor_getSampleTime == nullptr)
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      return finish(set_result(static_cast<uint64_t>(static_cast<int64_t>(
          api.extractor_getSampleTime(it->second)))));
    }
    if (name == "AMediaExtractor_advance") {
      auto it = GuestMediaExtractors().find(cpu.ReadX(0));
      if (it == GuestMediaExtractors().end() ||
          api.extractor_advance == nullptr)
        return finish(set_result(0));
      return finish(set_result(api.extractor_advance(it->second) ? 1 : 0));
    }
    return finish(set_result(0));
  }
  // 图形/Windowing 平台符号：把 guest 原生库（libpag / EGL / GLES）的调用
  // 转发到宿主真实 EGL/GLES/ANativeWindow。guest 地址空间与宿主同进程，
  // 传入的缓冲指针可直接作为宿主地址使用。
  const bool graphics_symbol =
      name.rfind("gl", 0) == 0 || name.rfind("egl", 0) == 0 ||
      name.rfind("ANativeWindow_", 0) == 0;
  if (graphics_symbol) {
#if defined(__ANDROID__)
    {
      char gfx_prop[8] = {0};
      const bool gfx_dbg_on = __system_property_get("debug.nestvm.gfxlog", gfx_prop) > 0 && gfx_prop[0] == '1';
      if (gfx_dbg_on) {
        static std::mutex gfx_dbg_mu;
        static std::unordered_set<std::string> gfx_dbg_seen;
        {
          std::lock_guard<std::mutex> lk(gfx_dbg_mu);
          if (gfx_dbg_seen.insert(name).second) {
            NESTVM_DEBUG_LOGI("NestVmGfxSym", "%s", name.c_str());
          }
        }
        if (name == "glViewport" || name == "glScissor" || name == "glDrawArrays" ||
            name == "glDrawElements" || name == "ANativeWindow_setBuffersGeometry" ||
            name == "eglQuerySurface" || name == "eglCreateWindowSurface" ||
            name == "glTexImage2D" || name == "glTexSubImage2D" ||
            name == "glCompressedTexImage2D" || name == "glBufferData" ||
            name == "glBufferSubData" || name == "glGetIntegerv" ||
            name == "glGetShaderPrecisionFormat" || name == "glTexParameterf" ||
            name == "glUseProgram" || name == "glBindBuffer" ||
            name == "glBindVertexArray" || name == "glVertexAttribPointer" ||
            name == "glEnableVertexAttribArray" || name == "glUniform4fv" ||
            name == "glUniformMatrix3fv" || name == "glUniform1i" ||
            name == "glBlendFunc" || name == "glBlendEquation" ||
            name == "glEnable" || name == "glDisable" ||
            name == "glBindTexture" || name == "glActiveTexture" ||
            name == "glTexParameteri" || name == "glClearColor" ||
            name == "glClear" || name == "glFlush" ||
            name == "glGetUniformLocation" || name == "glGetAttribLocation" ||
            name == "glCreateProgram" || name == "glLinkProgram" ||
            name == "glBindFramebuffer" || name == "glFramebufferTexture2D" ||
            name == "glGenFramebuffers" || name == "glDeleteFramebuffers" ||
            name == "ANativeWindow_getWidth" || name == "ANativeWindow_getHeight") {
          static int gfx_call_n = 0;
          if (gfx_call_n++ < 3000) {
            uint64_t stack0 = 0;
            const uint64_t dbg_sp = cpu.context().sp;
            if (dbg_sp != 0) address_space_.ReadU64(dbg_sp, &stack0);
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxCall",
                "%s a0=0x%llx a1=0x%llx a2=0x%llx a3=0x%llx a4=0x%llx a5=0x%llx a6=0x%llx a7=0x%llx stk0=0x%llx", name.c_str(),
                (unsigned long long)cpu.ReadX(0), (unsigned long long)cpu.ReadX(1),
                (unsigned long long)cpu.ReadX(2), (unsigned long long)cpu.ReadX(3),
                (unsigned long long)cpu.ReadX(4), (unsigned long long)cpu.ReadX(5),
                (unsigned long long)cpu.ReadX(6), (unsigned long long)cpu.ReadX(7),
                (unsigned long long)stack0);
          }
        }
      }
    }
    {
      char all_prop[8] = {0};
      if (__system_property_get("debug.nestvm.gfxlog_all", all_prop) > 0 &&
          all_prop[0] == '1') {
        static std::atomic<int> all_n{0};
        if (all_n.fetch_add(1) < 20000) {
          NESTVM_DEBUG_LOGI("NestVmGfxAll",
              "%s a0=0x%llx a1=0x%llx a2=0x%llx a3=0x%llx a4=0x%llx a5=0x%llx a6=0x%llx a7=0x%llx a8=0x%llx",
              name.c_str(), (unsigned long long)cpu.ReadX(0),
              (unsigned long long)cpu.ReadX(1), (unsigned long long)cpu.ReadX(2),
              (unsigned long long)cpu.ReadX(3), (unsigned long long)cpu.ReadX(4),
              (unsigned long long)cpu.ReadX(5), (unsigned long long)cpu.ReadX(6),
              (unsigned long long)cpu.ReadX(7), (unsigned long long)cpu.ReadX(8));
        }
      }
    }
    if (name == "eglGetProcAddress") {
      const std::string symbol = read_string(cpu.ReadX(0));
      uint64_t token = 0;
      if (!symbol.empty() && owner.FindExternalSymbol(symbol, &token)) {
        return finish(set_result(token));
      }
      if (!symbol.empty() && ResolveHostGraphicsSymbol(symbol) != nullptr &&
          owner.RegisterExternalSymbolIfMissing(symbol, &token)) {
        return finish(set_result(token));
      }
      return finish(set_result(0));
    }
    if (name == "ANativeWindow_fromSurface") {
      jobject surface = reinterpret_cast<jobject>(
          static_cast<uintptr_t>(cpu.ReadX(1)));
      ANativeWindow *window = ResolveHostWindowFromGuestSurface(surface);
      NESTVM_DEBUG_LOGI("NestVmGfxWin",
          "fromSurface env=%p surface=%p -> %p", (void*)HostJniEnv(),
          (void*)surface, (void*)window);
      if (window == nullptr) return finish(set_result(0));
      if (IsSyntheticNativeWindow(window)) {
        return finish(set_result(reinterpret_cast<uint64_t>(window)));
      }
      ANativeWindow_acquire(window);
      return finish(set_result(reinterpret_cast<uint64_t>(window)));
    }
    const std::string &symbol = name;
    auto is = [&](const char *candidate) { return symbol == candidate; };
    if (name.rfind("ANativeWindow_", 0) == 0) {
      void *raw_window = reinterpret_cast<void *>(
          static_cast<uintptr_t>(cpu.ReadX(0)));
      GuestSyntheticWindow *synth = FindSyntheticWindow(raw_window);
      if (synth != nullptr) {
        if (name == "ANativeWindow_acquire") {
          return finish(set_result(0));
        }
        if (name == "ANativeWindow_release") {
          return finish(set_result(0));
        }
        if (name == "ANativeWindow_getWidth") {
          return finish(set_result(static_cast<uint64_t>(synth->width)));
        }
        if (name == "ANativeWindow_getHeight") {
          return finish(set_result(static_cast<uint64_t>(synth->height)));
        }
        if (name == "ANativeWindow_getFormat") {
          return finish(set_result(static_cast<uint64_t>(synth->format)));
        }
        if (name == "ANativeWindow_setBuffersGeometry") {
          const int32_t w = static_cast<int32_t>(cpu.ReadX(1));
          const int32_t h = static_cast<int32_t>(cpu.ReadX(2));
          const int32_t fmt = static_cast<int32_t>(cpu.ReadX(3));
          // Buffer geometry only affects the swap-chain buffers; the window
          // dimensions reported by ANativeWindow_getWidth/getHeight stay the
          // Surface's dimensions, matching Android's native window contract.
          if (w > 0) synth->buffer_width = w;
          if (h > 0) synth->buffer_height = h;
          if (fmt > 0) synth->format = fmt;
          __android_log_print(ANDROID_LOG_INFO, "NestVmGfxWin",
                              "setBuffersGeometry win=%p buffers=%dx%d fmt=%d window=%dx%d",
                              raw_window,
                              synth->buffer_width > 0 ? synth->buffer_width : synth->width,
                              synth->buffer_height > 0 ? synth->buffer_height : synth->height,
                              synth->format, synth->width, synth->height);
          return finish(set_result(0));
        }
        if (name == "ANativeWindow_lock") {
          const uint64_t out_buffer = cpu.ReadX(1);
          const int32_t w = (synth->buffer_width > 0 ? synth->buffer_width
                                                     : synth->width) > 0
                                ? (synth->buffer_width > 0 ? synth->buffer_width : synth->width)
                                : 1;
          const int32_t h = (synth->buffer_height > 0 ? synth->buffer_height
                                                      : synth->height) > 0
                                ? (synth->buffer_height > 0 ? synth->buffer_height : synth->height)
                                : 1;
          const size_t bytes = static_cast<size_t>(w) * h * 4;
          if (synth->bits == 0 || synth->bits_size < bytes) {
            std::string alloc_error;
            const uint64_t bits = owner.AllocateGuest(bytes, 64, &alloc_error);
            if (bits == 0) return finish(set_result(-1));
            synth->bits = bits;
            synth->bits_size = bytes;
          }
          if (out_buffer != 0) {
            address_space_.WriteU32(out_buffer + 0, static_cast<uint32_t>(w));
            address_space_.WriteU32(out_buffer + 4, static_cast<uint32_t>(h));
            address_space_.WriteU32(out_buffer + 8, static_cast<uint32_t>(w));
            address_space_.WriteU32(out_buffer + 12, static_cast<uint32_t>(synth->format));
            address_space_.WriteU64(out_buffer + 16, synth->bits);
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmGfxWin",
                              "lock win=%p %dx%d bits=0x%llx out=0x%llx",
                              raw_window, w, h,
                              (unsigned long long)synth->bits,
                              (unsigned long long)out_buffer);
          return finish(set_result(0));
        }
        if (name == "ANativeWindow_unlockAndPost") {
          __android_log_print(ANDROID_LOG_INFO, "NestVmGfxWin",
                              "unlockAndPost win=%p", raw_window);
          return finish(set_result(0));
        }
        return finish(set_result(0));
      }
    }
    if (name == "eglDestroySurface") {
      UnbindSyntheticEglSurface(reinterpret_cast<void *>(
          static_cast<uintptr_t>(cpu.ReadX(1))));
    }
    if (name == "eglPresentationTimeANDROID") {
      // Synthetic pbuffer surfaces used under the host EGL loader do not
      // expose the vendor presentation-time hook; treat it as unsupported.
      return finish(set_result(0));
    }
    if (name == "eglCreateWindowSurface") {
      void *raw_window = reinterpret_cast<void *>(
          static_cast<uintptr_t>(cpu.ReadX(2)));
      GuestSyntheticWindow *synth = FindSyntheticWindow(raw_window);
      if (synth != nullptr) {
        int width = synth->width > 0 ? synth->width : 1;
        int height = synth->height > 0 ? synth->height : 1;
        const uint64_t attrs_address = cpu.ReadX(3);
        if (attrs_address != 0) {
          for (int i = 0; i < 64; ++i) {
            uint32_t key = 0;
            if (!address_space_.ReadU32(attrs_address + i * 4, &key)) break;
            if (key == 0x3038u) break;
            uint32_t value = 0;
            if (!address_space_.ReadU32(attrs_address + (i + 1) * 4, &value)) break;
            if (key == 0x3057u) width = static_cast<int>(value);
            if (key == 0x3056u) height = static_cast<int>(value);
            ++i;
          }
        }
        EGLint pbuffer_attrs[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
        using CreatePbufferFn = EGLSurface (*)(EGLDisplay, EGLConfig,
                                               const EGLint *);
        auto create_pbuffer = reinterpret_cast<CreatePbufferFn>(
            ResolveHostGraphicsSymbol("eglCreatePbufferSurface"));
        EGLSurface surface = create_pbuffer == nullptr
                                 ? EGL_NO_SURFACE
                                 : create_pbuffer(
                                       reinterpret_cast<EGLDisplay>(
                                           static_cast<uintptr_t>(cpu.ReadX(0))),
                                       reinterpret_cast<EGLConfig>(
                                           static_cast<uintptr_t>(cpu.ReadX(1))),
                                       pbuffer_attrs);
        if (surface != nullptr) {
          synth->pbuffer_width = width;
          synth->pbuffer_height = height;
          BindSyntheticEglSurface(surface, synth);
        }
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxWin",
                            "eglCreateWindowSurface synthetic win=%p %dx%d -> %p",
                            raw_window, width, height, (void*)surface);
        return finish(set_result(reinterpret_cast<uint64_t>(surface)));
      }
    }
    if (is("glBindBuffer")) {
      const uint32_t target = static_cast<uint32_t>(cpu.ReadX(0));
      const uint32_t buffer = static_cast<uint32_t>(cpu.ReadX(1));
      {
        GfxFlowTrack &tr = ThreadGfxFlow();
        if (target == 0x8892u) tr.array_buf = buffer;
        else if (target == 0x8893u) tr.elem_buf = buffer;
        else if (target == 0x8a11u) tr.uniform_buf = buffer;
        if (GfxFlowOn() && (target == 0x8892u || target == 0x8893u)) {
          static std::atomic<int> bb_n{0};
          if (bb_n.fetch_add(1) < 3000) {
            NESTVM_DEBUG_LOGI("NestVmGfxBind",
                "target=%#x buf=%u", target, buffer);
          }
        }
        if (target == 0x88ebu) {
          static std::atomic<int> pbo_n{0};
          if (pbo_n.fetch_add(1) < 80) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxPbo",
                "bind buf=%u", buffer);
          }
        }
      }
      {
        std::lock_guard<std::mutex> lock(GuestGlMapMutex());
        GuestGlBoundBuffers()[{CurrentHostEgLContext(), target}] = buffer;
      }
      using BindBufferFn = void (*)(uint32_t, uint32_t);
      auto fn = reinterpret_cast<BindBufferFn>(
          ResolveHostGraphicsSymbol("glBindBuffer"));
      if (fn != nullptr) fn(target, buffer);
      return finish(set_result(0));
    }
    if (is("glMapBufferRange")) {
      const uint32_t target = static_cast<uint32_t>(cpu.ReadX(0));
      const int64_t offset = static_cast<int64_t>(cpu.ReadX(1));
      const uint64_t length = cpu.ReadX(2);
      const uint32_t access = static_cast<uint32_t>(cpu.ReadX(3));
      if (length == 0 || length > (1ull << 30)) return finish(set_result(0));
      std::string alloc_error;
      const uint64_t guest_address =
          AllocateGuest(static_cast<size_t>(length), 16, &alloc_error);
      if (guest_address == 0) return finish(set_result(0));
      if ((access & 0x1u) != 0 && (access & 0x8u) == 0) {
        using GetBufferSubDataFn =
            void (*)(uint32_t, intptr_t, intptr_t, void *);
        auto get = reinterpret_cast<GetBufferSubDataFn>(
            ResolveHostGraphicsSymbol("glGetBufferSubData"));
        if (get != nullptr) {
          get(target, static_cast<intptr_t>(offset),
              static_cast<intptr_t>(length),
              reinterpret_cast<void *>(
                  static_cast<uintptr_t>(guest_address)));
        }
      }
      const uintptr_t context = CurrentHostEgLContext();
      {
        std::lock_guard<std::mutex> lock(GuestGlMapMutex());
        GuestGlBufferMapping &mapping =
            GuestGlBufferMappings()[{context, target}];
        if (mapping.guest_address != 0 && mapping.guest_address != guest_address) {
          UploadGuestGlMapping(mapping);
          ReleaseGuestAllocation(mapping.guest_address);
        }
        mapping.target = target;
        mapping.offset = offset;
        mapping.length = static_cast<size_t>(length);
        mapping.guest_address = guest_address;
        mapping.access = access;
      }
      static std::atomic<int> map_log_n{0};
      if (map_log_n.fetch_add(1) < 120) {
        NESTVM_DEBUG_LOGI("NestVmGfxMap",
            "mapRange target=%#x off=%lld len=%llu access=%#x -> %p ctx=%p",
            target, (long long)offset, (unsigned long long)length, access,
            (void*)guest_address, (void*)context);
      }
      if (target == 0x88ebu) {
        static std::atomic<int> pbo_map_n{0};
        if (pbo_map_n.fetch_add(1) < 80) {
          __android_log_print(ANDROID_LOG_INFO, "NestVmGfxPbo",
              "map off=%lld len=%llu access=%#x -> %p",
              (long long)offset, (unsigned long long)length, access,
              (void*)guest_address);
        }
      }
      return finish(set_result(guest_address));
    }
    if (is("glMapBuffer")) {
      const uint32_t target = static_cast<uint32_t>(cpu.ReadX(0));
      const uint32_t access_raw = static_cast<uint32_t>(cpu.ReadX(1));
      int32_t buffer_size = 0;
      using GetBufferParameterivFn =
          void (*)(uint32_t, uint32_t, int32_t *);
      auto get_param = reinterpret_cast<GetBufferParameterivFn>(
          ResolveHostGraphicsSymbol("glGetBufferParameteriv"));
      if (get_param != nullptr) {
        get_param(target, 0x8764u /* GL_BUFFER_SIZE */, &buffer_size);
      }
      if (buffer_size <= 0) return finish(set_result(0));
      std::string alloc_error;
      const uint64_t guest_address = AllocateGuest(
          static_cast<size_t>(buffer_size), 16, &alloc_error);
      if (guest_address == 0) return finish(set_result(0));
      if (access_raw != 0x88B9u /* GL_WRITE_ONLY */) {
        using GetBufferSubDataFn =
            void (*)(uint32_t, intptr_t, intptr_t, void *);
        auto get = reinterpret_cast<GetBufferSubDataFn>(
            ResolveHostGraphicsSymbol("glGetBufferSubData"));
        if (get != nullptr) {
          get(target, 0, static_cast<intptr_t>(buffer_size),
              reinterpret_cast<void *>(
                  static_cast<uintptr_t>(guest_address)));
        }
      }
      uint32_t access = 2u;  // GL_MAP_WRITE_BIT
      if (access_raw == 0x88B8u) access = 1u;         // GL_READ_ONLY
      else if (access_raw == 0x88BAu) access = 3u;    // GL_READ_WRITE
      const uintptr_t context = CurrentHostEgLContext();
      {
        std::lock_guard<std::mutex> lock(GuestGlMapMutex());
        GuestGlBufferMapping &mapping =
            GuestGlBufferMappings()[{context, target}];
        if (mapping.guest_address != 0 && mapping.guest_address != guest_address) {
          UploadGuestGlMapping(mapping);
          ReleaseGuestAllocation(mapping.guest_address);
        }
        mapping.target = target;
        mapping.offset = 0;
        mapping.length = static_cast<size_t>(buffer_size);
        mapping.guest_address = guest_address;
        mapping.access = access;
      }
      return finish(set_result(guest_address));
    }
    if (is("glFlushMappedBufferRange")) {
      const uint32_t target = static_cast<uint32_t>(cpu.ReadX(0));
      const int64_t range_offset = static_cast<int64_t>(cpu.ReadX(1));
      const uint64_t range_length = cpu.ReadX(2);
      const uintptr_t context = CurrentHostEgLContext();
      GuestGlBufferMapping partial;
      bool has_mapping = false;
      {
        std::lock_guard<std::mutex> lock(GuestGlMapMutex());
        auto found = GuestGlBufferMappings().find({context, target});
        if (found != GuestGlBufferMappings().end()) {
          const GuestGlBufferMapping &m = found->second;
          if (range_offset >= 0 &&
              static_cast<uint64_t>(range_offset) <= m.length) {
            const uint64_t available = m.length - range_offset;
            partial = m;
            partial.offset = m.offset + range_offset;
            partial.length = static_cast<size_t>(
                std::min<uint64_t>(range_length, available));
            has_mapping = true;
          }
        }
      }
      if (has_mapping) {
        std::lock_guard<std::mutex> lock(GuestGlMapMutex());
        UploadGuestGlMapping(partial);
      }
      return finish(set_result(0));
    }
    if (is("glUnmapBuffer")) {
      const uint32_t target = static_cast<uint32_t>(cpu.ReadX(0));
      const uintptr_t context = CurrentHostEgLContext();
      GuestGlBufferMapping mapping;
      bool found_mapping = false;
      {
        std::lock_guard<std::mutex> lock(GuestGlMapMutex());
        auto found = GuestGlBufferMappings().find({context, target});
        if (found != GuestGlBufferMappings().end()) {
          mapping = found->second;
          GuestGlBufferMappings().erase(found);
          found_mapping = true;
        }
      }
      static std::atomic<int> unmap_log_n{0};
      if (found_mapping && unmap_log_n.fetch_add(1) < 120) {
        NESTVM_DEBUG_LOGI("NestVmGfxMap",
            "unmap target=%#x off=%lld len=%zu access=%#x addr=%p",
            mapping.target, (long long)mapping.offset, mapping.length,
            mapping.access, (void*)mapping.guest_address);
      }
      if (found_mapping) {
        if ((mapping.access & 0x2u) != 0) {
          std::lock_guard<std::mutex> lock(GuestGlMapMutex());
          UploadGuestGlMapping(mapping);
          if (mapping.target == 0x88ebu) {
            using GetErrorFn = uint32_t (*)();
            auto ge = reinterpret_cast<GetErrorFn>(
                ResolveHostGraphicsSymbol("glGetError"));
            const uint32_t err = ge ? ge() : 0;
            static std::atomic<int> pbo_unmap_n{0};
            if (pbo_unmap_n.fetch_add(1) < 80) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxPbo",
                  "unmap buf_upload off=%lld len=%zu access=%#x err=%#x",
                  (long long)mapping.offset, mapping.length,
                  mapping.access, err);
            }
          }
        }
        if (mapping.guest_address != 0) {
          ReleaseGuestAllocation(mapping.guest_address);
        }
      }
      return finish(set_result(1));
    }
    if (is("glClearColor") || is("glBlendColor")) {
      const float fc0 = ReadVectorFloat(cpu, 0), fc1 = ReadVectorFloat(cpu, 1);
      const float fc2 = ReadVectorFloat(cpu, 2), fc3 = ReadVectorFloat(cpu, 3);
      if (GfxFlowOn() && is("glClearColor")) {
        static std::atomic<int> cc_n{0};
        if (cc_n.fetch_add(1) < 400) {
          NESTVM_DEBUG_LOGI("NestVmGfxClear",
              "rgba=%.4f,%.4f,%.4f,%.4f", fc0, fc1, fc2, fc3);
        }
      }
      auto fn = reinterpret_cast<void (*)(float, float, float, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) fn(fc0, fc1, fc2, fc3);
      return finish(set_result(0));
    }
    if (is("glClearDepthf") || is("glLineWidth")) {
      auto fn = reinterpret_cast<void (*)(float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) fn(ReadVectorFloat(cpu, 0));
      return finish(set_result(0));
    }
    if (is("glUniform1f")) {
      {
        char dpp[8] = {0};
        if (__system_property_get("debug.nestvm.gfxdbg", dpp) > 0 && dpp[0] == '1') {
          static std::atomic<int> n{0};
          if (n.fetch_add(1) < 500) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgUni",
                "glUniform1f prog=%u loc=%lld v0=%.4f", ThreadGfxFlow().prog,
                (long long)static_cast<int32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0));
          }
        }
      }
      auto fn = reinterpret_cast<void (*)(int32_t, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<int32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0));
      }
      return finish(set_result(0));
    }
    if (is("glUniform2f")) {
      {
        char dpp[8] = {0};
        if (__system_property_get("debug.nestvm.gfxdbg", dpp) > 0 && dpp[0] == '1') {
          static std::atomic<int> n{0};
          if (n.fetch_add(1) < 300) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgUni",
                "glUniform2f prog=%u loc=%lld v=%.4f,%.4f", ThreadGfxFlow().prog,
                (long long)static_cast<int32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0),
                ReadVectorFloat(cpu, 1));
          }
        }
      }
      auto fn = reinterpret_cast<void (*)(int32_t, float, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<int32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0),
           ReadVectorFloat(cpu, 1));
      }
      return finish(set_result(0));
    }
    if (is("glUniform3f")) {
      {
        char dpp[8] = {0};
        if (__system_property_get("debug.nestvm.gfxdbg", dpp) > 0 && dpp[0] == '1') {
          static std::atomic<int> n{0};
          if (n.fetch_add(1) < 300) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgUni",
                "glUniform3f prog=%u loc=%lld v=%.4f,%.4f,%.4f", ThreadGfxFlow().prog,
                (long long)static_cast<int32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0),
                ReadVectorFloat(cpu, 1), ReadVectorFloat(cpu, 2));
          }
        }
      }
      auto fn =
          reinterpret_cast<void (*)(int32_t, float, float, float)>(
              ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<int32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0),
           ReadVectorFloat(cpu, 1), ReadVectorFloat(cpu, 2));
      }
      return finish(set_result(0));
    }
    if (is("glUniform4f")) {
      {
        char dpp[8] = {0};
        if (__system_property_get("debug.nestvm.gfxdbg", dpp) > 0 && dpp[0] == '1') {
          static std::atomic<int> n{0};
          if (n.fetch_add(1) < 500) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgUni",
                "glUniform4f prog=%u loc=%lld v=%.4f,%.4f,%.4f,%.4f", ThreadGfxFlow().prog,
                (long long)static_cast<int32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0),
                ReadVectorFloat(cpu, 1), ReadVectorFloat(cpu, 2), ReadVectorFloat(cpu, 3));
          }
        }
      }
      auto fn = reinterpret_cast<void (*)(int32_t, float, float, float,
                                          float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<int32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0),
           ReadVectorFloat(cpu, 1), ReadVectorFloat(cpu, 2),
           ReadVectorFloat(cpu, 3));
      }
      return finish(set_result(0));
    }
    if (is("glProgramUniform4f")) {
      {
        char dpp[8] = {0};
        if (__system_property_get("debug.nestvm.gfxdbg", dpp) > 0 && dpp[0] == '1') {
          static std::atomic<int> n{0};
          if (n.fetch_add(1) < 1000) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgUni",
                "glProgramUniform4f prog=%lld loc=%lld v=%.4f,%.4f,%.4f,%.4f",
                (long long)static_cast<int32_t>(cpu.ReadX(0)),
                (long long)static_cast<int32_t>(cpu.ReadX(1)), ReadVectorFloat(cpu, 0),
                ReadVectorFloat(cpu, 1), ReadVectorFloat(cpu, 2), ReadVectorFloat(cpu, 3));
          }
        }
      }
      auto fn = reinterpret_cast<void (*)(uint32_t, int32_t, float, float,
                                          float, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<uint32_t>(cpu.ReadX(0)),
           static_cast<int32_t>(cpu.ReadX(1)), ReadVectorFloat(cpu, 0),
           ReadVectorFloat(cpu, 1), ReadVectorFloat(cpu, 2),
           ReadVectorFloat(cpu, 3));
      }
      return finish(set_result(0));
    }
    if (is("glProgramUniform3f") || is("glProgramUniform2f") ||
        is("glProgramUniform1f")) {
      auto fn = reinterpret_cast<void (*)(uint32_t, int32_t, float, float,
                                          float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        if (symbol == "glProgramUniform1f") {
          reinterpret_cast<void (*)(uint32_t, int32_t, float)>(fn)(
              static_cast<uint32_t>(cpu.ReadX(0)),
              static_cast<int32_t>(cpu.ReadX(1)), ReadVectorFloat(cpu, 0));
        } else if (symbol == "glProgramUniform2f") {
          reinterpret_cast<void (*)(uint32_t, int32_t, float, float)>(fn)(
              static_cast<uint32_t>(cpu.ReadX(0)),
              static_cast<int32_t>(cpu.ReadX(1)), ReadVectorFloat(cpu, 0),
              ReadVectorFloat(cpu, 1));
        } else {
          fn(static_cast<uint32_t>(cpu.ReadX(0)),
             static_cast<int32_t>(cpu.ReadX(1)), ReadVectorFloat(cpu, 0),
             ReadVectorFloat(cpu, 1), ReadVectorFloat(cpu, 2));
        }
      }
      return finish(set_result(0));
    }
    if (GfxLogOn() && is("glPixelStorei")) {
      static std::atomic<int> pix_log_n{0};
      if (pix_log_n.fetch_add(1) < 64) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxPix", "pname=0x%llx val=%lld",
                            (unsigned long long)cpu.ReadX(0), (long long)cpu.ReadX(1));
      }
    }
    if (GfxLogOn() && is("glUniform4fv")) {
      static std::atomic<int> uni_log_n{0};
      if (uni_log_n.fetch_add(1) < 256) {
        const uint64_t p = cpu.ReadX(2);
        const float *f = reinterpret_cast<const float *>(static_cast<uintptr_t>(p));
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxUni", "loc=%lld cnt=%lld v=%.3f,%.3f,%.3f,%.3f",
                            (long long)cpu.ReadX(0), (long long)cpu.ReadX(1),
                            f ? f[0] : -1.f, f ? f[1] : -1.f, f ? f[2] : -1.f, f ? f[3] : -1.f);
      }
    }
    if (is("glTexParameterf") || is("glSamplerParameterf")) {
      auto fn = reinterpret_cast<void (*)(uint32_t, uint32_t, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<uint32_t>(cpu.ReadX(0)),
           static_cast<uint32_t>(cpu.ReadX(1)), ReadVectorFloat(cpu, 0));
      }
      return finish(set_result(0));
    }
    if (is("glDepthRangef")) {
      auto fn = reinterpret_cast<void (*)(float, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) fn(ReadVectorFloat(cpu, 0), ReadVectorFloat(cpu, 1));
      return finish(set_result(0));
    }
    if (is("glVertexAttrib2f")) {
      auto fn = reinterpret_cast<void (*)(uint32_t, float, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<uint32_t>(cpu.ReadX(0)),
           ReadVectorFloat(cpu, 0), ReadVectorFloat(cpu, 1));
      }
      return finish(set_result(0));
    }
    if (is("glVertexAttrib3f")) {
      auto fn = reinterpret_cast<void (*)(uint32_t, float, float, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<uint32_t>(cpu.ReadX(0)),
           ReadVectorFloat(cpu, 0), ReadVectorFloat(cpu, 1),
           ReadVectorFloat(cpu, 2));
      }
      return finish(set_result(0));
    }
    if (is("glVertexAttrib4f")) {
      auto fn = reinterpret_cast<void (*)(uint32_t, float, float, float, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<uint32_t>(cpu.ReadX(0)),
           ReadVectorFloat(cpu, 0), ReadVectorFloat(cpu, 1),
           ReadVectorFloat(cpu, 2), ReadVectorFloat(cpu, 3));
      }
      return finish(set_result(0));
    }
    if (is("glPolygonOffset")) {
      auto fn = reinterpret_cast<void (*)(float, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(ReadVectorFloat(cpu, 0), ReadVectorFloat(cpu, 1));
      }
      return finish(set_result(0));
    }
    if (is("glVertexAttrib1f")) {
      auto fn = reinterpret_cast<void (*)(uint32_t, float)>(
          ResolveHostGraphicsSymbol(symbol));
      if (fn != nullptr) {
        fn(static_cast<uint32_t>(cpu.ReadX(0)), ReadVectorFloat(cpu, 0));
      }
      return finish(set_result(0));
    }
    void *host_fn = ResolveHostGraphicsSymbol(symbol);
    if (host_fn == nullptr) {
      static std::mutex miss_mu;
      static std::unordered_set<std::string> miss_seen;
      std::lock_guard<std::mutex> lk(miss_mu);
      if (miss_seen.insert(name).second) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxMiss", "%s", name.c_str());
      }
      return finish(set_result(0));
    }
    if (name == "eglSwapBuffers") {
      EGLDisplay display = reinterpret_cast<EGLDisplay>(
          static_cast<uintptr_t>(cpu.ReadX(0)));
      EGLSurface surface = reinterpret_cast<EGLSurface>(
          static_cast<uintptr_t>(cpu.ReadX(1)));
      using SwapBuffersFn = unsigned int (*)(EGLDisplay, EGLSurface);
      GuestSyntheticWindow *synth = FindSyntheticEglSurface(surface);
      if (synth != nullptr && synth->guest_texture != nullptr) {
        const int pw = synth->pbuffer_width > 0 ? synth->pbuffer_width
                                                : std::max(1, synth->width);
        const int ph = synth->pbuffer_height > 0 ? synth->pbuffer_height
                                                 : std::max(1, synth->height);
        const size_t src_bytes = static_cast<size_t>(pw) * ph * 4;
        if (src_bytes > 0 && src_bytes <= (64u << 20)) {
          static thread_local std::vector<uint8_t> rgba;
          rgba.resize(src_bytes);
          using ReadPixelsFn = void (*)(int, int, int, int, unsigned, unsigned,
                                        void *);
          auto read_pixels = reinterpret_cast<ReadPixelsFn>(
              ResolveHostGraphicsSymbol("glReadPixels"));
          if (read_pixels != nullptr) {
            read_pixels(0, 0, pw, ph, 0x1908u, 0x1401u, rgba.data());
            {
              static std::atomic<int> dbg_n{0};
              const int seq = dbg_n.fetch_add(1);
              if (seq < 12) {
                const uint8_t *c0 = rgba.data() + (static_cast<size_t>(ph) / 2 * pw + pw / 2) * 4;
                const uint8_t *c1 = rgba.data() + (static_cast<size_t>(ph) / 4 * pw + 30) * 4;
                const uint8_t *c2 = rgba.data() + (static_cast<size_t>(ph) * 3 / 4 * pw + pw / 3) * 4;
                __android_log_print(ANDROID_LOG_INFO, "NestVmFrameDbg",
                                    "seq=%d pw=%d ph=%d mid=%u,%u,%u,%u q1=%u,%u,%u,%u q3=%u,%u,%u,%u",
                                    seq, pw, ph, c0[0], c0[1], c0[2], c0[3],
                                    c1[0], c1[1], c1[2], c1[3], c2[0], c2[1], c2[2], c2[3]);
              }
              if (seq == 2) {
                FILE *f = std::fopen("/data/data/com.bench.vmhost/files/vframe.rgba", "wb");
                if (f != nullptr) {
                  std::fwrite(rgba.data(), 1, src_bytes, f);
                  std::fclose(f);
                  __android_log_print(ANDROID_LOG_INFO, "NestVmFrameDbg",
                                      "dumped %dx%d bytes=%zu", pw, ph, src_bytes);
                } else {
                  __android_log_print(ANDROID_LOG_INFO, "NestVmFrameDbg", "dump open failed");
                }
              }
            }
            nestvm::runtime::VObject *texture = synth->guest_texture;
            nestvm::runtime::VObject *bitmap =
                GuestFieldObject(texture, "bitmap");
            if (bitmap != nullptr) {
              const int bw = nestvm::runtime::bitmap_pixels::Width(bitmap);
              const int bh = nestvm::runtime::bitmap_pixels::Height(bitmap);
              const int bcap =
                  nestvm::runtime::bitmap_pixels::Capacity(bitmap);
              int32_t *pixels = static_cast<int32_t *>(
                  nestvm::runtime::bitmap_pixels::Data(bitmap));
              if (bw > 0 && bh > 0 && pixels != nullptr &&
                  bcap >= bw * bh) {
                for (int y = 0; y < bh; ++y) {
                  const int sy = ph - 1 - (y * ph) / bh;
                  const uint8_t *src_row =
                      rgba.data() + static_cast<size_t>(sy) * pw * 4;
                  int32_t *dst_row =
                      pixels + static_cast<size_t>(y) * bw;
                  for (int x = 0; x < bw; ++x) {
                    const int sx = (x * pw) / bw;
                    const uint8_t *p = src_row + static_cast<size_t>(sx) * 4;
                    dst_row[x] = (static_cast<int32_t>(p[3]) << 24) |
                                 (static_cast<int32_t>(p[0]) << 16) |
                                 (static_cast<int32_t>(p[1]) << 8) |
                                 static_cast<int32_t>(p[2]);
                  }
                }
                const int tex_name = GuestViewIntField(texture, "texName", 0);
                if (tex_name > 0) {
                  nestvm::runtime::MarkSurfaceTextureFrameDirty(tex_name);
                }
                nestvm::runtime::MarkSurfaceTextureFramePending(texture);
              }
            }
          }
        }
      }
      const unsigned int swapped = reinterpret_cast<SwapBuffersFn>(host_fn)(
          display, surface);
      return finish(set_result(swapped));
    }
    if (is("glDrawArrays") && name == "glDrawArrays") {
      static int glv_dbg = 0;
      if (glv_dbg++ < 2) {
        auto gs = reinterpret_cast<const uint8_t *(*)(uint32_t)>(
            ResolveHostGraphicsSymbol("glGetString"));
        if (gs) {
          const uint8_t *v = gs(0x1F02);
          const uint8_t *sl = gs(0x8B8C);
          __android_log_print(ANDROID_LOG_INFO, "NestVmGfxVer", "ver=%s sl=%s",
                              v ? reinterpret_cast<const char *>(v) : "?",
                              sl ? reinterpret_cast<const char *>(sl) : "?");
        }
      }
    }
    if (name == "eglSwapBuffers") {
      char fp[8] = {0};
      {
        static int egl_cfg_log_n = 0;
        static void *egl_cfg_surfs[6] = {0};
        if (egl_cfg_log_n < 24) {
          using GetCurSurfFn = void *(*)(uint32_t);
          using QuerySurfFn = int (*)(void *, void *, int, int *);
          using GetCfgAttribFn = int (*)(void *, void *, int, int *);
          auto get_dpy = reinterpret_cast<void *(*)()>(ResolveHostGraphicsSymbol("eglGetCurrentDisplay"));
          auto get_surf = reinterpret_cast<GetCurSurfFn>(ResolveHostGraphicsSymbol("eglGetCurrentSurface"));
          auto qs = reinterpret_cast<QuerySurfFn>(ResolveHostGraphicsSymbol("eglQuerySurface"));
          auto gca = reinterpret_cast<GetCfgAttribFn>(ResolveHostGraphicsSymbol("eglGetConfigAttrib"));
          if (get_dpy && get_surf && qs && gca) {
            void *dpy = get_dpy();
            void *surf = get_surf(0x3059u);
            int cfgid = -1, red = -1, green = -1, blue = -1, alpha = -1, depth = -1, stencil = -1, samples = -1;
            if (qs(dpy, surf, 0x3028, &cfgid)) {
              void *cfg = reinterpret_cast<void *>(0);
              // Resolve config object by id via eglGetConfigs scan.
              using GetConfigsFn = int (*)(void *, void **, int, int *);
              auto gc = reinterpret_cast<GetConfigsFn>(ResolveHostGraphicsSymbol("eglGetConfigs"));
              if (gc) {
                void *cfgs[64]; int n = 0;
                if (gc(dpy, cfgs, 64, &n)) {
                  for (int i = 0; i < n; ++i) {
                    int id = -1;
                    gca(dpy, cfgs[i], 0x3028, &id);
                    if (id == cfgid) { cfg = cfgs[i]; break; }
                  }
                }
              }
              if (cfg) {
                gca(dpy, cfg, 0x3023, &red); gca(dpy, cfg, 0x3024, &alpha);
                gca(dpy, cfg, 0x3022, &blue); gca(dpy, cfg, 0x3021, &green);
                gca(dpy, cfg, 0x3025, &depth); gca(dpy, cfg, 0x3026, &stencil);
                gca(dpy, cfg, 0x3031, &samples);
              }
              bool seen_surf = false;
              for (void *ps : egl_cfg_surfs) if (ps == surf) seen_surf = true;
              if (!seen_surf) {
                for (void *&ps : egl_cfg_surfs) if (ps == nullptr) { ps = surf; break; }
                __android_log_print(ANDROID_LOG_INFO, "NestVmEglCfg",
                    "surf=%p cfgid=%d stencil=%d depth=%d rgb=%d,%d,%d alpha=%d samples=%d",
                    surf, cfgid, stencil, depth, red, green, blue, alpha, samples);
              }
            }
          }
          ++egl_cfg_log_n;
        }
      }
      if (__system_property_get("debug.nestvm.fbdump", fp) > 0 && fp[0] == '1') {
        static int fb_n = 0;
        if (fb_n < 3) {
          auto fin = reinterpret_cast<void (*)()>(ResolveHostGraphicsSymbol("glFinish"));
          auto bind = reinterpret_cast<void (*)(uint32_t, uint32_t)>(ResolveHostGraphicsSymbol("glBindFramebuffer"));
          auto rp = reinterpret_cast<void (*)(int, int, int, int, uint32_t, uint32_t, void *)>(ResolveHostGraphicsSymbol("glReadPixels"));
          static uint8_t *buf = nullptr;
          if (!buf) buf = static_cast<uint8_t *>(calloc(1080ull * 2337ull, 4));
          if (fin) fin();
          const uint32_t fbos[5] = {0, 7, 9, 10, 5};
          for (int fi = 0; fi < 5; ++fi) {
            if (!bind || !rp || !buf) break;
            bind(0x8D40, fbos[fi]);
            memset(buf, 0, 1080ull * 32ull * 4ull);  // clear first rows cheaply
            const int w = (fbos[fi] == 10 ? 1024 : 1080);
            const int h = (fbos[fi] == 10 ? 32 : 2337);
            rp(0, 0, w, h, 0x1908, 0x1401, buf);
            uint64_t sum[3] = {0,0,0}, nonbg = 0, nonwhite = 0;
            int minr = 255, maxr = 0, ming = 255, maxg = 0, minb = 255, maxb = 0;
            uint32_t colors = 0;
            uint32_t seen[64]; int seen_n = 0;
            for (int y = 0; y < h; y += 7) {
              for (int x = 0; x < w; x += 7) {
                const uint8_t *px = buf + (static_cast<size_t>(y) * w + x) * 4;
                sum[0] += px[0]; sum[1] += px[1]; sum[2] += px[2];
                if (px[0] < minr) minr = px[0]; if (px[0] > maxr) maxr = px[0];
                if (px[1] < ming) ming = px[1]; if (px[1] > maxg) maxg = px[1];
                if (px[2] < minb) minb = px[2]; if (px[2] > maxb) maxb = px[2];
                if (abs(px[0] - 215) > 4 || abs(px[1] - 214) > 4 || abs(px[2] - 199) > 4) ++nonbg;
                if (px[0] < 245 || px[1] < 245 || px[2] < 245) ++nonwhite;
                const uint32_t c = (px[0] << 16) | (px[1] << 8) | px[2];
                bool found = false;
                for (int k = 0; k < seen_n; ++k) if (seen[k] == c) { found = true; break; }
                if (!found && seen_n < 64) seen[seen_n++] = c;
              }
            }
            const uint64_t n = static_cast<uint64_t>(((w + 6) / 7)) * ((h + 6) / 7);
            const uint8_t *cp = buf + (static_cast<size_t>(h / 2) * w + w / 2) * 4;
            __android_log_print(ANDROID_LOG_INFO, "NestVmFbDump",
                "n=%d fbo=%u %dx%d avg=%.1f,%.1f,%.1f rng=%d-%d/%d-%d/%d-%d nonbg=%llu/%llu nonwhite=%llu colors=%d center=(%u,%u,%u,%u)",
                fb_n, fbos[fi], w, h,
                double(sum[0]) / n, double(sum[1]) / n, double(sum[2]) / n,
                minr, maxr, ming, maxg, minb, maxb,
                (unsigned long long)nonbg, (unsigned long long)n,
                (unsigned long long)nonwhite, seen_n, cp[0], cp[1], cp[2], cp[3]);
            if (fb_n == 0) {
              uint32_t hist_c[8] = {0}; uint32_t hist_n[8] = {0}; int hn = 0;
              int bx0 = w, by0 = h, bx1 = -1, by1 = -1; uint64_t black_n = 0;
              for (int y = 0; y < h; y += 2) {
                for (int x = 0; x < w; x += 2) {
                  const uint8_t *px = buf + (static_cast<size_t>(y) * w + x) * 4;
                  const uint32_t c = (px[0] << 16) | (px[1] << 8) | px[2];
                  bool found = false;
                  for (int k = 0; k < hn; ++k) if (hist_c[k] == c) { ++hist_n[k]; found = true; break; }
                  if (!found && hn < 8) { hist_c[hn] = c; hist_n[hn] = 1; ++hn; }
                  if (px[0] < 100 && px[1] < 100 && px[2] < 100) {
                    ++black_n;
                    if (x < bx0) bx0 = x; if (x > bx1) bx1 = x;
                    if (y < by0) by0 = y; if (y > by1) by1 = y;
                  }
                }
              }
              __android_log_print(ANDROID_LOG_INFO, "NestVmFbDump",
                  "n=%d fbo=%u hist0=%06x:%u hist1=%06x:%u hist2=%06x:%u hist3=%06x:%u black=%llu bbox=%d,%d-%d,%d",
                  fb_n, fbos[fi], hist_c[0], hist_n[0], hist_c[1], hist_n[1],
                  hist_c[2], hist_n[2], hist_c[3], hist_n[3],
                  (unsigned long long)black_n, bx0, by0, bx1, by1);
              char rawpath[128];
              snprintf(rawpath, sizeof(rawpath), "/data/data/com.bench.vmhost/files/fbd_%u.raw", fbos[fi]);
              if (FILE *rf = fopen(rawpath, "wb")) {
                fwrite(buf, 1, static_cast<size_t>(w) * h * 4, rf);
                fclose(rf);
              }
            }
          }
          bind(0x8D40, 0);
          ++fb_n;
        }
      }
    }
    {
      char dp[8] = {0};
      const bool dlog = __system_property_get("debug.nestvm.gfxlog", dp) > 0 && dp[0] == '1';
      if (dlog && name == "eglCreateContext") {
        const int32_t *attr = reinterpret_cast<const int32_t *>(static_cast<uintptr_t>(cpu.ReadX(3)));
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxEgl", "eglCreateContext dpy=0x%llx cfg=0x%llx share=0x%llx attr=%p [0x%x,0x%x,0x%x,0x%x]",
            (unsigned long long)cpu.ReadX(0), (unsigned long long)cpu.ReadX(1),
            (unsigned long long)cpu.ReadX(2), (const void*)attr,
            attr ? attr[0] : 0, attr ? attr[1] : 0, attr ? attr[2] : 0, attr ? attr[3] : 0);
      }
      if (dlog && name == "glShaderSource") {
        const int32_t count = static_cast<int32_t>(cpu.ReadX(1));
        const char *const *srcs = reinterpret_cast<const char *const *>(static_cast<uintptr_t>(cpu.ReadX(2)));
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxSh", "glShaderSource sh=%lld count=%d", (long long)cpu.ReadX(0), count);
        if (srcs != nullptr && count > 0) {
          for (int i = 0; i < count && i < 4; ++i) {
            if (srcs[i]) {
              const size_t total = strnlen(srcs[i], 8192);
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxSh", "src[%d] total=%zu", i, total);
              size_t off = 0;
              while (off < total) {
                char buf[720];
                size_t n = total - off;
                if (n > sizeof(buf) - 1) n = sizeof(buf) - 1;
                memcpy(buf, srcs[i] + off, n); buf[n] = 0;
                for (size_t k = 0; k < n; ++k) if (buf[k] == '\n') buf[k] = ' ';
                __android_log_print(ANDROID_LOG_INFO, "NestVmGfxSh", "src[%d+%zu]: %s", i, off, buf);
                off += n;
              }
            }
          }
        }
      }
      {
        static uint32_t dbg_bound = 0;
        static uint32_t dbg_tw[4096] = {0};
        static uint32_t dbg_th[4096] = {0};
        if (dlog && name == "glBindTexture") dbg_bound = static_cast<uint32_t>(cpu.ReadX(1));
        if (dlog && name == "glTexImage2D") {
          if (dbg_bound < 4096) { dbg_tw[dbg_bound] = (uint32_t)cpu.ReadX(3); dbg_th[dbg_bound] = (uint32_t)cpu.ReadX(4); }
        }
        if (dlog && name == "glTexSubImage2D" && dbg_bound < 4096 && dbg_tw[dbg_bound] != 0) {
          static int tex_dump_n = 0;
          if (tex_dump_n < 60) {
            uint64_t px = 0;
            const uint64_t dsp = cpu.context().sp;
            if (dsp != 0) address_space_.ReadU64(dsp, &px);
            if (px != 0) {
              const uint32_t w = (uint32_t)cpu.ReadX(4), h = (uint32_t)cpu.ReadX(5);
              const uint32_t fmt = (uint32_t)cpu.ReadX(6);
              const size_t bpp = (fmt == 0x1908) ? 4 : 1;
              char tp[160];
              snprintf(tp, sizeof(tp), "/data/user/0/com.nestvm.host/files/tex_%03d_id%u_%ux%u_f%x.bin", tex_dump_n, dbg_bound, w, h, fmt);
              FILE *tf = fopen(tp, "wb");
              if (tf) { fwrite(reinterpret_cast<const void *>(static_cast<uintptr_t>(px)), 1, (size_t)w * h * bpp, tf); fclose(tf); }
              {
                const uint64_t lr = cpu.ReadX(30);
                const uint64_t lb = owner.FindModuleBaseAt(lr);
                __android_log_print(ANDROID_LOG_INFO, "NestVmTexDump", "n=%d id=%u %ux%u at=0x%llx lr=0x%llx off=0x%llx mod=%s", tex_dump_n, dbg_bound, w, h,
                    (unsigned long long)px, (unsigned long long)lr, (unsigned long long)(lb ? lr - lb : 0), owner.FindModulePathAt(lr).c_str());
                if (tex_dump_n == 0) {
                  uint64_t fp = cpu.ReadX(29);
                  uint64_t flr = cpu.ReadX(30);
                  for (int depth = 0; depth < 14 && fp != 0; ++depth) {
                    uint64_t next = 0, ret = 0;
                    if (!address_space_.ReadU64(fp, &next)) break;
                    if (!address_space_.ReadU64(fp + 8, &ret)) break;
                    const uint64_t rb = owner.FindModuleBaseAt(ret);
                    __android_log_print(ANDROID_LOG_INFO, "NestVmTexBt", "d=%d lr=0x%llx off=0x%llx mod=%s", depth,
                        (unsigned long long)ret, (unsigned long long)(rb ? ret - rb : 0), owner.FindModulePathAt(ret).c_str());
                    if (next <= fp) break;
                    fp = next;
                  }
                  const uint64_t rb0 = owner.FindModuleBaseAt(flr);
                  __android_log_print(ANDROID_LOG_INFO, "NestVmTexBt", "cur lr=0x%llx off=0x%llx", (unsigned long long)flr, (unsigned long long)(rb0 ? flr - rb0 : 0));
                }
              }
              ++tex_dump_n;
            }
          }
        }
      }
      if (dlog && name == "glUniformMatrix3fv") {
        const float *m = reinterpret_cast<const float *>(static_cast<uintptr_t>(cpu.ReadX(3)));
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxMat", "loc=%lld cnt=%lld m=[%.4f %.4f %.4f | %.4f %.4f %.4f | %.4f %.4f %.4f]",
            (long long)cpu.ReadX(0), (long long)cpu.ReadX(1),
            m?m[0]:0.f, m?m[1]:0.f, m?m[2]:0.f, m?m[3]:0.f, m?m[4]:0.f, m?m[5]:0.f, m?m[6]:0.f, m?m[7]:0.f, m?m[8]:0.f);
      }
      if (dlog && name == "glBufferData" && cpu.ReadX(1) == 0x1170 && cpu.ReadX(2) != 0) {
        {
          static int bt_done = 0;
          if (bt_done == 0) {
            bt_done = 1;
            uint64_t fp = cpu.ReadX(29);
            for (int depth = 0; depth < 20 && fp != 0; ++depth) {
              uint64_t next = 0, ret = 0;
              if (!address_space_.ReadU64(fp, &next)) break;
              if (!address_space_.ReadU64(fp + 8, &ret)) break;
              const uint64_t rb = owner.FindModuleBaseAt(ret);
              __android_log_print(ANDROID_LOG_INFO, "NestVmBufBt", "d=%d off=0x%llx mod=%s", depth,
                  (unsigned long long)(rb ? ret - rb : 0), owner.FindModulePathAt(ret).c_str());
              if (next <= fp) break;
              fp = next;
            }
          }
        }
        const float *v = reinterpret_cast<const float *>(static_cast<uintptr_t>(cpu.ReadX(2)));
        float x0=1e9f,x1=-1e9f,y0=1e9f,y1=-1e9f,c0=1e9f,c1=-1e9f;
        for (int i = 0; i < 372; ++i) {
          float x=v[i*3], y=v[i*3+1], c=v[i*3+2];
          if(x<x0)x0=x; if(x>x1)x1=x; if(y<y0)y0=y; if(y>y1)y1=y; if(c<c0)c0=c; if(c>c1)c1=c;
        }
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxVtx", "372verts x[%.2f,%.2f] y[%.2f,%.2f] cov[%.2f,%.2f]",
            x0,x1,y0,y1,c0,c1);
        {
          static int vtx_dump_n = 0;
          if (vtx_dump_n < 2) {
            char vp[128];
            snprintf(vp, sizeof(vp), "/data/user/0/com.nestvm.host/files/vtx_%d.bin", vtx_dump_n);
            FILE *vf = fopen(vp, "wb");
            if (vf) { fwrite(v, 1, 0x1170, vf); fclose(vf); }
            ++vtx_dump_n;
          }
        }
        int shown = 0;
        for (int i = 0; i < 372 && shown < 12; ++i) {
          float x=v[i*3], y=v[i*3+1], c=v[i*3+2];
          if (x < -50.f || x > 50.f || y < -50.f || y > 50.f) {
            uint32_t xb, yb, cb;
            memcpy(&xb, &x, 4); memcpy(&yb, &y, 4); memcpy(&cb, &c, 4);
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxVtxBad", "i=%d v=[%.3f(0x%08x) %.3f(0x%08x) %.3f(0x%08x)]",
                i, x, xb, y, yb, c, cb);
            ++shown;
          }
        }
      }
      if (dlog && name == "glAttachShader") {
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxSh", "glAttachShader prog=%lld sh=%lld",
            (long long)cpu.ReadX(0), (long long)cpu.ReadX(1));
      }
    }
    uint64_t args[10] = {};
    for (int i = 0; i < 8; ++i) args[i] = cpu.ReadX(i);
    const uint64_t sp = cpu.context().sp;
    if (sp != 0) {
      address_space_.ReadU64(sp, &args[8]);
      address_space_.ReadU64(sp + 8, &args[9]);
    }
    GfxFlowTrack &tr = ThreadGfxFlow();
    if (name == "glActiveTexture") {
      const uint32_t unit = static_cast<uint32_t>(args[0]);
      if (unit >= 0x84C0u && unit < 0x84C0u + 16u) tr.active_unit = unit - 0x84C0u;
    } else if (name == "glBindTexture") {
      if (args[0] == 0xde1u && tr.active_unit < 16u) tr.tex[tr.active_unit] = static_cast<uint32_t>(args[1]);
    } else if (name == "glUseProgram") {
      tr.prog = static_cast<uint32_t>(args[0]);
      if (tr.prog != 0) {
        char lp[8] = {0};
        if (__system_property_get("debug.nestvm.gfxlog", lp) > 0 && lp[0] == '1') {
          static std::mutex prog_mu;
          static std::unordered_set<uint32_t> logged_progs;
          bool do_log = false;
          {
            std::lock_guard<std::mutex> lk(prog_mu);
            if (logged_progs.size() < 512 && logged_progs.insert(tr.prog).second) do_log = true;
          }
          if (do_log) {
            using GetProgramivFn = void (*)(uint32_t, uint32_t, int32_t *);
            using GetActiveUniformFn = void (*)(uint32_t, uint32_t, int32_t, int32_t *, int32_t *, uint32_t *, char *);
            using GetUniformLocFn = int32_t (*)(uint32_t, const char *);
            using GetAttachedShadersFn = void (*)(uint32_t, int32_t, int32_t *, uint32_t *);
            using GetShaderivFn = void (*)(uint32_t, uint32_t, int32_t *);
            using GetShaderSourceFn = void (*)(uint32_t, int32_t, int32_t *, char *);
            auto gpip = reinterpret_cast<GetProgramivFn>(ResolveHostGraphicsSymbol("glGetProgramiv"));
            auto gaun = reinterpret_cast<GetActiveUniformFn>(ResolveHostGraphicsSymbol("glGetActiveUniform"));
            auto guloc = reinterpret_cast<GetUniformLocFn>(ResolveHostGraphicsSymbol("glGetUniformLocation"));
            auto gatt = reinterpret_cast<GetAttachedShadersFn>(ResolveHostGraphicsSymbol("glGetAttachedShaders"));
            auto gshiv = reinterpret_cast<GetShaderivFn>(ResolveHostGraphicsSymbol("glGetShaderiv"));
            auto gshsrc = reinterpret_cast<GetShaderSourceFn>(ResolveHostGraphicsSymbol("glGetShaderSource"));
            const uint32_t prog = tr.prog;
            if (gpip && gaun) {
              int32_t nu = 0;
              gpip(prog, 0x8B86, &nu);
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxProg", "prog=%u uniforms=%d", prog, nu);
              for (int32_t i = 0; i < nu && i < 64; ++i) {
                char nb[128] = {0};
                int32_t len = 0, size = 0;
                uint32_t type = 0;
                gaun(prog, static_cast<uint32_t>(i), 127, &len, &size, &type, nb);
                int32_t loc = guloc ? guloc(prog, nb) : -1;
                __android_log_print(ANDROID_LOG_INFO, "NestVmGfxProg", "uni %d loc=%d name=%s type=%#x size=%d",
                    i, loc, nb, type, size);
              }
            }
            if (gpip && gatt && gshiv && gshsrc) {
              int32_t ns = 0;
              gpip(prog, 0x8B89, &ns);
              uint32_t shs[16] = {0};
              int32_t got = 0;
              gatt(prog, 16, &got, shs);
              for (int32_t i = 0; i < got && i < 4; ++i) {
                int32_t stype = 0, ok = 0, slen = 0;
                gshiv(shs[i], 0x8B4F, &stype);
                gshiv(shs[i], 0x8B81, &ok);
                gshiv(shs[i], 0x8B88, &slen);
                __android_log_print(ANDROID_LOG_INFO, "NestVmGfxProg", "prog=%u sh=%u type=%#x ok=%d len=%d",
                    prog, shs[i], stype, ok, slen);
                if (slen > 0 && slen < 65536) {
                  std::string src(static_cast<size_t>(slen) + 1, '\0');
                  int32_t glen = 0;
                  gshsrc(shs[i], slen + 1, &glen, &src[0]);
                  src.resize(static_cast<size_t>(glen > 0 ? glen : slen));
                  for (size_t off = 0; off < src.size(); off += 700) {
                    size_t n = src.size() - off;
                    if (n > 700) n = 700;
                    std::string part = src.substr(off, n);
                    for (char &ch : part) if (ch == '\n') ch = ' ';
                    __android_log_print(ANDROID_LOG_INFO, "NestVmGfxProgSrc", "prog=%u sh=%u+%zu: %s",
                        prog, shs[i], off, part.c_str());
                  }
                }
              }
            }
          }
        }
      }
    }
    if (GfxFlowOn()) {
      static std::mutex dump_mu;
      static int tex_dump_n = 0, buf_dump_n = 0, draw_n = 0, mat_n = 0, upload_n = 0;
      if (name == "glBufferData" || name == "glBufferSubData") {
        const uint32_t target = static_cast<uint32_t>(args[0]);
        uint32_t buf = 0;
        if (target == 0x8892u) buf = tr.array_buf;
        else if (target == 0x8893u) buf = tr.elem_buf;
        else if (target == 0x8a11u) buf = tr.uniform_buf;
        if (upload_n++ < 6000) {
          if (name == "glBufferData") {
            NESTVM_DEBUG_LOGI("NestVmGfxBuf2",
                "Data target=%#x buf=%u size=%llu ptr=%#llx usage=%#llx",
                target, buf, (unsigned long long)args[1],
                (unsigned long long)args[2], (unsigned long long)args[3]);
          } else {
            NESTVM_DEBUG_LOGI("NestVmGfxBuf2",
                "SubData target=%#x buf=%u off=%llu size=%llu ptr=%#llx",
                target, buf, (unsigned long long)args[1],
                (unsigned long long)args[2], (unsigned long long)args[3]);
          }
        }
        if (name == "glBufferData") {
          const uint64_t size = args[1];
          const uint64_t ptr = args[2];
          if (size >= 256 && size <= (2ull << 20) && ptr != 0 &&
              address_space_.IsReadable(static_cast<uintptr_t>(ptr), static_cast<size_t>(size))) {
            std::lock_guard<std::mutex> lk(dump_mu);
            if (buf_dump_n < 24) {
              char path[160];
              snprintf(path, sizeof(path), "/data/user/0/com.nestvm.host/files/gdb_%02d_b%u_t%x_%llu.bin",
                  buf_dump_n, buf, target, (unsigned long long)size);
              FILE *f = fopen(path, "wb");
              if (f) {
                fwrite(reinterpret_cast<const void *>(static_cast<uintptr_t>(ptr)), 1, size, f);
                fclose(f);
                __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDump", "buf path=%s", path);
                ++buf_dump_n;
              }
            }
          }
        }
      } else if (name == "glTexImage2D" || name == "glTexSubImage2D" ||
                 name == "glCompressedTexImage2D" || name == "glCompressedTexSubImage2D") {
        const uint32_t target = static_cast<uint32_t>(args[0]);
        const uint32_t tid = (target == 0xde1u && tr.active_unit < 16u) ? tr.tex[tr.active_unit] : 0;
        if (name == "glTexImage2D") {
          NESTVM_DEBUG_LOGI("NestVmGfxTex2",
              "Image id=%u level=%llu ifmt=%#llx %llux%llu fmt=%#llx type=%#llx data=%#llx",
              tid, (unsigned long long)args[1], (unsigned long long)args[2],
              (unsigned long long)args[3], (unsigned long long)args[4],
              (unsigned long long)args[6], (unsigned long long)args[7],
              (unsigned long long)args[8]);
          const uint64_t w = args[3], h = args[4], ptr = args[8];
          const uint64_t type = args[7];
          if (w >= 4 && h >= 4 && w <= 8192 && h <= 8192 && ptr != 0) {
            size_t bpp = 1;
            if (type == 0x1401u) {
              const uint64_t fmt = args[6];
              bpp = (fmt == 0x1908u) ? 4 : (fmt == 0x1907u) ? 3 : (fmt == 0x8227u) ? 2 : 1;
            } else if (type == 0x1405u || type == 0x1406u) {
              const uint64_t fmt = args[6];
              bpp = 4 * ((fmt == 0x1908u) ? 4 : (fmt == 0x1907u) ? 3 : (fmt == 0x8227u) ? 2 : 1);
            }
            const uint64_t bytes = w * h * bpp;
            if (bytes <= (16ull << 20) &&
                address_space_.IsReadable(static_cast<uintptr_t>(ptr), static_cast<size_t>(bytes))) {
              std::lock_guard<std::mutex> lk(dump_mu);
              if (tex_dump_n < 24) {
                char path[160];
                snprintf(path, sizeof(path), "/data/user/0/com.nestvm.host/files/gdt_%02d_id%u_%llux%llu_f%llx_t%llx.bin",
                    tex_dump_n, tid, (unsigned long long)w, (unsigned long long)h,
                    (unsigned long long)args[6], (unsigned long long)type);
                FILE *f = fopen(path, "wb");
                if (f) {
                  fwrite(reinterpret_cast<const void *>(static_cast<uintptr_t>(ptr)), 1, bytes, f);
                  fclose(f);
                  __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDump", "tex path=%s bytes=%llu", path, (unsigned long long)bytes);
                  ++tex_dump_n;
                }
              }
            }
          }
        } else if (name == "glTexSubImage2D") {
          const uint64_t sw = args[4], sh = args[5], sfmt = args[6], stype = args[7];
          const uint64_t sptr = args[8];
          uint64_t nz = 0, sum = 0;
          bool have = false;
          if (sptr != 0 && sw > 0 && sh > 0 && sw * sh <= (4ull << 20) && stype == 0x1401u) {
            const size_t sbpp = (sfmt == 0x1908u) ? 4 : (sfmt == 0x1907u) ? 3 :
                                (sfmt == 0x8227u) ? 2 : 1;
            const size_t sbytes = static_cast<size_t>(sw * sh * sbpp);
            if (address_space_.IsReadable(static_cast<uintptr_t>(sptr), sbytes)) {
              const uint8_t* sp = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(sptr));
              for (size_t i = 0; i < sbytes; ++i) {
                if (sp[i] != 0) ++nz;
                sum += sp[i];
              }
              have = true;
              static std::atomic<int> sub_dump_n{0};
              int dn = sub_dump_n.fetch_add(1);
              if (dn < 4) {
                char path[160];
                snprintf(path, sizeof(path),
                         "/data/user/0/com.nestvm.host/files/gdt_sub%02d_id%u_%llux%llu_f%llx.bin",
                         dn, tid, (unsigned long long)sw, (unsigned long long)sh,
                         (unsigned long long)sfmt);
                if (FILE* f = fopen(path, "wb")) {
                  fwrite(sp, 1, sbytes, f);
                  fclose(f);
                }
              }
            }
          }
          NESTVM_DEBUG_LOGI("NestVmGfxTex2",
              "SubImage id=%u level=%llu off=%llu,%llu %llux%llu fmt=%#llx type=%#llx data=%#llx nz=%llu sum=%llu checked=%d",
              tid, (unsigned long long)args[1], (unsigned long long)args[2],
              (unsigned long long)args[3], (unsigned long long)args[4],
              (unsigned long long)args[5], (unsigned long long)args[6],
              (unsigned long long)args[7], (unsigned long long)args[8],
              (unsigned long long)nz, (unsigned long long)sum, have ? 1 : 0);
        } else if (name == "glCompressedTexImage2D") {
          NESTVM_DEBUG_LOGI("NestVmGfxTex2",
              "CompImage id=%u level=%llu ifmt=%#llx %llux%llu size=%llu data=%#llx",
              tid, (unsigned long long)args[1], (unsigned long long)args[2],
              (unsigned long long)args[3], (unsigned long long)args[4],
              (unsigned long long)args[6], (unsigned long long)args[7]);
        } else {
          NESTVM_DEBUG_LOGI("NestVmGfxTex2",
              "CompSubImage id=%u level=%llu off=%llu,%llu %llux%llu fmt=%#llx size=%llu data=%#llx",
              tid, (unsigned long long)args[1], (unsigned long long)args[2],
              (unsigned long long)args[3], (unsigned long long)args[4],
              (unsigned long long)args[5], (unsigned long long)args[6],
              (unsigned long long)args[7], (unsigned long long)args[8]);
        }
      } else if (name == "glDrawElements" || name == "glDrawArrays") {
        if (draw_n++ < 8000) {
          if (name == "glDrawElements") {
            NESTVM_DEBUG_LOGI("NestVmGfxDraw2",
                "Elements prog=%u mode=%#llx count=%llu type=%#llx indices=%#llx ebo=%u",
                tr.prog, (unsigned long long)args[0], (unsigned long long)args[1],
                (unsigned long long)args[2], (unsigned long long)args[3], tr.elem_buf);
          } else {
            NESTVM_DEBUG_LOGI("NestVmGfxDraw2",
                "Arrays prog=%u mode=%#llx first=%llu count=%llu",
                tr.prog, (unsigned long long)args[0],
                (unsigned long long)args[1], (unsigned long long)args[2]);
          }
        }
      } else if (name == "glUniformMatrix4fv") {
        if (mat_n++ < 600) {
          const float *m = (args[3] != 0 &&
              address_space_.IsReadable(static_cast<uintptr_t>(args[3]), 64))
              ? reinterpret_cast<const float *>(static_cast<uintptr_t>(args[3])) : nullptr;
          NESTVM_DEBUG_LOGI("NestVmGfxMat4",
              "prog=%u loc=%lld cnt=%lld tr=%lld m=[%.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f]",
              tr.prog, (long long)args[0], (long long)args[1], (long long)args[2],
              m?m[0]:0.f, m?m[1]:0.f, m?m[2]:0.f, m?m[3]:0.f,
              m?m[4]:0.f, m?m[5]:0.f, m?m[6]:0.f, m?m[7]:0.f,
              m?m[8]:0.f, m?m[9]:0.f, m?m[10]:0.f, m?m[11]:0.f,
              m?m[12]:0.f, m?m[13]:0.f, m?m[14]:0.f, m?m[15]:0.f);
        }
      }
    }
    using GenericGraphicsFn = uint64_t (*)(
        uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
        uint64_t, uint64_t, uint64_t, uint64_t);
    bool skip_host_call = false;
    {
      char ns_prop[8] = {0};
      if (__system_property_get("debug.nestvm.nostencil", ns_prop) > 0 &&
          ns_prop[0] == '1') {
        if ((name == "glEnable" || name == "glDisable") &&
            static_cast<uint32_t>(args[0]) == 0x0B90u) {
          skip_host_call = true;
        }
      }
    }
    const bool trace_egl = name.rfind("egl", 0) == 0 &&
        (name == "eglGetDisplay" || name == "eglInitialize" ||
         name == "eglChooseConfig" || name == "eglCreateContext" ||
         name == "eglCreateWindowSurface" || name == "eglCreatePbufferSurface" ||
         name == "eglMakeCurrent" || name == "eglGetCurrentDisplay" ||
         name == "eglGetCurrentSurface" || name == "eglPresentationTimeANDROID");
    static std::atomic<int> egl_trace_n{0};
    if (trace_egl && egl_trace_n.fetch_add(1) < 120) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmGfxCall",
                          "%s a0=0x%llx a1=0x%llx a2=0x%llx a3=0x%llx",
                          name.c_str(), (unsigned long long)args[0],
                          (unsigned long long)args[1], (unsigned long long)args[2],
                          (unsigned long long)args[3]);
    }
    const uint64_t result = skip_host_call ? 0 : reinterpret_cast<GenericGraphicsFn>(host_fn)(
        args[0], args[1], args[2], args[3], args[4], args[5], args[6],
        args[7], args[8], args[9]);
    if (trace_egl && egl_trace_n.load() <= 120) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmGfxCall", "%s -> 0x%llx",
                          name.c_str(), (unsigned long long)result);
    }
    {
      char dbg_prop[8] = {0};
      if (__system_property_get("debug.nestvm.gfxdbg", dbg_prop) > 0 &&
          dbg_prop[0] == '1') {
        struct DbgAttrib { uint64_t ptr = 0; int size = 0; uint32_t type = 0; uint64_t stride = 0; };
        struct DbgMat { float m[16]; int tr; };
        struct DbgVec { float v[4]; };
        static thread_local DbgAttrib dbg_at[4];
        static thread_local std::unordered_map<uint64_t, std::string> dbg_loc_names;
        static thread_local std::unordered_map<uint64_t, DbgMat> dbg_mats;
        static thread_local std::unordered_map<uint64_t, DbgVec> dbg_vecs;
        static thread_local std::unordered_map<uint32_t, int> dbg_prog_draws;
        static thread_local uint32_t dbg_fbo = 0, dbg_vbo = 0, dbg_ibo = 0, dbg_vao = 0;
        static thread_local int32_t dbg_vp[4] = {0,0,0,0};
        static thread_local bool dbg_depth = false, dbg_blend = false, dbg_scissor = false, dbg_cull = false, dbg_depthmask = true;
        static thread_local uint32_t dbg_blendfunc = 0;
        static thread_local uint32_t dbg_enabled_attribs = 0;
        static thread_local uint32_t dbg_colormask = 0x01010101u;
        static thread_local int dbg_bufdump_n = 0;
        static thread_local bool dbg_stencil = false, dbg_rastdiscard = false;
        static thread_local uint32_t dbg_sfunc = 0x0207u, dbg_sref = 0, dbg_sop = 0;
        static thread_local int32_t dbg_sc[4] = {0,0,0,0};
        static thread_local uint32_t dbg_fbdumped_progs = 0;
        auto rdF = [this](uint64_t a, float *out) -> bool {
          uint32_t b = 0;
          if (!address_space_.ReadU32(a, &b)) return false;
          memcpy(out, &b, 4);
          return true;
        };
        if (name == "glTexImage2D" || name == "glCompressedTexImage2D" ||
            name == "glTexSubImage2D" || name == "glCompressedTexSubImage2D" ||
            name == "glBindTexture" || name == "glActiveTexture" ||
            name == "glTexParameteri" || name == "glTexParameterf") {
          static thread_local int tex_call_n = 0;
          if (tex_call_n++ < 4000) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmTexCall",
                "act=%u tex0=%u %s a0=%llu a1=%llu a2=%llu a3=%llu a4=%llu a5=%llu a6=%llu a7=%llu a8=%llu",
                tr.active_unit, tr.tex[tr.active_unit < 16u ? tr.active_unit : 0],
                name.c_str(),
                (unsigned long long)args[0], (unsigned long long)args[1],
                (unsigned long long)args[2], (unsigned long long)args[3],
                (unsigned long long)args[4], (unsigned long long)args[5],
                (unsigned long long)args[6], (unsigned long long)args[7],
                (unsigned long long)args[8]);
          }
        }
        if (name.rfind("glDraw", 0) == 0) {
          static thread_local int draw_call_n = 0;
          if (draw_call_n++ < 20000) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDrawCall",
                "prog=%u %s a0=%llu a1=%llu a2=%llu a3=%llu a4=%llu a5=%llu",
                tr.prog, name.c_str(), (unsigned long long)args[0],
                (unsigned long long)args[1], (unsigned long long)args[2],
                (unsigned long long)args[3], (unsigned long long)args[4],
                (unsigned long long)args[5]);
          }
        }
        if (name.find("Uniform") != std::string::npos) {
          static thread_local int uni_call_n = 0;
          if (uni_call_n++ < 20000) {
            if (name == "glUniform4fv" || name == "glUniform1fv") {
              const uint64_t vp = name == "glUniform4fv" ? args[2] : args[2];
              float v0 = 0, v1 = 0, v2 = 0, v3 = 0;
              rdF(vp, &v0); rdF(vp + 4, &v1); rdF(vp + 8, &v2); rdF(vp + 12, &v3);
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxUniCall",
                  "prog=%u %s loc=%lld cnt=%lld v=[%.4g %.4g %.4g %.4g]",
                  tr.prog, name.c_str(), (long long)args[0], (long long)args[1],
                  v0, v1, v2, v3);
            } else {
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxUniCall",
                  "prog=%u %s a0=%llu a1=%llu a2=%llu a3=%llu a4=%llu",
                  tr.prog, name.c_str(), (unsigned long long)args[0],
                  (unsigned long long)args[1], (unsigned long long)args[2],
                  (unsigned long long)args[3], (unsigned long long)args[4]);
            }
          }
        }
        if (name == "glClear" || name == "glClearStencil" || name == "glColorMask" ||
            name == "glStencilMask" || name == "glStencilMaskSeparate" ||
            name == "glStencilFunc" || name == "glStencilFuncSeparate" ||
            name == "glStencilOp" || name == "glStencilOpSeparate" ||
            name == "glDepthMask" || name == "glFramebufferRenderbuffer" ||
            name == "glFramebufferTexture2D" || name == "glCheckFramebufferStatus") {
          static thread_local int dbg_st_n = 0;
          if (dbg_st_n++ < 1500) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxSt",
                "#%d %s a0=%#llx a1=%#llx a2=%#llx a3=%#llx fbo=%u prog=%u res=%llu",
                dbg_st_n, name.c_str(),
                (unsigned long long)args[0], (unsigned long long)args[1],
                (unsigned long long)args[2], (unsigned long long)args[3],
                dbg_fbo, tr.prog, (unsigned long long)result);
          }
        }
        if (name == "glGetUniformLocation") {
          uint32_t prog = static_cast<uint32_t>(args[0]);
          char nm[96] = {0};
          for (int i = 0; i < 95; ++i) {
            uint8_t c = 0;
            if (!address_space_.ReadU8(args[1] + i, &c) || c == 0) break;
            nm[i] = static_cast<char>(c);
          }
          const int32_t loc = static_cast<int32_t>(result);
          if (loc >= 0) {
            const uint64_t key = (static_cast<uint64_t>(prog) << 32) | static_cast<uint32_t>(loc);
            dbg_loc_names[key] = nm;
            static thread_local int loc_log_n = 0;
            if (loc_log_n++ < 200) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgLoc",
                  "prog=%u loc=%d name=%s", prog, loc, nm);
            }
          }
        } else if (name == "glVertexAttribPointer" ||
            name == "glVertexAttribIPointer") {
          const uint32_t index = static_cast<uint32_t>(args[0]);
          if (index < 4) {
            dbg_at[index].ptr = args[5];
            dbg_at[index].size = static_cast<int>(args[1]);
            dbg_at[index].type = static_cast<uint32_t>(args[2]);
            dbg_at[index].stride = args[4];
          }
        } else if (name == "glUniformMatrix4fv") {
          const uint32_t prog = tr.prog;
          const int32_t loc = static_cast<int32_t>(args[0]);
          DbgMat dm{}; dm.tr = static_cast<int>(args[2]);
          for (int i = 0; i < 16; ++i) rdF(args[3] + 4ull * i, &dm.m[i]);
          dbg_mats[(static_cast<uint64_t>(prog) << 32) | static_cast<uint32_t>(loc)] = dm;
        } else if (name == "glUniform4fv") {
          const uint32_t prog = tr.prog;
          const int32_t loc = static_cast<int32_t>(args[0]);
          DbgVec dv{};
          for (int i = 0; i < 4; ++i) rdF(args[2] + 4ull * i, &dv.v[i]);
          dbg_vecs[(static_cast<uint64_t>(prog) << 32) | static_cast<uint32_t>(loc)] = dv;
        } else if (name == "glProgramUniform4fv") {
          const uint32_t prog = static_cast<uint32_t>(args[0]);
          const int32_t loc = static_cast<int32_t>(args[1]);
          DbgVec dv{};
          for (int i = 0; i < 4; ++i) rdF(args[3] + 4ull * i, &dv.v[i]);
          dbg_vecs[(static_cast<uint64_t>(prog) << 32) | static_cast<uint32_t>(loc)] = dv;
          static thread_local int pu4fv_log_n = 0;
          if (pu4fv_log_n++ < 200) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgUni",
                "glProgramUniform4fv prog=%u loc=%d v=[%.4g %.4g %.4g %.4g]",
                prog, loc, dv.v[0], dv.v[1], dv.v[2], dv.v[3]);
          }
        } else if (name == "glProgramUniformMatrix4fv") {
          const uint32_t prog = static_cast<uint32_t>(args[0]);
          const int32_t loc = static_cast<int32_t>(args[1]);
          DbgMat dm{}; dm.tr = static_cast<int>(args[3]);
          for (int i = 0; i < 16; ++i) rdF(args[4] + 4ull * i, &dm.m[i]);
          dbg_mats[(static_cast<uint64_t>(prog) << 32) | static_cast<uint32_t>(loc)] = dm;
        } else if (name == "glBindFramebuffer") {
          dbg_fbo = static_cast<uint32_t>(args[1]);
        } else if (name == "glViewport") {
          dbg_vp[0] = static_cast<int32_t>(args[0]); dbg_vp[1] = static_cast<int32_t>(args[1]);
          dbg_vp[2] = static_cast<int32_t>(args[2]); dbg_vp[3] = static_cast<int32_t>(args[3]);
        } else if (name == "glBindBuffer") {
          const uint32_t target = static_cast<uint32_t>(args[0]);
          if (target == 0x8892u) dbg_vbo = static_cast<uint32_t>(args[1]);
          if (target == 0x8893u) dbg_ibo = static_cast<uint32_t>(args[1]);
        } else if (name == "glBindVertexArray") {
          dbg_vao = static_cast<uint32_t>(args[0]);
        } else if (name == "glEnable" || name == "glDisable") {
          if (static_cast<uint32_t>(args[0]) == 0x0B71u) dbg_depth = name == "glEnable";
          if (static_cast<uint32_t>(args[0]) == 0x0BE2u) dbg_blend = name == "glEnable";
          if (static_cast<uint32_t>(args[0]) == 0x0C11u) dbg_scissor = name == "glEnable";
          if (static_cast<uint32_t>(args[0]) == 0x0B44u) dbg_cull = name == "glEnable";
          if (static_cast<uint32_t>(args[0]) == 0x0B90u) dbg_stencil = name == "glEnable";
          if (static_cast<uint32_t>(args[0]) == 0x8C89u) dbg_rastdiscard = name == "glEnable";
        } else if (name == "glScissor") {
          dbg_sc[0] = static_cast<int32_t>(args[0]); dbg_sc[1] = static_cast<int32_t>(args[1]);
          dbg_sc[2] = static_cast<int32_t>(args[2]); dbg_sc[3] = static_cast<int32_t>(args[3]);
        } else if (name == "glStencilFunc" || name == "glStencilFuncSeparate") {
          if (name == "glStencilFunc") {
            dbg_sfunc = args[0]; dbg_sref = args[1];
          } else {
            dbg_sfunc = args[1]; dbg_sref = args[2];
          }
        } else if (name == "glStencilOp" || name == "glStencilOpSeparate") {
          dbg_sop = args[name == "glStencilOp" ? 0 : 1];
        } else if (name == "glDepthMask") {
          dbg_depthmask = args[0] != 0;
        } else if (name == "glBlendFunc") {
          dbg_blendfunc = (args[0] & 0xffffu) | ((args[1] & 0xffffu) << 16);
        } else if (name == "glBufferData" || name == "glBufferSubData" ||
                   name == "glMapBufferRange" || name == "glUnmapBuffer") {
          if (name == "glBufferSubData" &&
              (static_cast<uint32_t>(args[0]) == 0x8892u || static_cast<uint32_t>(args[0]) == 0x8893u) &&
              args[2] >= 512 && dbg_bufdump_n < 48) {
            const uint32_t tgt = static_cast<uint32_t>(args[0]);
            const uint32_t bnd = tgt == 0x8892u ? ThreadGfxFlow().array_buf : ThreadGfxFlow().elem_buf;
            char path[160];
            snprintf(path, sizeof(path), "/data/data/com.bench.vmhost/files/%s_%u_%llu_%llu.bin",
                tgt == 0x8892u ? "vbo" : "ibo", bnd,
                (unsigned long long)args[1], (unsigned long long)args[2]);
            if (FILE *f = fopen(path, "wb")) {
              fwrite(reinterpret_cast<const void *>(static_cast<uintptr_t>(args[3])), 1, args[2], f);
              fclose(f);
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgVbo",
                  "path=%s tgt=%#x buf=%u off=%llu size=%llu", path, tgt, bnd,
                  (unsigned long long)args[1], (unsigned long long)args[2]);
            }
            ++dbg_bufdump_n;
          }
          if (name == "glBufferData" && static_cast<uint32_t>(args[0]) == 0x8892u &&
              args[1] >= 16384 && dbg_bufdump_n < 3 && args[2] != 0) {
            char path[160];
            snprintf(path, sizeof(path), "/data/data/com.bench.vmhost/files/vbo_%d_%llu.bin", dbg_bufdump_n, (unsigned long long)args[1]);
            if (FILE *f = fopen(path, "wb")) {
              fwrite(reinterpret_cast<const void *>(static_cast<uintptr_t>(args[2])), 1, args[1], f);
              fclose(f);
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgVbo", "path=%s buf=%u size=%llu", path, dbg_vbo, (unsigned long long)args[1]);
            }
            ++dbg_bufdump_n;
          }
          static thread_local int buf_log_n = 0;
          if (buf_log_n++ < 120) {
            if (name == "glBufferData") {
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgBuf",
                  "glBufferData target=%#x size=%llu ptr=%#llx usage=%#x", static_cast<unsigned>(args[0]),
                  (unsigned long long)args[1], (unsigned long long)args[2], static_cast<unsigned>(args[3]));
            } else if (name == "glBufferSubData") {
              float f[4] = {0,0,0,0};
              for (int i = 0; i < 4; ++i) rdF(args[3] + 4ull * i, &f[i]);
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgBuf",
                  "glBufferSubData target=%#x off=%llu size=%llu ptr=%#llx f0=[%.3f %.3f %.3f %.3f]",
                  static_cast<unsigned>(args[0]), (unsigned long long)args[1],
                  (unsigned long long)args[2], (unsigned long long)args[3], f[0], f[1], f[2], f[3]);
            } else if (name == "glMapBufferRange") {
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgBuf",
                  "glMapBufferRange target=%#x off=%llu len=%llu access=%#x ret=%#llx",
                  static_cast<unsigned>(args[0]), (unsigned long long)args[1],
                  (unsigned long long)args[2], static_cast<unsigned>(args[3]), (unsigned long long)result);
            } else {
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgBuf",
                  "glUnmapBuffer target=%#x", static_cast<unsigned>(args[0]));
            }
          }
        } else if (name == "glEnableVertexAttribArray" || name == "glDisableVertexAttribArray") {
          const uint32_t idx = static_cast<uint32_t>(args[0]);
          if (idx < 32) {
            if (name == "glEnableVertexAttribArray") dbg_enabled_attribs |= (1u << idx);
            else dbg_enabled_attribs &= ~(1u << idx);
          }
        } else if (name == "glColorMask") {
          dbg_colormask = ((args[0] & 1u)) | ((args[1] & 1u) << 8) | ((args[2] & 1u) << 16) | ((args[3] & 1u) << 24);
        } else if (name == "glBlendFuncSeparate") {
          dbg_blendfunc = (args[0] & 0xffffu) | ((args[1] & 0xffffu) << 16);
        } else if (name == "glDrawElements" || name == "glDrawArrays") {
          const uint32_t draw_first = name == "glDrawArrays" ? static_cast<uint32_t>(args[1]) : 0u;
          const uint32_t count = name == "glDrawArrays" ? static_cast<uint32_t>(args[2]) : static_cast<uint32_t>(args[1]);
          if (tr.prog != 0) {
            int &pd = dbg_prog_draws[tr.prog];
            const bool first_dbg_draw = pd == 0;
            const int pd_cur = pd++;
            if (pd_cur < 1500) {
              if (first_dbg_draw) {
                using GetProgIvFn = void (*)(uint32_t, int32_t, int32_t *);
                using GetActiveUniFn = void (*)(uint32_t, uint32_t, int32_t, int32_t *,
                                                int32_t *, uint32_t *, char *);
                using GetUniLocFn = int32_t (*)(uint32_t, const char *);
                using GetUniFvFn = void (*)(uint32_t, int32_t, float *);
                auto pGetProgIv = reinterpret_cast<GetProgIvFn>(
                    ResolveHostGraphicsSymbol("glGetProgramiv"));
                auto pGetActiveUni = reinterpret_cast<GetActiveUniFn>(
                    ResolveHostGraphicsSymbol("glGetActiveUniform"));
                auto pGetUniLoc = reinterpret_cast<GetUniLocFn>(
                    ResolveHostGraphicsSymbol("glGetUniformLocation"));
                auto pGetUniFv = reinterpret_cast<GetUniFvFn>(
                    ResolveHostGraphicsSymbol("glGetUniformfv"));
                if (pGetProgIv && pGetActiveUni && pGetUniLoc && pGetUniFv) {
                  int32_t nact = 0, maxlen = 0;
                  pGetProgIv(tr.prog, 0x8B86, &nact);
                  pGetProgIv(tr.prog, 0x8B87, &maxlen);
                  if (maxlen < 1) maxlen = 1;
                  if (maxlen > 128) maxlen = 128;
                  char ubuf[128];
                  for (int32_t ui = 0; ui < nact && ui < 32; ++ui) {
                    int32_t usize = 0, ulen = 0;
                    uint32_t utype = 0;
                    ubuf[0] = 0;
                    pGetActiveUni(tr.prog, static_cast<uint32_t>(ui), maxlen,
                                  &ulen, &usize, &utype, ubuf);
                    ubuf[maxlen - 1] = 0;
                    const int32_t uloc = pGetUniLoc(tr.prog, ubuf);
                    float uv[16] = {0};
                    pGetUniFv(tr.prog, uloc, uv);
                    __android_log_print(ANDROID_LOG_INFO, "NestVmGfxHostUni",
                        "prog=%u idx=%d loc=%d type=%#x size=%d name=%s v=[%.5g %.5g %.5g %.5g %.5g %.5g %.5g %.5g]",
                        tr.prog, ui, uloc, utype, usize, ubuf,
                        uv[0], uv[1], uv[2], uv[3], uv[4], uv[5], uv[6], uv[7]);
                  }
                }
              }
              if (first_dbg_draw) {
                using GetBufParamFn = void (*)(uint32_t, uint32_t, int32_t *);
                using MapRangeFn = void *(*)(uint32_t, int64_t, int64_t, uint32_t);
                using UnmapFn = bool (*)(uint32_t);
                using GetIvFn2 = void (*)(uint32_t, int32_t *);
                auto pGetBufParam = reinterpret_cast<GetBufParamFn>(
                    ResolveHostGraphicsSymbol("glGetBufferParameteriv"));
                auto pMapRange = reinterpret_cast<MapRangeFn>(
                    ResolveHostGraphicsSymbol("glMapBufferRange"));
                auto pUnmap = reinterpret_cast<UnmapFn>(
                    ResolveHostGraphicsSymbol("glUnmapBuffer"));
                auto pGetIv2 = reinterpret_cast<GetIvFn2>(
                    ResolveHostGraphicsSymbol("glGetIntegerv"));
                auto pBindBuf = reinterpret_cast<void (*)(uint32_t, uint32_t)>(
                    ResolveHostGraphicsSymbol("glBindBuffer"));
                if (pGetBufParam && pMapRange && pUnmap && pGetIv2 && pBindBuf) {
                  int32_t prev_vbo = 0, prev_ibo = 0;
                  pGetIv2(0x8892, &prev_vbo);
                  pGetIv2(0x8893, &prev_ibo);
                  const uint32_t vb = ThreadGfxFlow().array_buf;
                  const uint32_t ib = ThreadGfxFlow().elem_buf;
                  int32_t vsz = 0, isz = 0;
                  if (vb != 0) {
                    pBindBuf(0x8892, vb);
                    pGetBufParam(0x8892, 0x8764, &vsz);
                    if (vsz >= 36 && vsz <= (4 << 20)) {
                      const void *mp = pMapRange(0x8892, 0, 4 * 36, 1);
                      if (mp) {
                        const float *f = static_cast<const float *>(mp);
                        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxVboInfo",
                            "prog=%u vbo=%u vsz=%d V0=[%.4g %.4g %.4g | n %.4g %.4g %.4g | t %.4g %.4g | d %.4g] V1=[%.4g %.4g %.4g | n %.4g %.4g %.4g | t %.4g %.4g | d %.4g] V2=[%.4g %.4g %.4g | n %.4g %.4g %.4g | t %.4g %.4g | d %.4g]",
                            tr.prog, vb, vsz,
                            f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8],
                            f[9], f[10], f[11], f[12], f[13], f[14], f[15], f[16], f[17],
                            f[18], f[19], f[20], f[21], f[22], f[23], f[24], f[25], f[26]);
                        pUnmap(0x8892);
                      }
                    }
                  }
                  if (ib != 0) {
                    pBindBuf(0x8893, ib);
                    pGetBufParam(0x8893, 0x8764, &isz);
                    if (isz >= 12 && isz <= (4 << 20)) {
                      const void *mpi = pMapRange(0x8893, 0, 12, 1);
                      if (mpi) {
                        const uint16_t *ix = static_cast<const uint16_t *>(mpi);
                        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxIboInfo",
                            "prog=%u ibo=%u isz=%d I=[%u %u %u %u %u %u]",
                            tr.prog, ib, isz, ix[0], ix[1], ix[2], ix[3], ix[4], ix[5]);
                        pUnmap(0x8893);
                      }
                    }
                  }
                  pBindBuf(0x8892, static_cast<uint32_t>(prev_vbo));
                  pBindBuf(0x8893, static_cast<uint32_t>(prev_ibo));
                }
              }
              if (first_dbg_draw && tr.tex[0] != 0) {
                using GenFboFn = void (*)(int32_t, uint32_t *);
                using BindFboFn = void (*)(uint32_t, uint32_t);
                using FboTexFn = void (*)(uint32_t, uint32_t, uint32_t, uint32_t, int32_t);
                using CheckFboFn = uint32_t (*)(uint32_t);
                using DelFboFn = void (*)(int32_t, const uint32_t *);
                using ReadPixFn = void (*)(int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, void *);
                using GetIvFn = void (*)(uint32_t, int32_t *);
                using GetTexLvlFn = void (*)(uint32_t, int32_t, uint32_t, int32_t *);
                using GetErrFn = uint32_t (*)();
                auto pGenFbo = reinterpret_cast<GenFboFn>(ResolveHostGraphicsSymbol("glGenFramebuffers"));
                auto pBindFbo = reinterpret_cast<BindFboFn>(ResolveHostGraphicsSymbol("glBindFramebuffer"));
                auto pFboTex = reinterpret_cast<FboTexFn>(ResolveHostGraphicsSymbol("glFramebufferTexture2D"));
                auto pCheckFbo = reinterpret_cast<CheckFboFn>(ResolveHostGraphicsSymbol("glCheckFramebufferStatus"));
                auto pDelFbo = reinterpret_cast<DelFboFn>(ResolveHostGraphicsSymbol("glDeleteFramebuffers"));
                auto pReadPix = reinterpret_cast<ReadPixFn>(ResolveHostGraphicsSymbol("glReadPixels"));
                auto pGetIv = reinterpret_cast<GetIvFn>(ResolveHostGraphicsSymbol("glGetIntegerv"));
                auto pGetTexLvl = reinterpret_cast<GetTexLvlFn>(ResolveHostGraphicsSymbol("glGetTexLevelParameteriv"));
                auto pGetErr = reinterpret_cast<GetErrFn>(ResolveHostGraphicsSymbol("glGetError"));
                if (pGenFbo && pBindFbo && pFboTex && pCheckFbo && pDelFbo &&
                    pReadPix && pGetIv && pGetTexLvl) {
                  static thread_local uint32_t tex_info_seen = 0;
                  const uint32_t tid_now = tr.tex[0];
                  int32_t bound_tid = 0, prev_fbo = 0;
                  pGetIv(0x8069, &bound_tid);
                  pGetIv(0x8CA6, &prev_fbo);
                  if (pGetErr) pGetErr();
                  uint32_t gfbo = 0;
                  pGenFbo(1, &gfbo);
                  pBindFbo(0x8D40, gfbo);
                  pFboTex(0x8D40, 0x8CE0, 0xDE1, tid_now, 0);
                  const uint32_t fst = pCheckFbo(0x8D40);
                  int32_t tw = 0, th = 0, tfmt = 0;
                  pGetTexLvl(0xDE1, 0, 0x1000, &tw);
                  pGetTexLvl(0xDE1, 0, 0x1001, &th);
                  pGetTexLvl(0xDE1, 0, 0x1003, &tfmt);
                  uint8_t px[4 * 4 * 4] = {0};
                  int32_t a_zero = -1, a_pos = -1, a_max = -1, a_center = -1;
                  uint32_t center_rgba = 0;
                  if (fst == 0x8CD5u) {
                    pReadPix(0, 0, 4, 4, 0x1908, 0x1401, px);
                    if (tw > 0 && th > 0 && static_cast<int64_t>(tw) * th <= 65536) {
                      static thread_local std::vector<uint8_t> tbuf;
                      tbuf.assign(static_cast<size_t>(tw) * th * 4, 0);
                      pReadPix(0, 0, tw, th, 0x1908, 0x1401, tbuf.data());
                      int zero = 0, pos = 0, mx = 0;
                      for (int i = 0; i < tw * th; ++i) {
                        const int a = tbuf[static_cast<size_t>(i) * 4 + 3];
                        if (a == 0) ++zero; else ++pos;
                        if (a > mx) mx = a;
                      }
                      a_zero = zero; a_pos = pos; a_max = mx;
                      const int ci = (th / 2) * tw + tw / 2;
                      a_center = tbuf[static_cast<size_t>(ci) * 4 + 3];
                      center_rgba = (tbuf[static_cast<size_t>(ci)*4]) |
                          (tbuf[static_cast<size_t>(ci)*4+1] << 8) |
                          (tbuf[static_cast<size_t>(ci)*4+2] << 16) |
                          (tbuf[static_cast<size_t>(ci)*4+3] << 24);
                      char tpath[160];
                      snprintf(tpath, sizeof(tpath),
                               "/data/user/0/com.bench.vmhost/files/tex_%u_%dx%d.rgba",
                               tid_now, tw, th);
                      if (FILE *tf = fopen(tpath, "wb")) {
                        fwrite(tbuf.data(), 1, tbuf.size(), tf);
                        fclose(tf);
                        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxTexDump",
                            "path=%s bytes=%zu", tpath, tbuf.size());
                      }
                      const int sx1 = tw / 4, sx2 = tw / 8, sx3 = (3 * tw) / 8;
                      const int sy = th / 2;
                      const uint8_t *p1 = &tbuf[(static_cast<size_t>(sy) * tw + sx1) * 4];
                      const uint8_t *p2 = &tbuf[(static_cast<size_t>(sy) * tw + sx2) * 4];
                      const uint8_t *p3 = &tbuf[(static_cast<size_t>(sy) * tw + sx3) * 4];
                      __android_log_print(ANDROID_LOG_INFO, "NestVmGfxTexRow",
                          "tid=%u y=%d x%d=[%u,%u,%u,%u] x%d=[%u,%u,%u,%u] x%d=[%u,%u,%u,%u]",
                          tid_now, sy, sx1, p1[0], p1[1], p1[2], p1[3],
                          sx2, p2[0], p2[1], p2[2], p2[3],
                          sx3, p3[0], p3[1], p3[2], p3[3]);
                    }
                  }
                  const uint32_t gerr = pGetErr ? pGetErr() : 0;
                  pBindFbo(0x8D40, static_cast<uint32_t>(prev_fbo));
                  pDelFbo(1, &gfbo);
                  if (tid_now != tex_info_seen) {
                    tex_info_seen = tid_now;
                    __android_log_print(ANDROID_LOG_INFO, "NestVmGfxTexInfo",
                        "prog=%u tid=%u bound=%d wh=%dx%d fmt=%#x fst=%#x err=%#x a0=%d apos=%d amax=%d acenter=%d center=%#x px0=[%u,%u,%u,%u] px5=[%u,%u,%u,%u]",
                        tr.prog, tid_now, bound_tid, tw, th, tfmt, fst, gerr,
                        a_zero, a_pos, a_max, a_center, center_rgba,
                        px[0], px[1], px[2], px[3], px[20], px[21], px[22], px[23]);
                  }
                }
              }
              auto lookup_name = [&](int32_t loc) -> const char * {
                auto it = dbg_loc_names.find((static_cast<uint64_t>(tr.prog) << 32) | static_cast<uint32_t>(loc));
                return it == dbg_loc_names.end() ? "?" : it->second.c_str();
              };
              if (pd_cur < 20) for (const auto &kv : dbg_mats) {
                if (static_cast<uint32_t>(kv.first >> 32) != tr.prog) continue;
                const int32_t loc = static_cast<int32_t>(static_cast<uint32_t>(kv.first & 0xffffffffu));
                __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgMat",
                    "prog=%u loc=%d tr=%d name=%s m=[%.4g %.4g %.4g %.4g | %.4g %.4g %.4g %.4g | %.4g %.4g %.4g %.4g | %.4g %.4g %.4g %.4g]",
                    tr.prog, loc, kv.second.tr, lookup_name(loc),
                    kv.second.m[0], kv.second.m[1], kv.second.m[2], kv.second.m[3],
                    kv.second.m[4], kv.second.m[5], kv.second.m[6], kv.second.m[7],
                    kv.second.m[8], kv.second.m[9], kv.second.m[10], kv.second.m[11],
                    kv.second.m[12], kv.second.m[13], kv.second.m[14], kv.second.m[15]);
              }
              if (pd_cur < 20) for (const auto &kv : dbg_vecs) {
                if (static_cast<uint32_t>(kv.first >> 32) != tr.prog) continue;
                const int32_t loc = static_cast<int32_t>(static_cast<uint32_t>(kv.first & 0xffffffffu));
                __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgVec",
                    "prog=%u loc=%d name=%s v=[%.4g %.4g %.4g %.4g]",
                    tr.prog, loc, lookup_name(loc),
                    kv.second.v[0], kv.second.v[1], kv.second.v[2], kv.second.v[3]);
              }
              const DbgAttrib a0 = dbg_at[0];
              for (int s = 0; s < 8; ++s) {
                uint64_t vi = draw_first + s;
                if (name == "glDrawElements") {
                  uint16_t idx = 0;
                  if (static_cast<uint32_t>(args[2]) == 0x1403u) {
                    if (!address_space_.ReadU16(args[3] + 2ull * s, &idx)) break;
                    vi = idx;
                  } else break;
                }
                if (vi >= count) break;
                const uint64_t addr = a0.ptr + vi * (a0.stride ? a0.stride : 12);
                float x = 0, y = 0, z = 0;
                rdF(addr, &x); rdF(addr + 4, &y); rdF(addr + 8, &z);
                __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgV",
                    "prog=%u %s i=%d vi=%llu p=[%.3f %.3f %.3f]",
                    tr.prog, name.c_str(), s, (unsigned long long)vi, x, y, z);
              }
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbg",
                  "%s prog=%u cnt=%u type=%#x a0=%#llx sz=%d st=%llu fbo=%u vp=%d,%d,%d,%d vbo=%u ibo=%u vao=%u depth=%d dmask=%d blend=%d bf=%#x scissor=%d sc=%d,%d,%d,%d cull=%d stencil=%d sfunc=%#x sref=%u sop=%#x rast=%d flowvbo=%u flowibo=%u tex0=%u act=%u",
                  name.c_str(), tr.prog, count, static_cast<unsigned>(args[2]),
                  (unsigned long long)a0.ptr, a0.size,
                  (unsigned long long)a0.stride, dbg_fbo,
                  dbg_vp[0], dbg_vp[1], dbg_vp[2], dbg_vp[3], dbg_vbo, dbg_ibo, dbg_vao,
                  dbg_depth ? 1 : 0, dbg_depthmask ? 1 : 0, dbg_blend ? 1 : 0, dbg_blendfunc,
                  dbg_scissor ? 1 : 0, dbg_sc[0], dbg_sc[1], dbg_sc[2], dbg_sc[3],
                  dbg_cull ? 1 : 0, dbg_stencil ? 1 : 0, dbg_sfunc, dbg_sref, dbg_sop,
                  dbg_rastdiscard ? 1 : 0,
                  ThreadGfxFlow().array_buf, ThreadGfxFlow().elem_buf,
                  ThreadGfxFlow().tex[0], ThreadGfxFlow().active_unit);
              __android_log_print(ANDROID_LOG_INFO, "NestVmGfxDbgAtt",
                  "prog=%u en=%#x a0=%#llx/%d/%#x/%llu a1=%#llx/%d/%#x/%llu a2=%#llx/%d/%#x/%llu a3=%#llx/%d/%#x/%llu cm=%#x",
                  tr.prog, dbg_enabled_attribs,
                  (unsigned long long)dbg_at[0].ptr, dbg_at[0].size, dbg_at[0].type, (unsigned long long)dbg_at[0].stride,
                  (unsigned long long)dbg_at[1].ptr, dbg_at[1].size, dbg_at[1].type, (unsigned long long)dbg_at[1].stride,
                  (unsigned long long)dbg_at[2].ptr, dbg_at[2].size, dbg_at[2].type, (unsigned long long)dbg_at[2].stride,
                  (unsigned long long)dbg_at[3].ptr, dbg_at[3].size, dbg_at[3].type, (unsigned long long)dbg_at[3].stride,
                  dbg_colormask);
              {
                auto gg = reinterpret_cast<void (*)(uint32_t, int *)>(ResolveHostGraphicsSymbol("glGetIntegerv"));
                auto gchk2 = reinterpret_cast<uint32_t (*)(uint32_t)>(ResolveHostGraphicsSymbol("glCheckFramebufferStatus"));
                if (gg && pd <= 2) {
                  int st = 0, sf = 0, sr = 0, sm = 0, sw = 0, bf = 0, br = 0, bm = 0, bw = 0, cm[4] = {0,0,0,0}, dtest = 0, dw = 0;
                  gg(0x0B90, &st);
                  gg(0x0B92, &sf); gg(0x0B97, &sr); gg(0x0B93, &sm); gg(0x0B98, &sw);
                  gg(0x8800, &bf); gg(0x8CA3, &br); gg(0x8CA4, &bm); gg(0x8CA5, &bw);
                  gg(0x0C23, cm); gg(0x0B71, &dtest); gg(0x0B72, &dw);
                  int csize = -1, dsize = -1, ssize = -1;
                  auto ggfa = reinterpret_cast<void (*)(uint32_t, uint32_t, uint32_t, int *)>(ResolveHostGraphicsSymbol("glGetFramebufferAttachmentParameteriv"));
                  if (ggfa) {
                    ggfa(0x8D40, 0x8CE0, 0x8214, &csize);
                    ggfa(0x8D40, 0x8D00, 0x8216, &dsize);
                    ggfa(0x8D40, 0x8D20, 0x8217, &ssize);
                  }
                  const uint32_t fstat = gchk2 ? gchk2(0x8D40) : 0;
                  __android_log_print(ANDROID_LOG_INFO, "NestVmGfxState",
                      "prog=%u cnt=%u fbo=%u fstat=%#x stencilTest=%d F(func=%#x ref=%d mask=%#x wm=%#x) B(func=%#x ref=%d mask=%#x wm=%#x) cm=%d%d%d%d depthTest=%d dw=%d csz=%d dsz=%d ssz=%d",
                      tr.prog, count, dbg_fbo, fstat, st, sf, sr, sm, sw, bf, br, bm, bw,
                      cm[0], cm[1], cm[2], cm[3], dtest, dw, csize, dsize, ssize);
                }
              }
              char fdp[8] = {0};
              if (__system_property_get("debug.nestvm.fbdump", fdp) > 0 && fdp[0] == '1' &&
                  (tr.prog == 33 || count >= 4000) && dbg_fbdumped_progs < 4) {
                ++dbg_fbdumped_progs;
                auto gfin = reinterpret_cast<void (*)()>(ResolveHostGraphicsSymbol("glFinish"));
                auto gchk = reinterpret_cast<uint32_t (*)(uint32_t)>(ResolveHostGraphicsSymbol("glCheckFramebufferStatus"));
                auto grp = reinterpret_cast<void (*)(int, int, int, int, uint32_t, uint32_t, void *)>(ResolveHostGraphicsSymbol("glReadPixels"));
                auto gerr = reinterpret_cast<uint32_t (*)()>(ResolveHostGraphicsSymbol("glGetError"));
                static uint8_t *pbuf = nullptr;
                if (!pbuf) pbuf = static_cast<uint8_t *>(calloc(1080ull * 2337ull, 4));
                if (grp && pbuf) {
                  if (gfin) gfin();
                  const uint32_t st = gchk ? gchk(0x8D40) : 0;
                  memset(pbuf, 0, 1080ull * 2337ull * 4ull);
                  grp(0, 0, 1080, 2337, 0x1908, 0x1401, pbuf);
                  const uint32_t e = gerr ? gerr() : 0;
                  uint64_t nonbg = 0, colored = 0;
                  int bx0=1080,by0=2337,bx1=-1,by1=-1;
                  const uint8_t *bgpx = pbuf;
                  const int bgr = bgpx[0], bgg = bgpx[1], bgb = bgpx[2];
                  for (int y = 0; y < 2337; y += 3) {
                    for (int x = 0; x < 1080; x += 3) {
                      const uint8_t *px = pbuf + (static_cast<size_t>(y) * 1080 + x) * 4;
                      const int dr = abs(px[0]-bgr), dg = abs(px[1]-bgg), db = abs(px[2]-bgb);
                      if (dr > 3 || dg > 3 || db > 3) {
                        ++nonbg;
                        if (x < bx0) bx0 = x; if (x > bx1) bx1 = x;
                        if (y < by0) by0 = y; if (y > by1) by1 = y;
                      }
                      if (abs(px[0]-px[1]) > 10 || abs(px[1]-px[2]) > 10) ++colored;
                    }
                  }
                  __android_log_print(ANDROID_LOG_INFO, "NestVmFbDump",
                      "pdraw prog=%u cnt=%u fbo=%u st=%#x err=%#x bg=%d,%d,%d nonbg=%llu colored=%llu bbox=%d,%d-%d,%d",
                      tr.prog, count, dbg_fbo, st, e, bgr, bgg, bgb,
                      (unsigned long long)nonbg, (unsigned long long)colored,
                      bx0,by0,bx1,by1);
                  char rawp[128]; snprintf(rawp, sizeof(rawp), "/data/data/com.bench.vmhost/files/fbdp_%u_%u.raw", tr.prog, count);
                  if (FILE *rf = fopen(rawp, "wb")) { fwrite(pbuf, 1, 1080ull * 2337ull * 4ull, rf); fclose(rf); }
                }
              }
              if (__system_property_get("debug.nestvm.fbdump", fdp) > 0 && fdp[0] == '1') {
                static thread_local int draw_dump_n = 0;
                if (draw_dump_n < 4) {
                  auto gfin = reinterpret_cast<void (*)()>(ResolveHostGraphicsSymbol("glFinish"));
                  auto gchk = reinterpret_cast<uint32_t (*)(uint32_t)>(ResolveHostGraphicsSymbol("glCheckFramebufferStatus"));
                  auto grp = reinterpret_cast<void (*)(int, int, int, int, uint32_t, uint32_t, void *)>(ResolveHostGraphicsSymbol("glReadPixels"));
                  auto gerr = reinterpret_cast<uint32_t (*)()>(ResolveHostGraphicsSymbol("glGetError"));
                  static uint8_t *dbuf = nullptr;
                  if (!dbuf) dbuf = static_cast<uint8_t *>(calloc(1080ull * 2337ull, 4));
                  if (grp && dbuf) {
                    if (gfin) gfin();
                    const uint32_t st = gchk ? gchk(0x8D40) : 0;
                    memset(dbuf, 0, 1080ull * 2337ull * 4ull);
                    grp(0, 0, 1080, 2337, 0x1908, 0x1401, dbuf);
                    const uint32_t e = gerr ? gerr() : 0;
                    uint64_t sum[3] = {0,0,0}, nonbg = 0, black = 0;
                    int minr=255,maxr=0,ming=255,maxg=0,minb=255,maxb=0;
                    int bx0=1080,by0=2337,bx1=-1,by1=-1;
                    for (int y = 0; y < 2337; y += 7) {
                      for (int x = 0; x < 1080; x += 7) {
                        const uint8_t *px = dbuf + (static_cast<size_t>(y) * 1080 + x) * 4;
                        sum[0]+=px[0]; sum[1]+=px[1]; sum[2]+=px[2];
                        if(px[0]<minr)minr=px[0]; if(px[0]>maxr)maxr=px[0];
                        if(px[1]<ming)ming=px[1]; if(px[1]>maxg)maxg=px[1];
                        if(px[2]<minb)minb=px[2]; if(px[2]>maxb)maxb=px[2];
                        if(abs(px[0]-215)>4||abs(px[1]-214)>4||abs(px[2]-199)>4)++nonbg;
                        if(px[0]<100&&px[1]<100&&px[2]<100){++black; if(x<bx0)bx0=x; if(x>bx1)bx1=x; if(y<by0)by0=y; if(y>by1)by1=y;}
                      }
                    }
                    __android_log_print(ANDROID_LOG_INFO, "NestVmFbDump",
                        "draw prog=%u cnt=%u fbo=%u status=%#x err=%#x avg=%.1f,%.1f,%.1f rng=%d-%d/%d-%d/%d-%d nonbg=%llu black=%llu bbox=%d,%d-%d,%d",
                        tr.prog, count, dbg_fbo, st, e,
                        double(sum[0])/51770, double(sum[1])/51770, double(sum[2])/51770,
                        minr,maxr,ming,maxg,minb,maxb,
                        (unsigned long long)nonbg, (unsigned long long)black,
                        bx0,by0,bx1,by1);
                    char rawp[128]; snprintf(rawp, sizeof(rawp), "/data/data/com.bench.vmhost/files/fbd_draw_%d.raw", draw_dump_n);
                    if (FILE *rf = fopen(rawp, "wb")) { fwrite(dbuf, 1, 1080ull * 2337ull * 4ull, rf); fclose(rf); }
                  }
                  ++draw_dump_n;
                }
              }
            }
          }
        }
      }
    }
    {
      char trace_prop[8] = {0};
      if (__system_property_get("debug.nestvm.gfxtrace", trace_prop) > 0 &&
          trace_prop[0] == '1' &&
          (name == "glBindFramebuffer" || name == "glClear" ||
           name == "glViewport" || name == "glScissor" ||
           name == "glDrawArrays" || name == "glDrawElements" ||
           name == "glUseProgram" || name == "glBlitFramebuffer" ||
           name == "glClearColor" || name == "glEnable" ||
           name == "glDisable" || name == "glColorMask" ||
           name == "glDepthMask" || name == "glBindTexture" ||
           name == "glActiveTexture" || name == "glPixelStorei" ||
           name == "glBindBuffer" || name == "glBindVertexArray" ||
           name == "glVertexAttribPointer" || name == "glVertexAttribIPointer" ||
           name == "glEnableVertexAttribArray" || name == "glDisableVertexAttribArray" ||
           name == "glUniformMatrix4fv" || name == "glGetError" ||
           name == "eglSwapBuffers")) {
        static int trace_n = 0;
        if (trace_n++ < 2500) {
          __android_log_print(ANDROID_LOG_INFO, "NestVmGfxTrace",
              "%s a0=0x%llx a1=0x%llx a2=0x%llx a3=0x%llx a4=0x%llx a5=0x%llx ret=0x%llx",
              name.c_str(), (unsigned long long)cpu.ReadX(0),
              (unsigned long long)cpu.ReadX(1), (unsigned long long)cpu.ReadX(2),
              (unsigned long long)cpu.ReadX(3), (unsigned long long)cpu.ReadX(4),
              (unsigned long long)cpu.ReadX(5), (unsigned long long)result);
        }
      }
    }
    {
      char gfx_prop[8] = {0};
      if (__system_property_get("debug.nestvm.gfxlog", gfx_prop) > 0 && gfx_prop[0] == '1' &&
          (name == "eglQuerySurface" || name == "eglCreateWindowSurface" ||
           name == "eglSwapBuffers" || name == "glGetError" ||
           name == "ANativeWindow_setBuffersGeometry" || name == "glCheckFramebufferStatus" ||
           name == "glGetIntegerv" || name == "glGetShaderPrecisionFormat" ||
           name == "ANativeWindow_getWidth" || name == "ANativeWindow_getHeight")) {
        static int gfx_ret_n = 0;
        if (gfx_ret_n++ < 3000) {
          __android_log_print(ANDROID_LOG_INFO, "NestVmGfxRet", "%s -> 0x%llx a1=0x%llx", name.c_str(),
                              (unsigned long long)result, (unsigned long long)cpu.ReadX(1));
        }
      }
    }
    {
      char dp[8] = {0};
      const bool dlog = __system_property_get("debug.nestvm.gfxlog", dp) > 0 && dp[0] == '1';
      if (dlog && name == "glLinkProgram") {
        auto gp = reinterpret_cast<void (*)(uint32_t, uint32_t, int32_t *)>(ResolveHostGraphicsSymbol("glGetProgramiv"));
        int32_t ok = -1;
        if (gp) gp(static_cast<uint32_t>(cpu.ReadX(0)), 0x8B82, &ok);
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxSh", "glLinkProgram prog=%lld ok=%d", (long long)cpu.ReadX(0), ok);
      }
      if (dlog && name == "glCreateProgram") {
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxSh", "glCreateProgram -> %llu", (unsigned long long)result);
      }
      if (dlog && name == "glBufferData") {
        const uint64_t size = cpu.ReadX(1);
        const float *fp = reinterpret_cast<const float *>(static_cast<uintptr_t>(cpu.ReadX(2)));
        __android_log_print(ANDROID_LOG_INFO, "NestVmGfxBuf", "glBufferData tgt=0x%llx size=0x%llx ptr=%p f=[%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f]",
            (unsigned long long)cpu.ReadX(0), (unsigned long long)size, (const void*)fp,
            fp?fp[0]:0.f, fp?fp[1]:0.f, fp?fp[2]:0.f, fp?fp[3]:0.f,
            fp?fp[4]:0.f, fp?fp[5]:0.f, fp?fp[6]:0.f, fp?fp[7]:0.f);
      }
    }
    if ((name == "glGetString" || name == "glGetStringi" ||
         name == "eglQueryString") &&
        result != 0) {
      const uint64_t guest_text = CopyHostStringToGuest(
          address_space_, reinterpret_cast<const char *>(result));
      return finish(set_result(guest_text));
    }
    return finish(set_result(result));
#else
    if (name == "eglGetConfigAttrib") {
      if (cpu.ReadX(3) != 0) address_space_.WriteU32(cpu.ReadX(3), 0);
      return finish(set_result(1));
    }
    return finish(set_result(0));
#endif
  }
  if (name.rfind("AAsset", 0) == 0 || name == "srand") {
    return finish(set_result(0));
  }
  if (name == "__cxa_thread_atexit_impl") {
    return finish(set_result(0));
  }
  if (name == "inet_pton") {
    const int guest_family = static_cast<int>(cpu.ReadX(0));
    const int family = TranslateGuestFamilyToHost(guest_family);
    const std::string text = read_string(cpu.ReadX(1));
    uint8_t address[16] = {};
    const int result = ::inet_pton(family, text.c_str(), address);
    if (result <= 0) {
      return result < 0 ? finish(set_syscall_error(errno))
                        : finish(set_result(0));
    }
    const size_t length = guest_family == AF_INET
                              ? 4
                              : guest_family == kGuestAfInet6 ? 16 : 0;
    if (length == 0 ||
        !address_space_.IsWritable(cpu.ReadX(2), length) ||
        !address_space_.Write(cpu.ReadX(2), address, length)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(1));
  }
  if (name == "inet_aton") {
    const std::string text = read_string(cpu.ReadX(0));
    uint8_t address[4] = {};
    if (::inet_pton(AF_INET, text.c_str(), address) != 1) {
      return finish(set_result(0));
    }
    if (!address_space_.IsWritable(cpu.ReadX(1), 4) ||
        !address_space_.Write(cpu.ReadX(1), address, 4)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(1));
  }
  if (name == "inet_ntop") {
    const int guest_family = static_cast<int>(cpu.ReadX(0));
    const int family = TranslateGuestFamilyToHost(guest_family);
    const size_t length = guest_family == AF_INET
                              ? 4
                              : guest_family == kGuestAfInet6 ? 16 : 0;
    if (length == 0) return finish(set_syscall_error(EAFNOSUPPORT));
    uint8_t address[16] = {};
    if (!address_space_.IsReadable(cpu.ReadX(1), length) ||
        !address_space_.Read(cpu.ReadX(1), address, length)) {
      return finish(set_syscall_error(EFAULT));
    }
    char text[INET6_ADDRSTRLEN] = {};
    if (::inet_ntop(family, address, text, sizeof(text)) == nullptr) {
      return finish(set_syscall_error(errno));
    }
    const size_t required = std::strlen(text) + 1;
    const uint64_t capacity = cpu.ReadX(3);
    if (capacity < required) return finish(set_syscall_error(ENOSPC));
    if (!address_space_.IsWritable(cpu.ReadX(2), required) ||
        !address_space_.Write(cpu.ReadX(2), text, required)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(cpu.ReadX(2)));
  }
  if (name == "getaddrinfo") {
    const uint64_t node_address = cpu.ReadX(0);
    const uint64_t service_address = cpu.ReadX(1);
    const uint64_t hints_address = cpu.ReadX(2);
    const uint64_t result_address = cpu.ReadX(3);
    if (result_address == 0 ||
        !address_space_.IsWritable(result_address, sizeof(uint64_t)) ||
        !address_space_.WriteU64(result_address, 0)) {
      return finish(set_result(static_cast<uint64_t>(kGuestEaiFail)));
    }

    struct addrinfo host_hints {};
    const struct addrinfo* hints_pointer = nullptr;
    if (hints_address != 0) {
      uint32_t flags = 0;
      uint32_t family = 0;
      uint32_t socktype = 0;
      uint32_t protocol = 0;
      if (!address_space_.ReadU32(hints_address, &flags) ||
          !address_space_.ReadU32(hints_address + 4, &family) ||
          !address_space_.ReadU32(hints_address + 8, &socktype) ||
          !address_space_.ReadU32(hints_address + 12, &protocol)) {
        return finish(set_result(static_cast<uint64_t>(kGuestEaiFail)));
      }
      const int host_flags = TranslateGuestGaiFlags(flags);
      if (host_flags < 0) {
        return finish(set_result(static_cast<uint64_t>(kGuestEaiBadflags)));
      }
      host_hints.ai_flags = host_flags;
      host_hints.ai_family =
          TranslateGuestFamilyToHost(static_cast<int>(family));
      host_hints.ai_socktype = static_cast<int>(socktype);
      host_hints.ai_protocol = static_cast<int>(protocol);
      hints_pointer = &host_hints;
    }

    const std::string node =
        node_address == 0 ? std::string() : read_string(node_address);
    const std::string service =
        service_address == 0 ? std::string() : read_string(service_address);
    struct addrinfo* host_results = nullptr;
    errno = 0;
    const int host_result =
        ::getaddrinfo(node_address == 0 ? nullptr : node.c_str(),
                      service_address == 0 ? nullptr : service.c_str(),
                      hints_pointer, &host_results);
    const int host_errno = errno;
    if (host_result != 0) {
      const int guest_result = TranslateHostGaiError(host_result);
      if (host_result == EAI_SYSTEM) set_syscall_error(host_errno);
      return finish(set_result(static_cast<uint64_t>(guest_result)));
    }

    uint64_t head = 0;
    uint64_t tail = 0;
    uint64_t pending_node = 0;
    uint64_t pending_address = 0;
    uint64_t pending_name = 0;
    std::string allocation_error;
    auto release_pending = [&]() {
      if (pending_name != 0) {
        ReleaseGuestAllocation(pending_name);
        pending_name = 0;
      }
      if (pending_address != 0) {
        ReleaseGuestAllocation(pending_address);
        pending_address = 0;
      }
      if (pending_node != 0) {
        ReleaseGuestAllocation(pending_node);
        pending_node = 0;
      }
    };
    auto fail = [&](int result) -> bool {
      release_pending();
      release_guest_addrinfo(head);
      if (host_results != nullptr) {
        ::freeaddrinfo(host_results);
        host_results = nullptr;
      }
      address_space_.WriteU64(result_address, 0);
      return finish(set_result(static_cast<uint64_t>(result)));
    };

    std::vector<const struct addrinfo*> ordered_entries;
    for (const struct addrinfo* entry = host_results; entry != nullptr;
         entry = entry->ai_next) {
      ordered_entries.push_back(entry);
    }
    const bool family_unspecified =
        hints_pointer == nullptr || host_hints.ai_family == AF_UNSPEC;
    if (family_unspecified && !HostIPv6RouteAvailable()) {
      std::vector<const struct addrinfo*> ipv4_entries;
      std::vector<const struct addrinfo*> ipv6_entries;
      for (const struct addrinfo* entry : ordered_entries) {
        if (entry->ai_family == AF_INET) {
          ipv4_entries.push_back(entry);
        } else if (entry->ai_family == AF_INET6) {
          ipv6_entries.push_back(entry);
        }
      }
      if (!ipv4_entries.empty()) {
        // 无 IPv6 路由时丢弃不可达的 AAAA 记录，避免客户端在 IPv6 列表上
        // 耗尽重试次数后放弃；只有 IPv6 记录的域名仍保留原结果。
        ordered_entries = std::move(ipv4_entries);
      }
      (void)ipv6_entries;
    }

    for (const struct addrinfo* entry : ordered_entries) {
      const int guest_family = TranslateHostFamilyToGuest(entry->ai_family);
      if (guest_family != AF_INET && guest_family != kGuestAfInet6) continue;
      if (entry->ai_addr == nullptr) return fail(kGuestEaiFail);

      uint8_t guest_sockaddr[28] = {};
      uint16_t family = static_cast<uint16_t>(guest_family);
      std::memcpy(guest_sockaddr, &family, sizeof(family));
      uint64_t guest_length = 0;
      if (entry->ai_family == AF_INET) {
        if (entry->ai_addrlen < sizeof(struct sockaddr_in))
          return fail(kGuestEaiFail);
        const struct sockaddr_in* in =
            reinterpret_cast<const struct sockaddr_in*>(entry->ai_addr);
        std::memcpy(guest_sockaddr + 2, &in->sin_port, sizeof(in->sin_port));
        std::memcpy(guest_sockaddr + 4, &in->sin_addr, sizeof(in->sin_addr));
        guest_length = 16;
      } else {
        if (entry->ai_addrlen < sizeof(struct sockaddr_in6))
          return fail(kGuestEaiFail);
        const struct sockaddr_in6* in6 =
            reinterpret_cast<const struct sockaddr_in6*>(entry->ai_addr);
        std::memcpy(guest_sockaddr + 2, &in6->sin6_port,
                    sizeof(in6->sin6_port));
        std::memcpy(guest_sockaddr + 4, &in6->sin6_flowinfo,
                    sizeof(in6->sin6_flowinfo));
        std::memcpy(guest_sockaddr + 8, &in6->sin6_addr,
                    sizeof(in6->sin6_addr));
        std::memcpy(guest_sockaddr + 24, &in6->sin6_scope_id,
                    sizeof(in6->sin6_scope_id));
        guest_length = 28;
      }

      pending_node = AllocateGuest(kGuestAddrinfoSize, 8, &allocation_error);
      if (pending_node == 0) return fail(kGuestEaiMemory);
      const uint8_t zero_addrinfo[kGuestAddrinfoSize] = {};
      if (!address_space_.Write(pending_node, zero_addrinfo,
                                sizeof(zero_addrinfo))) {
        return fail(kGuestEaiFail);
      }

      pending_address =
          AllocateGuest(static_cast<size_t>(guest_length), 8, &allocation_error);
      if (pending_address == 0) return fail(kGuestEaiMemory);
      if (!address_space_.IsWritable(pending_address, guest_length) ||
          !address_space_.Write(pending_address, guest_sockaddr,
                                guest_length)) {
        return fail(kGuestEaiFail);
      }

      const uint32_t guest_family_value = static_cast<uint32_t>(guest_family);
      if (!address_space_.WriteU32(pending_node + 4, guest_family_value) ||
          !address_space_.WriteU32(
              pending_node + 8, static_cast<uint32_t>(entry->ai_socktype)) ||
          !address_space_.WriteU32(
              pending_node + 12, static_cast<uint32_t>(entry->ai_protocol)) ||
          !address_space_.WriteU32(
              pending_node + 16, static_cast<uint32_t>(guest_length)) ||
          !address_space_.WriteU64(pending_node + kGuestAddrinfoAddr,
                                   pending_address)) {
        return fail(kGuestEaiFail);
      }
      if (entry->ai_canonname != nullptr) {
        pending_name =
            AllocateGuestString(entry->ai_canonname, &allocation_error);
        if (pending_name == 0) return fail(kGuestEaiMemory);
        if (!address_space_.WriteU64(pending_node + kGuestAddrinfoCanonname,
                                     pending_name)) {
          return fail(kGuestEaiFail);
        }
      }
      if (tail == 0) {
        head = pending_node;
      } else if (!address_space_.WriteU64(tail + kGuestAddrinfoNext,
                                          pending_node)) {
        return fail(kGuestEaiFail);
      }
      tail = pending_node;
      pending_node = 0;
      pending_address = 0;
      pending_name = 0;
    }
    if (head == 0) return fail(kGuestEaiFamily);
    if (!address_space_.WriteU64(result_address, head))
      return fail(kGuestEaiFail);
    ::freeaddrinfo(host_results);
    host_results = nullptr;
    return finish(set_result(0));
  }
  if (name == "freeaddrinfo") {
    release_guest_addrinfo(cpu.ReadX(0));
    return finish(set_result(0));
  }
  if (name == "gai_strerror") {
    const int code = static_cast<int>(cpu.ReadX(0));
    const char* message = "Unknown error";
    switch (code) {
      case kGuestEaiAddrfamily: message = "Address family for hostname not supported"; break;
      case kGuestEaiAgain: message = "Try again"; break;
      case kGuestEaiBadflags: message = "Bad value for ai_flags"; break;
      case kGuestEaiFail: message = "Non-recoverable failure in name resolution"; break;
      case kGuestEaiFamily: message = "ai_family not supported"; break;
      case kGuestEaiMemory: message = "Memory allocation failure"; break;
      case kGuestEaiNodata: message = "No address associated with hostname"; break;
      case kGuestEaiNoname: message = "Name or service not known"; break;
      case kGuestEaiService: message = "Servname not supported for ai_socktype"; break;
      case kGuestEaiSocktype: message = "ai_socktype not supported"; break;
      case kGuestEaiSystem: message = "System error"; break;
      case kGuestEaiBadhints: message = "Bad hints"; break;
      case kGuestEaiProtocol: message = "ai_protocol not supported"; break;
      case kGuestEaiOverflow: message = "Argument buffer overflow"; break;
      default: break;
    }
    std::string allocate_error;
    return finish(set_result(AllocateGuestString(message, &allocate_error)));
  }
  if (name == "getnameinfo") {
    const uint64_t sockaddr_address = cpu.ReadX(0);
    const uint32_t socklen = static_cast<uint32_t>(cpu.ReadX(1));
    const uint64_t host_address = cpu.ReadX(3);
    const uint32_t host_length = static_cast<uint32_t>(cpu.ReadX(4));
    const uint64_t serv_address = cpu.ReadX(5);
    const uint32_t serv_length = static_cast<uint32_t>(cpu.ReadX(6));
    const int flags = static_cast<int>(cpu.ReadX(7));
    if (sockaddr_address == 0 || socklen < 2 || socklen > 128) {
      return finish(set_result(static_cast<uint64_t>(kGuestEaiFail)));
    }
    std::vector<uint8_t> storage(128, 0);
    if (!address_space_.Read(sockaddr_address, storage.data(), socklen)) {
      return finish(set_result(static_cast<uint64_t>(kGuestEaiFail)));
    }
    const uint16_t guest_family = static_cast<uint16_t>(
        storage[0] | (static_cast<uint16_t>(storage[1]) << 8));
    const int host_family = TranslateGuestFamilyToHost(guest_family);
    const uint16_t host_family_value = static_cast<uint16_t>(host_family);
    storage[0] = static_cast<uint8_t>(host_family_value & 0xFF);
    storage[1] = static_cast<uint8_t>((host_family_value >> 8) & 0xFF);
    char host_buffer[NI_MAXHOST] = {};
    char serv_buffer[NI_MAXSERV] = {};
    const socklen_t host_capacity =
        host_address == 0 || host_length == 0
            ? 0
            : static_cast<socklen_t>(std::min<uint32_t>(host_length, NI_MAXHOST));
    const socklen_t serv_capacity =
        serv_address == 0 || serv_length == 0
            ? 0
            : static_cast<socklen_t>(std::min<uint32_t>(serv_length, NI_MAXSERV));
    int host_result = 0;
    host_result = ::getnameinfo(
        reinterpret_cast<const struct sockaddr*>(storage.data()), socklen,
        host_capacity != 0 ? host_buffer : nullptr, host_capacity,
        serv_capacity != 0 ? serv_buffer : nullptr, serv_capacity, flags);
    if (host_result != 0) {
      if (host_result == EAI_OVERFLOW) {
        return finish(set_result(static_cast<uint64_t>(kGuestEaiOverflow)));
      }
      return finish(set_result(static_cast<uint64_t>(
          TranslateHostGaiError(host_result))));
    }
    auto write_guest_field = [&](uint64_t destination, uint32_t capacity,
                                 const char* text) -> bool {
      if (destination == 0 || capacity == 0) return true;
      const size_t required = std::strlen(text) + 1;
      if (required > capacity) return false;
      return address_space_.IsWritable(destination, required) &&
             address_space_.Write(destination, text, required);
    };
    if (host_capacity != 0 &&
        !write_guest_field(host_address, host_length, host_buffer)) {
      return finish(set_result(static_cast<uint64_t>(kGuestEaiOverflow)));
    }
    if (serv_capacity != 0 &&
        !write_guest_field(serv_address, serv_length, serv_buffer)) {
      return finish(set_result(static_cast<uint64_t>(kGuestEaiOverflow)));
    }
    return finish(set_result(0));
  }
  if (name == "btowc") {
    const int value = static_cast<unsigned char>(cpu.ReadX(0));
    return finish(set_result(value == 0 ? WEOF : static_cast<uint64_t>(value)));
  }
  if (name == "wctob") {
    const wint_t value = static_cast<wint_t>(cpu.ReadX(0));
    return finish(
        set_result(value <= 0x7f ? value : static_cast<uint64_t>(EOF)));
  }
  if (name == "mbtowc" || name == "mbrtowc" || name == "mbrlen" ||
      name == "mbsrtowcs" || name == "mbsnrtowcs" || name == "wcrtomb") {
    auto decode_utf8_guest = [&](uint64_t address, size_t max_bytes,
                                 uint32_t *out_cp) -> int {
      uint8_t b0 = 0;
      if (!address_space_.Read(address, &b0, 1)) return -1;
      if (b0 == 0) {
        *out_cp = 0;
        return 0;
      }
      int need = 0;
      uint32_t cp = 0;
      if (b0 < 0x80) {
        need = 1;
        cp = b0;
      } else if ((b0 & 0xE0) == 0xC0) {
        need = 2;
        cp = b0 & 0x1F;
      } else if ((b0 & 0xF0) == 0xE0) {
        need = 3;
        cp = b0 & 0x0F;
      } else if ((b0 & 0xF8) == 0xF0) {
        need = 4;
        cp = b0 & 0x07;
      } else {
        return -1;
      }
      if (need == 1) {
        *out_cp = cp;
        return 1;
      }
      if (max_bytes < static_cast<size_t>(need)) return -2;
      for (int i = 1; i < need; ++i) {
        uint8_t bi = 0;
        if (!address_space_.Read(address + static_cast<uint64_t>(i), &bi, 1))
          return -1;
        if ((bi & 0xC0) != 0x80) return -1;
        cp = (cp << 6) | (bi & 0x3F);
      }
      if ((need == 2 && cp < 0x80) || (need == 3 && cp < 0x800) ||
          (need == 4 && cp < 0x10000) || cp > 0x10FFFF ||
          (cp >= 0xD800 && cp <= 0xDFFF)) {
        return -1;
      }
      *out_cp = cp;
      return need;
    };
    if (name == "mbtowc") {
      const uint64_t pwc = cpu.ReadX(0);
      const uint64_t src = cpu.ReadX(1);
      const size_t n = static_cast<size_t>(cpu.ReadX(2));
      if (src == 0) return finish(set_result(0));
      if (n == 0) return finish(set_result(static_cast<uint64_t>(-1)));
      uint32_t cp = 0;
      const int status = decode_utf8_guest(src, n, &cp);
      if (status < 0) return finish(set_result(static_cast<uint64_t>(-1)));
      if (pwc != 0) address_space_.WriteU32(pwc, cp);
      return finish(set_result(static_cast<uint64_t>(status)));
    }
    if (name == "mbrtowc" || name == "mbrlen") {
      const uint64_t pwc = name == "mbrtowc" ? cpu.ReadX(0) : 0;
      const uint64_t src = cpu.ReadX(name == "mbrtowc" ? 1 : 0);
      const size_t n =
          static_cast<size_t>(cpu.ReadX(name == "mbrtowc" ? 2 : 1));
      const uint64_t ps = cpu.ReadX(name == "mbrtowc" ? 3 : 2);
      if (ps != 0) address_space_.WriteU64(ps, 0);
      if (src == 0) return finish(set_result(0));
      if (n == 0) return finish(set_result(static_cast<uint64_t>(-2)));
      uint32_t cp = 0;
      const int status = decode_utf8_guest(src, n, &cp);
      if (status == -2) return finish(set_result(static_cast<uint64_t>(-2)));
      if (status < 0) return finish(set_syscall_error(EILSEQ));
      if (pwc != 0) address_space_.WriteU32(pwc, cp);
      return finish(set_result(static_cast<uint64_t>(status)));
    }
    if (name == "mbsrtowcs" || name == "mbsnrtowcs") {
      const uint64_t dst = cpu.ReadX(0);
      const uint64_t src_ptr_addr = cpu.ReadX(1);
      const size_t len =
          static_cast<size_t>(cpu.ReadX(name == "mbsrtowcs" ? 2 : 3));
      const uint64_t ps = cpu.ReadX(name == "mbsrtowcs" ? 3 : 4);
      if (ps != 0) address_space_.WriteU64(ps, 0);
      uint64_t src = 0;
      if (!address_space_.ReadU64(src_ptr_addr, &src))
        return finish(set_syscall_error(EFAULT));
      size_t max_bytes = name == "mbsnrtowcs"
                             ? static_cast<size_t>(cpu.ReadX(2))
                             : static_cast<size_t>(-1);
      size_t count = 0;
      uint64_t cursor = src;
      while (max_bytes > 0) {
        uint32_t cp = 0;
        const int status = decode_utf8_guest(cursor, max_bytes, &cp);
        if (status == -2) {
          return finish(set_syscall_error(EILSEQ));
        }
        if (status < 0) return finish(set_syscall_error(EILSEQ));
        if (status == 0) {
          if (dst != 0 && count < len) address_space_.WriteU32(dst + count * 4, 0);
          if (dst != 0) address_space_.WriteU64(src_ptr_addr, 0);
          return finish(set_result(static_cast<uint64_t>(count)));
        }
        if (dst != 0) {
          if (count >= len) {
            address_space_.WriteU64(src_ptr_addr, cursor);
            return finish(set_result(static_cast<uint64_t>(count)));
          }
          address_space_.WriteU32(dst + count * 4, cp);
        }
        ++count;
        cursor += static_cast<uint64_t>(status);
        if (max_bytes != static_cast<size_t>(-1))
          max_bytes -= static_cast<size_t>(status);
      }
      if (dst != 0) address_space_.WriteU64(src_ptr_addr, cursor);
      return finish(set_result(static_cast<uint64_t>(count)));
    }
    // wcrtomb
    const uint64_t dst = cpu.ReadX(0);
    const uint32_t wc = static_cast<uint32_t>(cpu.ReadX(1));
    const uint64_t ps = cpu.ReadX(2);
    if (ps != 0) address_space_.WriteU64(ps, 0);
    if (dst == 0) return finish(set_result(1));
    if (wc > 0x10FFFF || (wc >= 0xD800 && wc <= 0xDFFF))
      return finish(set_syscall_error(EILSEQ));
    uint8_t buffer[4] = {};
    size_t length = 0;
    if (wc < 0x80) {
      buffer[0] = static_cast<uint8_t>(wc);
      length = 1;
    } else if (wc < 0x800) {
      buffer[0] = static_cast<uint8_t>(0xC0 | (wc >> 6));
      buffer[1] = static_cast<uint8_t>(0x80 | (wc & 0x3F));
      length = 2;
    } else if (wc < 0x10000) {
      buffer[0] = static_cast<uint8_t>(0xE0 | (wc >> 12));
      buffer[1] = static_cast<uint8_t>(0x80 | ((wc >> 6) & 0x3F));
      buffer[2] = static_cast<uint8_t>(0x80 | (wc & 0x3F));
      length = 3;
    } else {
      buffer[0] = static_cast<uint8_t>(0xF0 | (wc >> 18));
      buffer[1] = static_cast<uint8_t>(0x80 | ((wc >> 12) & 0x3F));
      buffer[2] = static_cast<uint8_t>(0x80 | ((wc >> 6) & 0x3F));
      buffer[3] = static_cast<uint8_t>(0x80 | (wc & 0x3F));
      length = 4;
    }
    if (!address_space_.Write(dst, buffer, length))
      return finish(set_syscall_error(EFAULT));
    return finish(set_result(static_cast<uint64_t>(length)));
  }
  if (name == "isatty") {
    const GuestSyscallResult result = syscalls_->IsTerminal(cpu.ReadX(0));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  // guest 文件描述符透传到宿主文件/套接字，没有虚拟终端；对齐 AOSP
  // 非 tty 的 termios 语义：直接返回 -1/ENOTTY，避免布局差异写坏 guest 内存。
  if (name == "tcgetattr" || name == "tcsetattr") {
    return finish(set_syscall_error(ENOTTY));
  }
  if (name == "difftime") {
    const int64_t t1 = static_cast<int64_t>(cpu.ReadX(0));
    const int64_t t0 = static_cast<int64_t>(cpu.ReadX(1));
    cpu.SetDoubleReturn(static_cast<double>(t1) - static_cast<double>(t0));
    return finish(true);
  }
  if (name == "system") {
    // 不在宿主 shell 执行 guest 传入命令；无可用 /system/bin/sh 服务时按失败返回。
    return finish(set_syscall_error(ENOSYS));
  }
  if (name == "getservbyname") {
    return finish(set_result(0));
  }
  if (name == "tmpnam") {
    // 只生成唯一临时路径名（不创建文件）。长度控制在 AOSP L_tmpnam(20) 内。
    static std::atomic<uint64_t> tmpnam_counter{0};
    const uint64_t serial = tmpnam_counter.fetch_add(1, std::memory_order_relaxed);
    const uint64_t value =
        (static_cast<uint64_t>(::getpid()) << 32) ^
        (serial * 0x9E3779B97F4A7C15ULL);
    char path[24];
    std::snprintf(path, sizeof(path), "/tmp/%012llx",
                  static_cast<unsigned long long>(value & 0xFFFFFFFFFFFFULL));
    uint64_t dst = cpu.ReadX(0);
    if (dst == 0) {
      dst = AllocateGuest(sizeof(path), 1, error);
      if (dst == 0) return finish(false);
    }
    const size_t length = std::strlen(path) + 1;
    if (!address_space_.Write(dst, path, length)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(dst));
  }
  if (name == "times") {
    struct tms host_times {};
    const clock_t value = ::times(&host_times);
    const uint64_t guest_ptr = cpu.ReadX(0);
    if (value != static_cast<clock_t>(-1) && guest_ptr != 0) {
      // Linux arm64 与宿主的 clock_t 均为 64-bit，struct tms 为 4 个 8 字节。
      uint64_t fields[4] = {
          static_cast<uint64_t>(host_times.tms_utime),
          static_cast<uint64_t>(host_times.tms_stime),
          static_cast<uint64_t>(host_times.tms_cutime),
          static_cast<uint64_t>(host_times.tms_cstime),
      };
      if (!address_space_.Write(guest_ptr, fields, sizeof(fields))) {
        return finish(set_syscall_error(EFAULT));
      }
    }
    return finish(value == static_cast<clock_t>(-1)
                      ? set_syscall_error(errno)
                      : set_result(static_cast<uint64_t>(value)));
  }
  if (name == "chdir") {
    const int status = syscalls_->ChangeDirectory(read_string(cpu.ReadX(0)));
    return finish(status == 0 ? set_result(0) : set_syscall_error(status));
  }
  if (name == "fchmod") {
    const GuestSyscallResult result =
        syscalls_->FchmodFd(cpu.ReadX(0), static_cast<uint32_t>(cpu.ReadX(1)));
    return finish(result.error == 0 ? set_result(0)
                                    : set_syscall_error(result.error));
  }
  if (name == "chmod") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(set_negative_result(
        ::chmod(host_path.c_str(), static_cast<mode_t>(cpu.ReadX(1)))));
  }
  if (name == "chown" || name == "lchown") {
    const uint32_t uid = static_cast<uint32_t>(cpu.ReadX(1));
    const uint32_t gid = static_cast<uint32_t>(cpu.ReadX(2));
    const uint32_t current = process_virtual_uid_ != 0
                                 ? process_virtual_uid_
                                 : static_cast<uint32_t>(::getuid());
    if ((uid != UINT32_MAX && uid != current) ||
        (gid != UINT32_MAX && gid != current)) {
      return finish(set_syscall_error(EPERM));
    }
    std::string host_path;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)),
                        name == "chown", true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(set_result(0));
  }
  if (name == "fchown") {
    const uint32_t uid = static_cast<uint32_t>(cpu.ReadX(1));
    const uint32_t gid = static_cast<uint32_t>(cpu.ReadX(2));
    const uint32_t current = process_virtual_uid_ != 0
                                 ? process_virtual_uid_
                                 : static_cast<uint32_t>(::getuid());
    if ((uid != UINT32_MAX && uid != current) ||
        (gid != UINT32_MAX && gid != current)) {
      return finish(set_syscall_error(EPERM));
    }
    const GuestSyscallResult fd = syscalls_->ValidateFd(cpu.ReadX(0));
    if (fd.error != 0)
      return finish(set_syscall_error(fd.error));
    return finish(set_result(0));
  }
  if (name == "fchmodat" || name == "fchmodat2") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kFchmodAt2, arguments, true));
  }
  if (name == "fchownat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kFchownAt, arguments, true));
  }
  if (name == "fstatfs" || name == "fstatfs64") {
    const GuestSyscallResult result =
        syscalls_->Fstatfs(cpu.ReadX(0), cpu.ReadX(1));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "fdopendir") {
    const GuestSyscallResult duplicate =
        syscalls_->DuplicateHostFd(cpu.ReadX(0));
    if (duplicate.error != 0) {
      return finish(set_syscall_error(duplicate.error));
    }
    errno = 0;
    DIR *stream = ::fdopendir(static_cast<int>(duplicate.value));
    if (stream == nullptr) {
      const int status = errno == 0 ? EIO : errno;
      ::close(static_cast<int>(duplicate.value));
      return finish(set_syscall_error(status));
    }
    GuestSyscallDispatcher::Arguments close_arguments{
        cpu.ReadX(0), 0, 0, 0, 0, 0};
    dispatch_syscall(syscall_numbers::kClose, close_arguments, true);
    const uint64_t handle = AllocateGuest(1, 8, error);
    const uint64_t entry_buffer = AllocateGuest(280, 8, error);
    if (handle == 0 || entry_buffer == 0) {
      if (handle != 0)
        ReleaseGuestAllocation(handle);
      if (entry_buffer != 0)
        ReleaseGuestAllocation(entry_buffer);
      ::closedir(stream);
      return finish(set_syscall_error(ENOMEM));
    }
    auto state = std::make_unique<GuestDirectoryState>();
    state->stream = stream;
    state->entry_buffer = entry_buffer;
    {
      std::lock_guard<std::mutex> lock(file_mutex_);
      guest_directories_[handle] = std::move(state);
    }
    return finish(set_result(handle));
  }
  if (name == "fseeko") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    const off_t result = ::lseek(file->fd, static_cast<off_t>(cpu.ReadX(1)),
                                 static_cast<int>(cpu.ReadX(2)));
    return finish(result < 0 ? set_syscall_error(errno) : set_result(0));
  }
  if (name == "ftello") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    const off_t result = ::lseek(file->fd, 0, SEEK_CUR);
    return finish(result < 0 ? set_syscall_error(errno)
                             : set_result(static_cast<uint64_t>(result)));
  }
  if (name == "fgetpos") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    const off_t position = ::lseek(file->fd, 0, SEEK_CUR);
    if (position < 0)
      return finish(set_syscall_error(errno == 0 ? ESPIPE : errno));
    if (!address_space_.WriteU64(cpu.ReadX(1),
                                 static_cast<uint64_t>(position))) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(0));
  }
  if (name == "fsetpos") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_syscall_error(EBADF));
    uint64_t position = 0;
    if (!address_space_.ReadU64(cpu.ReadX(1), &position)) {
      return finish(set_syscall_error(EFAULT));
    }
    return finish(::lseek(file->fd, static_cast<off_t>(position), SEEK_SET) < 0
                      ? set_syscall_error(errno)
                      : set_result(0));
  }
  if (name == "fputwc" || name == "putwc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    if (file == nullptr || file->stream == nullptr) {
      return finish(set_result(WEOF));
    }
    return finish(
        set_result(::fputwc(static_cast<wchar_t>(cpu.ReadX(0)), file->stream)));
  }
  if (name == "getwc") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    return finish(set_result(file == nullptr || file->stream == nullptr
                                 ? WEOF
                                 : ::getwc(file->stream)));
  }
  if (name == "ungetwc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    return finish(set_result(
        file == nullptr || file->stream == nullptr
            ? WEOF
            : ::ungetwc(static_cast<wint_t>(cpu.ReadX(0)), file->stream)));
  }
  if (name == "link") {
    GuestSyscallDispatcher::Arguments arguments{
        kGuestAtFdcwd, cpu.ReadX(0), kGuestAtFdcwd, cpu.ReadX(1), 0, 0};
    return finish(dispatch_syscall(syscall_numbers::kLinkAt, arguments, true));
  }
  if (name == "linkat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(dispatch_syscall(syscall_numbers::kLinkAt, arguments, true));
  }
  if (name == "symlink") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), kGuestAtFdcwd, cpu.ReadX(1), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kSymlinkAt, arguments, true));
  }
  if (name == "symlinkat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kSymlinkAt, arguments, true));
  }
  if (name == "renameat") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kRenameAt, arguments, true));
  }
  if (name == "rename") {
    std::string source;
    std::string destination;
    int path_error = ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(0)),
                                     false, true, &source);
    if (path_error == 0) {
      path_error = ResolveHostPath(kGuestAtFdcwd, read_string(cpu.ReadX(1)),
                                   false, true, &destination);
    }
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(
        set_negative_result(::rename(source.c_str(), destination.c_str())));
  }
  if (name == "truncate") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, true, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    return finish(set_negative_result(
        ::truncate(host_path.c_str(), static_cast<off_t>(cpu.ReadX(1)))));
  }
  if (name == "pathconf") {
    std::string host_path;
    const int path_error = ResolveHostPath(
        kGuestAtFdcwd, read_string(cpu.ReadX(0)), true, false, &host_path);
    if (path_error != 0)
      return finish(set_syscall_error(path_error));
    errno = 0;
    const long result =
        ::pathconf(host_path.c_str(), static_cast<int>(cpu.ReadX(1)));
    return finish(result < 0 && errno != 0 ? set_syscall_error(errno)
                                           : set_result(result));
  }
  if (name == "sendfile") {
    const GuestSyscallResult result = syscalls_->Sendfile(
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3));
    return finish(result.error == 0 ? set_result(result.value)
                                    : set_syscall_error(result.error));
  }
  if (name == "fallocate" || name == "fallocate64") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), cpu.ReadX(3), 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kFallocate, arguments, true));
  }
  if (name == "posix_fallocate") {
    GuestSyscallDispatcher::Arguments arguments{cpu.ReadX(0), 0, cpu.ReadX(1),
                                                cpu.ReadX(2), 0, 0};
    const GuestSyscallResult result = syscalls_->Dispatch(
        syscall_numbers::kFallocate, arguments, cpu, threads_->Current());
    return finish(set_result(result.error));
  }
  if (name == "posix_fadvise") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    const GuestSyscallResult result = syscalls_->Dispatch(
        syscall_numbers::kFadvise64, arguments, cpu, threads_->Current());
    return finish(set_result(result.error));
  }
  if (name == "readahead") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), cpu.ReadX(1), cpu.ReadX(2), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kReadahead, arguments, true));
  }
  if (name == "dirname") {
    std::string path = read_string(cpu.ReadX(0));
    size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') --end;
    const size_t slash = path.find_last_of('/', end == 0 ? 0 : end - 1);
    std::string result;
    if (slash == std::string::npos)
      result = ".";
    else if (slash == 0)
      result = "/";
    else
      result = path.substr(0, slash);
    std::string alloc_error;
    const uint64_t pointer = AllocateGuestString(result, &alloc_error);
    return finish(set_result(pointer));
  }
  if (name == "basename") {
    std::string path = read_string(cpu.ReadX(0));
    size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') --end;
    std::string result;
    if (path.empty()) {
      result = ".";
    } else if (end == 1 && path[0] == '/') {
      result = "/";
    } else {
      const size_t slash = path.find_last_of('/', end - 1);
      result = slash == std::string::npos ? path.substr(0, end)
                                          : path.substr(slash + 1, end - slash - 1);
      if (result.empty()) result = "/";
    }
    std::string alloc_error;
    const uint64_t pointer = AllocateGuestString(result, &alloc_error);
    return finish(set_result(pointer));
  }
  if (name == "flock") {
    return finish(set_result(0));
  }
  if (name == "setlocale") {
    const char *locale_result = ::setlocale(
        static_cast<int>(cpu.ReadX(0)), read_string(cpu.ReadX(1)).c_str());
    if (locale_result == nullptr) return finish(set_result(0));
    // 宿主字符串指针在 guest 地址空间外：镜像后返回 guest 地址。
    std::string locale_alloc_error;
    return finish(set_result(AllocateGuestString(locale_result, &locale_alloc_error)));
  }
  if (name == "localeconv") {
    // ::localeconv() 返回宿主 libc 的静态 struct lconv*（宿主地址，不在 guest
    // 地址空间内）：guest 原生代码（如 libc++ locale 初始化读 decimal_point /
    // thousands_sep）解引用就是 load fault，被 app 自己的信号处理器记成 native
    // crash（部分大型应用每次启动稳定复现，偶发升级为进程级崩溃）。
    // 把结构体及其字符串字段镜像到 guest 堆再返回 guest 地址。
    const struct lconv *host_lconv = ::localeconv();
    struct lconv mirror {};
    if (host_lconv != nullptr) std::memcpy(&mirror, host_lconv, sizeof(mirror));
    std::string lconv_error;
    const uint64_t guest_lconv =
        AllocateGuest(sizeof(struct lconv), 16, &lconv_error);
    if (guest_lconv == 0) return finish(set_result(0));
    const char *host_ptrs[10] = {
        mirror.decimal_point,      mirror.thousands_sep,
        mirror.grouping,           mirror.int_curr_symbol,
        mirror.currency_symbol,    mirror.mon_decimal_point,
        mirror.mon_thousands_sep,  mirror.mon_grouping,
        mirror.positive_sign,      mirror.negative_sign,
    };
    for (int i = 0; i < 10; ++i) {
      const char *src = host_ptrs[i] != nullptr ? host_ptrs[i] : "";
      const uint64_t guest_str = AllocateGuestString(std::string(src), &lconv_error);
      address_space_.WriteU64(guest_lconv + static_cast<uint64_t>(i) * 8u,
                              guest_str);
    }
    const char tail[14] = {
        mirror.int_frac_digits,     mirror.frac_digits,
        mirror.p_cs_precedes,       mirror.p_sep_by_space,
        mirror.n_cs_precedes,       mirror.n_sep_by_space,
        mirror.p_sign_posn,         mirror.n_sign_posn,
        mirror.int_p_cs_precedes,   mirror.int_p_sep_by_space,
        mirror.int_n_cs_precedes,   mirror.int_n_sep_by_space,
        mirror.int_p_sign_posn,     mirror.int_n_sign_posn,
    };
    address_space_.Write(
        guest_lconv + static_cast<uint64_t>(offsetof(struct lconv, int_frac_digits)),
        tail, sizeof(tail));
    return finish(set_result(guest_lconv));
  }
  if (name == "newlocale") {
    return finish(set_result(reinterpret_cast<uint64_t>(::newlocale(
        static_cast<int>(cpu.ReadX(0)), read_string(cpu.ReadX(1)).c_str(),
        reinterpret_cast<locale_t>(cpu.ReadX(2))))));
  }
  if (name == "uselocale") {
    return finish(set_result(reinterpret_cast<uint64_t>(
        ::uselocale(reinterpret_cast<locale_t>(cpu.ReadX(0))))));
  }
  if (name == "freelocale") {
    // 客体侧 locale_t 可能来自客体分配器或已做 tag 清洗，不能直接交给宿主
    // bionic free（会因 top-byte tag 不匹配直接 abort）；VM 内忽略释放即可。
    return finish(set_result(0));
  }
  if (name == "strtoll_l") {
    const std::string text_string = read_string(cpu.ReadX(0));
    const char *text = text_string.c_str();
    char *end = nullptr;
    const int base = static_cast<int>(cpu.ReadX(2));
    const int64_t value = ::strtoll(text, &end, base);
    if (cpu.ReadX(1) != 0 && end != nullptr)
      address_space_.WriteU64(
          cpu.ReadX(1),
          cpu.ReadX(0) + static_cast<uint64_t>(end - text_string.c_str()));
    return finish(set_result(static_cast<uint64_t>(value)));
  }
  if (name == "strtoll" || name == "strtoul" || name == "strtoull") {
    const std::string text_string = read_string(cpu.ReadX(0));
    const char *text = text_string.c_str();
    char *end = nullptr;
    const int base = static_cast<int>(cpu.ReadX(2));
    const uint64_t value =
        name == "strtoll"
            ? static_cast<uint64_t>(::strtoll(text, &end, base))
            : (name == "strtoul"
                   ? static_cast<uint64_t>(::strtoul(text, &end, base))
                   : static_cast<uint64_t>(::strtoull(text, &end, base)));
    if (cpu.ReadX(1) != 0 && end != nullptr)
      address_space_.WriteU64(cpu.ReadX(1), reinterpret_cast<uint64_t>(end));
    return finish(set_result(value));
  }
  if (name == "iswalpha_l" || name == "iswalnum" ||
      name == "iswalpha" || name == "iswblank" || name == "iswblank_l" ||
      name == "iswcntrl" || name == "iswcntrl_l" || name == "iswdigit" ||
      name == "iswdigit_l" || name == "iswgraph" || name == "iswlower" ||
      name == "iswlower_l" || name == "iswprint" || name == "iswprint_l" ||
      name == "iswpunct" || name == "iswpunct_l" || name == "iswspace" ||
      name == "iswspace_l" || name == "iswupper" || name == "iswupper_l" ||
      name == "iswxdigit" || name == "iswxdigit_l") {
    const wint_t value = static_cast<wint_t>(cpu.ReadX(0));
    int result = 0;
    if (name == "iswalpha_l" || name == "iswalpha")
      result = ::iswalpha(value);
    else if (name == "iswalnum")
      result = ::iswalnum(value);
    else if (name == "iswblank" || name == "iswblank_l")
      result = ::iswblank(value);
    else if (name == "iswcntrl" || name == "iswcntrl_l")
      result = ::iswcntrl(value);
    else if (name == "iswdigit" || name == "iswdigit_l")
      result = ::iswdigit(value);
    else if (name == "iswgraph")
      result = ::iswgraph(value);
    else if (name == "iswlower" || name == "iswlower_l")
      result = ::iswlower(value);
    else if (name == "iswprint" || name == "iswprint_l")
      result = ::iswprint(value);
    else if (name == "iswpunct" || name == "iswpunct_l")
      result = ::iswpunct(value);
    else if (name == "iswspace" || name == "iswspace_l")
      result = ::iswspace(value);
    else if (name == "iswupper" || name == "iswupper_l")
      result = ::iswupper(value);
    else
      result = ::iswxdigit(value);
    return finish(set_result(result != 0));
  }
  if (name == "towlower_l" || name == "towlower") {
    return finish(set_result(
        static_cast<uint64_t>(::towlower(static_cast<wint_t>(cpu.ReadX(0))))));
  }
  if (name == "towupper_l" || name == "towupper") {
    return finish(set_result(
        static_cast<uint64_t>(::towupper(static_cast<wint_t>(cpu.ReadX(0))))));
  }
  if (name == "tolower_l" || name == "toupper_l" ||
      name == "tolower" || name == "toupper") {
    const int value = static_cast<int>(cpu.ReadX(0));
    const int result = (name == "tolower_l" || name == "tolower")
                           ? ::tolower(value)
                           : ::toupper(value);
    return finish(set_result(static_cast<uint64_t>(result)));
  }
  if (name == "isalnum_l" || name == "isalpha_l" || name == "isblank_l" ||
      name == "iscntrl_l" || name == "isdigit_l" || name == "isgraph_l" ||
      name == "islower_l" || name == "isprint_l" || name == "ispunct_l" ||
      name == "isspace_l" || name == "isupper_l" || name == "isxdigit_l") {
    const int value = static_cast<int>(cpu.ReadX(0));
    int result = 0;
    if (name == "isalnum_l")
      result = ::isalnum(value);
    else if (name == "isalpha_l")
      result = ::isalpha(value);
    else if (name == "isblank_l")
      result = ::isblank(value);
    else if (name == "iscntrl_l")
      result = ::iscntrl(value);
    else if (name == "isdigit_l")
      result = ::isdigit(value);
    else if (name == "isgraph_l")
      result = ::isgraph(value);
    else if (name == "islower_l")
      result = ::islower(value);
    else if (name == "isprint_l")
      result = ::isprint(value);
    else if (name == "ispunct_l")
      result = ::ispunct(value);
    else if (name == "isspace_l")
      result = ::isspace(value);
    else if (name == "isupper_l")
      result = ::isupper(value);
    else
      result = ::isxdigit(value);
    return finish(set_result(result != 0));
  }
  if (name == "strcoll_l" || name == "strcoll") {
    return finish(set_result(
        static_cast<uint64_t>(::strcoll(read_string(cpu.ReadX(0)).c_str(),
                                        read_string(cpu.ReadX(1)).c_str()))));
  }
  if (name == "wcscoll_l" || name == "wcscoll" ||
      name == "wcsxfrm_l" || name == "wcsxfrm") {
    auto read_wide = [&](uint64_t address) {
      std::vector<wchar_t> value;
      for (size_t index = 0; index < 4096; ++index) {
        uint32_t code_unit = 0;
        if (!address_space_.ReadU32(address + index * 4, &code_unit) ||
            code_unit == 0) {
          break;
        }
        value.push_back(static_cast<wchar_t>(code_unit));
      }
      value.push_back(0);
      return value;
    };
    if (name == "wcscoll_l" || name == "wcscoll") {
      const std::vector<wchar_t> left = read_wide(cpu.ReadX(0));
      const std::vector<wchar_t> right = read_wide(cpu.ReadX(1));
      return finish(set_result(
          static_cast<uint64_t>(::wcscoll(left.data(), right.data()))));
    }
    const uint64_t destination = cpu.ReadX(0);
    const std::vector<wchar_t> source = read_wide(cpu.ReadX(1));
    const size_t capacity = static_cast<size_t>(
        cpu.ReadX(name == "wcsxfrm" ? 2 : 3));
    std::vector<wchar_t> transformed(capacity + 1, 0);
    const size_t length =
        ::wcsxfrm(transformed.data(), source.data(), capacity + 1);
    if (capacity != 0 && destination != 0) {
      const size_t copy_length = std::min(capacity, length) * 4;
      if (copy_length != 0 &&
          !address_space_.Write(destination, transformed.data(),
                                copy_length)) {
        return finish(set_syscall_error(EFAULT));
      }
      const uint32_t terminator = 0;
      address_space_.WriteU32(destination + copy_length, terminator);
    }
    return finish(set_result(static_cast<uint64_t>(length)));
  }
  if (name == "strxfrm_l" || name == "strxfrm") {
    const uint64_t destination = cpu.ReadX(0);
    const std::string source = read_string(cpu.ReadX(1));
    const size_t capacity =
        static_cast<size_t>(cpu.ReadX(name == "strxfrm" ? 2 : 3));
    std::vector<char> buffer(capacity + 1, '\0');
    const size_t length =
        ::strxfrm(buffer.data(), source.c_str(), capacity + 1);
    if (capacity != 0 && destination != 0) {
      const size_t copy_length = std::min(capacity, length + 1);
      if (!address_space_.Write(destination, buffer.data(), copy_length))
        return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(static_cast<uint64_t>(length)));
  }
  if (name == "utimensat") {
    GuestSyscallDispatcher::Arguments arguments{};
    for (size_t index = 0; index < arguments.size(); ++index) {
      arguments[index] = cpu.ReadX(static_cast<int>(index));
    }
    return finish(
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true));
  }
  if (name == "futimens") {
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), 0, cpu.ReadX(1), 0, 0, 0};
    return finish(
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true));
  }
  if (name == "futimes" || name == "futimesat") {
    const uint64_t fd = cpu.ReadX(0);
    const uint64_t path = name == "futimes" ? 0 : cpu.ReadX(1);
    const uint64_t timeval_address =
        name == "futimes" ? cpu.ReadX(1) : cpu.ReadX(2);
    uint64_t times = 0;
    if (timeval_address != 0) {
      if (!address_space_.IsReadable(timeval_address, 32)) {
        return finish(set_syscall_error(EFAULT));
      }
      times = AllocateGuest(32, 8, error);
      if (times == 0)
        return finish(set_syscall_error(ENOMEM));
      for (size_t index = 0; index < 2; ++index) {
        uint64_t seconds = 0;
        uint64_t microseconds = 0;
        address_space_.ReadU64(timeval_address + index * 16, &seconds);
        address_space_.ReadU64(timeval_address + index * 16 + 8, &microseconds);
        if (static_cast<int64_t>(microseconds) < 0 || microseconds >= 1000000) {
          ReleaseGuestAllocation(times);
          return finish(set_syscall_error(EINVAL));
        }
        address_space_.WriteU64(times + index * 16, seconds);
        address_space_.WriteU64(times + index * 16 + 8, microseconds * 1000);
      }
    }
    GuestSyscallDispatcher::Arguments arguments{fd, path, times, 0, 0, 0};
    const bool result =
        dispatch_syscall(syscall_numbers::kUtimensat, arguments, true);
    if (times != 0)
      ReleaseGuestAllocation(times);
    return finish(result);
  }
#if defined(__ANDROID__)
  if (name == "gethostbyname") {
    const std::string host_name = read_string(cpu.ReadX(0));
    ::hostent *host = ::gethostbyname(host_name.c_str());
    if (host == nullptr) return finish(set_result(0));
    const uint64_t name_address = AllocateGuestString(host->h_name, error);
    const uint64_t aliases_address =
        AllocateGuest(sizeof(void *) * 2, sizeof(void *), error);
    uint64_t address_count = 0;
    if (host->h_addr_list != nullptr) {
      while (host->h_addr_list[address_count] != nullptr) ++address_count;
    }
    const size_t entry_size =
        host->h_length > 0 ? static_cast<size_t>(host->h_length) : 4;
    const uint64_t address_block =
        AllocateGuest(std::max<size_t>(entry_size * address_count, 1), 4, error);
    const uint64_t address_list =
        AllocateGuest((address_count + 1) * sizeof(void *), sizeof(void *), error);
    const uint64_t hostent_address =
        AllocateGuest(sizeof(::hostent), sizeof(void *), error);
    if (name_address == 0 || aliases_address == 0 || address_block == 0 ||
        address_list == 0 || hostent_address == 0) {
      return finish(set_syscall_error(ENOMEM));
    }
    address_space_.WriteU64(aliases_address, 0);
    for (uint64_t index = 0; index < address_count; ++index) {
      address_space_.Write(address_block + index * entry_size,
                           host->h_addr_list[index], entry_size);
      address_space_.WriteU64(address_list + index * sizeof(void *),
                              address_block + index * entry_size);
    }
    address_space_.WriteU64(address_list + address_count * sizeof(void *), 0);
    address_space_.WriteU64(hostent_address + offsetof(::hostent, h_name),
                            name_address);
    address_space_.WriteU64(hostent_address + offsetof(::hostent, h_aliases),
                            aliases_address);
    address_space_.WriteU32(hostent_address + offsetof(::hostent, h_addrtype),
                            static_cast<uint32_t>(host->h_addrtype));
    address_space_.WriteU32(hostent_address + offsetof(::hostent, h_length),
                            static_cast<uint32_t>(host->h_length));
    address_space_.WriteU64(hostent_address + offsetof(::hostent, h_addr_list),
                            address_list);
    return finish(set_result(hostent_address));
  }
  if (name == "gethostbyname_r") {
    const std::string host_name = read_string(cpu.ReadX(0));
    const uint64_t ret_address = cpu.ReadX(1);
    const uint64_t result_out = cpu.ReadX(4);
    const uint64_t herrno_out = cpu.ReadX(5);
    struct ::hostent host_result {};
    struct ::hostent *host = nullptr;
    char host_buffer[4096] = {};
    int host_error = 0;
    const int rc = ::gethostbyname_r(host_name.c_str(), &host_result,
                                     host_buffer, sizeof(host_buffer),
                                     &host, &host_error);
    if (herrno_out != 0)
      address_space_.WriteU32(herrno_out, static_cast<uint32_t>(host_error));
    if (rc != 0 || host == nullptr) {
      if (result_out != 0) address_space_.WriteU64(result_out, 0);
      return finish(set_result(static_cast<uint64_t>(rc)));
    }
    const uint64_t name_address = AllocateGuestString(host->h_name, error);
    const uint64_t aliases_address =
        AllocateGuest(sizeof(void *) * 2, sizeof(void *), error);
    uint64_t address_count = 0;
    if (host->h_addr_list != nullptr) {
      while (host->h_addr_list[address_count] != nullptr) ++address_count;
    }
    const size_t entry_size =
        host->h_length > 0 ? static_cast<size_t>(host->h_length) : 4;
    const uint64_t address_block =
        AllocateGuest(std::max<size_t>(entry_size * address_count, 1), 4, error);
    const uint64_t address_list =
        AllocateGuest((address_count + 1) * sizeof(void *), sizeof(void *), error);
    if (name_address == 0 || aliases_address == 0 || address_block == 0 ||
        address_list == 0 || ret_address == 0) {
      if (result_out != 0) address_space_.WriteU64(result_out, 0);
      return finish(set_syscall_error(ENOMEM));
    }
    address_space_.WriteU64(aliases_address, 0);
    for (uint64_t index = 0; index < address_count; ++index) {
      address_space_.Write(address_block + index * entry_size,
                           host->h_addr_list[index], entry_size);
      address_space_.WriteU64(address_list + index * sizeof(void *),
                              address_block + index * entry_size);
    }
    address_space_.WriteU64(address_list + address_count * sizeof(void *), 0);
    address_space_.WriteU64(ret_address + offsetof(::hostent, h_name),
                            name_address);
    address_space_.WriteU64(ret_address + offsetof(::hostent, h_aliases),
                            aliases_address);
    address_space_.WriteU32(ret_address + offsetof(::hostent, h_addrtype),
                            static_cast<uint32_t>(host->h_addrtype));
    address_space_.WriteU32(ret_address + offsetof(::hostent, h_length),
                            static_cast<uint32_t>(host->h_length));
    address_space_.WriteU64(ret_address + offsetof(::hostent, h_addr_list),
                            address_list);
    if (result_out != 0) address_space_.WriteU64(result_out, ret_address);
    return finish(set_result(0));
  }
  if (name == "gethostname") {
    const uint64_t buffer = cpu.ReadX(0);
    const uint64_t length = cpu.ReadX(1);
    if (length == 0) return finish(set_syscall_error(EINVAL));
    if (buffer == 0 || !address_space_.IsWritable(buffer, length))
      return finish(set_syscall_error(EFAULT));
    char host_name[256] = {};
    if (::gethostname(host_name, sizeof(host_name)) != 0)
      return finish(set_syscall_error(errno == 0 ? EIO : errno));
    host_name[sizeof(host_name) - 1] = '\0';
    const size_t copied = std::min<size_t>(std::strlen(host_name) + 1, length);
    address_space_.Write(buffer, host_name, copied);
    return finish(set_result(0));
  }
  if (name == "asctime_r") {
    const uint64_t tm_address = cpu.ReadX(0);
    const uint64_t buffer = cpu.ReadX(1);
    if (tm_address == 0 || buffer == 0 ||
        !address_space_.IsWritable(buffer, 26))
      return finish(set_result(0));
    struct tm guest_tm {};
    if (!address_space_.Read(tm_address, &guest_tm, sizeof(guest_tm)))
      return finish(set_result(0));
    char text[64] = {};
    if (::asctime_r(&guest_tm, text) == nullptr)
      return finish(set_result(0));
    const size_t length = std::strlen(text) + 1;
    if (!address_space_.Write(buffer, text, length))
      return finish(set_result(0));
    return finish(set_result(buffer));
  }
  if (name == "getpwuid_r") {
    const uid_t uid = static_cast<uid_t>(cpu.ReadX(0));
    const uint64_t pwd_address = cpu.ReadX(1);
    const uint64_t result_out = cpu.ReadX(4);
    struct ::passwd pwd_result {};
    struct ::passwd *pwd = nullptr;
    std::vector<char> buffer(1024);
    const int rc = ::getpwuid_r(uid, &pwd_result, buffer.data(), buffer.size(),
                                &pwd);
    if (rc != 0 || pwd == nullptr) {
      if (result_out != 0) address_space_.WriteU64(result_out, 0);
      return finish(set_result(static_cast<uint64_t>(rc)));
    }
    const uint64_t name_address =
        AllocateGuestString(pwd->pw_name != nullptr ? pwd->pw_name : "", error);
    const uint64_t passwd_address = AllocateGuestString(
        pwd->pw_passwd != nullptr ? pwd->pw_passwd : "", error);
    const uint64_t gecos_address =
        AllocateGuestString(pwd->pw_gecos != nullptr ? pwd->pw_gecos : "", error);
    const uint64_t dir_address =
        AllocateGuestString(pwd->pw_dir != nullptr ? pwd->pw_dir : "", error);
    const uint64_t shell_address = AllocateGuestString(
        pwd->pw_shell != nullptr ? pwd->pw_shell : "", error);
    if (name_address == 0 || passwd_address == 0 || gecos_address == 0 ||
        dir_address == 0 || shell_address == 0 || pwd_address == 0) {
      if (result_out != 0) address_space_.WriteU64(result_out, 0);
      return finish(set_syscall_error(ENOMEM));
    }
    address_space_.WriteU64(pwd_address + offsetof(struct ::passwd, pw_name),
                            name_address);
    address_space_.WriteU64(pwd_address + offsetof(struct ::passwd, pw_passwd),
                            passwd_address);
    address_space_.WriteU32(pwd_address + offsetof(struct ::passwd, pw_uid),
                            static_cast<uint32_t>(pwd->pw_uid));
    address_space_.WriteU32(pwd_address + offsetof(struct ::passwd, pw_gid),
                            static_cast<uint32_t>(pwd->pw_gid));
    address_space_.WriteU64(pwd_address + offsetof(struct ::passwd, pw_gecos),
                            gecos_address);
    address_space_.WriteU64(pwd_address + offsetof(struct ::passwd, pw_dir),
                            dir_address);
    address_space_.WriteU64(pwd_address + offsetof(struct ::passwd, pw_shell),
                            shell_address);
    if (result_out != 0) address_space_.WriteU64(result_out, pwd_address);
    return finish(set_result(0));
  }
  if (name == "eventfd_read") {
    const uint64_t guest_fd = cpu.ReadX(0);
    const uint64_t value_out = cpu.ReadX(1);
    const GuestSyscallResult duplicated = syscalls_->DuplicateHostFd(guest_fd);
    if (duplicated.error != 0)
      return finish(set_syscall_error(duplicated.error));
    errno = 0;
    eventfd_t value = 0;
    const int rc = ::eventfd_read(static_cast<int>(duplicated.value), &value);
    const int saved_errno = errno;
    ::close(static_cast<int>(duplicated.value));
    if (rc != 0)
      return finish(set_syscall_error(saved_errno == 0 ? EIO : saved_errno));
    if (value_out != 0) address_space_.WriteU64(value_out, value);
    return finish(set_result(0));
  }
  if (name == "eventfd_write") {
    const uint64_t guest_fd = cpu.ReadX(0);
    const uint64_t value = cpu.ReadX(1);
    const GuestSyscallResult duplicated = syscalls_->DuplicateHostFd(guest_fd);
    if (duplicated.error != 0)
      return finish(set_syscall_error(duplicated.error));
    errno = 0;
    const int rc =
        ::eventfd_write(static_cast<int>(duplicated.value), value);
    const int saved_errno = errno;
    ::close(static_cast<int>(duplicated.value));
    if (rc != 0)
      return finish(set_syscall_error(saved_errno == 0 ? EIO : saved_errno));
    return finish(set_result(0));
  }
  if (name == "getprotobynumber" || name == "getprotobyname") {
    struct GuestProtoEntry {
      const char* name;
      int number;
    };
    static constexpr GuestProtoEntry kProtos[] = {
        {"ip", 0},        {"icmp", 1},        {"igmp", 2},
        {"ggp", 3},       {"tcp", 6},         {"egp", 8},
        {"pup", 12},      {"udp", 17},        {"idp", 22},
        {"ipv6", 41},     {"ipv6-route", 43}, {"ipv6-frag", 44},
        {"esp", 50},      {"ah", 51},         {"ipv6-icmp", 58},
        {"ipv6-nonxt", 59}, {"ipv6-opts", 60}, {"sctp", 132},
        {"udplite", 136}, {"mpls-in-ip", 137},
    };
    const GuestProtoEntry* matched = nullptr;
    if (name == "getprotobynumber") {
      const int proto = static_cast<int>(cpu.ReadX(0));
      for (const GuestProtoEntry& entry : kProtos) {
        if (entry.number == proto) {
          matched = &entry;
          break;
        }
      }
    } else {
      const std::string wanted = read_string(cpu.ReadX(0));
      for (const GuestProtoEntry& entry : kProtos) {
        if (wanted == entry.name) {
          matched = &entry;
          break;
        }
      }
    }
    if (matched == nullptr) return finish(set_result(0));
    const uint64_t name_address = AllocateGuestString(matched->name, error);
    const uint64_t aliases_address =
        AllocateGuest(sizeof(void*) * 2, sizeof(void*), error);
    const uint64_t protoent_address =
        AllocateGuest(24, sizeof(void*), error);
    if (name_address == 0 || aliases_address == 0 || protoent_address == 0) {
      return finish(set_syscall_error(ENOMEM));
    }
    address_space_.WriteU64(aliases_address, 0);
    address_space_.WriteU64(protoent_address, name_address);
    address_space_.WriteU64(protoent_address + 8, aliases_address);
    address_space_.WriteU32(protoent_address + 16,
                            static_cast<uint32_t>(matched->number));
    return finish(set_result(protoent_address));
  }
  if (name == "inet_addr") {
    const std::string text = read_string(cpu.ReadX(0));
    return finish(
        set_result(static_cast<uint64_t>(::inet_addr(text.c_str()))));
  }
  if (name == "inet_ntoa") {
    struct ::in_addr address {};
    address.s_addr = static_cast<in_addr_t>(cpu.ReadX(0));
    const char *text = ::inet_ntoa(address);
    if (text == nullptr) return finish(set_result(0));
    static std::mutex buffer_mutex;
    static std::map<NativeRuntime *, uint64_t> buffers;
    std::lock_guard<std::mutex> lock(buffer_mutex);
    uint64_t &buffer = buffers[&owner];
    if (buffer == 0) buffer = AllocateGuest(32, 1, error);
    if (buffer == 0) return finish(set_syscall_error(ENOMEM));
    address_space_.Write(buffer, text, std::strlen(text) + 1);
    return finish(set_result(buffer));
  }
  if (name == "if_indextoname") {
    const unsigned int index = static_cast<unsigned int>(cpu.ReadX(0));
    const uint64_t output = cpu.ReadX(1);
    if (output == 0 || !address_space_.IsWritable(output, IF_NAMESIZE))
      return finish(set_syscall_error(EFAULT));
    char buffer[IF_NAMESIZE] = {};
    if (::if_indextoname(index, buffer) == nullptr)
      return finish(set_syscall_error(errno == 0 ? ENXIO : errno));
    address_space_.Write(output, buffer, std::strlen(buffer) + 1);
    return finish(set_result(output));
  }
  if (name == "if_nametoindex") {
    const std::string interface_name = read_string(cpu.ReadX(0));
    const unsigned int index = ::if_nametoindex(interface_name.c_str());
    if (index == 0) return finish(set_syscall_error(ENXIO));
    return finish(set_result(index));
  }
  if (name == "fnmatch") {
    const std::string pattern = read_string(cpu.ReadX(0));
    const std::string text = read_string(cpu.ReadX(1));
    return finish(set_result(static_cast<uint64_t>(
        ::fnmatch(pattern.c_str(), text.c_str(), static_cast<int>(cpu.ReadX(2))))));
  }
  if (name == "lldiv" || name == "ldiv") {
    const int64_t dividend = static_cast<int64_t>(cpu.ReadX(0));
    const int64_t divisor = static_cast<int64_t>(cpu.ReadX(1));
    if (divisor == 0) {
      address_space_.WriteU32(threads_->ErrnoAddress(current_thread), EDOM);
      cpu.context().x[0] = 0;
      cpu.context().x[1] = 0;
      return finish(true);
    }
    const int64_t quotient = dividend / divisor;
    const int64_t remainder = dividend % divisor;
    cpu.context().x[0] = static_cast<uint64_t>(quotient);
    cpu.context().x[1] = static_cast<uint64_t>(remainder);
    return finish(true);
  }
  if (name == "sched_get_priority_max" || name == "sched_get_priority_min") {
    const int policy = static_cast<int>(cpu.ReadX(0));
    const int result = name == "sched_get_priority_max"
                           ? ::sched_get_priority_max(policy)
                           : ::sched_get_priority_min(policy);
    return finish(result < 0 ? set_syscall_error(errno)
                             : set_result(static_cast<uint64_t>(result)));
  }
  if (name == "slCreateEngine") {
    if (cpu.ReadX(0) != 0) {
      address_space_.WriteU64(cpu.ReadX(0), 0);
    }
    // SL_RESULT_FEATURE_UNSUPPORTED：nativevm 未桥接 OpenSLES 引擎。
    return finish(set_result(12));
  }
  if (name == "regcomp") {
    const std::string pattern = read_string(cpu.ReadX(1));
    ::regex_t compiled {};
    const int result = ::regcomp(&compiled, pattern.c_str(),
                                 static_cast<int>(cpu.ReadX(2)));
    if (result != 0) return finish(set_result(static_cast<uint64_t>(result)));
    address_space_.Write(cpu.ReadX(0), &compiled, sizeof(::regex_t));
    return finish(set_result(0));
  }
  if (name == "regexec") {
    ::regex_t compiled {};
    if (!address_space_.Read(cpu.ReadX(0), &compiled, sizeof(::regex_t)))
      return finish(set_syscall_error(EFAULT));
    const std::string text = read_string(cpu.ReadX(1));
    const size_t match_count = static_cast<size_t>(cpu.ReadX(2));
    std::vector<::regmatch_t> matches(match_count);
    const int result = ::regexec(&compiled, text.c_str(), match_count,
                                 match_count == 0 ? nullptr : matches.data(),
                                 static_cast<int>(cpu.ReadX(4)));
    if (result == 0 && match_count != 0 && cpu.ReadX(3) != 0) {
      address_space_.Write(cpu.ReadX(3), matches.data(),
                           match_count * sizeof(::regmatch_t));
    }
    return finish(set_result(static_cast<uint64_t>(result)));
  }
  if (name == "regfree") {
    ::regex_t compiled {};
    if (!address_space_.Read(cpu.ReadX(0), &compiled, sizeof(::regex_t)))
      return finish(set_syscall_error(EFAULT));
    ::regfree(&compiled);
    address_space_.Write(cpu.ReadX(0), &compiled, sizeof(::regex_t));
    return finish(set_result(0));
  }
  if (name == "__cmsg_nxthdr") {
    const uint64_t message = cpu.ReadX(0);
    const uint64_t current = cpu.ReadX(1);
    uint64_t control = 0;
    uint64_t control_length = 0;
    uint64_t current_length = 0;
    if (!address_space_.ReadU64(message + offsetof(::msghdr, msg_control),
                                &control) ||
        !address_space_.ReadU64(message + offsetof(::msghdr, msg_controllen),
                                &control_length) ||
        !address_space_.ReadU64(current, &current_length)) {
      return finish(set_result(0));
    }
    if (current_length < sizeof(::cmsghdr)) return finish(set_result(0));
    const uint64_t aligned = (current_length + 7u) & ~7ull;
    const uint64_t next = current + aligned;
    if (next < current || control == 0 || next > control + control_length ||
        aligned > control + control_length - current ||
        control + control_length - next < sizeof(::cmsghdr)) {
      return finish(set_result(0));
    }
    return finish(set_result(next));
  }
  if (name == "compressBound") {
    return finish(set_result(::compressBound(
        static_cast<uLong>(cpu.ReadX(0)))));
  }
  if (name == "zlibCompileFlags") {
    return finish(set_result(::zlibCompileFlags()));
  }
  if (name == "compress" || name == "uncompress" || name == "compress2") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t destination_length_address = cpu.ReadX(1);
    const uint64_t source = cpu.ReadX(2);
    const size_t source_length = static_cast<size_t>(cpu.ReadX(3));
    const int level = name == "compress2" ? static_cast<int>(cpu.ReadX(4)) : Z_DEFAULT_COMPRESSION;
    uint64_t destination_capacity = 0;
    if (!address_space_.ReadU64(destination_length_address,
                                &destination_capacity) ||
        destination_capacity == 0) {
      return finish(set_syscall_error(EINVAL));
    }
    std::vector<uint8_t> source_bytes(source_length);
    std::vector<uint8_t> destination_bytes(destination_capacity);
    if (source_length != 0 &&
        !address_space_.Read(source, source_bytes.data(), source_length)) {
      return finish(set_syscall_error(EFAULT));
    }
    uLongf output_length = static_cast<uLongf>(destination_capacity);
    const int result =
        name == "compress"
            ? ::compress(destination_bytes.data(), &output_length,
                         source_bytes.data(), source_length)
            : name == "compress2"
                  ? ::compress2(destination_bytes.data(), &output_length,
                                source_bytes.data(), source_length, level)
                  : ::uncompress(destination_bytes.data(), &output_length,
                                 source_bytes.data(), source_length);
    if (result == Z_OK) {
      if (output_length > destination_capacity ||
          !address_space_.Write(destination, destination_bytes.data(),
                                output_length)) {
        return finish(set_syscall_error(EFAULT));
      }
      address_space_.WriteU64(destination_length_address, output_length);
    }
    return finish(set_result(static_cast<int64_t>(result)));
  }
  if (name == "gzopen" || name == "gzclose" || name == "gzread" ||
      name == "gzgets" || name == "gzputs" || name == "gzeof" ||
      name == "gzrewind") {
    // zlib gzip 文件 API：gzFile 是宿主不透明句柄，返回 guest 侧递增 token，
    // 避免把宿主地址泄漏给 guest；读写缓冲区经 address_space_ 拷贝。
    static std::mutex gz_mutex;
    static std::map<uint64_t, ::gzFile> gz_handles;
    static uint64_t next_gz_token = 0x7a0000001ull;
    auto lookup_gz = [&](uint64_t token) -> ::gzFile {
      auto it = gz_handles.find(token);
      return it == gz_handles.end() ? nullptr : it->second;
    };
    if (name == "gzopen") {
      const std::string guest_path = read_string(cpu.ReadX(0));
      const std::string mode = read_string(cpu.ReadX(1));
      std::string host_path;
      const bool write_access =
          mode.find_first_of("wa+") != std::string::npos;
      const int path_error =
          ResolveHostPath(kGuestAtFdcwd, guest_path, true, write_access,
                          &host_path);
      if (path_error != 0) {
        set_syscall_error(path_error);
        return finish(set_result(0));
      }
      errno = 0;
      ::gzFile gz = ::gzopen(host_path.c_str(), mode.c_str());
      if (gz == nullptr) {
        const int saved_errno = errno == 0 ? EIO : errno;
        set_syscall_error(saved_errno);
        return finish(set_result(0));
      }
      std::lock_guard<std::mutex> lock(gz_mutex);
      const uint64_t token = next_gz_token++;
      gz_handles[token] = gz;
      return finish(set_result(token));
    }
    if (name == "gzclose") {
      const uint64_t token = cpu.ReadX(0);
      std::lock_guard<std::mutex> lock(gz_mutex);
      ::gzFile gz = lookup_gz(token);
      if (gz == nullptr) return finish(set_result(static_cast<uint64_t>(-1)));
      const int result = ::gzclose(gz);
      gz_handles.erase(token);
      return finish(set_result(static_cast<int64_t>(result)));
    }
    if (name == "gzread") {
      const uint64_t token = cpu.ReadX(0);
      const uint64_t guest_buffer = cpu.ReadX(1);
      const uint64_t length = cpu.ReadX(2);
      if (length == 0) return finish(set_result(0));
      if (length > (1ull << 30) || guest_buffer == 0)
        return finish(set_result(static_cast<uint64_t>(-1)));
      std::lock_guard<std::mutex> lock(gz_mutex);
      ::gzFile gz = lookup_gz(token);
      if (gz == nullptr) return finish(set_result(static_cast<uint64_t>(-1)));
      std::vector<uint8_t> buffer(static_cast<size_t>(length));
      const int n = ::gzread(gz, buffer.data(),
                             static_cast<unsigned int>(length));
      if (n > 0 &&
          !address_space_.Write(guest_buffer, buffer.data(),
                                static_cast<size_t>(n))) {
        return finish(set_result(static_cast<uint64_t>(-1)));
      }
      return finish(set_result(static_cast<int64_t>(n)));
    }
    if (name == "gzgets") {
      const uint64_t token = cpu.ReadX(0);
      const uint64_t guest_buffer = cpu.ReadX(1);
      const int length = static_cast<int>(cpu.ReadX(2));
      if (length <= 0 || guest_buffer == 0)
        return finish(set_result(0));
      std::lock_guard<std::mutex> lock(gz_mutex);
      ::gzFile gz = lookup_gz(token);
      if (gz == nullptr) return finish(set_result(0));
      std::vector<char> buffer(static_cast<size_t>(length));
      char *result = ::gzgets(gz, buffer.data(), length);
      if (result == nullptr) return finish(set_result(0));
      const size_t n = ::strnlen(buffer.data(), static_cast<size_t>(length));
      if (!address_space_.Write(guest_buffer, buffer.data(), n + 1))
        return finish(set_result(0));
      return finish(set_result(guest_buffer));
    }
    if (name == "gzputs") {
      const uint64_t token = cpu.ReadX(0);
      const std::string text = read_string(cpu.ReadX(1));
      std::lock_guard<std::mutex> lock(gz_mutex);
      ::gzFile gz = lookup_gz(token);
      if (gz == nullptr) return finish(set_result(static_cast<uint64_t>(-1)));
      return finish(set_result(static_cast<int64_t>(::gzputs(gz, text.c_str()))));
    }
    if (name == "gzeof") {
      const uint64_t token = cpu.ReadX(0);
      std::lock_guard<std::mutex> lock(gz_mutex);
      ::gzFile gz = lookup_gz(token);
      if (gz == nullptr) return finish(set_result(0));
      return finish(set_result(static_cast<int64_t>(::gzeof(gz))));
    }
    // gzrewind
    const uint64_t token = cpu.ReadX(0);
    std::lock_guard<std::mutex> lock(gz_mutex);
    ::gzFile gz = lookup_gz(token);
    if (gz == nullptr) return finish(set_result(static_cast<uint64_t>(-1)));
    return finish(set_result(static_cast<int64_t>(::gzrewind(gz))));
  }
  {
    struct GuestZlibState {
      ::z_stream stream {};
      uint64_t message_address = 0;
      ::gz_header header {};
      uint64_t header_address = 0;
    };
    static std::mutex zlib_mutex;
    static std::map<std::pair<NativeRuntime *, uint64_t>,
                    std::unique_ptr<GuestZlibState>>
        zlib_states;
    if (name == "deflateBound") {
      const uint64_t stream_address = cpu.ReadX(0);
      const uint64_t source_length = cpu.ReadX(1);
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto found = zlib_states.find({&owner, stream_address});
      if (found == zlib_states.end()) {
        return finish(set_result(static_cast<uint64_t>(0)));
      }
      return finish(set_result(static_cast<uint64_t>(
          ::deflateBound(&found->second->stream,
                         static_cast<uLong>(source_length)))));
    }
    if (name == "inflateInit_" || name == "inflateInit2_" ||
        name == "deflateInit_" || name == "deflateInit2_") {
      const uint64_t stream_address = cpu.ReadX(0);
      const bool is_deflate = name.rfind("deflate", 0) == 0;
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto state = std::make_unique<GuestZlibState>();
      int result = Z_OK;
      if (is_deflate) {
        const int level = static_cast<int>(cpu.ReadX(1));
        if (name == "deflateInit_") {
          result = ::deflateInit_(&state->stream, level, ZLIB_VERSION,
                                  sizeof(::z_stream));
        } else {
          const int method = static_cast<int>(cpu.ReadX(2));
          const int window_bits = static_cast<int>(cpu.ReadX(3));
          const int mem_level = static_cast<int>(cpu.ReadX(4));
          const int strategy = static_cast<int>(cpu.ReadX(5));
          result = ::deflateInit2_(&state->stream, level, method, window_bits,
                                   mem_level, strategy, ZLIB_VERSION,
                                   sizeof(::z_stream));
        }
      } else {
        const int window_bits =
            name == "inflateInit2_" ? static_cast<int>(cpu.ReadX(1)) : MAX_WBITS;
        result = ::inflateInit2_(&state->stream, window_bits, ZLIB_VERSION,
                                 sizeof(::z_stream));
      }
      if (result != Z_OK) return finish(set_result(static_cast<int64_t>(result)));
      zlib_states[{&owner, stream_address}] = std::move(state);
      // zlib 语义：init 不清 next_in/avail_in/next_out/avail_out（调用方可能先赋值），
      // 只重置 total_in/total_out/msg/state/data_type/adler/reserved。
      address_space_.WriteU64(stream_address + 16, 0);
      address_space_.WriteU64(stream_address + 40, 0);
      address_space_.WriteU64(stream_address + 48, 0);
      address_space_.WriteU64(stream_address + 56, 1);
      address_space_.WriteU32(stream_address + 88, 2);
      address_space_.WriteU64(stream_address + 96, 0);
      address_space_.WriteU64(stream_address + 104, 0);
      return finish(set_result(0));
    }
    if (name == "deflateSetDictionary") {
      const uint64_t stream_address = cpu.ReadX(0);
      const uint64_t dictionary = cpu.ReadX(1);
      const uInt length = static_cast<uInt>(cpu.ReadX(2));
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto entry = zlib_states.find({&owner, stream_address});
      if (entry == zlib_states.end()) return finish(set_result(Z_DATA_ERROR));
      const int result = ::deflateSetDictionary(
          &entry->second->stream,
          reinterpret_cast<const Bytef*>(dictionary), length);
      return finish(set_result(static_cast<int64_t>(result)));
    }
    if (name == "inflateSetDictionary") {
      const uint64_t stream_address = cpu.ReadX(0);
      const uint64_t dictionary = cpu.ReadX(1);
      const uInt length = static_cast<uInt>(cpu.ReadX(2));
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto entry = zlib_states.find({&owner, stream_address});
      if (entry == zlib_states.end()) return finish(set_result(Z_DATA_ERROR));
      const int result = ::inflateSetDictionary(
          &entry->second->stream,
          reinterpret_cast<const Bytef*>(dictionary), length);
      return finish(set_result(static_cast<int64_t>(result)));
    }
    if (name == "inflateReset" || name == "deflateReset" ||
        name == "inflateReset2" || name == "deflateReset2") {
      const uint64_t stream_address = cpu.ReadX(0);
      const int window_bits = static_cast<int>(cpu.ReadX(1));
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto entry = zlib_states.find({&owner, stream_address});
      if (entry == zlib_states.end()) return finish(set_result(Z_DATA_ERROR));
      int result = Z_DATA_ERROR;
      if (name == "inflateReset") {
        result = ::inflateReset(&entry->second->stream);
      } else if (name == "deflateReset") {
        result = ::deflateReset(&entry->second->stream);
      } else if (name == "inflateReset2") {
        result = ::inflateReset2(&entry->second->stream, window_bits);
      } else {
        result = ::deflateReset(&entry->second->stream);
      }
      if (result == Z_OK) {
        address_space_.WriteU64(stream_address + 16, 0);
        address_space_.WriteU64(stream_address + 40, 0);
      }
      return finish(set_result(static_cast<int64_t>(result)));
    }
    if (name == "deflateSetHeader") {
      const uint64_t stream_address = cpu.ReadX(0);
      const uint64_t header_address = cpu.ReadX(1);
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto entry = zlib_states.find({&owner, stream_address});
      if (entry == zlib_states.end()) return finish(set_result(Z_DATA_ERROR));
      GuestZlibState &state = *entry->second;
      if (header_address == 0 ||
          !address_space_.Read(header_address, &state.header,
                               sizeof(state.header))) {
        return finish(set_result(Z_STREAM_ERROR));
      }
      state.header_address = header_address;
      const int result = ::deflateSetHeader(&state.stream, &state.header);
      return finish(set_result(static_cast<int64_t>(result)));
    }
    if (name == "inflateEnd" || name == "deflateEnd") {
      const uint64_t stream_address = cpu.ReadX(0);
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto entry = zlib_states.find({&owner, stream_address});
      if (entry == zlib_states.end()) return finish(set_result(Z_DATA_ERROR));
      const int result = name == "inflateEnd"
                             ? ::inflateEnd(&entry->second->stream)
                             : ::deflateEnd(&entry->second->stream);
      zlib_states.erase(entry);
      address_space_.WriteU64(stream_address + 56, 0);
      address_space_.WriteU64(stream_address + 48, 0);
      return finish(set_result(static_cast<int64_t>(result)));
    }
    if (name == "inflate" || name == "deflate") {
      const uint64_t stream_address = cpu.ReadX(0);
      const int flush = static_cast<int>(cpu.ReadX(1));
      std::lock_guard<std::mutex> lock(zlib_mutex);
      auto entry = zlib_states.find({&owner, stream_address});
      if (entry == zlib_states.end()) return finish(set_result(Z_DATA_ERROR));
      GuestZlibState &state = *entry->second;
      uint64_t next_in = 0;
      uint64_t next_out = 0;
      uint32_t avail_in = 0;
      uint32_t avail_out = 0;
      const bool r0 = address_space_.ReadU64(stream_address + 0, &next_in);
      const bool r1 = address_space_.ReadU32(stream_address + 8, &avail_in);
      const bool r2 = address_space_.ReadU64(stream_address + 24, &next_out);
      const bool r3 = address_space_.ReadU32(stream_address + 32, &avail_out);
      NESTVM_ZLOG("inflate enter stream=0x%llx next_in=0x%llx avail_in=%u next_out=0x%llx avail_out=%u ok=%d%d%d%d flush=%d hstate=%p za=%p zf=%p",
                 (unsigned long long)stream_address,
                 (unsigned long long)next_in, avail_in,
                 (unsigned long long)next_out, avail_out,
                 r0, r1, r2, r3, flush,
                 state.stream.state, (void*)state.stream.zalloc,
                 (void*)state.stream.zfree);
      if (!r0 || !r1 || !r2 || !r3) {
        return finish(set_result(Z_STREAM_ERROR));
      }
      std::vector<uint8_t> input(avail_in == 0 ? 1 : avail_in);
      std::vector<uint8_t> output(avail_out == 0 ? 1 : avail_out);
      if (avail_in != 0 &&
          !address_space_.Read(next_in, input.data(), avail_in)) {
        NESTVM_ZLOG("inflate input read failed 0x%llx/%u", (unsigned long long)next_in, avail_in);
        return finish(set_result(Z_STREAM_ERROR));
      }
      state.stream.next_in = input.data();
      state.stream.avail_in = avail_in;
      state.stream.next_out = output.data();
      state.stream.avail_out = avail_out;
      const int result = name == "inflate" ? ::inflate(&state.stream, flush)
                                           : ::deflate(&state.stream, flush);
      const uint32_t consumed = avail_in - state.stream.avail_in;
      const uint32_t produced = avail_out - state.stream.avail_out;
      NESTVM_ZLOG("inflate result=%d host incoming=%u consumed=%u produced=%u msg=%s",
                 result, avail_in, consumed, produced,
                 state.stream.msg != nullptr ? state.stream.msg : "-");
      if (result == 1 && produced > 0x100000) {
        FILE* dump = std::fopen("/data/data/com.nestvm.host/files/jg_inflate.bin", "wb");
        if (dump != nullptr) {
          std::fwrite(output.data(), 1, produced, dump);
          std::fclose(dump);
        }
      }
      if (produced != 0 &&
          !address_space_.Write(next_out, output.data(), produced)) {
        return finish(set_result(Z_STREAM_ERROR));
      }
      address_space_.WriteU64(stream_address + 0, next_in + consumed);
      address_space_.WriteU32(stream_address + 8, state.stream.avail_in);
      address_space_.WriteU64(stream_address + 24, next_out + produced);
      address_space_.WriteU32(stream_address + 32, state.stream.avail_out);
      address_space_.WriteU64(stream_address + 16, state.stream.total_in);
      address_space_.WriteU64(stream_address + 40, state.stream.total_out);
      address_space_.WriteU32(stream_address + 88, state.stream.data_type);
      address_space_.WriteU64(stream_address + 96, state.stream.adler);
      if (name == "deflate" && state.header_address != 0) {
        address_space_.Write(state.header_address, &state.header,
                             sizeof(state.header));
      }
      if (state.stream.msg != nullptr) {
        if (state.message_address == 0) {
          state.message_address = AllocateGuestString(state.stream.msg, error);
        }
        address_space_.WriteU64(stream_address + 48, state.message_address);
      }
      return finish(set_result(static_cast<int64_t>(result)));
    }
  }
  if (name == "__system_property_set") {
    const std::string key = read_string(cpu.ReadX(0));
    const std::string value = read_string(cpu.ReadX(1));
#if defined(__ANDROID__)
    errno = 0;
    const int result = ::__system_property_set(key.c_str(), value.c_str());
    if (result != 0) {
      const int saved_errno = errno;
      if (saved_errno != 0)
        return finish(set_syscall_error(saved_errno));
      return finish(set_result(static_cast<uint64_t>(static_cast<int64_t>(result))));
    }
    return finish(set_result(0));
#else
    return finish(set_result(static_cast<uint64_t>(-1LL)));
#endif
  }
  if (name == "__system_property_foreach") {
    const uint64_t guest_callback = cpu.ReadX(0);
    const uint64_t cookie = cpu.ReadX(1);
    if (guest_callback == 0) {
      errno = EINVAL;
      return finish(set_syscall_error(EINVAL));
    }
#if defined(__ANDROID__)
    static thread_local std::vector<std::pair<std::string, std::string>>
        *collector = nullptr;
    std::vector<std::pair<std::string, std::string>> properties;
    collector = &properties;
    auto collect = [](const prop_info *pi, void *) {
      if (pi == nullptr || collector == nullptr) return;
      ::__system_property_read_callback(
          pi,
          [](void *, const char *name, const char *value, uint32_t) {
            if (collector != nullptr && name != nullptr && value != nullptr) {
              collector->emplace_back(name, value);
            }
          },
          nullptr);
    };
    ::__system_property_foreach(collect, nullptr);
    collector = nullptr;
    for (const auto &entry : properties) {
      const uint64_t info = AllocateGuest(32, 8, error);
      const uint64_t name_address = AllocateGuestString(entry.first, error);
      const uint64_t value_address = AllocateGuestString(entry.second, error);
      if (info == 0 || name_address == 0 || value_address == 0 ||
          !address_space_.WriteU64(info, name_address) ||
          !address_space_.WriteU64(info + 8, value_address)) {
        if (error != nullptr)
          *error = "nativevm: __system_property_foreach allocation failed";
        return finish(false);
      }
      A64CallResult result =
          cpu.CallNested(guest_callback, {info, cookie});
      if (!result.ok) {
        if (error != nullptr) {
          *error = "nativevm: __system_property_foreach callback failed";
          if (!result.error.empty()) *error += ": " + result.error;
        }
        return finish(false);
      }
    }
    return finish(set_result(0));
#else
    return finish(set_result(static_cast<uint64_t>(-1LL)));
#endif
  }
  if (name == "__system_property_find") {
    const std::string key = read_string(cpu.ReadX(0));
    uint64_t result = 0;
#if defined(__ANDROID__)
    char value[PROP_VALUE_MAX] = {};
    if (::__system_property_get(key.c_str(), value) > 0) {
      static std::mutex prop_mutex;
      static std::map<std::pair<NativeRuntime *, std::string>, uint64_t> prop_cache;
      std::lock_guard<std::mutex> lock(prop_mutex);
      auto found = prop_cache.find({&owner, key});
      if (found != prop_cache.end()) {
        result = found->second;
      } else {
        const uint64_t info = AllocateGuest(32, 8, error);
        const uint64_t name_address = AllocateGuestString(key, error);
        const uint64_t value_address = AllocateGuestString(value, error);
        if (info != 0 && name_address != 0 && value_address != 0 &&
            address_space_.WriteU64(info, name_address) &&
            address_space_.WriteU64(info + 8, value_address)) {
          prop_cache[{&owner, key}] = info;
          result = info;
        } else {
          if (info != 0) ReleaseGuestAllocation(info);
          if (name_address != 0) ReleaseGuestAllocation(name_address);
          if (value_address != 0) ReleaseGuestAllocation(value_address);
        }
      }
    }
#endif
    return finish(set_result(result));
  }
  if (name == "__system_property_read_callback") {
    const uint64_t info = cpu.ReadX(0);
    const uint64_t callback = cpu.ReadX(1);
    const uint64_t cookie = cpu.ReadX(2);
    if (info != 0 && callback != 0) {
      uint64_t name_address = 0;
      uint64_t value_address = 0;
      if (address_space_.ReadU64(info, &name_address) &&
          address_space_.ReadU64(info + 8, &value_address)) {
        A64CallResult result =
            cpu.CallNested(callback, {name_address, value_address, 0, cookie});
        if (!result.ok) {
          if (error != nullptr) {
            *error = "nativevm: __system_property_read_callback failed";
            if (!result.error.empty()) *error += ": " + result.error;
          }
          return finish(false);
        }
      }
    }
    return finish(set_result(0));
  }
  if (name == "__system_property_read") {
    const uint64_t info = cpu.ReadX(0);
    const uint64_t name_out = cpu.ReadX(1);
    const uint64_t value_out = cpu.ReadX(2);
    uint64_t name_address = 0;
    uint64_t value_address = 0;
    if (info == 0 || !address_space_.ReadU64(info, &name_address) ||
        !address_space_.ReadU64(info + 8, &value_address)) {
      return finish(set_result(static_cast<uint64_t>(-1)));
    }
    const std::string prop_name = read_string(name_address);
    const std::string prop_value = read_string(value_address);
    // bionic __system_property_read 按传统契约截断：name 最多 PROP_NAME_MAX-1=31
    // 字节，value 最多 PROP_VALUE_MAX-1=91 字节。模拟器上存在超长属性
    // ro.boot.qemu.adb.pubkey(712B)，直接全量 strcpy 会写穿 guest 固定 348B
    // 缓冲（属性采集类组件曾导致约 60% 运行随机堆损坏 SIGSEGV）。
    const std::string name_clamped = prop_name.substr(0, 31);
    const std::string value_clamped = prop_value.substr(0, 91);
    if (name_out != 0 &&
        !address_space_.Write(name_out, name_clamped.c_str(),
                              name_clamped.size() + 1)) {
      return finish(set_result(static_cast<uint64_t>(-1)));
    }
    if (value_out != 0 &&
        !address_space_.Write(value_out, value_clamped.c_str(),
                              value_clamped.size() + 1)) {
      return finish(set_result(static_cast<uint64_t>(-1)));
    }
    return finish(set_result(prop_value.size()));
  }
  if (name == "ALooper_pollOnce") {
    const int timeout_ms = static_cast<int>(cpu.ReadX(0));
    const uint64_t out_fd_addr = cpu.ReadX(1);
    const uint64_t out_events_addr = cpu.ReadX(2);
    const uint64_t out_data_addr = cpu.ReadX(3);
    int out_fd = -1;
    int out_events = 0;
    void *out_data = nullptr;
    // 宿主 ::ALooper_pollOnce(-1) 会永久睡在宿主 epoll_wait 上，无法被 guest
    // 线程取消路径唤醒（实测部分会话收尾场景卡死）。这里改为
    // <=50ms 分片轮询，片间检查本 guest 线程取消标志；取消时返回
    // ALOOPER_POLL_WAKE 让控制流回到 A64 执行循环完成线程退栈。
    const bool cancellable = current_thread != nullptr;
    int result = 0;
    bool canceled = false;
    if (timeout_ms == 0) {
      result = ::ALooper_pollOnce(0, &out_fd, &out_events, &out_data);
    } else {
      const auto start = std::chrono::steady_clock::now();
      for (;;) {
        int wait_ms = 50;
        if (timeout_ms > 0) {
          const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::steady_clock::now() - start)
                                      .count();
          const long long remaining = timeout_ms - elapsed_ms;
          if (remaining <= 0) {
            result = -3;  // ALOOPER_POLL_TIMEOUT
            break;
          }
          wait_ms = static_cast<int>(std::min<long long>(50, remaining));
        }
        result = ::ALooper_pollOnce(wait_ms, &out_fd, &out_events, &out_data);
        if (cancellable && current_thread->should_cancel_at_point()) {
          canceled = true;
          break;
        }
        if (result != -3 /* ALOOPER_POLL_TIMEOUT */) break;
      }
    }
    if (canceled) {
      out_fd = -1;
      out_events = 0;
      out_data = nullptr;
      result = 1;  // ALOOPER_POLL_WAKE
    } else if (out_fd >= 0) {
      // 宿主 ALooper 返回的是宿主 fd，投影回 guest fd 号。
      const uint64_t guest_fd = syscalls_->GuestFdForHostFd(out_fd);
      if (guest_fd != UINT64_MAX) out_fd = static_cast<int>(guest_fd);
    }
    if (out_fd_addr != 0 && address_space_.IsWritable(out_fd_addr, 4))
      address_space_.WriteU32(out_fd_addr, static_cast<uint32_t>(out_fd));
    if (out_events_addr != 0 && address_space_.IsWritable(out_events_addr, 4))
      address_space_.WriteU32(out_events_addr, static_cast<uint32_t>(out_events));
    if (out_data_addr != 0 && address_space_.IsWritable(out_data_addr, 8))
      address_space_.WriteU64(out_data_addr, reinterpret_cast<uint64_t>(out_data));
    return finish(set_result(static_cast<int64_t>(result)));
  }
  if (name == "ALooper_prepare") {
    return finish(set_result(reinterpret_cast<uint64_t>(
        ALooper_prepare(static_cast<int>(cpu.ReadX(0))))));
  }
  if (name == "AChoreographer_postFrameCallback") {
    return finish(set_result(0));
  }
  if (name == "AChoreographer_getInstance") {
    return finish(set_result(reinterpret_cast<uint64_t>(::AChoreographer_getInstance())));
  }
  if (name == "ALooper_wake") {
    ::ALooper_wake(reinterpret_cast<ALooper*>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "ALooper_forThread") {
    return finish(set_result(reinterpret_cast<uint64_t>(::ALooper_forThread())));
  }
  if (name == "fesetenv" || name == "fegetenv" ||
      name == "feclearexcept" || name == "feraiseexcept" ||
      name == "fetestexcept") {
    return finish(set_result(0));
  }
  if (name == "_Exit") {
    // guest 进程级 _Exit：AOSP 语义为终止调用进程且不返回。单进程 VM 中不能
    // 直接终止宿主，记录后返回 0 让调用方继续走错误收尾路径。
    __android_log_print(ANDROID_LOG_INFO, "NestVmNative",
                        "_Exit(%llu) ignored in guest runtime",
                        (unsigned long long)cpu.ReadX(0));
    return finish(set_result(0));
  }
  if (name == "ALooper_acquire") {
    ALooper_acquire(reinterpret_cast<ALooper *>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "ALooper_release") {
    ALooper_release(reinterpret_cast<ALooper *>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "ALooper_addFd") {
    ALooper *looper = reinterpret_cast<ALooper *>(cpu.ReadX(0));
    const int guest_fd = static_cast<int>(cpu.ReadX(1));
    const int ident = static_cast<int>(cpu.ReadX(2));
    const int events = static_cast<int>(cpu.ReadX(3));
    ALooper_callbackFunc guest_cb =
        reinterpret_cast<ALooper_callbackFunc>(cpu.ReadX(4));
    void *guest_data = reinterpret_cast<void *>(cpu.ReadX(5));
    const int host_fd = guest_fd >= 0 ? syscalls_->HostFd(guest_fd) : -1;
    if (guest_fd >= 0 && host_fd < 0) {
      errno = EBADF;
      return finish(set_result(static_cast<uint64_t>(-1)));
    }
    GuestALooperReg *reg = new GuestALooperReg{
        looper, guest_fd, host_fd, guest_cb, guest_data};
    const int rc = ::ALooper_addFd(
        looper, host_fd, ident, events,
        guest_cb != nullptr ? GuestALooperTrampoline : nullptr, reg);
    if (rc < 0) {
      delete reg;
    } else {
      std::lock_guard<std::mutex> lock(g_guest_alooper_mutex);
      auto key = std::make_pair(reinterpret_cast<uintptr_t>(looper), guest_fd);
      auto old = g_guest_alooper_regs.find(key);
      if (old != g_guest_alooper_regs.end()) {
        delete old->second;
        old->second = reg;
      } else {
        g_guest_alooper_regs.emplace(key, reg);
      }
    }
    return finish(set_result(static_cast<uint64_t>(rc)));
  }
  if (name == "ALooper_removeFd") {
    ALooper *looper = reinterpret_cast<ALooper *>(cpu.ReadX(0));
    const int guest_fd = static_cast<int>(cpu.ReadX(1));
    int host_fd = guest_fd >= 0 ? syscalls_->HostFd(guest_fd) : -1;
    {
      std::lock_guard<std::mutex> lock(g_guest_alooper_mutex);
      auto key = std::make_pair(reinterpret_cast<uintptr_t>(looper), guest_fd);
      auto it = g_guest_alooper_regs.find(key);
      if (it != g_guest_alooper_regs.end()) {
        host_fd = it->second->host_fd;
        delete it->second;
        g_guest_alooper_regs.erase(it);
      }
    }
    return finish(set_result(static_cast<uint64_t>(
        host_fd >= 0 ? ALooper_removeFd(looper, host_fd) : -1)));
  }
  if (name == "android_fdsan_exchange_owner_tag") {
    // 不要转发到宿主 libc：guest 的 fd 编号与宿主 fd 表并不隔离，
    // 宿主 fdsan 会把 guest 的标签操作作用在宿主自己的 fd 上并触发 SIGABRT。
    // fdsan 仅是调试所有权检查；guest 侧按无主标签返回即可。
    return finish(set_result(0));
  }
  if (name == "__ctype_get_mb_cur_max") {
    return finish(set_result(__ctype_get_mb_cur_max()));
  }
  if (name == "setvbuf") {
    // 仅做兼容：缓冲策略由 guest 自己管理（stdio 封装在宿主持有真实 FILE*）。
    return finish(set_result(0));
  }
  if (name == "mallinfo") {
    // struct mallinfo（10 个 int，40 字节）由 arm64 AAPCS 通过 x8 间接返回。
    const uint64_t out = cpu.ReadX(8);
    if (out != 0) {
      for (int i = 0; i < 10; ++i) address_space_.WriteU32(out + i * 4, 0);
    }
    return finish(set_result(out));
  }
  if (name == "execvp") {
    return finish(set_syscall_error(ENOENT));
  }
  if (name == "wctype") {
    std::string cls, err;
    if (!ReadGuestCString(address_space_, cpu.ReadX(0), 32, &cls, &err)) {
      return finish(set_result(0));
    }
    int id = 0;
    if (cls == "alnum") id = 1;
    else if (cls == "alpha") id = 2;
    else if (cls == "blank") id = 3;
    else if (cls == "cntrl") id = 4;
    else if (cls == "digit") id = 5;
    else if (cls == "graph") id = 6;
    else if (cls == "lower") id = 7;
    else if (cls == "print") id = 8;
    else if (cls == "punct") id = 9;
    else if (cls == "space") id = 10;
    else if (cls == "upper") id = 11;
    else if (cls == "xdigit") id = 12;
    return finish(set_result(static_cast<uint64_t>(id)));
  }
  if (name == "iswctype") {
    const std::wint_t wc = static_cast<std::wint_t>(cpu.ReadX(0));
    const uint64_t id = cpu.ReadX(1);
    int r = 0;
    switch (id) {
      case 1: r = std::iswalnum(wc); break;
      case 2: r = std::iswalpha(wc); break;
      case 3: r = std::iswblank(wc); break;
      case 4: r = std::iswcntrl(wc); break;
      case 5: r = std::iswdigit(wc); break;
      case 6: r = std::iswgraph(wc); break;
      case 7: r = std::iswlower(wc); break;
      case 8: r = std::iswprint(wc); break;
      case 9: r = std::iswpunct(wc); break;
      case 10: r = std::iswspace(wc); break;
      case 11: r = std::iswupper(wc); break;
      case 12: r = std::iswxdigit(wc); break;
      default: r = 0; break;
    }
    return finish(set_result(r != 0 ? 1u : 0u));
  }
  if (name == "wcsftime") {
    return finish(set_result(0));
  }
  if (name == "__FD_SET_chk" || name == "__FD_CLR_chk" ||
      name == "__FD_ISSET_chk") {
    const int fd = static_cast<int>(cpu.ReadX(0));
    const uint64_t set = cpu.ReadX(1);
    const size_t set_size = static_cast<size_t>(cpu.ReadX(2));
    if (fd < 0 || static_cast<size_t>(fd) >= set_size * 8 ||
        (name == "__FD_ISSET_chk"
             ? !address_space_.IsReadable(set, set_size)
             : !address_space_.IsWritable(set, set_size))) {
      return finish(set_syscall_error(EINVAL));
    }
    uint8_t byte = 0;
    if (!address_space_.ReadU8(set + static_cast<size_t>(fd) / 8, &byte)) {
      return finish(set_syscall_error(EFAULT));
    }
    const uint8_t mask = static_cast<uint8_t>(1u << (fd & 7));
    if (name == "__FD_ISSET_chk")
      return finish(set_result((byte & mask) != 0));
    const uint8_t value = name == "__FD_SET_chk"
                              ? static_cast<uint8_t>(byte | mask)
                              : static_cast<uint8_t>(byte & ~mask);
    return finish(
        address_space_.WriteU8(set + static_cast<size_t>(fd) / 8, value)
            ? set_result(0)
            : set_syscall_error(EFAULT));
  }
#endif

  return true;
}

} // namespace nestvm::nativevm
