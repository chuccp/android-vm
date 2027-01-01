// OS 线程模型下的 guest 线程运行时：一个 Java Thread = 一个宿主 OS 线程。
//
// 公开 Thread/ThreadGroup/UEH/LockSupport/ThreadLocal 由 runtime-lib Java
// 持有；本文件只实现 VmThread/VmMonitor/VmPark 及解释器 monitor/阻塞原语、
// 线程生命周期、GC 安全点与栈根枚举。旧协程调度器（coroutine/）已删除：
// 不再有 fiber/carrier/GuestTask 概念。
#include "core/event_loop.h"
#include "core/builtins.h"
#include "runtime_lib/diag_log.h"
#include <sys/syscall.h>
#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdarg>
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
#include <ucontext.h>
#include <dirent.h>
#include <unistd.h>

extern "C" __attribute__((weak)) uint64_t NestVmNativeCancelEpoch();
#include <set>
#include <string>
#include <thread>
#include <time.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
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
extern "C" void NestVmEnsureThreadSignalStack();
// nativevm 提供：唤醒阻塞在原生 futex/cond/rwlock/barrier 的 guest 线程
// （取消路径必须叫它，否则收尾会永远等在 condition_variable 上）。
extern "C" __attribute__((weak)) void NestVmGuestExecutionCancelNotify();
extern "C" __attribute__((weak)) void NestVmNativeSessionCancelForState(void* state);

// GC 全局串行锁（core/gc.cc，nestvm::gc 内定义）：维护型 STW 与
// CollectGarbage 共用，保证两套 STW 不会交叉解除对方的 safepoint 屏障。
namespace nestvm::gc {
std::mutex& GcSerialMutex();
}  // namespace nestvm::gc

// 宿主切换面板的运行统计（app_process_manager.cc）：guest OS 线程出生/退出
// 时登记到所属 AppProcess，按线程 CPU 时间累计。
namespace nestvm::session {
void NoteGuestThreadStarted(void* vm_state);
void NoteGuestThreadExited(void* vm_state);
}  // namespace nestvm::session

#include "core/exception.h"
#include "core/execution_context.h"
#include "core/gc.h"
#include "hostbridge/host_vm.h"
#include "core/thread_runtime.h"

#include "core/class_linker.h"
#include "core/session_data.h"
#include "core/session_hooks.h"
#include "core/scope_state.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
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
#include "core/sqlite_worker.h"

namespace nestvm::runtime {
struct VMState;
void ResetFieldUpdaterSessionCache();
void ResetFailedClinitTable();
void ResetProxySessionCaches();
}  // namespace nestvm::runtime
#endif

