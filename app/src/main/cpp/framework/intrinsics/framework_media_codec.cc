// android.media.MediaCodec 宿主桥接（libmediandk AMediaCodec / AMediaFormat）：
// guest 侧 ExoPlayer 等 Java 解码链在 VM 内执行，编解码本体走宿主平台
// MediaCodec，解码帧直接输出到宿主 TextureView 注册的 ANativeWindow。
// 无宿主窗口（占位 Surface / 音频）时保持与 AOSP 一致的缓冲/状态语义。
#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "core/builtins_api/common.h"
#include "core/builtins_api/builtins.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/lib_object_factory.h"
#include "core/object_access.h"
#include "core/runtime_state.h"
#include "core/virtual_invoke.h"
#include "framework/input/ui_bridge_input.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/view_snapshot.h"

struct ANativeWindow;

#if defined(__ANDROID__)
#include <android/log.h>
#include <dlfcn.h>
#endif

namespace nestvm::runtime {
using namespace object_access;

namespace {

constexpr int32_t kColorFormatSurface = 0x7F000789;
constexpr int32_t kInfoTryAgainLater = -1;

#if defined(__ANDROID__)
struct HostBufferInfo {
  int32_t offset;
  int32_t size;
  int64_t presentationTimeUs;
  uint32_t flags;
};

struct HostCodecApi {
  void* (*createDecoderByType)(const char*) = nullptr;
  void* (*createCodecByName)(const char*) = nullptr;
  void* (*formatNew)() = nullptr;
  void (*formatDelete)(void*) = nullptr;
  void (*formatSetString)(void*, const char*, const char*) = nullptr;
  void (*formatSetInt32)(void*, const char*, int32_t) = nullptr;
  void (*formatSetInt64)(void*, const char*, int64_t) = nullptr;
  void (*formatSetFloat)(void*, const char*, float) = nullptr;
  void (*formatSetBuffer)(void*, const char*, const void*, size_t) = nullptr;
  int (*configure)(void*, void*, void*, void*, uint32_t) = nullptr;
  int (*start)(void*) = nullptr;
  int (*stop)(void*) = nullptr;
  int (*flush)(void*) = nullptr;
  int (*deleteCodec)(void*) = nullptr;
  uint8_t* (*getInputBuffer)(void*, size_t, size_t*) = nullptr;
  int (*queueInputBuffer)(void*, size_t, size_t, size_t, int64_t, uint32_t) = nullptr;
  ssize_t (*dequeueInputBuffer)(void*, int64_t) = nullptr;
  ssize_t (*dequeueOutputBuffer)(void*, HostBufferInfo*, int64_t) = nullptr;
  uint8_t* (*getOutputBuffer)(void*, size_t, size_t*) = nullptr;
  int (*releaseOutputBuffer)(void*, size_t, bool) = nullptr;
  int (*releaseOutputBufferAtTime)(void*, size_t, int64_t) = nullptr;
  int (*setOutputSurface)(void*, void*) = nullptr;
  void* (*getOutputFormat)(void*) = nullptr;
  int (*setVideoScalingMode)(void*, int) = nullptr;

