// OS 线程模型下的 guest 线程运行时：一个 Java Thread = 一个宿主 OS 线程。
//
// 公开 Thread/ThreadGroup/UEH/LockSupport/ThreadLocal 由 runtime-lib Java
// 持有；本文件只实现 VmThread/VmMonitor/VmPark 及解释器 monitor/阻塞原语、
// 线程生命周期、GC 安全点与栈根枚举。旧协程调度器（coroutine/）已删除：
// 不再有 fiber/carrier/GuestTask 概念。
#include "core/builtins.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <new>
#include <pthread.h>
#include <set>
#include <string>
#include <thread>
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

// 备用信号栈安装入口（a64_cpu_jit.cc）。声明必须在文件作用域。
extern "C" void DexVmEnsureThreadSignalStack();

#include "core/exception.h"
#include "core/execution_context.h"
#include "core/gc.h"
#include "core/host_java.h"
#include "core/thread_runtime.h"

#include "core/class_linker.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/framework_dialog.h"
#include "framework/view_root_runtime.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"
#include "memory/heap.h"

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

// GC STW 屏障（跨 TU 供解释器热路径内联查询，见 interpreter.h extern）。
std::atomic<bool> g_stw_requested{false};

namespace {

// ---- 全局线程注册表 ----
// 锁纪律：
//   1. g_thread_mu 保护线程/monitor 状态；持锁期间不做 VM 分配、不调用
//      InvokeMethod/ThrowNew（可能触发 GC）。需要抛异常的路径先在锁内记下
//      结果，放锁后再抛。
//   2. 谓词在 g_thread_mu 内执行，只读本表字段。
struct VmThreadContext;

struct MonitorRec {
  VClass* klass = nullptr;
  VmThreadContext* owner = nullptr;
  uint32_t count = 0;
  std::vector<VmThreadContext*> entry_waiters;
  std::vector<VmThreadContext*> wait_waiters;
};

struct VmThreadContext {
  VMState* state = nullptr;
  VObject* thread = nullptr;  // Java Thread peer
  int64_t tid = 0;
  bool is_main = false;
  std::thread::id host_id{};
  std::mutex mu;  // 本线程等待锁（配合 g_thread_mu 使用）
  std::condition_variable cv;
  ExecutionContext* exec_ctx = nullptr;
  std::atomic<bool> started{false};
  std::atomic<bool> completed{false};
  // OS 线程入口函数真正离开执行环境（宿主栈退出）后置位；会话收尾等待它。
  std::atomic<bool> host_exited{false};
  std::atomic<bool> daemon{false};
  std::atomic<bool> interrupted{false};
  std::atomic<bool> park_permit{false};
  std::atomic<int> wait_state{0};
  std::atomic<bool> wait_notified{false};
  // 宿主 OS tid：GC STW 超时诊断要能直接对应到 debuggerd 线程栈里的那个线程。
  std::atomic<int> host_tid{0};
  // 原生上下文（GuestThread/JNIEnv）生命周期 token
  void* native_token = nullptr;
  // OS 栈边界（GC 保守扫描 / 栈护栏）
  std::atomic<uintptr_t> stack_low{0};
  std::atomic<uintptr_t> stack_high{0};
};

std::mutex g_thread_mu;
thread_local VmThreadContext* g_current_ctx = nullptr;

std::atomic<bool> g_in_guest_main{false};
std::atomic<bool> g_main_done{false};
std::atomic<bool> g_session_stop_requested{false};
std::atomic<VmThreadContext*> g_main_ctx{nullptr};
std::atomic<VMState*> g_session_state{nullptr};
std::unordered_map<VObject*, VmThreadContext*> g_ctx_by_thread;  // g_thread_mu
std::map<ObjHeader*, MonitorRec> g_monitors;            // g_thread_mu
std::vector<VmThreadContext*> g_all_ctxs;                        // g_thread_mu
int64_t g_tid_counter = 1;  // 1 = 主线程（g_thread_mu）
std::atomic<long long> g_guest_run_budget_ms{60000};
std::string g_guest_run_error;  // g_thread_mu

std::atomic<const VmThreadLifecycleHooks*> g_lifecycle_hooks{nullptr};

// ---- GC STW 屏障 ----
std::mutex g_stw_mu;
std::condition_variable g_stw_cv;
// 解释器每条回边都会查询 STW 请求：atomic 快路径无锁，慢路径才进 g_stw_mu。

std::condition_variable g_main_wait_cv;

// 主入口结果
struct MainPayload {
  VMState* state = nullptr;
  GuestMainFn fn = nullptr;
  void* arg = nullptr;
  bool ok = false;
  bool done = false;
  std::mutex mu;
  std::condition_variable cv;
};


bool GuestCancelledFor(VMState* state) {
  if (state != nullptr &&
      state->execution_cancel_requested.load(std::memory_order_acquire)) {
    return true;
  }
  return g_session_stop_requested.load(std::memory_order_acquire);
}

VmThreadContext* CurrentCtx() { return g_current_ctx; }

VmThreadContext* CtxOfThreadLocked(VObject* thread) {
  if (thread == nullptr) return nullptr;
  auto it = g_ctx_by_thread.find(thread);
  return it != g_ctx_by_thread.end() ? it->second : nullptr;
}

VmThreadContext* CtxOfThread(VObject* thread) {
  if (thread == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(g_thread_mu);
  return CtxOfThreadLocked(thread);
}

VmThreadContext* EnsureCtxLocked(VMState& state, VObject* thread) {
  VmThreadContext* ctx = CtxOfThreadLocked(thread);
  if (ctx != nullptr) return ctx;
  ctx = new VmThreadContext();  // 会话期存活（Thread peer 身份簿记）
  ctx->state = &state;
  ctx->thread = thread;
  ctx->tid = ++g_tid_counter;
  g_ctx_by_thread[thread] = ctx;
  g_all_ctxs.push_back(ctx);
  return ctx;
}

VmThreadContext* EnsureCtx(VMState& state, VObject* thread) {
  std::lock_guard<std::mutex> lock(g_thread_mu);
  return EnsureCtxLocked(state, thread);
}

void RecordStackBounds(VmThreadContext* ctx) {
  if (ctx == nullptr) return;
  uintptr_t low = 0, high = 0;
#if defined(__APPLE__)
  void* top = pthread_get_stackaddr_np(pthread_self());
  size_t sz = pthread_get_stacksize_np(pthread_self());
  if (top != nullptr && sz > 0) {
    high = reinterpret_cast<uintptr_t>(top);
    low = high - sz;
  }
#else
  pthread_attr_t attr;
  if (pthread_getattr_np(pthread_self(), &attr) == 0) {
    void* base = nullptr;
    size_t sz = 0;
    if (pthread_attr_getstack(&attr, &base, &sz) == 0 && base != nullptr && sz > 0) {
      low = reinterpret_cast<uintptr_t>(base);
      high = low + sz;
    }
    pthread_attr_destroy(&attr);
  }
#endif
  ctx->stack_low.store(low, std::memory_order_release);
  ctx->stack_high.store(high, std::memory_order_release);
  if (ctx->exec_ctx != nullptr) {
    ctx->exec_ctx->stack_low = low;
    ctx->exec_ctx->stack_high = high;
  }
}

void NotifyCv(VmThreadContext* ctx) {
  if (ctx != nullptr) ctx->cv.notify_all();
}

void NotifyAllCtxsLocked() {
  for (VmThreadContext* c : g_all_ctxs) c->cv.notify_all();
}

// 在 g_thread_mu + ctx->mu 保护下等待：谓词成立、超时、取消或 session stop。
// 返回值：1 = 谓词成立；0 = 超时；-1 = 取消/stop。
using PredFn = bool (*)(void*);
int WaitCtxLocked(std::unique_lock<std::mutex>& ulock, VmThreadContext* me,
                  long long deadline_ms, bool (*pred)(void*), void* arg) {
  auto* use_ctx = me != nullptr ? me : g_current_ctx;
  (void)use_ctx;
  std::unique_lock<std::mutex> own;
  std::mutex* wait_mu = &g_thread_mu;
  (void)wait_mu;
  // 调用方已持有 g_thread_mu；用 me->mu 作为条件变量锁不合适，直接在该锁上
  // 等待。所有状态变更都在 g_thread_mu 下，并用 cv.notify_all 唤醒。
  VMState* st = me != nullptr ? me->state : nullptr;
  if (me != nullptr && me->exec_ctx != nullptr) {
    me->exec_ctx->blocked_at_safepoint.store(true, std::memory_order_release);
  }
  auto cleanup = [&] {
    if (me != nullptr && me->exec_ctx != nullptr) {
      me->exec_ctx->blocked_at_safepoint.store(false, std::memory_order_release);
    }
  };
  auto timed = deadline_ms >= 0;
  auto tp = timed ? std::chrono::steady_clock::time_point(
                        std::chrono::milliseconds(deadline_ms))
                  : std::chrono::steady_clock::time_point::max();
  for (;;) {
    if (GuestCancelledFor(st)) {
      cleanup();
      return -1;
    }
    if (pred != nullptr && pred(arg)) {
      cleanup();
      return 1;
    }
    if (timed && std::chrono::steady_clock::now() >= tp) {
      cleanup();
      return 0;
    }
    // 无期限等待也要能被取消：分片等待并复查取消标志。
    auto slice_end = timed
                         ? std::min(tp, std::chrono::steady_clock::now() +
                                            std::chrono::milliseconds(20))
                         : std::chrono::steady_clock::now() +
                               std::chrono::milliseconds(20);
    if (me != nullptr) {
      me->cv.wait_until(ulock, slice_end);
    } else {
      ulock.unlock();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      ulock.lock();
    }
  }
}

long long NowSteadyMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

long long NowWallMs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return static_cast<long long>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

bool PredCompleted(void* raw) { return static_cast<VmThreadContext*>(raw)->completed.load(); }
bool PredInterrupted(void* raw) {
  return static_cast<VmThreadContext*>(raw)->interrupted.load();
}
bool PredNotifiedOrInterrupted(void* raw) {
  auto* me = static_cast<VmThreadContext*>(raw);
  return me->wait_notified.load() || me->interrupted.load();
}
bool PredParkedOrInterrupted(void* raw) {
  auto* me = static_cast<VmThreadContext*>(raw);
  return me->park_permit.load() || me->interrupted.load();
}

void WakeCtx(VmThreadContext* ctx) {
  if (ctx != nullptr) ctx->cv.notify_all();
}

bool ThrowIfInterrupted(VMState& state, VmThreadContext* me, bool* ok) {
  bool was = false;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    was = me->interrupted.exchange(false, std::memory_order_acq_rel);
  }
  if (!was) return false;
  state.ThrowNew("Ljava/lang/InterruptedException;", "thread interrupted");
  *ok = false;
  return true;
}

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

VObject* EnsureMainThreadObj(VMState& state) { return MainThreadPeerImpl(state); }

void BindMainCtxThread(VMState& state, VmThreadContext* ctx, VObject* peer) {
  if (ctx == nullptr || peer == nullptr) return;
  bool newly = false;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    if (ctx->thread == nullptr) {
      ctx->thread = peer;
      newly = true;
      if (CtxOfThreadLocked(peer) == nullptr) g_ctx_by_thread[peer] = ctx;
    }
  }
  if (newly && ctx->native_token != nullptr) {
    const VmThreadLifecycleHooks* hooks =
        g_lifecycle_hooks.load(std::memory_order_acquire);
    if (hooks != nullptr && hooks->bind_peer != nullptr) {
      hooks->bind_peer(ctx->native_token, reinterpret_cast<uint64_t>(peer));
    }
  }
  (void)state;
}

