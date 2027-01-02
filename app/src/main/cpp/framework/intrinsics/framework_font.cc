// 字体桥：guest Typeface/FontFamily/Paint 度量 -> 宿主真 Android 字体栈。
//
// AOSP 口径：字体解析、fallback 链与文本 shaping/measure 都在平台 native
// （Minikin/HarfBuzz），VM 不重复实现。实现分两段：
//   - guest fiber 侧：intrinsic 只把请求放入 native 队列并等 condvar 结果；
//   - 宿主 nestvm-font 线程（com.nestvm.host.FontBridge.workerLoop）：
//     执行真 Typeface/Paint（Java->native 方向，ART 安全）。
// 为什么不能直接调：解释器跑在 fiber 栈，ART 用 Java 线程栈边界做 JNI
// 栈溢出判定，从 fiber 直接 JNI 会 pending StackOverflowError 后 abort。
//
// 【GMP 多 Carrier】本文件读会话上下文（Resources 单例、数据根）——这些
// 全局量已由 thread_local 改为进程级共享：假定同一进程同一时刻只有一个活跃
// VM 会话（AppProcessManager 只有单个 active_id_），各 Carrier 线程读到同一份
// 会话态。读点经 g_ctx_state_mutex 取快照（声明见 framework/intrinsics/framework_api/misc.h）。
#include "core/builtins_api/common.h"
#include "core/process_context.h"
#include "core/font_worker.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/os.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "hostbridge/host_vm.h"
#include "core/intrinsic.h"
#include "model/view_diag.h"
#include "core/vm_types.h"

#include <sys/stat.h>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace nestvm::runtime {
using namespace object_access;

namespace {

struct HostFontRequest {
  uint64_t id = 0;
  int op = 0;
  int style = 0;
  float size = 0.0f;
  int64_t base = 0;
  std::string str;
  std::u16string text;
  bool done = false;
  bool metrics_ok = false;
  int64_t handle = 0;
  float width = -1.0f;
  int32_t metrics[5] = {0, 0, 0, 0, 0};
  // kFontOpDrawText：目标位图尺寸、画笔属性与回传像素（ARGB）。
  uint32_t color = 0xFF000000u;
  int32_t align = 0;
  float x = 0.0f;
  float y = 0.0f;
  int32_t width_px = 0;
  int32_t height_px = 0;
  float scale_x = 1.0f;
  std::string result;
  std::vector<uint32_t> pixels;
};

std::mutex g_font_mu;
std::condition_variable g_font_cv;
std::deque<std::shared_ptr<HostFontRequest>> g_font_pending;
std::unordered_map<uint64_t, std::shared_ptr<HostFontRequest>> g_font_inflight;
uint64_t g_font_next_id = 1;
bool g_font_worker_alive = false;

std::string ContextApkPath() {
  VObject* res = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    res = g_context_resources;
  }
  if (res == nullptr) return "";
  VField* f = FindInstanceField(res->klass, "mApkPath");
  if (f == nullptr) return "";
  ObjHeader* s = GetRefField(res, f->offset);
  return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : std::string();
}

bool WriteFontFile(const std::string& name, const std::vector<uint8_t>& bytes,
                   std::string* out_path) {
  std::string data_dir;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    data_dir = g_ctx_data_dir;
  }
  if (data_dir.empty()) return false;
  const std::string dir = data_dir + "/fonts";
  ::mkdir(dir.c_str(), 0700);
  const std::string path = dir + "/" + name;
  FILE* fp = std::fopen(path.c_str(), "wb");
  if (fp == nullptr) return false;
  size_t written = std::fwrite(bytes.data(), 1, bytes.size(), fp);
  std::fclose(fp);
  if (written != bytes.size()) return false;
  if (out_path != nullptr) *out_path = path;
  return true;
}

}  // namespace

