// External ABI dispatch: DispatchTimeRuntime.
#include "nativevm/external_call.h"

#include <cerrno>
#include <climits>
#include <cstring>
#include <chrono>
#include <poll.h>
#include <thread>
#include <unistd.h>

namespace nestvm::nativevm {
namespace {

constexpr uint64_t kGuestTmSize = 56;

// 取消唤醒管道只用于打断阻塞睡眠；若读到残留字节却未处于取消状态，
// 必须排空，否则 poll 会立刻返回可读，睡眠循环会满核空转。
void DrainWakePipe(int wake_fd) {
  char drain[64];
  while (::read(wake_fd, drain, sizeof(drain)) > 0) {
  }
}

bool ReadGuestTm(const GuestAddressSpace &space, uint64_t address,
                 struct tm *result) {
  uint32_t fields[9] = {};
  if (!space.Read(address, fields, sizeof(fields))) return false;
  result->tm_sec = static_cast<int>(static_cast<int32_t>(fields[0]));
  result->tm_min = static_cast<int>(static_cast<int32_t>(fields[1]));
  result->tm_hour = static_cast<int>(static_cast<int32_t>(fields[2]));
  result->tm_mday = static_cast<int>(static_cast<int32_t>(fields[3]));
  result->tm_mon = static_cast<int>(static_cast<int32_t>(fields[4]));
  result->tm_year = static_cast<int>(static_cast<int32_t>(fields[5]));
  result->tm_wday = static_cast<int>(static_cast<int32_t>(fields[6]));
  result->tm_yday = static_cast<int>(static_cast<int32_t>(fields[7]));
  result->tm_isdst = static_cast<int>(static_cast<int32_t>(fields[8]));
  return true;
}

bool WriteGuestTm(GuestAddressSpace &space, uint64_t address,
                  const struct tm &value) {
  uint8_t zeroed[kGuestTmSize] = {};
  uint32_t fields[9] = {
      static_cast<uint32_t>(value.tm_sec),
      static_cast<uint32_t>(value.tm_min),
      static_cast<uint32_t>(value.tm_hour),
      static_cast<uint32_t>(value.tm_mday),
      static_cast<uint32_t>(value.tm_mon),
      static_cast<uint32_t>(value.tm_year),
      static_cast<uint32_t>(value.tm_wday),
      static_cast<uint32_t>(value.tm_yday),
      static_cast<uint32_t>(value.tm_isdst),
  };
  return space.Write(address, zeroed, sizeof(zeroed)) &&
         space.Write(address, fields, sizeof(fields));
}

} // namespace

bool NativeRuntime::ExternalCallContext::DispatchTimeRuntime(bool *handled) {
  *handled = false;
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
  if (name == "sleep") {
    // Linux 语义：sleep 可被信号打断并返回未睡完的秒数；VM 取消/收卷时
    // 通过 GuestThread 的取消唤醒管道立即打断，而不是等完整个 sleep
    // （否则 guest 原生线程的 sleep(10) 会把 stop_app 拖到 10 秒）。
    const uint64_t total = static_cast<unsigned int>(cpu.ReadX(0));
    if (total == 0) return finish(set_result(0));
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(total);
    const int wake_fd =
        current_thread != nullptr ? current_thread->cancellation_wake_fd() : -1;
    for (;;) {
      if (current_thread != nullptr && current_thread->should_cancel_at_point()) {
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                        deadline - std::chrono::steady_clock::now())
                        .count();
        if (left < 0) left = 0;
        return finish(set_result(
            static_cast<uint64_t>((left + 999) / 1000)));
      }
      const auto now = std::chrono::steady_clock::now();
      if (now >= deadline) break;
      auto left_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                         deadline - now)
                         .count();
      if (left_ms <= 0) left_ms = 1;
      const int timeout_ms =
          static_cast<int>(std::min<int64_t>(left_ms, 100));
      if (wake_fd >= 0) {
        struct pollfd pfd { wake_fd, POLLIN, 0 };
        int r = ::poll(&pfd, 1, timeout_ms);
        if (r > 0) {
          if ((pfd.revents & POLLIN) != 0) {
            DrainWakePipe(wake_fd);
          } else {
            // 管道异常（HUP/ERR/NVAL）时 poll 会持续立即返回，退化为定时睡眠。
            std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
          }
          continue;
        }
        if (r < 0 && errno != EINTR) {
          std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
        }
      } else {
        std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
      }
    }
    return finish(set_result(0));
  }
  if (name == "srandom") {
    ::srandom(static_cast<unsigned int>(cpu.ReadX(0)));
    return finish(set_result(0));
  }
  if (name == "random") {
    return finish(set_result(static_cast<uint32_t>(::random())));
  }
  if (name == "rand") {
    return finish(set_result(static_cast<uint32_t>(::rand())));
  }
  if (name == "arc4random") {
    std::random_device entropy;
    return finish(set_result(static_cast<uint32_t>(entropy())));
  }
  if (name == "arc4random_uniform") {
    const uint32_t upper = static_cast<uint32_t>(cpu.ReadX(0));
    if (upper < 2)
      return finish(set_result(0));
    const uint32_t threshold = -upper % upper;
    std::random_device entropy;
    uint32_t value = 0;
    do {
      value = static_cast<uint32_t>(entropy());
    } while (value < threshold);
    return finish(set_result(value % upper));
  }
  if (name == "arc4random_buf") {
    const uint64_t buffer = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(1);
    if (size > (1u << 20) || !address_space_.IsWritable(buffer, size)) {
      return finish(set_syscall_error(EFAULT));
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    std::random_device entropy;
    for (size_t offset = 0; offset < bytes.size(); offset += sizeof(uint32_t)) {
      const uint32_t value = static_cast<uint32_t>(entropy());
      std::memcpy(bytes.data() + offset, &value,
                  std::min(sizeof(value), bytes.size() - offset));
    }
    if (!bytes.empty())
      address_space_.Write(buffer, bytes.data(), bytes.size());
    return finish(set_result(0));
  }
  if (name == "time") {
    const time_t value = ::time(nullptr);
    if (cpu.ReadX(0) != 0) {
      address_space_.WriteU64(cpu.ReadX(0), static_cast<uint64_t>(value));
    }
    return finish(set_result(static_cast<uint64_t>(value)));
  }
  if (name == "gettid") {
    return finish(
        set_result(current_thread != nullptr ? current_thread->tid() : 0));
  }
  if (name == "usleep") {
    const uint64_t microseconds = cpu.ReadX(0);
    if (microseconds > 3600ull * 1000ull * 1000ull) {
      return finish(set_syscall_error(EINVAL));
    }
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::microseconds(microseconds);
    const int wake_fd =
        current_thread != nullptr ? current_thread->cancellation_wake_fd() : -1;
    for (;;) {
      if (current_thread != nullptr && current_thread->should_cancel_at_point()) {
        return finish(set_syscall_error(EINTR));
      }
      const auto now = std::chrono::steady_clock::now();
      if (now >= deadline) break;
      auto left_us = std::chrono::duration_cast<std::chrono::microseconds>(
                         deadline - now)
                         .count();
      if (left_us <= 0) break;
      const int timeout_ms = static_cast<int>(
          std::max<int64_t>(1, (left_us + 999) / 1000 > 100 ? 100 : (left_us + 999) / 1000));
      if (wake_fd >= 0) {
        struct pollfd pfd { wake_fd, POLLIN, 0 };
        int r = ::poll(&pfd, 1, timeout_ms);
        if (r > 0) {
          if ((pfd.revents & POLLIN) != 0) {
            DrainWakePipe(wake_fd);
          } else {
            const struct timespec delay{0, static_cast<long>(timeout_ms * 1000)};
            ::nanosleep(&delay, nullptr);
          }
          continue;
        }
        if (r < 0 && errno != EINTR) {
          const struct timespec delay{0, static_cast<long>(timeout_ms * 1000)};
          ::nanosleep(&delay, nullptr);
        }
      } else {
        const struct timespec delay{0, static_cast<long>(timeout_ms * 1000)};
        if (::nanosleep(&delay, nullptr) != 0 && errno != EINTR) {
          return finish(set_syscall_error(errno));
        }
      }
    }
    return finish(set_result(0));
  }
  if (name == "sincos" || name == "sincosf") {
    const uint64_t sine_out = cpu.ReadX(0);
    const uint64_t cosine_out = cpu.ReadX(1);
    if (!address_space_.IsWritable(sine_out, sizeof(double)) ||
        !address_space_.IsWritable(cosine_out, sizeof(double))) {
      return finish(set_syscall_error(EFAULT));
    }
    if (name == "sincos") {
      const double value = cpu.ReadDouble(0);
      const double sine = std::sin(value);
      address_space_.Write(sine_out, &sine, sizeof(sine));
      const double cosine = std::cos(value);
      address_space_.Write(cosine_out, &cosine, sizeof(cosine));
    } else {
      const float value = cpu.ReadFloat(0);
      const float sine = std::sin(value);
      address_space_.Write(sine_out, &sine, sizeof(sine));
      const float cosine = std::cos(value);
      address_space_.Write(cosine_out, &cosine, sizeof(cosine));
    }
    return finish(set_result(0));
  }
  if (name == "sincosl") {
    long double value = 0;
    std::memcpy(&value, cpu.context().vector[0], sizeof(value));
    const uint64_t sine_out = cpu.ReadX(0);
    const uint64_t cosine_out = cpu.ReadX(1);
    if (!address_space_.IsWritable(sine_out, sizeof(long double)) ||
        !address_space_.IsWritable(cosine_out, sizeof(long double))) {
      return finish(set_syscall_error(EFAULT));
    }
    long double sine = std::sin(value);
    long double cosine = std::cos(value);
    address_space_.Write(sine_out, &sine, sizeof(sine));
    address_space_.Write(cosine_out, &cosine, sizeof(cosine));
    return finish(set_result(0));
  }
  if (name == "localtime" || name == "gmtime") {
    const time_t value = static_cast<time_t>(cpu.ReadX(0));
    struct tm host {};
    struct tm *converted =
        name == "gmtime" ? ::gmtime_r(&value, &host)
                         : ::localtime_r(&value, &host);
    if (converted == nullptr)
      return finish(set_result(0));
    const uint64_t output = AllocateGuest(56, 8, error);
    if (output == 0)
      return finish(false);
    address_space_.WriteU32(output, static_cast<uint32_t>(host.tm_sec));
    address_space_.WriteU32(output + 4, static_cast<uint32_t>(host.tm_min));
    address_space_.WriteU32(output + 8, static_cast<uint32_t>(host.tm_hour));
    address_space_.WriteU32(output + 12, static_cast<uint32_t>(host.tm_mday));
    address_space_.WriteU32(output + 16, static_cast<uint32_t>(host.tm_mon));
    address_space_.WriteU32(output + 20, static_cast<uint32_t>(host.tm_year));
    address_space_.WriteU32(output + 24, static_cast<uint32_t>(host.tm_wday));
    address_space_.WriteU32(output + 28, static_cast<uint32_t>(host.tm_yday));
    address_space_.WriteU32(output + 32, static_cast<uint32_t>(host.tm_isdst));
    address_space_.WriteU64(output + 40, 0);
    address_space_.WriteU64(output + 48, 0);
    return finish(set_result(output));
  }
  if (name == "gmtime_r" || name == "localtime_r") {
    uint64_t raw_time = 0;
    if (!address_space_.ReadU64(cpu.ReadX(0), &raw_time))
      return finish(set_result(0));
    const time_t value = static_cast<time_t>(raw_time);
    struct tm host_tm {};
    struct tm *converted =
        name == "gmtime_r" ? ::gmtime_r(&value, &host_tm)
                           : ::localtime_r(&value, &host_tm);
    const uint64_t output = cpu.ReadX(1);
    if (converted == nullptr || !WriteGuestTm(address_space_, output, host_tm))
      return finish(set_result(0));
    return finish(set_result(output));
  }
  if (name == "mktime" || name == "timegm") {
    const uint64_t tm_address = cpu.ReadX(0);
    struct tm host_tm {};
    if (!ReadGuestTm(address_space_, tm_address, &host_tm))
      return finish(set_syscall_error(EFAULT));
    errno = 0;
    const time_t result =
        name == "mktime" ? ::mktime(&host_tm) : ::timegm(&host_tm);
    const int saved_errno = errno;
    if (result == static_cast<time_t>(-1) && saved_errno != 0)
      return finish(set_syscall_error(saved_errno));
    if (!WriteGuestTm(address_space_, tm_address, host_tm))
      return finish(set_syscall_error(EFAULT));
    return finish(set_result(static_cast<uint64_t>(result)));
  }
  if (name == "strptime") {
    const uint64_t input_address = cpu.ReadX(0);
    const std::string input = read_string(input_address);
    const std::string format = read_string(cpu.ReadX(1));
    const uint64_t tm_address = cpu.ReadX(2);
    struct tm guest_tm {};
    if (!ReadGuestTm(address_space_, tm_address, &guest_tm))
      return finish(set_result(0));
    char* converted =
        ::strptime(input.c_str(), format.c_str(), &guest_tm);
    if (converted == nullptr)
      return finish(set_result(0));
    if (!WriteGuestTm(address_space_, tm_address, guest_tm))
      return finish(set_result(0));
    const uint64_t consumed =
        static_cast<uint64_t>(converted - input.c_str());
    return finish(set_result(input_address + consumed));
  }
  if (name == "strftime") {
    const uint64_t output = cpu.ReadX(0);
    const size_t capacity = static_cast<size_t>(cpu.ReadX(1));
    const std::string format = read_string(cpu.ReadX(2));
    struct tm guest_tm {};
    uint32_t field = 0;
    address_space_.ReadU32(cpu.ReadX(3), &field);
    guest_tm.tm_sec = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 4, &field);
    guest_tm.tm_min = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 8, &field);
    guest_tm.tm_hour = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 12, &field);
    guest_tm.tm_mday = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 16, &field);
    guest_tm.tm_mon = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 20, &field);
    guest_tm.tm_year = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 24, &field);
    guest_tm.tm_wday = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 28, &field);
    guest_tm.tm_yday = static_cast<int>(field);
    address_space_.ReadU32(cpu.ReadX(3) + 32, &field);
    guest_tm.tm_isdst = static_cast<int>(field);
    std::vector<char> buffer(capacity + 1, '\0');
    const size_t result =
        capacity == 0
            ? 0
            : std::strftime(buffer.data(), capacity, format.c_str(), &guest_tm);
    if (result != 0 &&
        !address_space_.Write(output, buffer.data(), result + 1)) {
      return finish(set_result(0));
    }
    return finish(set_result(result));
  }
  if (name == "setjmp" || name == "_setjmp" || name == "sigsetjmp") {
    const uint64_t buffer = cpu.ReadX(0);
    uint64_t state[23] = {};
    state[0] = 0x4445584A4D504231ULL;
    for (int i = 0; i < 10; ++i) state[1 + i] = cpu.context().x[19 + i];
    state[11] = cpu.context().x[29];
    state[12] = cpu.context().x[30];
    state[13] = cpu.context().sp;
    state[14] = cpu.context().nzcv;
    for (int i = 0; i < 8; ++i) {
      std::memcpy(&state[15 + i], cpu.context().vector[8 + i], 8);
    }
    if (buffer != 0 && address_space_.Write(buffer, state, sizeof(state))) {
      return finish(set_result(0));
    }
    if (error != nullptr) *error = "setjmp: invalid jmp_buf";
    return finish(false);
  }
  if (name == "longjmp" || name == "_longjmp" || name == "siglongjmp") {
    const uint64_t buffer = cpu.ReadX(0);
    const uint64_t value = cpu.ReadX(1) & 0xffffffffULL;
    uint64_t state[23] = {};
    if (buffer == 0 || !address_space_.Read(buffer, state, sizeof(state)) ||
        state[0] != 0x4445584A4D504231ULL) {
      if (error != nullptr) *error = "longjmp: invalid jmp_buf";
    return finish(false);
    }
    for (int i = 0; i < 10; ++i) cpu.context().x[19 + i] = state[1 + i];
    cpu.context().x[29] = state[11];
    cpu.context().x[30] = state[12];
    cpu.context().sp = state[13];
    cpu.context().nzcv = static_cast<uint32_t>(state[14]);
    for (int i = 0; i < 8; ++i) {
      std::memcpy(cpu.context().vector[8 + i], &state[15 + i], 8);
    }
    // HandleExternal 返回后会把 pc 设为 x30（setjmp 保存的返回地址），
    // 因此恢复 x30 即可回到 setjmp 调用点，并把 setjmp 的返回值置为 val。
    // 直执行 compat 桥接不经过 HandleExternal，需显式标记控制流已改变并
    // 给出目标 pc，由桥接恢复完整 guest 状态后直接跳转。
    cpu.context().pc = state[12];
    cpu.context().direct_control_changed = 1;
    return finish(set_result(value == 0 ? 1 : value));
  }
  if (name == "sysconf") {
    constexpr uint64_t kScArgumentMax = 0;
    constexpr uint64_t kScClockTicks = 6;
    constexpr uint64_t kScOpenMax = 11;
    constexpr uint64_t kScAtexitMax = 37;
    constexpr uint64_t kScIovMax = 38;
    constexpr uint64_t kScPageSize = 39;
    constexpr uint64_t kScPageSizeAlias = 40;
    constexpr uint64_t kScGroupRWSizeMax = 71;
    constexpr uint64_t kScPasswdRWSizeMax = 72;
    constexpr uint64_t kScProcessorsConf = 96;
    constexpr uint64_t kScProcessorsOnline = 97;
    constexpr uint64_t kScPhysicalPages = 98;
    constexpr uint64_t kScAvailablePages = 99;
    const uint64_t key = cpu.ReadX(0);
    if (key == kScPageSize || key == kScPageSizeAlias)
      return finish(set_result(syscalls_->guest_page_size()));
    if (key == kScArgumentMax)
      return finish(set_result(131072));
    if (key == kScClockTicks) return finish(set_result(100));
    if (key == kScOpenMax || key == kScIovMax)
      return finish(set_result(1024));
    if (key == kScAtexitMax) return finish(set_result(32));
    if (key == kScGroupRWSizeMax || key == kScPasswdRWSizeMax)
      return finish(set_result(1024));
    if (key == kScProcessorsConf || key == kScProcessorsOnline) {
      return finish(
          set_result(std::max(1u, std::thread::hardware_concurrency())));
    }
    if (key == kScPhysicalPages || key == kScAvailablePages) {
#if defined(_SC_AVPHYS_PAGES)
      const long pages = ::sysconf(key == kScPhysicalPages ? _SC_PHYS_PAGES
                                                           : _SC_AVPHYS_PAGES);
#else
      const long pages =
          key == kScPhysicalPages ? ::sysconf(_SC_PHYS_PAGES) : -1;
#endif
      return finish(pages < 0 ? set_syscall_error(errno) : set_result(pages));
    }
    return finish(set_syscall_error(EINVAL));
  }

  return true;
}

} // namespace nestvm::nativevm
