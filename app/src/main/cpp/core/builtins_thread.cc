// GuestTask、monitor owner/wait、park/wake 和线程终止 seam。
// 公开 Thread/ThreadGroup/UEH/LockSupport/ThreadLocal 由 runtime-lib Java
// 持有；本文件不再注册同名内建类，只向 Vm*Host facade 提供执行机能力。

#include "core/builtins.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <set>
#include <string>
#include <time.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>

#include <dirent.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <arpa/inet.h>

#include "core/exception.h"
#include "core/host_java.h"

#include "core/class_linker.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"


#include "core/builtins_api/common.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/reflect.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/unsafe.h"
#include "core/builtins_api/thread.h"
#include "core/builtins_api/exceptions.h"
#include "core/tls_bridge.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace dexvm::runtime {
using namespace object_access;

// ---- M4.4 Guest 线程运行时（docs 04 章 14.2/14.8）----
// Thread.start/join/interrupt、Object.wait/notify/notifyAll、Unsafe.park/unpark
// 的协程接线。线程模型口径：Thread.start() 创建 GuestTask（1:1 语义线程），
// 动态线程数、单执行流协程泵。scheduler 经 coroutine/scheduler_ops.h 接缝
// 调入 coroutine/（不链 coroutine/ 的既有宿主脚本零改，退化旧单流）。
// 簿记仅在 guest 执行流上访问（M1 单 carrier；wake 与谓词变更同点完成，
// 防 lost wake 在单流下天然成立，docs 04 章 14.8）。
namespace {

thread_local const GuestSchedOps* g_guest_sched_ops = nullptr;

struct GuestThreadCtx {
  VMState* state = nullptr;
  VObject* thread = nullptr;   // Java Thread peer
  void* task = nullptr;        // guest task 句柄（GuestSchedOps::spawn）
  bool started = false;
  bool completed = false;
  bool daemon = false;
  bool interrupted = false;
  bool park_permit = false;    // LockSupport permit（sticky，至多 1）
  // getState 投影（Thread.State）：0=运行态 1=BLOCKED 2=WAITING 3=TIMED_WAITING
  // （各阻塞原语挂起前置位、返回后复位；单 carrier 下观察点一致）
  int wait_state = 0;
  bool wait_notified = false;  // Object.wait 被 notify 唤醒标记
  int64_t tid = 0;
  std::vector<void*> joiners;  // Thread.join 等待者 task 句柄
};

// monitor 侧表（owner/等待队列/重入计数）。
// 对照 docs 04 章 14.8：monitor waiter list + 防 lost wake 协议。
struct MonitorRec {
  VClass* klass = nullptr;  // 地址复用陈旧校验（GC 防御）
  GuestThreadCtx* owner = nullptr;
  uint32_t count = 0;
  std::vector<GuestThreadCtx*> entry_waiters;  // 争用者（mutex waiter list）
  std::vector<GuestThreadCtx*> wait_waiters;   // Object.wait 池
};

thread_local bool g_in_guest_main = false;
thread_local bool g_main_done = false;
thread_local GuestThreadCtx* g_main_ctx = nullptr;
// 主线程 Thread peer 单例（tid=1）。公开 Thread 字段由 Guest Java 持有；
// 执行机只用 ctx_by_thread/ctx_by_task 保存当前 GuestTask 身份。
thread_local std::unordered_map<void*, GuestThreadCtx*> g_ctx_by_task;
thread_local std::unordered_map<VObject*, GuestThreadCtx*> g_ctx_by_thread;
thread_local std::unordered_map<ObjHeader*, MonitorRec> g_monitors;
thread_local int64_t g_tid_counter = 1;  // 1 = 主线程
// 设备考 guest 全程预算（默认 60s 救死锁；设备按需 SetGuestRunBudgetMs 放大——
// 预算中止归 GuestRunFailureReason，非信号失败不报 "unknown signal"）
thread_local long long g_guest_run_budget_ms = 60000;
thread_local std::string g_guest_run_error;
// kGuestStackBytes 见 core/builtins.h（main GuestTask 与 Thread.start 同口径）

GuestThreadCtx* CurrentCtx() {
  const GuestSchedOps* ops = g_guest_sched_ops;
  if (ops == nullptr) return nullptr;
  void* t = ops->current_task();
  if (t == nullptr) return nullptr;
  auto it = g_ctx_by_task.find(t);
  return it != g_ctx_by_task.end() ? it->second : nullptr;
}

GuestThreadCtx* CtxOfThread(VObject* thread) {
  if (thread == nullptr) return nullptr;
  auto it = g_ctx_by_thread.find(thread);
  return it != g_ctx_by_thread.end() ? it->second : nullptr;
}

GuestThreadCtx* EnsureCtx(VMState& state, VObject* thread) {
  GuestThreadCtx* ctx = CtxOfThread(thread);
  if (ctx != nullptr) return ctx;
  ctx = new GuestThreadCtx();  // M1：随进程存活（Thread peer 身份簿记）
  ctx->state = &state;
  ctx->thread = thread;
  ctx->tid = ++g_tid_counter;
  g_ctx_by_thread[thread] = ctx;
  return ctx;
}

// 当前线程身份按 GuestTask 查询；主流程使用 main peer 单例。Looper 的
// GuestVmState.thread_looper 身份键与同一 Thread peer 对应。
VMethod* FindStaticDirectMethod(VClass* klass, const char* name, const char* return_type) {
  if (klass == nullptr) return nullptr;
  for (VMethod& method : klass->direct_methods) {
    if (method.IsStatic() && method.name == name && method.param_types.empty() &&
        method.return_type == return_type) {
      return &method;
    }
  }
  return nullptr;
}

// Main Thread identity is created by Guest Java. C++ never writes Thread fields.
VObject* MainThreadPeerImpl(VMState& state) {
  VClass* k = state.linker != nullptr ? state.linker->FindClass("Ljava/lang/Thread;") : nullptr;
  if (k == nullptr) return nullptr;
  if (k->status != ClassStatus::kInitialized &&
      !state.linker->InitializeClass(k, &state)) {
    return nullptr;
  }
  if (state.guest.main_thread == nullptr) {
    VMethod* factory =
        FindStaticDirectMethod(k, "vmCreateMainThread", "Ljava/lang/Thread;");
    if (factory == nullptr) {
      state.ThrowNew("Ljava/lang/InternalError;", "Thread main factory missing");
      return nullptr;
    }
    Value result{};
    if (!InvokeMethod(state, factory, nullptr, 0, &result) || result.ref == nullptr) {
      return nullptr;
    }
    state.guest.main_thread = static_cast<VObject*>(result.ref);
  }
  return state.guest.main_thread;
}

VObject* EnsureMainThreadObj(VMState& state) {
  return MainThreadPeerImpl(state);
}

VObject* CurrentThreadObj(VMState& state) {
  GuestThreadCtx* me = CurrentCtx();
  if (me != nullptr && me->thread != nullptr) {
    return me->thread;
  }
  return EnsureMainThreadObj(state);
}

// 阻塞原语准入：必须在 guest task 上下文（RunGuestMain 内）。返回 nullptr
// = 已按 InternalError 挂账。join 例外（未启动/已完成线程直返）。
GuestThreadCtx* RequireGuestTask(VMState& state, bool* ok) {
  GuestThreadCtx* me = CurrentCtx();
  if (g_guest_sched_ops == nullptr || me == nullptr || me->task == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;",
                   "blocking call requires guest thread runtime (RunGuestMain)");
    *ok = false;
    return nullptr;
  }
  return me;
}

