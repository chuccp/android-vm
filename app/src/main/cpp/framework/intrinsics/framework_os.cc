// android.os 消息循环 VM 后端（VmLooper 身份/时钟/泵步进）+
// Process/UserHandle + android.system.Os + SystemClock。Looper/Handler/
// Message/MessageQueue/HandlerThread 的公开状态由 runtime-lib Java 持有。
//
// 【GMP 多 Carrier】本文件内的 uptime 基准（g_uptime_anchor_us）已由
// thread_local 改为进程级共享：假定同一进程同一时刻只有一个活跃 VM 会话
// （AppProcessManager 只有单个 active_id_），各 Carrier 线程读到同一基准。
// 读写由 g_ctx_state_mutex 保护（声明见 framework/intrinsics/framework_api/misc.h）。

#include "runtime_lib/diag_log.h"
#include "diagnostics/device_exam/device_exam_api.h"
#include "core/event_loop.h"
#include "core/thread_runtime.h"
#include "core/session_hooks.h"
#include "framework/intrinsics/framework_builtins.h"
#include "core/session_data.h"
#include "core/scope_state.h"

#include <unistd.h>
#include <sys/resource.h>
#include <sys/syscall.h>

#if defined(__linux__)
#include <sys/epoll.h>
#include <sys/eventfd.h>
#endif

#if defined(__ANDROID__)
#include <android/log.h>
#else
// Host-side fallback for android.util.Log priority constants used by the
// app-mode guest runtime. __android_log_print itself is already guarded out.
constexpr int ANDROID_LOG_VERBOSE = 2;
constexpr int ANDROID_LOG_DEBUG = 3;
constexpr int ANDROID_LOG_INFO = 4;
constexpr int ANDROID_LOG_WARN = 5;
constexpr int ANDROID_LOG_ERROR = 6;
constexpr int ANDROID_LOG_FATAL = 7;
#endif

#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/mman.h>
#include <sys/utsname.h>

#include <atomic>

// 仅标记「当前宿主线程正由消息泵驱动其 guest Looper」（per-thread：其他 guest 线程
// 在消息派发期间启动时不得被误判为泵重入，否则新线程的 Looper.loop 会立即退出）。
static thread_local bool g_looper_pumping_this_thread = false;
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "core/builtins.h"
#include "core/exception.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/lib_object_factory.h"
#include "framework/intrinsics/framework_api/app.h"
#include "framework/intrinsics/framework_api/os.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "core/builtins_api/common.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/unsafe.h"
#include "core/builtins_io_internal.h"
#include "core/builtins_api/io.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

namespace nestvm::runtime {
using object_access::FindInstanceField;
using object_access::GetArrRef;
using object_access::GetIField;
using object_access::GetLField;
using object_access::GetRefField;
using object_access::SetArrRef;
using object_access::SetIField;
using object_access::SetLField;
using object_access::SetRefField;


// ---- 宽字段槽（J） ----
namespace {
std::string ProjectVmPath(const std::string& path) {
  std::string projected = path;
  const uint32_t guest_pid = GetContextProcessPid();
  if (guest_pid != 0) {
    const std::string pid_prefix = "/proc/" + std::to_string(guest_pid);
    if (projected == pid_prefix) {
      projected = "/proc/self";
    } else if (projected.rfind(pid_prefix + "/", 0) == 0) {
      projected = "/proc/self" + projected.substr(pid_prefix.size());
    }
  }
  if (projected.rfind("/proc/", 0) != 0) {
    projected = VmPathToHost(projected);
  }
  if (projected.rfind("/sdcard/", 0) == 0) {
    projected = "/storage/emulated/0/" + projected.substr(8);
  }
  return projected;
}

// SystemClock.uptimeMillis 基准（真实时钟，自首次取用；注册时复位）
}  // namespace

namespace {
int64_t UptimeNowMs() {
  uint64_t us = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
  uint64_t anchor = 0;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    if (g_uptime_anchor_us == 0 || us < g_uptime_anchor_us) g_uptime_anchor_us = us;
    anchor = g_uptime_anchor_us;
  }
  return static_cast<int64_t>((us - anchor) / 1000);
}

// ---- 消息循环 VM 侧状态（RegisterFrameworkBuiltins 复位；非移动 GC 下裸指针安全） ----
// 线程模型（用户确认）：执行 = 单线程 + 协程（消息泵驱动，正确性优先）；
// 但 Looper 一律按【线程身份】key 化——myLooper/prepare/Handler 默认绑定走
// Thread*->Looper* 身份查找，每个 Looper 有自己的 MessageQueue（无全局单例队列）。
// 动态线程（GuestTask 1:1、Carrier 池扩容）就绪：新线程=新身份键，语义不变。
}  // namespace
// 泵收敛上限（单次 PumpQueues 的 dispatch 条数；M4.3 消息泵无界排空的收敛边界）：
// 应用层重试循环（zonfig 配置 fetch 退避重试 = dispatch 内再 postDelayed 重投）
// 会让"排空至空"永不终止——单次泵按条数封顶后返回（剩余消息留在队列，下个泵点/
// 下一阶段继续），既保证 postDelayed(Runnable, 0/小延迟) 必达，又保证阶段推进
// 有界。量级 = 合法启动链（数十~数百条）之上留足余量；非特判，通用收敛口径。
namespace {
constexpr size_t kPumpDispatchLimit = 1024;

// Message 池（AOSP sPool 语义：单链经 next 字段、MAX_POOL_SIZE=50、recycleUnchecked
// 收池 / obtain 复用）。同 state.guest.looper.loopers 口径：非移动 GC 下裸指针安全。
}  // namespace
namespace {
constexpr int32_t kMsgPoolMax = 50;

// 对象字段布局（8 字节槽；注册区手工布局与此一致）
constexpr uint32_t kMsgWhat = 0;
constexpr uint32_t kMsgArg1 = 8;
constexpr uint32_t kMsgArg2 = 16;
constexpr uint32_t kMsgObj = 24;
constexpr uint32_t kMsgTarget = 32;
constexpr uint32_t kMsgCallback = 40;
constexpr uint32_t kMsgWhen = 48;
constexpr uint32_t kMsgNext = 56;
constexpr uint32_t kMsgFlags = 64;  // AOSP flags（int 槽）：IN_USE/ASYNCHRONOUS/REMOVED
constexpr uint32_t kMsgData = 72;   // AOSP mData（Bundle 引用；lib 缝，§31.7 B 档）
constexpr uint32_t kMsgSize = 80;   // Message 实例字段区总字节
// AOSP Message flags 位（FLAG_IN_USE：入队置位、obtain 清零、池内保持置位防误用；
// FLAG_ASYNCHRONOUS：异步消息（同步屏障后置）；FLAG_REMOVED：摘除标记）
constexpr int32_t kFlagInUse = 1 << 0;
constexpr int32_t kFlagAsynchronous = 1 << 1;
constexpr int32_t kFlagRemoved = 1 << 2;
constexpr uint32_t kMqMessages = 0;
constexpr uint32_t kMqQuitting = 8;
constexpr uint32_t kMqIdleHandlers = 16;  // [Landroid/os/MessageQueue$IdleHandler;（懒建）
constexpr uint32_t kMqIdleCount = 24;     // I：有效 idle handler 数（数组前缀）
constexpr uint32_t kLooperQueue = 0;
constexpr uint32_t kLooperThread = 8;
constexpr uint32_t kHandlerLooper = 0;
constexpr uint32_t kHandlerQueue = 8;
constexpr uint32_t kHandlerCallback = 16;

VObject* MsgNext(VObject* m) {
  return reinterpret_cast<VObject*>(GetRefField(m, kMsgNext));
}

void MsgSetNext(VObject* m, VObject* n) {
  SetRefField(m, kMsgNext, reinterpret_cast<ObjHeader*>(n));
}

void MsgReset(VObject* msg) {
  // obtain/构造语义：字段全零含 flags（AOSP obtain(): m.flags = 0——仅 obtain/
  // new Message 后可改写内容）
  std::memset(msg->field_data(), 0, kMsgSize);
}

// AOSP Message.clear()：字段清零 + flags=FLAG_IN_USE（池内哨兵：防 recycle 后误用）
void MsgClear(VObject* msg) {
  std::memset(msg->field_data(), 0, kMsgSize);
  SetIField(msg, kMsgFlags, kFlagInUse);
}

// AOSP recycleUnchecked：clear + 收池（内部回收面：泵 dispatch 后/摘除/quit 清队）。
// 不查 in-use（查面在公开 recycle()）。
void MsgRecycleUnchecked(VMState& state, VObject* msg) {
  if (msg == nullptr) return;
  MsgClear(msg);
  if (state.guest.looper.message_pool_size < kMsgPoolMax) {
    MsgSetNext(msg, state.guest.looper.message_pool);
    state.guest.looper.message_pool = msg;
    state.guest.looper.message_pool_size++;
    if (state.heap != nullptr) state.heap->Pin(msg);
  }
}

// 稳定按 when 升序插入（AOSP enqueueMessage 排序语义；同 when 追加其后）。
// 入队即 markInUse（AOSP：FLAG_IN_USE 置位至投递后回收，公开 recycle() 视为在用）。
void QueueInsert(VObject* q, VObject* msg, int64_t when) {
  SetLField(msg, kMsgWhen, when);
  MsgSetNext(msg, nullptr);
  SetIField(msg, kMsgFlags, GetIField(msg, kMsgFlags) | kFlagInUse);
  VObject* head = reinterpret_cast<VObject*>(GetRefField(q, kMqMessages));
  if (head == nullptr) {
    SetRefField(q, kMqMessages, reinterpret_cast<ObjHeader*>(msg));
    GuestEventLoopWake();
    return;
  }
  VObject* prev = nullptr;
  VObject* cur = head;
  while (cur != nullptr && GetLField(cur, kMsgWhen) <= when) {
    prev = cur;
    cur = MsgNext(cur);
  }
  MsgSetNext(msg, cur);
  if (prev == nullptr) {
    SetRefField(q, kMqMessages, reinterpret_cast<ObjHeader*>(msg));
  } else {
    MsgSetNext(prev, msg);
  }
  GuestEventLoopWake();
}

// sendMessageAtFrontOfQueue 语义：绝对队头（when=0）
void QueueInsertFront(VObject* q, VObject* msg) {
  SetLField(msg, kMsgWhen, 0);
  SetIField(msg, kMsgFlags, GetIField(msg, kMsgFlags) | kFlagInUse);  // AOSP markInUse
  VObject* head = reinterpret_cast<VObject*>(GetRefField(q, kMqMessages));
  MsgSetNext(msg, head);
  SetRefField(q, kMqMessages, reinterpret_cast<ObjHeader*>(msg));
  GuestEventLoopWake();
}

// MessageQueue.next() 核心：队头出队。when=0 / <=now 立即；未来消息按虚拟
// 时间推进出队（"空等到下一 when" 的单线程投影）；空队列先走 AOSP idle 面
// （queueIdle 轮询，false 摘除；queueIdle 期间 post 的消息随即出队），仍空/
// quit 后返回 null（单线程 VM 不阻塞——coroutine deadline wait 后置）。
// ok=false = queueIdle 抛异常（pending exception 上抛，不吞）。
VObject* ArrGetRefAt(VArray* a, int32_t i) {
  VObject* o = nullptr;
  std::memcpy(&o, a->data() + static_cast<size_t>(i) * 8, sizeof(o));
  return o;
}
void ArrSetRefAt(VArray* a, int32_t i, VObject* o) {
  std::memcpy(a->data() + static_cast<size_t>(i) * 8, &o, sizeof(o));
}

// 实时语义出队（会话泵）：队首未到期 = 返回 null（不虚拟推进；IdleHandler 先跑）。
VObject* QueueNextDue(VMState& state, VObject* q, bool* ok) {
  *ok = true;
  Value result{};
  if (!CallVirtual(state, q, "nextDue", {}, "Landroid/os/Message;", nullptr, 0, &result)) {
    *ok = false;
    return nullptr;
  }
  return reinterpret_cast<VObject*>(result.ref);
}

VObject* QueueNext(VMState& state, VObject* q, bool* ok) {
  *ok = true;
  Value result{};
  if (!CallVirtual(state, q, "next", {}, "Landroid/os/Message;", nullptr, 0, &result)) {
    *ok = false;
    return nullptr;
  }
  return reinterpret_cast<VObject*>(result.ref);
}

// quit：清空全部消息 + mQuitting（next() 即 null，loop 退出）。
// quitSafely：移除未来消息、保留已到期（AOSP removeAllFutureMessagesLocked），
// mQuitting 后剩余到期消息仍可出队。摘除消息一律 recycleUnchecked 收池（AOSP 同款）。
void QueueQuit(VMState& state, VObject* q, bool safe) {
  SetIField(q, kMqQuitting, 1);
  if (!safe) {
    VObject* cur = reinterpret_cast<VObject*>(GetRefField(q, kMqMessages));
    SetRefField(q, kMqMessages, nullptr);
    while (cur != nullptr) {
      VObject* next = MsgNext(cur);
      MsgSetNext(cur, nullptr);
      MsgRecycleUnchecked(state, cur);
      cur = next;
    }
    return;
  }
  int64_t now = UptimeNowMs();
  VObject* prev = nullptr;
  VObject* cur = reinterpret_cast<VObject*>(GetRefField(q, kMqMessages));
  while (cur != nullptr) {
    VObject* next = MsgNext(cur);
    if (GetLField(cur, kMsgWhen) > now) {
      MsgSetNext(cur, nullptr);
      if (prev == nullptr) {
        SetRefField(q, kMqMessages, reinterpret_cast<ObjHeader*>(next));
      } else {
        MsgSetNext(prev, next);
      }
      MsgRecycleUnchecked(state, cur);
    } else {
      prev = cur;
    }
    cur = next;
  }
}

// 按条件摘除消息（removeCallbacks/removeMessages/removeCallbacksAndMessages 语义）。
// callback==nullptr = 不限；filter_what/filter_obj 控制 what/obj 匹配。
void QueueRemoveMatching(VMState& state, VObject* q, VObject* target, VObject* callback,
                         int32_t what,
                         bool filter_what, VObject* obj, bool filter_obj) {
  VObject* prev = nullptr;
  VObject* cur = reinterpret_cast<VObject*>(GetRefField(q, kMqMessages));
  while (cur != nullptr) {
    VObject* next = MsgNext(cur);
    bool match =
        (target == nullptr || reinterpret_cast<VObject*>(GetRefField(cur, kMsgTarget)) == target);
    if (match && callback != nullptr) {
      match = reinterpret_cast<VObject*>(GetRefField(cur, kMsgCallback)) == callback;
    }
    if (match && filter_what) match = GetIField(cur, kMsgWhat) == what;
    if (match && filter_obj) {
      match = reinterpret_cast<VObject*>(GetRefField(cur, kMsgObj)) == obj;
    }
    if (match) {
      MsgSetNext(cur, nullptr);
      if (prev == nullptr) {
        SetRefField(q, kMqMessages, reinterpret_cast<ObjHeader*>(next));
      } else {
        MsgSetNext(prev, next);
      }
      MsgRecycleUnchecked(state, cur);  // AOSP 摘除即收池
    } else {
      prev = cur;
    }
    cur = next;
  }
}

// 当前执行线程（builtins Thread.currentThread 同款懒建；main 身份）
VObject* CurrentThread(VMState& state) {
  VClass* thr = state.linker->FindClass("Ljava/lang/Thread;");
  if (thr == nullptr || thr->static_storage.empty()) return nullptr;
  // 一律走 Thread.currentThread() intrinsic（按 GuestTask 身份返回）——静态槽
  // 只是"最后执行流"镜像，worker 执行后指向 worker，直接读槽会把当前身份判错
  // （主 Looper 被绑到工作线程的根因）。
  for (auto& m : thr->direct_methods) {
    if (m.name == "currentThread" && m.IsStatic() && m.return_type == "Ljava/lang/Thread;") {
      Value r{};
      if (InvokeMethod(state, &m, nullptr, 0, &r)) return reinterpret_cast<VObject*>(r.ref);
      state.ClearException();
      return nullptr;
    }
  }
  return reinterpret_cast<VObject*>(thr->static_storage[0].ref);
}

// 建 Looper 并按线程身份绑定（一人一 Looper 一队列；泵表登记）。
VObject* AllocLooper(VMState& state, VObject* thread) {
  if (thread != nullptr) {
    auto existing = state.guest.looper.thread_looper.find(thread);
    if (existing != state.guest.looper.thread_looper.end()) return existing->second;
  }
  bool ctor_ok = true;
  VObject* looper = nullptr;
  if (thread != nullptr) {
    Value arg{};
    arg.ref = reinterpret_cast<ObjHeader*>(thread);
    looper = NewLibObject(state, "Landroid/os/Looper;", {"Ljava/lang/Thread;"}, &arg, 1,
                          &ctor_ok);
  } else {
    looper = NewLibObject(state, "Landroid/os/Looper;", {}, nullptr, 0, &ctor_ok);
  }
  if (looper == nullptr) {
    state.ClearException();
    return nullptr;
  }
  VClass* looper_cls = state.linker->FindClass("Landroid/os/Looper;");
  VField* queue_field = looper_cls != nullptr ? FindInstanceField(looper_cls, "mQueue") : nullptr;
  VObject* queue =
      queue_field != nullptr ? reinterpret_cast<VObject*>(GetRefField(looper, queue_field->offset))
                             : nullptr;
  if (queue == nullptr) return nullptr;
  if (thread != nullptr) state.guest.looper.thread_looper[thread] = looper;  // 线程身份键
  state.guest.looper.loopers.push_back(looper);
  if (state.heap != nullptr) {
    state.heap->Pin(looper);
    state.heap->Pin(queue);
  }
  return looper;
}

// 主 Looper 就绪（docs 19.1 Process State：ActivityThread.main 已
// prepareMainLooper，主业务码永远可见主 Looper）。主线程身份 = state.guest.looper.main_thread
// （引导约定首个进入消息循环面的线程；动态线程模型下 = main GuestTask 所在
// 线程）；已有 prepare() 绑定则收编（AOSP prepareMainLooper = prepare + 记账）。
VObject* EnsureMainLooper(VMState& state) {
  VClass* looper_cls = state.linker->FindClass("Landroid/os/Looper;");
  if (looper_cls == nullptr || looper_cls->static_storage.empty()) return nullptr;
  VObject* main = reinterpret_cast<VObject*>(looper_cls->static_storage[0].ref);
  if (main != nullptr) return main;
  // 主 Looper 绑定 = 进程主线程身份（确定性 main peer），不由首个调用者决定：
  // SDK 常在后台线程调 getMainLooper()（AOSP 返回已绑定的 sMainLooper，绝不把
  // 主 Looper 绑到调用者线程）。
  VObject* main_peer = MainThreadPeer(state);
  VObject* thread = main_peer != nullptr ? main_peer : CurrentThread(state);
  if (state.guest.looper.main_thread == nullptr) state.guest.looper.main_thread = thread;  // 主线程身份固化
  auto it = thread != nullptr ? state.guest.looper.thread_looper.find(thread) : state.guest.looper.thread_looper.end();
  if (it != state.guest.looper.thread_looper.end()) {
    main = it->second;  // 已 prepare：收编为 sMainLooper
  } else {
    main = AllocLooper(state, thread);
  }
  if (main != nullptr) looper_cls->static_storage[0].ref = main;
  return main;
}

}  // namespace