  bool valid() const {
    return createDecoderByType != nullptr && formatNew != nullptr &&
           configure != nullptr && start != nullptr && stop != nullptr &&
           flush != nullptr && deleteCodec != nullptr &&
           getInputBuffer != nullptr && queueInputBuffer != nullptr &&
           dequeueInputBuffer != nullptr && dequeueOutputBuffer != nullptr &&
           getOutputBuffer != nullptr && releaseOutputBuffer != nullptr;
  }
};

HostCodecApi& HostApi() {
  static HostCodecApi api = [] {
    HostCodecApi a;
    void* lib = ::dlopen("libmediandk.so", RTLD_NOW | RTLD_LOCAL);
    if (lib == nullptr) return a;
#define NESTVM_MC(field, symbol) \
  a.field = reinterpret_cast<decltype(a.field)>(::dlsym(lib, symbol))
    NESTVM_MC(createDecoderByType, "AMediaCodec_createDecoderByType");
    NESTVM_MC(createCodecByName, "AMediaCodec_createCodecByName");
    NESTVM_MC(formatNew, "AMediaFormat_new");
    NESTVM_MC(formatDelete, "AMediaFormat_delete");
    NESTVM_MC(formatSetString, "AMediaFormat_setString");
    NESTVM_MC(formatSetInt32, "AMediaFormat_setInt32");
    NESTVM_MC(formatSetInt64, "AMediaFormat_setInt64");
    NESTVM_MC(formatSetFloat, "AMediaFormat_setFloat");
    NESTVM_MC(formatSetBuffer, "AMediaFormat_setBuffer");
    NESTVM_MC(configure, "AMediaCodec_configure");
    NESTVM_MC(start, "AMediaCodec_start");
    NESTVM_MC(stop, "AMediaCodec_stop");
    NESTVM_MC(flush, "AMediaCodec_flush");
    NESTVM_MC(deleteCodec, "AMediaCodec_delete");
    NESTVM_MC(getInputBuffer, "AMediaCodec_getInputBuffer");
    NESTVM_MC(queueInputBuffer, "AMediaCodec_queueInputBuffer");
    NESTVM_MC(dequeueInputBuffer, "AMediaCodec_dequeueInputBuffer");
    NESTVM_MC(dequeueOutputBuffer, "AMediaCodec_dequeueOutputBuffer");
    NESTVM_MC(getOutputBuffer, "AMediaCodec_getOutputBuffer");
    NESTVM_MC(releaseOutputBuffer, "AMediaCodec_releaseOutputBuffer");
    NESTVM_MC(releaseOutputBufferAtTime, "AMediaCodec_releaseOutputBufferAtTime");
    NESTVM_MC(setOutputSurface, "AMediaCodec_setOutputSurface");
    NESTVM_MC(getOutputFormat, "AMediaCodec_getOutputFormat");
    NESTVM_MC(setVideoScalingMode, "AMediaCodec_setVideoScalingMode");
#undef NESTVM_MC
    return a;
  }();
  return api;
}
#else
struct HostBufferInfo {
  int32_t offset;
  int32_t size;
  int64_t presentationTimeUs;
  uint32_t flags;
};
struct HostCodecApi {
  bool valid() const { return false; }
};
HostCodecApi& HostApi() {
  static HostCodecApi api;
  return api;
}
#endif

struct HostMediaCodec {
  std::mutex mu;
  std::string codec_name;
  bool configured = false;
  bool started = false;
  bool released = false;
  int32_t configure_flags = 0;
  void* host = nullptr;
  void* host_format = nullptr;
  VObject* pending_format = nullptr;  // pinned guest MediaFormat copy
  VObject* output_format = nullptr;   // pinned guest MediaFormat copy
  VObject* surface = nullptr;         // last guest Surface
  VObject* callback = nullptr;        // pinned MediaCodec.Callback (异步模式)
  VObject* callback_handler = nullptr;  // pinned Handler
  VObject* pump_event = nullptr;      // pinned VmHostCodecEvent 周期泵
  bool pump_active = false;
  std::set<int32_t> delivered_inputs;
  std::vector<uint8_t> dummy_input;
  // Android 要求同一 index 的 getInputBuffer/getOutputBuffer 返回同一
  // ByteBuffer 对象（ExoPlayer AudioSink 会用对象身份做断言）。
  std::unordered_map<int32_t, VObject*> input_buffers;
  std::unordered_map<int32_t, VObject*> output_buffers;
};

void ClearCachedBuffers(VMState& state, HostMediaCodec& st) {
  if (state.heap != nullptr) {
    for (auto& kv : st.input_buffers) {
      if (kv.second != nullptr) state.heap->Unpin(kv.second);
    }
    for (auto& kv : st.output_buffers) {
      if (kv.second != nullptr) state.heap->Unpin(kv.second);
    }
  }
  st.input_buffers.clear();
  st.output_buffers.clear();
}

VObject* CachedDirectBuffer(VMState& state, HostMediaCodec& st,
                            std::unordered_map<int32_t, VObject*>& cache,
                            int32_t index, uint8_t* ptr, size_t capacity,
                            Value* result) {
  VObject* buffer = nullptr;
  auto it = cache.find(index);
  if (it != cache.end()) {
    buffer = it->second;
    if (buffer != nullptr && ptr != nullptr && buffer->klass != nullptr) {
      if (VField* f = FindInstanceField(buffer->klass, "address")) {
        SetLField(buffer, f->offset,
                  static_cast<int64_t>(reinterpret_cast<uintptr_t>(ptr)));
      }
    }
  } else if (ptr != nullptr && capacity > 0) {
    bool bok = false;
    buffer = NewDirectByteBufferObject(
        state, static_cast<int64_t>(reinterpret_cast<uintptr_t>(ptr)),
        static_cast<int32_t>(capacity), &bok);
    if (!bok || buffer == nullptr) {
      state.ClearException();
      return nullptr;
    }
    cache[index] = buffer;
    if (state.heap != nullptr) state.heap->Pin(buffer);
    // MediaCodec 的输出/输入 ByteBuffer 按 Android 语义为原生小端序。
    if (buffer->klass != nullptr) {
      VField* order_field = FindInstanceField(buffer->klass, "byteOrder");
      VClass* byte_order = state.linker->FindClass("Ljava/nio/ByteOrder;");
      if (order_field != nullptr && byte_order != nullptr) {
        VField* le_field =
            object_access::FindStaticField(byte_order, "LITTLE_ENDIAN");
        if (le_field != nullptr && le_field->offset < byte_order->static_storage.size()) {
          ObjHeader* le = byte_order->static_storage[le_field->offset].ref;
          if (le != nullptr) SetRefField(buffer, order_field->offset, le);
        }
      }
    }
  }
  if (buffer != nullptr) result->ref = reinterpret_cast<ObjHeader*>(buffer);
  return buffer;
}

std::mutex& CodecMapMutex() {
  static std::mutex mu;
  return mu;
}

std::unordered_map<VObject*, std::shared_ptr<HostMediaCodec>>& CodecMap() {
  static std::unordered_map<VObject*, std::shared_ptr<HostMediaCodec>> map;
  return map;
}

std::shared_ptr<HostMediaCodec> FindCodec(VObject* self) {
  if (self == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(CodecMapMutex());
  auto it = CodecMap().find(self);
  return it == CodecMap().end() ? nullptr : it->second;
}

VObject* RefField(VObject* obj, const char* name) {
  if (obj == nullptr || obj->klass == nullptr) return nullptr;
  VField* f = FindInstanceField(obj->klass, name);
  return f == nullptr ? nullptr
                      : reinterpret_cast<VObject*>(GetRefField(obj, f->offset));
}

int32_t IntField(VObject* obj, const char* name, int32_t fallback = 0) {
  if (obj == nullptr || obj->klass == nullptr) return fallback;
  VField* f = FindInstanceField(obj->klass, name);
  return f == nullptr ? fallback : GetIField(obj, f->offset);
}

int64_t LongField(VObject* obj, const char* name, int64_t fallback = 0) {
  if (obj == nullptr || obj->klass == nullptr) return fallback;
  VField* f = FindInstanceField(obj->klass, name);
  return f == nullptr ? fallback : GetLField(obj, f->offset);
}

void SetIntField(VObject* obj, const char* name, int32_t value) {
  if (obj == nullptr || obj->klass == nullptr) return;
  VField* f = FindInstanceField(obj->klass, name);
  if (f != nullptr) SetIField(obj, f->offset, value);
}

void SetLongField(VObject* obj, const char* name, int64_t value) {
  if (obj == nullptr || obj->klass == nullptr) return;
  VField* f = FindInstanceField(obj->klass, name);
  if (f != nullptr) SetLField(obj, f->offset, value);
}

std::string StringFieldToUtf8(VObject* str) {
  if (str == nullptr || str->klass == nullptr) return "";
  return reinterpret_cast<VString*>(str)->ToModifiedUtf8();
}

// 读取 guest MediaFormat 的 map（HashMap）字段：head 链表遍历。
std::unordered_map<std::string, VObject*> MediaFormatEntries(VObject* format) {
  std::unordered_map<std::string, VObject*> entries;
  if (format == nullptr) return entries;
  VObject* map = RefField(format, "map");
  if (map == nullptr) return entries;
  VObject* node = RefField(map, "head");
  int guard = 0;
  while (node != nullptr && guard++ < 512) {
    VObject* key = RefField(node, "key");
    VObject* value = RefField(node, "value");
    if (key != nullptr && key->klass != nullptr &&
        key->klass->descriptor == "Ljava/lang/String;") {
      entries[StringFieldToUtf8(key)] = value;
    }
    node = RefField(node, "after");
  }
  return entries;
}

bool ReadMediaFormatString(VObject* format, const char* key, std::string* out) {
  auto entries = MediaFormatEntries(format);
  auto it = entries.find(key);
  if (it == entries.end() || it->second == nullptr) return false;
  VObject* value = it->second;
  if (value->klass == nullptr || value->klass->descriptor != "Ljava/lang/String;") {
    return false;
  }
  *out = StringFieldToUtf8(value);
  return true;
}

// ByteBuffer（Heap/Direct）取出连续字节窗口。
bool ByteBufferBytes(VObject* buffer, const uint8_t** data, size_t* length) {
  if (buffer == nullptr || buffer->klass == nullptr) return false;
  const std::string& desc = buffer->klass->descriptor;
  if (desc.find("ByteBuffer;") == std::string::npos) return false;
  int32_t position = IntField(buffer, "position", 0);
  int32_t limit = IntField(buffer, "limit", 0);
  if (position < 0) position = 0;
  if (limit < position) limit = position;
  VField* hb_field = FindInstanceField(buffer->klass, "hb");
  VObject* hb = hb_field == nullptr
                    ? nullptr
                    : reinterpret_cast<VObject*>(GetRefField(buffer, hb_field->offset));
  if (hb != nullptr && hb->klass != nullptr &&
      hb->klass->descriptor == "[B") {
    VArray* arr = reinterpret_cast<VArray*>(hb);
    int32_t base = IntField(buffer, "offset", 0);
    int64_t start = static_cast<int64_t>(base) + position;
    int64_t end = static_cast<int64_t>(base) + limit;
    if (start < 0 || end > arr->length || start > end) return false;
    *data = arr->data() + start;
    *length = static_cast<size_t>(end - start);
    return true;
  }
  int64_t address = LongField(buffer, "address", 0);
  if (address == 0) return false;
  *data = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(address) +
                                           static_cast<size_t>(position));
  *length = static_cast<size_t>(limit - position);
  return true;
}

#if defined(__ANDROID__)
void CopyGuestFormatToHost(VMState& state, VObject* guest_format,
                           HostCodecApi& api, void* host_format) {
  (void)state;
  auto entries = MediaFormatEntries(guest_format);
  for (const auto& item : entries) {
    const std::string& key = item.first;
    VObject* value = item.second;
    if (value == nullptr || value->klass == nullptr) continue;
    const std::string& desc = value->klass->descriptor;
    if (desc == "Ljava/lang/String;") {
      const std::string text = StringFieldToUtf8(value);
      if (api.formatSetString != nullptr)
        api.formatSetString(host_format, key.c_str(), text.c_str());
    } else if (desc == "Ljava/lang/Integer;") {
      if (api.formatSetInt32 != nullptr)
        api.formatSetInt32(host_format, key.c_str(),
                           IntField(value, "value", 0));
    } else if (desc == "Ljava/lang/Long;") {
      if (api.formatSetInt64 != nullptr)
        api.formatSetInt64(host_format, key.c_str(),
                           LongField(value, "value", 0));
    } else if (desc == "Ljava/lang/Float;") {
      int32_t bits = IntField(value, "value", 0);
      float f = 0.0f;
      std::memcpy(&f, &bits, sizeof(f));
      if (api.formatSetFloat != nullptr)
        api.formatSetFloat(host_format, key.c_str(), f);
    } else if (desc.find("ByteBuffer;") != std::string::npos) {
      const uint8_t* bytes = nullptr;
      size_t length = 0;
      if (ByteBufferBytes(value, &bytes, &length) && api.formatSetBuffer != nullptr) {
        api.formatSetBuffer(host_format, key.c_str(), bytes, length);
      }
    }
  }
}
#endif

ANativeWindow* ResolveGuestSurfaceWindow(VMState& state, VObject* guest_surface) {
  if (guest_surface == nullptr) return nullptr;
  ANativeWindow* window = nullptr;
  VObject* texture = nullptr;
  if (guest_surface->klass != nullptr &&
      guest_surface->klass->descriptor == "Landroid/view/Surface;") {
    const uint32_t surface_id = nestvm::framework::GuestStableObjectId(state, guest_surface);
    window = reinterpret_cast<ANativeWindow*>(
        nestvm::bridge::FindExternalNativeWindow(surface_id));
    texture = RefField(guest_surface, "mSurfaceTexture");
    if (window == nullptr && texture != nullptr) {
      const uint32_t texture_id = nestvm::framework::GuestStableObjectId(state, texture);
      window = reinterpret_cast<ANativeWindow*>(
          nestvm::bridge::FindExternalNativeWindow(texture_id));
    }
  } else if (guest_surface->klass != nullptr &&
             guest_surface->klass->descriptor ==
                 "Landroid/graphics/SurfaceTexture;") {
    texture = guest_surface;
    const uint32_t texture_id = nestvm::framework::GuestStableObjectId(state, texture);
    window = reinterpret_cast<ANativeWindow*>(
        nestvm::bridge::FindExternalNativeWindow(texture_id));
  }
  if (window != nullptr) {
    state.guest.render.egl_external_surface_objects.insert(guest_surface);
    if (texture != nullptr) {
      state.guest.render.egl_external_surface_objects.insert(texture);
    }
    RequestGuestLayout(state);
  }
  return window;
}

void ReleaseHostLocked(HostMediaCodec& state) {
  HostCodecApi& api = HostApi();
  if (state.host != nullptr) {
    if (state.started && api.stop != nullptr) api.stop(state.host);
    if (api.deleteCodec != nullptr) api.deleteCodec(state.host);
    state.host = nullptr;
  }
  if (state.host_format != nullptr) {
    if (api.formatDelete != nullptr) api.formatDelete(state.host_format);
    state.host_format = nullptr;
  }
  state.configured = false;
  state.started = false;
}

// 创建宿主解码器并 configure；guest_surface 可为空（音频）。无可用宿主窗口
// 的视频解码器保持未配置状态，等 setOutputSurface 带来真实宿主 TextureView。
bool EnsureHostConfigured(VMState& state, HostMediaCodec& st,
                          VObject* guest_format, VObject* guest_surface,
                          int32_t flags) {
#if defined(__ANDROID__)
  if (st.host != nullptr) return true;
  HostCodecApi& api = HostApi();
  if (!api.valid() || guest_format == nullptr) return false;
  std::string mime;
  ReadMediaFormatString(guest_format, "mime", &mime);
  if (mime.empty()) return false;
  ANativeWindow* window = ResolveGuestSurfaceWindow(state, guest_surface);
  const bool is_video = mime.rfind("video/", 0) == 0;
  if (is_video && window == nullptr) {
    // PlaceholderSurface / 尚未就绪的 TextureView：延迟到真实 Surface 到达。
    return false;
  }
  void* codec = nullptr;
  if (!st.codec_name.empty() && api.createCodecByName != nullptr) {
    codec = api.createCodecByName(st.codec_name.c_str());
  }
  if (codec == nullptr) codec = api.createDecoderByType(mime.c_str());
  if (codec == nullptr) {
    __android_log_print(ANDROID_LOG_WARN, "NestVmMediaCodec",
                        "create decoder failed mime=%s name=%s", mime.c_str(),
                        st.codec_name.c_str());
    return false;
  }
  void* format = api.formatNew();
  if (format == nullptr) {
    api.deleteCodec(codec);
    return false;
  }
  if (api.formatSetString != nullptr)
    api.formatSetString(format, "mime", mime.c_str());
  CopyGuestFormatToHost(state, guest_format, api, format);
  int status = api.configure(codec, format,
                             is_video ? static_cast<void*>(window) : nullptr,
                             nullptr, static_cast<uint32_t>(flags));
  if (status != 0) {
    __android_log_print(ANDROID_LOG_WARN, "NestVmMediaCodec",
                        "configure failed mime=%s status=%d window=%p",
                        mime.c_str(), status, window);
    api.formatDelete(format);
    api.deleteCodec(codec);
    return false;
  }
  st.host = codec;
  st.host_format = format;
  st.configured = true;
  __android_log_print(ANDROID_LOG_INFO, "NestVmMediaCodec",
                      "configured mime=%s name=%s window=%p flags=%d",
                      mime.c_str(), st.codec_name.c_str(), window, flags);
  return true;
#else
  (void)state;
  (void)st;
  (void)guest_format;
  (void)guest_surface;
  (void)flags;
  return false;
#endif
}

VObject* CloneGuestFormat(VMState& state, VObject* format) {
  if (format == nullptr) return nullptr;
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader*>(format);
  bool ok = false;
  VObject* copy = NewLibObject(state, "Landroid/media/MediaFormat;",
                               {"Landroid/media/MediaFormat;"}, &arg, 1, &ok);
  if (!ok || copy == nullptr) {
    state.ClearException();
    return nullptr;
  }
  return copy;
}

void SetGuestFormatInt(VMState& state, VObject* format, const char* key, int32_t value) {
  if (format == nullptr) return;
  Value args[2] = {};
  std::u16string key16(key, key + std::strlen(key));
  args[0].ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(key16));
  args[1].i = value;
  Value out{};
  InvokeVirtualByName(state, format, "setInteger", {"Ljava/lang/String;", "I"}, "V",
                      args, 2, &out, {false, VirtualCallFailure::kReturnFalse, nullptr, nullptr});
  if (state.HasPendingException()) state.ClearException();
}

}  // namespace

