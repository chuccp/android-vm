#include "nativevm/guest_signal.h"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <limits>
#include <set>
#include <vector>

#include "nativevm/guest_address_space.h"

namespace dexvm::nativevm {
namespace {

constexpr int kSigKill = 9;
constexpr int kSigStop = 19;
constexpr uint64_t kSignalMask = 0xFFFFFFFFFFFFFFFFull;
constexpr uint64_t kSigBlock = 0;
constexpr uint64_t kSigUnblock = 1;
constexpr uint64_t kSigSetMask = 2;
constexpr uint32_t kSaSigInfo = 0x4u;
constexpr uint32_t kSaOnStack = 0x08000000u;
constexpr uint32_t kSaNodefer = 0x40000000u;
constexpr uint32_t kSaResetHand = 0x80000000u;
constexpr uint64_t kSignalFrameSize = 8192;
constexpr uint64_t kSignalFrameContext = 256;

uint64_t SignalBit(int signal_number) {
  return signal_number > 0 && signal_number < 64
             ? uint64_t{1} << (signal_number - 1)
             : 0;
}

}  // namespace

GuestSignalDispatcher::GuestSignalDispatcher(GuestAddressSpace& address_space,
                                             GuestThreadManager& threads)
    : address_space_(address_space), threads_(threads) {}

bool GuestSignalDispatcher::IsSignalSymbol(const std::string& name) {
  static const std::set<std::string> symbols = {
      "signal",       "sigaction",    "sigprocmask", "pthread_sigmask",
      "raise",        "kill",         "tgkill",      "pthread_kill",
      "sigpending",   "sigsuspend",   "sigwait",     "sigwaitinfo",
      "sigtimedwait", "sigaltstack",  "sigemptyset", "sigfillset",
      "sigaddset",    "sigdelset",    "sigismember", "sigreturn",
      "__restore_rt",
  };
  return symbols.find(name) != symbols.end();
}

GuestSignalDispatcher::ThreadState& GuestSignalDispatcher::StateFor(
    GuestThread* thread) {
  return thread_states_[thread];
}

bool GuestSignalDispatcher::ReadSet(uint64_t address, uint64_t* mask) const {
  return address != 0 && mask != nullptr &&
         address_space_.ReadU64(address, mask);
}

bool GuestSignalDispatcher::WriteSet(uint64_t address, uint64_t mask) {
  return address != 0 && address_space_.WriteU64(address, mask);
}

bool GuestSignalDispatcher::Deliver(int signal_number, GuestThread* thread,
                                    A64Cpu& cpu, std::string* error,
                                    bool apply_context) {
  if (signal_number <= 0 || signal_number >= 64) {
    if (error != nullptr) *error = "nativevm: invalid Guest signal";
    return false;
  }
  SignalAction action;
  ThreadState state;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto found_action = actions_.find(signal_number);
    if (found_action != actions_.end()) action = found_action->second;
    state = StateFor(thread);
  }
  const uint64_t bit = SignalBit(signal_number);
  if (action.handler == 1) return true;
  if (action.handler == 0) {
    cpu.RequestThreadExit(static_cast<uint64_t>(128 + signal_number));
    return true;
  }
  uint64_t frame = state.frame;
  if (frame == 0) {
    void* allocation = address_space_.Reserve(
        kSignalFrameSize, PROT_READ | PROT_WRITE, "guest-signal-frame", error);
    if (allocation == nullptr) return false;
    frame = reinterpret_cast<uint64_t>(allocation);
    std::lock_guard<std::mutex> lock(mutex_);
    StateFor(thread).frame = frame;
  }
  std::vector<uint8_t> zero(static_cast<size_t>(kSignalFrameSize), 0);
  if (!address_space_.Write(frame, zero.data(), zero.size())) {
    if (error != nullptr) *error = "nativevm: Guest signal frame fault";
    return false;
  }
  address_space_.WriteU32(frame, static_cast<uint32_t>(signal_number));
  address_space_.WriteU32(frame + 4, 0);
  address_space_.WriteU32(frame + 8, 0);
  const uint64_t context = frame + kSignalFrameContext;
  address_space_.WriteU32(context + 40,
                          static_cast<uint32_t>(state.blocked));
  const A64ThreadContext& current = cpu.context();
  for (int index = 0; index < 31; ++index) {
    address_space_.WriteU64(context + 184 + index * 8, current.x[index]);
  }
  address_space_.WriteU64(context + 432, current.sp);
  address_space_.WriteU64(context + 440, current.pc);
  address_space_.WriteU64(context + 448, current.nzcv);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ThreadState& mutable_state = StateFor(thread);
    mutable_state.pending &= ~bit;
    mutable_state.blocked |=
        action.mask | ((action.flags & kSaNodefer) != 0 ? 0 : bit);
  }
  std::vector<uint64_t> arguments{
      static_cast<uint64_t>(signal_number)};
  if ((action.flags & kSaSigInfo) != 0) {
    arguments.push_back(frame);
    arguments.push_back(context);
  }
  const uint64_t original_sp = cpu.context().sp;
  if ((action.flags & kSaOnStack) != 0 && state.alternate_stack != 0 &&
      state.alternate_size != 0) {
    cpu.context().sp =
        (state.alternate_stack + state.alternate_size) & ~uint64_t{15};
  }
  A64CallResult result = cpu.CallNested(action.handler, arguments);
  cpu.context().sp = original_sp;
  if (apply_context) {
    A64ThreadContext restored = cpu.context();
    for (int index = 0; index < 31; ++index) {
      address_space_.ReadU64(context + 184 + index * 8,
                             &restored.x[index]);
    }
    address_space_.ReadU64(context + 432, &restored.sp);
    address_space_.ReadU64(context + 440, &restored.pc);
    uint64_t nzcv = 0;
    address_space_.ReadU64(context + 448, &nzcv);
    restored.nzcv = static_cast<uint32_t>(nzcv);
    cpu.context() = restored;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ThreadState& mutable_state = StateFor(thread);
    mutable_state.blocked = state.blocked;
    if ((action.flags & kSaResetHand) != 0) {
      actions_.erase(signal_number);
    }
  }
  if (!result.ok) {
    if (error != nullptr) *error = "nativevm: Guest signal handler failed: " +
                                  result.error;
    return false;
  }
  return true;
}

