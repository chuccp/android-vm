#include "core/builtins_api/common.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "core/lib_object_factory.h"

namespace nestvm::runtime {

Value VmFragmentManagerForActivity(VMState& state, VObject*, const Value* args, size_t n,
                                   bool* ok) {
  *ok = true;
  Value result{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "activity == null");
    *ok = false;
    return result;
  }
  VObject* activity = reinterpret_cast<VObject*>(args[0].ref);
  auto found = state.guest.activity.fragment_manager_by_activity.find(activity);
  if (found != state.guest.activity.fragment_manager_by_activity.end()) {
    result.ref = reinterpret_cast<ObjHeader*>(found->second);
    return result;
  }

  bool ctor_ok = true;
  Value activity_arg{};
  activity_arg.ref = reinterpret_cast<ObjHeader*>(activity);
  VObject* manager =
      NewLibObject(state, "Landroid/app/FragmentManager;", {"Landroid/app/Activity;"},
                   &activity_arg, 1, &ctor_ok);
  if (manager == nullptr) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "FragmentManager alloc failed");
    }
    *ok = false;
    return result;
  }
  state.guest.activity.fragment_manager_by_activity[activity] = manager;
  state.guest.activity.fragment_manager_host[manager] = activity;
  if (state.heap != nullptr) {
    state.heap->Pin(activity);
    state.heap->Pin(manager);
  }
  result.ref = reinterpret_cast<ObjHeader*>(manager);
  return result;
}

}  // namespace nestvm::runtime