namespace {

bool PostCodecPump(VMState& state, VObject* handler, VObject* pump,
                   int64_t delay_ms) {
  if (handler == nullptr || pump == nullptr) return false;
  Value args[2] = {};
  args[0].ref = reinterpret_cast<ObjHeader*>(pump);
  args[1].l = delay_ms;
  Value out{};
  InvokeVirtualByName(state, handler, "postDelayed",
                      {"Ljava/lang/Runnable;", "J"}, "Z", args, 2, &out,
                      {false, VirtualCallFailure::kReturnFalse, nullptr, nullptr});
  if (state.HasPendingException()) {
#if defined(__ANDROID__)
    ObjHeader* ex = state.pending_exception;
    __android_log_print(ANDROID_LOG_WARN, "NestVmMediaCodec",
                        "post pump failed ex=%s", ex && ex->klass ? ex->klass->descriptor.c_str() : "?");
#endif
    state.ClearException();
    return false;
  }
  return true;
}

bool InvokeCodecCallback(VMState& state, VObject* callback, const char* name,
                         std::vector<std::string> params, Value* args,
                         size_t count) {
  Value out{};
  bool invoked = InvokeVirtualByName(
      state, callback, name, std::move(params), "V", args, count, &out,
      {false, VirtualCallFailure::kReturnFalse, nullptr, nullptr});
  if (!invoked && !state.HasPendingException()) return false;
  if (state.HasPendingException()) {
#if defined(__ANDROID__)
    ObjHeader* ex = state.pending_exception;
    __android_log_print(ANDROID_LOG_WARN, "NestVmMediaCodec",
                        "callback %s failed ex=%s", name,
                        ex && ex->klass ? ex->klass->descriptor.c_str() : "?");
#endif
    state.ClearException();
    return false;
  }
  return true;
}

struct CodecOutputEvent {
  int32_t index;
  int32_t offset;
  int32_t size;
  int32_t flags;
  int64_t presentation_time_us;
};

}  // namespace