// android.util.Log 的宿主输出缝：guest 侧 Log 全在 lib，这里只做"写 logcat"。
Value VmHostLogPrintln(VMState& state, VObject* self, const Value* args, size_t n,
                       bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 3) return r;
  const int32_t priority = args[0].i;
  std::string tag = args[1].ref != nullptr
                        ? static_cast<VString*>(args[1].ref)->ToModifiedUtf8()
                        : std::string("GuestLog");
  std::string message =
      args[2].ref != nullptr
          ? static_cast<VString*>(args[2].ref)->ToModifiedUtf8()
          : std::string();
  int level = ANDROID_LOG_INFO;
  switch (priority) {
    case 2: level = ANDROID_LOG_VERBOSE; break;
    case 3: level = ANDROID_LOG_DEBUG; break;
    case 5: level = ANDROID_LOG_WARN; break;
    case 6: level = ANDROID_LOG_ERROR; break;
    case 7: level = ANDROID_LOG_FATAL; break;
    default: break;
  }
#if defined(__ANDROID__)
  __android_log_print(level, tag.empty() ? "GuestLog" : tag.c_str(), "%s",
                      message.c_str());
#endif
  r.i = static_cast<int32_t>(message.size());
  return r;
}

Value VmLooperPrepare(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  const bool main = n > 0 && args[0].i != 0;
  VObject* thread = CurrentThread(state);
  if (thread != nullptr &&
      state.guest.looper.thread_looper.find(thread) != state.guest.looper.thread_looper.end()) {
    state.ThrowNew("Ljava/lang/RuntimeException;", "Only one Looper may be created per thread");
    *ok = false;
    return Value{};
  }
  VObject* looper = AllocLooper(state, thread);
  if (looper == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Looper.prepare alloc failed");
    *ok = false;
    return Value{};
  }
  if (main) {
    VClass* looper_cls = state.linker->FindClass("Landroid/os/Looper;");
    if (looper_cls == nullptr || looper_cls->static_storage.empty()) {
      state.ThrowNew("Ljava/lang/InternalError;", "Looper class missing");
      *ok = false;
      return Value{};
    }
    if (looper_cls->static_storage[0].ref != nullptr) {
      state.ThrowNew("Ljava/lang/IllegalStateException;",
                     "The main Looper has already been prepared.");
      *ok = false;
      return Value{};
    }
    looper_cls->static_storage[0].ref = reinterpret_cast<ObjHeader*>(looper);
    if (state.guest.looper.main_thread == nullptr) state.guest.looper.main_thread = thread;
  }
  return Value{};
}

Value VmLooperMyLooper(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value result{};
  VObject* thread = CurrentThread(state);
  if (thread != nullptr) {
    auto found = state.guest.looper.thread_looper.find(thread);
    if (found != state.guest.looper.thread_looper.end()) {
      result.ref = reinterpret_cast<ObjHeader*>(found->second);
      return result;
    }
  }
  VObject* main_peer = MainThreadPeer(state);
  if (thread != nullptr && main_peer != nullptr && thread == main_peer) {
    result.ref = reinterpret_cast<ObjHeader*>(EnsureMainLooper(state));
  }
  return result;
}

Value VmLooperGetMainLooper(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value result{};
  result.ref = reinterpret_cast<ObjHeader*>(EnsureMainLooper(state));
  if (result.ref == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "main Looper unavailable");
    *ok = false;
  }
  return result;
}

Value VmLooperPrepareForThread(VMState& state, VObject*, const Value* args, size_t n,
                               bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "thread == null");
    *ok = false;
    return Value{};
  }
  VObject* thread = reinterpret_cast<VObject*>(args[0].ref);
  Value result{};
  result.ref = reinterpret_cast<ObjHeader*>(AllocLooper(state, thread));
  if (result.ref == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Looper.prepareForThread alloc failed");
    *ok = false;
  }
  return result;
}

Value VmLooperUptimeMillis(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value result{};
  result.l = UptimeNowMs();
  return result;
}

Value VmLooperNoteIdleRun(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  state.guest.services.idle_handler_runs++;
  return Value{};
}

Value VmLooperWake(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  GuestEventLoopWake();
  return Value{};
}

Value VmLooperIsPumping(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value result{};
  result.i = g_looper_pumping_this_thread ? 1 : 0;
  return result;
}

