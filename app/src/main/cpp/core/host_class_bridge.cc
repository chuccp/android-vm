#include "core/host_class_bridge.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace dexvm::runtime {
namespace {

struct HostClassRequest {
  uint64_t id = 0;
  std::string class_name;
  std::string result;
  bool done = false;
};

std::mutex g_class_mu;
std::condition_variable g_class_cv;
std::deque<std::shared_ptr<HostClassRequest>> g_class_pending;
std::unordered_map<uint64_t, std::shared_ptr<HostClassRequest>> g_class_inflight;
uint64_t g_class_next_id = 1;

}  // namespace

bool RequestHostViewProbe(const std::string& class_name, std::string* result,
                          int timeout_ms) {
  std::shared_ptr<HostClassRequest> request;
  {
    std::lock_guard<std::mutex> lock(g_class_mu);
    request = std::make_shared<HostClassRequest>();
    request->id = g_class_next_id++;
    request->class_name = class_name;
    g_class_pending.push_back(request);
  }
  g_class_cv.notify_all();
  std::unique_lock<std::mutex> lock(g_class_mu);
  if (!g_class_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                           [&] { return request->done; })) {
    g_class_inflight.erase(request->id);
    return false;
  }
  if (result != nullptr) *result = request->result;
  g_class_inflight.erase(request->id);
  return true;
}

uint64_t HostClassNextRequest() {
  std::unique_lock<std::mutex> lock(g_class_mu);
  g_class_cv.wait(lock, [] { return !g_class_pending.empty(); });
  std::shared_ptr<HostClassRequest> request = g_class_pending.front();
  g_class_pending.pop_front();
  g_class_inflight[request->id] = request;
  return request->id;
}

std::string HostClassRequestName(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_class_mu);
  auto found = g_class_inflight.find(id);
  return found != g_class_inflight.end() ? found->second->class_name : std::string();
}

void HostClassComplete(uint64_t id, const std::string& result) {
  std::shared_ptr<HostClassRequest> request;
  {
    std::lock_guard<std::mutex> lock(g_class_mu);
    auto found = g_class_inflight.find(id);
    if (found == g_class_inflight.end()) return;
    request = found->second;
    request->result = result;
    request->done = true;
  }
  g_class_cv.notify_all();
}

}  // namespace dexvm::runtime
