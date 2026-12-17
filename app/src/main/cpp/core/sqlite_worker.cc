#include "core/sqlite_worker.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "core/thread_runtime.h"

namespace dexvm::runtime {
namespace {

struct SqlitePendingRequest {
  uint64_t id = 0;
  uint64_t lane = 0;
  int32_t op = 0;
  std::string payload;
  bool done = false;
  std::string response;
};

std::mutex g_sqlite_mu;
std::condition_variable g_sqlite_cv;
std::deque<std::shared_ptr<SqlitePendingRequest>> g_sqlite_pending;
std::unordered_map<uint64_t, std::shared_ptr<SqlitePendingRequest>> g_sqlite_inflight;
uint64_t g_sqlite_next_id = 1;

void PutI32(std::string* out, int32_t v) {
  uint32_t u = static_cast<uint32_t>(v);
  out->push_back(static_cast<char>(u & 0xff));
  out->push_back(static_cast<char>((u >> 8) & 0xff));
  out->push_back(static_cast<char>((u >> 16) & 0xff));
  out->push_back(static_cast<char>((u >> 24) & 0xff));
}

void PutI64(std::string* out, int64_t v) {
  uint64_t u = static_cast<uint64_t>(v);
  for (int i = 0; i < 8; ++i) {
    out->push_back(static_cast<char>((u >> (i * 8)) & 0xff));
  }
}

uint64_t CurrentSqliteLaneId() {
  void* handle = CurrentGuestThreadHandle();
  if (handle != nullptr) return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
  return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&g_sqlite_mu));
}

}  // namespace

bool TakeHostSqliteRequest(std::string* encoded, int timeout_ms) {
  if (encoded == nullptr) return false;
  std::shared_ptr<SqlitePendingRequest> request;
  {
    std::unique_lock<std::mutex> lock(g_sqlite_mu);
    if (g_sqlite_pending.empty()) {
      g_sqlite_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 1),
                           [] { return !g_sqlite_pending.empty(); });
    }
    if (g_sqlite_pending.empty()) return false;
    request = g_sqlite_pending.front();
    g_sqlite_pending.pop_front();
  }
  encoded->clear();
  PutI64(encoded, static_cast<int64_t>(request->id));
  PutI64(encoded, static_cast<int64_t>(request->lane));
  PutI32(encoded, request->op);
  PutI32(encoded, static_cast<int32_t>(request->payload.size()));
  encoded->append(request->payload);
  return true;
}

void CompleteHostSqliteRequest(uint64_t id, const std::string& response) {
  std::lock_guard<std::mutex> lock(g_sqlite_mu);
  auto found = g_sqlite_inflight.find(id);
  if (found == g_sqlite_inflight.end()) return;
  found->second->response = response;
  found->second->done = true;
  g_sqlite_cv.notify_all();
}

bool RequestHostSqlite(int32_t op, const std::string& payload,
                       std::string* response, int timeout_ms) {
  if (response == nullptr) return false;
  auto request = std::make_shared<SqlitePendingRequest>();
  request->op = op;
  request->payload = payload;
  request->lane = CurrentSqliteLaneId();
  {
    std::lock_guard<std::mutex> lock(g_sqlite_mu);
    request->id = g_sqlite_next_id++;
    g_sqlite_inflight[request->id] = request;
    g_sqlite_pending.push_back(request);
  }
  g_sqlite_cv.notify_all();
  std::unique_lock<std::mutex> lock(g_sqlite_mu);
  bool done = g_sqlite_cv.wait_for(
      lock, std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 30000),
      [&] { return request->done; });
  g_sqlite_inflight.erase(request->id);
  if (!done) return false;
  *response = request->response;
  return true;
}

}  // namespace dexvm::runtime