namespace {

// Handler 投递（AOSP sendMessageAtTime 收敛面）
bool HandlerSendAt(VMState& state, VObject* handler, VObject* msg, int64_t when, bool front) {
  if (handler == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Handler is null");
    return false;
  }
  VObject* q = reinterpret_cast<VObject*>(GetRefField(handler, kHandlerQueue));
  if (q == nullptr) {
    state.ThrowNew("Ljava/lang/RuntimeException;", "Handler has no MessageQueue");
    return false;
  }
  if (GetIField(q, kMqQuitting) != 0) return false;  // AOSP：quit 后投递失败
  SetRefField(msg, kMsgTarget, reinterpret_cast<ObjHeader*>(handler));
  if ((GetIField(msg, kMsgFlags) & kFlagInUse) != 0) {
    // AOSP enqueueMessage：在用（已入队/已投递/已回收）不可再投
    state.ThrowNew("Ljava/lang/IllegalStateException;", "This message is already in use.");
    return false;
  }
  if (front) {
    QueueInsertFront(q, msg);
  } else {
    QueueInsert(q, msg, when);
  }
  return true;
}

// dispatchMessage 语义（AOSP）：msg.callback.run() -> mCallback.handleMessage(msg)
// （返回 true 即止）-> handleMessage(msg)。
bool DispatchMessage(VMState& state, VObject* handler, VObject* msg) {
  if (msg == nullptr) return true;
  Value message{};
  message.ref = reinterpret_cast<ObjHeader*>(msg);
  return CallVirtual(state, handler, "dispatchMessage", {"Landroid/os/Message;"}, "V", &message,
                     1, nullptr);
}

VObject* MessageTarget(VObject* message) {
  if (message == nullptr || message->klass == nullptr) return nullptr;
  VField* field = FindInstanceField(message->klass, "target");
  return field != nullptr
             ? reinterpret_cast<VObject*>(GetRefField(message, field->offset))
             : nullptr;
}

void RecycleMessage(VMState& state, VObject* message) {
  if (message == nullptr) return;
  if (!CallVirtual(state, message, "recycleUnchecked", {}, "V", nullptr, 0, nullptr)) {
    state.ClearException();
  }
}

VObject* LooperQueue(VObject* looper) {
  if (looper == nullptr || looper->klass == nullptr) return nullptr;
  VField* field = FindInstanceField(looper->klass, "mQueue");
  return field != nullptr ? reinterpret_cast<VObject*>(GetRefField(looper, field->offset))
                          : nullptr;
}

// 当前执行流的 Thread 身份（Thread.currentThread intrinsic——per-GuestTask；
// 不复用 Thread.theCurrentThread 静态槽：槽是"最后执行流"镜像，worker 执行后
// 会指向 worker，泵会派发错线程队列）。
VObject* PumpCurrentThread(VMState& state) {
  VClass* thr = state.linker->FindClass("Ljava/lang/Thread;");
  if (thr == nullptr) return nullptr;
  for (auto& m : thr->direct_methods) {
    if (m.name != "currentThread" || !m.IsStatic() ||
        m.return_type != "Ljava/lang/Thread;") {
      continue;
    }
    Value r{};
    if (InvokeMethod(state, &m, nullptr, 0, &r)) return reinterpret_cast<VObject*>(r.ref);
    state.ClearException();
    return nullptr;
  }
  return nullptr;
}


// 单队列排空（when 升序；延迟消息虚拟时间出队）。收敛上限 kPumpDispatchLimit
// （应用重试自投递循环的排空边界；剩余消息下泵点续排）。
bool PumpOneQueue(VMState& state, VObject* q, size_t* dispatched, std::string* error) {
  while (true) {
    if (*dispatched >= kPumpDispatchLimit) break;  // 本轮封顶，下泵点续排
    bool qok = true;
    VObject* msg = QueueNext(state, q, &qok);
    if (!qok) {  // queueIdle 异常：rethrow 前中止（AOSP loopOnce 同款）
      if (error != nullptr) {
        *error = std::string("idle handler failed in pump: ") +
                 (state.HasPendingException() ? "(guest exception pending)" : "invoke failed");
      }
      return false;
    }
    if (msg == nullptr) break;
    VObject* target = MessageTarget(msg);
    if (target == nullptr) {
      RecycleMessage(state, msg);
      continue;
    }
#if defined(__ANDROID__)
    {
      VObject* callback = nullptr;
      VField* cb_field = FindInstanceField(msg->klass, "callback");
      if (cb_field != nullptr)
        callback = reinterpret_cast<VObject*>(GetRefField(msg, cb_field->offset));
      int32_t what = 0;
      VField* what_field = FindInstanceField(msg->klass, "what");
      if (what_field != nullptr) what = GetIField(msg, what_field->offset);
      if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmPump",
            "dispatch handler=%s callback=%s what=%d",
            target->klass != nullptr ? target->klass->descriptor.c_str() : "?",
            callback != nullptr && callback->klass != nullptr
                ? callback->klass->descriptor.c_str()
                : "(none)",
            what);
      }
    }
#endif
    if (!DispatchMessage(state, target, msg)) {  // AOSP loopOnce：异常不回收
      if (error != nullptr) {
        *error = std::string("message dispatch failed in pump: ") +
                 (state.HasPendingException() ? "(guest exception pending)" : "invoke failed");
      }
      return false;
    }
    (*dispatched)++;
    RecycleMessage(state, msg);
  }
  return true;
}

// 消息泵核心：默认只排空【调用方线程自己的】Looper 队列。AOSP 线程亲和：
// Handler 消息只在所属线程的 loop 内派发——旧的全量泵会把后台线程的 Handler
// 消息挤到主线程生命周期链上执行（启动慢/主线程被后台工作占满的根因）。
// all_loopers=true 仅供宿主测试做"虚拟时间跨线程推进"（非 Android 语义面）。
}  // namespace
int64_t NextLooperMessageDelayMs(VMState& state, bool* has_message) {
  if (has_message != nullptr) *has_message = false;
  VObject* thread = PumpCurrentThread(state);
  if (thread == nullptr) return -1;
  auto it = state.guest.looper.thread_looper.find(thread);
  if (it == state.guest.looper.thread_looper.end() || it->second == nullptr) return -1;
  VObject* q = LooperQueue(it->second);
  if (q == nullptr) return -1;
  VField* q_messages = q->klass != nullptr ? FindInstanceField(q->klass, "mMessages") : nullptr;
  if (q_messages == nullptr) return -1;
  VObject* head = reinterpret_cast<VObject*>(GetRefField(q, q_messages->offset));
  if (head == nullptr) return -1;
  VField* when_field = head->klass != nullptr ? FindInstanceField(head->klass, "when") : nullptr;
  if (when_field == nullptr) return -1;
  if (has_message != nullptr) *has_message = true;
  int64_t delay = GetLField(head, when_field->offset) - UptimeNowMs();
  return delay > 0 ? delay : 0;
}

size_t IdleHandlerRuns(VMState& state) { return state.guest.services.idle_handler_runs; }

bool PostRunnableToMainLooper(VMState& state, VObject* runnable) {
  if (runnable == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "action == null");
    return false;
  }
  VObject* looper = EnsureMainLooper(state);
  if (looper == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "main Looper unavailable");
    return false;
  }
  bool ctor_ok = true;
  Value looper_arg{};
  looper_arg.ref = reinterpret_cast<ObjHeader*>(looper);
  VObject* handler =
      NewLibObject(state, "Landroid/os/Handler;", {"Landroid/os/Looper;"}, &looper_arg, 1,
                   &ctor_ok);
  if (handler == nullptr) {
    return false;
  }
  Value action{};
  action.ref = reinterpret_cast<ObjHeader*>(runnable);
  Value posted{};
  return CallVirtual(state, handler, "post", {"Ljava/lang/Runnable;"}, "Z", &action, 1, &posted) &&
         posted.i != 0;
}

// 实时泵（常驻会话）：只出队到期消息（postDelayed 按真实时间等待，不虚拟
// 推进——应用自投递重试不会形成消息洪水）；无到期消息即返回。
bool PumpDueQueue(VMState& state, VObject* q, size_t* dispatched,
                  std::string* error, size_t max_messages, bool time_budget) {
  const auto deadline =
      time_budget ? std::chrono::steady_clock::now() + std::chrono::milliseconds(16)
                  : std::chrono::steady_clock::time_point::max();
  size_t budget = 0;
  while (true) {
    if (*dispatched >= kPumpDispatchLimit || budget >= max_messages ||
        std::chrono::steady_clock::now() >= deadline) {
      break;
    }
    bool qok = true;
    VObject* msg = QueueNextDue(state, q, &qok);
    if (!qok) {
      if (error != nullptr) {
        *error = std::string("idle handler failed in pump: ") +
                 (state.HasPendingException() ? "(guest exception pending)" : "invoke failed");
      }
      return false;
    }
    if (msg == nullptr) break;
    VObject* target = MessageTarget(msg);
    if (target == nullptr) {
      RecycleMessage(state, msg);
      continue;
    }
#if defined(__ANDROID__)
    {
      VObject* callback = nullptr;
      VField* cb_field = FindInstanceField(msg->klass, "callback");
      if (cb_field != nullptr)
        callback = reinterpret_cast<VObject*>(GetRefField(msg, cb_field->offset));
      int32_t what = 0;
      VField* what_field = FindInstanceField(msg->klass, "what");
      if (what_field != nullptr) what = GetIField(msg, what_field->offset);
      if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmPump",
            "due handler=%s callback=%s what=%d",
            target->klass != nullptr ? target->klass->descriptor.c_str() : "?",
            callback != nullptr && callback->klass != nullptr
                ? callback->klass->descriptor.c_str()
                : "(none)",
            what);
      }
    }
#endif
    const bool dispatched_ok = DispatchMessage(state, target, msg);
    if (!dispatched_ok) {
      ObjHeader* pex = state.pending_exception;
      std::string pex_desc = "unknown";
      if (pex != nullptr) {
        pex_desc = nestvm::diagnostics::DescribeGuestException(pex);
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmPumpErr",
                          "dispatch failed target=%s pending=%s",
                          target->klass != nullptr ? target->klass->descriptor.c_str() : "?",
                          pex_desc.c_str());
      for (const std::string& frame : state.last_throw_backtrace) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmPumpErr", "  at %s", frame.c_str());
      }
      if (error != nullptr) {
        *error = std::string("message dispatch failed in pump: ") +
                 (state.HasPendingException() ? "(guest exception pending)" : "invoke failed");
      }
      return false;
    }
    (*dispatched)++;
    budget++;
    RecycleMessage(state, msg);
  }
  return true;
}

bool PumpQueuesRealtimeBudget(VMState& state, std::string* error,
                              size_t* dispatched_out, size_t max_messages,
                              bool time_budget) {
  if (state.guest.looper.pumping) return true;
  state.guest.looper.pumping = true;
  const bool prev_pumping_this_thread = g_looper_pumping_this_thread;
  g_looper_pumping_this_thread = true;
  size_t dispatched = 0;
  VObject* thread = PumpCurrentThread(state);
  VObject* looper = nullptr;
  if (thread != nullptr) {
    auto it = state.guest.looper.thread_looper.find(thread);
    if (it != state.guest.looper.thread_looper.end()) looper = it->second;
  }
  bool ok = true;
  if (looper != nullptr) {
    VObject* q = LooperQueue(looper);
    if (q != nullptr) {
      ok = PumpDueQueue(state, q, &dispatched, error, max_messages, time_budget);
    }
  }
  state.guest.looper.pumping = false;
  g_looper_pumping_this_thread = prev_pumping_this_thread;
  if (dispatched_out != nullptr) *dispatched_out = dispatched;
  return ok;
}

bool PumpQueuesRealtime(VMState& state, std::string* error, size_t* dispatched_out) {
  return PumpQueuesRealtimeBudget(state, error, dispatched_out,
                                  kPumpDispatchLimit, false);
}

bool PumpQueues(VMState& state, std::string* error, bool all_loopers, size_t* dispatched_out) {
  if (state.guest.looper.pumping) return true;  // 重入（dispatch 内触发 pump/loop）：外层继续排空
  state.guest.looper.pumping = true;
  size_t dispatched = 0;
  bool ok = true;
  if (all_loopers) {
    for (VObject* looper : state.guest.looper.loopers) {
      if (looper == nullptr) continue;
      VObject* q = LooperQueue(looper);
      if (q == nullptr) continue;
      if (!PumpOneQueue(state, q, &dispatched, error)) {
        ok = false;
        break;
      }
    }
  } else {
    VObject* thread = PumpCurrentThread(state);
    VObject* looper = nullptr;
    if (thread != nullptr) {
      auto it = state.guest.looper.thread_looper.find(thread);
      if (it != state.guest.looper.thread_looper.end()) looper = it->second;
    }
    if (looper != nullptr) {
      VObject* q = LooperQueue(looper);
      if (q != nullptr) ok = PumpOneQueue(state, q, &dispatched, error);
    }
    // 线程未 prepare Looper：无队列可泵（AOSP：无 looper 的线程没有消息循环）
  }
  state.guest.looper.pumping = false;
  if (dispatched_out != nullptr) *dispatched_out = dispatched;
  return ok;
}

// ---- android.os.Message ----

Value MsgInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  MsgReset(self);
  return Value{};
}

// obtain 核心（AOSP Message.obtain 重载面）：池优先复用（recycleUnchecked 收池，
// MAX_POOL_SIZE=50）；池空新建清零。每重载独立 IntrinsicFn（Value 联合体不携带
// int/ref 类型，按槽位定型）。
namespace {
VObject* ObtainMsgCore(VMState& state, bool* ok) {
  VObject* m = state.guest.looper.message_pool;
  if (m != nullptr) {
    state.guest.looper.message_pool = MsgNext(m);
    state.guest.looper.message_pool_size--;
    MsgSetNext(m, nullptr);
    MsgReset(m);  // AOSP obtain()：m.flags = 0（池内字段已 clear，防御复清）
    return m;
  }
  VClass* msg_cls = state.linker->FindClass("Landroid/os/Message;");
  m = msg_cls != nullptr ? state.linker->AllocObject(msg_cls) : nullptr;
  if (m == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Message.obtain alloc failed");
    *ok = false;
  }
  return m;
}

}  // namespace
Value MsgObtain0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = ObtainMsgCore(state, ok);
  return r;
}

Value MsgObtainHandler(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* m = ObtainMsgCore(state, ok);
  if (m != nullptr && n >= 1) SetRefField(m, kMsgTarget, args[0].ref);
  r.ref = m;
  return r;
}

