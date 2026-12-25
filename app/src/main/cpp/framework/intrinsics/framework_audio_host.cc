// android.hardware.VmHostAudio：guest AudioTrack PCM -> 宿主 AAudio 输出流。
//
// guest 侧 android.media.AudioTrack（以及 ExoPlayer / 第三方 native 播放器
// 通过 JNI 调用的 AudioTrack）把解码后的 PCM 写入这里，本层在宿主进程内
// 以共享模式打开 AAudio 输出流并回放。宿主无可用音频设备/打开失败时返回
// 错误，guest AudioTrack 保留原有的计时状态机回退（管线不断但静音）。
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#include <dlfcn.h>
#endif

#include "core/builtins_api/common.h"
#include "core/builtins_api/builtins.h"
#include "core/class_linker.h"
#include "core/intrinsic.h"
#include "core/vm_types.h"
#include "framework/intrinsics/framework_api/misc.h"

namespace nestvm::runtime {
using namespace object_access;

namespace {

constexpr int32_t kEncodingPcm16 = 2;
constexpr int32_t kEncodingPcm8 = 3;
constexpr int32_t kEncodingPcmFloat = 4;
constexpr int32_t kEncodingPcm24 = 21;
constexpr int32_t kEncodingPcm32 = 22;

#if defined(__ANDROID__)
struct AAudioApi {
  int32_t (*createStreamBuilder)(void** builder) = nullptr;
  void (*builderSetDirection)(void*, int32_t) = nullptr;
  void (*builderSetPerformanceMode)(void*, int32_t) = nullptr;
  void (*builderSetSharingMode)(void*, int32_t) = nullptr;
  void (*builderSetFormat)(void*, int32_t) = nullptr;
  void (*builderSetSampleRate)(void*, int32_t) = nullptr;
  void (*builderSetChannelCount)(void*, int32_t) = nullptr;
  void (*builderSetBufferCapacityInFrames)(void*, int32_t) = nullptr;
  void (*builderSetUsage)(void*, int32_t) = nullptr;
  void (*builderSetContentType)(void*, int32_t) = nullptr;
  int32_t (*builderOpenStream)(void*, void** stream) = nullptr;
  int32_t (*builderDelete)(void*) = nullptr;
  int32_t (*streamClose)(void*) = nullptr;
  int32_t (*requestStart)(void*) = nullptr;
  int32_t (*requestPause)(void*) = nullptr;
  int32_t (*requestStop)(void*) = nullptr;
  int32_t (*requestFlush)(void*) = nullptr;
  int32_t (*streamWrite)(void*, const void*, int32_t frames, int64_t timeout_ns) = nullptr;
  int32_t (*waitForStateChange)(void*, int32_t current, int32_t* next, int64_t timeout_ns) = nullptr;
  int32_t (*getState)(void*) = nullptr;
  int32_t (*getSampleRate)(void*) = nullptr;
  int32_t (*getChannelCount)(void*) = nullptr;
  int32_t (*getFormat)(void*) = nullptr;
  int64_t (*getFramesRead)(void*) = nullptr;