// ---- monitor 侧表 ----

MonitorRec& GetMonitor(ObjHeader* obj) {
  MonitorRec& rec = g_monitors[obj];
  if (rec.klass != obj->klass) {
    // 地址复用/失同步（GC 陈旧防御）：owner/等待者不得跨对象继承
    bool stale = rec.klass != nullptr;
    rec = MonitorRec{};
    rec.klass = obj->klass;
    if (stale) {
      std::fprintf(stderr, "monitor: stale entry reset %p\n",
                   static_cast<void*>(obj));
    }
  }
  return rec;
}

// 释放全部持有（wait 路径）或最后一跳（exit 路径）后放行争用队首：
// 授予语义（owner=队首、count=1、入 ready），唤醒即已持有（防插队/lost grant）。
void GrantEntryWaiter(MonitorRec& rec, ObjHeader* obj) {
  if (rec.entry_waiters.empty()) return;
  GuestThreadCtx* w = rec.entry_waiters.front();
  rec.entry_waiters.erase(rec.entry_waiters.begin());
  rec.owner = w;
  rec.count = 1;
  if (w->task != nullptr && g_guest_sched_ops != nullptr) {
    g_guest_sched_ops->wake(w->task, kGuestWaitMutex);
  }
}

}  // namespace

// 公开面（framework 侧主线程身份判定；匿名实现体转发，external linkage）。
VObject* MainThreadPeer(VMState& state) { return MainThreadPeerImpl(state); }