Value MsgObtainHandlerRunnable(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* m = ObtainMsgCore(state, ok);
  if (m != nullptr && n >= 1) {
    SetRefField(m, kMsgTarget, args[0].ref);
    if (n >= 2) SetRefField(m, kMsgCallback, args[1].ref);
  }
  r.ref = m;
  return r;
}

Value MsgObtainHandlerWhat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* m = ObtainMsgCore(state, ok);
  if (m != nullptr && n >= 1) {
    SetRefField(m, kMsgTarget, args[0].ref);
    if (n >= 2) SetIField(m, kMsgWhat, args[1].i);
  }
  r.ref = m;
  return r;
}

Value MsgObtainHandlerWhatObj(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* m = ObtainMsgCore(state, ok);
  if (m != nullptr && n >= 1) {
    SetRefField(m, kMsgTarget, args[0].ref);
    if (n >= 2) SetIField(m, kMsgWhat, args[1].i);
    if (n >= 3) SetRefField(m, kMsgObj, args[2].ref);
  }
  r.ref = m;
  return r;
}

Value MsgObtainHandlerWhatArg1Arg2(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* m = ObtainMsgCore(state, ok);
  if (m != nullptr && n >= 1) {
    SetRefField(m, kMsgTarget, args[0].ref);
    if (n >= 2) SetIField(m, kMsgWhat, args[1].i);
    if (n >= 3) SetIField(m, kMsgArg1, args[2].i);
    if (n >= 4) SetIField(m, kMsgArg2, args[3].i);
  }
  r.ref = m;
  return r;
}

Value MsgObtainHandlerWhatArg1Arg2Obj(VMState& state, VObject* self, const Value* args, size_t n,
                                      bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* m = ObtainMsgCore(state, ok);
  if (m != nullptr && n >= 1) {
    SetRefField(m, kMsgTarget, args[0].ref);
    if (n >= 2) SetIField(m, kMsgWhat, args[1].i);
    if (n >= 3) SetIField(m, kMsgArg1, args[2].i);
    if (n >= 4) SetIField(m, kMsgArg2, args[3].i);
    if (n >= 5) SetRefField(m, kMsgObj, args[4].ref);
  }
  r.ref = m;
  return r;
}

// lib Bundle 新建/深拷贝缝（§31.7 B 档 POJO→lib：Bundle 本体在 runtime.dex）。
// from==nullptr -> new Bundle()；非空 -> new Bundle(from)（AOSP obtain(Message)/
// copyFrom 的 data 深拷贝语义，转调 lib 拷贝构造）。
namespace {
VObject* BundleNewCore(VMState& state, VObject* from) {
  VClass* b = state.linker->FindClass("Landroid/os/Bundle;");
  if (b == nullptr || !CheckClassDefinition(state, b) || !state.linker->InitializeClass(b, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/NoClassDefFoundError;", "Landroid/os/Bundle;");
    }
    return nullptr;
  }
  VObject* bundle = state.linker->AllocObject(b);
  if (bundle == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Bundle alloc failed");
    return nullptr;
  }
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader*>(from);
  bool ok = from != nullptr
                ? CallVirtual(state, bundle, "<init>", {"Landroid/os/Bundle;"}, "V", &arg, 1, nullptr)
                : CallVirtual(state, bundle, "<init>", {}, "V", nullptr, 0, nullptr);
  return ok ? bundle : nullptr;
}

// obtain(Message orig)：AOSP——值拷贝 what/arg1/arg2/obj/target/callback +
// data 深拷贝（replyTo/sendingUid 面随后续 Parcelable 面后置）。
}  // namespace
Value MsgObtainOrig(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* m = ObtainMsgCore(state, ok);
  if (m != nullptr && n >= 1 && args[0].ref != nullptr) {
    VObject* orig = reinterpret_cast<VObject*>(args[0].ref);
    SetIField(m, kMsgWhat, GetIField(orig, kMsgWhat));
    SetIField(m, kMsgArg1, GetIField(orig, kMsgArg1));
    SetIField(m, kMsgArg2, GetIField(orig, kMsgArg2));
    SetRefField(m, kMsgObj, GetRefField(orig, kMsgObj));
    SetRefField(m, kMsgTarget, GetRefField(orig, kMsgTarget));
    SetRefField(m, kMsgCallback, GetRefField(orig, kMsgCallback));
    VObject* data = reinterpret_cast<VObject*>(GetRefField(orig, kMsgData));
    if (data != nullptr) {
      VObject* copy = BundleNewCore(state, data);
      if (copy == nullptr) {
        *ok = false;
        return r;
      }
      SetRefField(m, kMsgData, reinterpret_cast<ObjHeader*>(copy));
    }
  }
  r.ref = m;
  return r;
}

// recycle()：AOSP——在用（入队/投递/已回收）抛 IllegalStateException；否则
// recycleUnchecked（clear + 收池，供 obtain 复用）。
Value MsgRecycle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  if ((GetIField(self, kMsgFlags) & kFlagInUse) != 0) {
    state.ThrowNew("Ljava/lang/IllegalStateException;",
                   "This message cannot be recycled because it is still in use.");
    *ok = false;
    return Value{};
  }
  MsgRecycleUnchecked(state, self);
  return Value{};
}

Value MsgSendToTarget(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  VObject* target = reinterpret_cast<VObject*>(GetRefField(self, kMsgTarget));
  if (target == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "sendToTarget: msg.target == null");
    *ok = false;
    return Value{};
  }
  Value mv{};
  mv.ref = self;
  Value r{};
  if (!CallVirtual(state, target, "sendMessage", {"Landroid/os/Message;"}, "Z", &mv, 1, &r)) {
    *ok = false;
  }
  return Value{};
}

Value MsgGetTarget(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = GetRefField(self, kMsgTarget);
  return r;
}

Value MsgSetTarget(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) SetRefField(self, kMsgTarget, args[0].ref);
  return Value{};
}

// copyFrom(Message)：AOSP——拷贝 what/arg1/arg2/obj + data 深拷贝（不拷
// target/callback/when/next；flags 清 IN_USE|REMOVED 位）。
Value MsgCopyFrom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    VObject* o = reinterpret_cast<VObject*>(args[0].ref);
    SetIField(self, kMsgWhat, GetIField(o, kMsgWhat));
    SetIField(self, kMsgArg1, GetIField(o, kMsgArg1));
    SetIField(self, kMsgArg2, GetIField(o, kMsgArg2));
    SetRefField(self, kMsgObj, GetRefField(o, kMsgObj));
    SetIField(self, kMsgFlags, GetIField(o, kMsgFlags) & ~(kFlagInUse | kFlagRemoved));
    VObject* data = reinterpret_cast<VObject*>(GetRefField(o, kMsgData));
    if (data != nullptr) {
      VObject* copy = BundleNewCore(state, data);
      if (copy == nullptr) {
        *ok = false;
        return Value{};
      }
      SetRefField(self, kMsgData, reinterpret_cast<ObjHeader*>(copy));
    } else {
      SetRefField(self, kMsgData, nullptr);
    }
  }
  return Value{};
}

Value MsgGetWhen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.l = GetLField(self, kMsgWhen);
  return r;
}

Value MsgGetCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = GetRefField(self, kMsgCallback);
  return r;
}

Value MsgIsAsynchronous(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = (GetIField(self, kMsgFlags) & kFlagAsynchronous) != 0 ? 1 : 0;
  return r;
}

Value MsgSetAsynchronous(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  int32_t flags = GetIField(self, kMsgFlags);
  if (n >= 1 && args[0].i != 0) {
    flags |= kFlagAsynchronous;
  } else {
    flags &= ~kFlagAsynchronous;
  }
  SetIField(self, kMsgFlags, flags);
  return Value{};
}

// getData()：AOSP——懒建 new Bundle()（lib 缝转调）并留存；peekData() 不建可空。
Value MsgGetData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VObject* data = reinterpret_cast<VObject*>(GetRefField(self, kMsgData));
  if (data == nullptr) {
    data = BundleNewCore(state, nullptr);
    if (data == nullptr) {
      *ok = false;
      return r;
    }
    SetRefField(self, kMsgData, reinterpret_cast<ObjHeader*>(data));
  }
  r.ref = data;
  return r;
}

Value MsgPeekData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = GetRefField(self, kMsgData);
  return r;
}

Value MsgSetData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) SetRefField(self, kMsgData, args[0].ref);
  return Value{};
}

// ---- android.os.MessageQueue ----

Value MQInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

// enqueueMessage(Message, long)：AOSP 语义——msg.target 必须非空；quit 后拒绝
// （回收消息）；按 when 稳定入队。
Value MQEnqueueMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "enqueueMessage: msg == null");
    *ok = false;
    return r;
  }
  VObject* msg = reinterpret_cast<VObject*>(args[0].ref);
  if (GetRefField(msg, kMsgTarget) == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Message must have a target.");
    *ok = false;
    return r;
  }
  if ((GetIField(msg, kMsgFlags) & kFlagInUse) != 0) {
    // AOSP enqueueMessage：在用（已入队/已投递/已回收）不可入队
    state.ThrowNew("Ljava/lang/IllegalStateException;", "This message is already in use.");
    *ok = false;
    return r;
  }
  if (GetIField(self, kMqQuitting) != 0) {
    MsgRecycleUnchecked(state, msg);  // AOSP：拒绝后回收
    return r;
  }
  QueueInsert(self, msg, args[1].l);
  r.i = 1;
  return r;
}

Value MQNext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = QueueNext(state, self, ok);
  return r;
}

Value MQQuit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  QueueQuit(state, self, /*safe=*/false);
  return Value{};
}

Value MQQuitSafely(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  QueueQuit(state, self, /*safe=*/true);
  return Value{};
}

// addIdleHandler(IdleHandler)（AOSP：mIdleHandlers.add——append，不去重）。
// 存储 = 懒建 VArray 前缀 + 计数（GC 传递闭包面：mIdleHandlers 引用字段 +
// 数组元素全量标记）。
Value MQAddIdleHandler(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "addIdleHandler: handler == null");
    *ok = false;
    return Value{};
  }
  VObject* handler = reinterpret_cast<VObject*>(args[0].ref);
  VObject* arr = reinterpret_cast<VObject*>(GetRefField(self, kMqIdleHandlers));
  int32_t count = GetIField(self, kMqIdleCount);
  if (arr == nullptr) {
    VClass* iface = state.linker->FindClass("Landroid/os/MessageQueue$IdleHandler;");
    VClass* arr_cls = iface != nullptr ? state.linker->FindArrayClass(iface) : nullptr;
    VArray* a = arr_cls != nullptr ? state.linker->AllocArray(arr_cls, 4) : nullptr;
    if (a == nullptr) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "addIdleHandler alloc failed");
      *ok = false;
      return Value{};
    }
    arr = reinterpret_cast<VObject*>(a);
    SetRefField(self, kMqIdleHandlers, reinterpret_cast<ObjHeader*>(arr));
  }
  VArray* a = reinterpret_cast<VArray*>(arr);
  if (count >= a->length) {
    // 扩容翻倍（元素保序搬移；旧数组即弃——GC 回收）
    int32_t cap = a->length * 2;
    VClass* arr_cls = a->klass;
    VArray* grown = state.linker->AllocArray(arr_cls, cap);
    if (grown == nullptr) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "addIdleHandler grow failed");
      *ok = false;
      return Value{};
    }
    for (int32_t i = 0; i < count; i++) ArrSetRefAt(grown, i, ArrGetRefAt(a, i));
    a = grown;
    arr = reinterpret_cast<VObject*>(a);
    SetRefField(self, kMqIdleHandlers, reinterpret_cast<ObjHeader*>(arr));
  }
  ArrSetRefAt(a, count, handler);
  SetIField(self, kMqIdleCount, count + 1);
  return Value{};
}

// removeIdleHandler(IdleHandler)（AOSP ArrayList.remove(Object)：首个身份命中
// 摘除；无命中 no-op）。
Value MQRemoveIdleHandler(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VObject* handler = reinterpret_cast<VObject*>(args[0].ref);
  VObject* arr = reinterpret_cast<VObject*>(GetRefField(self, kMqIdleHandlers));
  if (arr == nullptr) return Value{};
  VArray* a = reinterpret_cast<VArray*>(arr);
  int32_t count = GetIField(self, kMqIdleCount);
  for (int32_t i = 0; i < count; i++) {
    if (ArrGetRefAt(a, i) != handler) continue;
    for (int32_t j = i; j + 1 < count; j++) ArrSetRefAt(a, j, ArrGetRefAt(a, j + 1));
    ArrSetRefAt(a, count - 1, nullptr);
    SetIField(self, kMqIdleCount, count - 1);
    break;
  }
  return Value{};
}

// ---- android.os.Looper ----