namespace {

// 进程内文本度量 / 字体度量缓存：字体、字号与文本确定对应唯一结果，且
// 每次未命中都要同步跨线程到宿主字体 worker（JNI + Minikin 排版）。
// 缓存只记录纯函数结果，不改变任何 Android 语义。
struct MeasureCacheEntry {
  int64_t base = 0;
  float size = 0.0f;
  std::u16string text;
  float width = 0.0f;
};

struct MetricsCacheEntry {
  int64_t base = 0;
  float size = 0.0f;
  int32_t metrics[5] = {0, 0, 0, 0, 0};
};

constexpr size_t kMeasureCacheMaxEntries = 16384;
constexpr size_t kMeasureCacheMaxChars = 1024 * 1024;
constexpr size_t kMetricsCacheMaxEntries = 256;

std::mutex g_font_cache_mu;
std::unordered_map<uint64_t, std::vector<MeasureCacheEntry>> g_measure_cache;
size_t g_measure_cache_entries = 0;
size_t g_measure_cache_chars = 0;
std::vector<MetricsCacheEntry> g_metrics_cache;

uint64_t FontCacheMix(uint64_t h, uint64_t v) {
  h ^= v;
  h *= 0x9E3779B97F4A7C15ull;
  return h ^ (h >> 32);
}

uint64_t MeasureCacheKey(int64_t base, float size, const std::u16string& text) {
  uint32_t bits = 0;
  std::memcpy(&bits, &size, sizeof(bits));
  uint64_t h = FontCacheMix(0xCBF29CE484222325ull, static_cast<uint64_t>(base));
  h = FontCacheMix(h, static_cast<uint64_t>(bits));
  h = FontCacheMix(h, static_cast<uint64_t>(text.size()));
  const uint8_t* data = reinterpret_cast<const uint8_t*>(text.data());
  const size_t bytes = text.size() * sizeof(char16_t);
  for (size_t i = 0; i + 8 <= bytes; i += 8) {
    uint64_t chunk = 0;
    std::memcpy(&chunk, data + i, 8);
    h = FontCacheMix(h, chunk);
  }
  for (size_t i = (bytes & ~size_t(7)); i < bytes; i++) h = FontCacheMix(h, data[i]);
  return h;
}

bool LookupMeasureCache(int64_t base, float size, const std::u16string& text, float* width) {
  const uint64_t key = MeasureCacheKey(base, size, text);
  std::lock_guard<std::mutex> lk(g_font_cache_mu);
  auto it = g_measure_cache.find(key);
  if (it == g_measure_cache.end()) return false;
  for (const auto& e : it->second) {
    if (e.base == base && e.size == size && e.text.size() == text.size() &&
        (text.empty() || std::memcmp(e.text.data(), text.data(), text.size() * sizeof(char16_t)) == 0)) {
      *width = e.width;
      return true;
    }
  }
  return false;
}

void InsertMeasureCache(int64_t base, float size, const std::u16string& text, float width) {
  if (width < 0.0f) return;
  if (g_measure_cache_entries + 1 > kMeasureCacheMaxEntries ||
      g_measure_cache_chars + text.size() > kMeasureCacheMaxChars) {
    return;
  }
  const uint64_t key = MeasureCacheKey(base, size, text);
  std::lock_guard<std::mutex> lk(g_font_cache_mu);
  if (g_measure_cache_entries + 1 > kMeasureCacheMaxEntries ||
      g_measure_cache_chars + text.size() > kMeasureCacheMaxChars) {
    return;
  }
  auto& bucket = g_measure_cache[key];
  for (const auto& e : bucket) {
    if (e.base == base && e.size == size && e.text == text) {
      return;
    }
  }
  MeasureCacheEntry e;
  e.base = base;
  e.size = size;
  e.text = text;
  e.width = width;
  bucket.push_back(std::move(e));
  g_measure_cache_entries++;
  g_measure_cache_chars += text.size();
}

bool LookupMetricsCache(int64_t base, float size, int32_t out[5]) {
  std::lock_guard<std::mutex> lk(g_font_cache_mu);
  for (const auto& e : g_metrics_cache) {
    if (e.base == base && e.size == size) {
      for (int i = 0; i < 5; i++) out[i] = e.metrics[i];
      return true;
    }
  }
  return false;
}

void InsertMetricsCache(int64_t base, float size, const int32_t metrics[5]) {
  std::lock_guard<std::mutex> lk(g_font_cache_mu);
  for (const auto& e : g_metrics_cache) {
    if (e.base == base && e.size == size) return;
  }
  if (g_metrics_cache.size() >= kMetricsCacheMaxEntries) return;
  MetricsCacheEntry e;
  e.base = base;
  e.size = size;
  for (int i = 0; i < 5; i++) e.metrics[i] = metrics[i];
  g_metrics_cache.push_back(e);
}

}  // namespace