  bool valid() const {
    return createStreamBuilder != nullptr && builderSetDirection != nullptr &&
           builderSetPerformanceMode != nullptr && builderSetSharingMode != nullptr &&
           builderSetFormat != nullptr && builderSetSampleRate != nullptr &&
           builderSetChannelCount != nullptr && builderSetBufferCapacityInFrames != nullptr &&
           builderSetUsage != nullptr && builderSetContentType != nullptr &&
           builderOpenStream != nullptr && builderDelete != nullptr &&
           streamClose != nullptr && requestStart != nullptr && requestPause != nullptr &&
           requestStop != nullptr && requestFlush != nullptr && streamWrite != nullptr &&
           waitForStateChange != nullptr && getState != nullptr;
  }
};

AAudioApi& HostAAudio() {
  static AAudioApi api = [] {
    AAudioApi a;
    void* lib = ::dlopen("libaaudio.so", RTLD_NOW | RTLD_LOCAL);
    if (lib == nullptr) return a;
#define NVM_AA(field, sym) \
  a.field = reinterpret_cast<decltype(a.field)>(::dlsym(lib, sym))
    NVM_AA(createStreamBuilder, "AAudio_createStreamBuilder");
    NVM_AA(builderSetDirection, "AAudioStreamBuilder_setDirection");
    NVM_AA(builderSetPerformanceMode, "AAudioStreamBuilder_setPerformanceMode");
    NVM_AA(builderSetSharingMode, "AAudioStreamBuilder_setSharingMode");
    NVM_AA(builderSetFormat, "AAudioStreamBuilder_setFormat");
    NVM_AA(builderSetSampleRate, "AAudioStreamBuilder_setSampleRate");
    NVM_AA(builderSetChannelCount, "AAudioStreamBuilder_setChannelCount");
    NVM_AA(builderSetBufferCapacityInFrames, "AAudioStreamBuilder_setBufferCapacityInFrames");
    NVM_AA(builderSetUsage, "AAudioStreamBuilder_setUsage");
    NVM_AA(builderSetContentType, "AAudioStreamBuilder_setContentType");
    NVM_AA(builderOpenStream, "AAudioStreamBuilder_openStream");
    NVM_AA(builderDelete, "AAudioStreamBuilder_delete");
    NVM_AA(streamClose, "AAudioStream_close");
    NVM_AA(requestStart, "AAudioStream_requestStart");
    NVM_AA(requestPause, "AAudioStream_requestPause");
    NVM_AA(requestStop, "AAudioStream_requestStop");
    NVM_AA(requestFlush, "AAudioStream_requestFlush");
    NVM_AA(streamWrite, "AAudioStream_write");
    NVM_AA(waitForStateChange, "AAudioStream_waitForStateChange");
    NVM_AA(getState, "AAudioStream_getState");
    NVM_AA(getSampleRate, "AAudioStream_getSampleRate");
    NVM_AA(getChannelCount, "AAudioStream_getChannelCount");
    NVM_AA(getFormat, "AAudioStream_getFormat");
    NVM_AA(getFramesRead, "AAudioStream_getFramesRead");
#undef NVM_AA
    return a;
  }();
  return api;
}
#endif

struct HostAudioStream {
  std::mutex mu;
  void* stream = nullptr;
  int32_t sample_rate = 44100;
  int32_t guest_channels = 2;
  int32_t host_channels = 2;
  int32_t guest_encoding = kEncodingPcm16;
  int32_t host_format = 1;  // AAUDIO_FORMAT_PCM_I16
  int32_t guest_frame_bytes = 4;
  bool playing = false;
  bool released = false;
  bool logged_write = false;
  float gain = 1.0f;
};

std::mutex g_audio_mu;
std::unordered_map<int32_t, std::shared_ptr<HostAudioStream>> g_audio_streams;
int32_t g_next_audio_handle = 1;

std::shared_ptr<HostAudioStream> LookupAudio(int32_t handle) {
  std::lock_guard<std::mutex> lock(g_audio_mu);
  auto it = g_audio_streams.find(handle);
  return it == g_audio_streams.end() ? nullptr : it->second;
}

int32_t BytesPerSample(int32_t encoding) {
  if (encoding == kEncodingPcm8) return 1;
  if (encoding == kEncodingPcm24) return 3;
  if (encoding == kEncodingPcmFloat || encoding == kEncodingPcm32) return 4;
  return 2;
}

float ReadGuestSample(const uint8_t* p, int32_t encoding) {
  if (encoding == kEncodingPcm8) {
    return (static_cast<int32_t>(p[0]) - 128) / 128.0f;
  }
  if (encoding == kEncodingPcm16) {
    int16_t v = static_cast<int16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
    return static_cast<float>(v) / 32768.0f;
  }
  if (encoding == kEncodingPcmFloat) {
    uint32_t bits = static_cast<uint32_t>(p[0]) |
                    (static_cast<uint32_t>(p[1]) << 8) |
                    (static_cast<uint32_t>(p[2]) << 16) |
                    (static_cast<uint32_t>(p[3]) << 24);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
  }
  if (encoding == kEncodingPcm32) {
    uint32_t bits = static_cast<uint32_t>(p[0]) |
                    (static_cast<uint32_t>(p[1]) << 8) |
                    (static_cast<uint32_t>(p[2]) << 16) |
                    (static_cast<uint32_t>(p[3]) << 24);
    int32_t v = static_cast<int32_t>(bits);
    return static_cast<float>(static_cast<double>(v) / 2147483648.0);
  }
  if (encoding == kEncodingPcm24) {
    uint32_t raw = static_cast<uint32_t>(p[0]) |
                   (static_cast<uint32_t>(p[1]) << 8) |
                   (static_cast<uint32_t>(p[2]) << 16);
    int32_t v = static_cast<int32_t>(raw << 8) >> 8;
    return static_cast<float>(v) / 8388608.0f;
  }
  return 0.0f;
}

#if defined(__ANDROID__)
// 把 guest PCM 字节转换为宿主 AAudio 流格式（含声道适配与音量缩放）。
void ConvertGuestPcm(const uint8_t* src, int32_t frames, const HostAudioStream& st,
                     std::vector<uint8_t>* out) {
  const int32_t guest_ch = st.guest_channels;
  const int32_t host_ch = st.host_channels;
  const int32_t src_bps = BytesPerSample(st.guest_encoding);
  const int32_t src_frame_bytes = src_bps * guest_ch;
  const int32_t host_sample_bytes = st.host_format == 2 ? 4 : 2;
  const size_t out_bytes =
      static_cast<size_t>(frames) * host_ch * host_sample_bytes;
  out->resize(out_bytes);
  uint8_t* dst = out->data();
  for (int32_t f = 0; f < frames; ++f) {
    const uint8_t* frame = src + static_cast<size_t>(f) * src_frame_bytes;
    float ch_values[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (int32_t c = 0; c < guest_ch && c < 8; ++c) {
      ch_values[c] = ReadGuestSample(frame + c * src_bps, st.guest_encoding) * st.gain;
    }
    for (int32_t c = 0; c < host_ch; ++c) {
      float v = 0.0f;
      if (host_ch == guest_ch) {
        v = ch_values[c < 8 ? c : 0];
      } else if (guest_ch == 1 && host_ch == 2) {
        v = ch_values[0];
      } else if (guest_ch == 2 && host_ch == 1) {
        v = 0.5f * (ch_values[0] + ch_values[1]);
      } else {
        v = ch_values[c < guest_ch && c < 8 ? c : 0];
      }
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      if (st.host_format == 2) {
        float out_v = v;
        std::memcpy(dst, &out_v, sizeof(out_v));
        dst += 4;
      } else {
        int32_t iv = static_cast<int32_t>(std::lrint(v * 32767.0f));
        if (iv > 32767) iv = 32767;
        if (iv < -32768) iv = -32768;
        int16_t sv = static_cast<int16_t>(iv);
        dst[0] = static_cast<uint8_t>(sv & 0xFF);
        dst[1] = static_cast<uint8_t>((sv >> 8) & 0xFF);
        dst += 2;
      }
    }
  }
}
#endif

Value HostAudioOpen(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 4) return r;
  int32_t sample_rate = args[0].i;
  if (sample_rate <= 0) sample_rate = 44100;
  if (sample_rate < 8000) sample_rate = 8000;
  if (sample_rate > 192000) sample_rate = 192000;
  int32_t channels = args[1].i;
  if (channels <= 0 || channels > 8) channels = 2;
  int32_t encoding = args[2].i;
  if (encoding != kEncodingPcm16 && encoding != kEncodingPcm8 &&
      encoding != kEncodingPcmFloat && encoding != kEncodingPcm24 &&
      encoding != kEncodingPcm32) {
    encoding = kEncodingPcm16;
  }
  int32_t buffer_bytes = args[3].i;
  if (buffer_bytes <= 0) buffer_bytes = sample_rate * channels * 2 / 4;

#if defined(__ANDROID__)
  auto st = std::make_shared<HostAudioStream>();
  st->sample_rate = sample_rate;
  st->guest_channels = channels;
  st->host_channels = channels <= 1 ? 1 : 2;
  st->guest_encoding = encoding;
  st->host_format =
      (encoding == kEncodingPcmFloat || encoding == kEncodingPcm32) ? 2 : 1;
  st->guest_frame_bytes = BytesPerSample(encoding) * channels;
  if (st->guest_frame_bytes <= 0) st->guest_frame_bytes = 4;

  AAudioApi& api = HostAAudio();
  if (!api.valid()) return r;
  void* builder = nullptr;
  if (api.createStreamBuilder(&builder) != 0 || builder == nullptr) return r;
  api.builderSetDirection(builder, 0);
  api.builderSetPerformanceMode(builder, 10);
  api.builderSetSharingMode(builder, 0);
  api.builderSetFormat(builder, st->host_format);
  api.builderSetSampleRate(builder, sample_rate);
  api.builderSetChannelCount(builder, st->host_channels);
  int32_t buffer_frames = buffer_bytes / st->guest_frame_bytes;
  if (buffer_frames < 128) buffer_frames = 128;
  int32_t max_frames = sample_rate * 4;
  if (buffer_frames > max_frames) buffer_frames = max_frames;
  api.builderSetBufferCapacityInFrames(builder, buffer_frames);
  api.builderSetUsage(builder, 1);
  api.builderSetContentType(builder, 2);
  void* stream = nullptr;
  int32_t res = api.builderOpenStream(builder, &stream);
  api.builderDelete(builder);
  if (res != 0 || stream == nullptr) {
    __android_log_print(ANDROID_LOG_WARN, "NestVmAudio",
                        "AAudio open failed res=%d rate=%d ch=%d fmt=%d bufFrames=%d",
                        res, sample_rate, st->host_channels, st->host_format, buffer_frames);
    return r;
  }
  int32_t actual_rate = api.getSampleRate ? api.getSampleRate(stream) : sample_rate;
  int32_t actual_ch = api.getChannelCount ? api.getChannelCount(stream) : st->host_channels;
  int32_t actual_fmt = api.getFormat ? api.getFormat(stream) : st->host_format;
  __android_log_print(ANDROID_LOG_INFO, "NestVmAudio",
                      "AAudio open ok rate=%d->%d ch=%d->%d fmt=%d->%d bufFrames=%d",
                      sample_rate, actual_rate, st->host_channels, actual_ch,
                      st->host_format, actual_fmt, buffer_frames);
  st->stream = stream;
  int32_t handle = 0;
  {
    std::lock_guard<std::mutex> lock(g_audio_mu);
    handle = g_next_audio_handle++;
    if (g_next_audio_handle <= 0) g_next_audio_handle = 1;
    g_audio_streams[handle] = st;
  }
  r.i = handle;
#else
  (void)sample_rate;
  (void)channels;
  (void)encoding;
  (void)buffer_bytes;
#endif
  return r;
}

#if defined(__ANDROID__)
void WaitState(AAudioApi& api, void* stream, int32_t timeout_ms) {
  if (stream == nullptr || api.waitForStateChange == nullptr || api.getState == nullptr)
    return;
  int32_t state = api.getState(stream);
  int32_t next_state = 0;
  api.waitForStateChange(stream, state, &next_state,
                         static_cast<int64_t>(timeout_ms) * 1000000LL);
}
#endif

Value HostAudioWrite(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 5 || args[1].ref == nullptr) return r;
  int32_t handle = args[0].i;
  VArray* arr = reinterpret_cast<VArray*>(args[1].ref);
  int32_t offset = args[2].i;
  int32_t size = args[3].i;
  int32_t write_mode = args[4].i;  // 0 blocking, 1 non-blocking
  if (arr == nullptr || offset < 0 || size <= 0 || offset > arr->length - size) return r;
  auto st = LookupAudio(handle);
  if (!st) return r;

#if defined(__ANDROID__)
  const int32_t fs = st->guest_frame_bytes;
  if (fs <= 0) return r;
  int32_t frames = size / fs;
  if (frames <= 0) return r;
  const uint8_t* data = arr->data() + offset;