VObject* CurrentThreadObj(VMState& state) {
  VmThreadContext* me = CurrentCtx();
  if (me != nullptr) {
    if (me->thread == nullptr && me->is_main) {
      VObject* peer = EnsureMainThreadObj(state);
      BindMainCtxThread(state, me, peer);
    }
    if (me->thread != nullptr) return me->thread;
  }
  return EnsureMainThreadObj(state);
}

VmThreadContext* RequireGuestThread(VMState& state, bool* ok) {
  VmThreadContext* me = CurrentCtx();
  if (me == nullptr || me->exec_ctx == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;",
                   "blocking call requires guest thread runtime (RunGuestMain)");
    *ok = false;
    return nullptr;
  }
  return me;
}

// ---- monitor 侧表 ----

MonitorRec& GetMonitorLocked(ObjHeader* obj) {
  MonitorRec& rec = g_monitors[obj];
  if (rec.klass != obj->klass) {
    rec.owner = nullptr;
    rec.count = 0;
    rec.entry_waiters.clear();
    rec.wait_waiters.clear();
    rec.klass = obj->klass;
  }
  return rec;
}

VmThreadContext* GrantEntryWaiterLocked(MonitorRec& rec) {
  while (!rec.entry_waiters.empty()) {
    VmThreadContext* w = rec.entry_waiters.front();
    rec.entry_waiters.erase(rec.entry_waiters.begin());
    if (w == nullptr || w->completed.load()) continue;
    rec.owner = w;
    rec.count = 1;
    return w;
  }
  return nullptr;
}

void ClearMonitorForThreadLocked(VmThreadContext* ctx) {
  for (auto& entry : g_monitors) {
    MonitorRec& rec = entry.second;
    auto& ew = rec.entry_waiters;
    ew.erase(std::remove(ew.begin(), ew.end(), ctx), ew.end());
    auto& ww = rec.wait_waiters;
    ww.erase(std::remove(ww.begin(), ww.end(), ctx), ww.end());
    if (rec.owner == ctx) {
      rec.owner = nullptr;
      rec.count = 0;
      VmThreadContext* granted = GrantEntryWaiterLocked(rec);
      if (granted != nullptr) granted->cv.notify_all();
    }
  }
}

// 线程入口/主入口完成后的收尾（g_thread_mu 内调用后唤醒锁外做）。
void FinishThreadCommon(VmThreadContext* ctx, bool notify_main) {
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctx->completed.store(true, std::memory_order_release);
    ctx->interrupted.store(false, std::memory_order_release);
    ClearMonitorForThreadLocked(ctx);
    for (VmThreadContext* other : g_all_ctxs) {
      if (other != ctx) other->cv.notify_all();
    }
  }
  ctx->cv.notify_all();
  if (notify_main) {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    g_main_wait_cv.notify_all();
  }
}

void ReportUncaught(VMState& state, VmThreadContext* ctx, ObjHeader* ex) {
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
  std::string desc = ex != nullptr && ex->klass != nullptr ? ex->klass->descriptor
                                                           : "Ljava/lang/Throwable;";
  std::string msg;
  if (ex != nullptr) {
    VMethod probe;
    probe.name = "getMessage";
    probe.param_types = {};
    probe.return_type = "Ljava/lang/String;";
    VMethod* get_msg = ex->klass != nullptr ? ex->klass->FindInterfaceImpl(&probe) : nullptr;
    if (get_msg != nullptr) {
      Value self{};
      self.ref = ex;
      Value rv{};
      if (InvokeMethod(state, get_msg, &self, 1, &rv) && rv.ref != nullptr) {
        msg = static_cast<VString*>(rv.ref)->ToModifiedUtf8();
      } else if (state.HasPendingException()) {
        state.ClearException();
      }
    }
  }
  std::string name = "Thread";
  if (ctx != nullptr && ctx->thread != nullptr && ctx->thread->klass != nullptr) {
    VMethod probe;
    probe.name = "getName";
    probe.param_types = {};
    probe.return_type = "Ljava/lang/String;";
    VMethod* get_name = ctx->thread->klass->FindInterfaceImpl(&probe);
    if (get_name != nullptr) {
      Value self{};
      self.ref = reinterpret_cast<ObjHeader*>(ctx->thread);
      Value rv{};
      if (InvokeMethod(state, get_name, &self, 1, &rv) && rv.ref != nullptr) {
        name = static_cast<VString*>(rv.ref)->ToModifiedUtf8();
      } else if (state.HasPendingException()) {
        state.ClearException();
      }
    }
  }
  std::fprintf(stderr, "Exception in thread \"%s\" %s: %s\n", name.c_str(), desc.c_str(),
               msg.c_str());
#if defined(__ANDROID__)
  for (const std::string& frame : state.last_throw_backtrace) {
  }
#endif
}

