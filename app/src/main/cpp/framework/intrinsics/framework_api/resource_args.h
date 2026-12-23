#pragma once

#include <cstdint>
#include <string>

namespace nestvm::runtime {

struct VMState;
struct VObject;

// 资源 id 参数的上下文声明与解析。
//
// 资源 id 的解释权属于 guest Context/Resources（AOSP：Resources.getText(id) 查本应用
// resources.arsc），不属于任何 widget。这里把「哪个 API 的哪个参数是字符串资源 id」
// 声明成上下文层的表，widget 派发只查表并调用 GuestStringResourceArgumentTarget /
// ResolveStringResourceArgument，不再出现任何 widget 专属分支。

// 参数位是字符串资源 id 时返回解析后接收它的宿主方法描述符；否则 nullptr。
const char* StringResourceArgumentTarget(const char* owner_descriptor,
                                         const char* method_name, int index);

// 用 guest Context/Resources 解析 resource_id；未声明的参数位返回 false。
bool ResolveStringResourceArgument(VMState& state, VObject* receiver,
                                   const char* owner_descriptor,
                                   const char* method_name, int index,
                                   int32_t resource_id, std::string* out);

}  // namespace nestvm::runtime