namespace {

// ---- task 生命周期 ----

std::string CallStringMethod(VMState& state, VObject* receiver, const char* method_name,
                             const char* fallback) {
  if (receiver == nullptr || receiver->klass == nullptr) return fallback;
  VMethod probe;
  probe.name = method_name;
  probe.param_types = {};
  probe.return_type = "Ljava/lang/String;";
  VMethod* method = receiver->klass->FindInterfaceImpl(&probe);
  if (method == nullptr) return fallback;
  Value receiver_value{};
  receiver_value.ref = reinterpret_cast<ObjHeader*>(receiver);
  Value result{};
  if (!InvokeMethod(state, method, &receiver_value, 1, &result) ||
      result.ref == nullptr) {
    if (state.HasPendingException()) state.ClearException();
    return fallback;
  }
  return static_cast<VString*>(result.ref)->ToModifiedUtf8();
}

void ReportUncaught(VMState& state, GuestThreadCtx* ctx, ObjHeader* ex) {
  if (ctx != nullptr && ctx->thread != nullptr && ctx->thread->klass != nullptr) {
    VMethod probe;
    probe.name = "dispatchUncaughtException";
    probe.param_types = {"Ljava/lang/Throwable;"};
    probe.return_type = "V";
    VMethod* method = ctx->thread->klass->FindInterfaceImpl(&probe);
    if (method != nullptr) {
      Value arguments[2] = {};
      arguments[0].ref = reinterpret_cast<ObjHeader*>(ctx->thread);
      arguments[1].ref = ex;
      Value rv{};
      if (InvokeMethod(state, method, arguments, 2, &rv) &&
          !state.HasPendingException()) {
        return;
      }
      state.ClearException();
    }
  }
  // Last-resort diagnostics only. Normal UEH/ThreadGroup composition runs in
  // Guest Java through Thread.dispatchUncaughtException.
  std::string desc = ex != nullptr && ex->klass != nullptr ? ex->klass->descriptor
                                                           : "Ljava/lang/Throwable;";
  std::string msg =
      ex != nullptr ? CallStringMethod(state, reinterpret_cast<VObject*>(ex), "getMessage", "")
                    : "";
  std::string name = CallStringMethod(state, ctx != nullptr ? ctx->thread : nullptr,
                                      "getName", "Thread");
  std::fprintf(stderr, "Exception in thread \"%s\" %s: %s\n", name.c_str(), desc.c_str(),
               msg.c_str());
#if defined(__ANDROID__)
  // 设备可见性：Android app 进程 stderr 被丢弃——未捕获异常同落 logcat。
  __android_log_print(ANDROID_LOG_ERROR, "DexVmThread",
                      "Exception in thread \"%s\" %s: %s", name.c_str(), desc.c_str(),
                      msg.c_str());
  for (const std::string& frame : state.last_throw_backtrace) {
    __android_log_print(ANDROID_LOG_ERROR, "DexVmThread", "  at %s", frame.c_str());
  }
#endif
}

void DispatchThreadTerminated(VMState& state, GuestThreadCtx* ctx);

// Java 进程退出策略：主流程结束且无存活非 daemon 线程 -> 结束调度循环。
void MaybeRequestExit(GuestThreadCtx* self) {
  if (!g_main_done) return;
  for (auto& [task, c] : g_ctx_by_task) {
    (void)task;
    if (c == self) continue;
    if (c->started && !c->completed && !c->daemon) return;
  }
  if (g_guest_sched_ops != nullptr) g_guest_sched_ops->request_stop();
}

void CompleteThread(GuestThreadCtx* ctx) {
  ctx->completed = true;
  ctx->interrupted = false;
  if (g_guest_sched_ops != nullptr) {
    for (void* j : ctx->joiners) g_guest_sched_ops->wake(j, kGuestWaitJoin);
    ctx->joiners.clear();
    MaybeRequestExit(ctx);
  }
}

// Thread.start 的 GuestTask 入口：跑该 Thread 实例的 run() 虚方法
//（子类覆盖优先，object_model FindInterfaceImpl；默认 run 跑 target）。
void RunThreadEntry(void* task_handle, void* arg) {
  GuestThreadCtx* ctx = static_cast<GuestThreadCtx*>(arg);
  VMState& state = *ctx->state;
  ctx->task = task_handle;
  g_ctx_by_task[task_handle] = ctx;
  VMethod probe;
  probe.name = "run";
  probe.param_types = {};
  probe.return_type = "V";
  VMethod* run_m =
      ctx->thread->klass != nullptr ? ctx->thread->klass->FindInterfaceImpl(&probe) : nullptr;
  Value selfv{};
  selfv.ref = reinterpret_cast<ObjHeader*>(ctx->thread);
  Value rv{};
  bool ok = run_m != nullptr && InvokeMethod(state, run_m, &selfv, 1, &rv);
  if (!ok && state.HasPendingException()) {
    ObjHeader* ex = state.pending_exception;
    state.ClearException();
    ReportUncaught(state, ctx, ex);
  }
#if defined(__ANDROID__)
  std::string tname = CallStringMethod(state, ctx->thread, "getName", "Thread");
  __android_log_print(ANDROID_LOG_INFO, "DexVmThread", "exit \"%s\" ok=%d", tname.c_str(),
                      ok ? 1 : 0);
#endif
  CompleteThread(ctx);
  DispatchThreadTerminated(state, ctx);
}

struct MainPayload {
  VMState* state;
  GuestMainFn fn;
  void* arg;
  bool ok;
  bool entered = false;
};

void RunMainEntry(void* task_handle, void* arg) {
  MainPayload* p = static_cast<MainPayload*>(arg);
  p->entered = true;
  g_main_ctx->task = task_handle;
  g_ctx_by_task[task_handle] = g_main_ctx;
  p->ok = p->fn(*p->state, p->arg);
  p->state->ClearException();
  g_main_done = true;
  CompleteThread(g_main_ctx);
  DispatchThreadTerminated(*p->state, g_main_ctx);
}

// ---- 阻塞原语谓词 ----

struct JoinPredArg {
  GuestThreadCtx* target;
  GuestThreadCtx* me;
};
bool PredJoinDone(void* raw) {
  auto* a = static_cast<JoinPredArg*>(raw);
  return a->target->completed || a->me->interrupted;
}
long long NowWallMs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return static_cast<long long>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}
bool PredInterrupted(void* raw) {
  return static_cast<GuestThreadCtx*>(raw)->interrupted;
}
bool PredNotifiedOrInterrupted(void* raw) {
  GuestThreadCtx* me = static_cast<GuestThreadCtx*>(raw);
  return me->wait_notified || me->interrupted;
}
bool PredParkedOrInterrupted(void* raw) {
  GuestThreadCtx* me = static_cast<GuestThreadCtx*>(raw);
  return me->park_permit || me->interrupted;
}

// 中断传播（sleep/wait/join 共用）：清标志 + InterruptedException。
bool ThrowIfInterrupted(VMState& state, GuestThreadCtx* me, bool* ok) {
  if (!me->interrupted) return false;
  me->interrupted = false;
  state.ThrowNew("Ljava/lang/InterruptedException;", "thread interrupted");
  *ok = false;
  return true;
}

// Object.wait 重入恢复（Java：先拿回 monitor 再抛/返回）
void RestoreMonitorAfterWait(VMState& state, ObjHeader* obj, GuestThreadCtx* me,
                             uint32_t saved) {
  MonitorEnterImpl(state, obj);
  if (state.HasPendingException()) return;
  MonitorRec& rec = GetMonitor(obj);
  if (rec.owner == me) rec.count = saved;  // 恢复重入计数
}

}  // namespace