// prepare([boolean])：为当前线程建 Looper（AOSP：一线程一 Looper，重复抛
// RuntimeException）。
Value LooperPrepare(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  VObject* thread = CurrentThread(state);
  if (thread != nullptr && state.guest.looper.thread_looper.find(thread) != state.guest.looper.thread_looper.end()) {
    state.ThrowNew("Ljava/lang/RuntimeException;", "Only one Looper may be created per thread");
    *ok = false;
    return Value{};
  }
  if (AllocLooper(state, thread) == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Looper.prepare alloc failed");
    *ok = false;
  }
  return Value{};
}

// prepareMainLooper()：prepare + sMainLooper（AOSP：已存在则 IllegalStateException）。
Value LooperPrepareMain(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  VClass* looper_cls = state.linker->FindClass("Landroid/os/Looper;");
  if (looper_cls == nullptr || looper_cls->static_storage.empty()) {
    state.ThrowNew("Ljava/lang/InternalError;", "Looper class missing");
    *ok = false;
    return Value{};
  }
  if (looper_cls->static_storage[0].ref != nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;",
                   "The main Looper has already been prepared.");
    *ok = false;
    return Value{};
  }
  VObject* thread = CurrentThread(state);
  if (thread != nullptr && state.guest.looper.thread_looper.find(thread) != state.guest.looper.thread_looper.end()) {
    state.ThrowNew("Ljava/lang/RuntimeException;", "Only one Looper may be created per thread");
    *ok = false;
    return Value{};
  }
  VObject* main = AllocLooper(state, thread);
  if (main == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "prepareMainLooper alloc failed");
    *ok = false;
    return Value{};
  }
  if (state.guest.looper.main_thread == nullptr) state.guest.looper.main_thread = thread;  // 主线程身份固化
  looper_cls->static_storage[0].ref = main;
  return Value{};
}

Value LooperMyLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VObject* thread = CurrentThread(state);
  // 身份查找路径（线程身份 key 化；动态线程 GuestTask 1:1 就绪——新线程即新键）
  auto it = thread != nullptr ? state.guest.looper.thread_looper.find(thread) : state.guest.looper.thread_looper.end();
  if (it != state.guest.looper.thread_looper.end()) {
    r.ref = it->second;
    return r;
  }
  // 主线程进程态投影（docs 19.1）：主线程身份的 Looper 恒就绪（ActivityThread.main
  // 的 prepareMainLooper 语义）；其余线程按 AOSP 返回 null——Handler() 将抛
  // "thread has not called Looper.prepare()"，为动态线程留门。
  VObject* main_peer = MainThreadPeer(state);
  if (thread != nullptr && main_peer != nullptr && thread == main_peer) {
    r.ref = EnsureMainLooper(state);
  }
  return r;
}

Value LooperGetMainLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = EnsureMainLooper(state);
  return r;
}

// loop()：本线程 Looper 的消息泵（while active: next_message -> dispatch；
// 空/quit 即出——单线程 VM 投影，coroutine wait 后置）。
Value LooperLoop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  // 消息泵重入：当前线程已由 PumpQueuesRealtime* 驱动派发（state.guest.looper.pumping
  // 为真），应用在处理消息时再次调用 Looper.loop()（如崩溃护栏把主循环包进
  // Runnable 的常见写法）时，外层泵就是它的消息循环，直接返回让外层继续派发，
  // 避免泵被嵌套循环永久占用、生命周期驱动拿不回控制权。
  if (g_looper_pumping_this_thread) return Value{};
  Value ml = LooperMyLooper(state, nullptr, nullptr, 0, ok);
  if (!*ok) return Value{};
  VObject* looper = reinterpret_cast<VObject*>(ml.ref);
  if (looper == nullptr) {
    state.ThrowNew("Ljava/lang/RuntimeException;",
                   "No Looper; Looper.prepare() wasn't called on this thread.");
    *ok = false;
    return Value{};
  }
  VObject* q = reinterpret_cast<VObject*>(GetRefField(looper, kLooperQueue));
  while (true) {
    VObject* msg = QueueNext(state, q, ok);
    if (!*ok) return Value{};
    if (msg == nullptr) break;
    VObject* target = reinterpret_cast<VObject*>(GetRefField(msg, kMsgTarget));
    if (target == nullptr) continue;
    if (!DispatchMessage(state, target, msg)) {
      *ok = false;
      return Value{};
    }
  }
  return Value{};
}

Value LooperQuit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  VObject* q = reinterpret_cast<VObject*>(GetRefField(self, kLooperQueue));
  if (q != nullptr) QueueQuit(state, q, /*safe=*/false);
  return Value{};
}

Value LooperQuitSafely(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  VObject* q = reinterpret_cast<VObject*>(GetRefField(self, kLooperQueue));
  if (q != nullptr) QueueQuit(state, q, /*safe=*/true);
  return Value{};
}

Value LooperGetThread(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = GetRefField(self, kLooperThread);
  return r;
}

Value LooperGetQueue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = GetRefField(self, kLooperQueue);
  return r;
}

// myQueue()（AOSP 静态隐藏面）：当前线程 Looper 的 MessageQueue——
// `myLooper().mQueue` 投影；无线程 Looper 时 AOSP 形态（.mQueue 解引用）
// NullPointerException。
Value LooperMyQueue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value ml = LooperMyLooper(state, nullptr, nullptr, 0, ok);
  if (!*ok) return Value{};
  VObject* looper = reinterpret_cast<VObject*>(ml.ref);
  if (looper == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;",
                   "Looper.myQueue() on thread with no Looper");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = GetRefField(looper, kLooperQueue);
  return r;
}

// ---- android.os.Handler ----

// AOSP 构造收敛：(Looper[, Callback]) 绑定 looper 与其队列；()/(Callback) 绑定
// myLooper()（app 进程主 Looper 恒就绪；AOSP "thread has not called Looper.prepare"
// RuntimeException 被 Process State 语义吸收）。每重载独立 IntrinsicFn（Callback
// 实现类 descriptor 不等于接口，按槽位定型）。
namespace {
bool HandlerBind(VMState& state, VObject* self, VObject* looper, VObject* callback, bool* ok) {
  if (looper == nullptr) {
    Value ml = LooperMyLooper(state, nullptr, nullptr, 0, ok);
    if (!*ok) return false;
    looper = reinterpret_cast<VObject*>(ml.ref);
    if (looper == nullptr) {
      state.ThrowNew("Ljava/lang/RuntimeException;",
                     "Can't create handler inside thread that has not called Looper.prepare()");
      *ok = false;
      return false;
    }
  }
  SetRefField(self, kHandlerLooper, reinterpret_cast<ObjHeader*>(looper));
  SetRefField(self, kHandlerQueue, GetRefField(looper, kLooperQueue));
  if (callback != nullptr) {
    SetRefField(self, kHandlerCallback, reinterpret_cast<ObjHeader*>(callback));
  }
  return true;
}

}  // namespace
Value HandlerInit0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  HandlerBind(state, self, nullptr, nullptr, ok);
  return Value{};
}

Value HandlerInitCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  HandlerBind(state, self, nullptr, n >= 1 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr,
              ok);
  return Value{};
}

Value HandlerInitLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  HandlerBind(state, self, n >= 1 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr, nullptr,
              ok);
  return Value{};
}

Value HandlerInitLooperCallback(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  HandlerBind(state, self, n >= 1 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr,
              n >= 2 ? reinterpret_cast<VObject*>(args[1].ref) : nullptr, ok);
  return Value{};
}

// Handler.createAsync(Looper[, Callback])（API 28+ 静态工厂）：本 VM 派发语义
// 不区分异步消息，等价 new Handler(looper[, callback])。androidx
// DefaultTaskExecutor.postToMainThread 在 SDK>=28 走此面；缺实现（stub 返回
// null）会让 LiveData.postValue 的 Handler 为 null，主线程投递 NPE，feed 状态
// 永不回灌（白屏根因）。
namespace {
Value HandlerCreateAsyncImpl(VMState& state, VObject* looper, VObject* callback, bool* ok) {
  *ok = true;
  Value r{};
  VClass* hk =
      state.linker != nullptr ? state.linker->FindClass("Landroid/os/Handler;") : nullptr;
  if (hk == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "android.os.Handler missing");
    *ok = false;
    return r;
  }
  VObject* h = state.linker->AllocObject(hk);
  if (h == nullptr) {
    ThrowOOM(state, "Handler.createAsync");
    *ok = false;
    return r;
  }
  if (!HandlerBind(state, h, looper, callback, ok)) return r;
  r.ref = h;
  return r;
}
}  // namespace

Value HandlerCreateAsync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  return HandlerCreateAsyncImpl(state,
                                n >= 1 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr,
                                nullptr, ok);
}

Value HandlerCreateAsyncCallback(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  (void)self;
  return HandlerCreateAsyncImpl(state,
                                n >= 1 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr,
                                n >= 2 ? reinterpret_cast<VObject*>(args[1].ref) : nullptr, ok);
}

// post(Runnable) -> sendMessageDelayed(getPostMessage(r), 0)
// ---- obtainMessage 全家族（AOSP Handler.obtainMessage：一律 Message.obtain(this,...)）----
// target=handler 预置，字段同 Message.obtain 对应重载。(I,I,Object) 为任务面补全
// （AOSP 公开面无此重载；按 what/arg1/obj 语义落位、arg2=0）。
namespace {
VObject* HandlerObtainCore(VMState& state, VObject* handler, bool* ok) {
  VObject* m = ObtainMsgCore(state, ok);
  if (m != nullptr) SetRefField(m, kMsgTarget, reinterpret_cast<ObjHeader*>(handler));
  return m;
}

}  // namespace
Value HandlerObtainMessage0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = HandlerObtainCore(state, self, ok);
  return r;
}

Value HandlerObtainMessageWhat(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  *ok = true;
  Value r{};
  VObject* m = HandlerObtainCore(state, self, ok);
  if (m != nullptr && n >= 1) SetIField(m, kMsgWhat, args[0].i);
  r.ref = m;
  return r;
}

Value HandlerObtainMessageWhatObj(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  *ok = true;
  Value r{};
  VObject* m = HandlerObtainCore(state, self, ok);
  if (m != nullptr && n >= 1) {
    SetIField(m, kMsgWhat, args[0].i);
    if (n >= 2) SetRefField(m, kMsgObj, args[1].ref);
  }
  r.ref = m;
  return r;
}

Value HandlerObtainMessageWhatArg1Arg2(VMState& state, VObject* self, const Value* args, size_t n,
                                       bool* ok) {
  *ok = true;
  Value r{};
  VObject* m = HandlerObtainCore(state, self, ok);
  if (m != nullptr && n >= 1) {
    SetIField(m, kMsgWhat, args[0].i);
    if (n >= 2) SetIField(m, kMsgArg1, args[1].i);
    if (n >= 3) SetIField(m, kMsgArg2, args[2].i);
  }
  r.ref = m;
  return r;
}

Value HandlerObtainMessageWhatArg1Obj(VMState& state, VObject* self, const Value* args, size_t n,
                                      bool* ok) {
  *ok = true;
  Value r{};
  VObject* m = HandlerObtainCore(state, self, ok);
  if (m != nullptr && n >= 1) {
    SetIField(m, kMsgWhat, args[0].i);
    if (n >= 2) SetIField(m, kMsgArg1, args[1].i);
    if (n >= 3) SetRefField(m, kMsgObj, args[2].ref);
  }
  r.ref = m;
  return r;
}

Value HandlerObtainMessageWhatArg1Arg2Obj(VMState& state, VObject* self, const Value* args,
                                          size_t n, bool* ok) {
  *ok = true;
  Value r{};
  VObject* m = HandlerObtainCore(state, self, ok);
  if (m != nullptr && n >= 1) {
    SetIField(m, kMsgWhat, args[0].i);
    if (n >= 2) SetIField(m, kMsgArg1, args[1].i);
    if (n >= 3) SetIField(m, kMsgArg2, args[2].i);
    if (n >= 4) SetRefField(m, kMsgObj, args[3].ref);
  }
  r.ref = m;
  return r;
}

Value HandlerPost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "post: Runnable == null");
    *ok = false;
    return r;
  }
  VObject* msg = ObtainMsgCore(state, ok);
  if (msg == nullptr) return r;
  SetRefField(msg, kMsgCallback, args[0].ref);
  r.i = HandlerSendAt(state, self, msg, UptimeNowMs(), false) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

// postAtTime(R[, token], when)：绝对 uptime 时刻
Value HandlerPostAtTime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "postAtTime: Runnable == null");
    *ok = false;
    return r;
  }
  VObject* msg = ObtainMsgCore(state, ok);
  if (msg == nullptr) return r;
  SetRefField(msg, kMsgCallback, args[0].ref);
  int64_t when;
  if (n == 2) {
    when = args[1].l;
  } else {
    SetRefField(msg, kMsgObj, args[1].ref);
    when = args[2].l;
  }
  r.i = HandlerSendAt(state, self, msg, when, false) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