void DispatchThreadTerminated(VMState& state, VmThreadContext* ctx) {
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

std::string ThreadPeerName(VMState& state, VObject* peer) {
  std::string name = "Thread";
  if (peer == nullptr || peer->klass == nullptr) return name;
  VMethod probe;
  probe.name = "getName";
  probe.param_types = {};
  probe.return_type = "Ljava/lang/String;";
  VMethod* get_name = peer->klass->FindInterfaceImpl(&probe);
  if (get_name != nullptr) {
    Value self{};
    self.ref = reinterpret_cast<ObjHeader*>(peer);
    Value rv{};
    if (InvokeMethod(state, get_name, &self, 1, &rv) && rv.ref != nullptr) {
      name = static_cast<VString*>(rv.ref)->ToModifiedUtf8();
    } else if (state.HasPendingException()) {
      state.ClearException();
    }
  }
  return name;
}

void EnterThreadEnv(VmThreadContext* ctx) {
  if (ctx == nullptr) return;
  ctx->exec_ctx = AcquireExecutionContext(ctx);
  ctx->exec_ctx->state = ctx->state;
  InstallExecutionContext(ctx->exec_ctx);
  g_current_ctx = ctx;
  RecordStackBounds(ctx);
  const VmThreadLifecycleHooks* hooks =
      g_lifecycle_hooks.load(std::memory_order_acquire);
  bool ok = true;
  if (hooks != nullptr && hooks->enter != nullptr) {
    // 递归进入 guest 线程（嵌套 RunGuestMain）不重复建立。
    if (ctx->native_token == nullptr) {
      std::string name = ctx->state != nullptr ? ThreadPeerName(*ctx->state, ctx->thread)
                                               : std::string("Thread");
      ctx->native_token = hooks->enter(
          static_cast<uint32_t>(ctx->tid),
          reinterpret_cast<uint64_t>(ctx->thread), name.c_str(), ctx->is_main,
          ctx->state, &ok);
      (void)ok;
    }
  }
}

void LeaveThreadEnv(VmThreadContext* ctx) {
  if (ctx == nullptr) return;
  const VmThreadLifecycleHooks* hooks =
      g_lifecycle_hooks.load(std::memory_order_acquire);
  if (hooks != nullptr && hooks->leave != nullptr && ctx->native_token != nullptr) {
    hooks->leave(ctx->native_token);
    ctx->native_token = nullptr;
  }
  if (ctx->exec_ctx != nullptr) {
    InstallExecutionContext(nullptr);
    ExecutionContext* ec = ctx->exec_ctx;
    ctx->exec_ctx = nullptr;
    ReleaseExecutionContext(ec);
  }
  ctx->stack_low.store(0, std::memory_order_release);
  ctx->stack_high.store(0, std::memory_order_release);
  g_current_ctx = nullptr;
}

// guest Java 线程的宿主线程必须能收到同步故障信号：pthread_create 继承创建者的信号
// 掩码，被屏蔽的 SIGSEGV/SIGBUS/SIGILL/SIGFPE 内核不会排队等投递，而是直接按默认
// 动作结束进程——没有 "Fatal signal"、没有 tombstone、没有任何处理器跑过，事后完全
// 无从归因。备用栈同理：处理器带 SA_ONSTACK，栈耗尽时没有备用栈就跑不起来。
void PrepareCrashSignalDelivery() {
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGSEGV);
  sigaddset(&set, SIGBUS);
  sigaddset(&set, SIGILL);
  sigaddset(&set, SIGFPE);
  sigset_t before;
  sigemptyset(&before);
  pthread_sigmask(SIG_SETMASK, nullptr, &before);
  const bool crash_blocked =
      sigismember(&before, SIGSEGV) != 0 || sigismember(&before, SIGBUS) != 0 ||
      sigismember(&before, SIGILL) != 0 || sigismember(&before, SIGFPE) != 0;
  pthread_sigmask(SIG_UNBLOCK, &set, nullptr);
  DexVmEnsureThreadSignalStack();
#if defined(__ANDROID__)
  // 只在异常时打：线程一出生就屏蔽了崩溃信号，说明掩码是从创建者继承来的。
  if (crash_blocked) {
    __android_log_print(ANDROID_LOG_WARN, "DexVmSigMask",
                        "thread born with crash signals blocked host_tid=%d",
                        static_cast<int>(::gettid()));
  }
#endif
}

// Java 线程 OS 入口
struct ThreadStartPayload {
  VmThreadContext* ctx = nullptr;
};

void* JavaThreadEntry(void* raw) {
  PrepareCrashSignalDelivery();
  ThreadStartPayload* p = static_cast<ThreadStartPayload*>(raw);
  VmThreadContext* ctx = p->ctx;
  ctx->host_tid.store(static_cast<int>(::gettid()), std::memory_order_release);
  delete p;
  VMState& state = *ctx->state;
  EnterThreadEnv(ctx);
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
  } else if (ok) {
    state.ClearException();
  }
  DispatchThreadTerminated(state, ctx);
  FinishThreadCommon(ctx, true);
  LeaveThreadEnv(ctx);
  ctx->host_exited.store(true, std::memory_order_release);
  g_main_wait_cv.notify_all();
  return nullptr;
}

bool StartDetachedThread(void* (*entry)(void*), void* arg, size_t stack_bytes) {
  pthread_attr_t attr;
  if (pthread_attr_init(&attr) != 0) return false;
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  if (stack_bytes != 0) pthread_attr_setstacksize(&attr, stack_bytes);
  pthread_t tid;
  int rc = pthread_create(&tid, &attr, entry, arg);
  pthread_attr_destroy(&attr);
  return rc == 0;
}

// 主入口线程
struct MainThreadPayload {
  MainPayload* payload = nullptr;
};

void* MainThreadEntry(void* raw) {
  PrepareCrashSignalDelivery();
  MainPayload* payload = static_cast<MainPayload*>(raw);
  VMState& state = *payload->state;
  VmThreadContext* ctx = new VmThreadContext();
  ctx->state = &state;
  ctx->tid = 1;
  ctx->is_main = true;
  ctx->started.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    g_all_ctxs.push_back(ctx);
    if (state.guest.main_thread != nullptr && ctx->thread == nullptr) {
      // main peer 可能已由宿主预先创建（如初始化期）；若有则绑定。
      ctx->thread = state.guest.main_thread;
      g_ctx_by_thread[ctx->thread] = ctx;
    }
  }
  g_main_ctx.store(ctx, std::memory_order_release);
  EnterThreadEnv(ctx);

  bool fn_ok = false;
  if (payload->fn != nullptr) {
    fn_ok = payload->fn(state, payload->arg);
  }
  state.ClearException();
  g_main_done.store(true, std::memory_order_release);

  // 主入口返回后等待非 daemon 线程结束（除非设备考调用 RequestGuestSessionStop
  // 或外部取消/预算超时）。daemon 线程不阻止退出。
  if (!g_session_stop_requested.load(std::memory_order_acquire) &&
      !state.execution_cancel_requested.load(std::memory_order_acquire)) {
    std::unique_lock<std::mutex> lock(g_thread_mu);
    for (;;) {
      if (g_session_stop_requested.load(std::memory_order_acquire) ||
          state.execution_cancel_requested.load(std::memory_order_acquire)) {
        break;
      }
      bool any_live = false;
      for (VmThreadContext* c : g_all_ctxs) {
        if (c == ctx) continue;
        if (c->started.load() && !c->completed.load() && !c->daemon.load()) {
          any_live = true;
          break;
        }
      }
      if (!any_live) break;
      g_main_wait_cv.wait_for(lock, std::chrono::milliseconds(20));
    }
  }
  if (g_session_stop_requested.load(std::memory_order_acquire) ||
      state.execution_cancel_requested.load(std::memory_order_acquire)) {
    // 收卷/取消：残留线程在解释器与阻塞原语中观察到取消后自行退出。
    state.execution_cancel_requested.store(true, std::memory_order_release);
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      NotifyAllCtxsLocked();
    }
  }

  DispatchThreadTerminated(state, ctx);
  FinishThreadCommon(ctx, false);
  LeaveThreadEnv(ctx);
  ctx->host_exited.store(true, std::memory_order_release);

  {
    std::lock_guard<std::mutex> lock(payload->mu);
    payload->ok = fn_ok;
    payload->done = true;
  }
  payload->cv.notify_all();
  return nullptr;
}

// ---- GC 栈区提供者：枚举全部其他存活 guest OS 线程的栈 ----
void VmStackProvider(void* /*ctx*/, void (*add)(void*, size_t, void*), void* arg) {
  std::vector<std::pair<uintptr_t, uintptr_t>> ranges;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    VmThreadContext* self = g_current_ctx;
    for (VmThreadContext* c : g_all_ctxs) {
      if (c == self || c->completed.load()) continue;
      uintptr_t lo = c->stack_low.load(std::memory_order_acquire);
      uintptr_t hi = c->stack_high.load(std::memory_order_acquire);
      if (lo != 0 && hi > lo) ranges.emplace_back(lo, hi);
    }
  }
  for (auto& r : ranges) {
    add(reinterpret_cast<void*>(r.first), static_cast<size_t>(r.second - r.first), arg);
  }
}

