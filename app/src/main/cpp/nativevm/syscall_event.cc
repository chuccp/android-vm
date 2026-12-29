#include "nativevm/syscall_runtime.h"
#include "nativevm/vm_signal.h"
#include "nativevm/syscall_internal.h"

#include <poll.h>
#include <android/log.h>

namespace nestvm::nativevm {
using namespace syscall_internal;

GuestSyscallResult GuestSyscallDispatcher::Poll(uint64_t fds, uint64_t count,
                                                int timeout) {
  if (count > 65536 || (count != 0 &&
                        !address_space_.IsReadable(fds, count * 8))) {
    return GuestSyscallResult::Error(EFAULT);
  }
  GuestThread *current_thread = threads_.Current();
  if (current_thread != nullptr && current_thread->should_cancel_at_point()) {
    return GuestSyscallResult::Error(EINTR);
  }
  std::vector<pollfd> host_fds(static_cast<size_t>(count));
  std::vector<uint16_t> guest_events(static_cast<size_t>(count), 0);
  std::vector<bool> virtual_fds(static_cast<size_t>(count), false);
  std::vector<std::shared_ptr<EventState>> event_states(
      static_cast<size_t>(count));
  std::vector<std::shared_ptr<TimerState>> timer_states(
      static_cast<size_t>(count));
  std::vector<std::shared_ptr<SignalFdState>> signal_states(
      static_cast<size_t>(count));
  for (uint64_t index = 0; index < count; ++index) {
    uint32_t guest_fd = 0;
    uint16_t events = 0;
    address_space_.ReadU32(fds + index * 8, &guest_fd);
    address_space_.ReadU16(fds + index * 8 + 4, &events);
    guest_events[static_cast<size_t>(index)] = events;
    pollfd entry{};
    entry.events = events;
    entry.fd = -1;
    if (static_cast<int32_t>(guest_fd) >= 0) {
      FdEntry source;
      {
        std::lock_guard<std::mutex> lock(fd_mutex_);
        auto found = files_.find(guest_fd);
        if (found != files_.end()) {
          source = found->second;
        } else {
          entry.events = 0;
        }
      }
      if (entry.events != 0 || guest_fd == 0) {
        entry.fd = source.host_fd;
        virtual_fds[static_cast<size_t>(index)] = source.host_fd < 0;
        event_states[static_cast<size_t>(index)] = source.event;
        timer_states[static_cast<size_t>(index)] = source.timer;
        signal_states[static_cast<size_t>(index)] = source.signal_fd;
      }
    }
    host_fds[static_cast<size_t>(index)] = entry;
  }
  const int cancellation_fd =
      current_thread != nullptr ? current_thread->cancellation_wake_fd() : -1;
  if (cancellation_fd >= 0) {
    pollfd wake{};
    wake.fd = cancellation_fd;
    wake.events = POLLIN;
    host_fds.push_back(wake);
  }
  int effective_timeout = timeout;
  const auto now = std::chrono::steady_clock::now();
  for (const auto &timer : timer_states) {
    effective_timeout =
        TimerPollTimeout(timer, now, effective_timeout);
  }
  if (std::any_of(signal_states.begin(), signal_states.end(),
                  [](const auto &state) { return state != nullptr; }) &&
      (effective_timeout < 0 || effective_timeout > 10)) {
    effective_timeout = 10;
  }
  const int result = ::poll(host_fds.data(),
                            static_cast<nfds_t>(host_fds.size()),
                            effective_timeout);
  if (result < 0) return GuestSyscallResult::Error(errno);
  if (cancellation_fd >= 0 &&
      (host_fds.back().revents & POLLIN) != 0) {
    return GuestSyscallResult::Error(EINTR);
  }
  int ready_count = 0;
  for (uint64_t index = 0; index < count; ++index) {
    uint16_t revents = host_fds[static_cast<size_t>(index)].revents;
    if (virtual_fds[static_cast<size_t>(index)]) {
      const uint16_t requested = guest_events[static_cast<size_t>(index)];
      revents = requested & static_cast<uint16_t>(POLLIN | POLLOUT);
      if (event_states[static_cast<size_t>(index)] != nullptr) {
        std::lock_guard<std::mutex> lock(
            event_states[static_cast<size_t>(index)]->mutex);
        const auto &event = event_states[static_cast<size_t>(index)];
        revents = 0;
        if (event->counter != 0) revents |= requested & POLLIN;
        if (event->counter < 0xfffffffffffffffeull)
          revents |= requested & POLLOUT;
      } else if (timer_states[static_cast<size_t>(index)] != nullptr) {
        revents = 0;
        if (TimerReadable(timer_states[static_cast<size_t>(index)],
                          std::chrono::steady_clock::now())) {
          revents |= requested & POLLIN;
        }
      } else if (signal_states[static_cast<size_t>(index)] != nullptr) {
        revents = 0;
        if (signals_ != nullptr &&
            signals_->HasPendingSignal(
                signal_states[static_cast<size_t>(index)]->mask)) {
          revents |= requested & POLLIN;
        }
      }
    }
    address_space_.WriteU16(fds + index * 8 + 6, revents);
    if (revents != 0) ++ready_count;
  }
  return GuestSyscallResult::Ok(static_cast<uint64_t>(ready_count));
}

GuestSyscallResult GuestSyscallDispatcher::PPoll(
    uint64_t fds, uint64_t count, uint64_t timeout, uint64_t sigmask) {
  if (sigmask != 0) return GuestSyscallResult::Error(ENOTSUP);
  int timeout_ms = -1;
  if (timeout != 0) {
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(timeout, &seconds) ||
        !address_space_.ReadU64(timeout + 8, &nanoseconds) ||
        nanoseconds >= 1000000000ULL) {
      return GuestSyscallResult::Error(EINVAL);
    }
    if (seconds > static_cast<uint64_t>(INT_MAX / 1000)) {
      timeout_ms = INT_MAX;
    } else {
      const uint64_t milliseconds =
          seconds * 1000 + (nanoseconds + 999999ULL) / 1000000ULL;
      timeout_ms =
          static_cast<int>(std::min<uint64_t>(milliseconds, INT_MAX));
    }
  }
  return Poll(fds, count, timeout_ms);
}

