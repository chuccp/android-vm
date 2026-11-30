#include "core/lib_object_factory.h"

#include <string>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "core/builtins.h"
#include "core/exception.h"
#include "core/interpreter.h"

namespace dexvm::runtime {

VObject* NewLibObject(VMState& state, const char* desc, std::vector<std::string> params,
                      const Value* args, size_t n, bool* ok) {
  bool sink = true;
  if (ok == nullptr) ok = &sink;
  VClass* klass = state.linker->FindClass(desc);
  if (klass == nullptr || !CheckClassDefinition(state, klass) ||
      !state.linker->InitializeClass(klass, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/NoClassDefFoundError;", desc);
    }
    *ok = false;
    return nullptr;
  }
  VObject* object = state.linker->AllocObject(klass);
  if (object == nullptr) {
    ThrowOOM(state, desc);
    *ok = false;
    return nullptr;
  }
  for (auto& method : klass->direct_methods) {
    if (method.name != "<init>" || method.param_types != params) continue;
    std::vector<Value> full;
    full.reserve(n + 1);
    Value self{};
    self.ref = object;
    full.push_back(self);
    for (size_t i = 0; i < n; i++) full.push_back(args[i]);
    Value result{};
    if (!InvokeMethod(state, &method, full.data(), full.size(), &result) ||
        state.HasPendingException()) {
      *ok = false;
      return nullptr;
    }
    *ok = true;
    return object;
  }
  state.ThrowNew("Ljava/lang/NoSuchMethodError;", std::string(desc) + ".<init>");
  *ok = false;
  return nullptr;
}

}  // namespace dexvm::runtime