// STW hooks for gc.cc
bool BeginGcStw() {
  std::unique_lock<std::mutex> lock(g_stw_mu);
  g_stw_requested.store(true, std::memory_order_release);
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  for (;;) {
    std::vector<VmThreadContext*> wait_for;
    {
      std::lock_guard<std::mutex> tlock(g_thread_mu);
      VmThreadContext* self = g_current_ctx;
      for (VmThreadContext* c : g_all_ctxs) {
        if (c == self || c->completed.load()) continue;
        ExecutionContext* ec = c->exec_ctx;
        if (ec == nullptr) continue;
        if (ec->interpreter_depth.load(std::memory_order_acquire) <= 0) continue;
        if (ec->blocked_at_safepoint.load(std::memory_order_acquire)) continue;
        if (ec->at_gc_safepoint.load(std::memory_order_acquire)) continue;
        wait_for.push_back(c);
      }
    }
    if (wait_for.empty()) return true;
    if (std::chrono::steady_clock::now() >= deadline) {
      // 兜底前把没到安全点的线程记下来：否则「GC 等不到人」只表现为整机变慢，
      // 看不出是谁卡住。tid + 解释器深度 + 等待态足以区分 monitor 争用 / 堆锁 /
      // 阻塞原语。这条日志只在超时路径打，正常 GC 不受影响。
#if defined(__ANDROID__)
      std::string detail;
      for (VmThreadContext* c : wait_for) {
        detail += " tid=" + std::to_string(static_cast<long long>(c->tid));
        detail += " host_tid=" + std::to_string(c->host_tid.load());
        detail += " depth=" +
                  std::to_string(c->exec_ctx != nullptr
                                     ? c->exec_ctx->interpreter_depth.load()
                                     : -1);
        detail += " wait=" + std::to_string(c->wait_state.load());
      }
      __android_log_print(ANDROID_LOG_WARN, "DexVmGcStw",
                          "STW deadline: %zu thread(s) not at safepoint:%s",
                          wait_for.size(), detail.c_str());
#endif
      return true;  // 防死锁兜底
    }
    g_stw_cv.wait_for(lock, std::chrono::milliseconds(2));
  }
}

void EndGcStw() {
  {
    std::lock_guard<std::mutex> lock(g_stw_mu);
    g_stw_requested.store(false, std::memory_order_release);
  }
  g_stw_cv.notify_all();
}

// 等待原语（供旧内建调用；复用新的 OS 阻塞实现）
VObject* ThreadArg(const Value* args, size_t n, size_t index) {
  if (args == nullptr || index >= n) return nullptr;
  return static_cast<VObject*>(args[index].ref);
}

void PumpMessages(VMState& state, bool* ok) {
  MessagePump pump = GetMessagePump();
  if (pump == nullptr) return;
  std::string pump_err;
  if (!pump(state, &pump_err)) {
    state.ThrowNew("Ljava/lang/RuntimeException;", pump_err);
    *ok = false;
  }
}

}  // namespace

// =====================================================================
// 公共 API：线程状态 / 阻塞原语
// =====================================================================

void GuestStacksVisitForGc(void (*add)(void*, size_t, void*), void* arg) {
  VmStackProvider(nullptr, add, arg);
}

VObject* MainThreadPeer(VMState& state) { return MainThreadPeerImpl(state); }

void SetVmThreadLifecycleHooks(const VmThreadLifecycleHooks* hooks) {
  g_lifecycle_hooks.store(hooks, std::memory_order_release);
}

void GuestThreadEnterInterpreter(ExecutionContext* ctx) {
  if (ctx != nullptr) {
    ctx->interpreter_depth.fetch_add(1, std::memory_order_acq_rel);
  }
}

void GuestThreadEnterInterpreter() {
  GuestThreadEnterInterpreter(CurrentExecutionContext());
}

void GuestThreadLeaveInterpreter(ExecutionContext* ctx) {
  if (ctx != nullptr) {
    int prev = ctx->interpreter_depth.fetch_sub(1, std::memory_order_acq_rel);
    if (prev <= 1) {
      ctx->interpreter_depth.store(0, std::memory_order_release);
      // 仅 GC 正在等待离开解释器时才需要唤醒，避免每次栈顶返回都进 condvar。
      if (g_stw_requested.load(std::memory_order_acquire)) {
        g_stw_cv.notify_all();
      }
    }
  }
}

void GuestThreadLeaveInterpreter() {
  GuestThreadLeaveInterpreter(CurrentExecutionContext());
}

void GuestSafepointPoll() {
  if (!g_stw_requested.load(std::memory_order_acquire)) return;
  ExecutionContext* ec = CurrentExecutionContext();
  if (ec == nullptr) return;
  ec->at_gc_safepoint.store(true, std::memory_order_release);
  g_stw_cv.notify_all();
  std::unique_lock<std::mutex> lock(g_stw_mu);
  g_stw_cv.wait(lock, [] {
    return !g_stw_requested.load(std::memory_order_acquire);
  });
  ec->at_gc_safepoint.store(false, std::memory_order_release);
  g_stw_cv.notify_all();
}

// ---- guest 原生阻塞原语的 GC 安全点登记 ----
// guest Java 线程进入 nativevm 的阻塞原语（futex / sem_wait / cond_wait / barrier）时
// 不再执行解释器字节码：帧栈原封不动留在 ExecutionContext 里，GC 的保守扫描能完整
// 看到根。漏登记的话 BeginGcStw 会把它当成「没到安全点」，每轮 GC 都白等满 5 秒
// 兜底——一个卡在 sem_wait 的线程就能把整机拖成每 5 秒一次 GC。
namespace {
thread_local int g_native_block_depth = 0;
thread_local bool g_native_block_prev = false;
}  // namespace

extern "C" void DexVmGuestNativeBlockBegin() {
  ExecutionContext* ec = CurrentExecutionContext();
  if (ec == nullptr) return;
  if (g_native_block_depth++ != 0) return;
  g_native_block_prev =
      ec->blocked_at_safepoint.exchange(true, std::memory_order_acq_rel);
}

extern "C" void DexVmGuestNativeBlockEnd() {
  if (g_native_block_depth <= 0) return;
  if (--g_native_block_depth != 0) return;
  ExecutionContext* ec = CurrentExecutionContext();
  if (ec != nullptr) {
    ec->blocked_at_safepoint.store(g_native_block_prev,
                                   std::memory_order_release);
  }
}

void GuestRuntimeNotifyAll() {
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    NotifyAllCtxsLocked();
  }
  std::lock_guard<std::mutex> lock(g_thread_mu);
  g_main_wait_cv.notify_all();
}

bool CurrentGuestThreadStackBounds(uintptr_t* low, uintptr_t* high) {
  VmThreadContext* me = g_current_ctx;
  if (me == nullptr) {
    uintptr_t lo = 0, hi = 0;
#if defined(__APPLE__)
    void* top = pthread_get_stackaddr_np(pthread_self());
    size_t sz = pthread_get_stacksize_np(pthread_self());
    if (top != nullptr && sz > 0) {
      hi = reinterpret_cast<uintptr_t>(top);
      lo = hi - sz;
    }
#else
    pthread_attr_t attr;
    if (pthread_getattr_np(pthread_self(), &attr) == 0) {
      void* base = nullptr;
      size_t sz = 0;
      if (pthread_attr_getstack(&attr, &base, &sz) == 0 && base != nullptr && sz > 0) {
        lo = reinterpret_cast<uintptr_t>(base);
        hi = lo + sz;
      }
      pthread_attr_destroy(&attr);
    }
#endif
    if (lo == 0) return false;
    if (low != nullptr) *low = lo;
    if (high != nullptr) *high = hi;
    return true;
  }
  uintptr_t lo = me->stack_low.load(std::memory_order_acquire);
  uintptr_t hi = me->stack_high.load(std::memory_order_acquire);
  if (lo == 0) return false;
  if (low != nullptr) *low = lo;
  if (high != nullptr) *high = hi;
  return true;
}

void* CurrentGuestThreadHandle() { return g_current_ctx; }
void* VmThreadCurrentHandle() { return g_current_ctx; }

void VmThreadWakeHandle(void* handle) {
  auto* ctx = static_cast<VmThreadContext*>(handle);
  if (ctx != nullptr) ctx->cv.notify_all();
  std::lock_guard<std::mutex> lock(g_thread_mu);
  g_main_wait_cv.notify_all();
}

