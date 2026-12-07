#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "core/interpreter.h"
#include "core/vm_types.h"

namespace dexvm::runtime {

enum class VirtualCallFailure {
  kThrow,
  kReturnFalse,
  kReturnTrue,
};

struct VirtualCallPolicy {
  bool throw_on_null = true;
  VirtualCallFailure missing_method = VirtualCallFailure::kThrow;
  const char* null_message = "call virtual on null";
  const char* missing_message = "";
};

inline bool InvokeVirtualByName(VMState& state, VObject* receiver, const char* name,
                                std::vector<std::string> params,
                                const char* return_type, const Value* args,
                                size_t arg_count, Value* result,
                                VirtualCallPolicy policy = {}) {
  if (receiver == nullptr || receiver->klass == nullptr) {
    if (policy.throw_on_null) {
      state.ThrowNew("Ljava/lang/NullPointerException;", policy.null_message);
    }
    return false;
  }

  VMethod probe;
  probe.name = name;
  probe.param_types = std::move(params);
  probe.return_type = return_type;
  VMethod* method = receiver->klass->FindInterfaceImpl(&probe);
  if (method == nullptr) {
    switch (policy.missing_method) {
      case VirtualCallFailure::kThrow:
        state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                       policy.missing_message[0] == '\0' ? name
                                                         : policy.missing_message);
        return false;
      case VirtualCallFailure::kReturnFalse:
        return false;
      case VirtualCallFailure::kReturnTrue:
        return true;
    }
  }

  std::vector<Value> full_args;
  full_args.reserve(arg_count + 1);
  Value self{};
  self.ref = receiver;
  full_args.push_back(self);
  for (size_t i = 0; i < arg_count; ++i) full_args.push_back(args[i]);

  Value call_result{};
  if (!InvokeMethod(state, method, full_args.data(), full_args.size(), &call_result)) {
    return false;
  }
  if (result != nullptr) *result = call_result;
  return true;
}

}  // namespace dexvm::runtime