bool RequestHostFont(int op, int style, float size, int64_t base, const std::string& str,
                     const std::u16string& text, int64_t* out_handle, float* out_width,
                     int32_t out_metrics[5], bool* out_metrics_ok, int timeout_ms) {
  if (HostJavaVM() == nullptr) return false;  // 桌面单测/无宿主：回落网格
  if (op == kFontOpMeasureText) {
    if (text.empty()) {
      if (out_width != nullptr) *out_width = 0.0f;
      return true;
    }
    float cached_width = -1.0f;
    if (LookupMeasureCache(base, size, text, &cached_width)) {
      if (out_width != nullptr) *out_width = cached_width;
      return true;
    }
  } else if (op == kFontOpFontMetrics) {
    int32_t cached_metrics[5] = {0, 0, 0, 0, 0};
    if (LookupMetricsCache(base, size, cached_metrics)) {
      if (out_metrics != nullptr && out_metrics_ok != nullptr) {
        *out_metrics_ok = true;
        for (int i = 0; i < 5; i++) out_metrics[i] = cached_metrics[i];
      }
      return true;
    }
  }
#if defined(__ANDROID__)
  static std::atomic<int> req_logs{0};
  if (req_logs.fetch_add(1, std::memory_order_relaxed) < 5) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmFont", "request op=%d alive=%d", op,
                        HostFontWorkerAlive() ? 1 : 0);
  }
#endif
  std::shared_ptr<HostFontRequest> req;
  {
    std::lock_guard<std::mutex> lk(g_font_mu);
    req = std::make_shared<HostFontRequest>();
    req->id = g_font_next_id++;
    req->op = op;
    req->style = style;
    req->size = size;
    req->base = base;
    req->str = str;
    req->text = text;
    g_font_pending.push_back(req);
  }
  g_font_cv.notify_all();
  std::unique_lock<std::mutex> lk(g_font_mu);
  if (!g_font_cv.wait_for(lk, std::chrono::milliseconds(timeout_ms),
                          [&] { return req->done; })) {
    return false;  // worker 未启动/超时：调用方回落网格度量
  }
  if (out_handle != nullptr) *out_handle = req->handle;
  if (out_width != nullptr) *out_width = req->width;
  if (out_metrics != nullptr && out_metrics_ok != nullptr) {
    *out_metrics_ok = req->metrics_ok;
    for (int i = 0; i < 5; i++) out_metrics[i] = req->metrics[i];
  }
  if (op == kFontOpMeasureText && req->width >= 0.0f) {
    InsertMeasureCache(base, size, text, req->width);
  } else if (op == kFontOpFontMetrics && req->metrics_ok) {
    InsertMetricsCache(base, size, req->metrics);
  }
  return true;
}

bool RequestHostFontString(int op, int style, float size, int64_t base,
                           const std::string& str, const std::u16string& text,
                           std::string* out_result, int64_t* out_handle,
                           int timeout_ms) {
  if (HostJavaVM() == nullptr) return false;
  std::shared_ptr<HostFontRequest> req;
  {
    std::lock_guard<std::mutex> lk(g_font_mu);
    req = std::make_shared<HostFontRequest>();
    req->id = g_font_next_id++;
    req->op = op;
    req->style = style;
    req->size = size;
    req->base = base;
    req->str = str;
    req->text = text;
    g_font_pending.push_back(req);
  }
  g_font_cv.notify_all();
  std::unique_lock<std::mutex> lk(g_font_mu);
  if (!g_font_cv.wait_for(lk, std::chrono::milliseconds(timeout_ms),
                          [&] { return req->done; })) {
    return false;
  }
  if (out_handle != nullptr) *out_handle = req->handle;
  if (out_result != nullptr) *out_result = req->result;
  return true;
}

bool RenderHostText(int64_t base, float size, float scale_x, uint32_t color,
                    int32_t align, float x, float y, int32_t width, int32_t height,
                    const std::u16string& text, uint32_t* out_pixels,
                    int timeout_ms) {
  if (HostJavaVM() == nullptr || text.empty() || out_pixels == nullptr ||
      width <= 0 || height <= 0) {
    return false;
  }
  if (!HostFontWorkerAlive()) return false;
  if (width > 4096 || height > 4096 ||
      static_cast<int64_t>(width) * height > 4 * 1024 * 1024) {
    return false;
  }
  std::shared_ptr<HostFontRequest> req;
  {
    std::lock_guard<std::mutex> lk(g_font_mu);
    req = std::make_shared<HostFontRequest>();
    req->id = g_font_next_id++;
    req->op = kFontOpDrawText;
    req->size = size;
    req->base = base;
    req->text = text;
    req->color = color;
    req->align = align;
    req->x = x;
    req->y = y;
    req->width_px = width;
    req->height_px = height;
    req->scale_x = scale_x > 0.0f ? scale_x : 1.0f;
    g_font_pending.push_back(req);
  }
  g_font_cv.notify_all();
  std::unique_lock<std::mutex> lk(g_font_mu);
  if (!g_font_cv.wait_for(lk, std::chrono::milliseconds(timeout_ms),
                          [&] { return req->done; })) {
    return false;
  }
  if (req->pixels.size() != static_cast<size_t>(width) * height) return false;
  std::memcpy(out_pixels, req->pixels.data(), req->pixels.size() * sizeof(uint32_t));
  return true;
}