bool VmThreadWaitExternal(void* handle, long long deadline_ms,
                          bool (*pred)(void*), void* arg) {
  VmThreadContext* ctx = handle != nullptr ? static_cast<VmThreadContext*>(handle)
                                           : g_current_ctx;
  std::unique_lock<std::mutex> lock(g_thread_mu);
  // pred 可能取自己的锁（如 SessionState::mu）；在 g_thread_mu 下直接调用若
  // 反序（对方取 SessionState 再 wake->g_thread_mu）会死锁，故分片等待后
  // 放锁调用 pred。
  auto tp = deadline_ms >= 0 ? std::chrono::steady_clock::time_point(
                                   std::chrono::milliseconds(deadline_ms))
                             : std::chrono::steady_clock::time_point::max();
  const bool timed = deadline_ms >= 0;
  if (ctx != nullptr && ctx->exec_ctx != nullptr) {
    ctx->exec_ctx->blocked_at_safepoint.store(true, std::memory_order_release);
  }
  bool result = false;
  for (;;) {
    if (ctx != nullptr && GuestCancelledFor(ctx->state)) break;
    lock.unlock();
    bool pred_ok = pred != nullptr && pred(arg);
    lock.lock();
    if (pred_ok) {
      result = true;
      break;
    }
    if (timed && std::chrono::steady_clock::now() >= tp) break;
    auto slice_end = std::min(timed ? tp : std::chrono::steady_clock::time_point::max(),
                              std::chrono::steady_clock::now() +
                                  std::chrono::milliseconds(20));
    if (ctx != nullptr) {
      ctx->cv.wait_until(lock, slice_end);
    } else {
      lock.unlock();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      lock.lock();
    }
  }
  if (ctx != nullptr && ctx->exec_ctx != nullptr) {
    ctx->exec_ctx->blocked_at_safepoint.store(false, std::memory_order_release);
  }
  return result;
}

long long VmThreadNowMs() { return NowSteadyMs(); }

void* VmThreadAttachCurrentForGc(VMState* state) {
  auto* ctx = new VmThreadContext();
  ctx->state = state;
  ctx->is_main = false;
  ctx->started.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctx->tid = ++g_tid_counter;
    g_all_ctxs.push_back(ctx);
  }
  ctx->exec_ctx = AcquireExecutionContext(ctx);
  ctx->exec_ctx->state = state;
  InstallExecutionContext(ctx->exec_ctx);
  g_current_ctx = ctx;
  RecordStackBounds(ctx);
  return ctx;
}

void VmThreadDetachCurrentForGc(void* handle) {
  auto* ctx = static_cast<VmThreadContext*>(handle);
  if (ctx == nullptr) return;
  GuestSafepointPoll();  // 若 GC 正在 STW，先等它完成再注销
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    auto it = std::find(g_all_ctxs.begin(), g_all_ctxs.end(), ctx);
    if (it != g_all_ctxs.end()) g_all_ctxs.erase(it);
    ctx->completed.store(true, std::memory_order_release);
  }
  if (ctx->exec_ctx != nullptr) {
    InstallExecutionContext(nullptr);
    ExecutionContext* ec = ctx->exec_ctx;
    ctx->exec_ctx = nullptr;
    ReleaseExecutionContext(ec);
  }
  if (g_current_ctx == ctx) g_current_ctx = nullptr;
  ctx->stack_low.store(0, std::memory_order_release);
  ctx->stack_high.store(0, std::memory_order_release);
}

void* GuestThreadAttachCurrentLazy(VMState* state) {
  if (g_current_ctx != nullptr) return g_current_ctx;
  const VmThreadLifecycleHooks* hooks =
      g_lifecycle_hooks.load(std::memory_order_acquire);
  if (hooks == nullptr || hooks->enter == nullptr) return nullptr;
  auto* ctx = new VmThreadContext();
  ctx->state = state;
  ctx->is_main = false;
  ctx->started.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctx->tid = ++g_tid_counter;
    g_all_ctxs.push_back(ctx);
  }
  ctx->exec_ctx = AcquireExecutionContext(ctx);
  ctx->exec_ctx->state = state;
  InstallExecutionContext(ctx->exec_ctx);
  g_current_ctx = ctx;
  RecordStackBounds(ctx);
  bool ok = true;
  ctx->native_token =
      hooks->enter(static_cast<uint32_t>(ctx->tid), 0, "NativeThread", false,
                   state, &ok);
  return ctx;
}

void GuestThreadDetachCurrentLazy(void* handle) {
  auto* ctx = static_cast<VmThreadContext*>(handle);
  if (ctx == nullptr) return;
  const VmThreadLifecycleHooks* hooks =
      g_lifecycle_hooks.load(std::memory_order_acquire);
  if (hooks != nullptr && hooks->leave != nullptr && ctx->native_token != nullptr) {
    hooks->leave(ctx->native_token);
    ctx->native_token = nullptr;
  }
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    auto it = std::find(g_all_ctxs.begin(), g_all_ctxs.end(), ctx);
    if (it != g_all_ctxs.end()) g_all_ctxs.erase(it);
    ctx->completed.store(true, std::memory_order_release);
  }
  if (ctx->exec_ctx != nullptr) {
    InstallExecutionContext(nullptr);
    ExecutionContext* ec = ctx->exec_ctx;
    ctx->exec_ctx = nullptr;
    ReleaseExecutionContext(ec);
  }
  if (g_current_ctx == ctx) g_current_ctx = nullptr;
  ctx->stack_low.store(0, std::memory_order_release);
  ctx->stack_high.store(0, std::memory_order_release);
  delete ctx;
}

void RequestGuestSessionStop() {
  g_session_stop_requested.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    NotifyAllCtxsLocked();
  }
  std::lock_guard<std::mutex> lock(g_thread_mu);
  g_main_wait_cv.notify_all();
}

// ---- 公开 Thread 实现 ----

Value ThreadCurrentThread(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n; (void)ok;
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
  VmThreadContext* me = CurrentCtx();
  if (me == nullptr) {
    struct timespec ts;
    ts.tv_sec = static_cast<time_t>(ms / 1000);
    ts.tv_nsec = static_cast<long>((ms % 1000) * 1000000L + ns);
    nanosleep(&ts, nullptr);
    return Value{};
  }
  {
    bool interrupted_before = false;
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      interrupted_before = me->interrupted.load(std::memory_order_acquire);
      if (interrupted_before) me->interrupted.store(false, std::memory_order_release);
    }
    if (interrupted_before) {
      state.ThrowNew("Ljava/lang/InterruptedException;", "thread interrupted");
      *ok = false;
      return Value{};
    }
  }
  PumpMessages(state, ok);
  if (!*ok) return Value{};
  if (ms > 0 || ns > 0) {
    long long total_ms = ms + (ns + 999999) / 1000000;
    long long deadline = total_ms == 0 ? NowSteadyMs()
                                       : NowSteadyMs() + static_cast<long long>(total_ms);
    std::unique_lock<std::mutex> lock(g_thread_mu);
    me->wait_state.store(3, std::memory_order_release);
    int res = WaitCtxLocked(lock, me, deadline, &PredInterrupted, me);
    me->wait_state.store(0, std::memory_order_release);
    if (res == 1) {
      me->interrupted.store(false, std::memory_order_release);
      lock.unlock();
      state.ThrowNew("Ljava/lang/InterruptedException;", "thread interrupted");
      *ok = false;
      return Value{};
    }
    if (res == -1) {
      lock.unlock();
      return Value{};
    }
  }
  return Value{};
}

Value ThreadIsAlive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n; (void)state; (void)ok;
  Value r{};
  VmThreadContext* me = CurrentCtx();
  if (me != nullptr && me->thread == self) {
    r.i = me->completed.load() ? 0 : 1;
    return r;
  }
  VmThreadContext* ctx = CtxOfThread(self);
  if (ctx != nullptr) {
    r.i = (ctx->started.load() && !ctx->completed.load()) ? 1 : 0;
    return r;
  }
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
  VmThreadContext* me = CurrentCtx();
  std::lock_guard<std::mutex> lock(g_thread_mu);
  MonitorRec& rec = GetMonitorLocked(o);
  r.i = rec.count > 0 && rec.owner == me ? 1 : 0;
  return r;
}

