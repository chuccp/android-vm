#include "framework/intrinsics/framework_builtins.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <cstdio>
#include <string>

#include "core/builtins_api/builtins.h"
#include "core/builtins_api/unsafe.h"
#include "framework/intrinsics/framework_api/common.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_api/view.h"
#include "core/interpreter.h"
#include "core/lib_object_factory.h"

namespace nestvm::runtime {

// ---- android.util.Log ----

// View.postOnAnimation：主线程帧回调（AOSP Choreographer 面）。VM 单协程泵下
// 等价 post 到主 Looper（view.post 语义；帧边界由泵点推进）。
Value ViewPostOnAnimation(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  return ViewPost(state, self, args, n, ok);
}

Value LogGetStackTraceString(VMState &state, VObject *self, const Value *args,
                             size_t n, bool *ok);

namespace {
Value LogPrint(VMState &state, VObject *self, const Value *args, size_t n,
               bool *ok, char level) {
  (void)state;
  (void)self;
  *ok = true;
  std::string tag = n >= 1 ? Mutf8Arg(args[0]) : "";
  std::string msg = n >= 2 ? Mutf8Arg(args[1]) : "";
  std::fprintf(stderr, "%c/%s: %s\n", level, tag.c_str(), msg.c_str());
  std::fflush(stderr);
#if defined(__ANDROID__)
  // 设备诊断面：guest Log.* 同步落 logcat（stderr 在 Android app 进程被丢弃，
  // 缺口归因需要 guest 侧日志可见）。
  int prio = level == 'V'   ? ANDROID_LOG_VERBOSE
             : level == 'D' ? ANDROID_LOG_DEBUG
             : level == 'I' ? ANDROID_LOG_INFO
             : level == 'W' ? ANDROID_LOG_WARN
                            : ANDROID_LOG_ERROR;
  __android_log_print(prio, tag.c_str(), "%s", msg.c_str());
#endif
  Value r{};
  r.i = 0;
  return r;
}

} // namespace
Value LogD(VMState &s, VObject *o, const Value *a, size_t n, bool *ok) {
  return LogPrint(s, o, a, n, ok, 'D');
}
Value LogI(VMState &s, VObject *o, const Value *a, size_t n, bool *ok) {
  return LogPrint(s, o, a, n, ok, 'I');
}
Value LogW(VMState &s, VObject *o, const Value *a, size_t n, bool *ok) {
  return LogPrint(s, o, a, n, ok, 'W');
}
Value LogE(VMState &s, VObject *o, const Value *a, size_t n, bool *ok) {
  return LogPrint(s, o, a, n, ok, 'E');
}
Value LogV(VMState &s, VObject *o, const Value *a, size_t n, bool *ok) {
  return LogPrint(s, o, a, n, ok, 'V');
}

// AOSP Log.println(int priority, String tag, String msg)：priority 是首参
// 整型（VERBOSE=2/DEBUG=3/INFO=4/WARN=5/ERROR=6/ASSERT=7），tag/msg 依次后移。
Value LogPrintln(VMState &s, VObject *o, const Value *a, size_t n, bool *ok) {
  (void)o;
  char level = 'I';
  if (n >= 1) {
    switch (a[0].i) {
      case 2: level = 'V'; break;
      case 3: level = 'D'; break;
      case 4: level = 'I'; break;
      case 5: level = 'W'; break;
      case 6: level = 'E'; break;
      case 7: level = 'A'; break;
      default: level = 'I'; break;
    }
  }
  std::string tag = n >= 2 ? Mutf8Arg(a[1]) : "";
  std::string msg = n >= 3 ? Mutf8Arg(a[2]) : "";
  std::fprintf(stderr, "%c/%s: %s\n", level, tag.c_str(), msg.c_str());
  std::fflush(stderr);
#if defined(__ANDROID__)
  int prio = level == 'V'   ? ANDROID_LOG_VERBOSE
             : level == 'D' ? ANDROID_LOG_DEBUG
             : level == 'I' ? ANDROID_LOG_INFO
             : level == 'W' ? ANDROID_LOG_WARN
             : level == 'A' ? ANDROID_LOG_FATAL
                            : ANDROID_LOG_ERROR;
  __android_log_print(prio, tag.c_str(), "%s", msg.c_str());
#endif
  (void)s;
  *ok = true;
  Value r{};
  r.i = 0;
  return r;
}

// AOSP Log.formatThrowable / getStackTraceString 语义一致：返回异常栈文本。
Value LogIsLoggable(VMState &state, VObject *self, const Value *args,
                    size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 1;
  return r;
}

Value LogWThrowable(VMState &state, VObject *self, const Value *args,
                    size_t n, bool *ok) {
  Value msg = LogGetStackTraceString(state, self, n >= 2 ? args + 1 : args,
                                     n >= 2 ? 1 : 0, ok);
  if (!*ok) return Value{};
  char level = 'W';
  std::string tag = n >= 1 ? Mutf8Arg(args[0]) : "";
  std::string text = Mutf8Arg(msg);
  std::fprintf(stderr, "%c/%s: %s\n", level, tag.c_str(), text.c_str());
  std::fflush(stderr);
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_WARN, tag.c_str(), "%s", text.c_str());
#endif
  Value r{};
  r.i = 0;
  return r;
}

// AOSP Log.getStackTraceString(Throwable)：printStackTrace 输出收集为字符串
// （StringWriter + PrintWriter lib 缝，AOSP 实现形状）；null -> ""。
Value LogGetStackTraceString(VMState &state, VObject *self, const Value *args,
                             size_t n, bool *ok) {
  (void)self;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    r.ref = state.linker->AllocString(u"");
    *ok = true;
    return r;
  }
  VObject *tr = reinterpret_cast<VObject *>(args[0].ref);
  bool tok = true;
  Value cap{};
  cap.i = 256;
  VObject *sw =
      NewLibObject(state, "Ljava/io/StringWriter;", {"I"}, &cap, 1, &tok);
  if (!tok || sw == nullptr) {
    *ok = false;
    return Value{};
  }
  Value w_arg{};
  w_arg.ref = sw;
  VObject *pw = NewLibObject(state, "Ljava/io/PrintWriter;",
                             {"Ljava/io/Writer;"}, &w_arg, 1, &tok);
  if (!tok || pw == nullptr) {
    *ok = false;
    return Value{};
  }
  Value pw_arg{};
  pw_arg.ref = pw;
  if (!CallVirtual(state, tr, "printStackTrace", {"Ljava/io/PrintWriter;"}, "V",
                   &pw_arg, 1, nullptr)) {
    *ok = false;
    return Value{};
  }
  if (!CallVirtual(state, pw, "flush", {}, "V", nullptr, 0, nullptr)) {
    *ok = false;
    return Value{};
  }
  Value out{};
  if (!CallVirtual(state, sw, "toString", {}, "Ljava/lang/String;", nullptr, 0,
                   &out)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return out;
}

} // namespace nestvm::runtime
