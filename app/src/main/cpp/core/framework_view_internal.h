#pragma once

#include <cstdint>
#include <unordered_map>

#include "core/framework_builtins.h"
#include "vm/runtime_state.h"

namespace dexvm::runtime {

std::unordered_map<VObject *, ClickEntry> &ClickRegistry(VMState &state);
uint64_t &ClickGen(VMState &state);
ClickEntry *FindClickEntry(VMState &state, VObject *view);
VObject *FindClickListener(VMState &state, VObject *view);
VObject *FindLongClickListener(VMState &state, VObject *view);
VObject *FindPopupByToken(VMState &state, uint32_t token);
void UnregisterPopup(VMState &state, VObject *popup);

} // namespace dexvm::runtime
