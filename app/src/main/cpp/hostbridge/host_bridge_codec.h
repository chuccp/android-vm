#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <utility>

namespace nestvm::runtime::hostbridge {

inline void AppendI32(std::string* out, int32_t value) {
  out->append(reinterpret_cast<const char*>(&value), sizeof(value));
}

inline void AppendI64(std::string* out, int64_t value) {
  out->append(reinterpret_cast<const char*>(&value), sizeof(value));
}

inline void AppendString(std::string* out, const std::string& value) {
  AppendI32(out, static_cast<int32_t>(value.size()));
  out->append(value);
}

template <typename Request, size_t Capacity>
class BoundedMailbox {
 public:
  void Push(Request request) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (requests_.size() >= Capacity) requests_.pop_front();
      requests_.push_back(std::move(request));
    }
    ready_.notify_one();
  }

  bool Take(Request* out, int timeout_ms) {
    if (out == nullptr) return false;
    std::unique_lock<std::mutex> lock(mu_);
    if (!ready_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                         [this] { return !requests_.empty(); })) {
      return false;
    }
    *out = std::move(requests_.front());
    requests_.pop_front();
    return true;
  }

 private:
  std::mutex mu_;
  std::condition_variable ready_;
  std::deque<Request> requests_;
};

}  // namespace nestvm::runtime::hostbridge
