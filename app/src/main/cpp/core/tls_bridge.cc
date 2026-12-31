// Host TLS bridge：请求队列 + 协程化回复等待 + guest 薄壳 intrinsic。
//
// 设计要点见 core/tls_bridge.h。本 TU 不依赖 JNI/OpenSSL：
//   - Android 进程：contract/host_jni/runtime_contract.cpp 的 nativeTlsTake/nativeTlsReply
//     把宿主 TlsBridge.java 线程接到 TlsTakeRequest/TlsDeliverReply；
//   - 宿主探针：服务线程直接使用 TlsTakeRequest/TlsDeliverReply（OpenSSL 在
//     探针 TU 内，core 不引入 TLS 库依赖）。
#include "core/tls_bridge.h"
#include "core/native_tls.h"
#include "runtime_lib/diag_log.h"

#include "core/boot_network.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/builtins.h"
#include "core/builtins_api/common.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/thread.h"
#include "core/builtins_api/tls_bridge.h"
#include "core/class_linker.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/thread_runtime.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#define TLS_LOG(...) NESTVM_VERBOSE_LOGI("NestVmTlsBridge", __VA_ARGS__)
static bool TlsPayloadDumpEnabled() {
  static const bool enabled = [] {
    char v[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.tlsdump", v) > 0 && v[0] == '1';
  }();
  return enabled;
}
static void TlsDumpPayload(const char* tag, const std::string& data, size_t cap = 4096) {
  if (data.empty() || !TlsPayloadDumpEnabled()) return;
  const size_t n = std::min(data.size(), cap);
  std::string out;
  out.reserve(n + 200);
  for (size_t i = 0; i < n; ++i) {
    unsigned char c = static_cast<unsigned char>(data[i]);
    if (c == '\r') continue;
    if (c == '\n') {
      out.push_back('|');
    } else if (c >= 0x20 && c < 0x7f) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('.');
    }
  }
  char hex[3 * 65 + 1] = {0};
  static const char kHex[] = "0123456789abcdef";
  const size_t hn = std::min<size_t>(data.size(), 64);
  size_t nonzero = 0;
  for (size_t i = 0; i < data.size(); ++i) nonzero += data[i] != 0;
  for (size_t i = 0; i < hn; ++i) {
    hex[i * 3] = kHex[(static_cast<unsigned char>(data[i]) >> 4) & 0xf];
    hex[i * 3 + 1] = kHex[static_cast<unsigned char>(data[i]) & 0xf];
    hex[i * 3 + 2] = (i + 1 == hn) ? '\0' : ' ';
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmTlsDump", "%s len=%zu nonzero=%zu hex=%s", tag,
                      data.size(), nonzero, hex);
  const size_t kChunk = 700;
  for (size_t off = 0; off < out.size(); off += kChunk) {
    std::string chunk = out.substr(off, kChunk);
    __android_log_print(ANDROID_LOG_INFO, "NestVmTlsDump", "%s text[%zu]=%s", tag, off,
                        chunk.c_str());
  }
}
#else
#define TLS_LOG(...) \
  do {               \
  } while (0)
static void TlsDumpPayload(const char*, const std::string&, size_t = 3072) {}
#endif

extern "C" void NestVmGuestNativeBlockBegin();
extern "C" void NestVmGuestNativeBlockEnd();

