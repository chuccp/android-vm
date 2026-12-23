#include "core/sqlite_worker.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>

#include "core/thread_runtime.h"
#include "core/scope_state.h"

namespace nestvm::runtime {
namespace {

struct SqlitePendingRequest {
  uint64_t id = 0;
  uint64_t lane = 0;
  int32_t op = 0;
  std::string payload;
  bool done = false;
  bool cancelled = false;
  VMState* owner = nullptr;  // 发起会话（多 AppProcess 常驻：reset 只影响本会话）
  std::string response;
};

std::mutex g_sqlite_mu;
std::condition_variable g_sqlite_cv;
std::deque<std::shared_ptr<SqlitePendingRequest>> g_sqlite_pending;
std::unordered_map<uint64_t, std::shared_ptr<SqlitePendingRequest>> g_sqlite_inflight;
uint64_t g_sqlite_next_id = 1;
// 仍在运行的会话（发起过 SQLite 请求且尚未 Reset）。只有最后一个会话结束时
// 才通知宿主关闭全部 SQLite lane；否则会误关其他后台 AppProcess 的连接。
std::set<VMState*> g_sqlite_live_owners;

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
  if (found->second->cancelled) {
    g_sqlite_inflight.erase(found);
    return;
  }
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
  request->owner = scope::CurrentVMState();
  {
    std::lock_guard<std::mutex> lock(g_sqlite_mu);
    request->id = g_sqlite_next_id++;
    g_sqlite_live_owners.insert(request->owner);
    g_sqlite_inflight[request->id] = request;
    g_sqlite_pending.push_back(request);
  }
  g_sqlite_cv.notify_all();
  std::unique_lock<std::mutex> lock(g_sqlite_mu);
  bool done = g_sqlite_cv.wait_for(
      lock, std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 30000),
      [&] { return request->done || request->cancelled; });
  g_sqlite_inflight.erase(request->id);
  if (!done || request->cancelled) return false;
  *response = request->response;
  return true;
}

void ResetHostSqliteSession() {
  VMState* owner = scope::CurrentVMState();
  bool last_owner = false;
  {
    std::lock_guard<std::mutex> lock(g_sqlite_mu);
    // 仅让当前会话的请求 fail-fast：阻塞在宿主 SQLite lane 上的本会话 guest
    // 线程必须立即醒来；其他后台 AppProcess 的请求/连接不受影响。
    for (auto it = g_sqlite_pending.begin(); it != g_sqlite_pending.end();) {
      if ((*it)->owner == owner) {
        (*it)->cancelled = true;
        (*it)->done = true;
        it = g_sqlite_pending.erase(it);
      } else {
        ++it;
      }
    }
    for (auto& entry : g_sqlite_inflight) {
      if (entry.second->owner == owner) {
        entry.second->cancelled = true;
        entry.second->done = true;
      }
    }
    bool had_owner = g_sqlite_live_owners.erase(owner) > 0;
    last_owner = had_owner && g_sqlite_live_owners.empty();
  }
  g_sqlite_cv.notify_all();
  if (!last_owner) return;
  auto reset = std::make_shared<SqlitePendingRequest>();
  {
    std::lock_guard<std::mutex> lock(g_sqlite_mu);
    reset->id = g_sqlite_next_id++;
    reset->op = kSqliteOpResetSession;
    reset->lane = 0;
    reset->owner = owner;
    g_sqlite_inflight[reset->id] = reset;
    g_sqlite_pending.push_back(reset);
  }
  g_sqlite_cv.notify_all();
  std::unique_lock<std::mutex> lock(g_sqlite_mu);
  g_sqlite_cv.wait_for(lock, std::chrono::milliseconds(1500),
                       [&] { return reset->done; });
  g_sqlite_inflight.erase(reset->id);
}

}  // namespace nestvm::runtime