Value ThreadCurrentThread(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  // M4.4：per-GuestTask 身份（task 上下文取各自 Thread peer；主流程 = main 单例）
  VObject* t = CurrentThreadObj(state);
  if (t == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "Thread missing");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(t);
  return r;
}
Value ThreadSleep(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  int64_t ms = (n > 0) ? args[0].l : 0;
  int32_t ns = (n > 1) ? args[1].i : 0;
  if (ms < 0 || ns < 0 || ns >= 1000000) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "sleep: invalid argument");
    *ok = false;
    return Value{};
  }
  GuestThreadCtx* me = CurrentCtx();
  if (me != nullptr && me->task != nullptr && ThrowIfInterrupted(state, me, ok)) {
    return Value{};
  }
  // M4.3 泵点（builtins.h MessagePump）：sleep 即虚拟时间推进泵出已投递
  // 消息（docs 14.10 单线程投影；postDelayed(0/小延迟) 必须能被执行到）。
  // 泵出的 dispatch 异常按"消息回调抛出"语义上抛。
  if (g_message_pump != nullptr) {
    std::string pump_err;
    if (!g_message_pump(state, &pump_err)) {
      state.ThrowNew("Ljava/lang/RuntimeException;", pump_err);
      *ok = false;
      return Value{};
    }
  }
  if (ms > 0 || ns > 0) {
    if (g_guest_sched_ops != nullptr && me != nullptr && me->task != nullptr) {
      // M4.4：guest task 上协程 deadline 等待（中断传播 InterruptedException）
      long long total_ms = ms + (ns + 999999) / 1000000;
      long long deadline_ms = g_guest_sched_ops->now_ms() + total_ms;
      me->wait_state = 3;  // TIMED_WAITING（getState 投影）
      g_guest_sched_ops->wait(kGuestWaitDeadline, deadline_ms, &PredInterrupted, me);
      me->wait_state = 0;
      if (ThrowIfInterrupted(state, me, ok)) return Value{};
      return Value{};
    }
    struct timespec ts;
    ts.tv_sec = static_cast<time_t>(ms / 1000);
    ts.tv_nsec = static_cast<long>((ms % 1000) * 1000000L + ns);
    nanosleep(&ts, nullptr);
  }
  return Value{};
}
Value ThreadIsAlive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n; (void)ok;
  Value r{};
  // 当前执行流身份恒活；其余按 GuestTask 生命周期：started && 未 completed
  // && task 存续。
  GuestThreadCtx* me = CurrentCtx();
  if (me != nullptr && me->thread == self && !me->completed) {
    r.i = 1;
    return r;
  }
  GuestThreadCtx* ctx = CtxOfThread(self);
  if (ctx != nullptr) {
    bool live = ctx->started && !ctx->completed && ctx->task != nullptr;
    r.i = live ? 1 : 0;
    return r;
  }
  (void)state;
  r.i = 0;
  return r;
}
Value ThreadHoldsLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)n; (void)ok;
  Value r{};
  ObjHeader* o = (n > 0) ? args[0].ref : nullptr;
  if (o == nullptr) {
    ThrowNullPointerException(state, "holdsLock: null");
    *ok = false;
    return Value{};
  }
  MonitorRec& rec = GetMonitor(o);
  r.i = rec.count > 0 && rec.owner == CurrentCtx() ? 1 : 0;
  (void)state;
  return r;
}
// ---- M4.4 Thread 线程语义面（GuestTask 接线；docs 04 章 14.2）----

// start()：创建 GuestTask（跑该 Thread 实例的 run() 虚方法）；重复 start 抛
// IllegalThreadStateException；启动后 isAlive 语义（task 存续且未完成）。
Value ThreadStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  if (g_guest_sched_ops == nullptr || !g_in_guest_main) {
    state.ThrowNew("Ljava/lang/InternalError;",
                   "Thread.start: guest thread runtime not active (RunGuestMain)");
    *ok = false;
    return Value{};
  }
  GuestThreadCtx* ctx = EnsureCtx(state, self);
  if (ctx->started) {
    state.ThrowNew("Ljava/lang/IllegalThreadStateException;", "thread already started");
    *ok = false;
    return Value{};
  }
  ctx->state = &state;
  ctx->started = true;
  void* handle = g_guest_sched_ops->spawn(&RunThreadEntry, ctx, kGuestStackBytes);
  if (handle == nullptr) {
    ctx->started = false;
    state.ThrowNew("Ljava/lang/InternalError;", "Thread.start: GuestTask spawn failed");
    *ok = false;
    return Value{};
  }
  ctx->task = handle;
  g_ctx_by_task[handle] = ctx;
#if defined(__ANDROID__)
  // 线程生命周期诊断（低量）：确认 app 的线程池/网络调度是否真的启动。
  std::string tname = "Thread";
  VMethod probe;
  probe.name = "getName";
  probe.param_types = {};
  probe.return_type = "Ljava/lang/String;";
  VMethod* get_name = self->klass->FindInterfaceImpl(&probe);
  if (get_name != nullptr) {
    Value receiver{};
    receiver.ref = reinterpret_cast<ObjHeader*>(self);
    Value name{};
    if (InvokeMethod(state, get_name, &receiver, 1, &name) && name.ref != nullptr) {
      tname = static_cast<VString*>(name.ref)->ToModifiedUtf8();
    } else if (state.HasPendingException()) {
      state.ClearException();
    }
  }
  __android_log_print(ANDROID_LOG_INFO, "DexVmThread", "start \"%s\"", tname.c_str());
#endif
  return Value{};
}
// join()/join(long)/join(long,int)：协程 wait 到 task 完成（deadline 语义；
// deadline 到期仍存活则静默返回）。未启动/已完成线程直返（Java 语义）。
Value ThreadJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  int64_t millis = (n > 0) ? args[0].l : 0;
  int32_t nanos = (n > 1) ? args[1].i : 0;
  if (millis < 0 || nanos < 0 || nanos > 999999) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "join: invalid timeout");
    *ok = false;
    return Value{};
  }
  if (nanos > 0 && millis < INT64_MAX) millis++;  // OpenJDK 8 口径
  GuestThreadCtx* target = CtxOfThread(self);
  if (target == nullptr || !target->started || target->completed || target->task == nullptr) {
    return Value{};  // 未启动/已完成：立即返回
  }
  GuestThreadCtx* me = RequireGuestTask(state, ok);
  if (me == nullptr) return Value{};
  target->joiners.push_back(me->task);
  long long deadline_ms =
      millis == 0 ? -1 : g_guest_sched_ops->now_ms() + static_cast<long long>(millis);
  JoinPredArg pa{target, me};
  me->wait_state = millis == 0 ? 2 : 3;  // WAITING / TIMED_WAITING（getState 投影）
  g_guest_sched_ops->wait(kGuestWaitJoin, deadline_ms, &PredJoinDone, &pa);
  me->wait_state = 0;
  // 摘除 joiners 残留
  auto& js = target->joiners;
  for (auto it = js.begin(); it != js.end(); ++it) {
    if (*it == me->task) {
      js.erase(it);
      break;
    }
  }
  if (ThrowIfInterrupted(state, me, ok)) return Value{};
  return Value{};
}

