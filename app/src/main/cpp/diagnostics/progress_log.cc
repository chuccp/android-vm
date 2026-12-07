#include "diagnostics/progress_log.h"

#include <mutex>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace dexvm::diagnostics {
namespace {

constexpr size_t kMaxProgressBytes = 192 * 1024;
constexpr size_t kRetainedProgressBytes = 96 * 1024;

std::mutex g_progress_mutex;
std::string g_progress_log;

}  // namespace

void AppendProgress(const std::string& line) {
  {
    std::lock_guard<std::mutex> lock(g_progress_mutex);
    if (g_progress_log.size() > kMaxProgressBytes) {
      g_progress_log.erase(0, g_progress_log.size() - kRetainedProgressBytes);
    }
    g_progress_log += line;
    g_progress_log += '\n';
  }
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "DexVmProgress", "%s", line.c_str());
#endif
}

void ClearProgress() {
  std::lock_guard<std::mutex> lock(g_progress_mutex);
  g_progress_log.clear();
}

std::string SnapshotProgress() {
  std::lock_guard<std::mutex> lock(g_progress_mutex);
  return g_progress_log;
}

}  // namespace dexvm::diagnostics