namespace nestvm::runtime {
using namespace object_access;

struct VmThreadContext {
  VMState* state = nullptr;
  uint64_t session_generation = 0;
  VObject* thread = nullptr;  // Java Thread peer
  int64_t tid = 0;
  bool is_main = false;
  std::thread::id host_id{};
  std::mutex mu;  // 本线程等待锁（配合 g_thread_mu 使用）
  std::condition_variable cv;
  // 正在 Thread.join 等待本线程结束的上下文（g_thread_mu）。任意线程结束时
  // 只定向唤醒它的 join 者，不再广播全部上下文。
  std::vector<VmThreadContext*> joiners;
  ExecutionContext* exec_ctx = nullptr;
  std::atomic<bool> started{false};
  std::atomic<bool> completed{false};
  // OS 线程入口函数真正离开执行环境（宿主栈退出）后置位；会话收尾等待它。
  std::atomic<bool> host_exited{false};
  std::atomic<bool> daemon{false};
  // Java Thread.setPriority 映射的 nice（0 表示未显式设置，保持缺省继承值）。
  std::atomic<int> java_priority{0};
  // 宿主原生/桥接线程按需挂接（而非 JavaThreadEntry 载体）：生命周期跟随宿主
  // 线程，不适用 host_exited 收尾等待；用 in_guest 判断是否仍停留在 Java 栈内。
  std::atomic<bool> native_attached{false};
  std::atomic<bool> in_guest{false};
  std::atomic<bool> interrupted{false};
  std::atomic<bool> park_permit{false};
  std::atomic<int> wait_state{0};
  std::atomic<bool> wait_notified{false};
  // 是否进入过 Java monitor 表（owner/waiter）。线程结束时只有置位才需要
  // 全表清理 g_monitors；绝大多数纯计算/1-vCPU 池线程从未碰过 monitor，
  // 避免每次线程退出都 O(monitors) 扫描并阻塞 g_thread_mu。
  std::atomic<bool> used_monitors{false};
  // 线程启动时的 native 取消代次；会话取消后线程因取消失败产生的
  // "call failed without exception" 不应再走 app UncaughtExceptionHandler。
  uint64_t start_cancel_epoch = 0;
  // 本线程参与过的 monitor 键（g_thread_mu 保护）。线程退出只清理这些键，
  // 不再全表扫描 g_monitors（monitor 表按对象只增不减，线程池频繁创建销毁
  // 时全表扫描会叠加成 O(threads × monitors) 热点）。
  std::vector<ObjHeader*> monitor_keys;
  // 宿主 OS tid：GC STW 超时诊断要能直接对应到 debuggerd 线程栈里的那个线程。
  std::atomic<int> host_tid{0};
  // 原生上下文（GuestThread/JNIEnv）生命周期 token
  void* native_token = nullptr;
  // Java 线程名缓存：native runtime 激活晚于线程入口时，首次 JNI 调用前按需
  // 挂接 GuestThread 需要使用与线程入口一致的名字。
  std::string java_name;
  // OS 栈边界（GC 保守扫描 / 栈护栏）
  std::atomic<uintptr_t> stack_low{0};
  std::atomic<uintptr_t> stack_high{0};
  // 活跃栈顶（低地址侧）：线程在安全点/阻塞前记录当前 SP；
  // GC 只扫 [stack_scan_low, stack_high)，不再扫整条 4MB 空栈。
  std::atomic<uintptr_t> stack_scan_low{0};
};

// 每 VMState 一份的线程运行时态（多会话常驻时各 AppProcess 独立）。
struct SessionThreadState {
  std::atomic<bool> in_guest_main{false};
  std::atomic<bool> main_done{false};
  std::atomic<VmThreadContext*> main_ctx{nullptr};
  // 主线程（guest 进程 UI 线程）宿主 tid 与请求的 nice。前台会话缺省按 AOSP
  // THREAD_PRIORITY_DISPLAY（-4）运行，与宿主 UI 线程同权，避免被同进程网络/
  // 解码/A64 原生线程挤掉帧预算；guest 通过 Process.setThreadPriority 显式设置
  // 的逻辑值按请求值生效，后台切走时回落 nice 0。
  std::atomic<int> main_host_tid{0};
  std::atomic<int> main_logical_nice{0};
  std::atomic<bool> main_logical_nice_valid{false};
  std::string run_error;  // g_thread_mu
};


namespace main_prio_detail {
void ApplySessionMainNiceLocked(SessionThreadState& session, void* state);
}
void GuestEventLoopWakeForState(VMState* state);
int GuestEventLoopWaitMsForState(VMState* state, int timeout_ms);

// GC STW 屏障（跨 TU 供解释器热路径内联查询，见 interpreter.h extern）。
std::atomic<bool> g_stw_requested{false};
// 当前处于 session_suspended 的会话数：为 0 时安全点轮询快路径无需触碰
// 线程 TLS 查当前 ExecutionContext，native JIT 块边界可直接返回。
std::atomic<int> g_suspended_session_count{0};

namespace {

// ---- 全局线程注册表 ----
// 锁纪律：
//   1. g_thread_mu 保护线程/monitor 状态；持锁期间不做 VM 分配、不调用
//      InvokeMethod/ThrowNew（可能触发 GC）。需要抛异常的路径先在锁内记下
//      结果，放锁后再抛。
//   2. 谓词在 g_thread_mu 内执行，只读本表字段。
// 绝大多数对象 monitor 从未发生等待；原两个 std::vector(48B/条) 让 1.9 万条
// monitor 表常驻 ~1.9MB。空队列只存一个指针，首次有 waiter 才分配 vector，
// 队列为空立即释放，省 ~0.9MB 且不改变等待/唤醒语义。
struct WaitQueue {
  std::vector<VmThreadContext*>* q = nullptr;
  WaitQueue() = default;
  ~WaitQueue() { delete q; }
  WaitQueue(const WaitQueue&) = delete;
  WaitQueue& operator=(const WaitQueue&) = delete;
  bool empty() const { return q == nullptr || q->empty(); }
  void push_back(VmThreadContext* ctx) {
    if (q == nullptr) q = new std::vector<VmThreadContext*>();
    q->push_back(ctx);
  }
  VmThreadContext* front() const { return q->front(); }
  void pop_front() {
    if (q == nullptr || q->empty()) return;
    q->erase(q->begin());
    if (q->empty()) { delete q; q = nullptr; }
  }
  void remove(VmThreadContext* ctx) {
    if (q == nullptr) return;
    q->erase(std::remove(q->begin(), q->end(), ctx), q->end());
    if (q->empty()) { delete q; q = nullptr; }
  }
  void clear() { delete q; q = nullptr; }
  void TakeAll(std::vector<VmThreadContext*>& out) {
    if (q == nullptr) return;
    out.swap(*q);
    delete q;
    q = nullptr;
  }
};

struct MonitorRec {
  VMState* session = nullptr;
  VClass* klass = nullptr;
  VmThreadContext* owner = nullptr;
  uint32_t count = 0;
  WaitQueue entry_waiters;
  WaitQueue wait_waiters;
};



std::mutex g_thread_mu;
// 收敛到 GuestHotTls 单一 TLS 结构：本文件内沿用旧名（宏展开为热结构字段），
// 热路径一次解析后可直接读多个字段。
#define g_current_ctx \
  (reinterpret_cast<VmThreadContext*>(nestvm::runtime::g_guest_hot_tls.current_ctx))
inline void SetRawCurrentCtx(VmThreadContext* ctx) {
  nestvm::runtime::g_guest_hot_tls.current_ctx = ctx;
}

void SetCurrentCtx(VmThreadContext* ctx) {
  SetRawCurrentCtx(ctx);
  scope::SetGuestThreadVMState(ctx != nullptr ? ctx->state : nullptr);
}

SessionThreadState* SessionOf(VMState* state) {
  if (state == nullptr || state->session_thread_state == nullptr) return nullptr;
  return static_cast<SessionThreadState*>(state->session_thread_state);
}

SessionThreadState* CurrentSessionOf() { return SessionOf(scope::CurrentVMState()); }

std::mutex g_suspend_mu;
std::condition_variable g_suspend_cv;
// 仅记录通过 lazy 挂接（原生回调线程首次进入 Java）建立的上下文，
// 原生 guest pthread carrier 退出时按它解除挂接，避免留下已退出线程的栈范围。
#define g_lazy_attach_ctx (nestvm::runtime::g_guest_hot_tls.lazy_attach_ctx)

std::atomic<uint64_t> g_generation_counter{0};
std::atomic<bool> g_legacy_stop_requested{false};
std::string g_legacy_run_error;  // g_thread_mu
std::unordered_map<VObject*, VmThreadContext*> g_ctx_by_thread;  // g_thread_mu
std::unordered_map<ObjHeader*, MonitorRec> g_monitors;   // g_thread_mu
std::vector<VmThreadContext*> g_all_ctxs;                        // g_thread_mu
int64_t g_tid_counter = 1;  // 1 = 主线程（g_thread_mu）
std::atomic<long long> g_guest_run_budget_ms{60000};

std::atomic<const VmThreadLifecycleHooks*> g_lifecycle_hooks{nullptr};
std::atomic<GuestSessionSuspendHook> g_session_suspend_hook{nullptr};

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
  if (state != nullptr) {
    return state->execution_cancel_requested.load(std::memory_order_acquire) ||
           state->session_stop_requested.load(std::memory_order_acquire);
  }
  return g_legacy_stop_requested.load(std::memory_order_acquire);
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
  ctx->stack_scan_low.store(low, std::memory_order_release);
  if (ctx->exec_ctx != nullptr) {
    ctx->exec_ctx->stack_low = low;
    ctx->exec_ctx->stack_high = high;
  }
}

__attribute__((noinline)) __attribute__((noinline)) void RecordCurrentGuestStackTopForEc(ExecutionContext* ec) {
  if (ec == nullptr) return;
  VmThreadContext* me = static_cast<VmThreadContext*>(ec->owner);
  if (me == nullptr) return;
  volatile char anchor = 0;
  uintptr_t sp = (reinterpret_cast<uintptr_t>(&anchor) + 7u) & ~static_cast<uintptr_t>(7u);
  uintptr_t lo = ec->stack_low != 0 ? ec->stack_low : me->stack_low.load(std::memory_order_acquire);
  uintptr_t hi = ec->stack_high != 0 ? ec->stack_high : me->stack_high.load(std::memory_order_acquire);
  if (hi > lo && sp > lo && sp < hi) {
    me->stack_scan_low.store(sp, std::memory_order_release);
  }
}

void RecordCurrentGuestStackTopForGcImpl() {
  VmThreadContext* me = g_current_ctx;
  if (me == nullptr) return;
  volatile char anchor = 0;
  uintptr_t sp = (reinterpret_cast<uintptr_t>(&anchor) + 7u) & ~static_cast<uintptr_t>(7u);
  uintptr_t lo = me->stack_low.load(std::memory_order_acquire);
  uintptr_t hi = me->stack_high.load(std::memory_order_acquire);
  if (hi > lo && sp > lo && sp < hi) {
    me->stack_scan_low.store(sp, std::memory_order_release);
  }
}

void NotifyCv(VmThreadContext* ctx) {
  if (ctx != nullptr) ctx->cv.notify_all();
}

void NotifyAllCtxsLocked() {
  for (VmThreadContext* c : g_all_ctxs) c->cv.notify_all();
}


namespace {
// 线程连续空闲等待（>2s）时归还其持有的 JIT 块租约与每线程缓存。
// 首帧/交互路径上的短等待不会触发，避免 UI 线程每帧丢弃热块；
// 线程池 worker / 后台线程长期 park 时退出 JIT 工作集，空闲几十个线程
// 不再钉住全局 JIT 代码预算（memfd 物理页通过 punch-hole 立即释放）。
void ReleaseIdleJitLeases(VMState* st) {
  if (auto hook = g_session_suspend_hook.load(std::memory_order_acquire);
      hook != nullptr) {
    hook(st);
  }
}
}  // namespace

// 在 g_thread_mu + ctx->mu 保护下等待：谓词成立、超时、取消或 session stop。
// 返回值：1 = 谓词成立；0 = 超时；-1 = 取消/stop。
using PredFn = bool (*)(void*);
int WaitCtxLocked(std::unique_lock<std::mutex>& ulock, VmThreadContext* me,
                  long long deadline_ms, bool (*pred)(void*), void* arg,
                  bool allow_cancel = true) {
  auto* use_ctx = me != nullptr ? me : g_current_ctx;
  (void)use_ctx;
  std::unique_lock<std::mutex> own;
  std::mutex* wait_mu = &g_thread_mu;
  (void)wait_mu;
  // 调用方已持有 g_thread_mu；用 me->mu 作为条件变量锁不合适，直接在该锁上
  // 等待。所有状态变更都在 g_thread_mu 下，并用 cv.notify_all 唤醒。
  VMState* st = me != nullptr ? me->state : nullptr;
  if (me != nullptr && me->exec_ctx != nullptr) {
    RecordCurrentGuestStackTopForGcImpl();
    SaveGcRegisters(me->exec_ctx);
    me->exec_ctx->blocked_at_safepoint.store(true, std::memory_order_release);
  }
  auto cleanup = [&] {
    if (me != nullptr && me->exec_ctx != nullptr) {
      me->exec_ctx->blocked_at_safepoint.store(false, std::memory_order_release);
      ClearGcRegisters(me->exec_ctx);
    }
  };
  auto timed = deadline_ms >= 0;
  auto tp = timed ? std::chrono::steady_clock::time_point(
                        std::chrono::milliseconds(deadline_ms))
                  : std::chrono::steady_clock::time_point::max();
  bool idle_jit_released = false;
  const auto idle_deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
  for (;;) {
    if (st != nullptr && st->session_suspended.load(std::memory_order_acquire)) {
      // 后台挂起：不能持 g_thread_mu 睡觉（挂起方/前台需要该锁）。
      ulock.unlock();
      GuestSessionMaybeSuspend(*st);
      ulock.lock();
      continue;
    }
    if (allow_cancel && GuestCancelledFor(st)) {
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
    // 事件驱动等待：所有影响等待谓词的状态变更（interrupt/notify/unpark/
    // monitor 授予/join 目标结束/suspend/stop/cancel）都在 g_thread_mu 下或
    // 其后显式 notify 本上下文 cv，不需要分片轮询（轮询会让数百个阻塞线程
    // 每 20ms 齐醒一次抢占 g_thread_mu，带来明显的调度与唤醒开销）。
    if (me != nullptr) {
      if (!idle_jit_released) {
        me->cv.wait_until(ulock, std::min(tp, idle_deadline));
        if (std::chrono::steady_clock::now() >= idle_deadline) {
          idle_jit_released = true;
          ulock.unlock();
          ReleaseIdleJitLeases(st);
          ulock.lock();
        }
      } else if (timed) {
        me->cv.wait_until(ulock, tp);
      } else {
        me->cv.wait(ulock);
      }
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
  if (state.guest.looper.main_thread == nullptr) {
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
    state.guest.looper.main_thread = static_cast<VObject*>(result.ref);
  }
  return state.guest.looper.main_thread;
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
  if (rec.klass != obj->klass || rec.session == nullptr) {
    rec.owner = nullptr;
    rec.count = 0;
    rec.entry_waiters.clear();
    rec.wait_waiters.clear();
    rec.klass = obj->klass;
    rec.session = scope::CurrentVMState();
  }
  return rec;
}

VmThreadContext* GrantEntryWaiterLocked(MonitorRec& rec) {
  while (!rec.entry_waiters.empty()) {
    VmThreadContext* w = rec.entry_waiters.front();
    rec.entry_waiters.pop_front();
    if (w == nullptr || w->completed.load()) continue;
    rec.owner = w;
    rec.count = 1;
    return w;
  }
  return nullptr;
}

void TrackMonitorKeyLocked(VmThreadContext* ctx, ObjHeader* obj) {
  if (ctx == nullptr || obj == nullptr) return;
  auto& keys = ctx->monitor_keys;
  if (std::find(keys.begin(), keys.end(), obj) == keys.end()) {
    keys.push_back(obj);
  }
}

void ClearMonitorForThreadLocked(VmThreadContext* ctx) {
  for (ObjHeader* obj : ctx->monitor_keys) {
    auto it = g_monitors.find(obj);
    if (it == g_monitors.end()) continue;
    MonitorRec& rec = it->second;
    rec.entry_waiters.remove(ctx);
    rec.wait_waiters.remove(ctx);
    if (rec.owner == ctx) {
      rec.owner = nullptr;
      rec.count = 0;
      VmThreadContext* granted = GrantEntryWaiterLocked(rec);
      if (granted != nullptr) granted->cv.notify_all();
    }
  }
  ctx->monitor_keys.clear();
}

// 线程入口/主入口完成后的收尾（g_thread_mu 内调用后唤醒锁外做）。
void FinishThreadCommon(VmThreadContext* ctx, bool notify_main) {
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctx->completed.store(true, std::memory_order_release);
    ctx->interrupted.store(false, std::memory_order_release);
    if (ctx->used_monitors.load(std::memory_order_relaxed)) {
      ClearMonitorForThreadLocked(ctx);
    }
    for (VmThreadContext* joiner : ctx->joiners) {
      if (joiner != nullptr) joiner->cv.notify_all();
    }
    ctx->joiners.clear();
  }
  ctx->cv.notify_all();
  if (notify_main) {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    g_main_wait_cv.notify_all();
  }
}

void ReportUncaught(VMState& state, VmThreadContext* ctx, ObjHeader* ex) {
  if (GuestCancelledFor(&state) ||
      (ctx != nullptr && NestVmNativeCancelEpoch != nullptr &&
       NestVmNativeCancelEpoch() != ctx->start_cancel_epoch)) {
    // 会话切换/关闭触发的全局取消：线程被强制中断产生的 InternalError /
    // IllegalMonitorStateException 属于收尾噪声，绝不能交给应用的
    // UncaughtExceptionHandler（高德会据此写崩溃转储并 System.exit）。
    return;
  }
#if defined(__ANDROID__)
  {
    // 未捕获异常诊断：在交给 app 默认 UncaughtExceptionHandler 之前先如实
    // 打印异常类型/消息/抛出点，避免 handler 吞掉后无线索。
    std::string d = ex != nullptr && ex->klass != nullptr ? ex->klass->descriptor
                                                           : "Ljava/lang/Throwable;";
    std::string m;
    if (ex != nullptr) {
      VMethod mp;
      mp.name = "getMessage";
      mp.param_types = {};
      mp.return_type = "Ljava/lang/String;";
      VMethod* gm = ex->klass != nullptr ? ex->klass->FindInterfaceImpl(&mp) : nullptr;
      if (gm != nullptr) {
        Value self{};
        self.ref = ex;
        Value rv{};
        if (InvokeMethod(state, gm, &self, 1, &rv) && rv.ref != nullptr) {
          m = static_cast<VString*>(rv.ref)->ToModifiedUtf8();
        } else if (state.HasPendingException()) {
          state.ClearException();
        }
      }
    }
    std::string tn;
    if (ctx != nullptr && ctx->thread != nullptr && ctx->thread->klass != nullptr) {
      VMethod np;
      np.name = "getName";
      np.param_types = {};
      np.return_type = "Ljava/lang/String;";
      VMethod* gn = ctx->thread->klass->FindInterfaceImpl(&np);
      if (gn != nullptr) {
        Value self{};
        self.ref = reinterpret_cast<ObjHeader*>(ctx->thread);
        Value rv{};
        if (InvokeMethod(state, gn, &self, 1, &rv) && rv.ref != nullptr) {
          tn = static_cast<VString*>(rv.ref)->ToModifiedUtf8();
        } else if (state.HasPendingException()) {
          state.ClearException();
        }
      }
    }
    __android_log_print(ANDROID_LOG_ERROR, "NestVmUncaught", "thread=%s ex=%s msg=%s",
                        tn.c_str(), d.c_str(), m.c_str());
    for (const std::string& frame : state.last_throw_backtrace) {
      __android_log_print(ANDROID_LOG_ERROR, "NestVmUncaught", "  at %s", frame.c_str());
    }
  }
#endif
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

int ThreadPeerPriority(VMState& state, VObject* peer) {
  if (peer == nullptr || peer->klass == nullptr) return 5;
  VMethod probe;
  probe.name = "getPriority";
  probe.param_types = {};
  probe.return_type = "I";
  VMethod* get_priority = peer->klass->FindInterfaceImpl(&probe);
  if (get_priority == nullptr) return 5;
  Value self{};
  self.ref = reinterpret_cast<ObjHeader*>(peer);
  Value rv{};
  if (InvokeMethod(state, get_priority, &self, 1, &rv)) {
    int prio = rv.i;
    if (prio < 1) prio = 1;
    if (prio > 10) prio = 10;
    return prio;
  }
  if (state.HasPendingException()) state.ClearException();
  return 5;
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


void ThreadStartupTrace(const char* stage, VmThreadContext* ctx) {
#if defined(__ANDROID__)
  char enabled[PROP_VALUE_MAX] = {0};
  if (__system_property_get("debug.nestvm.threadtrace", enabled) <= 0 || enabled[0] != '1') {
    return;
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadTrace",
                      "stage=%s tid=%lld host_tid=%d ctx=%p",
                      stage, ctx != nullptr ? static_cast<long long>(ctx->tid) : -1LL,
                      (int)::gettid(), ctx);
#else
  (void)stage; (void)ctx;
#endif
}

void EnterThreadEnv(VmThreadContext* ctx) {
  if (ctx == nullptr) return;
  ThreadStartupTrace("enter_env_begin", ctx);
  ctx->session_generation = CurrentGuestSessionGeneration();
  ctx->exec_ctx = AcquireExecutionContext(ctx);
  ThreadStartupTrace("enter_env_after_exec_ctx", ctx);
  ctx->exec_ctx->host_tid.store(static_cast<int>(::gettid()), std::memory_order_relaxed);
  ctx->exec_ctx->state = ctx->state;
  ctx->exec_ctx->is_main_guest_context = ctx->is_main;
  ctx->exec_ctx->session_generation = ctx->session_generation;
  InstallExecutionContext(ctx->exec_ctx);
  SetCurrentCtx(ctx);
  RecordStackBounds(ctx);
  const VmThreadLifecycleHooks* hooks =
      g_lifecycle_hooks.load(std::memory_order_acquire);
  bool ok = true;
  if (hooks != nullptr && hooks->enter != nullptr) {
    // 递归进入 guest 线程（嵌套 RunGuestMain）不重复建立。
    if (ctx->native_token == nullptr) {
      ThreadStartupTrace("enter_env_before_peer_name", ctx);
      std::string name = ctx->state != nullptr ? ThreadPeerName(*ctx->state, ctx->thread)
                                               : std::string("Thread");
      ctx->java_name = name;
      ThreadStartupTrace("enter_env_before_hook_enter", ctx);
      ctx->native_token = hooks->enter(
          static_cast<uint32_t>(ctx->tid),
          reinterpret_cast<uint64_t>(ctx->thread), name.c_str(), ctx->is_main,
          ctx->state, &ok);
      (void)ok;
      ThreadStartupTrace("enter_env_after_hook_enter", ctx);
    }
  }
  ThreadStartupTrace("enter_env_done", ctx);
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
  SetCurrentCtx(nullptr);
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
  NestVmEnsureThreadSignalStack();
#if defined(__ANDROID__)
  // 只在异常时打：线程一出生就屏蔽了崩溃信号，说明掩码是从创建者继承来的。
  if (crash_blocked) {
    __android_log_print(ANDROID_LOG_WARN, "NestVmSigMask",
                        "thread born with crash signals blocked host_tid=%d",
                        static_cast<int>(::gettid()));
  }
#endif
}

// Java 线程 OS 入口
struct ThreadStartPayload {
  VmThreadContext* ctx = nullptr;
};

int ThreadNiceFloor() {
  static std::atomic<int> cached{-2};
  int v = cached.load(std::memory_order_acquire);
  if (v == -2) {
    v = -1;
#if defined(__ANDROID__)
    char buf[32] = {};
    if (__system_property_get("debug.nestvm.threadfloor", buf) > 0) {
      v = atoi(buf);
      if (v < -20 || v > 19) v = -1;
    }
#endif
    cached.store(v, std::memory_order_release);
  }
  return v;
}

int JavaPriorityToNice(int java_priority) {
  // AOSP java_prio_to_nice（libcore/ART）：1..10 -> 19,16,13,10,0,-2,-4,-5,-6,-8。
  // 默认 NORM_PRIORITY=5 必须映射到 nice 0，否则后台池/网络/解码线程会被压到 7
  // 而在单核上与系统线程竞争失配。
  static const int kNiceValues[10] = {19, 16, 13, 10, 0, -2, -4, -5, -6, -8};
  if (java_priority < 1) java_priority = 1;
  if (java_priority > 10) java_priority = 10;
  int nice = kNiceValues[java_priority - 1];
  const int floor_nice = ThreadNiceFloor();
  if (floor_nice >= 0 && nice < floor_nice) nice = floor_nice;
  return nice;
}

std::string ShortHostThreadName(const std::string& name) {
  std::string out;
  for (size_t i = 0; i < name.size();) {
    const unsigned char ch = static_cast<unsigned char>(name[i]);
    size_t len = 1;
    if (ch < 0x80) {
      len = 1;
    } else if ((ch & 0xE0) == 0xC0) {
      len = 2;
    } else if ((ch & 0xF0) == 0xE0) {
      len = 3;
    } else if ((ch & 0xF8) == 0xF0) {
      len = 4;
    }
    if (i + len > name.size() || out.size() + len > 15) break;
    out.append(name, i, len);
    i += len;
  }
  return out;
}

void* JavaThreadEntry(void* raw) {
  PrepareCrashSignalDelivery();
  ThreadStartPayload* p = static_cast<ThreadStartPayload*>(raw);
  VmThreadContext* ctx = p->ctx;
  ThreadStartupTrace("java_entry_prepare_done", ctx);
  ctx->host_tid.store(static_cast<int>(::gettid()), std::memory_order_release);
  const int java_priority = ctx->java_priority.load(std::memory_order_acquire);
  if (java_priority > 0) {
    ::setpriority(PRIO_PROCESS, 0, JavaPriorityToNice(java_priority));
  }
  delete p;
  VMState& state = *ctx->state;
  ctx->start_cancel_epoch =
      NestVmNativeCancelEpoch != nullptr ? NestVmNativeCancelEpoch() : 0;
  nestvm::session::NoteGuestThreadStarted(&state);
  ThreadStartupTrace("java_entry_before_enter_env", ctx);
  EnterThreadEnv(ctx);
  ThreadStartupTrace("java_entry_after_enter_env", ctx);
#if defined(__ANDROID__)
  if (!ctx->java_name.empty()) {
    const std::string short_name = ShortHostThreadName(ctx->java_name);
    if (!short_name.empty()) {
      ::pthread_setname_np(::pthread_self(), short_name.c_str());
    }
  }
#endif
  VMethod probe;
  probe.name = "run";
  probe.param_types = {};
  probe.return_type = "V";
  ThreadStartupTrace("java_entry_before_find_run", ctx);
  VMethod* run_m =
      ctx->thread->klass != nullptr ? ctx->thread->klass->FindInterfaceImpl(&probe) : nullptr;
  ThreadStartupTrace("java_entry_after_find_run", ctx);
  Value selfv{};
  selfv.ref = reinterpret_cast<ObjHeader*>(ctx->thread);
  Value rv{};
  bool ok = run_m != nullptr && InvokeMethod(state, run_m, &selfv, 1, &rv);
  ThreadStartupTrace(ok ? "java_entry_after_run_ok" : "java_entry_after_run_fail", ctx);
  if (!ok && state.HasPendingException()) {
    ObjHeader* ex = state.pending_exception;
    state.ClearException();
    const bool thread_death = ex != nullptr && ex->klass != nullptr &&
                              ex->klass->descriptor == "Ljava/lang/ThreadDeath;";
    if (!thread_death) ReportUncaught(state, ctx, ex);
  } else if (ok) {
    state.ClearException();
  }
  DispatchThreadTerminated(state, ctx);
  FinishThreadCommon(ctx, true);
  LeaveThreadEnv(ctx);
  ctx->host_exited.store(true, std::memory_order_release);
  nestvm::session::NoteGuestThreadExited(&state);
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
  nestvm::session::NoteGuestThreadStarted(&state);
  VmThreadContext* ctx = new VmThreadContext();
  ctx->state = &state;
  ctx->tid = 1;
  ctx->is_main = true;
  ctx->started.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    g_all_ctxs.push_back(ctx);
    if (state.guest.looper.main_thread != nullptr && ctx->thread == nullptr) {
      // main peer 可能已由宿主预先创建（如初始化期）；若有则绑定。
      ctx->thread = state.guest.looper.main_thread;
      g_ctx_by_thread[ctx->thread] = ctx;
    }
  }
  SessionThreadState* session = SessionOf(&state);
  if (session != nullptr) {
    session->main_ctx.store(ctx, std::memory_order_release);
    session->main_host_tid.store(static_cast<int>(::gettid()),
                                 std::memory_order_release);
  }
  EnterThreadEnv(ctx);
  if (session != nullptr) {
    ctx->host_tid.store(static_cast<int>(::gettid()), std::memory_order_release);
    main_prio_detail::ApplySessionMainNiceLocked(*session, &state);
  }

  bool fn_ok = false;
  // 主线程在整个 guest 会话期间保持 active（interpreter_depth>=1）：LifecycleDriver
  // 等宿主 C++ 阶段会持有新构造的 VClass/VObject 等 C++ 局部引用；若 depth=0，
  // GC STW 不会等待主线程，这些只存在 C++ 栈/寄存器里的对象会被并发回收或复用。
  // 主线程只在安全点（方法入口/阶段边界/Looper 等待）响应 STW。
  GuestThreadEnterInterpreter(ctx->exec_ctx);
  if (payload->fn != nullptr) {
    fn_ok = payload->fn(state, payload->arg);
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "main_fn_return host_tid=%d ok=%d", (int)::gettid(),
                      (int)fn_ok);
  GuestThreadLeaveInterpreter(ctx->exec_ctx);
  state.ClearException();
  if (session != nullptr) session->main_done.store(true, std::memory_order_release);

  // 主入口返回后等待非 daemon 线程结束（除非设备考调用 RequestGuestSessionStop
  // 或外部取消/预算超时）。daemon 线程不阻止退出。只等待本会话线程。
  if (!state.session_stop_requested.load(std::memory_order_acquire) &&
      !state.execution_cancel_requested.load(std::memory_order_acquire)) {
    std::unique_lock<std::mutex> lock(g_thread_mu);
    for (;;) {
      if (state.session_stop_requested.load(std::memory_order_acquire) ||
          state.execution_cancel_requested.load(std::memory_order_acquire)) {
        break;
      }
      bool any_live = false;
      for (VmThreadContext* c : g_all_ctxs) {
        if (c == ctx || c->state != &state) continue;
        if (c->started.load() && !c->completed.load() && !c->daemon.load()) {
          any_live = true;
          break;
        }
      }
      if (!any_live) break;
      // 线程结束（FinishThreadCommon/入口收尾）会 notify g_main_wait_cv；
      // 保留较长的兜底超时以覆盖不带锁通知的 host_exited 竞态。
      g_main_wait_cv.wait_for(lock, std::chrono::milliseconds(200));
    }
  }
  if (state.session_stop_requested.load(std::memory_order_acquire) ||
      state.execution_cancel_requested.load(std::memory_order_acquire)) {
    // 收卷/取消：残留线程在解释器与阻塞原语中观察到取消后自行退出。
    state.execution_cancel_requested.store(true, std::memory_order_release);
    ::nestvm::runtime::MarkGuestExecutionCancelPending();
    if (NestVmGuestExecutionCancelNotify != nullptr) {
      NestVmGuestExecutionCancelNotify();
    }
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      for (VmThreadContext* c : g_all_ctxs) {
        if (c->state == &state) c->cv.notify_all();
      }
    }
  }

  DispatchThreadTerminated(state, ctx);
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "main_term_dispatched host_tid=%d", (int)::gettid());
  FinishThreadCommon(ctx, false);
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "main_thread_finished host_tid=%d", (int)::gettid());
  LeaveThreadEnv(ctx);
  ctx->host_exited.store(true, std::memory_order_release);
  nestvm::session::NoteGuestThreadExited(&state);

  {
    std::lock_guard<std::mutex> lock(payload->mu);
    payload->ok = fn_ok;
    payload->done = true;
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "main_entry_done host_tid=%d", (int)::gettid());
  payload->cv.notify_all();
  return nullptr;
}

// ---- GC 栈区提供者：枚举全部其他存活 guest OS 线程的栈 ----
void VmStackProvider(void* /*ctx*/, void (*add)(void*, size_t, void*), void* arg) {
  std::vector<std::pair<uintptr_t, uintptr_t>> ranges;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    VmThreadContext* self = g_current_ctx;
    VMState* gc_state = scope::CurrentVMState();
    for (VmThreadContext* c : g_all_ctxs) {
      if (c == self || c->completed.load()) continue;
      if (gc_state != nullptr && c->state != gc_state) continue;
      uintptr_t lo = c->stack_low.load(std::memory_order_acquire);
      uintptr_t hi = c->stack_high.load(std::memory_order_acquire);
      if (lo == 0 || hi <= lo) continue;
      ExecutionContext* ec = c->exec_ctx;
      if (ec == nullptr) continue;
      const bool stopped =
          ec->blocked_at_safepoint.load(std::memory_order_acquire) ||
          ec->at_gc_safepoint.load(std::memory_order_acquire);
      const int depth = ec->interpreter_depth.load(std::memory_order_acquire);
      // 只扫描已停在安全点/阻塞点的线程，或仍在 guest 解释器栈内的线程。
      // depth<=0 且未停下的懒挂接宿主线程可能随时退出并 munmap 自己的
      // pthread 栈（实证：GC 快照 VMA 后扫描到已卸载栈页 SIGSEGV_MAPERR）；
      // 它们只通过 JNI 句柄/外部根表持有 guest 引用，不需要扫描原生 C++ 栈。
      if (!stopped && depth <= 0) continue;
      if (stopped) {
        const uintptr_t scan = c->stack_scan_low.load(std::memory_order_acquire);
        if (scan > lo && scan < hi) lo = scan;
      }
      ranges.emplace_back(lo, hi);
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
      VMState* gc_state = scope::CurrentVMState();
      for (VmThreadContext* c : g_all_ctxs) {
        if (c == self || c->completed.load()) continue;
        if (gc_state != nullptr && c->state != gc_state) continue;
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
        if (c->exec_ctx != nullptr && !c->exec_ctx->frame_stack.empty()) {
          const Frame* f = c->exec_ctx->frame_stack.back();
          if (f != nullptr && f->method != nullptr) {
            detail += " top=";
            if (f->method->declaring != nullptr) detail += f->method->declaring->descriptor;
            detail += "." + f->method->name;
          }
        }
      }
      __android_log_print(ANDROID_LOG_WARN, "NestVmGcStw",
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

// 维护型 STW（见 thread_runtime.h）：沿用 BeginGcStw 的 safepoint 屏障与
// 判停条件，但等待超时立刻回滚并返回 false —— 只要还有一个 guest 线程可能
// 正在写内存就绝不下手（GC 的 5s 兜底放行对只读扫描尚可，对写操作不行）。
bool RunWithMaintenanceStw(int timeout_ms, void (*fn)(void*), void* arg) {
  if (fn == nullptr) return false;
  // 非阻塞抢 GC 串行锁：GC 正在进行时直接放弃本轮（CollectGarbage 先置
  // gc_in_progress 再等这把锁；若它正等锁而本轮又等它那个 guest 线程到安全点，
  // 会互相干耗到超时）。
  std::unique_lock<std::mutex> serial(nestvm::gc::GcSerialMutex(),
                                      std::try_to_lock);
  if (!serial.owns_lock()) return false;
  bool paused = false;
  {
    std::unique_lock<std::mutex> lock(g_stw_mu);
    g_stw_requested.store(true, std::memory_order_release);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
      std::vector<VmThreadContext*> wait_for;
      {
        std::lock_guard<std::mutex> tlock(g_thread_mu);
        VmThreadContext* self = g_current_ctx;
        VMState* gc_state = scope::CurrentVMState();
        for (VmThreadContext* c : g_all_ctxs) {
          if (c == self || c->completed.load()) continue;
          if (gc_state != nullptr && c->state != gc_state) continue;
          ExecutionContext* ec = c->exec_ctx;
          if (ec == nullptr) continue;
          if (ec->interpreter_depth.load(std::memory_order_acquire) <= 0) continue;
          if (ec->blocked_at_safepoint.load(std::memory_order_acquire)) continue;
          if (ec->at_gc_safepoint.load(std::memory_order_acquire)) continue;
          wait_for.push_back(c);
        }
      }
      if (wait_for.empty()) {
        paused = true;
        break;
      }
      if (std::chrono::steady_clock::now() >= deadline) break;
      g_stw_cv.wait_for(lock, std::chrono::milliseconds(1));
    }
    if (paused) {
      // 回调执行期间不持 g_stw_mu：被停住的线程进入 safepoint 等待时要拿它。
      lock.unlock();
      fn(arg);
      lock.lock();
    }
    // 成功：释放屏障；超时：回滚屏障，已停在 safepoint 的线程恢复执行。
    g_stw_requested.store(false, std::memory_order_release);
  }
  g_stw_cv.notify_all();
  return paused;
}

namespace main_prio_detail {
// 当前处于前台的 guest 会话 VMState（由 AppProcessManager::SetActive 维护）。
std::atomic<void*> g_foreground_guest_state{nullptr};

bool IsForegroundGuestState(const void* state) {
  return state != nullptr &&
         g_foreground_guest_state.load(std::memory_order_acquire) == state;
}

// 前台会话主线程的缺省 nice：AOSP THREAD_PRIORITY_DISPLAY（-4），与宿主 UI
// 线程同权。帧生产（guest 主线程）与帧消费（宿主 UI 线程）是一条串行管线，
// 两者同权才能在后台线程满载时保住帧预算；后台会话回落 nice 0。
constexpr int kForegroundMainNice = -4;

int EffectiveSessionMainNice(const void* state, int logical_nice) {
  (void)state;
  int nice = logical_nice;
  if (nice < -8) nice = -8;
  if (nice > 19) nice = 19;
  // debug.nestvm.threadfloor 可把下限抬回 0（单 vCPU 模拟器上避免主线程抢占
  // 过多 CPU 的旧口径）。
  const int floor_nice = ThreadNiceFloor();
  if (floor_nice >= 0 && nice < floor_nice) nice = floor_nice;
  return nice;
}

void ApplySessionMainNiceLocked(SessionThreadState& session, void* state) {
  const int tid = session.main_host_tid.load(std::memory_order_acquire);
  if (tid <= 0 || state == nullptr) return;
  int logical = 0;
  if (session.main_logical_nice_valid.load(std::memory_order_acquire)) {
    // 应用显式 Process.setThreadPriority / Thread.setPriority：按请求值。
    logical = session.main_logical_nice.load(std::memory_order_relaxed);
  } else {
    // 未显式设置：前台按显示优先级（与宿主 UI 线程同权），后台 nice 0。
    logical = IsForegroundGuestState(state) ? kForegroundMainNice : 0;
  }
  ::setpriority(PRIO_PROCESS, tid, EffectiveSessionMainNice(state, logical));
}
}  // namespace

void SetForegroundGuestState(VMState* state) {
  void* old = main_prio_detail::g_foreground_guest_state.exchange(
      static_cast<void*>(state), std::memory_order_acq_rel);
  if (old == state) return;
  if (old != nullptr) {
    SessionThreadState* old_session = SessionOf(static_cast<VMState*>(old));
    if (old_session != nullptr) main_prio_detail::ApplySessionMainNiceLocked(*old_session, old);
  }
  if (state != nullptr) {
    SessionThreadState* new_session = SessionOf(state);
    if (new_session != nullptr) main_prio_detail::ApplySessionMainNiceLocked(*new_session, state);
  }
}

bool CurrentThreadIsGuestMain(VMState& state) {
  SessionThreadState* session = SessionOf(&state);
  if (session == nullptr) return false;
  return CurrentCtx() != nullptr &&
         CurrentCtx() == session->main_ctx.load(std::memory_order_acquire);
}

void SetGuestMainThreadNice(VMState& state, int logical_nice) {
  SessionThreadState* session = SessionOf(&state);
  if (session == nullptr) {
    ::setpriority(PRIO_PROCESS, 0, logical_nice);
    return;
  }
  session->main_logical_nice.store(logical_nice, std::memory_order_relaxed);
  session->main_logical_nice_valid.store(true, std::memory_order_release);
  main_prio_detail::ApplySessionMainNiceLocked(*session, &state);
}

bool GetGuestMainThreadRequestedNice(VMState& state, int* logical_nice) {
  SessionThreadState* session = SessionOf(&state);
  if (session == nullptr || logical_nice == nullptr ||
      !session->main_logical_nice_valid.load(std::memory_order_acquire)) {
    return false;
  }
  *logical_nice = session->main_logical_nice.load(std::memory_order_relaxed);
  return true;
}


void RecordCurrentGuestStackTopForGc() { RecordCurrentGuestStackTopForGcImpl(); }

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

void SetGuestSessionSuspendHook(GuestSessionSuspendHook hook) {
  g_session_suspend_hook.store(hook, std::memory_order_release);
}

void GuestThreadEnterInterpreter(ExecutionContext* ctx) {
  if (ctx != nullptr) {
    ctx->interpreter_depth.fetch_add(1, std::memory_order_acq_rel);
  }
}

void GuestThreadEnterInterpreter() {
  GuestThreadEnterInterpreter(CurrentExecutionContext());
}

void NotifyGuestSafepointAfterInterpreterExit(ExecutionContext* ctx) {
  if (ctx == nullptr) return;
  ctx->interpreter_depth.store(0, std::memory_order_release);
  // 仅 GC 正在等待离开解释器时才需要唤醒，避免每次栈顶返回都进 condvar。
  if (g_stw_requested.load(std::memory_order_acquire)) {
    g_stw_cv.notify_all();
  }
}

void GuestThreadLeaveInterpreter(ExecutionContext* ctx) {
  if (ctx != nullptr) {
    int prev = ctx->interpreter_depth.fetch_sub(1, std::memory_order_acq_rel);
    if (prev <= 1) {
      NotifyGuestSafepointAfterInterpreterExit(ctx);
    }
  }
}

void GuestThreadLeaveInterpreter() {
  GuestThreadLeaveInterpreter(CurrentExecutionContext());
}

void GuestSafepointPoll() {
  ExecutionContext* ec = CurrentExecutionContext();
  VMState* st = ec != nullptr && ec->state != nullptr ? ec->state : scope::CurrentVMState();
  if (st != nullptr && st->session_suspended.load(std::memory_order_acquire)) {
    GuestSessionMaybeSuspend(*st);
    if (ec != nullptr && ec->state != nullptr) st = ec->state;
  }
  if (!g_stw_requested.load(std::memory_order_acquire)) return;
  if (ec == nullptr) return;
  RecordCurrentGuestStackTopForGcImpl();
  SaveGcRegisters(ec);
  ec->at_gc_safepoint.store(true, std::memory_order_release);
  g_stw_cv.notify_all();
  {
    static thread_local bool logged_once = false;
    if (!logged_once) {
      logged_once = true;
      __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                          "safepoint_wait_start host_tid=%d requested=%d suspend_cnt=%d",
                          (int)::gettid(),
                          (int)g_stw_requested.load(std::memory_order_acquire),
                          (int)g_suspended_session_count.load(std::memory_order_relaxed));
    }
  }
  std::unique_lock<std::mutex> lock(g_stw_mu);
  g_stw_cv.wait(lock, [] {
    return !g_stw_requested.load(std::memory_order_acquire);
  });
  ec->at_gc_safepoint.store(false, std::memory_order_release);
  ClearGcRegisters(ec);
  g_stw_cv.notify_all();
}

// A64 JIT（guest 原生代码 / JNI 实现）的 GC 安全点轮询入口：
// nativevm 在每个块边界调用；仅当 GC 正在请求 STW 或本会话被挂起时才会进入
// 条件变量等待，非 GC/非后台期间只是一条 relaxed load，不改变热路径成本。
extern "C" void NestVmGuestSafepointPollIfNeeded() {
  // 全局快路径：没有 GC STW 且没有会话被挂起时直接返回，不读 TLS 解析当前
  // ExecutionContext（native JIT 每个块边界都会调用这里）。
  if (__builtin_expect(g_stw_requested.load(std::memory_order_relaxed) ||
                           g_suspended_session_count.load(std::memory_order_relaxed) != 0,
                       0)) {
    GuestSafepointPoll();
  }
}

// ---- guest 原生阻塞原语的 GC 安全点登记 ----
// guest Java 线程进入 nativevm 的阻塞原语（futex / sem_wait / cond_wait / barrier）时
// 不再执行解释器字节码：帧栈原封不动留在 ExecutionContext 里，GC 的保守扫描能完整
// 看到根。漏登记的话 BeginGcStw 会把它当成「没到安全点」，每轮 GC 都白等满 5 秒
// 兜底——一个卡在 sem_wait 的线程就能把整机拖成每 5 秒一次 GC。
// 临时诊断：枚举活跃 guest Java 线程的解释器帧栈顶，定位启动期 CPU 热点调用链。
static constexpr int kSpinExecMax = 256;
static uintptr_t g_spin_exec_lo[kSpinExecMax];
static uintptr_t g_spin_exec_hi[kSpinExecMax];
static std::atomic<int> g_spin_exec_n{0};
static std::atomic<int> g_spin_target_tid{0};
static std::atomic<uintptr_t> g_spin_stack_lo{0};
static std::atomic<uintptr_t> g_spin_stack_hi{0};

static void NativeSpinSampleHandler(int sig, siginfo_t* info, void* raw) {
  (void)sig; (void)info;
#if defined(__aarch64__)
  auto* uc = static_cast<ucontext_t*>(raw);
  if (uc == nullptr) return;
  int tid = static_cast<int>(::gettid());
  uintptr_t pc = static_cast<uintptr_t>(uc->uc_mcontext.pc);
  uintptr_t sp = static_cast<uintptr_t>(uc->uc_mcontext.sp);
  uintptr_t fp = static_cast<uintptr_t>(uc->uc_mcontext.regs[29]);
  uintptr_t lr = static_cast<uintptr_t>(uc->uc_mcontext.regs[30]);
  long x0 = static_cast<long>(uc->uc_mcontext.regs[0]);
  long x1 = static_cast<long>(uc->uc_mcontext.regs[1]);
  long x8 = static_cast<long>(uc->uc_mcontext.regs[8]);
  uintptr_t x2 = static_cast<uintptr_t>(uc->uc_mcontext.regs[2]);
  uintptr_t x19 = static_cast<uintptr_t>(uc->uc_mcontext.regs[19]);
  uintptr_t x21 = static_cast<uintptr_t>(uc->uc_mcontext.regs[21]);
  long x22 = static_cast<long>(uc->uc_mcontext.regs[22]);
  long ts0 = -7, ts1 = -7;
  int fd0 = -7, ev0 = -7, rev0 = -7;
  if (x2 >= 0x1000000000ULL && x2 < 0x8000000000ULL) {
    const volatile long* tp = reinterpret_cast<const volatile long*>(x2);
    ts0 = tp[0]; ts1 = tp[1];
  }
  if (x21 >= 0x1000000000ULL && x21 < 0x8000000000ULL) {
    const volatile int* fp2 = reinterpret_cast<const volatile int*>(x21);
    fd0 = fp2[0];
    ev0 = static_cast<short>(fp2[1]);
    rev0 = static_cast<short>(fp2[1] >> 16);
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmNativeSpin",
                      "tid=%d pc=%p lr=%p x0=%ld x1=%ld x8=%ld ts=%ld.%ld fd=%d ev=%d rev=%d", tid,
                      reinterpret_cast<void*>(pc), reinterpret_cast<void*>(lr),
                      x0, x1, x8, ts0, ts1, fd0, ev0, rev0);
  if (g_spin_target_tid.load(std::memory_order_relaxed) == tid) {
    uintptr_t lo = g_spin_stack_lo.load(std::memory_order_relaxed);
    uintptr_t hi = g_spin_stack_hi.load(std::memory_order_relaxed);
    if (lo != 0 && hi > lo && sp >= lo && sp < hi) {
      int en = g_spin_exec_n.load(std::memory_order_relaxed);
      char buf[1400];
      int pos = 0;
      uintptr_t end = hi - 16;
      if (end > sp + 6144) end = sp + 6144;
      for (uintptr_t q = (sp + 15) & ~static_cast<uintptr_t>(15); q + 8 <= end && pos < 1300; q += 8) {
        uintptr_t v = *reinterpret_cast<const volatile uintptr_t*>(q);
        for (int i = 0; i < en; ++i) {
          if (v >= g_spin_exec_lo[i] && v < g_spin_exec_hi[i]) {
            pos += snprintf(buf + pos, sizeof(buf) - pos, " %p", reinterpret_cast<void*>(v));
            break;
          }
        }
      }
      buf[pos] = 0;
      __android_log_print(ANDROID_LOG_INFO, "NestVmNativeSpinStack", "tid=%d sp=%p stack:%s",
                          tid, reinterpret_cast<void*>(sp), buf);
    }
  }
#else
  (void)raw;
#endif
}

void DumpNativeSpinSampleDiag() {
  static std::atomic<bool> handler_installed{false};
  if (!handler_installed.exchange(true)) {
    struct sigaction sa = {};
    sa.sa_sigaction = NativeSpinSampleHandler;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGUSR2, &sa, nullptr);
  }
  char spin_buf[32] = {};
  int spin_tid = 0;
  if (__system_property_get("debug.nestvm.spintid", spin_buf) > 0) spin_tid = atoi(spin_buf);
  if (spin_tid <= 0) return;
  // 解析 maps：可执行区间 + 目标线程栈范围。
  int en = 0;
  uintptr_t slo = 0, shi = 0;
  FILE* mf = fopen("/proc/self/maps", "r");
  if (mf != nullptr) {
    char line[512];
    char needle[64];
    snprintf(needle, sizeof(needle), "[anon:stack_and_tls:%d]", spin_tid);
    int mapn = 0;
    while (fgets(line, sizeof(line), mf) != nullptr) {
      uintptr_t a = 0, b = 0;
      char perms[8] = {};
      if (sscanf(line, "%lx-%lx %7s", &a, &b, perms) == 3) {
        if (strchr(perms, 'x') != nullptr && en < kSpinExecMax && strstr(line, "libc.so") == nullptr) {
          g_spin_exec_lo[en] = a; g_spin_exec_hi[en] = b; ++en;
          if (mapn < 80) {
            char* path = strchr(line, '/');
            unsigned long off = 0;
            char* sp = strchr(line, ' ');
            if (sp != nullptr) {
              // line: lo-hi perms off dev inode path
              char perms2[8] = {}; unsigned long pgoff = 0; char dev[16] = {}; unsigned long ino = 0;
              if (sscanf(line, "%*lx-%*lx %7s %lx %15s %lu", perms2, &pgoff, dev, &ino) == 4) off = pgoff;
            }
            __android_log_print(ANDROID_LOG_INFO, "NestVmNativeSpinMap",
                                "%d %p-%p off=%lx %s", mapn,
                                reinterpret_cast<void*>(a), reinterpret_cast<void*>(b),
                                off, path != nullptr ? path : "?");
            mapn++;
          }
        }
        if (strstr(line, needle) != nullptr) { slo = a; shi = b; }
      }
    }
    fclose(mf);
  }
  g_spin_exec_n.store(en, std::memory_order_relaxed);
  g_spin_stack_lo.store(slo, std::memory_order_relaxed);
  g_spin_stack_hi.store(shi, std::memory_order_relaxed);
  g_spin_target_tid.store(spin_tid, std::memory_order_relaxed);
  __android_log_print(ANDROID_LOG_INFO, "NestVmNativeSpin", "sample tid=%d exec=%d stack=%p-%p",
                      spin_tid, en, reinterpret_cast<void*>(slo), reinterpret_cast<void*>(shi));
  for (int round = 0; round < 3; ++round) {
    syscall(SYS_tgkill, getpid(), spin_tid, SIGUSR2);
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
  }
  g_spin_target_tid.store(0, std::memory_order_relaxed);
}

void DumpActiveGuestThreadsDiag() {
  // 只读取解释器维护的无锁 sample_methods 快照（写端仅 ExecuteFrameWithSlots
  // 更新），不并发读可变的 frame_stack。此前直接遍历 frame_stack 在运行中
  // 线程上触发 SIGSEGV（16:03:37 实测），threaddiag 因此不可用。
  struct Entry {
    VmThreadContext* ctx;
    std::string name;
  };
  std::vector<Entry> entries;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    entries.reserve(g_all_ctxs.size());
    for (VmThreadContext* c : g_all_ctxs) {
      if (c == nullptr || c->exec_ctx == nullptr) continue;
      entries.push_back(Entry{c, c->java_name});
    }
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDiag", "dump total=%zu",
                      entries.size());
  int emitted = 0;
  for (const Entry& e : entries) {
    if (emitted >= 400) break;
    VmThreadContext* c = e.ctx;
    ExecutionContext* ec = c->exec_ctx;
    const int depth = ec->interpreter_depth.load(std::memory_order_relaxed);
    const int htid = ec->host_tid.load(std::memory_order_relaxed) != 0
                         ? ec->host_tid.load(std::memory_order_relaxed)
                         : c->host_tid.load(std::memory_order_relaxed);
    const uint32_t sample_depth =
        ec->sample_depth.load(std::memory_order_acquire);
    std::string chain;
    const uint32_t sd =
        sample_depth > ExecutionContext::kSampleStackMax
            ? ExecutionContext::kSampleStackMax
            : sample_depth;
    for (uint32_t i = 0; i < sd && i < 14; ++i) {
      const VMethod* m = ec->sample_methods[sd - 1 - i].load(
          std::memory_order_relaxed);
      if (m == nullptr) continue;
      if (!chain.empty()) chain += " <- ";
      if (m->declaring != nullptr) chain += m->declaring->descriptor;
      chain += ".";
      chain += m->name;
    }
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmThreadDiag",
        "host_tid=%d guest_tid=%lld name=%s main=%d depth=%d blocked=%d sample=%u chain=%s",
        htid, (long long)c->tid, e.name.c_str(), (int)c->is_main, depth,
        (int)ec->blocked_at_safepoint.load(std::memory_order_relaxed),
        sample_depth, chain.c_str());
    emitted++;
  }
}