// interrupt()：中断标志 + 唤醒 wait/sleep/park（InterruptedException 语义由
// 等待方传播）。
Value ThreadInterrupt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)args; (void)n; (void)ok;
  GuestThreadCtx* ctx = CtxOfThread(self);
  if (ctx == nullptr) return Value{};  // 未构造身份：无标志可置
  ctx->interrupted = true;
  if (ctx->task != nullptr && g_guest_sched_ops != nullptr) {
    g_guest_sched_ops->wake(ctx->task, 0);  // 任意等待唤醒（谓词复查分派）
  }
  return Value{};
}
// Thread.yield()：让出协程执行权（多 GuestTask 并发推进）。
Value ThreadYield(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  if (g_guest_sched_ops != nullptr) g_guest_sched_ops->yield_now();
  return Value{};
}

// Thread.onSpinWait()（Java 9+ 自旋等待提示；Phaser/SynchronousQueue/StampedLock
// 自旋面调用点）。A 档 Q2 口径：GuestTask 调度下无内存序/自旋提示语义，按
// yield 形落点（协程让出保证自旋配对任务可推进，语义超集 no-op）。
Value ThreadOnSpinWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return ThreadYield(state, self, args, n, ok);
}

// ---- M4.4 Object monitor wait 面（docs 04 章 14.8：monitor waiter list）----
// wait 释放重入计数并挂协程 wait；notify/notifyAll 唤醒 waiter list；
// IllegalMonitorStateException / wait(long) deadline / 中断传播 InterruptedException。

// wait()/wait(long)/wait(long,int) 统一落点。
Value ObjWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  int64_t millis = (n > 0) ? args[0].l : 0;
  int32_t nanos = (n > 1) ? args[1].i : 0;
  if (millis < 0 || nanos < 0 || nanos > 999999) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "wait: invalid timeout");
    *ok = false;
    return Value{};
  }
  if (nanos > 0 && millis < INT64_MAX) millis++;  // OpenJDK 8 口径
  GuestThreadCtx* me = RequireGuestTask(state, ok);
  if (me == nullptr) return Value{};
  MonitorRec& rec = GetMonitor(self);
  if (rec.owner != me) {
    state.ThrowNew("Ljava/lang/IllegalMonitorStateException;", "Object.wait: not owner");
    *ok = false;
    return Value{};
  }
  uint32_t saved = rec.count;
  // 完全释放（含重入计数）并放行争用队首（授予语义）
  rec.count = 0;
  rec.owner = nullptr;
  GrantEntryWaiter(rec, self);
  me->wait_notified = false;
  rec.wait_waiters.push_back(me);
  long long deadline_ms =
      millis == 0 ? -1 : g_guest_sched_ops->now_ms() + static_cast<long long>(millis);
  me->wait_state = millis == 0 ? 2 : 3;  // WAITING / TIMED_WAITING（getState 投影）
  g_guest_sched_ops->wait(kGuestWaitMonitor, deadline_ms, &PredNotifiedOrInterrupted, me);
  me->wait_state = 0;
  // 摘除（notify 路径可能已摘）
  auto& wq = rec.wait_waiters;
  for (auto it = wq.begin(); it != wq.end(); ++it) {
    if (*it == me) {
      wq.erase(it);
      break;
    }
  }
  // Java：先重入拿回 monitor（不可中断），再按中断传播
  RestoreMonitorAfterWait(state, self, me, saved);
  if (state.HasPendingException()) {
    *ok = false;
    return Value{};
  }
  if (ThrowIfInterrupted(state, me, ok)) return Value{};
  return Value{};
}

Value ObjNotify(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  GuestThreadCtx* me = CurrentCtx();
  MonitorRec& rec = GetMonitor(self);
  if (rec.owner != me || (me == nullptr && rec.count == 0)) {
    state.ThrowNew("Ljava/lang/IllegalMonitorStateException;", "Object.notify: not owner");
    *ok = false;
    return Value{};
  }
  if (!rec.wait_waiters.empty()) {
    GuestThreadCtx* w = rec.wait_waiters.front();
    rec.wait_waiters.erase(rec.wait_waiters.begin());
    w->wait_notified = true;
    if (w->task != nullptr && g_guest_sched_ops != nullptr) {
      g_guest_sched_ops->wake(w->task, kGuestWaitMonitor);
    }
  }
  return Value{};
}

Value ObjNotifyAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  GuestThreadCtx* me = CurrentCtx();
  MonitorRec& rec = GetMonitor(self);
  if (rec.owner != me || (me == nullptr && rec.count == 0)) {
    state.ThrowNew("Ljava/lang/IllegalMonitorStateException;", "Object.notifyAll: not owner");
    *ok = false;
    return Value{};
  }
  while (!rec.wait_waiters.empty()) {
    GuestThreadCtx* w = rec.wait_waiters.front();
    rec.wait_waiters.erase(rec.wait_waiters.begin());
    w->wait_notified = true;
    if (w->task != nullptr && g_guest_sched_ops != nullptr) {
      g_guest_sched_ops->wake(w->task, kGuestWaitMonitor);
    }
  }
  return Value{};
}

// ---- M4.4 Unsafe park/unpark（A 档 Unsafe native 面；协程 wait/wake 承接）----
// park 非打断语义（LockSupport）：interrupt 只唤醒不抛，标志保留。
Value UnsafePark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)ok;
  bool is_absolute = (n > 0) && args[0].i != 0;
  int64_t time = (n > 1) ? args[1].l : 0;
  GuestThreadCtx* me = CurrentCtx();
  if (g_guest_sched_ops == nullptr || me == nullptr || me->task == nullptr) return Value{};
  if (me->interrupted) return Value{};  // park 不抛 IE；标志保留
  if (me->park_permit) {
    me->park_permit = false;
    return Value{};
  }
  long long deadline_ms = -1;
  if (time != 0) {
    if (is_absolute) {
      // 绝对时刻（ms since epoch）-> 单调 deadline（近似换算）
      deadline_ms = g_guest_sched_ops->now_ms() + (time - NowWallMs());
    } else {
      deadline_ms = g_guest_sched_ops->now_ms() + (time + 999999) / 1000000;
    }
    if (deadline_ms < 0) deadline_ms = 0;
  }
  me->wait_state = deadline_ms < 0 ? 2 : 3;  // WAITING / TIMED_WAITING（getState 投影）
  g_guest_sched_ops->wait(kGuestWaitCondition, deadline_ms, &PredParkedOrInterrupted, me);
  me->wait_state = 0;
  if (me->park_permit) me->park_permit = false;  // 消费 permit；中断唤醒不消费
  return Value{};
}

