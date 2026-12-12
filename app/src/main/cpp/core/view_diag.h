#pragma once
// view 取证诊断（TEMP DIAG；-DDEXVM_VIEW_DIAG=1 构建；见 docs/view-seam-remediation.md 附录 B）。
// 只做有上限的计数与首命中日志，不改变任何语义；关闭时本头文件不引入任何依赖。

#ifndef DEXVM_VIEW_DIAG
#define DEXVM_VIEW_DIAG 0
#endif

#if DEXVM_VIEW_DIAG

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

#include "core/intrinsic.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <unistd.h>
#define DEXVM_VIEW_LOG(...) \
  __android_log_print(ANDROID_LOG_INFO, "DexVmViewDiag", __VA_ARGS__)
#else
#define DEXVM_VIEW_LOG(...) ((void)0)
#endif

namespace dexvm::runtime {

inline std::mutex& ViewDiagMutex() {
  static std::mutex m;
  return m;
}

inline std::unordered_map<std::string, uint32_t>& ViewDiagCounts() {
  static std::unordered_map<std::string, uint32_t> counts;
  return counts;
}

inline uint32_t ViewDiagBump(const std::string& key) {
  std::lock_guard<std::mutex> lock(ViewDiagMutex());
  return ++ViewDiagCounts()[key];
}

inline size_t ViewDiagDistinct() {
  std::lock_guard<std::mutex> lock(ViewDiagMutex());
  return ViewDiagCounts().size();
}

// 由 core/framework_builtins.cc 提供：默认返回（no-op / 0 / null）intrinsic 判定。
bool IsDefaultReturnIntrinsic(IntrinsicFn fn);

}  // namespace dexvm::runtime

#endif  // DEXVM_VIEW_DIAG
