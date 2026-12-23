#include "core/event_loop.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "core/scope_state.h"
#include "core/session_data.h"
#include "core/vm_types.h"

#if defined(__linux__)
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
  return SessionDataFor<GuestEventLoopState>(owner);
}
}  // namespace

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
  std::lock_guard<std::mutex> lock(el.mu);
#if defined(__linux__)
  if (el.fd >= 0) {
    uint64_t one = 1;
    ssize_t ignored = write(el.fd, &one, sizeof(one));
    (void)ignored;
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