namespace nestvm::runtime {
namespace {

// 阻塞在宿主 TLS 回复等待期间：guest 线程不再执行字节码，登记为 GC 安全点阻塞，
// 避免每轮 GC 的 STW 为等待这类线程白等 5 秒（否则整机出现 5s 卡顿）。
struct GuestTlsBlockScope {
  GuestTlsBlockScope() { NestVmGuestNativeBlockBegin(); }
  ~GuestTlsBlockScope() { NestVmGuestNativeBlockEnd(); }
};

constexpr int kReplyPollSliceMs = 10;  // 协作等待切片（丢 wake 时兜底延迟）

constexpr int64_t kNativeHandleBase = 1LL << 40;
constexpr int kNativeMaxWorkers = 64;

struct TlsState {
  std::mutex mu;
  std::condition_variable req_cv;
  std::condition_variable reply_cv;
  std::condition_variable native_req_cv;
  std::deque<TlsRequest> requests;          // 宿主 TLS 桥请求队列
  std::deque<TlsRequest> native_requests;   // 进程内原生 TLS 队列
  std::map<int64_t, TlsReply> replies;
  std::unordered_map<int64_t, std::shared_ptr<NativeTlsConn>> native_conns;
  int64_t next_id = 0;
  int64_t next_native_handle = 0;
  int native_workers = 0;
  int native_idle = 0;
  bool bridge_available = false;
  bool shutdown = false;
};

std::mutex g_native_anchor_mu;
bool g_native_anchors_loaded = false;

TlsState& State() {
  static TlsState state;
  return state;
}

long long NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

bool NativeTlsBackendEnabled();
int64_t NativeTlsEnqueue(TlsRequest req);

int64_t Enqueue(TlsRequest req) {
  bool use_native = false;
  if (req.kind == kTlsOpOpen) {
    use_native = NativeTlsBackendEnabled();
  } else if (req.kind == kTlsOpWrite || req.kind == kTlsOpRead ||
             req.kind == kTlsOpClose) {
    use_native = req.handle >= kNativeHandleBase;
  }
  if (use_native) return NativeTlsEnqueue(std::move(req));
  TlsState& s = State();
  std::lock_guard<std::mutex> lock(s.mu);
  int64_t id = ++s.next_id;
  req.id = id;
  s.requests.push_back(std::move(req));
  s.req_cv.notify_all();
  return id;
}

// UTF-8 -> UTF-16（宿主元数据/错误串；异常路径替换非法字节，不抛）。
std::u16string Utf8ToUtf16(const std::string& bytes) {
  std::u16string out;
  out.reserve(bytes.size());
  size_t i = 0;
  while (i < bytes.size()) {
    unsigned char c = static_cast<unsigned char>(bytes[i]);
    uint32_t cp = 0xFFFD;
    size_t n = 1;
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0 && i + 1 < bytes.size()) {
      cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(bytes[i + 1]) & 0x3F);
      n = 2;
    } else if ((c & 0xF0) == 0xE0 && i + 2 < bytes.size()) {
      cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(bytes[i + 1]) & 0x3F) << 6) |
           (static_cast<unsigned char>(bytes[i + 2]) & 0x3F);
      n = 3;
    } else if ((c & 0xF8) == 0xF0 && i + 3 < bytes.size()) {
      cp = ((c & 0x07) << 18) | ((static_cast<unsigned char>(bytes[i + 1]) & 0x3F) << 12) |
           ((static_cast<unsigned char>(bytes[i + 2]) & 0x3F) << 6) |
           (static_cast<unsigned char>(bytes[i + 3]) & 0x3F);
      n = 4;
    }
    i += n;
    if (cp <= 0xFFFF) {
      out.push_back(static_cast<char16_t>(cp));
    } else {
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
    }
  }
  return out;
}

Value MakeByteArrayValue(VMState& state, const std::string& bytes, bool* ok) {
  VClass* arr_class =
      state.linker != nullptr
          ? state.linker->FindArrayClass(state.linker->PrimitiveClass('B'))
          : nullptr;
  VArray* arr = arr_class != nullptr
                    ? state.linker->AllocArray(arr_class, static_cast<int32_t>(bytes.size()))
                    : nullptr;
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "TLS read buffer");
    *ok = false;
    return Value{};
  }
  if (!bytes.empty()) {
    std::memcpy(arr->data(), bytes.data(), bytes.size());
  }
  Value r{};
  r.ref = arr;
  return r;
}

std::string ReadGuestBytes(VArray* arr, int32_t off, int32_t len) {
  std::string out;
  if (arr == nullptr || off < 0 || len <= 0 || off > arr->length - len) return out;
  out.resize(static_cast<size_t>(len));
  std::memcpy(out.data(), arr->data() + static_cast<size_t>(off),
              static_cast<size_t>(len));
  return out;
}