Value MediaCodecCreateByCodecName(VMState& state, VObject*, const Value* args,
                                  size_t n, bool* ok) {
  *ok = true;
  Value result{};
  if (n < 1 || args[0].ref == nullptr || state.linker == nullptr) return result;
  const std::string name = Mutf8Arg(args[0]);
  VClass* klass = state.linker->FindClass("Landroid/media/MediaCodec;");
  if (klass == nullptr) return result;
  VObject* object = state.linker->AllocObject(klass);
  if (object == nullptr) return result;
  if (VField* name_field = FindInstanceField(klass, "codecName")) {
    std::u16string value16(name.begin(), name.end());
    VString* str = state.linker->AllocString(value16);
    SetRefField(object, name_field->offset, reinterpret_cast<ObjHeader*>(str));
  }
  auto st = std::make_shared<HostMediaCodec>();
  st->codec_name = name;
  {
    std::lock_guard<std::mutex> lock(CodecMapMutex());
    CodecMap()[object] = st;
  }
  result.ref = reinterpret_cast<ObjHeader*>(object);
  return result;
}

Value MediaCodecConfigure(VMState& state, VObject* self, const Value* args,
                          size_t n, bool* ok) {
  *ok = true;
  if (n < 4) return Value{};
  auto st = FindCodec(self);
  if (!st) return Value{};
  std::lock_guard<std::mutex> lock(st->mu);
  ReleaseHostLocked(*st);
  VObject* format = args[0].ref == nullptr
                        ? nullptr
                        : reinterpret_cast<VObject*>(args[0].ref);
  VObject* surface = args[1].ref == nullptr
                         ? nullptr
                         : reinterpret_cast<VObject*>(args[1].ref);
  st->surface = surface;
  st->configure_flags = args[3].i;
  if (st->pending_format != nullptr && state.heap != nullptr) {
    state.heap->Unpin(st->pending_format);
  }
  st->pending_format = CloneGuestFormat(state, format);
  if (st->pending_format != nullptr && state.heap != nullptr) {
    state.heap->Pin(st->pending_format);
  }
  if (st->output_format != nullptr && state.heap != nullptr) {
    state.heap->Unpin(st->output_format);
    st->output_format = nullptr;
  }
  VObject* output_format = CloneGuestFormat(state, format);
  if (output_format != nullptr) {
    if (surface != nullptr) {
      SetGuestFormatInt(state, output_format, "color-format", kColorFormatSurface);
    }
    if (state.heap != nullptr) state.heap->Pin(output_format);
    st->output_format = output_format;
  }
  st->configured = true;
  st->started = false;
  VObject* source_format = st->pending_format != nullptr ? st->pending_format : format;
  EnsureHostConfigured(state, *st, source_format, surface, st->configure_flags);
  return Value{};
}