  std::vector<uint8_t> converted;
  {
    std::lock_guard<std::mutex> lock(st->mu);
    if (st->released || st->stream == nullptr) {
      r.i = -1;
      return r;
    }
  }
  ConvertGuestPcm(data, frames, *st, &converted);
  const int32_t host_frame_bytes = (st->host_format == 2 ? 4 : 2) * st->host_channels;
  if (host_frame_bytes <= 0) return r;

  AAudioApi& api = HostAAudio();
  int32_t total = 0;
  int64_t waited_ns = 0;
  const int64_t max_block_ns = 3000000000LL;  // 最长阻塞 3s 后返回部分写入
  const int64_t slice_ns = write_mode == 1 ? 0 : 50000000LL;  // 50ms
  while (total < frames) {
    bool released = false;
    bool playing = false;
    void* stream = nullptr;
    {
      std::lock_guard<std::mutex> lock(st->mu);
      released = st->released;
      playing = st->playing;
      stream = st->stream;
    }
    (void)playing;
    if (released || stream == nullptr) break;
    const uint8_t* ptr = converted.data() +
                         static_cast<size_t>(total) * host_frame_bytes;
    int32_t wrote = api.streamWrite(stream, ptr, frames - total, slice_ns);
    if (wrote > 0) {
      total += wrote;
      waited_ns = 0;
      continue;
    }
    if (write_mode == 1) break;
    if (wrote == -884) {  // AAUDIO_ERROR_WOULD_BLOCK
      continue;
    }
    if (wrote == -885) {  // AAUDIO_ERROR_TIMEOUT
      waited_ns += slice_ns;
      if (waited_ns >= max_block_ns) break;
      continue;
    }
    if (wrote < 0) {
      if (wrote == -899) break;  // AAUDIO_ERROR_DISCONNECTED
      // 其它负值：状态异常/参数错误，上报宿主流错误由 guest 回退。
      r.i = wrote;
      return r;
    }
    // 超时返回 0：继续等待，但限制单次 guest 阻塞上限，避免播放未开始时死锁。
    waited_ns += slice_ns;
    if (waited_ns >= max_block_ns) break;
  }
  if (total > 0) {
    bool log_first = false;
    {
      std::lock_guard<std::mutex> lock(st->mu);
      if (!st->logged_write) {
        st->logged_write = true;
        log_first = true;
      }
    }
    if (log_first) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmAudio",
                          "first write ok handle=%d frames=%d bytes=%d playing=%d",
                          handle, total, total * fs, st->playing ? 1 : 0);
    }
  }
  r.i = total * fs;
