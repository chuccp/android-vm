// java.lang.invoke 运行库热路径 intrinsic。
// MethodHandles.reflectAs 被 HiddenApiBypass 等框架用于把 Unsafe 探测得到的
// ART 元数据令牌回映为真实 Field/Method/Constructor 镜像；VM 侧实现读取
// MethodHandle.vmArtToken，无令牌时按 MemberName 解析。

#include "core/builtins_runtime_hot.h"
#include "core/builtins_runtime_hot_internal.h"
#include "core/builtins_api/unsafe.h"

namespace nestvm::runtime {
namespace {

Value MethodHandlesReflectAs(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "MethodHandles.reflectAs");
    *ok = false;
    return Value{};
  }
  return ReflectAsMember(state, static_cast<VObject*>(args[0].ref),
                         static_cast<VObject*>(args[1].ref), ok);
}

}  // namespace

bool BindRuntimeInvokeIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/lang/invoke/MethodHandles;") {
    hot_internal::BindMethod(klass, "reflectAs",
                             {"Ljava/lang/Class;", "Ljava/lang/invoke/MethodHandle;"},
                             "Ljava/lang/reflect/Member;", MethodHandlesReflectAs);
    return true;
  }
  return false;
}

}  // namespace nestvm::runtime
