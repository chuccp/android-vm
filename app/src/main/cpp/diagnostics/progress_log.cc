#include "diagnostics/progress_log.h"

#include <mutex>

#include "runtime_session/app_process_manager.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace nestvm::diagnostics {
namespace {

constexpr size_t kMaxProgressBytes = 192 * 1024;
constexpr size_t kRetainedProgressBytes = 96 * 1024;

std::mutex g_progress_mutex;
std::string g_progress_log;

}  // namespace

void AppendProgress(const std::string& line) {
  if (auto process = nestvm::session::CurrentAppProcess()) {
    {
      std::lock_guard<std::mutex> lock(process->progress_mu);
      if (process->progress.size() > kMaxProgressBytes) {
        process->progress.erase(
            0, process->progress.size() - kRetainedProgressBytes);
      }
      process->progress += line;
      process->progress += '\n';
    }
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmProgress", "%s", line.c_str());
#endif
    return;
  }
  {
    std::lock_guard<std::mutex> lock(g_progress_mutex);
    if (g_progress_log.size() > kMaxProgressBytes) {
      g_progress_log.erase(0, g_progress_log.size() - kRetainedProgressBytes);
    }
    g_progress_log += line;
    g_progress_log += '\n';
  }
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmProgress", "%s", line.c_str());
#endif
}

void ClearProgress() {
  if (auto process = nestvm::session::AppProcessManager::Instance().Active()) {
    std::lock_guard<std::mutex> lock(process->progress_mu);
    process->progress.clear();
    return;
  }
  std::lock_guard<std::mutex> lock(g_progress_mutex);
  g_progress_log.clear();
}

std::string SnapshotProgress() {
  if (auto process = nestvm::session::AppProcessManager::Instance().Active()) {
    std::lock_guard<std::mutex> lock(process->progress_mu);
    return process->progress;
  }
  std::lock_guard<std::mutex> lock(g_progress_mutex);
  return g_progress_log;
}

}  // namespace nestvm::diagnostics