Value MediaCodecStart(VMState& state, VObject* self, const Value*, size_t,
                      bool* ok) {
  *ok = true;
  (void)state;
  auto st = FindCodec(self);
  if (!st) return Value{};
  VObject* handler = nullptr;
  VObject* pump = nullptr;
  {
    std::lock_guard<std::mutex> lock(st->mu);
    st->started = true;
    st->delivered_inputs.clear();
    if (st->host != nullptr) {
      HostCodecApi& api = HostApi();
      if (api.start != nullptr) api.start(st->host);
    }
    if (st->callback != nullptr && st->callback_handler != nullptr &&
        st->pump_event != nullptr && !st->pump_active) {
      st->pump_active = true;
      handler = st->callback_handler;
      pump = st->pump_event;
    }
  }
  if (handler != nullptr && pump != nullptr) {
    PostCodecPump(state, handler, pump, 0);
  }
  return Value{};
}

Value MediaCodecStop(VMState& state, VObject* self, const Value*, size_t,
                     bool* ok) {
  *ok = true;
  (void)state;
  auto st = FindCodec(self);
  if (!st) return Value{};
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->host != nullptr) {
    HostCodecApi& api = HostApi();
    if (api.stop != nullptr) api.stop(st->host);
  }
  st->started = false;
  st->pump_active = false;
  st->delivered_inputs.clear();
  ClearCachedBuffers(state, *st);
  return Value{};
}

Value MediaCodecFlush(VMState& state, VObject* self, const Value*, size_t,
                      bool* ok) {
  *ok = true;
  (void)state;
  auto st = FindCodec(self);
  if (!st) return Value{};
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->host != nullptr) {
    HostCodecApi& api = HostApi();
    if (api.flush != nullptr) api.flush(st->host);
  }
  st->delivered_inputs.clear();
  ClearCachedBuffers(state, *st);
  return Value{};
}

Value MediaCodecRelease(VMState& state, VObject* self, const Value*, size_t,
                        bool* ok) {
  *ok = true;
  std::shared_ptr<HostMediaCodec> st;
  {
    std::lock_guard<std::mutex> lock(CodecMapMutex());
    auto it = CodecMap().find(self);
    if (it == CodecMap().end()) return Value{};
    st = it->second;
    CodecMap().erase(it);
  }
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->released) return Value{};
  st->released = true;
  ReleaseHostLocked(*st);
  st->pump_active = false;
  st->delivered_inputs.clear();
  ClearCachedBuffers(state, *st);
  if (state.heap != nullptr) {
    if (st->pending_format != nullptr) state.heap->Unpin(st->pending_format);
    if (st->output_format != nullptr) state.heap->Unpin(st->output_format);
    if (st->callback != nullptr) state.heap->Unpin(st->callback);
    if (st->callback_handler != nullptr) state.heap->Unpin(st->callback_handler);
    if (st->pump_event != nullptr) state.heap->Unpin(st->pump_event);
  }
  st->pending_format = nullptr;
  st->output_format = nullptr;
  st->callback = nullptr;
  st->callback_handler = nullptr;
  st->pump_event = nullptr;
  return Value{};
}