void DumpMainGuestThreadDiag() {
  std::vector<VmThreadContext*> ctxs;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctxs = g_all_ctxs;
  }
  int emitted = 0;
  for (VmThreadContext* c : ctxs) {
    if (emitted >= 6) break;
    if (c == nullptr || c->exec_ctx == nullptr) continue;
    ExecutionContext* ec = c->exec_ctx;
    int depth = ec->interpreter_depth.load(std::memory_order_relaxed);
    std::vector<Frame*>& fs = ec->frame_stack;
    if (fs.empty()) continue;
    Frame* topf = fs.back();
    if (topf == nullptr) continue;
    bool main_ctx = c->is_main || c->tid == 1;
    if (!main_ctx) continue;
    emitted++;
    std::string chain;
    int shown = 0;
    for (auto it = fs.rbegin(); it != fs.rend() && shown < 10; ++it, ++shown) {
      Frame* f = *it;
      if (f == nullptr || f->method == nullptr) continue;
      if (!chain.empty()) chain += " <- ";
      if (f->method->declaring != nullptr)
        chain += f->method->declaring->descriptor;
      chain += ".";
      chain += f->method->name;
      chain += "@";
      chain += std::to_string(f->dex_pc);
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmMainDiag", "tid=%lld main=%d depth=%d top=%s chain=%s",
                        (long long)c->tid, (int)c->is_main, depth,
                        topf && topf->method ? topf->method->name.c_str() : "?", chain.c_str());
  }
}