uint64_t HostFontNextRequest() {
  std::unique_lock<std::mutex> lk(g_font_mu);
  g_font_worker_alive = true;
  g_font_cv.wait(lk, [] { return !g_font_pending.empty(); });
  std::shared_ptr<HostFontRequest> req = g_font_pending.front();
  g_font_pending.pop_front();
  g_font_inflight[req->id] = req;
  return req->id;
}

int HostFontOp(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->op : 0;
}

int HostFontStyle(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->style : 0;
}

float HostFontSize(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->size : 0.0f;
}

int64_t HostFontBase(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->base : 0;
}

std::string HostFontString(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->str : std::string();
}

std::u16string HostFontText(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->text : std::u16string();
}

void HostFontComplete(uint64_t id, int64_t handle, float width, const int32_t* metrics,
                      bool metrics_ok) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  if (it == g_font_inflight.end()) return;
  std::shared_ptr<HostFontRequest> req = it->second;
  req->handle = handle;
  req->width = width;
  req->metrics_ok = metrics_ok && metrics != nullptr;
  if (req->metrics_ok) {
    for (int i = 0; i < 5; i++) req->metrics[i] = metrics[i];
  }
  req->done = true;
  g_font_inflight.erase(it);
  g_font_cv.notify_all();
}

void HostFontCompleteText(uint64_t id, int64_t handle, const std::string& text) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  if (it == g_font_inflight.end()) return;
  std::shared_ptr<HostFontRequest> req = it->second;
  req->handle = handle;
  req->result = text;
  req->done = true;
  g_font_inflight.erase(it);
  g_font_cv.notify_all();
}

int32_t HostFontColor(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? static_cast<int32_t>(it->second->color) : 0;
}

int32_t HostFontAlign(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->align : 0;
}

float HostFontX(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->x : 0.0f;
}

float HostFontY(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->y : 0.0f;
}

int32_t HostFontWidth(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->width_px : 0;
}

int32_t HostFontHeight(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->height_px : 0;
}

float HostFontScaleX(uint64_t id) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  return it != g_font_inflight.end() ? it->second->scale_x : 1.0f;
}

void HostFontCompletePixels(uint64_t id, const uint32_t* pixels, int32_t width,
                            int32_t height) {
  std::lock_guard<std::mutex> lk(g_font_mu);
  auto it = g_font_inflight.find(id);
  if (it == g_font_inflight.end()) return;
  std::shared_ptr<HostFontRequest> req = it->second;
  if (pixels != nullptr && width > 0 && height > 0) {
    req->pixels.assign(pixels, pixels + static_cast<size_t>(width) * height);
  } else {
    req->pixels.clear();
  }
  req->done = true;
  g_font_inflight.erase(it);
  g_font_cv.notify_all();
}

bool HostFontWorkerAlive() {
  std::lock_guard<std::mutex> lk(g_font_mu);
  return g_font_worker_alive;
}

// render 管线（TextView.onMeasure）用：宿主真字体度量（默认字体，handle=0）。
bool HostMeasureTextUtf16(const uint16_t* chars, int32_t len, float text_size,
                          float* out_width) {
  if (out_width == nullptr) return false;
  if (chars == nullptr || len <= 0) {
    *out_width = 0.0f;
    return true;
  }
  std::u16string text(reinterpret_cast<const char16_t*>(chars), static_cast<size_t>(len));
  float w = -1.0f;
  if (!RequestHostFont(kFontOpMeasureText, 0, text_size, 0, std::string(), text, nullptr, &w,
                       nullptr, nullptr)) {
    return false;
  }
  if (w < 0.0f) return false;
  *out_width = w;
#if NESTVM_VIEW_DIAG
  if (ViewDiagBump("measure:host-utf16") <= 30) {
    NESTVM_VIEW_LOG("measure host-utf16 len=%d size=%.2f base=0 width=%.2f", len, text_size, w);
  }
#endif
  return true;
}

