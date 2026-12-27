#pragma once

namespace nestvm::runtime {
struct VMState;

void GuestEventLoopInit();
void GuestEventLoopClose();
// 标记本线程正在执行该会话的 UI tick（EnterUiTask/ExitUiTask 配对）。tick 期间
// 帧循环不会阻塞在 epoll 上，本线程自身的 post/requestLayout/invalidate 无需
// 写 eventfd；后台线程的唤醒不受影响。
void GuestEventLoopUiTickBegin(VMState* state);
void GuestEventLoopUiTickEnd(VMState* state);

void GuestEventLoopWake();
void GuestEventLoopWakeForState(VMState* state);
int GuestEventLoopWaitMs(int timeout_ms);
int GuestEventLoopWaitMsForState(VMState* state, int timeout_ms);
}  // namespace nestvm::runtime