Value ThreadStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  VmThreadContext* me = CurrentCtx();
  if (me == nullptr || !g_in_guest_main.load(std::memory_order_acquire)) {
    state.ThrowNew("Ljava/lang/InternalError;",
                   "Thread.start: guest thread runtime not active (RunGuestMain)");
    *ok = false;
    return Value{};
  }
  VmThreadContext* ctx = EnsureCtx(state, self);
  if (ctx->started.load(std::memory_order_acquire)) {
    state.ThrowNew("Ljava/lang/IllegalThreadStateException;", "thread already started");
    *ok = false;
    return Value{};
  }
  ctx->state = &state;
  ctx->started.store(true, std::memory_order_release);
  auto* payload = new ThreadStartPayload{ctx};
  if (!StartDetachedThread(&JavaThreadEntry, payload, kGuestStackBytes)) {
    delete payload;
    ctx->started.store(false, std::memory_order_release);
    state.ThrowNew("Ljava/lang/InternalError;", "Thread.start: OS thread create failed");
    *ok = false;
    return Value{};
  }
#if defined(__ANDROID__)
  std::string tname = ThreadPeerName(state, self);
#endif
  return Value{};
}

Value ThreadJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  int64_t millis = (n > 0) ? args[0].l : 0;
  int32_t nanos = (n > 1) ? args[1].i : 0;
  if (millis < 0 || nanos < 0 || nanos > 999999) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "join: invalid timeout");
    *ok = false;
    return Value{};
  }
  if (nanos > 0 && millis < INT64_MAX) millis++;
  VmThreadContext* me = RequireGuestThread(state, ok);
  if (me == nullptr) return Value{};
  VmThreadContext* target = CtxOfThread(self);
  if (target == nullptr || !target->started.load() || target->completed.load()) {
    return Value{};
  }
  if (target == me) {
    // Thread.join 自己：Java 语义为阻塞等待自己结束（不会发生）——跳过。
    return Value{};
  }
  long long deadline = millis == 0 ? -1 : NowSteadyMs() + static_cast<long long>(millis);
  std::unique_lock<std::mutex> lock(g_thread_mu);
  me->wait_state.store(millis == 0 ? 2 : 3, std::memory_order_release);
  int res = WaitCtxLocked(lock, me, deadline, &PredCompleted, target);
  me->wait_state.store(0, std::memory_order_release);
  (void)res;
  lock.unlock();
  if (ThrowIfInterrupted(state, me, ok)) return Value{};
  return Value{};
}

Value ThreadInterrupt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)args; (void)n; (void)ok;
  VmThreadContext* ctx = CtxOfThread(self);
  if (ctx == nullptr) return Value{};
  std::lock_guard<std::mutex> lock(g_thread_mu);
  ctx->interrupted.store(true, std::memory_order_release);
  ctx->cv.notify_all();
  return Value{};
}

Value ThreadYield(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  GuestSafepointPoll();
  std::this_thread::yield();
  return Value{};
}

Value ThreadOnSpinWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n;
  *ok = true;
  return Value{};
}

// ---- Object monitor ----

Value ObjWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  int64_t millis = (n > 0) ? args[0].l : 0;
  int32_t nanos = (n > 1) ? args[1].i : 0;
  if (millis < 0 || nanos < 0 || nanos > 999999) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "wait: invalid timeout");
    *ok = false;
    return Value{};
  }
  if (nanos > 0 && millis < INT64_MAX) millis++;
  VmThreadContext* me = RequireGuestThread(state, ok);
  if (me == nullptr) return Value{};
  uint32_t saved = 0;
  VmThreadContext* granted = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    MonitorRec& rec = GetMonitorLocked(self);
    if (rec.owner != me) {
      saved = UINT32_MAX;
    } else {
      saved = rec.count;
      rec.count = 0;
      rec.owner = nullptr;
      granted = GrantEntryWaiterLocked(rec);
      me->wait_notified.store(false, std::memory_order_release);
      rec.wait_waiters.push_back(me);
    }
  }
  if (saved == UINT32_MAX) {
    state.ThrowNew("Ljava/lang/IllegalMonitorStateException;", "Object.wait: not owner");
    *ok = false;
    return Value{};
  }
  WakeCtx(granted);
  long long deadline = millis == 0 ? -1 : NowSteadyMs() + static_cast<long long>(millis);
  {
    std::unique_lock<std::mutex> lock(g_thread_mu);
    me->wait_state.store(millis == 0 ? 2 : 3, std::memory_order_release);
    WaitCtxLocked(lock, me, deadline, &PredNotifiedOrInterrupted, me);
    me->wait_state.store(0, std::memory_order_release);
    auto it = g_monitors.find(self);
    if (it != g_monitors.end()) {
      auto& wq = it->second.wait_waiters;
      wq.erase(std::remove(wq.begin(), wq.end(), me), wq.end());
    }
  }
  // 重入拿回 monitor（不可中断）
  {
    std::unique_lock<std::mutex> lock(g_thread_mu);
    MonitorRec& rec = GetMonitorLocked(self);
    if (rec.owner == me) {
      rec.count = saved;
    } else if (rec.owner == nullptr) {
      rec.owner = me;
      rec.count = saved;
    } else {
      rec.entry_waiters.push_back(me);
      me->wait_state.store(1, std::memory_order_release);
      auto reacquire_pred = [](void* raw) -> bool {
        auto* pair = static_cast<std::pair<MonitorRec*, VmThreadContext*>*>(raw);
        return pair->first->owner == pair->second;
      };
      std::pair<MonitorRec*, VmThreadContext*> pa{&rec, me};
      while (rec.owner != me && !GuestCancelledFor(&state)) {
        WaitCtxLocked(lock, me, -1, reacquire_pred, &pa);
        if (rec.owner == nullptr && !GuestCancelledFor(&state)) {
          auto& ew = rec.entry_waiters;
          ew.erase(std::remove(ew.begin(), ew.end(), me), ew.end());
          rec.owner = me;
          rec.count = 1;
          break;
        }
      }
      me->wait_state.store(0, std::memory_order_release);
      if (rec.owner == me) rec.count = saved;
    }
  }
  if (state.HasPendingException()) {
    *ok = false;
    return Value{};
  }
  if (ThrowIfInterrupted(state, me, ok)) return Value{};
  return Value{};
}

Value ObjNotify(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  VmThreadContext* me = CurrentCtx();
  VmThreadContext* notified = nullptr;
  bool not_owner = false;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    MonitorRec& rec = GetMonitorLocked(self);
    if (rec.owner != me || (me == nullptr && rec.count == 0)) {
      not_owner = true;
    } else if (!rec.wait_waiters.empty()) {
      notified = rec.wait_waiters.front();
      rec.wait_waiters.erase(rec.wait_waiters.begin());
      notified->wait_notified.store(true, std::memory_order_release);
    }
  }
  if (not_owner) {
    state.ThrowNew("Ljava/lang/IllegalMonitorStateException;", "Object.notify: not owner");
    *ok = false;
    return Value{};
  }
  WakeCtx(notified);
  return Value{};
}

Value ObjNotifyAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  VmThreadContext* me = CurrentCtx();
  std::vector<VmThreadContext*> notified;
  bool not_owner = false;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    MonitorRec& rec = GetMonitorLocked(self);
    if (rec.owner != me || (me == nullptr && rec.count == 0)) {
      not_owner = true;
    } else {
      notified.swap(rec.wait_waiters);
      for (VmThreadContext* w : notified) {
        w->wait_notified.store(true, std::memory_order_release);
      }
    }
  }
  if (not_owner) {
    state.ThrowNew("Ljava/lang/IllegalMonitorStateException;", "Object.notifyAll: not owner");
    *ok = false;
    return Value{};
  }
  for (VmThreadContext* w : notified) WakeCtx(w);
  return Value{};
}

Value UnsafePark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self;
  bool is_absolute = (n > 0) && args[0].i != 0;
  int64_t time = (n > 1) ? args[1].l : 0;
  VmThreadContext* me = CurrentCtx();
  if (me == nullptr) {
    *ok = true;
    return Value{};
  }
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    if (me->interrupted.load(std::memory_order_acquire)) {
      *ok = true;
      return Value{};
    }
    if (me->park_permit.exchange(false, std::memory_order_acq_rel)) {
      *ok = true;
      return Value{};
    }
  }
  long long deadline = -1;
  if (time > 0) {
    long long total_ms = 0;
    if (is_absolute) {
      total_ms = time - NowWallMs();
    } else {
      // Avoid signed overflow for huge relative durations (LockSupport.parkNanos
      // uses Long.MAX_VALUE as "almost forever"); round up without adding first.
      total_ms = time / 1000000 + (time % 1000000 != 0 ? 1 : 0);
    }
    if (total_ms < 0) total_ms = 0;
    const long long now_ms = NowSteadyMs();
    deadline = total_ms > INT64_MAX - now_ms ? INT64_MAX : now_ms + total_ms;
  }
  std::unique_lock<std::mutex> lock(g_thread_mu);
  me->wait_state.store(deadline < 0 ? 2 : 3, std::memory_order_release);
  WaitCtxLocked(lock, me, deadline, &PredParkedOrInterrupted, me);
  me->wait_state.store(0, std::memory_order_release);
  me->park_permit.exchange(false, std::memory_order_acq_rel);
  *ok = true;
  return Value{};
}