Value MediaCodecDequeueInputBuffer(VMState& state, VObject* self,
                                   const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  result.i = kInfoTryAgainLater;
  (void)state;
  auto st = FindCodec(self);
  if (!st) return result;
  std::lock_guard<std::mutex> lock(st->mu);
  if (!st->started) return result;
  if (st->host == nullptr) {
    // 宿主无对应 codec 时保持同步缓冲模型可用：返回 0 号空输入槽。
    result.i = 0;
    return result;
  }
  HostCodecApi& api = HostApi();
  if (api.dequeueInputBuffer == nullptr) return result;
  result.i = static_cast<int32_t>(
      api.dequeueInputBuffer(st->host, n > 0 ? args[0].l : 0));
  return result;
}

Value MediaCodecGetInputBuffer(VMState& state, VObject* self,
                               const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  if (n < 1) return result;
  auto st = FindCodec(self);
  if (!st) return result;
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->host == nullptr) return result;
  HostCodecApi& api = HostApi();
  if (api.getInputBuffer == nullptr) return result;
  size_t size = 0;
  uint8_t* ptr = api.getInputBuffer(st->host, static_cast<size_t>(args[0].i), &size);
  if (ptr == nullptr || size == 0) return result;
  CachedDirectBuffer(state, *st, st->input_buffers, args[0].i, ptr, size,
                     &result);
  return result;
}

Value MediaCodecGetInputBuffers(VMState& state, VObject* self,
                               const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  auto st = FindCodec(self);
  if (!st || state.linker == nullptr) return result;
  VClass* arr_cls = state.linker->FindClass("[Ljava/nio/ByteBuffer;");
  if (arr_cls == nullptr) return result;
  std::lock_guard<std::mutex> lock(st->mu);
  VArray* arr = state.linker->AllocArray(arr_cls, 16);
  if (arr == nullptr) return result;
  if (st->host == nullptr) {
    if (st->dummy_input.empty()) st->dummy_input.resize(65536);
    Value one{};
    CachedDirectBuffer(state, *st, st->input_buffers, 0, st->dummy_input.data(),
                       st->dummy_input.size(), &one);
    if (one.ref != nullptr) arr->store_raw(0, reinterpret_cast<uintptr_t>(one.ref));
  } else {
    HostCodecApi& api = HostApi();
    if (api.getInputBuffer == nullptr) return result;
    for (int32_t i = 0; i < 16; i++) {
      size_t size = 0;
      uint8_t* ptr = api.getInputBuffer(st->host, static_cast<size_t>(i), &size);
      if (ptr == nullptr || size == 0) continue;
      Value one{};
      CachedDirectBuffer(state, *st, st->input_buffers, i, ptr, size, &one);
      if (one.ref != nullptr) arr->store_raw(i, reinterpret_cast<uintptr_t>(one.ref));
    }
  }
  result.ref = reinterpret_cast<ObjHeader*>(arr);
  return result;
}

Value MediaCodecQueueInputBuffer(VMState& state, VObject* self,
                                 const Value* args, size_t n, bool* ok) {
  *ok = true;
  (void)state;
  if (n < 5) return Value{};
  auto st = FindCodec(self);
  if (!st) return Value{};
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->host == nullptr || !st->started) return Value{};
  HostCodecApi& api = HostApi();
  if (api.queueInputBuffer != nullptr) {
    api.queueInputBuffer(st->host, static_cast<size_t>(args[0].i),
                         static_cast<size_t>(args[1].i),
                         static_cast<size_t>(args[2].i), args[3].l,
                         static_cast<uint32_t>(args[4].i));
  }
  st->delivered_inputs.erase(args[0].i);
  return Value{};
}

Value MediaCodecQueueSecureInputBuffer(VMState& state, VObject* self,
                                        const Value* args, size_t n, bool* ok) {
  if (n < 5) return Value{};
  // 明文流不含加密信息：按普通输入缓冲入队。
  Value forward[5] = {args[0], args[1], Value{}, args[3], args[4]};
  forward[2].i = 0;
  // size 由调用方在 offset 之后的实际缓冲长度决定；CryptoInfo 场景仅占位。
  return MediaCodecQueueInputBuffer(state, self, forward, 5, ok);
}

Value MediaCodecDequeueOutputBuffer(VMState& state, VObject* self,
                                    const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  result.i = kInfoTryAgainLater;
  (void)state;
  if (n < 1) return result;
  VObject* info_obj = args[0].ref == nullptr
                          ? nullptr
                          : reinterpret_cast<VObject*>(args[0].ref);
  const int64_t timeout_us = n > 1 ? args[1].l : 0;
  auto st = FindCodec(self);
  if (!st) return result;
  HostCodecApi& api = HostApi();
  int32_t index = kInfoTryAgainLater;
  HostBufferInfo info{};
  bool host_ready = false;
  {
    std::lock_guard<std::mutex> lock(st->mu);
    if (st->host != nullptr && st->started && api.dequeueOutputBuffer != nullptr) {
      host_ready = true;
      ssize_t got = api.dequeueOutputBuffer(st->host, &info, timeout_us);
      index = static_cast<int32_t>(got);
    }
  }
  if (!host_ready) {
    // 等待宿主窗口/解码器就绪：按 timeout 节流，避免占满播放线程。
    const int64_t wait_us = std::min<int64_t>(std::max<int64_t>(timeout_us, 2000), 8000);
    std::this_thread::sleep_for(std::chrono::microseconds(wait_us));
    result.i = kInfoTryAgainLater;
    return result;
  }
  if (index >= 0 && info_obj != nullptr) {
    SetIntField(info_obj, "offset", info.offset);
    SetIntField(info_obj, "size", info.size);
    SetLongField(info_obj, "presentationTimeUs", info.presentationTimeUs);
    SetIntField(info_obj, "flags", static_cast<int32_t>(info.flags));
  }
  result.i = index;
  return result;
}

Value MediaCodecGetOutputBuffer(VMState& state, VObject* self,
                                const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  if (n < 1) return result;
  auto st = FindCodec(self);
  if (!st) return result;
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->host == nullptr) return result;
  HostCodecApi& api = HostApi();
  if (api.getOutputBuffer == nullptr) return result;
  size_t size = 0;
  uint8_t* ptr = api.getOutputBuffer(st->host, static_cast<size_t>(args[0].i),
                                     &size);
  if (ptr == nullptr) return result;
  const size_t capacity = size > 0 ? size : 1;
  CachedDirectBuffer(state, *st, st->output_buffers, args[0].i, ptr,
                     capacity, &result);
  return result;
}

