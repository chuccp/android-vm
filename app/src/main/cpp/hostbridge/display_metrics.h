#pragma once

// guest 显示度量面（density/densityDpi/scaledDensity/xdpi/ydpi）单一来源：跟随宿主。
// 宿主 Java 经 nativeSetHostValues 推 display.* 键（HostServiceSnapshot.push），
// guest 侧在这里读；宿主未推值时回退历史口径 2.0 / 320。
// AppProcessManager 的多个 VM 实例同进程，host values 为进程级共享，无需按实例传参。

#include <cstdint>
#include <cstdlib>
#include <string>

#include "hostbridge/host_values.h"

namespace nestvm::runtime {

inline float HostMetricFloat(const char* key, float fallback) {
  std::string raw;
  if (!nestvm::hostbridge::GetHostValue(key, &raw) || raw.empty()) return fallback;
  char* end = nullptr;
  const float value = std::strtof(raw.c_str(), &end);
  if (end == raw.c_str() || !(value > 0.0f)) return fallback;
  return value;
}

inline int32_t HostMetricInt(const char* key, int32_t fallback) {
  std::string raw;
  if (!nestvm::hostbridge::GetHostValue(key, &raw) || raw.empty()) return fallback;
  char* end = nullptr;
  const long value = std::strtol(raw.c_str(), &end, 10);
  if (end == raw.c_str() || value <= 0 || value > 100000) return fallback;
  return static_cast<int32_t>(value);
}

inline float GuestDensity() { return HostMetricFloat("display.density", 2.0f); }

inline float GuestScaledDensity() {
  return HostMetricFloat("display.scaledDensity", GuestDensity());
}

inline int32_t GuestDensityDpi() { return HostMetricInt("display.densityDpi", 320); }

inline float GuestXdpi() {
  return HostMetricFloat("display.xdpi", static_cast<float>(GuestDensityDpi()));
}

inline float GuestYdpi() {
  return HostMetricFloat("display.ydpi", static_cast<float>(GuestDensityDpi()));
}

}  // namespace nestvm::runtime