// 宿主回复状态 -> guest 异常（描述符均在 runtime.dex）。
void ThrowTlsReply(VMState& state, const TlsReply& reply) {
  std::string message = reply.data;
  if (message.empty()) message = "TLS bridge request failed (status=" +
                                  std::to_string(reply.status) + ")";
  const char* descriptor = "Ljava/io/IOException;";
  switch (reply.status) {
    case kTlsTimeout:
      descriptor = "Ljava/net/SocketTimeoutException;";
      break;
    case kTlsSslError:
      descriptor = "Ljavax/net/ssl/SSLException;";
      break;
    case kTlsConnectError:
      descriptor = "Ljava/net/ConnectException;";
      break;
    case kTlsClosed:
    case kTlsIoError:
    case kTlsUnavailable:
    default:
      descriptor = "Ljava/io/IOException;";
      break;
  }
  state.ThrowNew(descriptor, message);
}

// 统一收尾：等待回复并把非 OK 状态映射为 guest 异常。
bool AwaitOk(VMState& state, int64_t id, int wait_ms, TlsReply* reply, bool* ok) {
  if (!TlsAwaitReply(id, wait_ms, reply)) {
    TLS_LOG("request %lld reply timeout (%d ms)", static_cast<long long>(id), wait_ms);
    state.ThrowNew("Ljava/net/SocketTimeoutException;",
                   "TLS bridge reply timed out (host TLS thread unresponsive)");
    *ok = false;
    return false;
  }
  if (reply->status != kTlsOk) {
    TLS_LOG("request %lld failed status=%d: %s", static_cast<long long>(id), reply->status,
            reply->data.c_str());
    ThrowTlsReply(state, *reply);
    *ok = false;
    return false;
  }
  return true;
}

int WaitBudget(int host_timeout_ms, int fallback_ms) {
  if (host_timeout_ms <= 0) return fallback_ms;
  long long budget = static_cast<long long>(host_timeout_ms) + 5000;
  return static_cast<int>(std::min<long long>(budget, 10 * 60 * 1000));
}

}  // namespace

// ---------------------------------------------------------------------------
// 队列 / 回复面
// ---------------------------------------------------------------------------

void TlsSetBridgeAvailable(bool available) {
  TlsState& s = State();
  std::lock_guard<std::mutex> lock(s.mu);
  s.bridge_available = available;
}

bool TlsBridgeAvailable() {
  TlsState& s = State();
  std::lock_guard<std::mutex> lock(s.mu);
  return s.bridge_available;
}

int64_t TlsQueueOpen(const std::string& host, int port, int connect_timeout_ms,
                     const std::string& alpn_protocols, int raw_fd) {
  TlsRequest req;
  req.kind = kTlsOpOpen;
  req.host = host;
  req.port = port;
  req.timeout_ms = connect_timeout_ms;
  req.raw_fd = raw_fd;
  req.data = alpn_protocols;
  return Enqueue(std::move(req));
}

int64_t TlsQueueWrite(int64_t handle, const std::string& data) {
  TlsRequest req;
  req.kind = kTlsOpWrite;
  req.handle = handle;
  req.data = data;
  return Enqueue(std::move(req));
}

int64_t TlsQueueRead(int64_t handle, int max_bytes, int so_timeout_ms) {
  TlsRequest req;
  req.kind = kTlsOpRead;
  req.handle = handle;
  req.max_bytes = max_bytes;
  req.timeout_ms = so_timeout_ms;
  return Enqueue(std::move(req));
}

int64_t TlsQueueClose(int64_t handle) {
  TlsRequest req;
  req.kind = kTlsOpClose;
  req.handle = handle;
  return Enqueue(std::move(req));
}

int64_t TlsQueueTrustAnchors() {
  TlsRequest req;
  req.kind = kTlsOpTrustAnchors;
  return Enqueue(std::move(req));
}

bool TlsAwaitReply(int64_t id, int timeout_ms, TlsReply* reply) {
  GuestTlsBlockScope block_scope;
  TlsState& s = State();
  const long long deadline = timeout_ms > 0 ? NowMs() + timeout_ms : -1;
  std::unique_lock<std::mutex> lock(s.mu);
  for (;;) {
    auto it = s.replies.find(id);
    if (it != s.replies.end()) {
      if (reply != nullptr) *reply = std::move(it->second);
      s.replies.erase(it);
      return true;
    }
    long long now = NowMs();
    if (deadline >= 0 && now >= deadline) {
      s.replies.erase(id);
      return false;
    }
    long long slice = kReplyPollSliceMs;
    if (deadline >= 0 && deadline - now < slice) slice = deadline - now;
    if (slice <= 0) continue;
    s.reply_cv.wait_for(lock, std::chrono::milliseconds(slice));
    if (GuestExecutionCancelled()) {
      s.replies.erase(id);
      return false;
    }
  }
}

