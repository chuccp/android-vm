// Host-test link stub for the guest-task context hook seam. Tests that do not
// link the coroutine scheduler only need this symbol to satisfy core builtins.

#include "coroutine/scheduler_ops.h"

namespace dexvm::runtime {

void SetGuestTaskContextHooks(const GuestTaskContextHooks*) {}

const GuestTaskContextHooks* GuestTaskContextHooksCurrent() {
  return nullptr;
}

}  // namespace dexvm::runtime