// 显式携带 ExecutionContext 的入口：解释器内层 intrinsic 调用不需要任何 TLS。
void NestVmGuestNativeBlockBeginFor(ExecutionContext* ec) {
  if (ec == nullptr) return;
  // 逐层保存/恢复：native 回调重入 guest Java 时 ExecuteFrame 会把 blocked
  // 清回 false；回调里再次进入 native 必须重新置 true，不能因外层 depth>0
  // 而跳过（否则 GC STW 会把这个长阻塞 native 线程当活跃线程等满超时）。
  RecordCurrentGuestStackTopForEc(ec);
  SaveGcRegisters(ec);
  bool prev = ec->blocked_at_safepoint.exchange(true, std::memory_order_acq_rel);
  if (ec->native_block_depth < ExecutionContext::kMaxNativeBlockDepth) {
    ec->native_block_stack[ec->native_block_depth++] = {ec, prev};
  } else {
    // 栈满时保持 blocked=true，由对应的 End 先递减 overflow 再恢复下面帧。
    ec->native_block_overflow++;
  }
}

void NestVmGuestNativeBlockEndFor(ExecutionContext* ec) {
  if (ec == nullptr) return;
  if (ec->native_block_depth > 0) {
    ExecutionContext::NativeBlockEntry frame =
        ec->native_block_stack[--ec->native_block_depth];
    if (frame.ec != nullptr) {
      frame.ec->blocked_at_safepoint.store(frame.prev, std::memory_order_release);
      if (!frame.prev) ClearGcRegisters(frame.ec);
    }
    return;
  }
  if (ec->native_block_overflow > 0) ec->native_block_overflow--;
}