bool TlsTakeRequest(TlsRequest* out) {
  TlsState& s = State();
  std::unique_lock<std::mutex> lock(s.mu);
  s.req_cv.wait(lock, [&s] { return s.shutdown || !s.requests.empty(); });
  if (s.requests.empty()) return false;  // shutdown
  if (out != nullptr) *out = std::move(s.requests.front());
  s.requests.pop_front();
  return true;
}

void TlsDeliverReply(int64_t id, int32_t status, int64_t handle, const std::string& data) {
  TlsState& s = State();
  {
    std::lock_guard<std::mutex> lock(s.mu);
    s.replies[id] = TlsReply{status, handle, data};
  }
  s.reply_cv.notify_all();
}

namespace {

bool NativeTlsBackendEnabled() {
  static const bool enabled = [] {
#if defined(__ANDROID__)
    char v[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.nativetls", v) > 0 &&
        v[0] == '0') {
      TLS_LOG("native TLS disabled by property");
      return false;
    }
#endif
    std::string err;
    if (!NativeTlsTryInit(&err)) {
      TLS_LOG("native TLS unavailable, fallback host bridge: %s", err.c_str());
      return false;
    }
    return true;
  }();
  return enabled;
}

bool FetchHostTrustAnchorsBlocking(std::string* out) {
  TlsState& s = State();
  if (!TlsBridgeAvailable()) return false;
  int64_t id = 0;
  {
    std::lock_guard<std::mutex> lock(s.mu);
    id = ++s.next_id;
    TlsRequest req;
    req.kind = kTlsOpTrustAnchors;
    req.id = id;
    s.requests.push_back(std::move(req));
    s.req_cv.notify_all();
  }
  const long long deadline = NowMs() + 30000;
  std::unique_lock<std::mutex> lock(s.mu);
  for (;;) {
    auto it = s.replies.find(id);
    if (it != s.replies.end()) {
      const int32_t status = it->second.status;
      if (out != nullptr) *out = std::move(it->second.data);
      s.replies.erase(it);
      return status == kTlsOk;
    }
    long long remain = deadline - NowMs();
    if (remain <= 0) {
      s.replies.erase(id);
      return false;
    }
    s.reply_cv.wait_for(lock, std::chrono::milliseconds(std::min<long long>(remain, 100)));
  }
}

void NativeTlsProcess(TlsRequest req) {
  TlsState& s = State();
  switch (req.kind) {
    case kTlsOpOpen: {
      {
        std::lock_guard<std::mutex> anchor_lock(g_native_anchor_mu);
        if (!g_native_anchors_loaded) {
          std::string anchors;
          if (!FetchHostTrustAnchorsBlocking(&anchors)) {
            TlsDeliverReply(req.id, kTlsIoError, 0,
                            "failed to fetch host trust anchors");
            return;
          }
          std::string anchor_error;
          if (!NativeTlsSetTrustAnchors(anchors, &anchor_error)) {
            TlsDeliverReply(req.id, kTlsSslError, 0, anchor_error);
            return;
          }
          g_native_anchors_loaded = true;
        }
      }
      std::string metadata;
      int32_t status = kTlsIoError;
      std::string error;
      std::shared_ptr<NativeTlsConn> conn = NativeTlsOpen(
          req.host, req.port, req.timeout_ms, req.data, req.raw_fd,
          &metadata, &status, &error);
      if (!conn) {
        TlsDeliverReply(req.id, status, 0, error);
        return;
      }
      int64_t handle = 0;
      {
        std::lock_guard<std::mutex> lock(s.mu);
        handle = kNativeHandleBase + (++s.next_native_handle);
        s.native_conns[handle] = conn;
      }
      TlsDeliverReply(req.id, kTlsOk, handle, metadata);
      return;
    }
    case kTlsOpWrite: {
      std::shared_ptr<NativeTlsConn> conn;
      {
        std::lock_guard<std::mutex> lock(s.mu);
        auto it = s.native_conns.find(req.handle);
        if (it != s.native_conns.end()) conn = it->second;
      }
      if (!conn) {
        TlsDeliverReply(req.id, kTlsClosed, 0, "TLS handle is closed");
        return;
      }
      std::string error;
      int32_t status = NativeTlsWrite(conn.get(), req.data.data(), req.data.size(),
                                      120000, &error);
      TlsDeliverReply(req.id, status, 0, status == kTlsOk ? std::string() : error);
      return;
    }
    case kTlsOpRead: {
      std::shared_ptr<NativeTlsConn> conn;
      {
        std::lock_guard<std::mutex> lock(s.mu);
        auto it = s.native_conns.find(req.handle);
        if (it != s.native_conns.end()) conn = it->second;
      }
      if (!conn) {
        TlsDeliverReply(req.id, kTlsClosed, 0, "TLS handle is closed");
        return;
      }
      size_t want = req.max_bytes > 0 ? static_cast<size_t>(req.max_bytes) : 8192;
      if (want > 64 * 1024) want = 64 * 1024;
      std::string buffer(want, '\0');
      size_t got = 0;
      std::string error;
      int32_t status = NativeTlsRead(conn.get(), buffer.data(), buffer.size(),
                                     req.timeout_ms, &got, &error);
      if (status == kTlsOk) {
        buffer.resize(got);
        TlsDeliverReply(req.id, kTlsOk, 0, buffer);
      } else if (status == kTlsEof) {
        TlsDeliverReply(req.id, kTlsEof, 0, std::string());
      } else {
        TlsDeliverReply(req.id, status, 0, error);
      }
      return;
    }
    case kTlsOpClose: {
      std::shared_ptr<NativeTlsConn> conn;
      {
        std::lock_guard<std::mutex> lock(s.mu);
        auto it = s.native_conns.find(req.handle);
        if (it != s.native_conns.end()) {
          conn = it->second;
          s.native_conns.erase(it);
        }
      }
      if (conn) NativeTlsShutdown(conn.get());
      TlsDeliverReply(req.id, kTlsOk, req.handle, std::string());
      return;
    }
    default:
      TlsDeliverReply(req.id, kTlsIoError, 0, "unknown native TLS op");
      return;
  }
}

void NativeTlsWorkerLoop() {
  TlsState& s = State();
  for (;;) {
    TlsRequest req;
    {
      std::unique_lock<std::mutex> lock(s.mu);
      ++s.native_idle;
      s.native_req_cv.wait(lock, [&s] {
        return s.shutdown || !s.native_requests.empty();
      });
      --s.native_idle;
      if (s.native_requests.empty()) {
        --s.native_workers;
        return;
      }
      req = std::move(s.native_requests.front());
      s.native_requests.pop_front();
    }
    NativeTlsProcess(std::move(req));
  }
}

int64_t NativeTlsEnqueue(TlsRequest req) {
  TlsState& s = State();
  bool spawn = false;
  int64_t id = 0;
  {
    std::lock_guard<std::mutex> lock(s.mu);
    id = ++s.next_id;
    req.id = id;
    s.native_requests.push_back(std::move(req));
    if (s.native_idle == 0 && s.native_workers < kNativeMaxWorkers) {
      ++s.native_workers;
      spawn = true;
    }
    s.native_req_cv.notify_one();
  }
  if (spawn) {
    std::thread(NativeTlsWorkerLoop).detach();
  }
  return id;
}

}  // namespace

