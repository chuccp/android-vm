#include "framework/ui_dispatcher.h"

#include "framework/intrinsics/framework_builtins.h"
#include "core/event_loop.h"
#include "core/interpreter.h"
#include "core/runtime_state.h"

namespace nestvm::framework {

void UiTaskSerialGate::Enter() {
  mutex_.lock();
  held_.store(true, std::memory_order_release);
}

void UiTaskSerialGate::Exit() {
  held_.store(false, std::memory_order_release);
  mutex_.unlock();
}

void FrameScheduler::OnFrame(int64_t frame_time_nanos, bool pending_callbacks) {
  frame_time_nanos_.store(frame_time_nanos, std::memory_order_relaxed);
  pending_.store(pending_callbacks, std::memory_order_release);
}

void GuestUiDispatcher::EnterUiTask() {
  serial_gate_.Enter();
  // tick 执行期间帧循环不会阻塞在事件循环上：本线程自身的 post/置脏无需
  // 写 eventfd（后台线程与宿主线程照常唤醒）。
  nestvm::runtime::GuestEventLoopUiTickBegin(&state_);
}

void GuestUiDispatcher::ExitUiTask() {
  nestvm::runtime::GuestEventLoopUiTickEnd(&state_);
  serial_gate_.Exit();
}

bool GuestUiDispatcher::BeginFrame(int64_t frame_time_nanos) {
  state_.guest.view.frame_token++;
  bool pending = false;
  nestvm::runtime::DispatchGuestChoreographerFrame(
      state_, frame_time_nanos, &pending);
  frame_scheduler_.OnFrame(frame_time_nanos, pending);
  return pending;
}

bool GuestUiDispatcher::PumpMessages(std::string* error, size_t* dispatched) {
  // 实时 UI tick 公平预算：应用 Handler 自投递消息时，
  // 单个 tick 最多派发 8 条/16ms，保证输入与 traversal 不会被消息洪水饿死。
  return nestvm::runtime::PumpLooperQueuesRealtimeBudget(
      state_, error, dispatched, /*max_messages=*/8, /*time_budget=*/true);
}

}  // namespace nestvm::framework