// postDelayed(R[, token], delayMillis)：相对延迟（when = uptimeMillis + delay）
Value HandlerPostDelayed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "postDelayed: Runnable == null");
    *ok = false;
    return r;
  }
  VObject* msg = ObtainMsgCore(state, ok);
  if (msg == nullptr) return r;
  SetRefField(msg, kMsgCallback, args[0].ref);
  int64_t when;
  if (n == 2) {
    when = UptimeNowMs() + args[1].l;
  } else {
    SetRefField(msg, kMsgObj, args[1].ref);
    when = UptimeNowMs() + args[2].l;
  }
  r.i = HandlerSendAt(state, self, msg, when, false) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

Value HandlerPostAtFrontOfQueue(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "postAtFrontOfQueue: Runnable == null");
    *ok = false;
    return r;
  }
  VObject* msg = ObtainMsgCore(state, ok);
  if (msg == nullptr) return r;
  SetRefField(msg, kMsgCallback, args[0].ref);
  r.i = HandlerSendAt(state, self, msg, 0, /*front=*/true) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

Value HandlerSendMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "sendMessage: msg == null");
    *ok = false;
    return r;
  }
  VObject* msg = reinterpret_cast<VObject*>(args[0].ref);
  r.i = HandlerSendAt(state, self, msg, UptimeNowMs(), false) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

Value HandlerSendMessageDelayed(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "sendMessageDelayed: msg == null");
    *ok = false;
    return r;
  }
  VObject* msg = reinterpret_cast<VObject*>(args[0].ref);
  r.i = HandlerSendAt(state, self, msg, UptimeNowMs() + args[1].l, false) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

Value HandlerSendMessageAtTime(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "sendMessageAtTime: msg == null");
    *ok = false;
    return r;
  }
  VObject* msg = reinterpret_cast<VObject*>(args[0].ref);
  r.i = HandlerSendAt(state, self, msg, args[1].l, false) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

Value HandlerSendMessageAtFrontOfQueue(VMState& state, VObject* self, const Value* args, size_t n,
                                       bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "sendMessageAtFrontOfQueue: msg == null");
    *ok = false;
    return r;
  }
  VObject* msg = reinterpret_cast<VObject*>(args[0].ref);
  r.i = HandlerSendAt(state, self, msg, 0, /*front=*/true) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

// sendEmptyMessage(i) / sendEmptyMessageDelayed(i, delay)
Value HandlerSendEmptyMessage(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  VObject* msg = ObtainMsgCore(state, ok);
  if (msg == nullptr) return r;
  if (n >= 1) SetIField(msg, kMsgWhat, args[0].i);
  int64_t when = UptimeNowMs();
  if (n >= 2) when += args[1].l;
  r.i = HandlerSendAt(state, self, msg, when, false) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

// sendEmptyMessageAtTime(i, when)
Value HandlerSendEmptyMessageAtTime(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  VObject* msg = ObtainMsgCore(state, ok);
  if (msg == nullptr) return r;
  if (n >= 1) SetIField(msg, kMsgWhat, args[0].i);
  int64_t when = n >= 2 ? args[1].l : UptimeNowMs();
  r.i = HandlerSendAt(state, self, msg, when, false) ? 1 : 0;
  if (state.HasPendingException()) *ok = false;
  return r;
}

// handleMessage：骨架空实现（可覆写；AOSP 空方法体）
Value HandlerHandleMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

Value HandlerDispatchMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  if (!DispatchMessage(state, self, reinterpret_cast<VObject*>(args[0].ref))) *ok = false;
  return Value{};
}

Value HandlerGetLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = GetRefField(self, kHandlerLooper);
  return r;
}

Value HandlerRemoveCallbacks(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  VObject* q = reinterpret_cast<VObject*>(GetRefField(self, kHandlerQueue));
  if (q != nullptr && n >= 1) {
    if (n == 1) {
      QueueRemoveMatching(state, q, self, reinterpret_cast<VObject*>(args[0].ref), 0, false,
                          nullptr,
                          false);
    } else {
      QueueRemoveMatching(state, q, self, reinterpret_cast<VObject*>(args[0].ref), 0, false,
                          reinterpret_cast<VObject*>(args[1].ref), true);
    }
  }
  return Value{};
}

Value HandlerRemoveMessages(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  VObject* q = reinterpret_cast<VObject*>(GetRefField(self, kHandlerQueue));
  if (q != nullptr && n >= 1) {
    if (n == 1) {
      QueueRemoveMatching(state, q, self, nullptr, args[0].i, true, nullptr, false);
    } else {
      QueueRemoveMatching(state, q, self, nullptr, args[0].i, true,
                          reinterpret_cast<VObject*>(args[1].ref), true);
    }
  }
  return Value{};
}

// removeCallbacksAndMessages(Object token)：token==null 移除本 Handler 全部消息，
// 否则移除 obj==token 的消息（AOSP MessageQueue.removeCallbacksAndMessages）。
Value HandlerRemoveCallbacksAndMessages(VMState& state, VObject* self, const Value* args,
                                        size_t n, bool* ok) {
  (void)state;
  *ok = true;
  VObject* q = reinterpret_cast<VObject*>(GetRefField(self, kHandlerQueue));
  if (q != nullptr) {
    if (n == 0 || args[0].ref == nullptr) {
      QueueRemoveMatching(state, q, self, nullptr, 0, false, nullptr, false);
    } else {
      QueueRemoveMatching(state, q, self, nullptr, 0, false,
                          reinterpret_cast<VObject*>(args[0].ref),
                          true);
    }
  }
  return Value{};
}

Value HandlerHasMessages(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = 0;
  VObject* q = reinterpret_cast<VObject*>(GetRefField(self, kHandlerQueue));
  if (q != nullptr && n >= 1) {
    int32_t what = args[0].i;
    VObject* obj = n >= 2 ? reinterpret_cast<VObject*>(args[1].ref) : nullptr;
    bool filter_obj = n >= 2;
    for (VObject* cur = reinterpret_cast<VObject*>(GetRefField(q, kMqMessages)); cur != nullptr;
         cur = MsgNext(cur)) {
      if (reinterpret_cast<VObject*>(GetRefField(cur, kMsgTarget)) != self) continue;
      if (GetIField(cur, kMsgWhat) != what) continue;
      if (filter_obj && reinterpret_cast<VObject*>(GetRefField(cur, kMsgObj)) != obj) continue;
      r.i = 1;
      break;
    }
  }
  return r;
}

Value HandlerHasCallbacks(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = 0;
  VObject* q = reinterpret_cast<VObject*>(GetRefField(self, kHandlerQueue));
  if (q != nullptr && n >= 1 && args[0].ref != nullptr) {
    for (VObject* cur = reinterpret_cast<VObject*>(GetRefField(q, kMqMessages)); cur != nullptr;
         cur = MsgNext(cur)) {
      if (reinterpret_cast<VObject*>(GetRefField(cur, kMsgTarget)) != self) continue;
      if (reinterpret_cast<VObject*>(GetRefField(cur, kMsgCallback)) == args[0].ref) {
        r.i = 1;
        break;
      }
    }
  }
  return r;
}

// ---- android.os.Process / UserHandle ----

Value ProcessKillProcess(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1) return r;
  const int32_t pid = args[0].i;
  const int32_t my_pid = state.guest.services.vm_process_id != 0
                             ? state.guest.services.vm_process_id
                             : static_cast<int32_t>(::getpid());
  if (pid != my_pid) return r;  // 单进程 VM：无权限/不存在的外部 pid 忽略
  const bool pending_launch = nestvm::runtime::HasPendingActivityLaunch();
  nestvm::runtime::LogGuestExitStack(&state, "Process.killProcess", pid, pending_launch);
  nestvm::runtime::NotifyGuestProcessExit(&state, pending_launch);
  nestvm::runtime::RequestGuestSessionStopForState(&state);
  return r;
}

Value ProcessMyPid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = state.guest.services.vm_process_id != 0
            ? state.guest.services.vm_process_id
            : static_cast<int32_t>(::getpid());
  return r;
}

namespace {
int ClampThreadNice(int priority) {
  if (priority < -20) return -20;
  if (priority > 19) return 19;
  return priority;
}
}  // namespace

Value ProcessSetThreadPriority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1) return Value{};
  const int priority = ClampThreadNice(static_cast<int>(args[0].i));
  // tid 0 表示调用线程（承载当前 guest 线程的宿主 pthread）。主线程走前台
  // top-app 调度语义：记录 guest 请求值，内核 nice 由前台/后台状态决定。
  if (CurrentThreadIsGuestMain(state)) {
    SetGuestMainThreadNice(state, priority);
  } else {
    ::setpriority(PRIO_PROCESS, 0, priority);
  }
  return Value{};
}

Value ProcessSetThreadPriorityForTid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 2) return Value{};
  const int tid = static_cast<int>(args[0].i);
  const int priority = ClampThreadNice(static_cast<int>(args[1].i));
  // guest 的 myTid() 当前投影为进程 pid（VM 主执行线程），单参数语义是
  // 绝对主流用法；这里只对当前线程投影生效，未知 tid 静默忽略。
  if (tid == 0 || tid == static_cast<int>(::getpid())) {
    if (CurrentThreadIsGuestMain(state)) {
      SetGuestMainThreadNice(state, priority);
    } else {
      ::setpriority(PRIO_PROCESS, 0, priority);
    }
  }
  return Value{};
}

Value ProcessGetThreadPriority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  int logical = 0;
  if (CurrentThreadIsGuestMain(state) &&
      GetGuestMainThreadRequestedNice(state, &logical)) {
    Value r{};
    r.i = logical;
    return r;
  }
  errno = 0;
  const int nice = ::getpriority(PRIO_PROCESS, 0);
  Value r{};
  r.i = errno == 0 ? nice : 0;
  return r;
}

Value ProcessMyTid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  // 单线程 VM 主执行流投影：Android 主线程 tid == pid
  return ProcessMyPid(state, self, args, n, ok);
}

Value ProcessMyUid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = state.guest.services.vm_uid != 0
            ? state.guest.services.vm_uid
            : static_cast<int32_t>(::getuid());
  return r;
}

Value ProcessMyUserHandle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  bool ctor_ok = true;
  Value arg{};
  arg.i = static_cast<int32_t>((state.guest.services.vm_uid != 0 ? state.guest.services.vm_uid
                                                        : static_cast<int32_t>(::getuid())) /
                               100000);
  VObject* o = NewLibObject(state, "Landroid/os/UserHandle;", {"I"}, &arg, 1, &ctor_ok);
  if (o == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Process.myUserHandle alloc failed");
    *ok = false;
    return r;
  }
  r.ref = o;
  return r;
}

// ---- android.system.Os / ErrnoException（考卷链：Os.readlink 探测面）----
// 真实 syscall 语义（readlink 失败抛 ErrnoException(functionName, errno)）。
Value OsReadlink(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.readlink: path == null");
    *ok = false;
    return r;
  }
  std::string path = Mutf8Arg(args[0]);
  char buf[4096];
  const std::string resolved_path = ProjectVmPath(path);
  ssize_t len = ::readlink(resolved_path.c_str(), buf, sizeof(buf) - 1);
  if (len < 0) {
    // ErrnoException(String functionName, int errno)
    VClass* ee = state.linker->FindClass("Landroid/system/ErrnoException;");
    VObject* ex = ee != nullptr ? state.linker->AllocObject(ee) : nullptr;
    if (ex == nullptr) {
      state.ThrowNew("Ljava/lang/RuntimeException;", "Os.readlink failed (no ErrnoException)");
      *ok = false;
      return r;
    }
    VField* fn_f = FindInstanceField(ee, "functionName");
    if (fn_f != nullptr) {
      SetRefField(ex, fn_f->offset,
                  reinterpret_cast<ObjHeader*>(state.linker->AllocString(u"readlink")));
    }
    VField* en_f = FindInstanceField(ee, "errno");
    if (en_f != nullptr) SetIField(ex, en_f->offset, errno);
    VField* msg_f = FindInstanceField(ee, "detailMessage");
    if (msg_f != nullptr) {
      std::string m = "readlink failed: errno " + std::to_string(errno);
      std::u16string u(m.begin(), m.end());
      SetRefField(ex, msg_f->offset, reinterpret_cast<ObjHeader*>(state.linker->AllocString(u)));
    }
    state.Throw(ex);
    *ok = false;
    return r;
  }
  buf[len] = '\0';
  std::string out(buf, static_cast<size_t>(len));
  std::u16string u(out.begin(), out.end());
  r.ref = state.linker->AllocString(u);
  return r;
}