#else
  r.i = size;
#endif
  return r;
}

Value HostAudioPlay(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  auto st = LookupAudio(args[0].i);
  if (!st) return Value{};
#if defined(__ANDROID__)
  std::lock_guard<std::mutex> lock(st->mu);
  if (!st->released && st->stream != nullptr && !st->playing) {
    st->playing = true;
    HostAAudio().requestStart(st->stream);
  }
#endif
  return Value{};
}

Value HostAudioPause(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  auto st = LookupAudio(args[0].i);
  if (!st) return Value{};
#if defined(__ANDROID__)
  std::lock_guard<std::mutex> lock(st->mu);
  if (!st->released && st->stream != nullptr && st->playing) {
    st->playing = false;
    HostAAudio().requestPause(st->stream);
  }
#endif
  return Value{};
}

Value HostAudioStop(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  auto st = LookupAudio(args[0].i);
  if (!st) return Value{};
#if defined(__ANDROID__)
  std::lock_guard<std::mutex> lock(st->mu);
  if (!st->released && st->stream != nullptr) {
    st->playing = false;
    HostAAudio().requestStop(st->stream);
  }
#endif
  return Value{};
}

Value HostAudioFlush(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  auto st = LookupAudio(args[0].i);
  if (!st) return Value{};
#if defined(__ANDROID__)
  std::lock_guard<std::mutex> lock(st->mu);
  if (!st->released && st->stream != nullptr) {
    AAudioApi& api = HostAAudio();
    if (st->playing) {
      api.requestPause(st->stream);
      st->playing = false;
      WaitState(api, st->stream, 100);
    }
    api.requestFlush(st->stream);
    WaitState(api, st->stream, 50);
  }
#endif
  return Value{};
}