bool HostFontMetricsInt(float text_size, int32_t out[5]) {
  if (out == nullptr) return false;
  int32_t metrics[5] = {0, 0, 0, 0, 0};
  bool ok = false;
  if (!RequestHostFont(kFontOpFontMetrics, 0, text_size, 0, std::string(), std::u16string(),
                       nullptr, nullptr, metrics, &ok)) {
    return false;
  }
  if (!ok) return false;
  for (int i = 0; i < 5; i++) out[i] = metrics[i];
  return true;
}

Value VmHostFontsAvailable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = HostJavaVM() != nullptr ? 1 : 0;
  return r;
}

Value VmHostFontsCreateFromFamily(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2) return r;
  std::string family;
  if (args[0].ref != nullptr) {
    family = static_cast<VString*>(args[0].ref)->ToModifiedUtf8();
  }
  int64_t handle = 0;
  RequestHostFont(kFontOpCreateFamily, args[1].i, 0.0f, 0, family, std::u16string(), &handle,
                  nullptr, nullptr, nullptr);
  r.l = handle;
  return r;
}

Value VmHostFontsCreateFromFile(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) return r;
  std::string path = static_cast<VString*>(args[0].ref)->ToModifiedUtf8();
  // Guest 字体路径（/data/user/0/<pkg>/...、/storage/emulated/0/Android/data/<pkg>/...
  // 或 app 虚拟数据根）需投影到宿主真实路径，否则宿主 Typeface.createFromFile
  // 找不到文件，图标字体/地图自定义字体全部退化为空。
  const std::string host_path = VmPathToHost(path);
  int64_t handle = 0;
  RequestHostFont(kFontOpCreateFile, args[1].i, 0.0f, 0, host_path, std::u16string(), &handle,
                  nullptr, nullptr, nullptr);
  static std::atomic<int> file_log_n{0};
  if (file_log_n.fetch_add(1) < 40) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmFont",
                        "createFromFile guest='%s' host='%s' style=%lld handle=%lld",
                        path.c_str(), host_path.c_str(), (long long)args[1].i,
                        (long long)handle);
  }
  r.l = handle;
  return r;
}

// 把 guest APK 的字体资产（assets/<path>）抽取到宿主可读的数据目录，
// 返回绝对路径。调用方（Typeface.createFromAsset）再用 createFromFile 建句柄；
// 场景桥也会把该路径带到宿主 TextView，保证自绘图标字体真实出字形。
Value VmHostFontsMaterializeAssetFont(VMState& state, VObject* self, const Value* args,
                                      size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  const std::string asset = static_cast<VString*>(args[0].ref)->ToModifiedUtf8();
  if (asset.empty()) return r;
  const ResourceSeam* seam = GetResourceSeam();
  const std::string apk = ContextApkPath();
  if (seam == nullptr || seam->open_asset_file == nullptr || apk.empty()) return r;
  std::vector<uint8_t> bytes;
  std::string err;
  if (!seam->open_asset_file(apk, asset, &bytes, &err) || bytes.empty()) return r;
  uint64_t h = 1469598103934665603ull;
  for (unsigned char c : asset) {
    h ^= c;
    h *= 1099511628211ull;
  }
  char name[96];
  std::snprintf(name, sizeof(name), "asset_%016llx_%zu.font",
                static_cast<unsigned long long>(h), bytes.size());
  std::string path;
  if (!WriteFontFile(name, bytes, &path) || path.empty()) {
    __android_log_print(ANDROID_LOG_WARN, "NestVmFont",
                        "materialize asset='%s' FAILED bytes=%zu", asset.c_str(), bytes.size());
    return r;
  }
  static std::atomic<int> asset_log_n{0};
  if (asset_log_n.fetch_add(1) < 40) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmFont",
                        "materialize asset='%s' -> '%s' bytes=%zu",
                        asset.c_str(), path.c_str(), bytes.size());
  }
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(path.begin(), path.end())));
  return r;
}

Value VmHostFontsRestyle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2) return r;
  int64_t handle = 0;
  RequestHostFont(kFontOpRestyle, args[1].i, 0.0f, args[0].l, std::string(), std::u16string(),
                  &handle, nullptr, nullptr, nullptr);
  r.l = handle;
  return r;
}

