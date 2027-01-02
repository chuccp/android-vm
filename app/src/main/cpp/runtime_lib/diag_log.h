#pragma once

// Verbose diagnostics are opt-in via the standard Android debug property so
// production cold paths do not pay logcat/syscall cost. Generic for all apps.
#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>

namespace nestvm::runtime {
inline bool VerboseDiagnosticsEnabled() {
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.verbose", value) > 0) {
      return value[0] == '1' || value[0] == 'y' || value[0] == 'Y';
    }
    return false;
  }();
  return enabled;
}

inline bool NetIoDiagnosticsEnabled() {
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.netio", value) > 0) {
      return value[0] == '1' || value[0] == 'y' || value[0] == 'Y';
    }
    return false;
  }();
  return enabled;
}

inline bool PerfDiagnosticsEnabled() {
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.perf", value) > 0) {
      return value[0] == '1' || value[0] == 'y' || value[0] == 'Y';
    }
    return false;
  }();
  return enabled;
}
}  // namespace nestvm::runtime

#define NESTVM_VERBOSE_LOGI(tag, ...)                                  \
  do {                                                                \
    if (::nestvm::runtime::VerboseDiagnosticsEnabled()) {              \
      __android_log_print(ANDROID_LOG_INFO, tag, __VA_ARGS__);        \
    }                                                                 \
  } while (0)
#define NESTVM_DEBUG_LOGI(tag, ...) NESTVM_VERBOSE_LOGI(tag, __VA_ARGS__)
#else
#define NESTVM_VERBOSE_LOGI(tag, ...) ((void)0)
#define NESTVM_DEBUG_LOGI(tag, ...) ((void)0)
#endif
