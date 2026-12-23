#include "core/lib_object_factory.h"

#include <string>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "core/builtins.h"
#include "core/exception.h"
#include "core/interpreter.h"

namespace nestvm::runtime {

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

VObject* NewDirectByteBufferObject(VMState& state, int64_t address,
                                   int32_t capacity, bool* ok) {
  Value args[3] = {};
  args[0].l = address;
  args[1].i = capacity;
  args[2].ref = nullptr;
  return NewLibObject(state, "Ljava/nio/DirectByteBuffer;",
                      {"J", "I", "Ljava/lang/Object;"}, args, 3, ok);
}

}  // namespace nestvm::runtime