Value UnsafeUnpark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)ok;
  VObject* thread = (n > 0) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  GuestThreadCtx* ctx = CtxOfThread(thread);
  if (ctx == nullptr) return Value{};
  ctx->park_permit = true;  // sticky permit（至多 1）
  if (ctx->task != nullptr && g_guest_sched_ops != nullptr) {
    g_guest_sched_ops->wake(ctx->task, 0);
  }
  return Value{};
}
// 非当前线程无 live 栈面可取（执行=单线程+协程）→ 空数组，不伪造。
Value ThreadGetStackTrace(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)args;
  (void)n;
  VClass* arr_k = state.linker->FindClass("[Ljava/lang/StackTraceElement;");
  VClass* ste_cls = state.linker->FindClass("Ljava/lang/StackTraceElement;");
  if (arr_k == nullptr || ste_cls == nullptr) {
    *ok = false;
    return Value{};
  }
  VObject* cur = CurrentThreadObj(state);
  GuestThreadCtx* target_ctx = CtxOfThread(self);
  void* target_task = target_ctx != nullptr ? target_ctx->task : nullptr;
  auto belongs_to_target = [&](const Frame* frame) {
    if (frame == nullptr || frame->method == nullptr) return false;
    if (self == nullptr || self == cur) return frame->owner == target_task ||
                                                  frame->owner == nullptr;
    return target_task != nullptr && frame->owner == target_task;
  };
  size_t count = 0;
  for (const Frame* f : state.frame_stack) {
    if (belongs_to_target(f)) count++;
    if (count >= 32) break;
  }
  VArray* arr = state.linker->AllocArray(arr_k, static_cast<int32_t>(count));
  if (arr == nullptr) {
    ThrowOOM(state, "Thread.getStackTrace");
    *ok = false;
    return Value{};
  }
  int32_t i = 0;
  if (count > 0) {
    for (auto it = state.frame_stack.rbegin(); it != state.frame_stack.rend(); ++it) {
      if (i >= static_cast<int32_t>(count)) break;
      const Frame* f = *it;
      if (!belongs_to_target(f)) continue;
      const VMethod* m = f->method;
      std::string cls = m->declaring != nullptr ? ClassName(m->declaring) : "?";
      bool sok = true;
      VObject* ste = MakeStackTraceElement(state, ste_cls, cls, m->name, &sok);
      if (ste == nullptr) {
        state.ClearException();
        break;
      }
      ObjHeader* slot = ste;
      std::memcpy(arr->data() + static_cast<size_t>(i) * 8, &slot, sizeof(slot));
      i++;
    }
  }
  Value r{};
  r.ref = arr;
  *ok = true;
  return r;
}

// ---- M4.4 guest 线程运行时 seam（core/builtins.h 面；实现依托上方簿记）----

namespace {
// GC 保守栈扫描接缝：GuestSchedOps::visit_stacks -> memory/heap.cc 栈区枚举口
void SchedStacksTrampoline(void* ctx, void (*add)(void* base, size_t bytes, void* arg), void* arg) {
  const GuestSchedOps* ops = static_cast<const GuestSchedOps*>(ctx);
  if (ops != nullptr && ops->visit_stacks != nullptr) ops->visit_stacks(add, arg);
}
}  // namespace

void SetGuestSchedOps(const GuestSchedOps* ops) {
  g_guest_sched_ops = ops;
  mem::SetGlobalStackProvider(ops != nullptr ? &SchedStacksTrampoline : nullptr,
                              const_cast<GuestSchedOps*>(ops));
}
const GuestSchedOps* GuestSched() { return g_guest_sched_ops; }

// guest task 结束钩子（JNI local ref 表等按 task 资源回收；单 carrier 访问）
namespace {
thread_local void (*g_guest_task_completion)(void*) = nullptr;
}  // namespace

void SetGuestTaskCompletion(void (*fn)(void* task)) { g_guest_task_completion = fn; }

void NotifyGuestTaskEnd(void* task) {
  if (g_guest_task_completion != nullptr) g_guest_task_completion(task);
}

void MonitorEnterImpl(VMState& state, ObjHeader* obj) {
  (void)state;
  GuestThreadCtx* me = CurrentCtx();
  MonitorRec& rec = GetMonitor(obj);
  if (me != nullptr && rec.owner == me) {
    rec.count += 1;  // 重入
    return;
  }
  if (rec.owner == nullptr) {
    rec.owner = me;  // 无主取得（含旧单流 nullptr owner）
    rec.count += 1;
    return;
  }
  // 争用（owner 挂起持锁中）：协程挂起等授予（Java synchronized 不可中断）
  if (g_guest_sched_ops == nullptr || me == nullptr || me->task == nullptr) {
    // 旧单流防御：不可能真争用——接管保活
    rec.owner = me;
    rec.count += 1;
    return;
  }
  rec.entry_waiters.push_back(me);
  struct PredArg {
    MonitorRec* rec;
    GuestThreadCtx* me;
  } pa{&rec, me};
  me->wait_state = 1;  // BLOCKED（monitor entry 等待；getState 投影）
  g_guest_sched_ops->wait(
      kGuestWaitMutex, -1,
      [](void* raw) -> bool {
        auto* a = static_cast<PredArg*>(raw);
        return a->rec->owner == a->me;
      },
      &pa);
  me->wait_state = 0;
  // 授予已在 GrantEntryWaiter 完成（owner=me、count=1）
}