GuestSyscallResult GuestSyscallDispatcher::PSelect(
    uint64_t nfds, uint64_t read_set, uint64_t write_set, uint64_t except_set,
    uint64_t timeout, bool timeout_is_timespec, uint64_t sigmask) {
  constexpr size_t kGuestFdSetBytes = 128;
  if (nfds > FD_SETSIZE) return GuestSyscallResult::Error(EINVAL);
  if (sigmask != 0) return GuestSyscallResult::Error(ENOTSUP);
  GuestThread *current_thread = threads_.Current();
  if (current_thread != nullptr && current_thread->should_cancel_at_point()) {
    return GuestSyscallResult::Error(EINTR);
  }
  // Linux/bionic select 语义：只访问覆盖位 [0, nfds) 的 (nfds+7)/8 字节。
  // 调用方的位图缓冲经常按需分配（如 tnet 只给 nfds/8 字节），多写会踩坏
  // 相邻堆对象（此前稳定复现的 libtnet hash_table 被清零即源于此）。
  const size_t fd_set_bytes = static_cast<size_t>((nfds + 7) / 8);
  if (fd_set_bytes != 0) {
    if ((read_set != 0 &&
         !address_space_.IsWritable(read_set, fd_set_bytes)) ||
        (write_set != 0 &&
         !address_space_.IsWritable(write_set, fd_set_bytes)) ||
        (except_set != 0 &&
         !address_space_.IsWritable(except_set, fd_set_bytes))) {
      return GuestSyscallResult::Error(EFAULT);
    }
  }
  std::vector<uint8_t> guest_read(kGuestFdSetBytes, 0);
  std::vector<uint8_t> guest_write(kGuestFdSetBytes, 0);
  std::vector<uint8_t> guest_except(kGuestFdSetBytes, 0);
  if (fd_set_bytes != 0 && read_set != 0 &&
      !address_space_.Read(read_set, guest_read.data(), fd_set_bytes)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (fd_set_bytes != 0 && write_set != 0 &&
      !address_space_.Read(write_set, guest_write.data(), fd_set_bytes)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (fd_set_bytes != 0 && except_set != 0 &&
      !address_space_.Read(except_set, guest_except.data(), fd_set_bytes)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  // AOSP/Linux select 的 fd_set 位图只覆盖 guest fd（<= FD_SETSIZE），映射到的
  // 宿主 fd 编号却可以任意大。旧实现直接 FD_SET(host_fd)：host_fd >= 1024 时
  // bionic FORTIFY 会 abort 整个宿主进程（实测 fd=1089 打死 com.nestvm.host）。
  // 改用 poll/pollfd —— 没有编号上限，语义按 Linux select 的三类集合映射。
  std::vector<struct pollfd> poll_fds;
  std::vector<int64_t> poll_slot(static_cast<size_t>(nfds), -1);
  std::vector<int> host_fds(static_cast<size_t>(nfds), -1);
  std::vector<bool> virtual_fds(static_cast<size_t>(nfds), false);
  std::vector<std::shared_ptr<EventState>> event_states(
      static_cast<size_t>(nfds));
  std::vector<std::shared_ptr<TimerState>> timer_states(
      static_cast<size_t>(nfds));
  std::vector<std::shared_ptr<SignalFdState>> signal_states(
      static_cast<size_t>(nfds));
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    for (uint64_t fd = 0; fd < nfds; ++fd) {
      const size_t byte = static_cast<size_t>(fd / 8);
      const uint8_t bit = static_cast<uint8_t>(1u << (fd % 8));
      const bool in_read = (guest_read[byte] & bit) != 0;
      const bool in_write = (guest_write[byte] & bit) != 0;
      const bool in_except = (guest_except[byte] & bit) != 0;
      if (!in_read && !in_write && !in_except) continue;
      auto found = files_.find(fd);
      if (found == files_.end()) return GuestSyscallResult::Error(EBADF);
      const int host_fd = found->second.host_fd;
      host_fds[static_cast<size_t>(fd)] = host_fd;
      virtual_fds[static_cast<size_t>(fd)] = host_fd < 0;
      event_states[static_cast<size_t>(fd)] = found->second.event;
      timer_states[static_cast<size_t>(fd)] = found->second.timer;
      signal_states[static_cast<size_t>(fd)] = found->second.signal_fd;
      if (host_fd >= 0) {
        short events = 0;
        if (in_read) events = static_cast<short>(events | POLLIN);
        if (in_write) events = static_cast<short>(events | POLLOUT);
        if (in_except) events = static_cast<short>(events | POLLPRI);
        poll_slot[static_cast<size_t>(fd)] =
            static_cast<int64_t>(poll_fds.size());
        poll_fds.push_back(pollfd{host_fd, events, 0});
      }
    }
  }
  const int cancellation_fd =
      current_thread != nullptr ? current_thread->cancellation_wake_fd() : -1;
  const int64_t cancellation_slot =
      cancellation_fd >= 0 ? static_cast<int64_t>(poll_fds.size()) : -1;
  if (cancellation_fd >= 0) {
    poll_fds.push_back(pollfd{cancellation_fd, POLLIN, 0});
  }
  timeval host_timeout{};
  timeval *host_timeout_ptr = nullptr;
  timespec host_timeout_ts{};
  timespec *host_timeout_ts_ptr = nullptr;
  if (timeout != 0) {
    uint64_t seconds = 0;
    uint64_t fraction = 0;
    if (!address_space_.ReadU64(timeout, &seconds) ||
        !address_space_.ReadU64(timeout + 8, &fraction) ||
        fraction >= (timeout_is_timespec ? 1000000000u : 1000000u)) {
      return GuestSyscallResult::Error(EINVAL);
    }
    host_timeout.tv_sec = static_cast<time_t>(seconds);
    host_timeout.tv_usec =
        static_cast<suseconds_t>(timeout_is_timespec ? fraction / 1000
                                                     : fraction);
    host_timeout_ptr = &host_timeout;
    host_timeout_ts.tv_sec = static_cast<time_t>(seconds);
    host_timeout_ts.tv_nsec = static_cast<long>(timeout_is_timespec
                                                   ? fraction
                                                   : fraction * 1000);
    host_timeout_ts_ptr = &host_timeout_ts;
  }
  int requested_timeout = -1;
  if (timeout != 0) {
    requested_timeout =
        static_cast<int>(host_timeout.tv_sec * 1000 +
                         host_timeout.tv_usec / 1000);
  }
  const auto select_now = std::chrono::steady_clock::now();
  int timer_timeout = requested_timeout;
  for (const auto &timer : timer_states) {
    timer_timeout = TimerPollTimeout(timer, select_now, timer_timeout);
  }
  if (std::any_of(signal_states.begin(), signal_states.end(),
                  [](const auto &state) { return state != nullptr; }) &&
      (timer_timeout < 0 || timer_timeout > 10)) {
    timer_timeout = 10;
  }
  if (timer_timeout != requested_timeout) {
    host_timeout.tv_sec = timer_timeout / 1000;
    host_timeout.tv_usec = (timer_timeout % 1000) * 1000;
    host_timeout_ts.tv_sec = timer_timeout / 1000;
    host_timeout_ts.tv_nsec = (timer_timeout % 1000) * 1000000;
    host_timeout_ptr = &host_timeout;
    host_timeout_ts_ptr = &host_timeout_ts;
  }
  // 统一走 ppoll：poll() 只有毫秒粒度，guest 常见的亚毫秒 select 超时会被截成
  // 0 变成忙等（实测主线程空转、UI 迟迟不 ready）。
  timespec poll_timeout{};
  const timespec *poll_timeout_ptr = nullptr;
  if (timeout_is_timespec) {
    if (host_timeout_ts_ptr != nullptr) {
      poll_timeout = *host_timeout_ts_ptr;
      poll_timeout_ptr = &poll_timeout;
    }
  } else if (host_timeout_ptr != nullptr) {
    poll_timeout.tv_sec = host_timeout.tv_sec;
    poll_timeout.tv_nsec = static_cast<long>(host_timeout.tv_usec) * 1000;
    poll_timeout_ptr = &poll_timeout;
  }
  const int result =
      ::ppoll(poll_fds.data(), poll_fds.size(), poll_timeout_ptr, nullptr);
  if (result < 0) return GuestSyscallResult::Error(errno);
  if (result > 0 && cancellation_slot >= 0 &&
      (poll_fds[static_cast<size_t>(cancellation_slot)].revents & POLLIN) != 0) {
    return GuestSyscallResult::Error(EINTR);
  }
  // select(2)：集合里任一 fd 无效即 EBADF；poll 只在 revents 上报 POLLNVAL。
  for (const auto &p : poll_fds) {
    if ((p.revents & POLLNVAL) != 0) return GuestSyscallResult::Error(EBADF);
  }
  std::vector<uint8_t> ready_read(kGuestFdSetBytes, 0);
  std::vector<uint8_t> ready_write(kGuestFdSetBytes, 0);
  std::vector<uint8_t> ready_except(kGuestFdSetBytes, 0);
  int ready_count = 0;
  for (uint64_t fd = 0; fd < nfds; ++fd) {
    const size_t byte = static_cast<size_t>(fd / 8);
    const uint8_t bit = static_cast<uint8_t>(1u << (fd % 8));
    const int host_fd = host_fds[static_cast<size_t>(fd)];
    const bool virtual_fd = virtual_fds[static_cast<size_t>(fd)];
    bool read_ready = virtual_fd && (guest_read[byte] & bit) != 0;
    bool write_ready = virtual_fd && (guest_write[byte] & bit) != 0;
    if (virtual_fd && event_states[static_cast<size_t>(fd)] != nullptr) {
      std::lock_guard<std::mutex> lock(
          event_states[static_cast<size_t>(fd)]->mutex);
      read_ready =
          (guest_read[byte] & bit) != 0 &&
          event_states[static_cast<size_t>(fd)]->counter != 0;
      write_ready =
          (guest_write[byte] & bit) != 0 &&
          event_states[static_cast<size_t>(fd)]->counter <
              0xfffffffffffffffeull;
    } else if (virtual_fd && timer_states[static_cast<size_t>(fd)] != nullptr) {
      read_ready =
          (guest_read[byte] & bit) != 0 &&
          TimerReadable(timer_states[static_cast<size_t>(fd)],
                        std::chrono::steady_clock::now());
      write_ready = false;
    } else if (virtual_fd &&
               signal_states[static_cast<size_t>(fd)] != nullptr) {
      read_ready =
          (guest_read[byte] & bit) != 0 && signals_ != nullptr &&
          signals_->HasPendingSignal(
              signal_states[static_cast<size_t>(fd)]->mask);
      write_ready = false;
    }
    bool except_ready = false;
    if (host_fd >= 0) {
      const int64_t slot = poll_slot[static_cast<size_t>(fd)];
      const short revents =
          slot >= 0 ? poll_fds[static_cast<size_t>(slot)].revents : 0;
      // Linux select 的三类集合：读含 HUP/ERR，写含 ERR，except 只看 PRI。
      read_ready = (guest_read[byte] & bit) != 0 &&
                   (revents & (POLLIN | POLLHUP | POLLERR)) != 0;
      write_ready = (guest_write[byte] & bit) != 0 &&
                    (revents & (POLLOUT | POLLERR)) != 0;
      except_ready =
          (guest_except[byte] & bit) != 0 && (revents & POLLPRI) != 0;
    }
    if (read_ready) {
      ready_read[byte] |= bit;
      ++ready_count;
    }
    if (write_ready) {
      ready_write[byte] |= bit;
      ++ready_count;
    }
    if (except_ready) {
      ready_except[byte] |= bit;
      ++ready_count;
    }
  }
  if (fd_set_bytes != 0 && read_set != 0 &&
      !address_space_.Write(read_set, ready_read.data(), fd_set_bytes)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (fd_set_bytes != 0 && write_set != 0 &&
      !address_space_.Write(write_set, ready_write.data(), fd_set_bytes)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (fd_set_bytes != 0 && except_set != 0 &&
      !address_space_.Write(except_set, ready_except.data(), fd_set_bytes)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  if (!timeout_is_timespec && timeout != 0) {
    address_space_.WriteU64(timeout,
                            static_cast<uint64_t>(host_timeout.tv_sec));
    address_space_.WriteU64(
        timeout + 8, static_cast<uint64_t>(host_timeout.tv_usec));
  }
  return GuestSyscallResult::Ok(static_cast<uint64_t>(ready_count));
}

GuestSyscallResult GuestSyscallDispatcher::EpollCreate(int flags) {
  if ((flags & ~kLinuxOCloexec) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  std::lock_guard<std::mutex> lock(fd_mutex_);
  uint64_t guest_fd = 0;
  while (files_.find(guest_fd) != files_.end()) ++guest_fd;
  FdEntry entry;
  entry.epoll = true;
  entry.guest_path = "anon_inode:[eventpoll]";
  entry.flags = flags;
  entry.close_on_exec = (flags & kLinuxOCloexec) != 0;
  files_[guest_fd] = std::move(entry);
  epoll_sets_[guest_fd] = {};
  return GuestSyscallResult::Ok(guest_fd);
}

GuestSyscallResult GuestSyscallDispatcher::EpollCtl(uint64_t epoll_fd,
                                                    int operation,
                                                    uint64_t target_fd,
                                                    uint64_t event) {
  GuestEpollEvent guest_event{};
  // Linux ABI: EPOLL_CTL_ADD=1, EPOLL_CTL_DEL=2, EPOLL_CTL_MOD=3.
  // DEL does not take an event pointer; MOD/ADD do.
  if (operation == 1 || operation == 3) {
    if (!address_space_.IsReadable(event, sizeof(guest_event)) ||
        !address_space_.Read(event, &guest_event, sizeof(guest_event))) {
      return GuestSyscallResult::Error(EFAULT);
    }
  }
  std::lock_guard<std::mutex> lock(fd_mutex_);
  auto epoll = files_.find(epoll_fd);
  if (epoll == files_.end() || !epoll->second.epoll) {
    return GuestSyscallResult::Error(EINVAL);
  }
  auto target = files_.find(target_fd);
  if (target == files_.end()) {
    return GuestSyscallResult::Error(EBADF);
  }
  if (target->second.epoll) {
    return GuestSyscallResult::Error(EINVAL);
  }
  auto &interests = epoll_sets_[epoll_fd];
  if (operation == 1) {
    if (interests.find(target_fd) != interests.end()) {
      return GuestSyscallResult::Error(EEXIST);
    }
    interests[target_fd] =
        EpollInterest{guest_event.events, guest_event.data, false};
    return GuestSyscallResult::Ok();
  }
  if (operation == 3) {
    if (interests.find(target_fd) == interests.end()) {
      return GuestSyscallResult::Error(ENOENT);
    }
    interests[target_fd] =
        EpollInterest{guest_event.events, guest_event.data, false};
    return GuestSyscallResult::Ok();
  }
  if (operation == 2) {
    if (interests.erase(target_fd) == 0) {
      return GuestSyscallResult::Error(ENOENT);
    }
    return GuestSyscallResult::Ok();
  }
  return GuestSyscallResult::Error(EINVAL);
}

GuestSyscallResult GuestSyscallDispatcher::EpollWait(uint64_t epoll_fd,
                                                     uint64_t events,
                                                     int max_events,
                                                     int timeout) {
  if (max_events <= 0) return GuestSyscallResult::Error(EINVAL);
  if (!address_space_.IsWritable(
          events, static_cast<uint64_t>(max_events) * sizeof(GuestEpollEvent))) {
    return GuestSyscallResult::Error(EFAULT);
  }
  struct Candidate {
    uint64_t target_fd;
    uint64_t data;
    uint32_t events;
    pollfd host;
    bool virtual_fd;
    std::shared_ptr<EventState> event;
    std::shared_ptr<TimerState> timer;
    std::shared_ptr<SignalFdState> signal_fd;
  };
  // 复用线程本地缓冲：epoll_wait 在 guest 线程里是热路径（实测 20s 内
  // 17 万+ 次调用），每次构造两个 vector 会产生大量 malloc/free 抖动。
  thread_local std::vector<Candidate> candidates;
  candidates.clear();
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto epoll = files_.find(epoll_fd);
    if (epoll == files_.end() || !epoll->second.epoll) {
      return GuestSyscallResult::Error(EINVAL);
    }
    auto &interests = epoll_sets_[epoll_fd];
    for (auto entry = interests.begin(); entry != interests.end();) {
      auto target = files_.find(entry->first);
      if (target == files_.end()) {
        entry = interests.erase(entry);
        continue;
      }
      int host_fd = target->second.host_fd;
      short poll_events = 0;
      if ((entry->second.events & kGuestEpollIn) != 0) poll_events |= POLLIN;
      if ((entry->second.events & kGuestEpollOut) != 0) poll_events |= POLLOUT;
      candidates.push_back(Candidate{
          entry->first, entry->second.data, entry->second.events,
          pollfd{host_fd, poll_events, 0}, host_fd < 0,
          target->second.event, target->second.timer,
          target->second.signal_fd});
      ++entry;
    }
  }
  thread_local std::vector<pollfd> host_fds;
  host_fds.clear();
  if (host_fds.capacity() < candidates.size() + 2) {
    host_fds.reserve(candidates.size() + 2);
  }
  for (const Candidate &candidate : candidates) {
    host_fds.push_back(candidate.host);
  }
  int effective_timeout = timeout;
  const auto now = std::chrono::steady_clock::now();
  for (const Candidate &candidate : candidates) {
    effective_timeout =
        TimerPollTimeout(candidate.timer, now, effective_timeout);
  }
  if (std::any_of(candidates.begin(), candidates.end(),
                  [](const Candidate &candidate) {
                    return candidate.signal_fd != nullptr;
                  }) &&
      (effective_timeout < 0 || effective_timeout > 10)) {
    effective_timeout = 10;
  }
  GuestThread *current_thread = threads_.Current();
  if (current_thread != nullptr && current_thread->should_cancel_at_point()) {
    return GuestSyscallResult::Error(EINTR);
  }
  const int cancellation_fd =
      current_thread != nullptr ? current_thread->cancellation_wake_fd() : -1;
  if (cancellation_fd >= 0) {
    host_fds.push_back(pollfd{cancellation_fd, POLLIN, 0});
  }
  const int polled = ::poll(host_fds.data(),
                            static_cast<nfds_t>(host_fds.size()),
                            effective_timeout);
  if (polled < 0) return GuestSyscallResult::Error(errno);
  if (cancellation_fd >= 0 &&
      (host_fds.back().revents & POLLIN) != 0) {
    return GuestSyscallResult::Error(EINTR);
  }
  int written = 0;
  for (size_t index = 0;
       index < candidates.size() && written < max_events; ++index) {
    uint32_t result_events = 0;
    if (candidates[index].virtual_fd) {
      if (candidates[index].event != nullptr) {
        std::lock_guard<std::mutex> lock(candidates[index].event->mutex);
        if (candidates[index].event->counter != 0) {
          result_events |= candidates[index].events & kGuestEpollIn;
        }
        if (candidates[index].event->counter < 0xfffffffffffffffeull) {
          result_events |= candidates[index].events & kGuestEpollOut;
        }
      } else if (candidates[index].timer != nullptr) {
        if (TimerReadable(candidates[index].timer,
                          std::chrono::steady_clock::now())) {
          result_events |= candidates[index].events & kGuestEpollIn;
        }
      } else if (candidates[index].signal_fd != nullptr) {
        if (signals_ != nullptr &&
            signals_->HasPendingSignal(
                candidates[index].signal_fd->mask)) {
          result_events |= candidates[index].events & kGuestEpollIn;
        }
      } else {
        result_events = candidates[index].events &
                        (kGuestEpollIn | kGuestEpollOut);
      }
    } else {
      const short revents = host_fds[index].revents;
      if ((revents & POLLIN) != 0) result_events |= kGuestEpollIn;
      if ((revents & POLLOUT) != 0) result_events |= kGuestEpollOut;
    }
    if ((host_fds[index].revents & POLLERR) != 0) {
      result_events |= kGuestEpollErr;
    }
    if ((host_fds[index].revents & POLLHUP) != 0) {
      result_events |= kGuestEpollHup;
    }
    if ((host_fds[index].revents & POLLNVAL) != 0) {
      result_events |= kGuestEpollErr;
    }
    constexpr uint32_t kGuestEpollEdgeTriggered = 0x80000000u;
    if ((candidates[index].events & kGuestEpollEdgeTriggered) != 0) {
      bool previous = false;
      {
        std::lock_guard<std::mutex> lock(fd_mutex_);
        auto &interests = epoll_sets_[epoll_fd];
        auto interest = interests.find(candidates[index].target_fd);
        if (interest == interests.end()) continue;
        previous = interest->second.edge_ready;
        interest->second.edge_ready = result_events != 0;
      }
      if (result_events != 0 && previous) continue;
    }
    if (result_events == 0) continue;
    GuestEpollEvent output{
        result_events | (candidates[index].events & 0x80000000u), 0,
        candidates[index].data};
    address_space_.Write(
        events + static_cast<uint64_t>(written) * sizeof(GuestEpollEvent),
        &output, sizeof(output));
    ++written;
  }
  return GuestSyscallResult::Ok(static_cast<uint64_t>(written));
}

GuestSyscallResult GuestSyscallDispatcher::EpollPwait2(
    uint64_t epoll_fd, uint64_t events, int max_events, uint64_t timeout,
    uint64_t sigmask) {
  if (sigmask != 0) return GuestSyscallResult::Error(ENOTSUP);
  int timeout_ms = -1;
  if (timeout != 0) {
    uint64_t seconds = 0;
    uint64_t nanoseconds = 0;
    if (!address_space_.ReadU64(timeout, &seconds) ||
        !address_space_.ReadU64(timeout + 8, &nanoseconds) ||
        nanoseconds >= 1000000000ULL) {
      return GuestSyscallResult::Error(EINVAL);
    }
    if (seconds > static_cast<uint64_t>(INT_MAX / 1000)) {
      timeout_ms = INT_MAX;
    } else {
      const uint64_t milliseconds =
          seconds * 1000 + (nanoseconds + 999999ULL) / 1000000ULL;
      timeout_ms =
          static_cast<int>(std::min<uint64_t>(milliseconds, INT_MAX));
    }
  }
  return EpollWait(epoll_fd, events, max_events, timeout_ms);
}

GuestSyscallResult GuestSyscallDispatcher::EventFd(uint64_t initial_value,
                                                   int flags) {
  if (initial_value > 0xfffffffffffffffeull ||
      (flags & ~(kLinuxONonblock | kLinuxOCloexec | 1)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  auto state = std::make_shared<EventState>();
  state->counter = initial_value;
  state->semaphore = (flags & 1) != 0;
  std::lock_guard<std::mutex> lock(fd_mutex_);
  uint64_t guest_fd = 0;
  while (files_.find(guest_fd) != files_.end()) ++guest_fd;
  FdEntry entry;
  entry.event = std::move(state);
  entry.guest_path = "anon_inode:[eventfd]";
  entry.flags = flags;
  entry.close_on_exec = (flags & kLinuxOCloexec) != 0;
  files_[guest_fd] = std::move(entry);
  return GuestSyscallResult::Ok(guest_fd);
}

void GuestSyscallDispatcher::RefreshTimer(
    TimerState &timer, std::chrono::steady_clock::time_point now) {
  if (!timer.armed || now < timer.next) return;
  if (timer.interval.count() > 0) {
    const auto elapsed = now - timer.next;
    const uint64_t count =
        1 + static_cast<uint64_t>(elapsed / timer.interval);
    timer.expirations += count;
    timer.next += timer.interval * count;
  } else {
    timer.expirations += 1;
    timer.armed = false;
  }
}

bool GuestSyscallDispatcher::TimerReadable(
    const std::shared_ptr<TimerState> &timer,
    std::chrono::steady_clock::time_point now) {
  if (timer == nullptr) return false;
  std::lock_guard<std::mutex> lock(timer->mutex);
  RefreshTimer(*timer, now);
  return timer->expirations != 0;
}

int GuestSyscallDispatcher::TimerPollTimeout(
    const std::shared_ptr<TimerState> &timer,
    std::chrono::steady_clock::time_point now, int requested_timeout) {
  if (timer == nullptr) return requested_timeout;
  std::lock_guard<std::mutex> lock(timer->mutex);
  RefreshTimer(*timer, now);
  if (timer->expirations != 0) return 0;
  if (!timer->armed) return requested_timeout;
  const auto remaining = timer->next > now
                             ? timer->next - now
                             : std::chrono::steady_clock::duration::zero();
  const int milliseconds = static_cast<int>(
      std::chrono::duration_cast<std::chrono::milliseconds>(remaining).count() +
      (remaining % std::chrono::milliseconds(1) ==
               std::chrono::steady_clock::duration::zero()
           ? 0
           : 1));
  return requested_timeout < 0 ? milliseconds
                               : std::min(requested_timeout, milliseconds);
}

GuestSyscallResult GuestSyscallDispatcher::TimerFdCreate(int clock_id,
                                                         int flags) {
  if ((clock_id != 0 && clock_id != 1 && clock_id != 7) ||
      (flags & ~(kLinuxONonblock | kLinuxOCloexec)) != 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  auto timer = std::make_shared<TimerState>();
  timer->clock_id = clock_id;
  std::lock_guard<std::mutex> lock(fd_mutex_);
  uint64_t guest_fd = 0;
  while (files_.find(guest_fd) != files_.end()) ++guest_fd;
  FdEntry entry;
  entry.timer = std::move(timer);
  entry.guest_path = "anon_inode:[timerfd]";
  entry.flags = flags;
  entry.close_on_exec = (flags & kLinuxOCloexec) != 0;
  files_[guest_fd] = std::move(entry);
  return GuestSyscallResult::Ok(guest_fd);
}

GuestSyscallResult GuestSyscallDispatcher::TimerFdSetTime(
    uint64_t timer_fd, int flags, uint64_t new_value, uint64_t old_value) {
  if ((flags & ~3) != 0 || new_value == 0) {
    return GuestSyscallResult::Error(EINVAL);
  }
  uint64_t interval_seconds = 0;
  uint64_t interval_nanoseconds = 0;
  uint64_t value_seconds = 0;
  uint64_t value_nanoseconds = 0;
  if (!address_space_.ReadU64(new_value, &interval_seconds) ||
      !address_space_.ReadU64(new_value + 8, &interval_nanoseconds) ||
      !address_space_.ReadU64(new_value + 16, &value_seconds) ||
      !address_space_.ReadU64(new_value + 24, &value_nanoseconds) ||
      interval_nanoseconds >= 1000000000 ||
      value_nanoseconds >= 1000000000) {
    return GuestSyscallResult::Error(EINVAL);
  }
  std::shared_ptr<TimerState> timer;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(timer_fd);
    if (found == files_.end() || found->second.timer == nullptr) {
      return GuestSyscallResult::Error(EINVAL);
    }
    timer = found->second.timer;
  }
  const auto now = std::chrono::steady_clock::now();
  if (old_value != 0) {
    uint64_t remaining_seconds = 0;
    uint64_t remaining_nanoseconds = 0;
    {
      std::lock_guard<std::mutex> lock(timer->mutex);
      RefreshTimer(*timer, now);
      if (timer->armed && timer->next > now) {
        const auto remaining = timer->next - now;
        remaining_seconds =
            std::chrono::duration_cast<std::chrono::seconds>(remaining).count();
        remaining_nanoseconds =
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                remaining - std::chrono::seconds(remaining_seconds))
                .count();
      }
      const auto interval = timer->interval;
      address_space_.WriteU64(old_value,
                              std::chrono::duration_cast<std::chrono::seconds>(
                                  interval)
                                  .count());
      address_space_.WriteU64(
          old_value + 8,
          std::chrono::duration_cast<std::chrono::nanoseconds>(
              interval - std::chrono::duration_cast<std::chrono::seconds>(
                             interval))
              .count());
      address_space_.WriteU64(old_value + 16, remaining_seconds);
      address_space_.WriteU64(old_value + 24, remaining_nanoseconds);
    }
  }
  const auto relative =
      std::chrono::seconds(value_seconds) +
      std::chrono::nanoseconds(value_nanoseconds);
  const auto interval =
      std::chrono::seconds(interval_seconds) +
      std::chrono::nanoseconds(interval_nanoseconds);
  bool absolute = (flags & 1) != 0;
  std::chrono::steady_clock::time_point next = now + relative;
  if (absolute) {
    if (timer->clock_id == 0) {
      const auto real_now = std::chrono::system_clock::now();
      const auto target = std::chrono::system_clock::time_point(
          std::chrono::duration_cast<std::chrono::system_clock::duration>(
              relative));
      next = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                      target - real_now);
    } else {
      timespec monotonic{};
      if (::clock_gettime(CLOCK_MONOTONIC, &monotonic) != 0) {
        return GuestSyscallResult::Error(errno);
      }
      const auto current =
          std::chrono::seconds(monotonic.tv_sec) +
          std::chrono::nanoseconds(monotonic.tv_nsec);
      next = now + (relative - current);
    }
  }
  {
    std::lock_guard<std::mutex> lock(timer->mutex);
    timer->expirations = 0;
    timer->armed = value_seconds != 0 || value_nanoseconds != 0;
    timer->next = next;
    timer->interval = interval;
    timer->interval_timer = interval.count() > 0;
    timer->changed.notify_all();
  }
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::TimerFdGetTime(uint64_t timer_fd,
                                                          uint64_t output) {
  if (output == 0 || !address_space_.IsWritable(output, 32)) {
    return GuestSyscallResult::Error(EFAULT);
  }
  std::shared_ptr<TimerState> timer;
  {
    std::lock_guard<std::mutex> lock(fd_mutex_);
    auto found = files_.find(timer_fd);
    if (found == files_.end() || found->second.timer == nullptr) {
      return GuestSyscallResult::Error(EINVAL);
    }
    timer = found->second.timer;
  }
  const auto now = std::chrono::steady_clock::now();
  std::lock_guard<std::mutex> lock(timer->mutex);
  RefreshTimer(*timer, now);
  const auto remaining =
      timer->armed && timer->next > now
          ? timer->next - now
          : std::chrono::steady_clock::duration::zero();
  const uint64_t remaining_seconds =
      std::chrono::duration_cast<std::chrono::seconds>(remaining).count();
  const uint64_t remaining_nanoseconds =
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          remaining - std::chrono::seconds(remaining_seconds))
          .count();
  address_space_.WriteU64(
      output,
      std::chrono::duration_cast<std::chrono::seconds>(timer->interval).count());
  address_space_.WriteU64(
      output + 8,
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          timer->interval -
          std::chrono::duration_cast<std::chrono::seconds>(timer->interval))
          .count());
  address_space_.WriteU64(output + 16, remaining_seconds);
  address_space_.WriteU64(output + 24, remaining_nanoseconds);
  return GuestSyscallResult::Ok();
}

GuestSyscallResult GuestSyscallDispatcher::SignalFd(int fd,
                                                     uint64_t mask_address,
                                                     int flags) {
  if ((flags & ~(kLinuxONonblock | kLinuxOCloexec)) != 0 ||
      mask_address == 0 || !address_space_.IsReadable(mask_address, 8)) {
    return GuestSyscallResult::Error(EINVAL);
  }
  uint64_t mask = 0;
  address_space_.ReadU64(mask_address, &mask);
  mask &= ~(uint64_t{1} << (9 - 1));
  mask &= ~(uint64_t{1} << (19 - 1));
  std::lock_guard<std::mutex> lock(fd_mutex_);
  uint64_t guest_fd = fd < 0 ? 0 : static_cast<uint64_t>(fd);
  if (fd < 0) {
    while (files_.find(guest_fd) != files_.end()) ++guest_fd;
    FdEntry entry;
    entry.guest_path = "anon_inode:[signalfd]";
    entry.signal_fd = std::make_shared<SignalFdState>();
    files_[guest_fd] = std::move(entry);
  } else {
    auto found = files_.find(guest_fd);
    if (found == files_.end() || found->second.signal_fd == nullptr) {
      return GuestSyscallResult::Error(EINVAL);
    }
  }
  files_[guest_fd].signal_fd->mask = mask;
  files_[guest_fd].flags =
      (files_[guest_fd].flags & ~(kLinuxONonblock | kLinuxOCloexec)) |
      flags;
  files_[guest_fd].close_on_exec = (flags & kLinuxOCloexec) != 0;
  return GuestSyscallResult::Ok(guest_fd);
}
} // namespace nestvm::nativevm
