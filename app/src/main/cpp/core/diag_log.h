#pragma once

// Verbose diagnostics are opt-in via the standard Android debug property so
// production cold paths do not pay logcat/syscall cost. Generic for all apps.
#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>

namespace dexvm::runtime {
inline bool VerboseDiagnosticsEnabled() {
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.dexvm.verbose", value) > 0) {
      return value[0] == '1' || value[0] == 'y' || value[0] == 'Y';
    }
    return false;
  }();
  return enabled;
}
}  // namespace dexvm::runtime

#define DEXVM_VERBOSE_LOGI(tag, ...)                                  \
  do {                                                                \
    if (::dexvm::runtime::VerboseDiagnosticsEnabled()) {              \
      __android_log_print(ANDROID_LOG_INFO, tag, __VA_ARGS__);        \
    }                                                                 \
  } while (0)
#else
#define DEXVM_VERBOSE_LOGI(tag, ...) ((void)0)
#endif
