#include "nativevm/vm_signal.h"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <cstdio>
#if defined(__ANDROID__)
#include <android/log.h>
#endif
#include <limits>
#include <string_view>
#include <vector>

#include "nativevm/vm_address_space.h"

namespace nestvm::nativevm {
namespace {

constexpr int kSigKill = 9;
constexpr int kSigalrm = 14;
constexpr int kSigCont = 18;
constexpr int kSigStop = 19;
constexpr uint64_t kSignalMask = 0xFFFFFFFFFFFFFFFFull;
constexpr uint64_t kSigBlock = 0;
constexpr uint64_t kSigUnblock = 1;
constexpr uint64_t kSigSetMask = 2;
constexpr uint32_t kIllIllopc = 1;
constexpr uint32_t kSegvMaperr = 1;
constexpr uint32_t kSegvAccerr = 2;
constexpr uint32_t kTrapBrkpt = 1;
constexpr uint32_t kBusAdraln = 1;
constexpr uint32_t kFpeFltinv = 7;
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

int SignalNumberForFault(A64FaultKind kind) {
  switch (kind) {
  case A64FaultKind::kIll:
    return 4;
  case A64FaultKind::kTrap:
    return 5;
  case A64FaultKind::kAlignment:
    return 7;
  case A64FaultKind::kFpe:
    return 8;
  case A64FaultKind::kSegv:
    return 11;
  case A64FaultKind::kNone:
    return 0;
  }
  return 0;
}

const char* SignalNameForFault(A64FaultKind kind) {
  switch (kind) {
  case A64FaultKind::kIll:
    return "SIGILL";
  case A64FaultKind::kTrap:
    return "SIGTRAP";
  case A64FaultKind::kAlignment:
    return "SIGBUS";
  case A64FaultKind::kFpe:
    return "SIGFPE";
  case A64FaultKind::kSegv:
    return "SIGSEGV";
  case A64FaultKind::kNone:
    return "";
  }
  return "";
}

}  // namespace

GuestSignalDispatcher::GuestSignalDispatcher(GuestAddressSpace& address_space,
                                             GuestThreadManager& threads)
    : address_space_(address_space), threads_(threads) {}

GuestSignalDispatcher::~GuestSignalDispatcher() {
  process_stopped_.store(false, std::memory_order_release);
  stop_cv_.notify_all();
  {
    std::lock_guard<std::mutex> lock(timer_mutex_);
    timer_stop_ = true;
    timer_target_ = nullptr;
  }
  timer_cv_.notify_all();
  if (timer_thread_.joinable()) timer_thread_.join();
}

bool GuestSignalDispatcher::IsSignalSymbol(const std::string& name) {
  static constexpr std::string_view symbols[] = {
      "__restore_rt", "alarm",        "getitimer",   "kill",
      "pause",        "pthread_kill", "pthread_sigmask", "raise", "setitimer",
      "sigaction",    "sigaddset",    "sigaltstack", "sigdelset",
      "sigemptyset",  "sigfillset",   "sigismember", "signal",
      "sigpending",   "sigprocmask",  "sigreturn",   "sigsuspend",
      "sigtimedwait", "sigwait",      "sigwaitinfo", "tgkill",
  };
  return std::binary_search(std::begin(symbols), std::end(symbols),
                            std::string_view(name));
}

void GuestSignalDispatcher::SetPending(ThreadState& state,
                                       int signal_number) {
  const uint64_t bit = SignalBit(signal_number);
  if ((state.pending & bit) == 0) {
    state.pending |= bit;
    pending_signal_count_.fetch_add(1, std::memory_order_release);
  }
}

void GuestSignalDispatcher::ClearPending(ThreadState& state,
                                         int signal_number) {
  const uint64_t bit = SignalBit(signal_number);
  if ((state.pending & bit) != 0) {
    state.pending &= ~bit;
    pending_signal_count_.fetch_sub(1, std::memory_order_release);
  }
}

void GuestSignalDispatcher::PostSignal(int signal_number,
                                       GuestThread* thread) {
  if (thread == nullptr || signal_number <= 0 || signal_number >= 64) return;
  std::lock_guard<std::mutex> lock(mutex_);
  SetPending(StateFor(thread), signal_number);
  pending_cv_.notify_all();
}

void GuestSignalDispatcher::StartTimer(
    GuestThread* target, std::chrono::microseconds value,
    std::chrono::microseconds interval) {
  {
    std::lock_guard<std::mutex> lock(timer_mutex_);
    ++timer_generation_;
    timer_target_ = value.count() > 0 ? target : nullptr;
    timer_interval_ = interval;
    timer_deadline_ = std::chrono::steady_clock::now() + value;
    if (timer_target_ != nullptr && !timer_thread_.joinable()) {
      timer_thread_ = std::thread([this] {
        std::unique_lock<std::mutex> lock(timer_mutex_);
        while (!timer_stop_) {
          if (timer_target_ == nullptr) {
            timer_cv_.wait(lock);
            continue;
          }
          const uint64_t generation = timer_generation_;
          timer_cv_.wait_until(lock, timer_deadline_);
          if (timer_stop_ || timer_target_ == nullptr ||
              generation != timer_generation_ ||
              std::chrono::steady_clock::now() < timer_deadline_) {
            continue;
          }
          GuestThread* target_thread = timer_target_;
          if (timer_interval_.count() > 0) {
            timer_deadline_ += timer_interval_;
          } else {
            timer_target_ = nullptr;
          }
          lock.unlock();
          PostSignal(kSigalrm, target_thread);
          lock.lock();
        }
      });
    }
  }
  timer_cv_.notify_all();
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
  if (state.signal_depth >= 8) {
    if (error != nullptr) {
      *error = "nativevm: Guest signal recursion limit (signal=" +
               std::to_string(signal_number) + ")";
    }
    return false;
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
  const A64FaultKind fault = apply_context ? cpu.LastFault()
                                           : A64FaultKind::kNone;
  const uint64_t fault_address =
      fault == A64FaultKind::kNone ? 0 : cpu.FaultAddress();
  uint32_t signal_code = 0;
  if (fault == A64FaultKind::kIll) {
    signal_code = kIllIllopc;
  } else if (fault == A64FaultKind::kSegv) {
    signal_code =
        address_space_.Contains(fault_address) ? kSegvAccerr : kSegvMaperr;
  } else if (fault == A64FaultKind::kTrap) {
    signal_code = kTrapBrkpt;
  } else if (fault == A64FaultKind::kAlignment) {
    signal_code = kBusAdraln;
  } else if (fault == A64FaultKind::kFpe) {
    signal_code = kFpeFltinv;
  }
  address_space_.WriteU32(frame + 8, signal_code);
  if (fault != A64FaultKind::kNone) {
    address_space_.WriteU64(frame + 16, fault_address);
  }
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
  address_space_.WriteU64(context + 456, current.fpcr);
  address_space_.WriteU64(context + 464, current.fpsr);
  address_space_.WriteU64(context + 472, current.daif);
  address_space_.WriteU64(context + 480, current.tpidr_el0);
  address_space_.Write(context + 512, current.vector, sizeof(current.vector));
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ThreadState& mutable_state = StateFor(thread);
    ClearPending(mutable_state, signal_number);
    mutable_state.blocked |=
        action.mask | ((action.flags & kSaNodefer) != 0 ? 0 : bit);
  }
  std::vector<uint64_t> arguments{
      static_cast<uint64_t>(signal_number)};
  arguments.push_back(frame);
  arguments.push_back(context);
  const uint64_t original_sp = cpu.context().sp;
  if ((action.flags & kSaOnStack) != 0 && state.alternate_stack != 0 &&
      state.alternate_size != 0) {
    cpu.context().sp =
        (state.alternate_stack + state.alternate_size) & ~uint64_t{15};
  }
  // 故障上下文可能是 sp=0（例如 guest 线程上下文已损坏）。此时若仍调用
  // handler，handler 首条压栈指令会再次缺页，继续进入 Deliver 形成无限嵌套，
  // 最终以宿主栈溢出 SIGSEGV 杀死整个 VM 进程。这里直接按投递失败处理。
  const uint64_t handler_sp = cpu.context().sp;
  if (handler_sp < 32 || !address_space_.Contains(handler_sp - 16)) {
    cpu.context().sp = original_sp;
    if (error != nullptr) {
      *error = "nativevm: Guest signal stack invalid (signal=" +
               std::to_string(signal_number) + ", sp=0x" + [&] {
                 char text[32];
                 std::snprintf(text, sizeof(text), "%llx",
                               static_cast<unsigned long long>(handler_sp));
                 return std::string(text);
               }() + ")";
    }
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    StateFor(thread).signal_depth = state.signal_depth + 1;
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
    uint64_t fpcr = 0;
    uint64_t fpsr = 0;
    uint64_t daif = 0;
    uint64_t tpidr = 0;
    address_space_.ReadU64(context + 456, &fpcr);
    address_space_.ReadU64(context + 464, &fpsr);
    address_space_.ReadU64(context + 472, &daif);
    address_space_.ReadU64(context + 480, &tpidr);
    restored.fpcr = static_cast<uint32_t>(fpcr);
    restored.fpsr = static_cast<uint32_t>(fpsr);
    restored.daif = static_cast<uint32_t>(daif);
    restored.tpidr_el0 = tpidr;
    address_space_.Read(context + 512, restored.vector,
                        sizeof(restored.vector));
    cpu.context() = restored;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ThreadState& mutable_state = StateFor(thread);
    mutable_state.blocked = state.blocked;
    mutable_state.signal_depth = state.signal_depth;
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
  const int signal_number = SignalNumberForFault(kind);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto action = actions_.find(signal_number);
    if (action == actions_.end() || action->second.handler <= 1) {
#if defined(__ANDROID__)
      {
        const A64ThreadContext& c = cpu.context();
        char fbuf[512]; int fpos = 0;
        uint64_t fp = c.x[29];
        for (int fi = 0; fi < 8 && fp >= 16; ++fi) {
          uint64_t nfp = 0, lr = 0;
          if (!address_space_.ReadU64(fp, &nfp) || !address_space_.ReadU64(fp + 8, &lr)) break;
          fpos += std::snprintf(fbuf + fpos, sizeof(fbuf) - fpos, " %llx:%llx", (unsigned long long)fp, (unsigned long long)lr);
          if (nfp <= fp || nfp - fp > 0x10000) break;
          fp = nfp;
        }
        __android_log_print(ANDROID_LOG_ERROR, "NestVmFault", "frames:%s", fbuf);
        __android_log_print(ANDROID_LOG_ERROR, "NestVmFault",
            "unhandled kind=%d pc=%llx sp=%llx lr=%llx x0=%llx x1=%llx x2=%llx x8=%llx x19=%llx x20=%llx x29=%llx x30=%llx active_meta=%p",
            (int)kind, (unsigned long long)c.pc, (unsigned long long)c.sp,
            (unsigned long long)c.x[30], (unsigned long long)c.x[0],
            (unsigned long long)c.x[1], (unsigned long long)c.x[2],
            (unsigned long long)c.x[8], (unsigned long long)c.x[19],
            (unsigned long long)c.x[20], (unsigned long long)c.x[29],
            (unsigned long long)c.x[30], (const void*)c.active_jit_meta);
      }
#endif
      if (kind == A64FaultKind::kTrap) {
        const A64ThreadContext& c = cpu.context();
        uint64_t guard = 0, saved = 0, got = 0, got2 = 0;
        address_space_.ReadU64(c.tpidr_el0 + 0x28, &guard);
        if (c.x[29] >= 8) address_space_.ReadU64(c.x[29] - 8, &saved);
        const uint64_t base = c.pc - 0x3a9034;
        address_space_.ReadU64(base + 0x53a430, &got);
        address_space_.ReadU64(base + 0x53a438, &got2);
        uint64_t x23guard = 0;
        if (c.x[23] != 0) address_space_.ReadU64(c.x[23] + 0x28, &x23guard);
        uint64_t elfbase = 0;
        const uint64_t page = c.pc & ~uint64_t{0xfff};
        for (uint64_t d = 0; d < 0x4000000; d += 0x1000) {
          uint32_t magic = 0;
          if (d > page) break;
          if (address_space_.ReadU32(page - d, &magic) && magic == 0x464c457f) {
            elfbase = page - d;
            break;
          }
        }
        __android_log_print(ANDROID_LOG_ERROR, "NestVmTrapDiag",
                            "thread=%s pc=0x%llx elfbase=0x%llx off=0x%llx x8=0x%llx x9=0x%llx x10=0x%llx x16=0x%llx x17=0x%llx x29=0x%llx guard=0x%llx saved=0x%llx x23=0x%llx x23guard=0x%llx got430=0x%llx got438=0x%llx tpidr=0x%llx",
                            current != nullptr ? current->name().c_str() : "?",
                            (unsigned long long)c.pc, (unsigned long long)elfbase,
                            (unsigned long long)(c.pc - elfbase),
                            (unsigned long long)c.x[8], (unsigned long long)c.x[9],
                            (unsigned long long)c.x[10], (unsigned long long)c.x[16],
                            (unsigned long long)c.x[17], (unsigned long long)c.x[29],
                            (unsigned long long)guard, (unsigned long long)saved,
                            (unsigned long long)c.x[23], (unsigned long long)x23guard,
                            (unsigned long long)got, (unsigned long long)got2,
                            (unsigned long long)c.tpidr_el0);
      }
      if (error != nullptr) {
        *error = std::string("nativevm: unhandled Guest ") +
                 SignalNameForFault(kind) + " action=" +
            (action == actions_.end()
                 ? std::string("missing")
                 : std::to_string(action->second.handler));
      }
      return false;
    }
    const ThreadState& state = StateFor(current);
    if (signal_number == 11 && state.signal_depth == 0) {
      const A64ThreadContext& c = cpu.context();
      __android_log_print(ANDROID_LOG_INFO, "NestVmGuestFaultDeliver",
                          "sig=11 pc=0x%llx lr=0x%llx addr=0x%llx handler=0x%llx tid=%d",
                          (unsigned long long)c.pc,
                          (unsigned long long)c.x[30],
                          (unsigned long long)cpu.FaultAddress(),
                          (unsigned long long)action->second.handler,
                          gettid());
    }
    if (state.signal_depth > 0 ||
        (state.blocked & SignalBit(signal_number)) != 0) {
      if (error != nullptr) {
        *error = std::string("nativevm: unhandled recursive Guest ") +
                 SignalNameForFault(kind) + " (depth=" +
                 std::to_string(state.signal_depth) + ")";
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
  if (signal_number == kSigKill) {
    TerminateThreadGroup(signal_number);
    return true;
  }
  if (signal_number == kSigStop) {
    StopThreadGroup();
    return true;
  }
  if (signal_number == kSigCont) {
    ContinueThreadGroup();
    return true;
  }
  uint64_t blocked = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ThreadState& state = StateFor(thread);
    blocked = state.blocked;
    if ((blocked & SignalBit(signal_number)) != 0) {
      SetPending(state, signal_number);
      pending_cv_.notify_all();
      return true;
    }
  }
  if (thread != threads_.Current()) {
    std::lock_guard<std::mutex> lock(mutex_);
    SetPending(StateFor(thread), signal_number);
    pending_cv_.notify_all();
    return true;
  }
  return Deliver(signal_number, thread, cpu, error);
}

void GuestSignalDispatcher::TerminateThreadGroup(int signal_number) {
#if defined(__ANDROID__)
  GuestThread* current = threads_.Current();
  __android_log_print(ANDROID_LOG_INFO, "NestVmSigLog",
                      "TerminateThreadGroup sig=%d from_tid=%u", signal_number,
                      current != nullptr ? current->tid() : 0u);
#endif
  // fork 出来的真实子进程必须按内核语义以信号终止，父进程 wait4 才能看到
  // WIFSIGNALED/WTERMSIG，而不是伪装成 exit(128+sig) 的正常退出码。
  if (forked_child_process_ && signal_number == kSigKill) {
    ::kill(::getpid(), SIGKILL);
    ::_exit(128 + signal_number);
  }
  ContinueThreadGroup();
  const uint64_t status = static_cast<uint64_t>(128 + signal_number);
  for (GuestThread* thread : threads_.SnapshotThreads()) {
    thread->cpu().RequestThreadExit(status);
  }
}

void GuestSignalDispatcher::StopThreadGroup() {
  process_stopped_.store(true, std::memory_order_release);
}

void GuestSignalDispatcher::ContinueThreadGroup() {
  process_stopped_.store(false, std::memory_order_release);
  stop_cv_.notify_all();
}

bool GuestSignalDispatcher::SendProcessSignal(int signal_number) {
  if (signal_number <= 0 || signal_number >= 64) return false;
  if (signal_number == kSigKill) {
    TerminateThreadGroup(signal_number);
    return true;
  }
  if (signal_number == kSigStop) {
    StopThreadGroup();
    return true;
  }
  if (signal_number == kSigCont) {
    ContinueThreadGroup();
    return true;
  }
  return false;
}

bool GuestSignalDispatcher::QueueProcessSignal(int signal_number,
                                               GuestThread* current,
                                               A64Cpu& cpu,
                                               std::string* error) {
  if (signal_number <= 0 || signal_number >= 64 || current == nullptr) {
    if (error != nullptr) *error = "nativevm: invalid Guest process signal";
    return false;
  }
  std::vector<GuestThread*> threads = threads_.SnapshotThreads();
  if (threads.empty()) return false;
  GuestThread* target = current;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t bit = SignalBit(signal_number);
    if ((StateFor(current).blocked & bit) != 0) {
      target = nullptr;
      for (GuestThread* thread : threads) {
        if ((StateFor(thread).blocked & bit) == 0) {
          target = thread;
          break;
        }
      }
      if (target == nullptr) target = current;
    }
  }
  return QueueSignal(signal_number, target, cpu, error);
}

bool GuestSignalDispatcher::CheckPending(A64Cpu& cpu, std::string* error) {
  // 热路径：每个 JIT block 边界都会调用。无挂起信号且未 stop 时直接返回，
  // 避免访问 GuestThreadManager::Current() 的 thread_local（libnestvm 被
  // dlopen 时走动态 TLS resolver）。
  if (!process_stopped_.load(std::memory_order_acquire) &&
      pending_signal_count_.load(std::memory_order_acquire) == 0) {
    return true;
  }
  GuestThread* current = threads_.Current();
  if (current == nullptr) return true;
  if (process_stopped_.load(std::memory_order_acquire)) {
    std::unique_lock<std::mutex> lock(stop_mutex_);
    stop_cv_.wait(lock, [&] {
      return !process_stopped_.load(std::memory_order_acquire);
    });
  }
  if (pending_signal_count_.load(std::memory_order_acquire) == 0) {
    return true;
  }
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

bool GuestSignalDispatcher::HasPendingSignal(uint64_t mask) {
  GuestThread* current = threads_.Current();
  if (current == nullptr) {
    std::vector<GuestThread*> threads = threads_.SnapshotThreads();
    if (!threads.empty()) current = threads.front();
  }
  if (current == nullptr || mask == 0) return false;
  std::lock_guard<std::mutex> lock(mutex_);
  return (StateFor(current).pending & mask) != 0;
}

bool GuestSignalDispatcher::WaitForPendingSignal(uint64_t mask,
                                                 bool nonblocking,
                                                 uint32_t* signal_number) {
  GuestThread* current = threads_.Current();
  if (current == nullptr) {
    std::vector<GuestThread*> threads = threads_.SnapshotThreads();
    if (!threads.empty()) current = threads.front();
  }
  if (current == nullptr || mask == 0 || signal_number == nullptr) {
    return false;
  }
  std::unique_lock<std::mutex> lock(mutex_);
  ThreadState& state = StateFor(current);
  if ((state.pending & mask) == 0) {
    if (nonblocking) return false;
    pending_cv_.wait(lock, [&] { return (state.pending & mask) != 0; });
  }
  const int pending = std::countr_zero(state.pending & mask);
  if (pending == 64) return false;
  *signal_number = static_cast<uint32_t>(pending + 1);
  ClearPending(state, pending + 1);
  return true;
}

bool GuestSignalDispatcher::SyscallRtSigaction(uint64_t signal_number,
                                               uint64_t act_address,
                                               uint64_t old_address,
                                               uint64_t sigset_size,
                                               int* out_errno) {
  if (out_errno != nullptr) *out_errno = 0;
  // arm64 内核 sigset_t = 8 字节；sigsetsize 必须是 8（兼容传 0 的旧调用）。
  if (sigset_size != 0 && sigset_size != 8) {
    if (out_errno != nullptr) *out_errno = EINVAL;
    return false;
  }
  if (signal_number == 0 || signal_number >= 64) {
    if (out_errno != nullptr) *out_errno = EINVAL;
    return false;
  }
  SignalAction next;
  const bool has_new = act_address != 0;
  if (has_new) {
    uint64_t handler = 0;
    uint64_t flags = 0;
    uint64_t restorer = 0;
    uint64_t mask = 0;
    if (!address_space_.ReadU64(act_address, &handler) ||
        !address_space_.ReadU64(act_address + 8, &flags) ||
        !address_space_.ReadU64(act_address + 16, &restorer) ||
        !address_space_.ReadU64(act_address + 24, &mask)) {
      if (out_errno != nullptr) *out_errno = EFAULT;
      return false;
    }
    next.handler = handler;
    next.flags = static_cast<uint32_t>(flags);
    next.restorer = restorer;
    next.mask = mask;
  }
  SignalAction previous;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto found = actions_.find(static_cast<int>(signal_number));
    if (found != actions_.end()) previous = found->second;
    if (has_new) actions_[static_cast<int>(signal_number)] = next;
  }
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmSigDiag",
                      "rt_sigaction sig=%llu set=%d handler=0x%llx flags=0x%x old=%d",
                      (unsigned long long)signal_number, has_new ? 1 : 0,
                      (unsigned long long)next.handler, next.flags,
                      old_address != 0 ? 1 : 0);
#endif
  if (old_address != 0) {
    if (!address_space_.WriteU64(old_address, previous.handler) ||
        !address_space_.WriteU64(old_address + 8, previous.flags) ||
        !address_space_.WriteU64(old_address + 16, previous.restorer) ||
        !address_space_.WriteU64(old_address + 24, previous.mask)) {
      if (out_errno != nullptr) *out_errno = EFAULT;
      return false;
    }
  }
  return true;
}

bool GuestSignalDispatcher::SyscallRtSigprocmask(uint64_t how,
                                                 uint64_t set_address,
                                                 uint64_t old_address,
                                                 uint64_t sigset_size,
                                                 GuestThread* caller,
                                                 int* out_errno) {
  if (out_errno != nullptr) *out_errno = 0;
  if (sigset_size != 0 && sigset_size != 8) {
    if (out_errno != nullptr) *out_errno = EINVAL;
    return false;
  }
  if (how > 2) {
    if (out_errno != nullptr) *out_errno = EINVAL;
    return false;
  }
  uint64_t set = 0;
  if (set_address != 0 && !address_space_.ReadU64(set_address, &set)) {
    if (out_errno != nullptr) *out_errno = EFAULT;
    return false;
  }
  GuestThread* current = caller != nullptr ? caller : threads_.Current();
  uint64_t old = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ThreadState& state = StateFor(current);
    old = state.blocked;
    if (set_address != 0) {
      if (how == 0) state.blocked |= set;          // SIG_BLOCK
      else if (how == 1) state.blocked &= ~set;   // SIG_UNBLOCK
      else state.blocked = set;                   // SIG_SETMASK
    }
  }
  if (old_address != 0 && !address_space_.WriteU64(old_address, old)) {
    if (out_errno != nullptr) *out_errno = EFAULT;
    return false;
  }
  return true;
}

