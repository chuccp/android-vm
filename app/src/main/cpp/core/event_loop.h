#pragma once

namespace nestvm::runtime {
struct VMState;

void GuestEventLoopInit();
void GuestEventLoopClose();
void GuestEventLoopWake();
void GuestEventLoopWakeForState(VMState* state);
int GuestEventLoopWaitMs(int timeout_ms);
int GuestEventLoopWaitMsForState(VMState* state, int timeout_ms);
}  // namespace nestvm::runtime