Value MediaCodecReleaseOutputBufferBool(VMState& state, VObject* self,
                                        const Value* args, size_t n, bool* ok) {
  *ok = true;
  (void)state;
  if (n < 2) return Value{};
  auto st = FindCodec(self);
  if (!st) return Value{};
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->host == nullptr) return Value{};
  HostCodecApi& api = HostApi();
  if (api.releaseOutputBuffer != nullptr) {
    api.releaseOutputBuffer(st->host, static_cast<size_t>(args[0].i),
                            args[1].i != 0);
  }
  return Value{};
}

Value MediaCodecReleaseOutputBufferTime(VMState& state, VObject* self,
                                        const Value* args, size_t n, bool* ok) {
  *ok = true;
  (void)state;
  if (n < 2) return Value{};
  auto st = FindCodec(self);
  if (!st) return Value{};
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->host == nullptr) return Value{};
  HostCodecApi& api = HostApi();
#if defined(__ANDROID__)
  if (api.releaseOutputBufferAtTime != nullptr) {
    api.releaseOutputBufferAtTime(st->host, static_cast<size_t>(args[0].i),
                                  args[1].l);
  } else if (api.releaseOutputBuffer != nullptr) {
    api.releaseOutputBuffer(st->host, static_cast<size_t>(args[0].i), true);
  }
#endif
  return Value{};
}

Value MediaCodecSetOutputSurface(VMState& state, VObject* self,
                                 const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  auto st = FindCodec(self);
  if (!st) return Value{};
  VObject* surface = args[0].ref == nullptr
                         ? nullptr
                         : reinterpret_cast<VObject*>(args[0].ref);
  VObject* post_handler = nullptr;
  VObject* post_pump = nullptr;
  {
    std::lock_guard<std::mutex> lock(st->mu);
    st->surface = surface;
    ANativeWindow* window = ResolveGuestSurfaceWindow(state, surface);
    if (st->host == nullptr) {
      if (st->configured && window != nullptr) {
        VObject* format = st->pending_format != nullptr ? st->pending_format : nullptr;
        if (EnsureHostConfigured(state, *st, format, surface, st->configure_flags) &&
            st->started) {
          HostCodecApi& api = HostApi();
          if (api.start != nullptr) api.start(st->host);
          // 真实 surface 晚于 start() 到达：宿主解码器此时才启动，必须补挂异步泵。
          if (st->callback != nullptr && st->callback_handler != nullptr &&
              st->pump_event != nullptr && !st->pump_active) {
            st->pump_active = true;
            post_handler = st->callback_handler;
            post_pump = st->pump_event;
          }
        }
      }
    } else {
#if defined(__ANDROID__)
      if (window != nullptr) {
        HostCodecApi& api = HostApi();
        if (api.setOutputSurface != nullptr) {
          int status = api.setOutputSurface(st->host, window);
          __android_log_print(ANDROID_LOG_INFO, "NestVmMediaCodec",
                              "setOutputSurface window=%p status=%d", window, status);
        }
      }
#else
      (void)window;
#endif
    }
  }
  if (post_handler != nullptr && post_pump != nullptr) {
    PostCodecPump(state, post_handler, post_pump, 0);
  }
  return Value{};
}

Value MediaCodecGetOutputFormat(VMState& state, VObject* self, const Value*,
                                size_t, bool* ok) {
  *ok = true;
  (void)state;
  Value result{};
  auto st = FindCodec(self);
  if (!st) return result;
  std::lock_guard<std::mutex> lock(st->mu);
  if (st->output_format != nullptr) {
    result.ref = reinterpret_cast<ObjHeader*>(st->output_format);
  } else if (st->pending_format != nullptr) {
    result.ref = reinterpret_cast<ObjHeader*>(st->pending_format);
  }
  return result;
}

Value MediaCodecSetVideoScalingMode(VMState& state, VObject* self,
                                    const Value* args, size_t n, bool* ok) {
  *ok = true;
  (void)state;
  if (n < 1) return Value{};
  auto st = FindCodec(self);
  if (!st) return Value{};
  std::lock_guard<std::mutex> lock(st->mu);
#if defined(__ANDROID__)
  HostCodecApi& api = HostApi();
  if (st->host != nullptr && api.setVideoScalingMode != nullptr) {
    api.setVideoScalingMode(st->host, args[0].i);
  }
#endif
  return Value{};
}

Value MediaCodecNoOp(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  return Value{};
}

Value MediaCodecSetCallback(VMState& state, VObject* self, const Value* args,
                            size_t n, bool* ok) {
  *ok = true;
  if (n < 2) return Value{};
  auto st = FindCodec(self);
  if (!st) return Value{};
  VObject* callback = args[0].ref == nullptr
                          ? nullptr
                          : reinterpret_cast<VObject*>(args[0].ref);
  VObject* handler = args[1].ref == nullptr
                         ? nullptr
                         : reinterpret_cast<VObject*>(args[1].ref);
  if (callback == nullptr || handler == nullptr) return Value{};
  bool bok = false;
  VObject* pump = NewLibObject(state, "Landroid/os/VmHostCodecEvent;", {},
                               nullptr, 0, &bok);
  if (!bok || pump == nullptr) {
    state.ClearException();
    return Value{};
  }
  if (VField* codec_field = FindInstanceField(pump->klass, "codec")) {
    SetRefField(pump, codec_field->offset, reinterpret_cast<ObjHeader*>(self));
  }
  SetIntField(pump, "kind", 0);
  bool should_post = false;
  {
    std::lock_guard<std::mutex> lock(st->mu);
    if (state.heap != nullptr) {
      if (st->callback != nullptr) state.heap->Unpin(st->callback);
      if (st->callback_handler != nullptr) state.heap->Unpin(st->callback_handler);
      if (st->pump_event != nullptr) state.heap->Unpin(st->pump_event);
      state.heap->Pin(callback);
      state.heap->Pin(handler);
      state.heap->Pin(pump);
    }
    st->callback = callback;
    st->callback_handler = handler;
    st->pump_event = pump;
    st->pump_active = false;
    if (st->started && !st->released) {
      st->pump_active = true;
      should_post = true;
    }
  }
  if (should_post) PostCodecPump(state, handler, pump, 0);
  return Value{};
}