extern "C" void NestVmGuestNativeBlockBegin() {
  NestVmGuestNativeBlockBeginFor(CurrentExecutionContext());
}

extern "C" void NestVmGuestNativeBlockEnd() {
  NestVmGuestNativeBlockEndFor(CurrentExecutionContext());
}

void GuestRuntimeNotifyAll() {
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    NotifyAllCtxsLocked();
  }
  if (NestVmGuestExecutionCancelNotify != nullptr) {
    NestVmGuestExecutionCancelNotify();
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
bool CurrentGuestJavaThreadNativeIdentity(uint64_t* peer, bool* is_main,
                                          const char** name) {
  VmThreadContext* ctx = g_current_ctx;
  if (ctx == nullptr || ctx->native_token == nullptr) return false;
  if (peer != nullptr) *peer = reinterpret_cast<uint64_t>(ctx->thread);
  if (is_main != nullptr) *is_main = ctx->is_main;
  if (name != nullptr) {
    *name = ctx->java_name.empty() ? nullptr : ctx->java_name.c_str();
  }
  return true;
}
VMState* CurrentSessionState() {
  return scope::CurrentVMState();
}
uint64_t CurrentGuestSessionGeneration() {
  VMState* st = scope::CurrentVMState();
  return st != nullptr ? st->session_generation : 0;
}
bool GuestThreadContextMatches(VMState* state, ExecutionContext* ec) {
  return GuestThreadContextMatchesCtx(state, ec, g_current_ctx);
}

bool GuestThreadContextMatchesCtx(VMState* state, ExecutionContext* ec,
                                  void* current_ctx_handle) {
  VmThreadContext* ctx = static_cast<VmThreadContext*>(current_ctx_handle);
  if (state == nullptr || ec == nullptr || ctx == nullptr) return false;
  if (ctx->exec_ctx != ec) return false;
  const uint64_t gen = state->session_generation;
  return ctx->state == state && ec->state == state &&
         ctx->session_generation == gen && ec->session_generation == gen;
}
void* VmThreadCurrentHandle() { return g_current_ctx; }

void NotifySessionWaiting(VMState* state) {
  if (state == nullptr) {
    GuestRuntimeNotifyAll();
    GuestEventLoopWake();
    return;
  }
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    for (VmThreadContext* c : g_all_ctxs) {
      if (c->state == state) c->cv.notify_all();
    }
    g_main_wait_cv.notify_all();
  }
  GuestEventLoopWakeForState(state);
  // 与 GuestSessionMaybeSuspend 的 wait(lock, pred) 配对：持锁 notify 才能保证
  // 「刚检查完谓词、正要 park」的线程不会永久错过唤醒。
  {
    std::lock_guard<std::mutex> lock(g_suspend_mu);
    g_suspend_cv.notify_all();
  }
}

void VmThreadWakeHandle(void* handle) {
  auto* ctx = static_cast<VmThreadContext*>(handle);
  if (ctx != nullptr) ctx->cv.notify_all();
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    g_main_wait_cv.notify_all();
  }
  GuestEventLoopWakeForState(ctx != nullptr ? ctx->state : nullptr);
}

bool VmThreadWaitEventLoop(void* handle, long long deadline_ms,
                           bool (*pred)(void*), void* arg) {
  VmThreadContext* ctx = handle != nullptr ? static_cast<VmThreadContext*>(handle)
                                           : g_current_ctx;
  if (ctx != nullptr && ctx->exec_ctx != nullptr) {
    RecordCurrentGuestStackTopForGcImpl();
    SaveGcRegisters(ctx->exec_ctx);
    ctx->exec_ctx->blocked_at_safepoint.store(true, std::memory_order_release);
  }
  bool result = false;
  bool idle_jit_released = false;
  const auto idle_deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
  for (;;) {
    if (ctx != nullptr && ctx->state != nullptr &&
        ctx->state->session_suspended.load(std::memory_order_acquire)) {
      GuestSessionMaybeSuspend(*ctx->state);
    }
    if (ctx != nullptr && GuestCancelledFor(ctx->state)) break;
    if (pred != nullptr && pred(arg)) {
      result = true;
      break;
    }
    int timeout_ms = -1;
    if (deadline_ms >= 0) {
      long long now = NowSteadyMs();
      if (now >= deadline_ms) break;
      long long rem = deadline_ms - now;
      timeout_ms = rem > 2147483647LL ? 2147483647 : static_cast<int>(rem);
    }
    if (!idle_jit_released) {
      const long long idle_rem =
          std::chrono::duration_cast<std::chrono::milliseconds>(
              idle_deadline - std::chrono::steady_clock::now())
              .count();
      if (idle_rem <= 0) {
        idle_jit_released = true;
        ReleaseIdleJitLeases(ctx != nullptr ? ctx->state : nullptr);
      } else if (timeout_ms < 0 || timeout_ms > static_cast<int>(idle_rem)) {
        timeout_ms = static_cast<int>(idle_rem);
      }
    }
    {
      static thread_local int logged_vmwait = 0;
      if (timeout_ms < 0 && logged_vmwait < 2) {
        ++logged_vmwait;
        __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                            "vmwait_enter host_tid=%d state=%p ctx=%p tid=%lld "
                            "local_ctx=%p cur_state=%p",
                            (int)::gettid(),
                            (void*)(ctx != nullptr ? ctx->state : nullptr),
                            (void*)ctx,
                            (long long)(ctx != nullptr ? ctx->tid : -1),
                            (void*)g_current_ctx, (void*)scope::CurrentVMState());
      }
    }
    // 任何 eventfd 唤醒（消息入队、置脏、宿主帧信号、输入、停止/恢复）都立即
    // 返回，由调用方重新评估 deadline。若只在 pred 成立时返回，后台线程投递的
    // 消息/置脏要等到旧 deadline（空闲时最长 1s）才被帧循环看到。
    const int wait_ret = GuestEventLoopWaitMsForState(
        ctx != nullptr ? ctx->state : nullptr, timeout_ms);
    {
      static thread_local int logged_vmwait_out = 0;
      if (logged_vmwait_out < 2) {
        ++logged_vmwait_out;
        __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                            "vmwait_ret host_tid=%d ret=%d ctx_null=%d",
                            (int)::gettid(), wait_ret, (int)(ctx == nullptr));
      }
    }
    if (wait_ret != 0) {
      result = true;
      break;
    }
    if (!idle_jit_released &&
        std::chrono::steady_clock::now() >= idle_deadline) {
      idle_jit_released = true;
      ReleaseIdleJitLeases(ctx != nullptr ? ctx->state : nullptr);
    }
  }
  if (ctx != nullptr && ctx->state != nullptr &&
      ctx->state->session_suspended.load(std::memory_order_acquire)) {
    GuestSessionMaybeSuspend(*ctx->state);
  }
  if (ctx != nullptr && ctx->exec_ctx != nullptr) {
    ctx->exec_ctx->blocked_at_safepoint.store(false, std::memory_order_release);
    ClearGcRegisters(ctx->exec_ctx);
  }
  return result;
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
    RecordCurrentGuestStackTopForGcImpl();
    SaveGcRegisters(ctx->exec_ctx);
    ctx->exec_ctx->blocked_at_safepoint.store(true, std::memory_order_release);
  }
  bool result = false;
  bool idle_jit_released = false;
  const auto idle_deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
  for (;;) {
    if (ctx != nullptr && ctx->state != nullptr &&
        ctx->state->session_suspended.load(std::memory_order_acquire)) {
      lock.unlock();
      GuestSessionMaybeSuspend(*ctx->state);
      lock.lock();
      continue;
    }
    if (ctx != nullptr && GuestCancelledFor(ctx->state)) break;
    lock.unlock();
    bool pred_ok = pred != nullptr && pred(arg);
    lock.lock();
    if (pred_ok) {
      result = true;
      break;
    }
    if (timed && std::chrono::steady_clock::now() >= tp) break;
    if (!idle_jit_released &&
        std::chrono::steady_clock::now() >= idle_deadline) {
      idle_jit_released = true;
      lock.unlock();
      ReleaseIdleJitLeases(ctx != nullptr ? ctx->state : nullptr);
      lock.lock();
    }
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
    ClearGcRegisters(ctx->exec_ctx);
  }
  return result;
}

long long VmThreadNowMs() { return NowSteadyMs(); }

void* VmThreadAttachCurrentForGc(VMState* state) {
  auto* ctx = new VmThreadContext();
  ctx->state = state;
  ctx->session_generation = state != nullptr ? state->session_generation : 0;
  ctx->is_main = false;
  ctx->native_attached.store(true, std::memory_order_release);
  ctx->started.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctx->tid = ++g_tid_counter;
    g_all_ctxs.push_back(ctx);
  }
  ctx->exec_ctx = AcquireExecutionContext(ctx);
  ctx->exec_ctx->host_tid.store(static_cast<int>(::gettid()), std::memory_order_relaxed);
  ctx->exec_ctx->state = state;
  ctx->exec_ctx->session_generation = ctx->session_generation;
  InstallExecutionContext(ctx->exec_ctx);
  SetRawCurrentCtx(ctx);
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
  if (g_current_ctx == ctx) SetRawCurrentCtx(nullptr);
  ctx->stack_low.store(0, std::memory_order_release);
  ctx->stack_high.store(0, std::memory_order_release);
}

// 原生回调线程挂接到 Java 世界时，按 ART 语义为它建立独立的 java.lang.Thread
// peer（而不是让它借用主线程的 Thread 对象 / ThreadLocal 表）。
VObject* CreateAttachedNativeThreadPeer(VMState& state, VmThreadContext* ctx,
                                        const std::string& name) {
  if (ctx == nullptr || state.linker == nullptr) return nullptr;
  VClass* k = state.linker->FindClass("Ljava/lang/Thread;");
  if (k == nullptr) {
    state.ClearException();
    return nullptr;
  }
  if (k->status != ClassStatus::kInitialized &&
      !state.linker->InitializeClass(k, &state)) {
    state.ClearException();
    return nullptr;
  }
  VMethod* factory = nullptr;
  for (VMethod& m : k->direct_methods) {
    if (m.IsStatic() && m.name == "vmCreateAttachedThread" &&
        m.param_types.size() == 2 &&
        m.param_types[0] == "Ljava/lang/String;" && m.param_types[1] == "J" &&
        m.return_type == "Ljava/lang/Thread;") {
      factory = &m;
      break;
    }
  }
  if (factory == nullptr) return nullptr;
  std::u16string u16(name.begin(), name.end());
  VString* jname = state.linker->AllocString(u16);
  if (jname == nullptr) return nullptr;
  Value args[2] = {};
  args[0].ref = reinterpret_cast<ObjHeader*>(jname);
  args[1].l = ctx->tid;
  Value rv{};
  if (!InvokeMethod(state, factory, args, 2, &rv)) {
    state.ClearException();
    return nullptr;
  }
  if (rv.ref == nullptr || rv.ref->klass == nullptr) return nullptr;
  return reinterpret_cast<VObject*>(rv.ref);
}

