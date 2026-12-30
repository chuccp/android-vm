#include <android/log.h>
#include <stdarg.h>

#include <atomic>
#if defined(__ANDROID__)
#include <cstring>
#include <sys/system_properties.h>
#endif

// fork() 子进程只保留当前线程；父进程其他线程在 fork 瞬间可能正持有
// ART/liblog 的日志互斥锁，子进程若继续走 __android_log_print 会永久死锁
// （futex_wait），导致 libDexHelper 的反篡改子进程卡住并持续占用内存。
// 子进程返回 guest 前调用本函数静默 VM 内部日志；真实 logcat 输出由宿主
// 或 guest 自行处理。
static std::atomic<bool> g_nestvm_fork_child{false};

extern "C" void nestvm_mark_fork_child_logging_suppressed() {
#if defined(__ANDROID__)
  char buf[PROP_VALUE_MAX] = {};
  if (__system_property_get("debug.nestvm.forklog", buf) > 0 &&
      std::strcmp(buf, "1") == 0) {
    return;
  }
#endif
  g_nestvm_fork_child.store(true, std::memory_order_release);
}

extern "C" int nestvm_android_log_print(int prio, const char* tag,
                                       const char* fmt, ...) {
  if (g_nestvm_fork_child.load(std::memory_order_acquire)) return 0;
  va_list ap;
  va_start(ap, fmt);
  const int result = __android_log_vprint(prio, tag, fmt, ap);
  va_end(ap);
  return result;
}
