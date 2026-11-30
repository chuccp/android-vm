#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/vm_types.h"

namespace dexvm::runtime {

struct VMState;

// Instantiates a boot-classpath/lib class through its matching <init>.
VObject* NewLibObject(VMState& state, const char* descriptor,
                      std::vector<std::string> params, const Value* args,
                      size_t arg_count, bool* ok);

}  // namespace dexvm::runtime