void* GuestThreadAttachCurrentLazy(VMState* state) {
  if (g_current_ctx != nullptr) {
    VmThreadContext* old = g_current_ctx;
    const uint64_t gen = state != nullptr ? state->session_generation : 0;
    const bool same_session =
        state != nullptr && old->state == state && old->exec_ctx != nullptr &&
        old->exec_ctx->state == state && old->session_generation == gen &&
        old->exec_ctx->session_generation == gen;
    if (same_session) return old;
    if (state == nullptr && old->state == nullptr && old->exec_ctx != nullptr) return old;
    // 上一会话遗留的线程本地绑定：旧 state/heap 已随会话收尾失效，丢弃重挂。
    if (g_lazy_attach_ctx == old) g_lazy_attach_ctx = nullptr;
    NESTVM_VERBOSE_LOGI("NestVmAttachDbg", "lazy stale old=%p old_state=%p state=%p tid=%d",
                       old, old->state, state, (int)syscall(SYS_gettid));
    SetCurrentCtx(nullptr);
    InstallExecutionContext(nullptr);
  }
  auto* ctx = new VmThreadContext();
  NESTVM_VERBOSE_LOGI("NestVmAttachDbg", "lazy new ctx=%p state=%p tid=%d cur=%p gen=%llu",
                     ctx, state, (int)syscall(SYS_gettid), g_current_ctx,
                     (unsigned long long)CurrentGuestSessionGeneration());
  ctx->state = state;
  // 必须按本次挂接的 state 取代次：懒挂接线程此时作用域 guest_state 可能还
  // 指向旧会话（或为空），若取 CurrentGuestSessionGeneration() 会把 0 写进
  // ctx/exec_ctx，随后 CreateAttachedNativeThreadPeer 调 Java 时校验不通过，
  // 触发 GuestThreadAttachCurrentLazy 自我递归直至栈溢出（native 线程 SIGSEGV）。
  ctx->session_generation = state != nullptr ? state->session_generation : 0;
  ctx->is_main = false;
  ctx->native_attached.store(true, std::memory_order_release);
  // 原生回调线程可长期不退出，不能阻塞主线程收尾等待。
  ctx->daemon.store(true, std::memory_order_release);
  ctx->started.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctx->tid = ++g_tid_counter;
    g_all_ctxs.push_back(ctx);
  }
  ctx->exec_ctx = AcquireExecutionContext(ctx);
  ctx->exec_ctx->host_tid.store(static_cast<int>(::gettid()), std::memory_order_relaxed);
  ctx->exec_ctx->state = state;
  ctx->exec_ctx->session_generation = ctx->session_generation;
  InstallExecutionContext(ctx->exec_ctx);
  SetCurrentCtx(ctx);
  RecordStackBounds(ctx);
  std::string thread_name = "Thread-" + std::to_string(ctx->tid);
  ctx->java_name = thread_name;
  VObject* peer = state != nullptr
                      ? CreateAttachedNativeThreadPeer(*state, ctx, thread_name)
                      : nullptr;
  if (peer != nullptr) {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    ctx->thread = peer;
    g_ctx_by_thread[peer] = ctx;
  }
  const VmThreadLifecycleHooks* hooks =
      g_lifecycle_hooks.load(std::memory_order_acquire);
  if (hooks != nullptr && hooks->enter != nullptr) {
    bool ok = true;
    ctx->native_token = hooks->enter(
        static_cast<uint32_t>(ctx->tid),
        reinterpret_cast<uint64_t>(peer), thread_name.c_str(), false, state,
        &ok);
    (void)ok;
  }
  g_lazy_attach_ctx = ctx;
  return ctx;
}

void GuestThreadDetachCurrentLazy(void* handle) {
  auto* ctx = static_cast<VmThreadContext*>(handle);
  if (ctx == nullptr) return;
  NESTVM_VERBOSE_LOGI("NestVmAttachDbg", "detach ctx=%p tid=%d", ctx, (int)syscall(SYS_gettid));
  GuestSafepointPoll();  // 若 GC 正在 STW，先等它完成再注销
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
    if (ctx->thread != nullptr) {
      auto tit = g_ctx_by_thread.find(ctx->thread);
      if (tit != g_ctx_by_thread.end() && tit->second == ctx) {
        g_ctx_by_thread.erase(tit);
      }
    }
    ctx->completed.store(true, std::memory_order_release);
    for (VmThreadContext* other : g_all_ctxs) {
      if (other != ctx) other->cv.notify_all();
    }
  }
  if (ctx->exec_ctx != nullptr) {
    InstallExecutionContext(nullptr);
    ExecutionContext* ec = ctx->exec_ctx;
    ctx->exec_ctx = nullptr;
    ReleaseExecutionContext(ec);
  }
  if (g_current_ctx == ctx) SetCurrentCtx(nullptr);
  if (g_lazy_attach_ctx == ctx) g_lazy_attach_ctx = nullptr;
  ctx->stack_low.store(0, std::memory_order_release);
  ctx->stack_high.store(0, std::memory_order_release);
  delete ctx;
}

void* EnsureGuestThreadForJava(VMState* state) {
  if (g_current_ctx != nullptr) {
    VmThreadContext* old = g_current_ctx;
    const uint64_t gen = state != nullptr ? state->session_generation : 0;
    const bool same_session =
        state != nullptr && old->state == state && old->exec_ctx != nullptr &&
        old->exec_ctx->state == state && old->session_generation == gen &&
        old->exec_ctx->session_generation == gen;
    if (same_session) return old;
    if (state == nullptr && old->state == nullptr && old->exec_ctx != nullptr) return old;
    // 旧会话上下文：释放线程本地绑定（对象保留，其他桥接线程可能仍持有）。
    if (g_lazy_attach_ctx == old) g_lazy_attach_ctx = nullptr;
    SetCurrentCtx(nullptr);
    InstallExecutionContext(nullptr);
  }
  void* h = GuestThreadAttachCurrentLazy(state);
  if (h == nullptr && state != nullptr) {
    h = VmThreadAttachCurrentForGc(state);
  }
  return h != nullptr ? h : g_current_ctx;
}

void GuestThreadSetInGuest(bool in_guest) {
  if (g_current_ctx != nullptr) {
    g_current_ctx->in_guest.store(in_guest, std::memory_order_release);
  }
}

void GuestThreadDetachLazyCurrentThread() {
  void* h = g_lazy_attach_ctx;
  if (h == nullptr) return;
  g_lazy_attach_ctx = nullptr;
  GuestThreadDetachCurrentLazy(h);
}

void RequestGuestSessionStopForState(VMState* state) {
  if (state != nullptr) {
    state->session_stop_requested.store(true, std::memory_order_release);
    NotifySessionWaiting(state);
    return;
  }
  g_legacy_stop_requested.store(true, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    NotifyAllCtxsLocked();
  }
  g_main_wait_cv.notify_all();
  GuestEventLoopWake();
}

void RequestGuestSessionStop() {
  RequestGuestSessionStopForState(scope::CurrentVMState());
}

namespace {
void SetSessionSuspendedFlag(VMState* state, bool suspended) {
  if (state == nullptr) return;
  const bool was = state->session_suspended.exchange(suspended, std::memory_order_acq_rel);
  if (was == suspended) return;
  if (suspended) {
    g_suspended_session_count.fetch_add(1, std::memory_order_relaxed);
  } else {
    g_suspended_session_count.fetch_sub(1, std::memory_order_relaxed);
  }
}
}  // namespace

void GuestSessionSuspend(VMState* state) {
  if (state == nullptr) return;
  {
    std::lock_guard<std::mutex> lock(g_suspend_mu);
    SetSessionSuspendedFlag(state, true);
  }
  // 唤醒正在阻塞原语中等待的本会话线程，让它们在 WaitCtxLocked 内观察到
  // session_suspended 并进入挂起（事件驱动等待不再依赖 20ms 轮询）。
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    for (VmThreadContext* c : g_all_ctxs) {
      if (c->state == state) c->cv.notify_all();
    }
  }
  // 等待本会话仍在解释器内执行的线程到达安全点/挂起点（有界等待）：正常
  // backedge/方法入口/事件循环会在毫秒级 park；阻塞在宿主原生 I/O 的线程
  // 不触碰会话 framework 全局态，可视为已离开 guest。
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
  for (;;) {
    bool busy = false;
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      for (VmThreadContext* c : g_all_ctxs) {
        if (c->state != state || c->completed.load(std::memory_order_acquire)) continue;
        if (c == g_current_ctx) continue;
        ExecutionContext* ec = c->exec_ctx;
        if (ec == nullptr) continue;
        if (ec->interpreter_depth.load(std::memory_order_acquire) <= 0) continue;
        if (ec->blocked_at_safepoint.load(std::memory_order_acquire)) continue;
        if (ec->at_gc_safepoint.load(std::memory_order_acquire)) continue;
        busy = true;
        break;
      }
    }
    if (!busy) break;
    if (std::chrono::steady_clock::now() >= deadline) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

void GuestSessionResume(VMState* state) {
  if (state == nullptr) return;
  {
    // 标志变更与 notify 在同一把锁内：否则「刚检查完谓词、正要 park」的线程会
    // 永久错过恢复唤醒，切回前台后该会话线程冻结（表现为线程切换卡死）。
    std::lock_guard<std::mutex> lock(g_suspend_mu);
    SetSessionSuspendedFlag(state, false);
    g_suspend_cv.notify_all();
  }
  GuestEventLoopWakeForState(state);
}

bool GuestSessionIsSuspended(VMState* state) {
  return state != nullptr && state->session_suspended.load(std::memory_order_acquire);
}

void GuestSessionMaybeSuspend(VMState& state) {
  if (!state.session_suspended.load(std::memory_order_acquire)) return;
  ExecutionContext* ec = CurrentExecutionContext();
  bool marked = false;
  bool prev_blocked = false;
  if (ec != nullptr) {
    RecordCurrentGuestStackTopForGcImpl();
    SaveGcRegisters(ec);
    prev_blocked = ec->blocked_at_safepoint.exchange(true, std::memory_order_acq_rel);
    marked = true;
  }
  if (auto hook = g_session_suspend_hook.load(std::memory_order_acquire);
      hook != nullptr) {
    // nativevm 在本线程确实停在安全点（不在 JIT 块调用栈内）时释放其 JIT
    // 块租约；后台 App 迁出后新前台 App 可复用全局块预算，避免互相淘汰抖动。
    hook(&state);
  }
  {
    static thread_local bool logged_suspend_once = false;
    if (!logged_suspend_once) {
      logged_suspend_once = true;
      __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                          "suspend_wait_start host_tid=%d suspended=%d stop=%d cancel=%d",
                          (int)::gettid(),
                          (int)state.session_suspended.load(std::memory_order_acquire),
                          (int)state.session_stop_requested.load(std::memory_order_acquire),
                          (int)state.execution_cancel_requested.load(std::memory_order_acquire));
    }
    std::unique_lock<std::mutex> lock(g_suspend_mu);
    g_suspend_cv.wait(lock, [&] {
      return !state.session_suspended.load(std::memory_order_acquire) ||
             state.execution_cancel_requested.load(std::memory_order_acquire) ||
             state.session_stop_requested.load(std::memory_order_acquire);
    });
  }
  if (marked) {
    ec->blocked_at_safepoint.store(prev_blocked, std::memory_order_release);
    if (!prev_blocked) ClearGcRegisters(ec);
  }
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
  SessionThreadState* session = SessionOf(&state);
  if (me == nullptr || session == nullptr ||
      !session->in_guest_main.load(std::memory_order_acquire)) {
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
  // Android 语义：未显式 setPriority 的线程按 Thread.priority（构造时继承父线程
  // 的 Java 优先级，默认 NORM_PRIORITY=5）映射到宿主 nice，而不是放任 pthread
  // 继承创建者的实时 nice（UI -4 / 后台 0 混杂，导致后台线程抢占前台 UI）。
  if (ctx->java_priority.load(std::memory_order_acquire) == 0) {
    ctx->java_priority.store(ThreadPeerPriority(state, self), std::memory_order_release);
  }
  ctx->started.store(true, std::memory_order_release);
  auto* payload = new ThreadStartPayload{ctx};
  const auto ts_t0 = std::chrono::steady_clock::now();
  const bool ts_ok = StartDetachedThread(&JavaThreadEntry, payload, kGuestStackBytes);
  const auto ts_t1 = std::chrono::steady_clock::now();
#if defined(__ANDROID__)
  {
    static std::atomic<uint64_t> ts_cnt{0}, ts_total{0}, ts_slow{0};
    uint64_t c = ts_cnt.fetch_add(1, std::memory_order_relaxed) + 1;
    const long long d = std::chrono::duration_cast<std::chrono::microseconds>(ts_t1 - ts_t0).count();
    ts_total.fetch_add(static_cast<uint64_t>(d > 0 ? d : 0), std::memory_order_relaxed);
    if (d > 5000) ts_slow.fetch_add(1, std::memory_order_relaxed);
    if ((c & 63u) == 0) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmThreadStartDiag",
          "cnt=%llu total_us=%llu slow5ms=%llu",
          static_cast<unsigned long long>(c),
          static_cast<unsigned long long>(ts_total.load()),
          static_cast<unsigned long long>(ts_slow.load()));
    }
  }
