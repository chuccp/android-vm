#include "bridge/ui_bridge_input.h"

#include <string>

#include "core/builtins_api/unsafe.h"
#include "model/object_access.h"
#include "runtime_session/session_state.h"

namespace dexvm::bridge {

using dexvm::runtime::CallVirtual;
using dexvm::runtime::VMState;
using dexvm::runtime::VObject;
using dexvm::runtime::Value;

std::string InjectGuestObjectSelection(VMState* vm_state, uint32_t object_id,
                                       int32_t start, int32_t end) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " selection guest-session=absent";
  }
  VObject* target = FindGuestViewByObjectId(*vm_state, object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  Value args[2] = {};
  args[0].i = start;
  args[1].i = end;
  if (!CallVirtual(*vm_state, target, "setSelection", {"I", "I"}, "V", args, 2,
                   nullptr)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    vm_state->guest.text_selection[target] = {start, end};
  }
  return "dispatched objectId=" + std::to_string(object_id) + " selection=" +
         std::to_string(start) + ".." + std::to_string(end);
}

std::string InjectGuestObjectImeAction(VMState* vm_state, uint32_t object_id,
                                       int32_t action_id) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " ime-action guest-session=absent";
  }
  VObject* target = FindGuestViewByObjectId(*vm_state, object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.i = action_id;
  Value handled{};
  if (!CallVirtual(*vm_state, target, "onEditorAction", {"I"}, "Z", &arg, 1,
                   &handled)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) + " ime-action=" +
         std::to_string(action_id) + " handled=" +
         (handled.i != 0 ? "1" : "0");
}

}  // namespace dexvm::bridge