bool MonitorExitImpl(VMState& state, ObjHeader* obj) {
  GuestThreadCtx* me = CurrentCtx();
  MonitorRec& rec = GetMonitor(obj);
  if (rec.owner != me || rec.count == 0) {
    state.ThrowNew("Ljava/lang/IllegalMonitorStateException;", "monitor-exit: not owner");
    return false;
  }
  rec.count -= 1;
  if (rec.count != 0) return true;  // 重入未清
  rec.owner = nullptr;
  GrantEntryWaiter(rec, obj);
  return true;
}

uint32_t ObjectMonitorCount(const ObjHeader* obj) {
  return obj != nullptr ? GetMonitor(const_cast<ObjHeader*>(obj)).count : 0;
}

void SetGuestRunBudgetMs(long long ms) {
  if (ms > 0) g_guest_run_budget_ms = ms;
}
long long GuestRunBudgetMs() { return g_guest_run_budget_ms; }
const char* GuestRunFailureReason() { return g_guest_run_error.c_str(); }


bool RunGuestMainImpl(VMState& state, GuestMainFn fn, void* arg) {
  SetCurrentVMStateForExecution(&state);
  EnsureOomReserve(state);  // 预分配 OOM 单例（堆耗尽后无法再建；引导点预建）
  // 上一轮调度器已销毁：TLS 桥接残留 waiter task 指针作废（防跨轮 wake 悬挂）。
  TlsResetWaiters();
  g_guest_run_error.clear();
  const GuestSchedOps* ops = g_guest_sched_ops;
  if (ops == nullptr || g_in_guest_main) {
    bool ok = fn(state, arg);  // 旧单流 / 嵌套：直通
    SetCurrentVMStateForExecution(nullptr);
    return ok;
  }
  // 主线程身份固定取 main peer，避免复用 worker 的 interrupt/completed 状态。
  VObject* main_thread = EnsureMainThreadObj(state);
  GuestThreadCtx* main_ctx = EnsureCtx(state, main_thread);
  MainPayload payload{&state, fn, arg, false};
  g_in_guest_main = true;
  g_main_done = false;
  g_main_ctx = main_ctx;
  main_ctx->started = true;
  main_ctx->completed = false;
  // 新一次 main 调用：中断/park/等待标志清零（JLS main 线程初始态；跨
  // RunGuestMain 复用时不得继承上一轮残留）
  main_ctx->interrupted = false;
  main_ctx->park_permit = false;
  main_ctx->wait_notified = false;
  main_ctx->wait_state = 0;
  main_ctx->state = &state;
  bool run_ok =
      ops->run_main(&RunMainEntry, &payload, static_cast<unsigned>(g_guest_run_budget_ms));
  // 无信号失败归因（"unknown signal" 误报修正）：预算中止 = 调度器 deadline
  // 命中后 mid-flight 放弃 guest task（fiber 随调度器析构回收）；其余区分
  // 未进入/进入后失败。信号崩溃路径不进此（CrashGuard 先截）。
  if (!payload.ok) {
    if (!run_ok) {
      g_guest_run_error = "scheduler budget " + std::to_string(g_guest_run_budget_ms) +
                          "ms exceeded (guest run abandoned mid-flight)";
    } else if (!payload.entered) {
      g_guest_run_error = "main guest task never entered (spawn/run failed)";
    } else {
      g_guest_run_error = "guest main entry did not complete";
    }
    // 帧深度计数（安全：仅计数不解引用——预算中止后 fiber 栈已随调度器析构
    // 回收，帧指针不可读）。深度大 = 语义套娃线索；深度浅 = 同层循环。
    g_guest_run_error += ", guest frame depth at abandon=" + std::to_string(state.frame_stack.size());
  }
  // guest task 句柄随调度器销毁失效：清簿记（身份/统计保留）
  for (auto& [task, c] : g_ctx_by_task) {
    (void)task;
    c->task = nullptr;
    c->completed = true;
    c->joiners.clear();
  }
  g_ctx_by_task.clear();
  // 被终止 task 的帧残留在共享 frame_stack（fiber 已回收 = 悬挂指针）：
  // 清活跃帧集（GC root / 抛点栈快照安全），并丢弃全部 monitor 侧表状态。
  state.frame_stack.clear();
  state.last_throw_backtrace.clear();
  g_monitors.clear();
  g_main_ctx = nullptr;
  g_in_guest_main = false;
  SetCurrentVMStateForExecution(nullptr);
  return payload.ok;
}

void GuestRuntimeReset(VMState* state) {
  // vm-crash 后 guest task 句柄失效（siglongjmp 跳出 run_main，调度器已弃）：
  // 防再入踩悬挂指针；残留帧与 monitor 侧表同 RunGuestMainImpl 收尾口径。
  TlsResetWaiters();  // TLS 桥接 waiter task 同口径作废
  for (auto& [task, c] : g_ctx_by_task) {
    (void)task;
    c->task = nullptr;
    c->completed = true;
    c->joiners.clear();
  }
  g_ctx_by_task.clear();
  if (state != nullptr) {
    state->frame_stack.clear();
    state->last_throw_backtrace.clear();
    state->ClearException();
    VClass* thread_class =
        state->linker != nullptr ? state->linker->FindClass("Ljava/lang/Thread;") : nullptr;
    if (thread_class != nullptr && thread_class->status == ClassStatus::kInitialized) {
      VMethod* reset =
          FindStaticDirectMethod(thread_class, "vmResetThreads", "V");
      if (reset != nullptr) {
        Value result{};
        if (!InvokeMethod(*state, reset, nullptr, 0, &result) &&
            state->HasPendingException()) {
          state->ClearException();
        }
      }
    }
  }
  g_monitors.clear();
  g_main_ctx = nullptr;
  if (state != nullptr) state->guest.main_thread = nullptr;
  g_ctx_by_thread.clear();
  g_in_guest_main = false;
  g_main_done = false;
}

void GuestYieldPoint() {
  const GuestSchedOps* ops = g_guest_sched_ops;
  if (ops == nullptr || !ops->has_ready()) return;
  ops->yield_now();
}