#endif
  if (!ts_ok) {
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
  if (target->completed.load(std::memory_order_acquire)) return Value{};
  target->joiners.push_back(me);
  me->wait_state.store(millis == 0 ? 2 : 3, std::memory_order_release);
  int res = WaitCtxLocked(lock, me, deadline, &PredCompleted, target);
  me->wait_state.store(0, std::memory_order_release);
  auto& joiners = target->joiners;
  joiners.erase(std::remove(joiners.begin(), joiners.end(), me), joiners.end());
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
  me->used_monitors.store(true, std::memory_order_relaxed);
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
      TrackMonitorKeyLocked(me, self);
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
    int res = WaitCtxLocked(lock, me, deadline, &PredNotifiedOrInterrupted, me);
    me->wait_state.store(0, std::memory_order_release);
    auto it = g_monitors.find(self);
    if (it != g_monitors.end()) {
      it->second.wait_waiters.remove(me);
    }
    if (res == -1) {
      // 会话收卷：wait 已释放 monitor，不再重入；直接以 ThreadDeath 终止当前线程。
      lock.unlock();
      if (!state.HasPendingException()) {
        state.ThrowNew("Ljava/lang/ThreadDeath;", "guest execution cancelled");
      }
      *ok = false;
      return Value{};
    }
  }
  // 重入拿回 monitor：正常语义不可被 interrupt 打断，但会话收卷时必须能退出，
  // 否则 owner 线程被取消后在临界区内卡死，所有 wait 线程会永久滞留（清理不干净）。
  {
    std::unique_lock<std::mutex> lock(g_thread_mu);
    MonitorRec& rec = GetMonitorLocked(self);
    if (rec.owner == me) {
      rec.count = saved;
    } else if (rec.owner == nullptr) {
      rec.owner = me;
      rec.count = saved;
      TrackMonitorKeyLocked(me, self);
    } else {
      rec.entry_waiters.push_back(me);
      TrackMonitorKeyLocked(me, self);
      me->wait_state.store(1, std::memory_order_release);
      auto reacquire_pred = [](void* raw) -> bool {
        auto* pair = static_cast<std::pair<MonitorRec*, VmThreadContext*>*>(raw);
        return pair->first->owner == pair->second;
      };
      std::pair<MonitorRec*, VmThreadContext*> pa{&rec, me};
      bool cancelled = false;
      while (rec.owner != me) {
        if (rec.owner == nullptr && rec.count == 0) {
          rec.entry_waiters.remove(me);
          rec.owner = me;
          rec.count = 1;
          break;
        }
        if (GuestCancelledFor(&state)) {
          cancelled = true;
          break;
        }
        int w = WaitCtxLocked(lock, me, -1, reacquire_pred, &pa, /*allow_cancel=*/true);
        if (w == -1) {
          cancelled = true;
          break;
        }
      }
      if (cancelled) {
        if (rec.owner == me) {
          rec.owner = nullptr;
          rec.count = 0;
          VmThreadContext* granted = GrantEntryWaiterLocked(rec);
          if (granted != nullptr) granted->cv.notify_all();
        } else {
          rec.entry_waiters.remove(me);
        }
        me->wait_state.store(0, std::memory_order_release);
        lock.unlock();
        if (!state.HasPendingException()) {
          state.ThrowNew("Ljava/lang/ThreadDeath;", "guest execution cancelled");
        }
        *ok = false;
        return Value{};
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
      rec.wait_waiters.pop_front();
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
      rec.wait_waiters.TakeAll(notified);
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
  if (!::nestvm::runtime::VerboseDiagnosticsEnabled()) return;
  VmThreadContext* me = CurrentCtx();
  if (me == nullptr || me->exec_ctx == nullptr) return;
  const std::vector<Frame*>& frames = me->exec_ctx->frame_stack;
  int idx = 0;
  for (auto it = frames.rbegin(); it != frames.rend() && idx < 28; ++it) {
    const Frame* f = *it;
    if (f == nullptr || f->method == nullptr) continue;
    const VMethod* m = f->method;
    __android_log_print(ANDROID_LOG_INFO, "NestVmStack", "%s #%d %s.%s", tag, idx++,
                        m->declaring != nullptr ? m->declaring->descriptor.c_str() : "?",
                        m->name.c_str());
  }
}

void DumpAllGuestThreadStacksForDiag(const char* tag) {
#if defined(__ANDROID__)
  char filter_buf[PROP_VALUE_MAX] = {0};
  int filter_host_tid = 0;
  if (__system_property_get("debug.nestvm.dumptid", filter_buf) > 0) {
    filter_host_tid = atoi(filter_buf);
  }
  // 持有线程表锁遍历，避免快照中的裸指针在线程退出后悬空。
  {
  std::lock_guard<std::mutex> stack_lock(g_thread_mu);
  for (VmThreadContext* c : g_all_ctxs) {
    if (c == nullptr || c->exec_ctx == nullptr) continue;
    if (filter_host_tid > 0 && c->host_tid.load() != filter_host_tid) continue;
    const int wait = c->wait_state.load(std::memory_order_relaxed);
    const int depth = c->exec_ctx->interpreter_depth.load(std::memory_order_relaxed);
    __android_log_print(ANDROID_LOG_INFO, "NestVmStack",
                        "%s tid=%lld host_tid=%d wait=%d depth=%d completed=%d", tag,
                        static_cast<long long>(c->tid), c->host_tid.load(), wait, depth,
                        c->completed.load() ? 1 : 0);
    // 运行中的线程通过解释器维护的无锁 sample_methods 快照打印调用栈，
    // 不直接读可变的 frame_stack。
    const uint32_t sample_depth =
        c->exec_ctx->sample_depth.load(std::memory_order_acquire);
    if (wait == 0 && sample_depth > 0) {
      const uint32_t depth_clamped =
          sample_depth > ExecutionContext::kSampleStackMax
              ? ExecutionContext::kSampleStackMax
              : sample_depth;
      const uint32_t shown = depth_clamped > 18 ? 18 : depth_clamped;
      for (uint32_t i = 0; i < shown; ++i) {
        const VMethod* m = c->exec_ctx->sample_methods[depth_clamped - 1 - i].load(
            std::memory_order_acquire);
        if (m == nullptr) continue;
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmStack", "%s   #%u %s.%s", tag, i,
            m->declaring != nullptr ? m->declaring->descriptor.c_str() : "?",
            m->name.c_str());
      }
    }
    // 阻塞/等待线程的栈帧不会再变更，可直接读取 frame_stack。
    if (wait == 0 && sample_depth > 0) continue;
    const std::vector<Frame*>& frames = c->exec_ctx->frame_stack;
    int idx = 0;
    for (auto it = frames.rbegin(); it != frames.rend() && idx < 16; ++it) {
      const Frame* f = *it;
      if (f == nullptr || f->method == nullptr) continue;
      const VMethod* m = f->method;
      __android_log_print(ANDROID_LOG_INFO, "NestVmStack", "%s   #%d %s.%s", tag, idx++,
                          m->declaring != nullptr ? m->declaring->descriptor.c_str() : "?",
                          m->name.c_str());
    }
  }
  }
  if (filter_host_tid > 0) return;
  // monitor 表快照：定位「谁持有、谁在等」，用于诊断 guest 侧整体死锁。
  // 只打印指针与线程号，不解引用 rec.klass（Message.obtain 快路径把 VClass* 当
  // ObjHeader* 用，rec.klass 可能是 VClass 内存的原始读数，解引用会崩）。
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    // 先打印有等待者的监视器（真正的争用点），再打印其余被持有的监视器。
    // 早先的单一 48 条上限会把争用最严重的表项截掉（busy=49 时恰好丢 1 条）。
    int busy_total = 0;
    int contended = 0;
    int printed = 0;
    int skipped = 0;
    for (int pass = 0; pass < 2; ++pass) {
      for (const auto& kv : g_monitors) {
        const MonitorRec& rec = kv.second;
        const bool has_waiters = !rec.entry_waiters.empty() || !rec.wait_waiters.empty();
        const bool busy = rec.owner != nullptr || rec.count != 0 || has_waiters;
        if (!busy) continue;
        if ((pass == 0) != has_waiters) continue;
        ++busy_total;
        if (has_waiters) ++contended;
        if (printed >= 512) {
          ++skipped;
          continue;
        }
        ++printed;
        std::string entry;
        if (rec.entry_waiters.q != nullptr) {
          for (VmThreadContext* w : *rec.entry_waiters.q) {
            if (w == nullptr) continue;
            entry += " " + std::to_string(static_cast<long long>(w->tid));
          }
        }
        std::string objw;
        if (rec.wait_waiters.q != nullptr) {
          for (VmThreadContext* w : *rec.wait_waiters.q) {
            if (w == nullptr) continue;
            objw += " " + std::to_string(static_cast<long long>(w->tid));
          }
        }
        __android_log_print(ANDROID_LOG_INFO, "NestVmStack",
                            "%s monitor obj=%p klass=%p session=%p owner=%lld owner_host=%d "
                            "owner_done=%d owner_wait=%d count=%u entry=[%s] wait=[%s]",
                            tag, reinterpret_cast<void*>(kv.first),
                            reinterpret_cast<void*>(rec.klass),
                            reinterpret_cast<void*>(rec.session),
                            rec.owner != nullptr ? static_cast<long long>(rec.owner->tid) : -1LL,
                            rec.owner != nullptr ? rec.owner->host_tid.load() : 0,
                            rec.owner != nullptr && rec.owner->completed.load() ? 1 : 0,
                            rec.owner != nullptr ? rec.owner->wait_state.load() : -1,
                            rec.count, entry.c_str(), objw.c_str());
      }
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmStack",
                        "%s monitors busy=%d contended=%d skipped=%d total=%zu", tag, busy_total,
                        contended, skipped, g_monitors.size());
  }
#else
  (void)tag;
#endif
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
  if (me != nullptr) me->used_monitors.store(true, std::memory_order_relaxed);
  std::unique_lock<std::mutex> lock(g_thread_mu);
  for (;;) {
    MonitorRec& rec = GetMonitorLocked(obj);
    if (me != nullptr && rec.owner == me) {
      rec.count += 1;
      return;
    }
    // 空闲判定必须同时看 count：owner==nullptr 也可能是无上下文线程持有
    // （owner 为 null、count>0），不能把它当成空闲抢走。
    if (rec.owner == nullptr && rec.count == 0) {
      rec.owner = me;
      rec.count = 1;
      TrackMonitorKeyLocked(me, obj);
      return;
    }
    if (me == nullptr) {
      // 宿主直调（无线程上下文）兼容路径：必须排队等空，绝不能清空/抢占
      // 已有 owner（否则原 owner 退出时必抛 IllegalMonitorStateException）。
      // 正常 JNI/解释器入口都已保证有上下文，这里仅作最后兜底。
      lock.unlock();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      lock.lock();
      continue;
    }
    if (GuestCancelledFor(&state)) {
      lock.unlock();
      if (!state.HasPendingException()) {
        state.ThrowNew("Ljava/lang/ThreadDeath;", "guest execution cancelled");
      }
      return;
    }
    rec.entry_waiters.push_back(me);
    TrackMonitorKeyLocked(me, obj);
    me->wait_state.store(1, std::memory_order_release);
    // monitor-enter 等待本身不能被 interrupt 打断；但会话收卷时必须能脱离等待，
    // 否则互相等待的线程会形成永不退出的死锁，旧会话线程/内存无法回收。
    while (rec.owner != me) {
      if (rec.owner == nullptr && rec.count == 0) {
        rec.entry_waiters.remove(me);
        rec.owner = me;
        rec.count = 1;
        break;
      }
      if (GuestCancelledFor(&state)) {
        rec.entry_waiters.remove(me);
        me->wait_state.store(0, std::memory_order_release);
        lock.unlock();
        if (!state.HasPendingException()) {
          state.ThrowNew("Ljava/lang/ThreadDeath;", "guest execution cancelled");
        }
        return;
      }
      auto pred = [](void* raw) -> bool {
        auto* pair = static_cast<std::pair<MonitorRec*, VmThreadContext*>*>(raw);
        return pair->first->owner == pair->second;
      };
      std::pair<MonitorRec*, VmThreadContext*> pa{&rec, me};
      int w = WaitCtxLocked(lock, me, -1, pred, &pa, /*allow_cancel=*/true);
      if (w == -1) {
        if (rec.owner == me) {
          rec.owner = nullptr;
          rec.count = 0;
          VmThreadContext* granted = GrantEntryWaiterLocked(rec);
          if (granted != nullptr) granted->cv.notify_all();
        } else {
          rec.entry_waiters.remove(me);
        }
        me->wait_state.store(0, std::memory_order_release);
        lock.unlock();
        if (!state.HasPendingException()) {
          state.ThrowNew("Ljava/lang/ThreadDeath;", "guest execution cancelled");
        }
        return;
      }
    }
    me->wait_state.store(0, std::memory_order_release);
    return;
  }
}

bool MonitorExitImpl(VMState& state, ObjHeader* obj) {
  VmThreadContext* me = CurrentCtx();
  VmThreadContext* granted = nullptr;
  bool not_owner = false;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    MonitorRec& rec = GetMonitorLocked(obj);
    if (rec.owner != me || rec.count == 0) {
      // 收卷时线程在 ThreadDeath 展开路径上执行 finally 的 monitorexit：
      // 对应 monitor-enter 可能因取消未成功或已由线程收尾释放，放过这次释放，
      // 避免异常处理器里再抛 IllegalMonitorStateException 掩盖 ThreadDeath。
      if (me != nullptr && GuestCancelledFor(&state)) return true;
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
  SessionThreadState* session = CurrentSessionOf();
  copy = session != nullptr ? session->run_error : g_legacy_run_error;
  return copy.c_str();
}

namespace {

// 会话收尾：只回收本 VMState 的执行上下文/线程登记/会话 side-table，
// 不触碰同进程内其他 AppProcess 会话（多会话常驻）。
void FinalizeSessionState(VMState& state, SessionThreadState* session) {
  std::vector<VmThreadContext*> owned;
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    for (VmThreadContext* c : g_all_ctxs) {
      if (c->state == &state) owned.push_back(c);
    }
    for (VmThreadContext* c : owned) {
      auto bit = g_ctx_by_thread.begin();
      while (bit != g_ctx_by_thread.end()) {
        if (bit->second == c) bit = g_ctx_by_thread.erase(bit); else ++bit;
      }
      auto vit = std::find(g_all_ctxs.begin(), g_all_ctxs.end(), c);
      if (vit != g_all_ctxs.end()) g_all_ctxs.erase(vit);
      c->exec_ctx = nullptr;
      c->in_guest.store(false, std::memory_order_release);
      c->state = nullptr;
      c->session_generation = 0;
      c->completed.store(true, std::memory_order_release);
      c->stack_low.store(0, std::memory_order_release);
      c->stack_high.store(0, std::memory_order_release);
    }
    for (auto it = g_monitors.begin(); it != g_monitors.end();) {
      if (it->second.session == &state) it = g_monitors.erase(it); else ++it;
    }
  }
  ResetExecutionContexts(&state);
  // 清掉 framework 层按会话缓存的原始 VObject*（Context 资源/AssetManager/PMS/
  // 提供者/弹层/Intent 身份/Unsafe updater 等）：下一会话是新 Heap 新 linker，
  // 任何残留都会把旧堆指针交给 guest，表现为二次进入时崩溃或字段错乱。
  nestvm::runtime::ResetFrameworkSessionState(&state);
  nestvm::runtime::ResetFieldUpdaterSessionCache();
  nestvm::runtime::ResetFailedClinitTable();
  nestvm::runtime::ResetProxySessionCaches();
  nestvm::runtime::ResetHostSqliteSession();
  state.frame_stack.clear();
  state.last_throw_backtrace.clear();
  SetSessionSuspendedFlag(&state, false);
  state.session_stop_requested.store(false, std::memory_order_release);
  if (session != nullptr) {
    session->in_guest_main.store(false, std::memory_order_release);
    session->main_done.store(false, std::memory_order_release);
    session->main_ctx.store(nullptr, std::memory_order_release);
    session->main_host_tid.store(0, std::memory_order_release);
    session->main_logical_nice_valid.store(false, std::memory_order_release);
  }
  state.session_thread_state = nullptr;
  EraseSessionDataFor(&state);
}

}  // namespace

