#include "framework/intrinsics/framework_api/resource_args.h"

#include "framework/intrinsics/framework_api/misc.h"

namespace nestvm::runtime {
namespace {

struct StringResourceArg {
  const char* owner;
  const char* method;
  int index;
  const char* target_descriptor;
};

// 上下文层的资源参数声明：这些 API 的参数是 @StringRes，必须先在 guest 资源表
// 里解析成 CharSequence 再跨 seam（宿主资源表与 guest APK 的 id 空间不通）。
constexpr StringResourceArg kStringResourceArgs[] = {
    {"Landroid/widget/TextView;", "setText", 0, "(Ljava/lang/CharSequence;)V"},
    {"Landroid/widget/TextView;", "setHint", 0, "(Ljava/lang/CharSequence;)V"},
};

const StringResourceArg* FindStringResourceArg(const char* owner_descriptor,
                                               const char* method_name,
                                               int index) {
  if (owner_descriptor == nullptr || method_name == nullptr) return nullptr;
  for (const auto& entry : kStringResourceArgs) {
    if (entry.index != index) continue;
    if (std::string(entry.owner) != owner_descriptor) continue;
    if (std::string(entry.method) != method_name) continue;
    return &entry;
  }
  return nullptr;
}

}  // namespace

const char* StringResourceArgumentTarget(const char* owner_descriptor,
                                         const char* method_name, int index) {
  const StringResourceArg* entry =
      FindStringResourceArg(owner_descriptor, method_name, index);
  return entry == nullptr ? nullptr : entry->target_descriptor;
}

bool ResolveStringResourceArgument(VMState& state, VObject* receiver,
                                   const char* owner_descriptor,
                                   const char* method_name, int index,
                                   int32_t resource_id, std::string* out) {
  if (FindStringResourceArg(owner_descriptor, method_name, index) == nullptr) {
    return false;
  }
  return ResolveGuestStringResource(state, receiver, resource_id, out);
}

}  // namespace nestvm::runtime