std::string TlsEncodeRequest(const TlsRequest& req) {
  auto put_u32 = [](std::string* out, uint32_t v) {
    out->push_back(static_cast<char>(v & 0xFF));
    out->push_back(static_cast<char>((v >> 8) & 0xFF));
    out->push_back(static_cast<char>((v >> 16) & 0xFF));
    out->push_back(static_cast<char>((v >> 24) & 0xFF));
  };
  auto put_i64 = [](std::string* out, int64_t v) {
    uint64_t u = static_cast<uint64_t>(v);
    for (int i = 0; i < 8; i++) out->push_back(static_cast<char>((u >> (8 * i)) & 0xFF));
  };
  std::string out;
  out.reserve(1 + 8 + 8 + 4 + 4 + 4 + 4 + 4 + 4 + req.host.size() + req.data.size());
  out.push_back(static_cast<char>(req.kind));
  put_i64(&out, req.id);
  put_i64(&out, req.handle);
  put_u32(&out, static_cast<uint32_t>(req.port));
  put_u32(&out, static_cast<uint32_t>(req.timeout_ms));
  put_u32(&out, static_cast<uint32_t>(req.max_bytes));
  put_u32(&out, static_cast<uint32_t>(req.raw_fd));
  put_u32(&out, static_cast<uint32_t>(req.host.size()));
  put_u32(&out, static_cast<uint32_t>(req.data.size()));
  out.append(req.host);
  out.append(req.data);
  return out;
}