bool RunGuestMainImpl(VMState& state, GuestMainFn fn, void* arg) {
  SetCurrentVMStateForExecution(&state);
  {
    SessionThreadState* existing = SessionOf(&state);
    if (existing != nullptr && existing->in_guest_main.load(std::memory_order_acquire)) {
      // 嵌套调用（guest 线程内再次 RunGuestMain）：直接在当前线程执行。
      // 不能递增会话代次，否则会把当前会话活跃线程/懒挂接上下文全部判成陈旧。
      bool ok = fn != nullptr && fn(state, arg);
      return ok;
    }
  }
  // 新会话开始：清理同一 VMState 地址可能残留的旧侧表，并单调递增代次
  // （VMState 位于调用栈上，跨会话地址可能复用，不能只比 state 指针）。
  state.session_thread_state = nullptr;
  EraseSessionDataFor(&state);
  SessionThreadState& session = SessionDataFor<SessionThreadState>(&state);
  state.session_thread_state = &session;
  session.in_guest_main.store(true, std::memory_order_release);
  session.main_done.store(false, std::memory_order_release);
  session.main_ctx.store(nullptr, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    session.run_error.clear();
    g_legacy_run_error.clear();
  }
  state.session_generation = g_generation_counter.fetch_add(1, std::memory_order_acq_rel) + 1;
  SetSessionSuspendedFlag(&state, false);
  state.session_stop_requested.store(false, std::memory_order_release);
  EnsureOomReserve(state);
  TlsResetWaiters();

  // 全局栈根提供者 + GC STW 屏障接缝（按当前 VMState 过滤会话；保持安装，
  // 避免多会话下某会话退出时把其他会话的 GC 钩子摘掉）。
  mem::SetGlobalStackProvider(&VmStackProvider, nullptr);
  gc::SetGcStwHooks(&BeginGcStw, &EndGcStw);

  auto* payload = new MainPayload();
  payload->state = &state;
  payload->fn = fn;
  payload->arg = arg;
  const long long budget_ms = g_guest_run_budget_ms.load();
  if (!StartDetachedThread(&MainThreadEntry, payload, kGuestStackBytes)) {
    delete payload;
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      session.run_error = "failed to create main OS thread";
    }
    FinalizeSessionState(state, &session);
    SetCurrentVMStateForExecution(nullptr);
    return false;
  }
  bool finished = false;
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "wait_payload host_tid=%d budget_ms=%lld", (int)::gettid(),
                      budget_ms);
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
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "payload_done host_tid=%d finished=%d ok=%d", (int)::gettid(),
                      (int)finished, (int)ok);
  if (!finished) {
    state.execution_cancel_requested.store(true, std::memory_order_release);
    ::nestvm::runtime::MarkGuestExecutionCancelPending();
    NotifySessionWaiting(&state);
    // 给被取消的线程一点时间退出解释器；随后仍按超时归因返回。
    {
      std::unique_lock<std::mutex> lock(payload->mu);
      payload->cv.wait_for(lock, std::chrono::milliseconds(100),
                           [&] { return payload->done; });
    }
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      session.run_error = "scheduler budget " + std::to_string(budget_ms) +
                          "ms exceeded (guest run abandoned mid-flight), guest frame depth at abandon=" +
                          std::to_string(state.frame_stack.size());
    }
    ok = false;
  } else if (!ok) {
    std::lock_guard<std::mutex> lock(g_thread_mu);
    if (session.run_error.empty()) {
      session.run_error = "guest main entry failed";
    }
  }
  // 协作停止残留的 daemon 线程并等待其宿主 OS 线程真正退出，再释放执行上下文；
  // 否则仍在解释器栈上的线程会因为执行上下文被清空/GC 栈根消失而崩溃。
  // 只等待本会话的线程（其他 AppProcess 会话继续常驻）。
  {
    const bool prev_cancel =
        state.execution_cancel_requested.exchange(true, std::memory_order_acq_rel);
    ::nestvm::runtime::MarkGuestExecutionCancelPending();
    NotifySessionWaiting(&state);
    if (NestVmGuestExecutionCancelNotify != nullptr) {
      NestVmGuestExecutionCancelNotify();
    }
    if (NestVmNativeSessionCancelForState != nullptr) {
      NestVmNativeSessionCancelForState(&state);
    }
    const auto drain_start = std::chrono::steady_clock::now();
    int drain_ticks = 0;
    int drain_pending = 0;
    std::unique_lock<std::mutex> drain_lock(g_thread_mu);
    for (;;) {
      bool pending = false;
      int pending_count = 0;
      for (VmThreadContext* c : g_all_ctxs) {
        if (c->state != &state) continue;
        if (c->native_attached.load(std::memory_order_acquire)) {
          // 懒挂接宿主线程不随会话退出：只等它离开 guest Java 调用栈。
          if (c->in_guest.load(std::memory_order_acquire)) {
            pending = true;
            ++pending_count;
          }
          continue;
        }
        if (c->started.load(std::memory_order_acquire) &&
            !c->host_exited.load(std::memory_order_acquire)) {
          pending = true;
          ++pending_count;
        }
      }
      if (!pending) break;
      drain_pending = pending_count;
      // 新进入阻塞原语的残留线程可能错过首次通知：每 ~500ms 重新广播一次。
      if ((++drain_ticks % 50) == 0 && NestVmGuestExecutionCancelNotify != nullptr) {
        NestVmGuestExecutionCancelNotify();
      }
      if ((drain_ticks % 200) == 100) {
        int logged = 0;
        for (VmThreadContext* c : g_all_ctxs) {
          if (c->state != &state || logged >= 16) continue;
          const bool live = c->native_attached.load(std::memory_order_acquire)
              ? c->in_guest.load(std::memory_order_acquire)
              : (c->started.load(std::memory_order_acquire) &&
                 !c->host_exited.load(std::memory_order_acquire));
          if (!live) continue;
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmThreadDrain",
              "pending tid=%lld host_tid=%d name=%s main=%d attached=%d in_guest=%d "
              "started=%d host_exited=%d completed=%d",
              (long long)c->tid, c->host_tid.load(std::memory_order_relaxed),
              c->java_name.c_str(), (int)c->is_main,
              (int)c->native_attached.load(std::memory_order_relaxed),
              (int)c->in_guest.load(std::memory_order_relaxed),
              (int)c->started.load(std::memory_order_relaxed),
              (int)c->host_exited.load(std::memory_order_relaxed),
              (int)c->completed.load(std::memory_order_relaxed));
          ++logged;
        }
      }
      g_main_wait_cv.wait_for(drain_lock, std::chrono::milliseconds(10));
    }
    const long long drain_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - drain_start)
            .count();
    __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                        "guest_threads_drained waited_ms=%lld last_pending=%d",
                        drain_ms, drain_pending);
    state.execution_cancel_requested.store(prev_cancel, std::memory_order_release);
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "run_guest_main_return host_tid=%d ok=%d", (int)::gettid(),
                      (int)ok);
  FinalizeSessionState(state, &session);
  SetCurrentVMStateForExecution(nullptr);
  std::lock_guard<std::mutex> lock(payload->mu);
  // payload 可能仍被超时线程使用（极少数），交给进程生命周期管理。
  (void)payload;
  return ok;
}

void GuestRuntimeReset(VMState* state) {
  TlsResetWaiters();
  if (state == nullptr) {
    g_generation_counter.fetch_add(1, std::memory_order_acq_rel);
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      for (VmThreadContext* c : g_all_ctxs) {
        c->exec_ctx = nullptr;
        c->session_generation = 0;
        c->state = nullptr;
        c->completed.store(true, std::memory_order_release);
      }
      g_ctx_by_thread.clear();
      g_monitors.clear();
      g_all_ctxs.clear();
    }
    ResetExecutionContexts();
    g_legacy_stop_requested.store(false, std::memory_order_release);
    nestvm::runtime::ResetFrameworkSessionState(nullptr);
    nestvm::runtime::ResetFieldUpdaterSessionCache();
    nestvm::runtime::ResetFailedClinitTable();
    nestvm::runtime::ResetProxySessionCaches();
    nestvm::runtime::ResetHostSqliteSession();
    return;
  }
  if (state->session_thread_state == nullptr) {
    // RunGuestMainImpl 已收尾并清空会话线程状态（或该 VMState 只做过诊断直调）：
    // 幂等清理本会话 side-table，不再重复走框架 reset（ResetHostSqliteSession 等
    // 会误把其他后台会话的数据/请求当作本会话收尾对象）。
    scope::ScopedHostVMState scope_bind(state);
    EraseSessionDataFor(state);
    return;
  }
  state->session_generation = g_generation_counter.fetch_add(1, std::memory_order_acq_rel) + 1;
  {
    scope::ScopedHostVMState scope_bind(state);
    {
      std::lock_guard<std::mutex> lock(g_thread_mu);
      std::vector<VmThreadContext*> owned;
      for (VmThreadContext* c : g_all_ctxs) {
        if (c->state == state) owned.push_back(c);
      }
      for (VmThreadContext* c : owned) {
        auto bit = g_ctx_by_thread.begin();
        while (bit != g_ctx_by_thread.end()) {
          if (bit->second == c) bit = g_ctx_by_thread.erase(bit); else ++bit;
        }
        auto vit = std::find(g_all_ctxs.begin(), g_all_ctxs.end(), c);
        if (vit != g_all_ctxs.end()) g_all_ctxs.erase(vit);
        c->exec_ctx = nullptr;
        c->session_generation = 0;
        c->state = nullptr;
        c->completed.store(true, std::memory_order_release);
      }
      for (auto it = g_monitors.begin(); it != g_monitors.end();) {
        if (it->second.session == state) it = g_monitors.erase(it); else ++it;
      }
    }
    ResetExecutionContexts(state);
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
    state->guest.looper.main_thread = nullptr;
    SetSessionSuspendedFlag(state, false);
    state->session_stop_requested.store(false, std::memory_order_release);
    nestvm::runtime::ResetFrameworkSessionState(state);
    nestvm::runtime::ResetFieldUpdaterSessionCache();
    nestvm::runtime::ResetFailedClinitTable();
    nestvm::runtime::ResetProxySessionCaches();
    nestvm::runtime::ResetHostSqliteSession();
    state->session_thread_state = nullptr;
    EraseSessionDataFor(state);
  }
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
  SessionThreadState* session = SessionOf(&state);
  VmThreadContext* running_main = session != nullptr
      ? session->main_ctx.load(std::memory_order_acquire)
      : nullptr;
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

Value RefQueueRemoveBlocking(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  int64_t millis = 0;
  if (n > 0) {
    millis = args[0].l;
    if (millis < 0) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Negative timeout value");
      *ok = false;
      return Value{};
    }
  }
  VmThreadContext* me = RequireGuestThread(state, ok);
  if (me == nullptr) return Value{};
  std::unique_lock<std::mutex> lock(g_thread_mu);
  if (me->interrupted.load(std::memory_order_acquire)) {
    me->interrupted.store(false, std::memory_order_release);
    lock.unlock();
    state.ThrowNew("Ljava/lang/InterruptedException;", "thread interrupted");
    *ok = false;
    return Value{};
  }
  // 本 VM 不运行引用处理线程，也没有引用入队；对齐真实 ReferenceQueue.remove
  // 的阻塞语义：无超时一直等待直到被中断/VM 收卷，定时版本超时返回 null。
  long long deadline = millis == 0 ? -1 : NowSteadyMs() + millis;
  me->wait_state.store(millis == 0 ? 2 : 3, std::memory_order_release);
  WaitCtxLocked(lock, me, deadline, &PredInterrupted, me);
  me->wait_state.store(0, std::memory_order_release);
  const bool interrupted = me->interrupted.load(std::memory_order_acquire);
  if (interrupted) {
    me->interrupted.store(false, std::memory_order_release);
    lock.unlock();
    state.ThrowNew("Ljava/lang/InterruptedException;", "thread interrupted");
    *ok = false;
    return Value{};
  }
  lock.unlock();
  return Value{};  // timeout / VM 收卷：返回 null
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

Value VmThreadSetPriority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* thread = ThreadArg(args, n, 0);
  if (thread == nullptr || n < 2) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread");
    *ok = false;
    return Value{};
  }
  int priority = static_cast<int>(args[1].i);
  if (priority < 1) priority = 1;
  if (priority > 10) priority = 10;
  VmThreadContext* ctx = EnsureCtx(state, thread);
  if (ctx == nullptr) {
    *ok = true;
    return Value{};
  }
  ctx->java_priority.store(priority, std::memory_order_release);
  if (ctx->started.load(std::memory_order_acquire) &&
      !ctx->completed.load(std::memory_order_acquire)) {
    if (ctx->is_main) {
      SetGuestMainThreadNice(state, JavaPriorityToNice(priority));
    } else {
      const int host_tid = ctx->host_tid.load(std::memory_order_acquire);
      if (host_tid > 0) {
        ::setpriority(PRIO_PROCESS, host_tid, JavaPriorityToNice(priority));
      }
    }
  }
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
  if (state.HasPendingException()) *ok = false;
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

}  // namespace nestvm::runtime

// guest 原生 pthread carrier 退出时回调（nativevm/vm_thread.cc 弱引用）。
// 解除该 OS 线程通过 lazy 挂接建立的 VmThreadContext / JNIEnv。
extern "C" void NestVmGuestThreadCarrierExit() {
  nestvm::runtime::GuestThreadDetachLazyCurrentThread();
}

namespace nestvm::runtime {
// 临时诊断：debug.nestvm.dumpall=1 时每 3s 打印一次全部 guest 线程栈。
// 临时诊断：由解释器热路径按需触发全量 guest 线程栈转储，
// 避免依赖注册阶段的初始化时序。
void MaybePeriodicAllThreadDumpDiag() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.dumpall", value) > 0 &&
           value[0] == '1';
  }();
  if (!enabled) return;
  static std::mutex diag_mu;
  std::unique_lock<std::mutex> lock(diag_mu, std::try_to_lock);
  if (!lock.owns_lock()) return;
  static auto last = std::chrono::steady_clock::now() - std::chrono::seconds(3);
  const auto now = std::chrono::steady_clock::now();
  if (now - last < std::chrono::seconds(1)) return;
  last = now;
  DumpAllGuestThreadStacksForDiag("dumpall");
#endif
}

void MaybeStartAllThreadDumpDiag() {
#if defined(__ANDROID__)
  char value[PROP_VALUE_MAX] = {0};
  if (__system_property_get("debug.nestvm.dumpall", value) <= 0 || value[0] != '1') return;
  static std::once_flag once;
  std::call_once(once, [] {
    std::thread([] {
      for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        DumpAllGuestThreadStacksForDiag("dumpall");
      }
    }).detach();
  });
#endif
}
}  // namespace nestvm::runtime