Value UnsafeUnpark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)ok;
  VObject* thread = (n > 0) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  VmThreadContext* ctx = CtxOfThread(thread);
  if (ctx == nullptr) return Value{};
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctx->park_permit.store(true, std::memory_order_release);
    ctx->cv.notify_all();
  }
  return Value{};
}

// ---- 线程状态查询 / 栈回溯 ----

void DumpJavaStackForDiag(const char* tag) {
  VmThreadContext* me = CurrentCtx();
  if (me == nullptr || me->exec_ctx == nullptr) return;
  const std::vector<Frame*>& frames = me->exec_ctx->frame_stack;
  int idx = 0;
  for (auto it = frames.rbegin(); it != frames.rend() && idx < 28; ++it) {
    const Frame* f = *it;
    if (f == nullptr || f->method == nullptr) continue;
    const VMethod* m = f->method;
    __android_log_print(ANDROID_LOG_INFO, "DexVmStack", "%s #%d %s.%s", tag, idx++,
                        m->declaring != nullptr ? m->declaring->descriptor.c_str() : "?",
                        m->name.c_str());
  }
}

Value ThreadGetStackTrace(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)args; (void)n;
  VClass* arr_k = state.linker->FindClass("[Ljava/lang/StackTraceElement;");
  VClass* ste_cls = state.linker->FindClass("Ljava/lang/StackTraceElement;");
  if (arr_k == nullptr || ste_cls == nullptr) {
    *ok = false;
    return Value{};
  }
  VmThreadContext* target = CtxOfThread(self);
  VmThreadContext* me = CurrentCtx();
  const std::vector<Frame*>* frames = nullptr;
  // 只回溯当前线程自己的 frame_stack。其他 guest 线程的 frame_stack 会被
  // 该线程在每次方法调用时并发 push/pop（退出时上下文还会释放），未停机
  // 直接读取 Frame* 会产生悬空指针并 SIGSEGV（Sentry ANR 看门狗调用
  // Thread.getAllStackTraces 时触发）。与本线程无关的查询返回空栈，
  // 与 ART 在无法挂起目标线程时“无可用栈”的语义一致。
  if (me != nullptr && me->exec_ctx != nullptr && (target == me || target == nullptr)) {
    frames = &me->exec_ctx->frame_stack;
  }
  size_t count = 0;
  if (frames != nullptr) {
    count = std::min<size_t>(frames->size(), 32);
  }
  VArray* arr = state.linker->AllocArray(arr_k, static_cast<int32_t>(count));
  if (arr == nullptr) {
    ThrowOOM(state, "Thread.getStackTrace");
    *ok = false;
    return Value{};
  }
  int32_t i = 0;
  if (frames != nullptr && count > 0) {
    for (auto it = frames->rbegin(); it != frames->rend() && i < static_cast<int32_t>(count);
         ++it) {
      const Frame* f = *it;
      if (f == nullptr || f->method == nullptr) continue;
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

// ---- monitor 解释器落点 ----

void MonitorEnterImpl(VMState& state, ObjHeader* obj) {
  VmThreadContext* me = CurrentCtx();
  std::unique_lock<std::mutex> lock(g_thread_mu);
  MonitorRec& rec = GetMonitorLocked(obj);
  if (me != nullptr && rec.owner == me) {
    rec.count += 1;
    return;
  }
  if (rec.owner == nullptr) {
    rec.owner = me;
    rec.count += 1;
    return;
  }
  if (me == nullptr) {
    // 宿主直调（无线程上下文）单流兼容：接管保活。
    rec.owner = nullptr;
    rec.count += 1;
    return;
  }
  rec.entry_waiters.push_back(me);
  me->wait_state.store(1, std::memory_order_release);
  while (rec.owner != me && !GuestCancelledFor(&state)) {
    // 谓词：owner == me
    auto pred = [](void* raw) -> bool {
      auto* pair = static_cast<std::pair<MonitorRec*, VmThreadContext*>*>(raw);
      return pair->first->owner == pair->second;
    };
    std::pair<MonitorRec*, VmThreadContext*> pa{&rec, me};
    WaitCtxLocked(lock, me, -1, pred, &pa);
    if (rec.owner == nullptr && !GuestCancelledFor(&state)) {
      auto& ew = rec.entry_waiters;
      ew.erase(std::remove(ew.begin(), ew.end(), me), ew.end());
      rec.owner = me;
      rec.count = 1;
      break;
    }
  }
  me->wait_state.store(0, std::memory_order_release);
}

bool MonitorExitImpl(VMState& state, ObjHeader* obj) {
  VmThreadContext* me = CurrentCtx();
  VmThreadContext* granted = nullptr;
  bool not_owner = false;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    MonitorRec& rec = GetMonitorLocked(obj);
    if (rec.owner != me || rec.count == 0) {
      not_owner = true;
    } else {
      rec.count -= 1;
      if (rec.count == 0) {
        rec.owner = nullptr;
        granted = GrantEntryWaiterLocked(rec);
      }
    }
  }
  if (not_owner) {
    state.ThrowNew("Ljava/lang/IllegalMonitorStateException;", "monitor-exit: not owner");
    return false;
  }
  WakeCtx(granted);
  return true;
}

uint32_t ObjectMonitorCount(const ObjHeader* obj) {
  if (obj == nullptr) return 0;
  std::lock_guard<std::mutex> lock(g_thread_mu);
  auto it = g_monitors.find(const_cast<ObjHeader*>(obj));
  return it != g_monitors.end() ? it->second.count : 0;
}

// ---- 主入口 / 运行时复位 ----

void SetGuestRunBudgetMs(long long ms) {
  if (ms > 0) g_guest_run_budget_ms.store(ms);
}
long long GuestRunBudgetMs() { return g_guest_run_budget_ms.load(); }
const char* GuestRunFailureReason() {
  static thread_local std::string copy;
  std::lock_guard<std::mutex> lock(g_thread_mu);
  copy = g_guest_run_error;
  return copy.c_str();
}

namespace {

void CleanupSessionState() {
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    for (VmThreadContext* c : g_all_ctxs) {
      c->completed.store(true, std::memory_order_release);
      c->stack_low.store(0, std::memory_order_release);
      c->stack_high.store(0, std::memory_order_release);
    }
    g_ctx_by_thread.clear();
    g_monitors.clear();
  }
  ResetExecutionContexts();
  g_main_ctx.store(nullptr, std::memory_order_release);
  g_in_guest_main.store(false, std::memory_order_release);
  g_main_done.store(false, std::memory_order_release);
  g_session_stop_requested.store(false, std::memory_order_release);
  g_session_state.store(nullptr, std::memory_order_release);
  SetCurrentVMStateForExecution(nullptr);
}

}  // namespace

