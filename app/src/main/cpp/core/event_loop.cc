#include "core/event_loop.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "core/scope_state.h"
#include "core/session_data.h"
#include "core/vm_types.h"

#if defined(__linux__)
#include <android/log.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#endif

namespace nestvm::runtime {
// ---- 会话事件循环唤醒原语（Android/Linux: eventfd + epoll；其他平台: cv）----
// 每 VMState 一份（多 AppProcess 常驻：后台会话的 looper 等待/唤醒互不串扰）。
namespace {
struct GuestEventLoopState {
  std::mutex mu;
  // 该 eventfd 所属会话（仅用于识别「本线程正在跑该会话 UI tick」）。每次解析都会
  // 写同一个值，用原子量避免与唤醒路径的无锁读形成数据竞争。
  std::atomic<VMState*> owner{nullptr};
#if defined(__linux__)
  int epfd = -1;
  int fd = -1;
  ~GuestEventLoopState() {
    if (epfd >= 0) close(epfd);
    if (fd >= 0) close(fd);
  }
#else
  std::condition_variable cv;
  bool pending = false;
#endif
};

GuestEventLoopState& EventLoopFor(VMState* state) {
  VMState* owner = state != nullptr ? state : scope::CurrentVMState();
  GuestEventLoopState& el = SessionDataFor<GuestEventLoopState>(owner);
  el.owner.store(owner, std::memory_order_relaxed);
  return el;
}

// 本线程正在执行 UI tick 的会话（未执行时为 nullptr）。
thread_local const VMState* t_ui_tick_state = nullptr;
}  // namespace

void GuestEventLoopUiTickBegin(VMState* state) { t_ui_tick_state = state; }

void GuestEventLoopUiTickEnd(VMState* state) {
  if (t_ui_tick_state == state) t_ui_tick_state = nullptr;
}

void GuestEventLoopInit() {
  GuestEventLoopState& el = EventLoopFor(nullptr);
  std::lock_guard<std::mutex> lock(el.mu);
#if defined(__linux__)
  if (el.epfd >= 0) return;
  int epfd = epoll_create1(EPOLL_CLOEXEC);
  if (epfd < 0) return;
  int efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (efd < 0) {
    close(epfd);
    return;
  }
  epoll_event ev{};
  ev.events = EPOLLIN;
  ev.data.fd = efd;
  if (epoll_ctl(epfd, EPOLL_CTL_ADD, efd, &ev) != 0) {
    close(efd);
    close(epfd);
    return;
  }
  el.epfd = epfd;
  el.fd = efd;
#else
  el.pending = false;
#endif
}

void GuestEventLoopClose() {
  GuestEventLoopState& el = EventLoopFor(nullptr);
  std::lock_guard<std::mutex> lock(el.mu);
#if defined(__linux__)
  if (el.epfd >= 0) {
    close(el.epfd);
    el.epfd = -1;
  }
  if (el.fd >= 0) {
    close(el.fd);
    el.fd = -1;
  }
#else
  el.pending = false;
#endif
}

void GuestEventLoopWakeForState(VMState* state);
int GuestEventLoopWaitMsForState(VMState* state, int timeout_ms);

void GuestEventLoopWake() { GuestEventLoopWakeForState(nullptr); }

void GuestEventLoopWakeForState(VMState* state) {
  GuestEventLoopState& el = EventLoopFor(state);
  // 不能因为「本线程正在执行 UI tick」就跳过写 eventfd：同一 VMState 的
  // eventfd 同时被主循环与 guest HandlerThread/Looper 线程的 MessageQueue
  // 等待（VmThreadWaitEventLoop）。跳过会导致停止/取消时其它等待线程永久
  // 睡在 epoll_wait(-1)，会话收尾卡死、整份 RuntimeContext 无法释放。
  // 一次 eventfd write 成本很低，正确性优先。
  std::lock_guard<std::mutex> lock(el.mu);
#if defined(__linux__)
  if (el.fd >= 0) {
    uint64_t one = 1;
    ssize_t ignored = write(el.fd, &one, sizeof(one));
    if (ignored >= 0) {
      static std::atomic<int> logged_wake{0};
      if (logged_wake.fetch_add(1, std::memory_order_relaxed) < 4) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                            "evloop_wake host_tid=%d state=%p fd=%d",
                            (int)::gettid(), (void*)state, el.fd);
      }
    }
  }
#else
  el.pending = true;
  el.cv.notify_all();
#endif
}

// timeout_ms < 0 = 无限等待；返回 1=被事件唤醒，0=超时，-1=未初始化/错误。
int GuestEventLoopWaitMs(int timeout_ms) { return GuestEventLoopWaitMsForState(nullptr, timeout_ms); }

int GuestEventLoopWaitMsForState(VMState* state, int timeout_ms) {
  GuestEventLoopState& el = EventLoopFor(state);
  std::unique_lock<std::mutex> lock(el.mu);
#if defined(__linux__)
  if (el.epfd < 0 || el.fd < 0) {
    lock.unlock();
    std::this_thread::sleep_for(std::chrono::milliseconds(
        timeout_ms < 0 ? 50 : (timeout_ms > 50 ? 50 : timeout_ms)));
    return 0;
  }
  // epoll_wait 前先释放锁，避免唤醒被互斥锁序列化。
  int epfd = el.epfd;
  int efd = el.fd;
  lock.unlock();
  if (timeout_ms < 0) {
    static thread_local int logged_wait = 0;
    if (logged_wait < 2) {
      ++logged_wait;
      __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                          "evloop_wait_inf host_tid=%d state=%p epfd=%d fd=%d",
                          (int)::gettid(), (void*)state, epfd, efd);
    }
  }
  epoll_event ev{};
  int n = epoll_wait(epfd, &ev, 1, timeout_ms);
  if (n > 0) {
    uint64_t value = 0;
    ssize_t ignored = read(efd, &value, sizeof(value));
    (void)ignored;
    return 1;
  }
  return 0;
#else
  if (timeout_ms < 0) {
    el.cv.wait(lock, [&] { return el.pending; });
  } else {
    el.cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                   [&] { return el.pending; });
  }
  if (!el.pending) return 0;
  el.pending = false;
  return 1;
#endif
}

}  // namespace nestvm::runtime
