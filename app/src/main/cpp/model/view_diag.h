#pragma once
// view 取证诊断（-DNESTVM_VIEW_DIAG=1 构建；只做有上限的计数与首命中日志）。
// 无 VM 依赖的通用诊断头，供 core/framework/apk_resources 共用。

#ifndef NESTVM_VIEW_DIAG
#define NESTVM_VIEW_DIAG 0
#endif

#if NESTVM_VIEW_DIAG

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

#if defined(__ANDROID__)
#include <android/log.h>
#include <unistd.h>
#define NESTVM_VIEW_LOG(...) \
  __android_log_print(ANDROID_LOG_INFO, "NestVmViewDiag", __VA_ARGS__)
#else
#define NESTVM_VIEW_LOG(...) ((void)0)
#endif

namespace nestvm::runtime {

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

}  // namespace nestvm::runtime

#endif  // NESTVM_VIEW_DIAG