#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace nestvm::runtime {
struct VMState;
}

namespace nestvm::framework {

// Serializes one AppProcess's UI critical sections. Guest UI work executes on
// the session's main GuestTask; other GuestTasks must submit work through the
// main Looper instead of entering this gate concurrently.
class UiTaskSerialGate {
 public:
  class Scope {
   public:
    explicit Scope(UiTaskSerialGate& gate) : gate_(gate) { gate_.Enter(); }
    ~Scope() { gate_.Exit(); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

   private:
    UiTaskSerialGate& gate_;
  };

  void Enter();
  void Exit();
  bool Held() const { return held_.load(std::memory_order_acquire); }

 private:
  std::mutex mutex_;
  std::atomic<bool> held_{false};
};

// Tracks the frame boundary driven by the session loop. Guest Looper/Handler
// queues remain in runtime-lib; this scheduler only records when the host loop
// must continue producing frames for pending Choreographer callbacks.
class FrameScheduler {
 public:
  void OnFrame(int64_t frame_time_nanos, bool pending_callbacks);
  int64_t frame_time_nanos() const {
    return frame_time_nanos_.load(std::memory_order_relaxed);
  }
  bool has_pending_frame_work() const {
    return pending_.load(std::memory_order_acquire);
  }

 private:
  std::atomic<int64_t> frame_time_nanos_{0};
  std::atomic<bool> pending_{false};
};

// Per-AppProcess UI dispatcher. GuestLooper/GuestMessageQueue/GuestHandler are
// the runtime-lib Android classes (Looper/MessageQueue/Handler) and the Guest
// frame callback source is android.view.Choreographer; this class is the C++
// frame-loop integration and serialization owner.
class GuestUiDispatcher {
 public:
  explicit GuestUiDispatcher(runtime::VMState& state) : state_(state) {}

  void EnterUiTask();
  void ExitUiTask();

  // Called at the start of each UI frame. Dispatches pending Choreographer
  // callbacks and records whether more frame work remains.
  bool BeginFrame(int64_t frame_time_nanos);
  // Dispatches due Guest main-Looper messages.
  bool PumpMessages(std::string* error, size_t* dispatched);

  bool has_pending_frame_work() const {
    return frame_scheduler_.has_pending_frame_work();
  }
  const FrameScheduler& frame_scheduler() const { return frame_scheduler_; }

 private:
  runtime::VMState& state_;
  UiTaskSerialGate serial_gate_;
  FrameScheduler frame_scheduler_;
};

}  // namespace nestvm::framework
