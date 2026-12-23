// 「内建注册集 == 派生集」一致性断言（防再犯核心，单一事实源）：
// 派生集 = core/builtin_classes.def（X 宏清单，构建打包排除集与注册面同源）；
// 注册集 = RegisterBuiltins/RegisterFrameworkBuiltins 显式注册的类名集；
// ClassLinker 自动生成的 primitive/array 类型不属于人工清单。
// 由 tools/runtime_coverage_tests.sh 编译并运行。
#include <cstdio>
#include <string>
#include <vector>

#include "core/builtins.h"
#include "core/class_linker.h"
#include "framework/intrinsics/framework_builtins.h"
#include "memory/heap.h"

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
  if (!cond) {
    std::printf("FAIL: %s\n", msg);
    g_failures++;
  } else {
    std::printf("PASS: %s\n", msg);
  }
}

}  // namespace

int main() {
  using nestvm::runtime::BuiltinClassManifest;
  using nestvm::runtime::ClassLinker;
  using nestvm::runtime::CoreBuiltinClassManifest;
  using nestvm::runtime::FrameworkBuiltinClassManifest;
  using nestvm::runtime::InternTable;
  using nestvm::runtime::RegisterBuiltins;
  using nestvm::runtime::RegisterFrameworkBuiltins;
  using nestvm::runtime::VerifyBuiltinClassSet;

  nestvm::mem::Heap heap;
  InternTable intern;
  ClassLinker linker(&heap, &intern);

  // 注册面内部自带 AssertBuiltinRegistration（不一致即 abort）；
  // 此处再做全量并集断言（内建注册集 == 派生集）。
  RegisterBuiltins(&linker);
  std::vector<std::string> registered;
  for (auto* k : linker.all_classes()) registered.push_back(k->descriptor);
  std::string error;
  Check(VerifyBuiltinClassSet(registered, CoreBuiltinClassManifest(), &error),
        "core registered set == core manifest (builtin_classes.def)");
  if (!error.empty()) std::printf("%s", error.c_str());

  RegisterFrameworkBuiltins(&linker);
  registered.clear();
  for (auto* k : linker.all_classes()) {
    const std::string& descriptor = k->descriptor;
    if (!descriptor.empty() && descriptor[0] == '[') continue;
    if (descriptor == "I" || descriptor == "J" || descriptor == "F" ||
        descriptor == "D" || descriptor == "Z" || descriptor == "B" ||
        descriptor == "S" || descriptor == "C" || descriptor == "V") {
      continue;
    }
    registered.push_back(descriptor);
  }
  error.clear();
  Check(VerifyBuiltinClassSet(registered, BuiltinClassManifest(), &error),
        "full registered set == full manifest (builtin_classes.def)");
  if (!error.empty()) std::printf("%s", error.c_str());

  // 清单类均已装入 class table（FindClass 可达）
  const std::vector<std::string>& manifest = BuiltinClassManifest();
  int missing = 0;
  for (const std::string& desc : manifest) {
    if (linker.FindClass(desc) == nullptr) {
      std::printf("FAIL: manifest class not in class table: %s\n", desc.c_str());
      missing++;
    }
  }
  Check(missing == 0, "all manifest classes reachable via FindClass");

  std::printf("builtin_manifest_smoke: %s (registered=%zu manifest=%zu core=%zu framework=%zu)\n",
              g_failures == 0 ? "PASS" : "FAIL", registered.size(), manifest.size(),
              CoreBuiltinClassManifest().size(), FrameworkBuiltinClassManifest().size());
  return g_failures == 0 ? 0 : 1;
}