void TlsResetWaiters() {
  TlsState& s = State();
  std::vector<std::shared_ptr<NativeTlsConn>> conns;
  {
    std::lock_guard<std::mutex> lock(s.mu);
    s.replies.clear();
    s.requests.clear();
    s.native_requests.clear();
    for (auto& kv : s.native_conns) conns.push_back(kv.second);
    s.native_conns.clear();
  }
  for (auto& conn : conns) NativeTlsShutdown(conn.get());
}

void TlsShutdown() {
  TlsState& s = State();
  std::vector<std::shared_ptr<NativeTlsConn>> conns;
  {
    std::lock_guard<std::mutex> lock(s.mu);
    s.shutdown = true;
    s.req_cv.notify_all();
    s.native_req_cv.notify_all();
    for (auto& kv : s.native_conns) conns.push_back(kv.second);
    s.native_conns.clear();
  }
  for (auto& conn : conns) NativeTlsShutdown(conn.get());
}

void TlsResume() {
  TlsState& s = State();
  std::lock_guard<std::mutex> lock(s.mu);
  s.shutdown = false;
}

// ---------------------------------------------------------------------------
// guest 薄壳 intrinsic（javax.net.ssl.VmTls，BindWellKnownNatives 绑定）
// ---------------------------------------------------------------------------

Value TlsNativeOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (BootNetworkOffline()) {
    // 首帧前离线启动：TLS 请求立即失败，app 走本地配置/骨架。
    state.ThrowNew("Ljava/io/IOException;", "network offline during boot");
    *ok = false;
    return Value{};
  }
  if (n < 3 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "TLS host");
    *ok = false;
    return Value{};
  }
  const std::string host = Mutf8Arg(args[0]);
  const int port = args[1].i;
  const int connect_timeout_ms = args[2].i;
  const std::string alpn = n >= 4 && args[3].ref != nullptr ? Mutf8Arg(args[3]) : std::string();
  const int raw_fd = n >= 5 ? args[4].i : -1;
  TLS_LOG("guest open %s:%d timeout=%d alpn=%s rawfd=%d", host.c_str(), port, connect_timeout_ms,
          alpn.c_str(), raw_fd);
  if (!TlsBridgeAvailable()) {
    TLS_LOG("guest open %s:%d UNAVAILABLE (host bridge not started)", host.c_str(), port);
    state.ThrowNew("Ljava/io/IOException;",
                   "TLS bridge unavailable: host TlsBridge thread is not running");
    *ok = false;
    return Value{};
  }
  const int64_t id = TlsQueueOpen(host, port, connect_timeout_ms, alpn, raw_fd);
  TlsReply reply;
  if (!AwaitOk(state, id, WaitBudget(connect_timeout_ms, 60000), &reply, ok)) {
    TLS_LOG("guest open %s:%d reply timeout", host.c_str(), port);
    return Value{};
  }
  if (reply.handle == 0) {
    TLS_LOG("guest open %s:%d invalid handle", host.c_str(), port);
    state.ThrowNew("Ljava/io/IOException;", "TLS bridge open returned an invalid handle");
    *ok = false;
    return Value{};
  }
  TLS_LOG("guest open %s:%d OK handle=%lld", host.c_str(), port,
          static_cast<long long>(reply.handle));
  // 元数据自描述：handle 行由 native 前置（宿主不参与编号）。
  std::string metadata = "handle=" + std::to_string(reply.handle) + "\n" + reply.data;
  return MakeStr(state, Utf8ToUtf16(metadata), ok);
}