namespace {
void OsThrowErrno(VMState& state, const char* function, int err) {
  VClass* ee = state.linker->FindClass("Landroid/system/ErrnoException;");
  VObject* ex = ee != nullptr ? state.linker->AllocObject(ee) : nullptr;
  if (ex == nullptr) {
    state.ThrowNew("Ljava/lang/RuntimeException;",
                   std::string("Os.") + function + " failed");
    return;
  }
  if (VField* fn_f = FindInstanceField(ee, "functionName")) {
    SetRefField(ex, fn_f->offset,
                reinterpret_cast<ObjHeader*>(state.linker->AllocString(
                    std::u16string(function, function + std::strlen(function)))));
  }
  if (VField* en_f = FindInstanceField(ee, "errno")) {
    SetIField(ex, en_f->offset, err);
  }
  if (VField* msg_f = FindInstanceField(ee, "detailMessage")) {
    std::string m = std::string(function) + " failed: errno " + std::to_string(err);
    std::u16string u(m.begin(), m.end());
    SetRefField(ex, msg_f->offset,
                reinterpret_cast<ObjHeader*>(state.linker->AllocString(u)));
  }
  state.Throw(ex);
}

VObject* OsNewFileDescriptor(VMState& state, int hostfd) {
  VClass* fd_class = state.linker->FindClass("Ljava/io/FileDescriptor;");
  VObject* fdobj = fd_class != nullptr ? state.linker->AllocObject(fd_class) : nullptr;
  if (fdobj == nullptr) return nullptr;
  FDSetHostFd(fdobj, hostfd);
  return fdobj;
}

bool OsCallNoArg(VMState& state, VObject* target, const char* name,
                 const char* ret, Value* out, bool* ok) {
  VMethod probe;
  probe.name = name;
  probe.return_type = ret;
  VMethod* method = target != nullptr ? target->klass->FindInterfaceImpl(&probe) : nullptr;
  if (method == nullptr) return false;
  Value args[1] = {};
  args[0].ref = target;
  return InvokeMethod(state, method, args, 1, out) && *ok;
}
}  // namespace

Value OsSocket(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value result{};
  if (n < 3) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.socket: missing arguments");
    *ok = false;
    return result;
  }
  int fd;
  do {
    fd = ::socket(args[0].i, args[1].i, args[2].i);
  } while (fd < 0 && errno == EINTR);
  if (fd < 0) {
    OsThrowErrno(state, "socket", errno);
    *ok = false;
    return result;
  }
  VObject* fdobj = OsNewFileDescriptor(state, fd);
  if (fdobj == nullptr) {
    ::close(fd);
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Os.socket FileDescriptor");
    *ok = false;
    return result;
  }
  result.ref = fdobj;
  return result;
}

Value OsConnect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value result{};
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.connect: null argument");
    *ok = false;
    return result;
  }
  VObject* fdobj = static_cast<VObject*>(args[0].ref);
  VObject* address = static_cast<VObject*>(args[1].ref);
  const int fd = FDHostFd(fdobj);
  if (fd < 0) {
    OsThrowErrno(state, "connect", EBADF);
    *ok = false;
    return result;
  }
  Value inet{};
  Value port{};
  if (!OsCallNoArg(state, address, "getAddress", "Ljava/net/InetAddress;", &inet, ok)) {
    if (*ok) {
      state.ThrowNew("Ljava/net/SocketException;", "Unsupported socket address");
      *ok = false;
    }
    return result;
  }
  if (!OsCallNoArg(state, address, "getPort", "I", &port, ok)) {
    if (*ok) {
      state.ThrowNew("Ljava/net/SocketException;", "Unsupported socket address");
      *ok = false;
    }
    return result;
  }
  if (inet.ref == nullptr) {
    state.ThrowNew("Ljava/net/SocketException;", "Unresolved address");
    *ok = false;
    return result;
  }
  sockaddr_storage ss{};
  socklen_t slen = 0;
  if (!InetToSockaddr(state, static_cast<VObject*>(inet.ref), port.i, &ss, &slen, ok)) {
    return result;
  }
  std::string adapt_error;
  if (!AdaptSockaddrForSocket(fd, &ss, &slen, &adapt_error)) {
    state.ThrowNew("Ljava/net/SocketException;", adapt_error);
    *ok = false;
    return result;
  }
  int rc;
  do {
    rc = ::connect(fd, reinterpret_cast<sockaddr*>(&ss), slen);
  } while (rc < 0 && errno == EINTR);
  if (rc < 0) {
    OsThrowErrno(state, "connect", errno);
    *ok = false;
  }
  return result;
}

Value OsClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.close: null FileDescriptor");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = static_cast<VObject*>(args[0].ref);
  const int fd = FDHostFd(fdobj);
  if (fd < 0) return Value{};
  FDSetHostFd(fdobj, -1);
  if (::close(fd) != 0) {
    OsThrowErrno(state, "close", errno);
    *ok = false;
  }
  return Value{};
}

Value OsDup(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value result{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.dup: null FileDescriptor");
    *ok = false;
    return result;
  }
  const int fd = FDHostFd(static_cast<VObject*>(args[0].ref));
  if (fd < 0) {
    OsThrowErrno(state, "dup", EBADF);
    *ok = false;
    return result;
  }
  int dupfd;
  do {
    dupfd = ::dup(fd);
  } while (dupfd < 0 && errno == EINTR);
  if (dupfd < 0) {
    OsThrowErrno(state, "dup", errno);
    *ok = false;
    return result;
  }
  VObject* fdobj = OsNewFileDescriptor(state, dupfd);
  if (fdobj == nullptr) {
    ::close(dupfd);
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Os.dup FileDescriptor");
    *ok = false;
    return result;
  }
  result.ref = fdobj;
  return result;
}

Value OsChmod(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.chmod: path == null");
    *ok = false;
    return Value{};
  }
  const std::string path = ProjectVmPath(Mutf8Arg(args[0]));
  if (::chmod(path.c_str(), static_cast<mode_t>(args[1].i)) != 0) {
    OsThrowErrno(state, "chmod", errno);
    *ok = false;
  }
  return Value{};
}

Value OsLstat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.lstat: path == null");
    *ok = false;
    return r;
  }
  const std::string guest_path = Mutf8Arg(args[0]);
  const bool is_apk_path =
      guest_path.rfind("/data/app/", 0) == 0 &&
      guest_path.size() >= 4 &&
      guest_path.compare(guest_path.size() - 4, 4, ".apk") == 0;
  const std::string path = ProjectVmPath(guest_path);
  struct stat value {};
  if (::lstat(path.c_str(), &value) != 0) {
    const int saved_errno = errno;
    VClass* ee = state.linker->FindClass("Landroid/system/ErrnoException;");
    VObject* ex = ee != nullptr ? state.linker->AllocObject(ee) : nullptr;
    if (ex == nullptr) {
      state.ThrowNew("Ljava/lang/RuntimeException;", "Os.lstat failed");
      *ok = false;
      return r;
    }
    if (VField* fn_f = FindInstanceField(ee, "functionName")) {
      SetRefField(ex, fn_f->offset,
                  reinterpret_cast<ObjHeader*>(state.linker->AllocString(u"lstat")));
    }
    if (VField* en_f = FindInstanceField(ee, "errno")) {
      SetIField(ex, en_f->offset, saved_errno);
    }
    state.Throw(ex);
    *ok = false;
    return r;
  }
  VClass* cls = state.linker->FindClass("Landroid/system/StructStat;");
  VObject* stat = cls != nullptr ? state.linker->AllocObject(cls) : nullptr;
  if (stat == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Os.lstat StructStat");
    *ok = false;
    return r;
  }
  SetLField(stat, 0, static_cast<int64_t>(value.st_dev));
  SetLField(stat, 8, static_cast<int64_t>(value.st_ino));
  SetIField(stat, 16, static_cast<int32_t>(
                          is_apk_path ? (0100644) : value.st_mode));
  SetLField(stat, 24, static_cast<int64_t>(value.st_nlink));
  // Guest process identity is projected consistently across Java/native/stat.
  const int32_t guest_uid = state.guest.services.vm_uid != 0
                                ? state.guest.services.vm_uid
                                : static_cast<int32_t>(GetContextProcessUid());
  const int32_t stat_uid =
      is_apk_path ? 1000
                  : (guest_uid != 0 ? guest_uid : static_cast<int32_t>(::getuid()));
  const int32_t stat_gid =
      is_apk_path ? 1000
                  : (guest_uid != 0 ? guest_uid : static_cast<int32_t>(::getgid()));
  SetIField(stat, 32, stat_uid);
  SetIField(stat, 40, stat_gid);
  SetLField(stat, 48, static_cast<int64_t>(value.st_rdev));
  SetLField(stat, 56, static_cast<int64_t>(value.st_size));
  SetLField(stat, 64, static_cast<int64_t>(value.st_blksize));
  SetLField(stat, 72, static_cast<int64_t>(value.st_blocks));
  SetLField(stat, 80, static_cast<int64_t>(value.st_atime));
  SetLField(stat, 88, static_cast<int64_t>(value.st_mtime));
  SetLField(stat, 96, static_cast<int64_t>(value.st_ctime));
  r.ref = stat;
  return r;
}

Value OsLseek(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 3) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.lseek: missing arguments");
    *ok = false;
    return r;
  }
  VObject* fdobj = n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  int hostfd = -1;
  if (fdobj != nullptr) {
    if (VField* fd_f = FindInstanceField(fdobj->klass, "fd")) {
      hostfd = GetIField(fdobj, fd_f->offset);
    }
  }
  auto throw_errno = [&](int err) {
    VClass* ee = state.linker->FindClass("Landroid/system/ErrnoException;");
    VObject* ex = ee != nullptr ? state.linker->AllocObject(ee) : nullptr;
    if (ex == nullptr) {
      state.ThrowNew("Ljava/lang/RuntimeException;", "Os.lseek failed");
    } else {
      if (VField* fn_f = FindInstanceField(ee, "functionName")) {
        SetRefField(ex, fn_f->offset,
                    reinterpret_cast<ObjHeader*>(state.linker->AllocString(u"lseek")));
      }
      if (VField* en_f = FindInstanceField(ee, "errno")) {
        SetIField(ex, en_f->offset, err);
      }
      if (VField* msg_f = FindInstanceField(ee, "detailMessage")) {
        std::string msg = "lseek failed: errno " + std::to_string(err);
        SetRefField(ex, msg_f->offset,
                    reinterpret_cast<ObjHeader*>(
                        state.linker->AllocString(std::u16string(msg.begin(), msg.end()))));
      }
      state.Throw(ex);
    }
    *ok = false;
  };
  if (hostfd < 0) {
    throw_errno(EBADF);
    return r;
  }
  const off_t result =
      ::lseek(hostfd, static_cast<off_t>(args[1].l), static_cast<int>(args[2].i));
  if (result == static_cast<off_t>(-1)) {
    throw_errno(errno);
    return r;
  }
  r.l = static_cast<int64_t>(result);
  return r;
}

Value OsPosixFallocate(VMState& state, VObject* self, const Value* args,
                       size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 3 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;",
                   "Os.posix_fallocate: null FileDescriptor");
    *ok = false;
    return Value{};
  }
  const int fd = FDHostFd(static_cast<VObject*>(args[0].ref));
  if (fd < 0) {
    OsThrowErrno(state, "posix_fallocate", EBADF);
    *ok = false;
    return Value{};
  }
  const off_t offset = static_cast<off_t>(args[1].l);
  const off_t length = static_cast<off_t>(args[2].l);
  if (offset < 0 || length <= 0) {
    OsThrowErrno(state, "posix_fallocate", EINVAL);
    *ok = false;
    return Value{};
  }
#if defined(__ANDROID__) || defined(__linux__)
  int rc = ::posix_fallocate(fd, offset, length);
  if (rc == -1) rc = errno;
#else
  int rc = 0;
  struct stat st {};
  if (::fstat(fd, &st) != 0) {
    rc = errno;
  } else if (offset + length > static_cast<off_t>(st.st_size)) {
    if (::ftruncate(fd, offset + length) != 0) rc = errno;
  }
#endif
  if (rc != 0) {
    OsThrowErrno(state, "posix_fallocate", rc);
    *ok = false;
  }
  return Value{};
}

Value OsMmap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 6) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.mmap: missing arguments");
    *ok = false;
    return r;
  }
  const uintptr_t address = static_cast<uintptr_t>(args[0].l);
  const size_t byte_count = static_cast<size_t>(args[1].l);
  const int prot = args[2].i;
  const int flags = args[3].i;
  int hostfd = -1;
  if (args[4].ref != nullptr) {
    hostfd = FDHostFd(static_cast<VObject*>(args[4].ref));
    if (hostfd < 0) {
      OsThrowErrno(state, "mmap", EBADF);
      *ok = false;
      return r;
    }
  }
  const off_t offset = static_cast<off_t>(args[5].l);
  void* mapped = ::mmap(reinterpret_cast<void*>(address), byte_count, prot, flags,
                        hostfd, offset);
  if (mapped == MAP_FAILED) {
    OsThrowErrno(state, "mmap", errno);
    *ok = false;
    return r;
  }
  r.l = static_cast<int64_t>(reinterpret_cast<intptr_t>(mapped));
  return r;
}