Value VmHostFontsCreateFromResource(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2) return r;
  const uint32_t res_id = static_cast<uint32_t>(args[0].i);
  const int32_t style = args[1].i;
  const ResourceSeam* seam = GetResourceSeam();
  const std::string apk = ContextApkPath();
  if (seam == nullptr || seam->open_resource_file == nullptr || apk.empty()) return r;
  std::string entry;
  std::vector<uint8_t> bytes;
  std::string err;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err) || bytes.empty()) {
    return r;
  }
  std::string path;
  const std::string name =
      "res_" + std::to_string(res_id) + "_" + std::to_string(style) + ".font";
  if (!WriteFontFile(name, bytes, &path)) return r;
  int64_t handle = 0;
  RequestHostFont(kFontOpCreateFile, style, 0.0f, 0, path, std::u16string(), &handle, nullptr,
                  nullptr, nullptr);
  r.l = handle;
  (void)state;
  return r;
}

Value VmHostFontsMeasureText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  r.f = -1.0f;
  if (n < 3 || args[1].ref == nullptr) {
    r.f = 0.0f;
    return r;
  }
  VString* s = static_cast<VString*>(args[1].ref);
  std::u16string text(reinterpret_cast<const char16_t*>(s->chars()),
                      static_cast<size_t>(s->length));
  float width = -1.0f;
  if (RequestHostFont(kFontOpMeasureText, 0, args[2].f, args[0].l, std::string(), text,
                      nullptr, &width, nullptr, nullptr)) {
    r.f = width;
#if NESTVM_VIEW_DIAG
    if (ViewDiagBump("measure:vmfonts") <= 30) {
      NESTVM_VIEW_LOG("measure vmfonts len=%d size=%.2f base=%lld width=%.2f",
                     static_cast<int32_t>(s->length), args[2].f,
                     static_cast<long long>(args[0].l), width);
    }
#endif
  }
#if NESTVM_VIEW_DIAG
  else if (ViewDiagBump("measure:vmfonts-fallback") <= 10) {
    NESTVM_VIEW_LOG("measure vmfonts FALLBACK len=%d size=%.2f base=%lld",
                   static_cast<int32_t>(s->length), args[2].f,
                   static_cast<long long>(args[0].l));
  }
#endif
  return r;
}

Value VmHostFontsFontMetrics(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 3 || args[2].ref == nullptr) return r;
  VArray* arr = reinterpret_cast<VArray*>(args[2].ref);
  if (arr->length < 5) return r;
  int32_t metrics[5] = {0, 0, 0, 0, 0};
  bool good = false;
  if (!RequestHostFont(kFontOpFontMetrics, 0, args[1].f, args[0].l, std::string(),
                       std::u16string(), nullptr, nullptr, metrics, &good) ||
      !good) {
    return r;
  }
  for (int i = 0; i < 5; i++) {
    arr->store_raw(i, static_cast<uint32_t>(metrics[i]));
  }
  r.i = 1;
  return r;
}

Value VmHostFontsSystemFontTable(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  std::string table;
  if (!RequestHostFontString(kFontOpListSystemFonts, 0, 0.0f, 0, std::string(),
                             std::u16string(), &table, nullptr)) {
    return r;
  }
  if (table.empty()) return r;
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(table.begin(), table.end())));
  return r;
}

Value VmHostFontsShapeTextRun(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 4 || args[2].ref == nullptr || args[3].ref == nullptr) return r;
  VString* s = static_cast<VString*>(args[2].ref);
  std::u16string text(reinterpret_cast<const char16_t*>(s->chars()),
                      static_cast<size_t>(s->length));
  std::string path;
  int64_t glyph_count = 0;
  if (!RequestHostFontString(kFontOpShapeTextRun, 0, args[1].f, args[0].l,
                             std::string(), text, &path, &glyph_count)) {
    return r;
  }
  VArray* out = reinterpret_cast<VArray*>(args[3].ref);
  if (out->length > 0) {
    out->store_raw(0, static_cast<uint32_t>(glyph_count));
  }
  if (!path.empty()) {
    r.ref = reinterpret_cast<ObjHeader*>(
        state.linker->AllocString(std::u16string(path.begin(), path.end())));
  }
  return r;
}

}  // namespace nestvm::runtime