bool GuestSignalDispatcher::HandleFault(A64FaultKind kind, A64Cpu& cpu,
                                        std::string* error) {
  if (kind == A64FaultKind::kNone) return false;
  GuestThread* current = threads_.Current();
  const int signal_number =
      kind == A64FaultKind::kIll ? 4 : 11;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto action = actions_.find(signal_number);
    if (action == actions_.end() || action->second.handler <= 1) {
      if (error != nullptr) {
        *error = kind == A64FaultKind::kIll
                     ? "nativevm: unhandled Guest SIGILL"
                     : "nativevm: unhandled Guest SIGSEGV";
      }
      return false;
    }
  }
  return Deliver(signal_number, current, cpu, error, true);
}

bool GuestSignalDispatcher::QueueSignal(int signal_number, GuestThread* thread,
                                        A64Cpu& cpu, std::string* error) {
  if (thread == nullptr || signal_number <= 0 || signal_number >= 64) {
    if (error != nullptr) *error = "nativevm: invalid Guest signal target";
    return false;
  }
  uint64_t blocked = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ThreadState& state = StateFor(thread);
    blocked = state.blocked;
    if ((blocked & SignalBit(signal_number)) != 0) {
      state.pending |= SignalBit(signal_number);
      pending_cv_.notify_all();
      return true;
    }
  }
  if (thread != threads_.Current()) {
    std::lock_guard<std::mutex> lock(mutex_);
    StateFor(thread).pending |= SignalBit(signal_number);
    pending_cv_.notify_all();
    return true;
  }
  return Deliver(signal_number, thread, cpu, error);
}

bool GuestSignalDispatcher::CheckPending(A64Cpu& cpu, std::string* error) {
  GuestThread* current = threads_.Current();
  if (current == nullptr) return true;
  int signal_number = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const int pending =
        std::countr_zero(StateFor(current).pending & ~StateFor(current).blocked);
    if (pending != 64) signal_number = pending + 1;
  }
  return signal_number == 0 ||
         Deliver(signal_number, current, cpu, error);
}

int GuestSignalDispatcher::SetErrno(GuestThread* thread, int errno_value) {
  if (thread != nullptr) {
    address_space_.WriteU32(threads_.ErrnoAddress(thread),
                            static_cast<uint32_t>(errno_value));
  }
  return -1;
}