Value HostAudioRelease(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  int32_t handle = args[0].i;
  std::shared_ptr<HostAudioStream> st;
  {
    std::lock_guard<std::mutex> lock(g_audio_mu);
    auto it = g_audio_streams.find(handle);
    if (it != g_audio_streams.end()) {
      st = it->second;
      g_audio_streams.erase(it);
    }
  }
  if (!st) return Value{};
#if defined(__ANDROID__)
  std::lock_guard<std::mutex> lock(st->mu);
  if (!st->released && st->stream != nullptr) {
    st->released = true;
    st->playing = false;
    AAudioApi& api = HostAAudio();
    api.requestStop(st->stream);
    WaitState(api, st->stream, 100);
    api.streamClose(st->stream);
    st->stream = nullptr;
  }
#endif
  return Value{};
}

Value HostAudioSetVolume(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) return Value{};
  auto st = LookupAudio(args[0].i);
  if (!st) return Value{};
  float gain = args[1].f;
  if (!(gain >= 0.0f)) gain = 0.0f;
  if (gain > 1.0f) gain = 1.0f;
  std::lock_guard<std::mutex> lock(st->mu);
  st->gain = gain;
  return Value{};
}

}  // namespace

Value VmHostAudioOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return HostAudioOpen(state, self, args, n, ok);
}
Value VmHostAudioWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return HostAudioWrite(state, self, args, n, ok);
}
Value VmHostAudioPlay(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return HostAudioPlay(state, self, args, n, ok);
}
Value VmHostAudioPause(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return HostAudioPause(state, self, args, n, ok);
}
Value VmHostAudioStop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return HostAudioStop(state, self, args, n, ok);
}
Value VmHostAudioFlush(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return HostAudioFlush(state, self, args, n, ok);
}
Value VmHostAudioRelease(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return HostAudioRelease(state, self, args, n, ok);
}
Value VmHostAudioSetVolume(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  return HostAudioSetVolume(state, self, args, n, ok);
}

}  // namespace nestvm::runtime