Value OsMunmap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 2) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.munmap: missing arguments");
    *ok = false;
    return Value{};
  }
  if (::munmap(reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].l)),
               static_cast<size_t>(args[1].l)) != 0) {
    OsThrowErrno(state, "munmap", errno);
    *ok = false;
  }
  return Value{};
}

Value OsMprotect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 3) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.mprotect: missing arguments");
    *ok = false;
    return Value{};
  }
  if (::mprotect(reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].l)),
                 static_cast<size_t>(args[1].l), args[2].i) != 0) {
    OsThrowErrno(state, "mprotect", errno);
    *ok = false;
  }
  return Value{};
}

Value OsMsync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 3) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.msync: missing arguments");
    *ok = false;
    return Value{};
  }
  if (::msync(reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].l)),
              static_cast<size_t>(args[1].l), args[2].i) != 0) {
    OsThrowErrno(state, "msync", errno);
    *ok = false;
  }
  return Value{};
}

Value OsMadvise(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 3) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.madvise: missing arguments");
    *ok = false;
    return Value{};
  }
  if (::madvise(reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].l)),
                static_cast<size_t>(args[1].l), args[2].i) != 0) {
    OsThrowErrno(state, "madvise", errno);
    *ok = false;
  }
  return Value{};
}

Value OsMlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 2) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.mlock: missing arguments");
    *ok = false;
    return Value{};
  }
  if (::mlock(reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].l)),
              static_cast<size_t>(args[1].l)) != 0) {
    OsThrowErrno(state, "mlock", errno);
    *ok = false;
  }
  return Value{};
}

Value OsMunlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 2) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Os.munlock: missing arguments");
    *ok = false;
    return Value{};
  }
  if (::munlock(reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].l)),
                static_cast<size_t>(args[1].l)) != 0) {
    OsThrowErrno(state, "munlock", errno);
    *ok = false;
  }
  return Value{};
}

Value OsFtruncate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.ftruncate: null FileDescriptor");
    *ok = false;
    return Value{};
  }
  const int fd = FDHostFd(static_cast<VObject*>(args[0].ref));
  if (fd < 0) {
    OsThrowErrno(state, "ftruncate", EBADF);
    *ok = false;
    return Value{};
  }
  if (::ftruncate(fd, static_cast<off_t>(args[1].l)) != 0) {
    OsThrowErrno(state, "ftruncate", errno);
    *ok = false;
  }
  return Value{};
}

Value OsFsync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.fsync: null FileDescriptor");
    *ok = false;
    return Value{};
  }
  const int fd = FDHostFd(static_cast<VObject*>(args[0].ref));
  if (fd < 0) {
    OsThrowErrno(state, "fsync", EBADF);
    *ok = false;
    return Value{};
  }
  if (::fsync(fd) != 0) {
    OsThrowErrno(state, "fsync", errno);
    *ok = false;
  }
  return Value{};
}

Value OsFdatasync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.fdatasync: null FileDescriptor");
    *ok = false;
    return Value{};
  }
  const int fd = FDHostFd(static_cast<VObject*>(args[0].ref));
  if (fd < 0) {
    OsThrowErrno(state, "fdatasync", EBADF);
    *ok = false;
    return Value{};
  }
  if (::fdatasync(fd) != 0) {
    OsThrowErrno(state, "fdatasync", errno);
    *ok = false;
  }
  return Value{};
}

Value OsGetxattr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.getxattr: path == null");
    *ok = false;
    return r;
  }
  const std::string xattr_path = Mutf8Arg(args[0]);
  const bool is_apk_xattr =
      xattr_path.rfind("/data/app/", 0) == 0 &&
      xattr_path.size() >= 4 &&
      xattr_path.compare(xattr_path.size() - 4, 4, ".apk") == 0;
  const int32_t uid = state.guest.services.vm_uid != 0
                          ? state.guest.services.vm_uid
                          : static_cast<int32_t>(GetContextProcessUid());
  const int32_t app_id = uid >= 10'000 ? uid - 10'000 : uid;
  const int32_t low = app_id & 0xff;
  const int32_t high = 256 + ((app_id >> 8) & 0xff);
  const std::string label =
      is_apk_xattr
          ? "u:object_r:apk_data_file:s0"
          : ("u:r:untrusted_app:s0:c" + std::to_string(low) + ",c" +
             std::to_string(high) + ",c512,c768");
  VClass* byte_cls = state.linker->PrimitiveClass('B');
  VClass* array_cls = byte_cls != nullptr ? state.linker->FindArrayClass(byte_cls) : nullptr;
  VArray* bytes = array_cls != nullptr
                      ? state.linker->AllocArray(array_cls, static_cast<int32_t>(label.size() + 1))
                      : nullptr;
  if (bytes == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Os.getxattr result");
    *ok = false;
    return r;
  }
  if (!label.empty()) std::memcpy(bytes->data(), label.data(), label.size());
  bytes->data()[label.size()] = 0;
  r.ref = reinterpret_cast<ObjHeader*>(bytes);
  return r;
}

Value OsUname(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  struct utsname host {};
  ::uname(&host);
  VClass* cls = state.linker->FindClass("Landroid/system/StructUtsname;");
  VObject* value = cls != nullptr ? state.linker->AllocObject(cls) : nullptr;
  if (value == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Os.uname result");
    *ok = false;
    return r;
  }
  auto set_string = [&](uint32_t offset, const char* text) {
    std::u16string chars;
    AppendUtf16(&chars, text);
    SetRefField(value, offset,
                reinterpret_cast<ObjHeader*>(state.linker->AllocString(chars)));
  };
  set_string(0, "Linux");
  set_string(8, "localhost");
  set_string(16, "6.6.30-android15-8-gdd9c02ccfe27-ab11987101-4k");
  set_string(24, "#1 SMP PREEMPT");
  set_string(32, "aarch64");
  r.ref = value;
  return r;
}

Value OsSysconf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  const int32_t name = n >= 1 ? args[0].i : -1;
  if (name == 96 || name == 97) {  // _SC_NPROCESSORS_CONF / _SC_NPROCESSORS_ONLN
    r.l = std::max(1u, std::thread::hardware_concurrency());
  } else if (name == 39) {  // _SC_PAGESIZE
    r.l = 4096;
  } else if (name == 98) {
    r.l = ::sysconf(_SC_PHYS_PAGES);
  } else if (name == 99) {
#if defined(_SC_AVPHYS_PAGES)
    r.l = ::sysconf(_SC_AVPHYS_PAGES);
#else
    r.l = -1;
#endif
  } else {
    r.l = -1;
  }
  return r;
}

Value OsSetenv(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  if (n >= 3) {
    const std::string name = Mutf8Arg(args[0]);
    const std::string value = Mutf8Arg(args[1]);
    const bool overwrite = args[2].i != 0;
    if (!name.empty() && name.find('=') == std::string::npos) {
      ::setenv(name.c_str(), value.c_str(), overwrite ? 1 : 0);
    }
  }
  return Value{};
}

Value OsAccess(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value result{};
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.access: path == null");
    *ok = false;
    return result;
  }
  const std::string path = ProjectVmPath(Mutf8Arg(args[0]));
  result.i = ::access(path.c_str(), static_cast<int>(args[1].i)) == 0 ? 1 : 0;
  return result;
}

Value OsSymlink(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.symlink: null path");
    *ok = false;
    return Value{};
  }
  const std::string target = Mutf8Arg(args[0]);
  const std::string link_path = ProjectVmPath(Mutf8Arg(args[1]));
  if (::symlink(target.c_str(), link_path.c_str()) != 0) {
    state.ThrowNew("Ljava/lang/RuntimeException;",
                   "symlink failed: errno " + std::to_string(errno));
    *ok = false;
  }
  return Value{};
}

Value OsStatvfs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value result{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Os.statvfs: path == null");
    *ok = false;
    return result;
  }
  struct statvfs value {};
  const std::string path = ProjectVmPath(Mutf8Arg(args[0]));
  if (::statvfs(path.c_str(), &value) != 0) {
    state.ThrowNew("Ljava/lang/RuntimeException;",
                   "statvfs failed: errno " + std::to_string(errno));
    *ok = false;
    return result;
  }
  VClass* klass = state.linker->FindClass("Landroid/system/StructStatVfs;");
  VObject* out = klass != nullptr ? state.linker->AllocObject(klass) : nullptr;
  if (out == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Os.statvfs result");
    *ok = false;
    return result;
  }
  SetLField(out, 0, static_cast<int64_t>(value.f_bsize));
  SetLField(out, 8, static_cast<int64_t>(value.f_frsize));
  SetLField(out, 16, static_cast<int64_t>(value.f_blocks));
  SetLField(out, 24, static_cast<int64_t>(value.f_bfree));
  SetLField(out, 32, static_cast<int64_t>(value.f_bavail));
  SetLField(out, 40, static_cast<int64_t>(value.f_files));
  SetLField(out, 48, static_cast<int64_t>(value.f_ffree));
  SetLField(out, 56, static_cast<int64_t>(value.f_favail));
  SetLField(out, 64, static_cast<int64_t>(value.f_fsid));
  SetLField(out, 72, static_cast<int64_t>(value.f_flag));
  SetLField(out, 80, static_cast<int64_t>(value.f_namemax));
  result.ref = out;
  return result;
}

Value WebViewCurrentPackage(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VClass* cls = state.linker->FindClass("Landroid/webkit/WebView;");
  if (cls == nullptr) return r;
  for (const VField& field : cls->static_fields) {
    if (field.name == "sCurrentPackageInfo" &&
        field.offset < cls->static_storage.size()) {
      r.ref = cls->static_storage[field.offset].ref;
      break;
    }
  }
  return r;
}

Value OsMyPid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return ProcessMyPid(state, self, args, n, ok);
}

Value OsGetPpid(VMState& state, VObject* self, const Value* args, size_t n,
                bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = state.guest.services.vm_parent_process_id != 0
            ? state.guest.services.vm_parent_process_id
            : static_cast<int32_t>(::getppid());
  return r;
}

Value OsMyUid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return ProcessMyUid(state, self, args, n, ok);
}

Value OsMyGid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.i = static_cast<int32_t>(::getgid());
  return result;
}

Value PMGetPackageUid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  const uint32_t ctx_uid = GetContextProcessUid();
  r.i = state.guest.services.vm_uid != 0
            ? state.guest.services.vm_uid
            : static_cast<int32_t>(ctx_uid != 0 ? ctx_uid : 10000);
  return r;
}

// ErrnoException(String functionName, int errno)：字段 + detailMessage（getMessage 继承面）
Value ErrnoExceptionInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 1) {
    VField* fn_f = FindInstanceField(self->klass, "functionName");
    if (fn_f != nullptr) SetRefField(self, fn_f->offset, args[0].ref);
  }
  if (n >= 2) {
    VField* en_f = FindInstanceField(self->klass, "errno");
    if (en_f != nullptr) SetIField(self, en_f->offset, args[1].i);
    std::string fn = n >= 1 && args[0].ref != nullptr
                         ? static_cast<VString*>(args[0].ref)->ToModifiedUtf8()
                         : "?";
    std::string m = fn + " failed: errno " + std::to_string(args[1].i);
    std::u16string u(m.begin(), m.end());
    VField* msg_f = FindInstanceField(self->klass, "detailMessage");
    if (msg_f != nullptr) {
      SetRefField(self, msg_f->offset,
                  reinterpret_cast<ObjHeader*>(state.linker->AllocString(u)));
    }
  }
  return Value{};
}

// ---- android.os.SystemClock ----

Value SCUptimeMillis(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.l = UptimeNowMs();
  return r;
}

Value SCElapsedRealtime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  // AOSP：elapsedRealtime 是自开机起的单调时钟，与 uptimeMillis 同基准（仅
  // 多计深睡，唤醒态近似相等），绝不是 Unix epoch 墙钟。旧实现返回墙钟会让
  // 应用用 elapsedRealtime 计算的 Handler when 变成 1.7e12，主 Looper 永远
  // 排不到期，延迟消息队列无限增长并把 enqueueMessage 拖成 O(n) 100% CPU。
  r.l = UptimeNowMs();
  return r;
}

Value SCElapsedRealtimeNanos(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.l = UptimeNowMs() * 1000000LL;
  return r;
}

Value SCSleep(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  int64_t ms = n >= 1 ? args[0].l : 0;
  if (ms < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "sleep: negative");
    *ok = false;
    return Value{};
  }
  if (ms > 0) {
    struct timespec ts;
    ts.tv_sec = static_cast<time_t>(ms / 1000);
    ts.tv_nsec = static_cast<long>((ms % 1000) * 1000000L);
    nanosleep(&ts, nullptr);
  }
  *ok = true;
  return Value{};
}


}  // namespace nestvm::runtime