// VmHostCodecEvent.run()：在 ExoPlayer callbackHandler 线程上拉取宿主编解码器
// 就绪的输入/输出缓冲并派发 MediaCodec.Callback，再自调度下一轮轮询。
Value VmHostCodecEventRun(VMState& state, VObject* self_event, const Value*,
                          size_t, bool* ok) {
  *ok = true;
  if (self_event == nullptr) return Value{};
  VObject* codec_obj = RefField(self_event, "codec");
  if (codec_obj == nullptr) return Value{};
  if (IntField(self_event, "kind", 0) != 0) return Value{};
  auto st = FindCodec(codec_obj);
  if (!st) return Value{};

  std::vector<int32_t> input_indices;
  std::vector<CodecOutputEvent> output_events;
  bool format_changed = false;
  VObject* callback = nullptr;
  VObject* handler = nullptr;
  VObject* pump = nullptr;
  VObject* out_format = nullptr;
  {
    std::lock_guard<std::mutex> lock(st->mu);
    if (st->pump_event != self_event) {
      st->pump_active = false;
      return Value{};
    }
    st->pump_active = false;
    if (st->released || !st->started || st->host == nullptr ||
        st->callback == nullptr) {
      return Value{};
    }
    callback = st->callback;
    handler = st->callback_handler;
    pump = st->pump_event;
    out_format = st->output_format;
    HostCodecApi& api = HostApi();
    if (api.dequeueInputBuffer != nullptr) {
      for (int i = 0; i < 16; ++i) {
        ssize_t idx = api.dequeueInputBuffer(st->host, 0);
        if (idx < 0) break;
        if (!st->delivered_inputs.insert(static_cast<int32_t>(idx)).second) break;
        input_indices.push_back(static_cast<int32_t>(idx));
      }
    }
    if (api.dequeueOutputBuffer != nullptr) {
      for (int i = 0; i < 16; ++i) {
        HostBufferInfo info{};
        ssize_t idx = api.dequeueOutputBuffer(st->host, &info, 0);
        if (idx == -2) {  // INFO_OUTPUT_FORMAT_CHANGED
          format_changed = true;
          continue;
        }
        if (idx == -3) continue;  // INFO_OUTPUT_BUFFERS_CHANGED
        if (idx < 0) break;
        CodecOutputEvent ev{};
        ev.index = static_cast<int32_t>(idx);
        ev.offset = info.offset;
        ev.size = info.size;
        ev.flags = static_cast<int32_t>(info.flags);
        ev.presentation_time_us = info.presentationTimeUs;
        output_events.push_back(ev);
      }
    }
  }

  Value codec_arg{};
  codec_arg.ref = reinterpret_cast<ObjHeader*>(codec_obj);
  if (callback != nullptr) {
    if (format_changed && out_format != nullptr) {
      Value fargs[2] = {codec_arg, Value{}};
      fargs[1].ref = reinterpret_cast<ObjHeader*>(out_format);
      if (!InvokeCodecCallback(
              state, callback, "onOutputFormatChanged",
              {"Landroid/media/MediaCodec;", "Landroid/media/MediaFormat;"},
              fargs, 2)) {
        callback = nullptr;
      }
    }
    for (int32_t index : input_indices) {
      if (callback == nullptr) break;
      Value iargs[2] = {codec_arg, Value{}};
      iargs[1].i = index;
      if (!InvokeCodecCallback(state, callback, "onInputBufferAvailable",
                               {"Landroid/media/MediaCodec;", "I"}, iargs, 2)) {
        callback = nullptr;
      }
    }
    for (const CodecOutputEvent& ev : output_events) {
      if (callback == nullptr) break;
      bool bok = false;
      Value outer_arg{};
      outer_arg.ref = reinterpret_cast<ObjHeader*>(codec_obj);
      VObject* info = NewLibObject(state, "Landroid/media/MediaCodec$BufferInfo;",
                                   {"Landroid/media/MediaCodec;"}, &outer_arg, 1,
                                   &bok);
      if (!bok || info == nullptr) {
        state.ClearException();
        break;
      }
      SetIntField(info, "offset", ev.offset);
      SetIntField(info, "size", ev.size);
      SetLongField(info, "presentationTimeUs", ev.presentation_time_us);
      SetIntField(info, "flags", ev.flags);
      Value oargs[3] = {codec_arg, Value{}, Value{}};
      oargs[1].i = ev.index;
      oargs[2].ref = reinterpret_cast<ObjHeader*>(info);
      if (!InvokeCodecCallback(
              state, callback, "onOutputBufferAvailable",
              {"Landroid/media/MediaCodec;", "I",
               "Landroid/media/MediaCodec$BufferInfo;"},
              oargs, 3)) {
        callback = nullptr;
      }
    }
  }

  bool repost = false;
  {
    std::lock_guard<std::mutex> lock(st->mu);
    if (!st->released && st->started && st->callback != nullptr &&
        st->callback_handler != nullptr && st->pump_event == self_event) {
      st->pump_active = true;
      repost = true;
      handler = st->callback_handler;
      pump = st->pump_event;
    }
  }
  if (repost && handler != nullptr && pump != nullptr) {
    PostCodecPump(state, handler, pump, 4);
  }
  return Value{};
}

Value MediaCodecGetName(VMState& state, VObject* self, const Value*, size_t,
                        bool* ok) {
  *ok = true;
  Value result{};
  auto st = FindCodec(self);
  if (!st) return result;
  std::u16string name(st->codec_name.begin(), st->codec_name.end());
  result.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(name));
  return result;
}

}  // namespace nestvm::runtime