// VM-owned OS carrier thread handle.
//
// The handle owns OS thread lifetime only. It does not define Java Thread
// identity, JNIEnv, TLS, or scheduler task ownership.
#pragma once

#include <cstdint>
#include <thread>
#include <utility>

namespace dexvm::runtime_lib {

class CarrierThreadHandle {
 public:
  CarrierThreadHandle() = default;
  CarrierThreadHandle(const CarrierThreadHandle&) = delete;
  CarrierThreadHandle& operator=(const CarrierThreadHandle&) = delete;

  CarrierThreadHandle(CarrierThreadHandle&& other) noexcept
      : thread_(std::move(other.thread_)),
        external_(other.external_),
        external_id_(other.external_id_) {
    other.external_ = false;
    other.external_id_ = std::thread::id{};
  }

  CarrierThreadHandle& operator=(CarrierThreadHandle&& other) noexcept {
    if (this == &other) return *this;
    if (thread_.joinable()) thread_.join();
    thread_ = std::move(other.thread_);
    external_ = other.external_;
    external_id_ = other.external_id_;
    other.external_ = false;
    other.external_id_ = std::thread::id{};
    return *this;
  }

  template <typename Fn>
  bool Start(Fn&& fn) {
    if (thread_.joinable()) return false;
    external_ = false;
    external_id_ = std::thread::id{};
    thread_ = std::thread(std::forward<Fn>(fn));
    return true;
  }

  bool Join() {
    if (!thread_.joinable()) return false;
    thread_.join();
    return true;
  }

  bool Detach() {
    if (!thread_.joinable()) return false;
    thread_.detach();
    return true;
  }

  bool Joinable() const noexcept { return thread_.joinable(); }
  bool IsExternal() const noexcept { return external_; }

  std::thread::id Id() const noexcept {
    return external_ ? external_id_ : thread_.get_id();
  }

  static CarrierThreadHandle AdoptCurrent() {
    CarrierThreadHandle handle;
    handle.external_ = true;
    handle.external_id_ = std::this_thread::get_id();
    return handle;
  }

  static std::thread::id CurrentId() noexcept {
    return std::this_thread::get_id();
  }

  static uint32_t HardwareConcurrency() noexcept {
    const unsigned count = std::thread::hardware_concurrency();
    return count == 0 ? 1u : static_cast<uint32_t>(count);
  }

 private:
  std::thread thread_;
  bool external_ = false;
  std::thread::id external_id_{};
};

}  // namespace dexvm::runtime_lib