bool GuestSignalDispatcher::HandleExternal(const std::string& name, A64Cpu& cpu,
                                           std::string* error) {
  GuestThread* current = threads_.Current();
  const uint64_t result = [&]() -> uint64_t {
    if (name == "signal") {
      const int signal_number = static_cast<int>(cpu.ReadX(0));
      if (signal_number <= 0 || signal_number >= 64) {
        SetErrno(current, EINVAL);
        return UINT64_MAX;
      }
      SignalAction previous;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        auto found = actions_.find(signal_number);
        if (found != actions_.end()) previous = found->second;
        SignalAction action;
        action.handler = cpu.ReadX(1);
        actions_[signal_number] = action;
      }
      return previous.handler;
    }
    if (name == "sigaction") {
      const int signal_number = static_cast<int>(cpu.ReadX(0));
      if (signal_number <= 0 || signal_number >= 64) {
        SetErrno(current, EINVAL);
        return UINT64_MAX;
      }
      uint64_t old_flags = 0;
      uint64_t old_handler = 0;
      uint64_t old_mask = 0;
      uint64_t old_restorer = 0;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        auto found = actions_.find(signal_number);
        if (found != actions_.end()) {
          old_flags = found->second.flags;
          old_handler = found->second.handler;
          old_mask = found->second.mask;
          old_restorer = found->second.restorer;
        }
        if (cpu.ReadX(1) != 0) {
          SignalAction action;
          uint32_t flags = 0;
          address_space_.ReadU32(cpu.ReadX(1), &flags);
          action.flags = flags;
          address_space_.ReadU64(cpu.ReadX(1) + 8, &action.handler);
          address_space_.ReadU64(cpu.ReadX(1) + 16, &action.mask);
          address_space_.ReadU64(cpu.ReadX(1) + 24, &action.restorer);
          actions_[signal_number] = action;
        }
      }
      if (cpu.ReadX(2) != 0) {
        address_space_.WriteU32(cpu.ReadX(2), static_cast<uint32_t>(old_flags));
        address_space_.WriteU64(cpu.ReadX(2) + 8, old_handler);
        address_space_.WriteU64(cpu.ReadX(2) + 16, old_mask);
        address_space_.WriteU64(cpu.ReadX(2) + 24, old_restorer);
      }
      return 0;
    }
    if (name == "sigprocmask" || name == "pthread_sigmask") {
      const uint64_t how = cpu.ReadX(0);
      const uint64_t set_address = cpu.ReadX(1);
      const uint64_t old_address = cpu.ReadX(2);
      uint64_t set = 0;
      if (!ReadSet(set_address, &set)) set = 0;
      int deliver = 0;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        ThreadState& state = StateFor(current);
        if (old_address != 0) WriteSet(old_address, state.blocked);
        if (how == kSigBlock) state.blocked |= set;
        else if (how == kSigUnblock) state.blocked &= ~set;
        else if (how == kSigSetMask) state.blocked = set;
        else return EINVAL;
        const uint64_t uncatchable =
            SignalBit(kSigKill) | SignalBit(kSigStop);
        state.blocked &= ~uncatchable;
        const int pending = std::countr_zero(state.pending & ~state.blocked);
        if (pending != 64) deliver = pending + 1;
      }
      if (deliver != 0 && !Deliver(deliver, current, cpu, error)) {
        return UINT64_MAX;
      }
      return 0;
    }
    if (name == "sigpending") {
      std::lock_guard<std::mutex> lock(mutex_);
      return WriteSet(cpu.ReadX(0), StateFor(current).pending) ? 0 : EFAULT;
    }
    if (name == "raise") {
      const int signal_number = static_cast<int>(cpu.ReadX(0));
      return QueueSignal(signal_number, current, cpu, error)
                 ? 0
                 : static_cast<uint64_t>(-1);
    }
    if (name == "kill") {
      const int signal_number = static_cast<int>(cpu.ReadX(1));
      if (signal_number == 0) return 0;
      return QueueSignal(signal_number, current, cpu, error)
                 ? 0
                 : static_cast<uint64_t>(-1);
    }
    if (name == "tgkill") {
      GuestThread* target =
          threads_.Find(static_cast<uint32_t>(cpu.ReadX(1)));
      const int signal_number = static_cast<int>(cpu.ReadX(2));
      return QueueSignal(signal_number, target, cpu, error)
                 ? 0
                 : static_cast<uint64_t>(ESRCH);
    }
    if (name == "pthread_kill") {
      GuestThread* target = threads_.FindByPthread(cpu.ReadX(0));
      const int signal_number = static_cast<int>(cpu.ReadX(1));
      return QueueSignal(signal_number, target, cpu, error)
                 ? 0
                 : static_cast<uint64_t>(ESRCH);
    }
    if (name == "sigemptyset") return WriteSet(cpu.ReadX(0), 0) ? 0 : EFAULT;
    if (name == "sigfillset") return WriteSet(cpu.ReadX(0), kSignalMask) ? 0 : EFAULT;
    if (name == "sigaddset" || name == "sigdelset") {
      const int signal_number = static_cast<int>(cpu.ReadX(1));
      const uint64_t bit = SignalBit(signal_number);
      if (bit == 0 || signal_number == kSigKill || signal_number == kSigStop) {
        return EINVAL;
      }
      uint64_t set = 0;
      if (!ReadSet(cpu.ReadX(0), &set)) return EFAULT;
      set = name == "sigaddset" ? set | bit : set & ~bit;
      return WriteSet(cpu.ReadX(0), set) ? 0 : EFAULT;
    }
    if (name == "sigismember") {
      uint64_t set = 0;
      return ReadSet(cpu.ReadX(0), &set)
                 ? ((set & SignalBit(static_cast<int>(cpu.ReadX(1)))) != 0)
                 : EFAULT;
    }
    if (name == "sigaltstack") {
      std::lock_guard<std::mutex> lock(mutex_);
      ThreadState& state = StateFor(current);
      if (cpu.ReadX(1) != 0) {
        address_space_.WriteU64(cpu.ReadX(1), state.alternate_stack);
        address_space_.WriteU32(cpu.ReadX(1) + 8,
                                state.alternate_flags);
        address_space_.WriteU64(cpu.ReadX(1) + 16, state.alternate_size);
      }
      if (cpu.ReadX(0) != 0) {
        address_space_.ReadU64(cpu.ReadX(0), &state.alternate_stack);
        address_space_.ReadU32(cpu.ReadX(0) + 8, &state.alternate_flags);
        address_space_.ReadU64(cpu.ReadX(0) + 16, &state.alternate_size);
      }
      return 0;
    }
    if (name == "sigwait" || name == "sigwaitinfo" ||
        name == "sigtimedwait") {
      uint64_t set = 0;
      if (!ReadSet(cpu.ReadX(0), &set)) return EFAULT;
      std::unique_lock<std::mutex> lock(mutex_);
      ThreadState& state = StateFor(current);
      if (name == "sigtimedwait") {
        uint64_t seconds = 0;
        uint64_t nanoseconds = 0;
        if (cpu.ReadX(2) != 0) {
          address_space_.ReadU64(cpu.ReadX(2), &seconds);
          address_space_.ReadU64(cpu.ReadX(2) + 8, &nanoseconds);
        }
        const auto timeout =
            std::chrono::seconds(seconds) + std::chrono::nanoseconds(nanoseconds);
        pending_cv_.wait_for(lock, timeout, [&] {
          return (state.pending & set) != 0;
        });
      } else {
        pending_cv_.wait(lock, [&] { return (state.pending & set) != 0; });
      }
      const int pending = std::countr_zero(state.pending & set);
      if (pending == 64) return EAGAIN;
      const int signal_number = pending + 1;
      state.pending &= ~SignalBit(signal_number);
      lock.unlock();
      if (name == "sigwait") {
        address_space_.WriteU32(cpu.ReadX(1), signal_number);
        return 0;
      }
      address_space_.WriteU32(cpu.ReadX(0), signal_number);
      return signal_number;
    }
    if (name == "sigsuspend") {
      uint64_t replacement = 0;
      ReadSet(cpu.ReadX(0), &replacement);
      uint64_t old_blocked = 0;
      int pending = 0;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        ThreadState& state = StateFor(current);
        old_blocked = state.blocked;
        state.blocked = replacement;
        pending_cv_.wait(lock, [&] {
          return (state.pending & ~state.blocked) != 0;
        });
        pending = std::countr_zero(state.pending & ~state.blocked);
      }
      if (pending != 64) Deliver(pending + 1, current, cpu, error);
      {
        std::lock_guard<std::mutex> lock(mutex_);
        StateFor(current).blocked = old_blocked;
      }
      return static_cast<uint64_t>(SetErrno(current, EINTR));
    }
    if (name == "sigreturn" || name == "__restore_rt") {
      return 0;
    }
    return 0;
  }();
  cpu.SetReturnValue(result);
  return true;
}

}  // namespace dexvm::nativevm