bool RunGuestMainImpl(VMState& state, GuestMainFn fn, void* arg) {
  SetCurrentVMStateForExecution(&state);
  EnsureOomReserve(state);
  TlsResetWaiters();
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    g_guest_run_error.clear();
  }
  g_session_state.store(&state, std::memory_order_release);
  if (g_in_guest_main.load(std::memory_order_acquire)) {
    // 嵌套调用（guest 线程内再次 RunGuestMain）：直接在当前线程执行。
    bool ok = fn != nullptr && fn(state, arg);
    return ok;
  }
  // 清上一会话残留（若有已完成线程上下文）。
  g_session_stop_requested.store(false, std::memory_order_release);
  g_in_guest_main.store(true, std::memory_order_release);
  g_main_done.store(false, std::memory_order_release);

  // 全局栈根提供者 + GC STW 屏障接缝。
  mem::SetGlobalStackProvider(&VmStackProvider, nullptr);
  gc::SetGcStwHooks(&BeginGcStw, &EndGcStw);

  auto* payload = new MainPayload();
  payload->state = &state;
  payload->fn = fn;
  payload->arg = arg;
  const long long budget_ms = g_guest_run_budget_ms.load();
  if (!StartDetachedThread(&MainThreadEntry, payload, kGuestStackBytes)) {
    delete payload;
    CleanupSessionState();
    std::lock_guard<std::mutex> lock(g_thread_mu);
    g_guest_run_error = "failed to create main OS thread";
    return false;
  }
  bool finished = false;
  {
    std::unique_lock<std::mutex> lock(payload->mu);
    if (budget_ms <= 0) {
      payload->cv.wait(lock, [&] { return payload->done; });
      finished = true;
    } else {
      finished = payload->cv.wait_for(lock, std::chrono::milliseconds(budget_ms),
                                      [&] { return payload->done; });
    }
  }
  bool ok = finished && payload->ok;
  if (!finished) {
    state.execution_cancel_requested.store(true, std::memory_order_release);
    GuestRuntimeNotifyAll();
    // 给被取消的线程一点时间退出解释器；随后仍按超时归因返回。
    {
      std::unique_lock<std::mutex> lock(payload->mu);
      payload->cv.wait_for(lock, std::chrono::milliseconds(100),
                           [&] { return payload->done; });
    }
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      g_guest_run_error = "scheduler budget " + std::to_string(budget_ms) +
                          "ms exceeded (guest run abandoned mid-flight), guest frame depth at abandon=" +
                          std::to_string(state.frame_stack.size());
    }
    ok = false;
  } else if (!ok) {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    if (g_guest_run_error.empty()) {
      g_guest_run_error = "guest main entry failed";
    }
  }
  // 协作停止残留的 daemon 线程并等待其宿主 OS 线程真正退出，再释放执行上下文；
  // 否则仍在解释器栈上的线程会因为执行上下文被清空/GC 栈根消失而崩溃。
  {
    const bool prev_cancel =
        state.execution_cancel_requested.exchange(true, std::memory_order_acq_rel);
    GuestRuntimeNotifyAll();
    auto drain_deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(5000);
    std::unique_lock<std::mutex> drain_lock(g_thread_mu);
    for (;;) {
      bool pending = false;
      for (VmThreadContext* c : g_all_ctxs) {
        if (c->started.load(std::memory_order_acquire) &&
            !c->host_exited.load(std::memory_order_acquire)) {
          pending = true;
          break;
        }
      }
      if (!pending) break;
      if (std::chrono::steady_clock::now() >= drain_deadline) break;
      g_main_wait_cv.wait_for(drain_lock, std::chrono::milliseconds(10));
    }
    state.execution_cancel_requested.store(prev_cancel, std::memory_order_release);
  }
  // 会话收尾（若仍有残留线程，保持其上下文对象不释放；映射清空）。
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    for (VmThreadContext* c : g_all_ctxs) {
      if (c->exec_ctx != nullptr) {
        // 释放 GC 注册，防止下一会话泄漏/悬挂。
        ReleaseExecutionContext(c);
        c->exec_ctx = nullptr;
      }
      c->completed.store(true, std::memory_order_release);
    }
    g_ctx_by_thread.clear();
    g_monitors.clear();
    g_all_ctxs.clear();
  }
  ResetExecutionContexts();
  mem::SetGlobalStackProvider(nullptr, nullptr);
  gc::SetGcStwHooks(nullptr, nullptr);
  state.frame_stack.clear();
  state.last_throw_backtrace.clear();
  g_main_ctx.store(nullptr, std::memory_order_release);
  g_in_guest_main.store(false, std::memory_order_release);
  g_main_done.store(false, std::memory_order_release);
  g_session_stop_requested.store(false, std::memory_order_release);
  g_session_state.store(nullptr, std::memory_order_release);
  SetCurrentVMStateForExecution(nullptr);
  std::lock_guard<std::mutex> lock(payload->mu);
  // payload 可能仍被超时线程使用（极少数），交给进程生命周期管理。
  (void)payload;
  return ok;
}

void GuestRuntimeReset(VMState* state) {
  TlsResetWaiters();
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    for (VmThreadContext* c : g_all_ctxs) {
      if (c->exec_ctx != nullptr) {
        ReleaseExecutionContext(c);
        c->exec_ctx = nullptr;
      }
      c->completed.store(true, std::memory_order_release);
    }
    g_ctx_by_thread.clear();
    g_monitors.clear();
    g_all_ctxs.clear();
  }
  ResetExecutionContexts();
  if (state != nullptr) {
    state->frame_stack.clear();
    state->last_throw_backtrace.clear();
    state->ClearException();
    VClass* thread_class =
        state->linker != nullptr ? state->linker->FindClass("Ljava/lang/Thread;") : nullptr;
    if (thread_class != nullptr && thread_class->status == ClassStatus::kInitialized) {
      VMethod* reset = FindStaticDirectMethod(thread_class, "vmResetThreads", "V");
      if (reset != nullptr) {
        Value result{};
        if (!InvokeMethod(*state, reset, nullptr, 0, &result) &&
            state->HasPendingException()) {
          state->ClearException();
        }
      }
    }
  }
  g_main_ctx.store(nullptr, std::memory_order_release);
  if (state != nullptr) state->guest.main_thread = nullptr;
  g_in_guest_main.store(false, std::memory_order_release);
  g_main_done.store(false, std::memory_order_release);
  g_session_stop_requested.store(false, std::memory_order_release);
  g_session_state.store(nullptr, std::memory_order_release);
  dexvm::runtime::ResetDialogWindowsForState(state);
  dexvm::framework::ResetWindowManagerForState(state);
}

void GuestYieldPoint() { GuestSafepointPoll(); }

// ---- VmThread / VmMonitor / VmPark seams ----

bool VmTakeCurrentInterrupted() {
  VmThreadContext* current = CurrentCtx();
  if (current == nullptr) return false;
  std::lock_guard<std::mutex> lock(g_thread_mu);
  return current->interrupted.exchange(false, std::memory_order_acq_rel);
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
  VmThreadContext* ctx = EnsureCtx(state, thread);
  ctx->state = &state;
  ctx->daemon.store(n > 1 && args[1].i != 0, std::memory_order_release);
  Value result{};
  result.l = ctx->tid;
  return result;
}

Value VmThreadInitializeMain(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self; (void)n;
  *ok = true;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  // 若主线程上下文已由 MainThreadEntry 建立，则把 peer 绑上去，避免为
  // 同一 OS 主线程再创建一份未运行的占位 ctx。
  VmThreadContext* running_main = g_main_ctx.load(std::memory_order_acquire);
  if (running_main != nullptr) {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    running_main->thread = thread;
    running_main->state = &state;
    running_main->tid = 1;
    running_main->is_main = true;
    running_main->daemon.store(false, std::memory_order_release);
    g_ctx_by_thread[thread] = running_main;
  } else {
    VmThreadContext* ctx = EnsureCtx(state, thread);
    ctx->state = &state;
    ctx->tid = 1;
    ctx->is_main = true;
    ctx->daemon.store(false, std::memory_order_release);
  }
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
  (void)state; (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  VmThreadContext* ctx = CtxOfThread(thread);
  bool clear = n > 1 && args[1].i != 0;
  Value result{};
  if (ctx != nullptr) {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    result.i = ctx->interrupted.load(std::memory_order_acquire) ? 1 : 0;
    if (clear) ctx->interrupted.store(false, std::memory_order_release);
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
  VmThreadContext* ctx = EnsureCtx(state, thread);
  ctx->daemon.store(args[1].i != 0, std::memory_order_release);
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
  (void)state; (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  VmThreadContext* ctx = CtxOfThread(thread);
  int32_t state_value = 1;
  if (ctx == nullptr) {
    state_value = n > 1 && args[1].i != 0 ? 5 : 0;
  } else if (!ctx->started.load()) {
    state_value = 0;
  } else if (ctx->completed.load()) {
    state_value = 5;
  } else {
    int ws = ctx->wait_state.load();
    if (ws == 1) state_value = 2;
    else if (ws == 2) state_value = 3;
    else if (ws == 3) state_value = 4;
  }
  Value result{};
  result.i = state_value;
  *ok = true;
  return result;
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
  (void)state; (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  VmThreadContext* ctx = CtxOfThread(thread);
  if (thread != nullptr && ctx != nullptr && !ctx->is_main) {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    auto it = g_ctx_by_thread.find(thread);
    if (it != g_ctx_by_thread.end() && it->second == ctx) g_ctx_by_thread.erase(it);
    // ctx 仍保留在 g_all_ctxs 供清理，线程自身可能仍在收尾。
    (void)ctx;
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