// ---- Guest Java VmThreadHost / VmMonitorHost / VmParkHost seams ----
namespace {

VObject* ThreadArg(const Value* args, size_t n, size_t index) {
  if (args == nullptr || index >= n) return nullptr;
  return static_cast<VObject*>(args[index].ref);
}

void DispatchThreadTerminated(VMState& state, GuestThreadCtx* ctx) {
  if (ctx == nullptr || ctx->thread == nullptr) return;
  VMethod probe;
  probe.name = "vmTerminated";
  probe.param_types = {};
  probe.return_type = "V";
  VMethod* method = ctx->thread->klass != nullptr
                        ? ctx->thread->klass->FindInterfaceImpl(&probe)
                        : nullptr;
  if (method == nullptr) return;
  Value self{};
  self.ref = reinterpret_cast<ObjHeader*>(ctx->thread);
  Value result{};
  if (!InvokeMethod(state, method, &self, 1, &result) && state.HasPendingException()) {
    state.ClearException();
  }
}

}  // namespace

bool VmTakeCurrentInterrupted() {
  GuestThreadCtx* current = CurrentCtx();
  if (current == nullptr || !current->interrupted) return false;
  current->interrupted = false;
  return true;
}

Value VmThreadInitialize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  GuestThreadCtx* ctx = EnsureCtx(state, thread);
  ctx->state = &state;
  ctx->daemon = n > 1 && args[1].i != 0;
  Value result{};
  result.l = ctx->tid;
  return result;
}

Value VmThreadInitializeMain(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  *ok = true;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  GuestThreadCtx* ctx = EnsureCtx(state, thread);
  ctx->state = &state;
  ctx->tid = 1;
  ctx->daemon = false;
  Value result{};
  result.l = 1;
  return result;
}

Value VmThreadCurrent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return ThreadCurrentThread(state, self, args, n, ok);
}

Value VmThreadStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  ThreadStart(state, thread, nullptr, 0, ok);
  Value result{};
  result.i = *ok ? 1 : 0;
  return result;
}

Value VmThreadJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr || n < 3) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "invalid Thread.join arguments");
    *ok = false;
    return Value{};
  }
  return ThreadJoin(state, thread, args + 1, 2, ok);
}

Value VmThreadInterrupt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  return ThreadInterrupt(state, thread, nullptr, 0, ok);
}

Value VmThreadIsInterrupted(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  GuestThreadCtx* ctx = CtxOfThread(thread);
  bool clear = n > 1 && args[1].i != 0;
  Value result{};
  if (ctx != nullptr) {
    result.i = ctx->interrupted ? 1 : 0;
    if (clear) ctx->interrupted = false;
  }
  *ok = true;
  return result;
}

Value VmThreadSleep(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  return ThreadSleep(state, nullptr, args, n, ok);
}

Value VmThreadYield(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return ThreadYield(state, self, args, n, ok);
}

Value VmThreadOnSpinWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return ThreadOnSpinWait(state, self, args, n, ok);
}

Value VmThreadSetDaemon(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr || n < 2) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  GuestThreadCtx* ctx = EnsureCtx(state, thread);
  ctx->daemon = args[1].i != 0;
  *ok = true;
  return Value{};
}

Value VmThreadIsAlive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  return ThreadIsAlive(state, thread, nullptr, 0, ok);
}

Value VmThreadGetState(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  GuestThreadCtx* ctx = CtxOfThread(thread);
  int32_t state_value = 1;
  if (ctx == nullptr) {
    state_value = n > 1 && args[1].i != 0 ? 5 : 0;
  } else if (!ctx->started) {
    state_value = 0;
  } else if (ctx->completed) {
    state_value = 5;
  } else if (ctx->wait_state == 1) {
    state_value = 2;
  } else if (ctx->wait_state == 2) {
    state_value = 3;
  } else if (ctx->wait_state == 3) {
    state_value = 4;
  }
  Value result{};
  result.i = state_value;
  *ok = true;
  return result;
}

Value VmThreadHoldsLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  return ThreadHoldsLock(state, nullptr, args, n, ok);
}

Value VmThreadGetStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  return ThreadGetStackTrace(state, thread, nullptr, 0, ok);
}

Value VmThreadRelease(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  GuestThreadCtx* ctx = CtxOfThread(thread);
  if (thread != nullptr && (ctx == nullptr || ctx->tid != 1)) {
    g_ctx_by_thread.erase(thread);
  }
  *ok = true;
  return Value{};
}

Value VmMonitorEnter(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* object = ThreadArg(args, n, 0);
  if (object == nullptr) {
    ThrowNullPointerException(state, "monitor object");
    *ok = false;
    return Value{};
  }
  MonitorEnterImpl(state, reinterpret_cast<ObjHeader*>(object));
  return Value{};
}

Value VmMonitorExit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* object = ThreadArg(args, n, 0);
  if (object == nullptr) {
    ThrowNullPointerException(state, "monitor object");
    *ok = false;
    return Value{};
  }
  MonitorExitImpl(state, reinterpret_cast<ObjHeader*>(object));
  return Value{};
}

Value VmMonitorWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* object = ThreadArg(args, n, 0);
  if (object == nullptr || n < 3) {
    ThrowNullPointerException(state, "monitor object");
    *ok = false;
    return Value{};
  }
  return ObjWait(state, object, args + 1, 2, ok);
}

Value VmMonitorNotify(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* object = ThreadArg(args, n, 0);
  if (object == nullptr) {
    ThrowNullPointerException(state, "monitor object");
    *ok = false;
    return Value{};
  }
  return ObjNotify(state, object, nullptr, 0, ok);
}

Value VmMonitorNotifyAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* object = ThreadArg(args, n, 0);
  if (object == nullptr) {
    ThrowNullPointerException(state, "monitor object");
    *ok = false;
    return Value{};
  }
  return ObjNotifyAll(state, object, nullptr, 0, ok);
}

Value VmMonitorHoldsLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  return ThreadHoldsLock(state, nullptr, args, n, ok);
}

Value VmPark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  return UnsafePark(state, nullptr, args, n, ok);
}

Value VmUnpark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  return UnsafeUnpark(state, nullptr, args, n, ok);
}

}  // namespace dexvm::runtime