bool GuestSignalDispatcher::HandleExternal(const std::string& name, A64Cpu& cpu,
                                           std::string* error) {
  GuestThread* current = threads_.Current();
  if (current == nullptr) {
    std::vector<GuestThread*> threads = threads_.SnapshotThreads();
    if (!threads.empty()) current = threads.front();
  }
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
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmSigDiag",
                          "sigaction sig=%d set=%d handler=0x%llx flags=0x%x",
                          signal_number, cpu.ReadX(1) != 0 ? 1 : 0,
                          (unsigned long long)(cpu.ReadX(1) != 0
                              ? [&] { uint64_t h = 0; address_space_.ReadU64(cpu.ReadX(1) + 8, &h); return h; }()
                              : old_handler),
                          cpu.ReadX(1) != 0
                              ? [&] { uint32_t f = 0; address_space_.ReadU32(cpu.ReadX(1), &f); return f; }()
                              : static_cast<uint32_t>(old_flags));
#endif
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
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmSigLog",
                          "raise sig=%d tid=%u host_tid=%u pc=0x%llx lr=0x%llx",
                          signal_number,
                          current != nullptr ? current->tid() : 0u,
                          static_cast<unsigned>(::gettid()),
                          (unsigned long long)cpu.context().pc,
                          (unsigned long long)cpu.ReadX(30));
