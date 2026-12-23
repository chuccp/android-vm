#include "framework/intrinsics/framework_session.h"

#include "core/vm_types.h"
#include "framework/view_root_runtime.h"
#include "framework/intrinsics/framework_dialog.h"
#include "core/session_hooks.h"

namespace nestvm::runtime {
void ResetFrameworkResourcesSessionCaches();
void ResetFrameworkContentSessionCaches();
void ResetIntentIdentitySessionCaches();

namespace {
void ResetFrameworkSessionForVM(VMState* state) {
  ResetFrameworkResourcesSessionCaches();
  ResetFrameworkContentSessionCaches();
  ResetIntentIdentitySessionCaches();
  ResetDialogWindowsForState(state);
  nestvm::framework::ResetWindowManagerForState(state);
}
}  // namespace

void InstallFrameworkSessionResetHook() {
  SetFrameworkSessionResetHook(&ResetFrameworkSessionForVM);
}
}  // namespace nestvm::runtime