Value TlsNativeWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 4) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "TLS write args");
    *ok = false;
    return Value{};
  }
  const int64_t handle = args[0].l;
  VArray* data = static_cast<VArray*>(args[1].ref);
  const int32_t off = args[2].i;
  const int32_t len = args[3].i;
  if (data == nullptr || off < 0 || len < 0 || off > data->length - len) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "TLS write buffer");
    *ok = false;
    return Value{};
  }
  if (len == 0) return Value{};
  std::string bytes = ReadGuestBytes(data, off, len);
  if (len > 1000 && TlsPayloadDumpEnabled()) DumpJavaStackForDiag("tlsw");
  TLS_LOG("guest write begin handle=%lld bytes=%d", static_cast<long long>(handle), len);
  const int64_t id = TlsQueueWrite(handle, bytes);
  TlsReply reply;
  const bool wok = AwaitOk(state, id, 120000, &reply, ok);
  TLS_LOG("guest write handle=%lld bytes=%d %s", static_cast<long long>(handle), len,
          wok ? "OK" : "FAIL");
  if (wok) TlsDumpPayload("REQ", bytes);
  return Value{};
}

Value TlsNativeRead(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 3) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "TLS read args");
    *ok = false;
    return Value{};
  }
  const int64_t handle = args[0].l;
  int32_t so_timeout_ms = args[1].i;
  int32_t max_bytes = args[2].i;
  if (so_timeout_ms < 0) so_timeout_ms = 0;
  if (max_bytes <= 0) max_bytes = 1;
  if (max_bytes > 256 * 1024) max_bytes = 256 * 1024;
  TLS_LOG("guest read begin handle=%lld max=%d timeout=%d", static_cast<long long>(handle),
          max_bytes, so_timeout_ms);
  const int64_t id = TlsQueueRead(handle, max_bytes, so_timeout_ms);
  TlsReply reply;
  if (!TlsAwaitReply(id, WaitBudget(so_timeout_ms, 120000), &reply)) {
    state.ThrowNew("Ljava/net/SocketTimeoutException;", "TLS bridge read reply timed out");
    *ok = false;
    return Value{};
  }
  if (reply.status == kTlsEof) {
    TLS_LOG("guest read handle=%lld EOF", static_cast<long long>(handle));
    Value r{};  // null = EOF（guest InputStream 映射 -1）
    return r;
  }
  if (reply.status != kTlsOk) {
    TLS_LOG("read handle=%lld failed status=%d: %s", static_cast<long long>(handle),
            reply.status, reply.data.c_str());
    ThrowTlsReply(state, reply);
    *ok = false;
    return Value{};
  }
  TLS_LOG("guest read handle=%lld bytes=%zu", static_cast<long long>(handle), reply.data.size());
  TlsDumpPayload("RSP", reply.data);
  return MakeByteArrayValue(state, reply.data, ok);
}

Value TlsNativeClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1) return Value{};
  const int64_t handle = args[0].l;
  TLS_LOG("guest close handle=%lld available=%d", static_cast<long long>(handle),
          TlsBridgeAvailable() ? 1 : 0);
  DumpJavaStackForDiag("tlsclose");
  if (handle == 0 || !TlsBridgeAvailable()) return Value{};
  const int64_t id = TlsQueueClose(handle);
  TlsReply reply;
  // close 尽力而为：宿主回复丢失不向 guest 抛（句柄已从 guest 视角释放）。
  TlsAwaitReply(id, 10000, &reply);
  return Value{};
}

}  // namespace nestvm::runtime

namespace nestvm::runtime {

// 宿主系统信任锚（X509TrustManager.getAcceptedIssuers 投影）：
// guest TrustManagerFactory 默认信任管理器暴露真实系统根证书集合。
Value TlsNativeTrustAnchors(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  if (!TlsBridgeAvailable()) {
    state.ThrowNew("Ljava/io/IOException;",
                   "TLS bridge unavailable: host TlsBridge thread is not running");
    *ok = false;
    return Value{};
  }
  const int64_t id = TlsQueueTrustAnchors();
  TlsReply reply;
  if (!AwaitOk(state, id, 30000, &reply, ok)) return Value{};
  return MakeStr(state, Utf8ToUtf16(reply.data), ok);
}

}  // namespace nestvm::runtime