#endif
#if defined(__ANDROID__)
      if (signal_number == kSigKill) {
        uint64_t fp = cpu.ReadX(29);
        for (int i = 0; i < 24 && fp != 0; ++i) {
          uint64_t next = 0, ret = 0;
          if (!address_space_.ReadU64(fp, &next) ||
              !address_space_.ReadU64(fp + 8, &ret)) break;
          __android_log_print(ANDROID_LOG_INFO, "NestVmSigBT",
                              "frame=%d fp=0x%llx ret=0x%llx", i,
                              (unsigned long long)fp,
                              (unsigned long long)ret);
          if (next <= fp || (next - fp) > (1u << 20)) break;
          fp = next;
        }
        const A64ThreadContext& c = cpu.context();
        __android_log_print(ANDROID_LOG_INFO, "NestVmSigCtx",
                            "sp=0x%llx x0=0x%llx x1=0x%llx x8=0x%llx "
                            "x19=0x%llx x20=0x%llx x21=0x%llx x22=0x%llx "
                            "x23=0x%llx x24=0x%llx x25=0x%llx x26=0x%llx",
                            (unsigned long long)c.sp,
                            (unsigned long long)c.x[0],
                            (unsigned long long)c.x[1],
                            (unsigned long long)c.x[8],
                            (unsigned long long)c.x[19],
                            (unsigned long long)c.x[20],
                            (unsigned long long)c.x[21],
                            (unsigned long long)c.x[22],
                            (unsigned long long)c.x[23],
                            (unsigned long long)c.x[24],
                            (unsigned long long)c.x[25],
                            (unsigned long long)c.x[26]);
        std::string stack_words;
        for (int i = 0; i < 96; ++i) {
          uint64_t w = 0;
          if (!address_space_.ReadU64(c.sp + static_cast<uint64_t>(i) * 8,
                                      &w)) break;
          char buf[32];
          std::snprintf(buf, sizeof(buf), "%02d:%llx ", i,
                        (unsigned long long)w);
          stack_words += buf;
        }
        __android_log_print(ANDROID_LOG_INFO, "NestVmSigStack", "%s",
                            stack_words.c_str());
      }
