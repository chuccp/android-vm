#pragma once
// framework 侧服务组件解析入口：具体 manifest 服务索引由上层诊断/包管理模块
// 通过显式注入提供，framework 不反向依赖 diagnostics。

#include <atomic>
#include <string>

namespace nestvm::runtime {
struct VMState;
struct VObject;
}  // namespace nestvm::runtime

namespace nestvm::framework {

using ServiceComponentResolver = bool (*)(runtime::VMState& state,
                                          runtime::VObject* intent,
                                          std::string* package_name,
                                          std::string* class_name);

inline std::atomic<ServiceComponentResolver>& ServiceComponentResolverSlot() {
  static std::atomic<ServiceComponentResolver> resolver{nullptr};
  return resolver;
}

inline void SetServiceComponentResolver(ServiceComponentResolver resolver) {
  ServiceComponentResolverSlot().store(resolver, std::memory_order_release);
}

inline bool ResolveServiceComponent(runtime::VMState& state,
                                    runtime::VObject* intent,
                                    std::string* package_name,
                                    std::string* class_name) {
  ServiceComponentResolver resolver =
      ServiceComponentResolverSlot().load(std::memory_order_acquire);
  if (resolver == nullptr) return false;
  return resolver(state, intent, package_name, class_name);
}

}  // namespace nestvm::framework