#endif
      if (signal_number <= 0 || signal_number >= 64) {
        SetErrno(current, EINVAL);
        return UINT64_MAX;
      }
      return QueueSignal(signal_number, current, cpu, error)
                 ? 0
                 : static_cast<uint64_t>(SetErrno(current, ESRCH));
    }
    if (name == "kill") {
      const int signal_number = static_cast<int>(cpu.ReadX(1));
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmSigLog",
                          "kill pid=%lld sig=%d tid=%u",
                          (long long)cpu.ReadX(0), signal_number,
                          current != nullptr ? current->tid() : 0u);
#endif
      if (signal_number == 0) return 0;
      if (signal_number < 0 || signal_number >= 64) {
        SetErrno(current, EINVAL);
        return UINT64_MAX;
      }
      return QueueProcessSignal(signal_number, current, cpu, error)
                 ? 0
                 : static_cast<uint64_t>(SetErrno(current, ESRCH));
    }
    if (name == "tgkill") {
      const uint32_t tgid = static_cast<uint32_t>(cpu.ReadX(0));
      GuestThread* target = threads_.Find(static_cast<uint32_t>(cpu.ReadX(1)));
      const int signal_number = static_cast<int>(cpu.ReadX(2));
      if (signal_number < 0 || signal_number >= 64) {
        SetErrno(current, EINVAL);
        return UINT64_MAX;
      }
      if (tgid != process_id_ || target == nullptr) {
        SetErrno(current, ESRCH);
        return UINT64_MAX;
      }
      if (signal_number == 0) return 0;
      return QueueSignal(signal_number, target, cpu, error)
                 ? 0
                 : static_cast<uint64_t>(SetErrno(current, ESRCH));
    }
    if (name == "pthread_kill") {
      GuestThread* target = threads_.FindByPthread(cpu.ReadX(0));
      const int signal_number = static_cast<int>(cpu.ReadX(1));
      if (signal_number < 0 || signal_number >= 64) {
        SetErrno(current, EINVAL);
        return UINT64_MAX;
      }
      if (target == nullptr) {
        SetErrno(current, ESRCH);
        return UINT64_MAX;
      }
      if (signal_number == 0) return 0;
      return QueueSignal(signal_number, target, cpu, error)
                 ? 0
                 : static_cast<uint64_t>(SetErrno(current, ESRCH));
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
    if (name == "alarm") {
      const uint64_t seconds = cpu.ReadX(0);
      std::chrono::microseconds old_remaining{0};
      {
        std::lock_guard<std::mutex> lock(timer_mutex_);
        if (timer_target_ != nullptr) {
          const auto remaining =
              std::chrono::duration_cast<std::chrono::microseconds>(
                  timer_deadline_ - std::chrono::steady_clock::now());
          old_remaining = std::max(remaining, std::chrono::microseconds{0});
        }
      }
      const auto value = std::chrono::seconds(seconds);
      StartTimer(current, std::chrono::duration_cast<std::chrono::microseconds>(
                              value),
                 std::chrono::microseconds{0});
      return static_cast<uint64_t>((old_remaining.count() + 999999) / 1000000);
    }
    if (name == "setitimer" || name == "getitimer") {
      const int which = static_cast<int>(cpu.ReadX(0));
      if (which != 0) return EINVAL;
      auto write_timer = [&](uint64_t address,
                             std::chrono::microseconds remaining,
                             std::chrono::microseconds interval) {
        if (address == 0) return true;
        const auto remaining_count = remaining.count();
        const auto interval_count = interval.count();
        const uint64_t remaining_us =
            remaining_count > 0 ? static_cast<uint64_t>(remaining_count) : 0;
        const uint64_t interval_us =
            interval_count > 0 ? static_cast<uint64_t>(interval_count) : 0;
        return address_space_.WriteU64(address, interval_us / 1000000) &&
               address_space_.WriteU64(address + 8,
                                       interval_us % 1000000) &&
               address_space_.WriteU64(address + 16,
                                       remaining_us / 1000000) &&
               address_space_.WriteU64(address + 24,
                                       remaining_us % 1000000);
      };
      std::chrono::microseconds old_remaining{0};
      std::chrono::microseconds old_interval{0};
      {
        std::lock_guard<std::mutex> lock(timer_mutex_);
        old_interval = timer_interval_;
        if (timer_target_ != nullptr) {
          old_remaining =
              std::max(std::chrono::duration_cast<std::chrono::microseconds>(
                           timer_deadline_ - std::chrono::steady_clock::now()),
                       std::chrono::microseconds{0});
        }
      }
      if (!write_timer(cpu.ReadX(2), old_remaining, old_interval)) {
        return EFAULT;
      }
      if (name == "getitimer") return 0;
      if (cpu.ReadX(1) == 0) return 0;
      uint64_t interval_sec = 0;
      uint64_t interval_usec = 0;
      uint64_t value_sec = 0;
      uint64_t value_usec = 0;
      if (!address_space_.ReadU64(cpu.ReadX(1), &interval_sec) ||
          !address_space_.ReadU64(cpu.ReadX(1) + 8, &interval_usec) ||
          !address_space_.ReadU64(cpu.ReadX(1) + 16, &value_sec) ||
          !address_space_.ReadU64(cpu.ReadX(1) + 24, &value_usec) ||
          interval_sec > 9000000 || value_sec > 9000000 ||
          interval_usec >= 1000000 || value_usec >= 1000000) {
        return EINVAL;
      }
      StartTimer(
          current,
          std::chrono::seconds(value_sec) + std::chrono::microseconds(value_usec),
          std::chrono::seconds(interval_sec) +
              std::chrono::microseconds(interval_usec));
      return 0;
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
      if (set == 0) {
        SetErrno(current, EINVAL);
        return UINT64_MAX;
      }
      const uint64_t result_address = cpu.ReadX(1);
      const size_t result_size = name == "sigwait" ? 4 : 32;
      if (result_address != 0 &&
          !address_space_.IsWritable(result_address, result_size)) {
        return EFAULT;
      }
      uint64_t timeout_seconds = 0;
      uint64_t timeout_nanoseconds = 0;
      const bool timed = name == "sigtimedwait" && cpu.ReadX(2) != 0;
      if (timed &&
          (!address_space_.ReadU64(cpu.ReadX(2), &timeout_seconds) ||
           !address_space_.ReadU64(cpu.ReadX(2) + 8, &timeout_nanoseconds) ||
           timeout_nanoseconds >= 1000000000)) {
        SetErrno(current, EINVAL);
        return UINT64_MAX;
      }
      std::unique_lock<std::mutex> lock(mutex_);
      ThreadState& state = StateFor(current);
      if (timed) {
        const auto timeout =
            std::chrono::seconds(timeout_seconds) +
            std::chrono::nanoseconds(timeout_nanoseconds);
        pending_cv_.wait_for(lock, timeout, [&] {
          return (state.pending & set) != 0;
        });
      } else {
        pending_cv_.wait(lock, [&] { return (state.pending & set) != 0; });
      }
      const int pending = std::countr_zero(state.pending & set);
      if (pending == 64) {
        lock.unlock();
        if (name != "sigtimedwait") {
          SetErrno(current, EINTR);
          return UINT64_MAX;
        }
        SetErrno(current, EAGAIN);
        return UINT64_MAX;
      }
      const int signal_number = pending + 1;
      ClearPending(state, signal_number);
      lock.unlock();
      if (name == "sigwait") {
        return result_address != 0 &&
                       address_space_.WriteU32(result_address, signal_number)
                   ? 0
                   : EFAULT;
      }
      if (result_address != 0) {
        address_space_.WriteU32(result_address, signal_number);
        address_space_.WriteU32(result_address + 4, 0);
        address_space_.WriteU32(result_address + 8, 0);
        address_space_.WriteU32(result_address + 16,
                                process_id_);
      }
      return signal_number;
    }
    if (name == "sigsuspend") {
      uint64_t replacement = 0;
      if (!ReadSet(cpu.ReadX(0), &replacement)) return EFAULT;
      replacement &=
          ~(SignalBit(kSigKill) | SignalBit(kSigStop));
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
    if (name == "pause") {
      int pending = 0;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        ThreadState& state = StateFor(current);
        while ((state.pending & ~state.blocked) == 0) {
          if (current != nullptr && current->should_cancel_at_point()) {
            return static_cast<uint64_t>(SetErrno(current, EINTR));
          }
          pending_cv_.wait_for(lock, std::chrono::milliseconds(10));
        }
        pending = std::countr_zero(state.pending & ~state.blocked);
      }
      if (pending != 64) Deliver(pending + 1, current, cpu, error);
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

}  // namespace nestvm::nativevm
