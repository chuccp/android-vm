#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_crypto.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <ctime>
#include <limits>
#include <mutex>
#include <thread>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#include <ucontext.h>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#endif
#if defined(__aarch64__) && defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__aarch64__) && defined(__linux__)
#include <sys/auxv.h>
#endif

#include "nativevm/guest_native_types.h"


namespace dexvm::nativevm {
using namespace a64_internal;
namespace {


#if defined(__aarch64__)
constexpr size_t kNativeBlockLimit = kA64JitNativeBlockLimit;
struct JitFaultScope {
  sigjmp_buf jump = {};
  JitFaultScope* previous = nullptr;
  A64Cpu* cpu = nullptr;
  uintptr_t code_begin = 0;
  uintptr_t code_end = 0;
  const NativeInstructionLocation* instructions = nullptr;
  size_t instruction_count = 0;
  uint64_t block_pc = 0;
  volatile sig_atomic_t faulted = 0;
  volatile sig_atomic_t signal_number = 0;
  volatile uint64_t fault_address = 0;
  volatile uint64_t guest_pc = 0;
  volatile A64FaultKind fault_kind = A64FaultKind::kNone;
  uintptr_t host_frame = 0;
  uint64_t guest_sp_entry = 0;
};

thread_local JitFaultScope* current_jit_fault_scope = nullptr;

// 信号处理器里不能用 __android_log_print（非异步信号安全：可能去拿已被故障线程
// 持有的锁/堆）。诊断轨迹直接 write(2) 落文件——处理器到底有没有跑过，只以这份
// 轨迹为准。
int g_jit_fault_trace_fd = -1;

void TraceJitFaultText(const char* text) {
  if (g_jit_fault_trace_fd < 0) return;
  size_t length = 0;
  while (text[length] != '\0') ++length;
  const ssize_t ignored = ::write(g_jit_fault_trace_fd, text, length);
  (void)ignored;
}

void TraceJitFaultSignal(const char* prefix, int signal_number, uint64_t value) {
  if (g_jit_fault_trace_fd < 0) return;
  char buffer[192];
  size_t at = 0;
  auto put = [&](const char* text) {
    while (*text != '\0' && at + 1 < sizeof(buffer)) buffer[at++] = *text++;
  };
  auto put_hex = [&](uint64_t number) {
    put("0x");
    char digits[16];
    int count = 0;
    do {
      digits[count++] = "0123456789abcdef"[number & 0xF];
      number >>= 4;
    } while (number != 0 && count < 16);
    while (count > 0 && at + 1 < sizeof(buffer)) buffer[at++] = digits[--count];
  };
  put(prefix);
  put(" sig=");
  put_hex(static_cast<uint64_t>(signal_number));
  put(" v=");
  put_hex(value);
  if (at + 1 < sizeof(buffer)) buffer[at++] = '\n';
  const ssize_t ignored = ::write(g_jit_fault_trace_fd, buffer, at);
  (void)ignored;
}

constexpr std::array<int, 4> kHostJitFaultSignals = {
    SIGSEGV, SIGBUS, SIGILL, SIGFPE};
std::array<struct sigaction, kHostJitFaultSignals.size()>
    previous_jit_fault_actions{};

#if defined(__ANDROID__)
constexpr uint32_t kA64SignalFpsimdMagic = 0x46508001u;
struct A64SignalContextRecord {
  uint32_t magic;
  uint32_t size;
};

struct A64SignalFpsimdContext {
  A64SignalContextRecord header;
  uint32_t fpsr;
  uint32_t fpcr;
};
#endif

uint64_t JitHostPc(const ucontext_t* context) {
#if defined(__APPLE__)
  return context->uc_mcontext->__ss.__pc;
#elif defined(__ANDROID__)
  return context->uc_mcontext.pc;
#else
  (void)context;
  return 0;
#endif
}

void CaptureJitFaultContext(JitFaultScope* scope, const ucontext_t* context) {
  A64ThreadContext& guest = scope->cpu->context();
#if defined(__APPLE__)
  const auto& state = context->uc_mcontext->__ss;
  for (int index = 0; index <= 17; ++index) {
    guest.x[index] = state.__x[index];
  }
  // x18 is the JIT frame pointer while executing native code; guest x18 is
  // never modified by compiled blocks, so keep its saved context value.
  for (int index = 19; index <= 28; ++index) {
    guest.x[index] = state.__x[index];
  }
  guest.x[29] = state.__fp;
  guest.x[30] = state.__lr;
  guest.sp = state.__sp;
  guest.nzcv = (state.__cpsr >> 28) & 0xFu;
  const auto& neon = context->uc_mcontext->__ns;
  guest.fpcr = neon.__fpcr;
  guest.fpsr = neon.__fpsr;
  for (int index = 0; index < 32; ++index) {
    std::memcpy(guest.vector[index], &neon.__v[index],
                sizeof(guest.vector[index]));
  }
#elif defined(__ANDROID__)
  const auto& state = context->uc_mcontext;
  for (int index = 0; index <= 17; ++index) {
    guest.x[index] = state.regs[index];
  }
  for (int index = 19; index <= 28; ++index) {
    guest.x[index] = state.regs[index];
  }
  guest.x[29] = state.regs[29];
  guest.x[30] = state.regs[30];
  guest.sp = state.sp;
  guest.nzcv = (state.pstate >> 28) & 0xFu;
  const uint8_t* record = state.__reserved;
  const uint8_t* const records_end =
      record + sizeof(state.__reserved);
  while (record + sizeof(A64SignalContextRecord) <= records_end) {
    A64SignalContextRecord header{};
    std::memcpy(&header, record, sizeof(header));
    if (header.size < sizeof(header) ||
        header.size > static_cast<size_t>(records_end - record)) {
      break;
    }
    if (header.magic == kA64SignalFpsimdMagic) {
      A64SignalFpsimdContext fpsimd{};
      std::memcpy(&fpsimd, record, sizeof(fpsimd));
      guest.fpsr = fpsimd.fpsr;
      guest.fpcr = fpsimd.fpcr;
      std::memcpy(guest.vector, record + sizeof(fpsimd),
                  sizeof(guest.vector));
      break;
    }
    const size_t aligned_size = (header.size + 15u) & ~size_t{15u};
    if (aligned_size == 0) break;
    record += aligned_size;
  }
#else
  (void)context;
  (void)guest;
#endif
}

uint64_t ResolveJitGuestPcFrom(const NativeInstructionLocation* instructions,
                               size_t instruction_count, uint64_t code_begin,
                               uint64_t code_end, uint64_t block_pc,
                               uint64_t host_pc, uint32_t* guest_instruction) {
  if (host_pc < code_begin || host_pc >= code_end) {
    if (guest_instruction != nullptr) *guest_instruction = 0;
    return block_pc;
  }
  const uint64_t offset = host_pc - code_begin;
  uint64_t guest_pc = block_pc;
  uint32_t instruction = 0;
  for (size_t index = 0; index < instruction_count; ++index) {
    const NativeInstructionLocation& location = instructions[index];
    if (location.code_offset > offset) break;
    guest_pc = location.guest_pc;
    instruction = location.instruction;
  }
  if (guest_instruction != nullptr) *guest_instruction = instruction;
  return guest_pc;
}

uint64_t ResolveJitGuestPc(const JitFaultScope& scope, uint64_t host_pc,
                           uint32_t* guest_instruction) {
  return ResolveJitGuestPcFrom(
      scope.instructions, scope.instruction_count, scope.code_begin,
      scope.code_end, scope.block_pc, host_pc, guest_instruction);
}

A64FaultKind JitFaultKindForSignal(int signal_number, uint32_t instruction) {
  switch (signal_number) {
  case SIGBUS:
    return A64FaultKind::kAlignment;
  case SIGILL:
    if ((instruction & 0x5F000000u) == 0x1E000000u) {
      return A64FaultKind::kFpe;
    }
    return A64FaultKind::kIll;
  case SIGFPE:
    return A64FaultKind::kFpe;
  case SIGSEGV:
  default:
    return A64FaultKind::kSegv;
  }
}

void ForwardUnhandledJitFault(int signal_number, siginfo_t* info,
                              void* raw_context) {
  TraceJitFaultSignal("ForwardUnhandledJitFault", signal_number, 0);
  if (signal_number == SIGILL) {
    __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                        "sig=ILL unhandled forwarding");
  }
  for (size_t index = 0; index < kHostJitFaultSignals.size(); ++index) {
    if (kHostJitFaultSignals[index] != signal_number) continue;
    const struct sigaction& previous = previous_jit_fault_actions[index];
    if ((previous.sa_flags & SA_SIGINFO) != 0 &&
        previous.sa_sigaction != nullptr) {
      previous.sa_sigaction(signal_number, info, raw_context);
      return;
    }
    if (previous.sa_handler == SIG_IGN) return;
    if (previous.sa_handler != SIG_DFL && previous.sa_handler != nullptr) {
      previous.sa_handler(signal_number);
      return;
    }
    break;
  }
  struct sigaction fallback = {};
  fallback.sa_handler = SIG_DFL;
  sigemptyset(&fallback.sa_mask);
  sigaction(signal_number, &fallback, nullptr);
  raise(signal_number);
}

// 故障落在本块生成的代码里：填好 scope 后 siglongjmp 回 RunNativeBlock（不返回）。
// 返回 false = 故障不在本块代码范围内，调用方自行转发。
bool TryRecoverJitFault(int signal_number, siginfo_t* info, void* raw_context,
                        JitFaultScope* scope) {
  auto* context = static_cast<ucontext_t*>(raw_context);
  const uint64_t host_pc = JitHostPc(context);
  const A64JitBlockMeta* active_meta =
      scope->cpu != nullptr ? scope->cpu->context().active_jit_meta : nullptr;
  const uintptr_t code_begin =
      active_meta != nullptr ? active_meta->code_begin : scope->code_begin;
  const uintptr_t code_end =
      active_meta != nullptr ? active_meta->code_end : scope->code_end;
  if (host_pc < code_begin || host_pc >= code_end) {
    uint64_t host_sp = 0, host_x18 = 0, host_x29 = 0, host_lr = 0;
#if defined(__aarch64__)
    host_sp = static_cast<uint64_t>(context->uc_mcontext.sp);
    host_x18 = static_cast<uint64_t>(context->uc_mcontext.regs[18]);
    host_x29 = static_cast<uint64_t>(context->uc_mcontext.regs[29]);
    host_lr = static_cast<uint64_t>(context->uc_mcontext.regs[30]);
#endif
    __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                        "forward-range sig=%d pc=0x%llx begin=0x%llx end=0x%llx scope=%p frame=0x%llx guest_sp_entry=0x%llx sp=0x%llx x18=0x%llx x29=0x%llx lr=0x%llx meta=%p",
                        signal_number, (unsigned long long)host_pc,
                        (unsigned long long)code_begin, (unsigned long long)code_end,
                        (void*)scope, (unsigned long long)scope->host_frame,
                        (unsigned long long)scope->guest_sp_entry,
                        (unsigned long long)host_sp, (unsigned long long)host_x18,
                        (unsigned long long)host_x29, (unsigned long long)host_lr,
                        (void*)active_meta);
    return false;
  }
  scope->faulted = 1;
  scope->signal_number = signal_number;
  uint32_t guest_instruction = 0;
  if (active_meta != nullptr) {
    scope->guest_pc = ResolveJitGuestPcFrom(
        active_meta->instructions, active_meta->instruction_count,
        active_meta->code_begin, active_meta->code_end, active_meta->block_pc,
        host_pc, &guest_instruction);
  } else {
    scope->guest_pc = ResolveJitGuestPc(*scope, host_pc, &guest_instruction);
  }
  __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                      "sig=%d guest_pc=0x%llx insn=0x%08x host_pc=0x%llx",
                      signal_number, (unsigned long long)scope->guest_pc,
                      guest_instruction, (unsigned long long)host_pc);
  scope->fault_kind = JitFaultKindForSignal(signal_number, guest_instruction);
  scope->fault_address = info == nullptr
                             ? 0
                             : reinterpret_cast<uintptr_t>(info->si_addr);
  if (scope->fault_kind == A64FaultKind::kFpe ||
      scope->fault_kind == A64FaultKind::kIll ||
      scope->fault_kind == A64FaultKind::kTrap) {
    scope->fault_address = scope->guest_pc;
  }
  CaptureJitFaultContext(scope, context);
  // sigsetjmp 以 savemask=0 使用（每块执行省一次 sigprocmask 系统调用），
  // 同步信号进入 handler 时内核会临时屏蔽该信号；longjmp 绕过 handler 返回，
  // 因此故障路径显式解除屏蔽，保证后续再次 fault 仍能进入本 handler。
  sigset_t unblock;
  sigemptyset(&unblock);
  sigaddset(&unblock, signal_number);
  sigprocmask(SIG_UNBLOCK, &unblock, nullptr);
  siglongjmp(scope->jump, 1);
}

void HandleJitFault(int signal_number, siginfo_t* info, void* raw_context) {
  JitFaultScope* scope = current_jit_fault_scope;
  {
    sigset_t current_mask;
    sigemptyset(&current_mask);
    sigprocmask(SIG_SETMASK, nullptr, &current_mask);
    uint64_t mask_bits = 0;
    for (int number = 1; number < 64; ++number) {
      if (sigismember(&current_mask, number)) {
        mask_bits |= (uint64_t{1} << (number - 1));
      }
    }
    TraceJitFaultSignal("HandleJitFault mask", signal_number, mask_bits);
    TraceJitFaultSignal("HandleJitFault scope", signal_number,
                        reinterpret_cast<uint64_t>(scope));
  }
  __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                      "enter sig=%d scope=%p addr=%p", signal_number,
                      (void*)scope,
                      info != nullptr ? info->si_addr : nullptr);
  if (signal_number == SIGILL) {
    auto* c = static_cast<ucontext_t*>(raw_context);
    __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                        "sig=ILL scope=%p host_pc=0x%llx", (void*)scope,
                        (unsigned long long)JitHostPc(c));
  }
  if (scope == nullptr || scope->faulted != 0) {
    __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                        "forward-early sig=%d scope=%p", signal_number, (void*)scope);
    ForwardUnhandledJitFault(signal_number, info, raw_context);
    return;
  }
  if (!TryRecoverJitFault(signal_number, info, raw_context, scope)) {
    ForwardUnhandledJitFault(signal_number, info, raw_context);
  }
}

// Android 的 libsigchain 会把特殊信号（SIGSEGV/SIGBUS/SIGILL/SIGFPE）的处理器收进
// 自己的链并保持自身 handler 在最前：sigaction 返回 0，但真正收到信号的仍是
// sigchain，nativevm 的处理器永远不跑，guest 原生故障于是升级成宿主进程崩溃。
// AddSpecialSignalHandlerFn 才是 Android 认可的注册方式（返回 true = 已处理）。
using SigChainedHandlerFn = bool (*)(int, siginfo_t*, void*);
// AOSP art/sigchainlib 的真实 ABI：AddSpecialSignalHandlerFn(int, SigchainAction*)。
// 之前直接把函数指针当第二参传入，sigchain 会把函数机器码当结构体读，
// 故障派发时跳到垃圾地址（表现：无任何处理器日志的 SIGSEGV 直接带走进程）。
struct SigchainActionAbi {
  SigChainedHandlerFn sc_sigaction;
  sigset_t sc_mask;
  unsigned long sc_flags;
};

bool JitSigchainHandler(int signal_number, siginfo_t* info, void* raw_context) {
  // 入口无条件落轨迹：这条路径返回 false 时本来不留任何痕迹，「sigchain 到底有没有
  // 把信号派发给我们」就永远判不出来——上一轮 SIGBUS 无 tombstone 就是这么盲的。
  TraceJitFaultSignal("JitSigchainHandler scope", signal_number,
                      reinterpret_cast<uint64_t>(current_jit_fault_scope));
  JitFaultScope* scope = current_jit_fault_scope;
  if (scope == nullptr || scope->faulted != 0) return false;
  // 成功路径 siglongjmp 不返回；返回 false = 故障不在本块代码里，交给链上其它处理器。
  return TryRecoverJitFault(signal_number, info, raw_context, scope);
}

// 漂移探针：处理器是进程级的，安装后可能被别处（诊断护栏的构造/析构交错）换掉。
// 每 65536 个块回读一次实际处理器，发现不是 ours 就落轨迹——否则只能看到「信号以
// 默认动作结束、没有任何处理器跑过」。
void NoteJitHandlerDrift() {
  static thread_local uint32_t counter = 0;
  if ((++counter & 0xFFFFu) != 0) return;
  for (size_t index = 0; index < kHostJitFaultSignals.size(); ++index) {
    const int signal_number = kHostJitFaultSignals[index];
    struct sigaction current = {};
    if (sigaction(signal_number, nullptr, &current) != 0) continue;
    if (current.sa_sigaction == HandleJitFault) continue;
    TraceJitFaultSignal("handler-drift", signal_number,
                        reinterpret_cast<uint64_t>(current.sa_sigaction));
    // 自愈：JIT 故障处理器是 VM 的安全底线，被别处（诊断护栏的构造/析构交错）抹掉
    // 就把 guest 原生故障升级成宿主进程崩溃。不覆盖 previous_jit_fault_actions，
    // 保留最初那条转发链。
    struct sigaction action = {};
    action.sa_sigaction = HandleJitFault;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    sigaction(signal_number, &action, nullptr);
  }
}

// 每个执行 JIT 的宿主线程都要有备用信号栈，配合处理器的 SA_ONSTACK 使用。
void EnsureThreadSignalStack() {
  static thread_local bool installed = false;
  if (installed) return;
  static thread_local char altstack[64 * 1024];
  stack_t ss{};
  ss.ss_sp = altstack;
  ss.ss_size = sizeof(altstack);
  ss.ss_flags = 0;
  sigaltstack(&ss, nullptr);
  installed = true;
}

// 看门狗：处理器被屏蔽时内核会直接按默认动作结束进程（无 tombstone、无
// "Fatal signal"、处理器一行轨迹都没有），事后完全看不出是谁。周期性扫
// /proc/self/task/*/status 的 SigBlk，把屏蔽了崩溃信号的线程写进轨迹文件，
// 同时回读四个信号的实际处理器——把「信号为什么没进处理器」变成可观测事实。
void StartCrashSignalWatchdog() {
  std::thread([] {
    const unsigned long long crash_bits =
        (1ull << (SIGSEGV - 1)) | (1ull << (SIGBUS - 1)) |
        (1ull << (SIGILL - 1)) | (1ull << (SIGFPE - 1));
    int dump_tick = 0;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      if (++dump_tick >= 10) {
        dump_tick = 0;
        char summary[1200];
        int at = 0;
        summary[at] = '\0';
        DIR* sdir = ::opendir("/proc/self/task");
        if (sdir != nullptr) {
          struct dirent* se = nullptr;
          while ((se = ::readdir(sdir)) != nullptr) {
            if (se->d_name[0] < '0' || se->d_name[0] > '9') continue;
            char sp[96];
            std::snprintf(sp, sizeof(sp), "/proc/self/task/%s/status", se->d_name);
            const int sfd = ::open(sp, O_RDONLY | O_CLOEXEC);
            if (sfd < 0) continue;
            char sb[4096];
            const ssize_t sn = ::read(sfd, sb, sizeof(sb) - 1);
            ::close(sfd);
            if (sn <= 0) continue;
            sb[sn] = '\0';
            const char* sat = std::strstr(sb, "\nSigBlk:\t");
            if (sat == nullptr) continue;
            sat += 9;
            const unsigned long long smask = std::strtoull(sat, nullptr, 16);
            if ((smask & crash_bits) == 0) continue;
            const char* scomm = std::strstr(sb, "Name:\t");
            char sname[20] = "?";
            if (scomm != nullptr) {
              scomm += 6;
              size_t k = 0;
              while (k + 1 < sizeof(sname) && scomm[k] != '\0' && scomm[k] != '\n') {
                sname[k] = scomm[k];
                ++k;
              }
              sname[k] = '\0';
            }
            at += std::snprintf(summary + at, sizeof(summary) - at, "%s:%s:0x%llx ",
                                se->d_name, sname, smask);
            if (at > static_cast<int>(sizeof(summary)) - 120) break;
          }
          ::closedir(sdir);
        }
        __android_log_print(ANDROID_LOG_INFO, "DexVmSigMask", "blocked=[%s]", summary);
      }
      DIR* dir = ::opendir("/proc/self/task");
      if (dir == nullptr) continue;
      struct dirent* entry = nullptr;
      while ((entry = ::readdir(dir)) != nullptr) {
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9') continue;
        char path[96];
        std::snprintf(path, sizeof(path), "/proc/self/task/%s/status",
                      entry->d_name);
        const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        char buf[4096];
        const ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
        ::close(fd);
        if (n <= 0) continue;
        buf[n] = '\0';
        const char* at = std::strstr(buf, "\nSigBlk:\t");
        if (at == nullptr) continue;
        at += 9;
        const unsigned long long mask = std::strtoull(at, nullptr, 16);
        if ((mask & crash_bits) == 0) continue;
        // Name: 是 status 的第一行，前面没有换行可锚。
        const char* comm = std::strstr(buf, "Name:\t");
        char name[32] = "?";
        if (comm != nullptr) {
          comm += 6;
          size_t n = 0;
          while (n + 1 < sizeof(name) && comm[n] != '\0' && comm[n] != '\n') {
            name[n] = comm[n];
            ++n;
          }
          name[n] = '\0';
        }
        char line[200];
        const int len = std::snprintf(
            line, sizeof(line), "mask-blocked tid=%s name=%s blk=0x%llx\n",
            entry->d_name, name, mask);
        if (len > 0) {
          const ssize_t ignored = ::write(g_jit_fault_trace_fd, line,
                                          static_cast<size_t>(len));
          (void)ignored;
        }
      }
      ::closedir(dir);
      for (size_t index = 0; index < kHostJitFaultSignals.size(); ++index) {
        struct sigaction current = {};
        if (sigaction(kHostJitFaultSignals[index], nullptr, &current) != 0) continue;
        if (current.sa_sigaction == HandleJitFault) continue;
        TraceJitFaultSignal("watchdog-drift", kHostJitFaultSignals[index],
                            reinterpret_cast<uint64_t>(current.sa_sigaction));
      }
    }
  }).detach();
}

void EnsureJitFaultHandlers() {
  // 每个 JIT block 都会经过这里：一次原子读快路径避免 call_once 的函数调用
  // 与同步开销；首次安装仍用 call_once 保证多线程只注册一次。
  static std::atomic<bool> installed{false};
  if (installed.load(std::memory_order_acquire)) return;
  static std::once_flag once;
  std::call_once(once, [] {
    g_jit_fault_trace_fd = ::open(
        "/data/user/0/com.dexvm.host/files/jit-fault.log",
        O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    TraceJitFaultText("== install begin ==\n");
    struct sigaction action = {};
    action.sa_sigaction = HandleJitFault;
    // SA_ONSTACK 不能省：宿主栈被 guest 递归/大帧打满时，没有备用栈的处理器会在
    // 已溢出的栈上二次故障，直接以默认动作结束进程（连 "Fatal signal" 和 tombstone
    // 都不会有）。被顶掉的原处理器本来就带 SA_ONSTACK。
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    auto add_special = reinterpret_cast<void (*)(int, SigchainActionAbi*)>(
        dlsym(RTLD_DEFAULT, "AddSpecialSignalHandlerFn"));
    if (add_special == nullptr) {
      void* chain = dlopen("libsigchain.so", RTLD_NOW | RTLD_NOLOAD);
      if (chain != nullptr) {
        add_special = reinterpret_cast<void (*)(int, SigchainActionAbi*)>(
            dlsym(chain, "AddSpecialSignalHandlerFn"));
      }
    }
    __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                        "sigchain AddSpecialSignalHandlerFn=%p",
                        reinterpret_cast<void*>(add_special));
    for (size_t index = 0; index < kHostJitFaultSignals.size(); ++index) {
      const int signal_number = kHostJitFaultSignals[index];
      const int rc = sigaction(signal_number, &action,
                               &previous_jit_fault_actions[index]);
      struct sigaction verify = {};
      sigaction(signal_number, nullptr, &verify);
      __android_log_print(
          ANDROID_LOG_INFO, "DexVmJitFault",
          "install sig=%d rc=%d prev=%p verify=%p ours=%d",
          signal_number, rc,
          reinterpret_cast<void*>(previous_jit_fault_actions[index].sa_sigaction),
          reinterpret_cast<void*>(verify.sa_sigaction),
          verify.sa_sigaction == HandleJitFault ? 1 : 0);
      if (add_special != nullptr) {
        SigchainActionAbi sa = {};
        sa.sc_sigaction = JitSigchainHandler;
        sigemptyset(&sa.sc_mask);
        sa.sc_flags = 0;
        add_special(signal_number, &sa);
        __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                            "sigchain add sig=%d handler=%p", signal_number,
                            reinterpret_cast<void*>(JitSigchainHandler));
      }
    }
    StartCrashSignalWatchdog();
    installed.store(true, std::memory_order_release);
  });
}

constexpr int kThreadSpOffset =
    static_cast<int>(offsetof(A64ThreadContext, sp));
constexpr int kThreadPcOffset =
    static_cast<int>(offsetof(A64ThreadContext, pc));
constexpr int kThreadNzcvOffset =
    static_cast<int>(offsetof(A64ThreadContext, nzcv));
constexpr int kThreadFpcrOffset =
    static_cast<int>(offsetof(A64ThreadContext, fpcr));
constexpr int kThreadFpsrOffset =
    static_cast<int>(offsetof(A64ThreadContext, fpsr));
constexpr int kThreadDaifOffset =
    static_cast<int>(offsetof(A64ThreadContext, daif));
constexpr int kThreadTpidrOffset =
    static_cast<int>(offsetof(A64ThreadContext, tpidr_el0));
constexpr int kThreadTpidrroOffset =
    static_cast<int>(offsetof(A64ThreadContext, tpidrro_el0));
constexpr int kThreadVectorOffset =
    static_cast<int>(offsetof(A64ThreadContext, vector));
constexpr int kThreadActiveMetaOffset =
    static_cast<int>(offsetof(A64ThreadContext, active_jit_meta));

constexpr uint32_t EncodeStpX(int rt, int rt2, int rn, int32_t offset) {
  return 0xA9000000u | ((static_cast<uint32_t>(offset / 8) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdpX(int rt, int rt2, int rn, int32_t offset) {
  return 0xA9400000u | ((static_cast<uint32_t>(offset / 8) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStpQ(int rt, int rt2, int rn, int32_t offset) {
  return 0xAD000000u | ((static_cast<uint32_t>(offset / 16) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdpQ(int rt, int rt2, int rn, int32_t offset) {
  return 0xAD400000u | ((static_cast<uint32_t>(offset / 16) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStrX(int rt, int rn, int32_t offset) {
  return 0xF9000000u |
         ((static_cast<uint32_t>(offset / 8) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdrX(int rt, int rn, int32_t offset) {
  return 0xF9400000u |
         ((static_cast<uint32_t>(offset / 8) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStrW(int rt, int rn, int32_t offset) {
  return 0xB9000000u |
         ((static_cast<uint32_t>(offset / 4) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdrW(int rt, int rn, int32_t offset) {
  return 0xB9400000u |
         ((static_cast<uint32_t>(offset / 4) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStrQ(int rt, int rn, int32_t offset) {
  return 0x3D800000u |
         ((static_cast<uint32_t>(offset / 16) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdrQ(int rt, int rn, int32_t offset) {
  return 0x3DC00000u |
         ((static_cast<uint32_t>(offset / 16) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeMovX(int rd, int rm) {
  return 0xAA0003E0u | (static_cast<uint32_t>(rm) << 16) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeMsrX(int system_register, int rt) {
  return 0xD5100000u | (static_cast<uint32_t>(system_register) << 5) |
         static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeMrsX(int system_register, int rt) {
  return 0xD5300000u | (static_cast<uint32_t>(system_register) << 5) |
         static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeMovzX(int rd, uint16_t immediate, int shift) {
  return 0xD2800000u |
         (static_cast<uint32_t>(shift / 16) << 21) |
         (static_cast<uint32_t>(immediate) << 5) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeMovkX(int rd, uint16_t immediate, int shift) {
  return 0xF2800000u |
         (static_cast<uint32_t>(shift / 16) << 21) |
         (static_cast<uint32_t>(immediate) << 5) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeLslW(int rd, int rn, unsigned shift) {
  return 0x53000000u | (((32u - shift) & 0x1Fu) << 16) |
         (((31u - shift) & 0x1Fu) << 10) | (static_cast<uint32_t>(rn) << 5) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeLsrW(int rd, int rn, unsigned shift) {
  return 0x53000000u | ((shift & 0x1Fu) << 16) | (31u << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeLsrX(int rd, int rn, unsigned shift) {
  return 0xD3400000u | ((shift & 0x3Fu) << 16) | (63u << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeLslX(int rd, int rn, unsigned shift) {
  return 0xD3400000u | (((64u - shift) & 0x3Fu) << 16) |
         (((63u - shift) & 0x3Fu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeEorX(int rd, int rn, int rm) {
  return 0xCA000000u | (static_cast<uint32_t>(rm) << 16) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeAddXShifted(int rd, int rn, int rm, unsigned shift) {
  return 0x8B000000u | (static_cast<uint32_t>(rm) << 16) |
         ((shift & 0x3Fu) << 10) | (static_cast<uint32_t>(rn) << 5) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeSubXImm(int rd, int rn, uint32_t immediate) {
  return 0xD1000000u | ((immediate & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeBCond(unsigned condition, int32_t offset) {
  return 0x54000000u |
         ((static_cast<uint32_t>(offset / 4) & 0x7FFFFu) << 5) |
         (condition & 0xFu);
}

constexpr uint32_t EncodeB(int32_t offset) {
  return 0x14000000u | (static_cast<uint32_t>(offset / 4) & 0x03FFFFFFu);
}

constexpr uint32_t EncodeCbz(int rt, int32_t offset, bool width64,
                             bool not_zero) {
  return (width64 ? 0xB4000000u : 0x34000000u) |
         (not_zero ? 0x01000000u : 0u) |
         ((static_cast<uint32_t>(offset / 4) & 0x7FFFFu) << 5) |
         static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeTbz(int rt, unsigned bit, int32_t offset,
                             bool not_zero) {
  return 0x36000000u | (not_zero ? 0x01000000u : 0u) |
         ((bit >> 5) << 31) | ((bit & 0x1Fu) << 19) |
         ((static_cast<uint32_t>(offset / 4) & 0x3FFFu) << 5) |
         static_cast<uint32_t>(rt);
}
#endif

bool IsNativeIntegerVectorInstruction(uint32_t instruction) {
  const uint32_t three_same = instruction & 0xBF20FC00u;
  if (three_same == 0x0E208400u || three_same == 0x2E208400u ||
      three_same == 0x0E209C00u || three_same == 0x0E206400u ||
      three_same == 0x0E206C00u || three_same == 0x2E206400u ||
      three_same == 0x2E206C00u || three_same == 0x0E20BC00u ||
      three_same == 0x0E204400u || three_same == 0x2E204400u ||
      three_same == 0x0E200C00u || three_same == 0x2E200C00u ||
      three_same == 0x0E202C00u || three_same == 0x2E202C00u ||
      three_same == 0x0E209400u || three_same == 0x2E209400u ||
      three_same == 0x2E209C00u || three_same == 0x0E207C00u ||
      three_same == 0x2E207C00u || three_same == 0x0E207400u ||
      three_same == 0x2E207400u) {
    return true;
  }
  const uint32_t comparison = instruction & 0xBF20FC00u;
  if (comparison == 0x2E208C00u || comparison == 0x0E208C00u ||
      comparison == 0x0E203C00u || comparison == 0x0E203400u ||
      comparison == 0x2E203400u || comparison == 0x2E203C00u ||
      comparison == 0x0E20A800u || comparison == 0x2E209800u ||
      comparison == 0x0E209800u || comparison == 0x0E208800u ||
      comparison == 0x2E208800u) {
    return true;
  }
  const uint32_t unary = instruction & 0xBF3FFC00u;
  if (unary == 0x0E20B800u || unary == 0x2E20B800u ||
      unary == 0x0E200800u || unary == 0x2E200800u ||
      unary == 0x0E201800u || unary == 0x2E204800u ||
      (instruction & 0xBFFFFC00u) == 0x2E605800u ||
      unary == 0x2E205800u) {
    return true;
  }
  const uint32_t saturating_narrow = instruction & 0xBF3FFC00u;
  if (saturating_narrow == 0x0E214800u ||
      saturating_narrow == 0x2E214800u) {
    return true;
  }
  const uint32_t multiply_high = instruction & 0xBF20FC00u;
  if (multiply_high == 0x0E20B400u || multiply_high == 0x2E20B400u) {
    return true;
  }
  const uint32_t shift_narrow = instruction & 0xAF00FC00u;
  if (shift_narrow == 0x0F009400u || shift_narrow == 0x0F009C00u ||
      shift_narrow == 0x2F009400u || shift_narrow == 0x2F009C00u ||
      shift_narrow == 0x2F008400u || shift_narrow == 0x2F008C00u) {
    return true;
  }
  const uint32_t reduction = instruction & 0xBF3FFC00u;
  if (reduction == 0x0E30A800u || reduction == 0x0E31A800u ||
      reduction == 0x2E30A800u || reduction == 0x2E31A800u ||
      reduction == 0x0E31B800u || reduction == 0x0E303800u ||
      reduction == 0x2E303800u) {
    return true;
  }
  const uint32_t long_operation = instruction & 0xBF20FC00u;
  if (long_operation == 0x0E200000u || long_operation == 0x2E200000u ||
      long_operation == 0x0E201000u || long_operation == 0x2E201000u) {
    return true;
  }
  const uint32_t long_multiply = instruction & 0xFF20FC00u;
  if (long_multiply == 0x0E20C000u || long_multiply == 0x4E20C000u ||
      long_multiply == 0x2E20C000u || long_multiply == 0x6E20C000u ||
      long_multiply == 0x0E208000u || long_multiply == 0x4E208000u ||
      long_multiply == 0x2E208000u || long_multiply == 0x6E208000u ||
      long_multiply == 0x0E20D000u || long_multiply == 0x4E20D000u) {
    return true;
  }
  const uint32_t logical = instruction & 0xBFE0FC00u;
  if (logical == 0x0E201C00u || logical == 0x0EA01C00u ||
      logical == 0x0E601C00u || logical == 0x2E201C00u ||
      logical == 0x2EA01C00u || logical == 0x2E601C00u) {
    return true;
  }
  const uint32_t immediate_shift = instruction & 0xBF80FC00u;
  if (immediate_shift == 0x0F005400u ||
      immediate_shift == 0x0F003C00u ||
      immediate_shift == 0x2F003C00u ||
      immediate_shift == 0x0F001400u ||
      immediate_shift == 0x2F001400u ||
      immediate_shift == 0x2F004400u ||
      immediate_shift == 0x2F005400u) {
    return true;
  }
  if ((instruction & 0xBFFFFC00u) == 0x0E205800u ||
      (instruction & 0xBFFFFC00u) == 0x2E303800u ||
      (instruction & 0xBFFFFC00u) == 0x0E020000u ||
      (instruction & 0xBFE0FC00u) == 0x0E000C00u ||
      (instruction & 0xBFE0FC00u) == 0x0E000400u ||
      (instruction & 0x9F800400u) == 0x0F000400u ||
      (instruction & 0xBFF8FC00u) == 0x2E004000u) {
    return true;
  }
  const uint32_t move_lane = instruction & 0x3FE0FC00u;
  if (move_lane == 0x0E003C00u || move_lane == 0x0E002C00u) {
    return true;
  }
  const uint32_t tbl = instruction & 0xBFE09C00u;
  if (tbl == 0x0E000000u || tbl == 0x0E001000u) return true;
  const uint32_t permute = instruction & 0xBF20FC00u;
  return permute == 0x0E001800u || permute == 0x0E003800u ||
         permute == 0x0E002800u || permute == 0x0E202800u;
}

bool IsNativeScalarFpToIntegerInstruction(uint32_t instruction) {
  if ((instruction & 0x5F200000u) != 0x1E200000u) return false;
  const uint32_t conversion = instruction & 0x7F3E7C00u;
  return conversion == 0x1E200000u || conversion == 0x1E240000u ||
         conversion == 0x1E280000u || conversion == 0x1E300000u ||
         conversion == 0x1E380000u;
}

bool IsNativeScalarFpInstruction(uint32_t instruction) {
  return (instruction & 0x5F000000u) == 0x1E000000u &&
         !IsNativeScalarFpToIntegerInstruction(instruction);
}

bool IsNativeSafeVectorFpInstruction(uint32_t instruction) {
  const uint32_t unary = instruction & 0x3FFFFC00u;
  if (unary == 0x0EA0F800u || unary == 0x0EE0F800u ||
      unary == 0x2EA0F800u || unary == 0x2EE0F800u ||
      unary == 0x0EF8F800u || unary == 0x2EF8F800u) {
    return true;
  }
  const uint32_t binary = instruction & 0x3FE0FC00u;
  if (binary == 0x0E20D400u || binary == 0x0E60D400u ||
      binary == 0x0EA0D400u || binary == 0x0EE0D400u ||
      binary == 0x2EA0D400u || binary == 0x2EE0D400u ||
      binary == 0x2E20DC00u || binary == 0x2E60DC00u ||
      binary == 0x0E20F400u || binary == 0x0E60F400u ||
      binary == 0x2EA0F400u || binary == 0x2EE0F400u ||
      binary == 0x0E20C400u || binary == 0x0E60C400u ||
      binary == 0x0EA0C400u || binary == 0x0EE0C400u ||
      binary == 0x0E20E400u || binary == 0x0E60E400u ||
      binary == 0x2E20E400u || binary == 0x2E60E400u ||
      binary == 0x2EA0E400u || binary == 0x2EE0E400u) {
    return true;
  }
  const uint32_t pairwise = instruction & 0xBF80FC00u;
  if (pairwise == 0x2E00D400u || pairwise == 0x2E00F400u ||
      pairwise == 0x2E80F400u || pairwise == 0x2E00C400u ||
      pairwise == 0x2E80C400u) {
    return true;
  }
  const uint32_t reduction = instruction & 0xBFFFFC00u;
  if (reduction == 0x2E30F800u || reduction == 0x2EB0F800u ||
      reduction == 0x2E30C800u || reduction == 0x2EB0C800u) {
    return true;
  }
  return (instruction & 0x3F20FC00u) == 0x0E20CC00u;
}

uint32_t HostCryptoFeatures() {
#if defined(__aarch64__)
  static const uint32_t features = [] {
    uint32_t result = 0;
#if defined(__APPLE__)
    const auto enabled = [](const char *name) {
      int value = 0;
      size_t size = sizeof(value);
      return ::sysctlbyname(name, &value, &size, nullptr, 0) == 0 &&
             value != 0;
    };
    if (enabled("hw.optional.arm.FEAT_AES")) {
      result |= kA64JitCryptoAes;
    }
    if (enabled("hw.optional.arm.FEAT_PMULL")) {
      result |= kA64JitCryptoPmull;
    }
    if (enabled("hw.optional.arm.FEAT_SHA1")) {
      result |= kA64JitCryptoSha1;
    }
    if (enabled("hw.optional.arm.FEAT_SHA2") ||
        enabled("hw.optional.arm.FEAT_SHA256")) {
      result |= kA64JitCryptoSha2;
    }
    if (enabled("hw.optional.arm.FEAT_SHA3")) {
      result |= kA64JitCryptoSha3;
    }
    if (enabled("hw.optional.arm.FEAT_SHA512")) {
      result |= kA64JitCryptoSha512;
    }
#elif defined(__linux__)
    // Values from the Linux AArch64 asm/hwcap.h user ABI.
    const unsigned long hwcap = ::getauxval(AT_HWCAP);
    if ((hwcap & (1ul << 3)) != 0) result |= kA64JitCryptoAes;
    if ((hwcap & (1ul << 4)) != 0) result |= kA64JitCryptoPmull;
    if ((hwcap & (1ul << 5)) != 0) result |= kA64JitCryptoSha1;
    if ((hwcap & (1ul << 6)) != 0) result |= kA64JitCryptoSha2;
    if ((hwcap & (1ul << 17)) != 0) result |= kA64JitCryptoSha3;
    if ((hwcap & (1ul << 21)) != 0) result |= kA64JitCryptoSha512;
#endif
    return result;
  }();
  return features;
#else
  return 0;
#endif
}

bool IsNativeCryptoInstruction(uint32_t instruction) {
  const uint32_t features = HostCryptoFeatures();
  if (features == 0) return false;

  const uint32_t pmull = instruction & 0xFFE0FC00u;
  if (pmull == 0x0EE0E000u || pmull == 0x4EE0E000u ||
      pmull == 0x0E20E000u || pmull == 0x4E20E000u) {
    return (features & kA64JitCryptoPmull) != 0;
  }
  const uint32_t aes = instruction & 0xFF3FFC00u;
  if (aes == 0x4E284800u || aes == 0x4E285800u || aes == 0x4E286800u ||
      aes == 0x4E287800u) {
    return (features & kA64JitCryptoAes) != 0;
  }
  const uint32_t sha1 = instruction & 0xFF20FC00u;
  if (sha1 == 0x5E000000u || sha1 == 0x5E001000u ||
      sha1 == 0x5E002000u || sha1 == 0x5E003000u ||
      sha1 == 0x5E201800u ||
      (instruction & 0xFFFFFC00u) == 0x5E280800u) {
    return (features & kA64JitCryptoSha1) != 0;
  }
  const uint32_t sha256 = instruction & 0xFF20FC00u;
  if (sha256 == 0x5E004000u || sha256 == 0x5E005000u ||
      sha256 == 0x5E202800u || sha256 == 0x5E006000u) {
    return (features & kA64JitCryptoSha2) != 0;
  }
  const uint32_t sha512 = instruction & 0xFF20FC00u;
  if (sha512 == 0xCE208000u || sha512 == 0xCE208400u ||
      sha512 == 0xCE008000u || sha512 == 0xCE208800u) {
    return (features & kA64JitCryptoSha512) != 0;
  }
  const uint32_t sha3 = instruction & 0xFFE00000u;
  if (sha3 == 0xCE000000u || sha3 == 0xCE200000u ||
      sha3 == 0xCE600000u ||
      (instruction & 0xFFC00C00u) == 0xCE800400u) {
    return (features & kA64JitCryptoSha3) != 0;
  }
  return false;
}

#if defined(__aarch64__)
bool IsNativeTrappingVectorFpInstruction(uint32_t instruction) {
  const uint32_t binary = instruction & 0x3FE0FC00u;
  if (binary == 0x0E20D400u || binary == 0x0E60D400u ||
      binary == 0x0EA0D400u || binary == 0x0EE0D400u ||
      binary == 0x2EA0D400u || binary == 0x2EE0D400u ||
      binary == 0x2E20DC00u || binary == 0x2E60DC00u ||
      binary == 0x0E20F400u || binary == 0x0E60F400u ||
      binary == 0x2EA0F400u || binary == 0x2EE0F400u ||
      binary == 0x0E20C400u || binary == 0x0E60C400u ||
      binary == 0x0EA0C400u || binary == 0x0EE0C400u ||
      binary == 0x0E20E400u || binary == 0x0E60E400u ||
      binary == 0x2E20E400u || binary == 0x2E60E400u ||
      binary == 0x2EA0E400u || binary == 0x2EE0E400u ||
      (instruction & 0x3F20FC00u) == 0x0E20CC00u) {
    return true;
  }
  const uint32_t pairwise = instruction & 0xBF80FC00u;
  if (pairwise == 0x2E00D400u || pairwise == 0x2E00F400u ||
      pairwise == 0x2E80F400u || pairwise == 0x2E00C400u ||
      pairwise == 0x2E80C400u) {
    return true;
  }
  const uint32_t reduction = instruction & 0xBFFFFC00u;
  return reduction == 0x2E30F800u || reduction == 0x2EB0F800u ||
         reduction == 0x2E30C800u || reduction == 0x2EB0C800u;
}
#endif

bool IsNativeRuntimeBoundary(uint32_t instruction) {
  const bool literal_load =
      (instruction & 0x3B000000u) == 0x18000000u;
  const uint32_t vector_class = instruction & 0x0E000000u;
  // Keep FP-to-GPR conversions on the shared interpreter path so FPSR flag
  // and saturation semantics stay consistent with that model.
  if (IsNativeScalarFpToIntegerInstruction(instruction)) return true;
  if (!literal_load && !IsNativeIntegerVectorInstruction(instruction) &&
      !IsNativeSafeVectorFpInstruction(instruction) &&
      !IsNativeScalarFpInstruction(instruction) &&
      !IsNativeCryptoInstruction(instruction) &&
      (instruction & 0x80000000u) == 0 &&
      vector_class == 0x0E000000u) {
    return true;
  }
  if ((instruction & 0xFFE0001Fu) == 0xD4000001u ||
      (instruction & 0xFFE0001Fu) == 0xD4200000u) {
    return true;
  }
  if ((instruction & 0xFFF00000u) == 0xD5300000u) {
    const uint16_t system_register =
        static_cast<uint16_t>((instruction >> 5) & 0xFFFFu);
    return system_register == 0xDF01 || system_register == 0xDF02 ||
           system_register == 0xDCE8;
  }
  if ((instruction & 0xFFF00000u) == 0xD5100000u) {
    const uint16_t system_register =
        static_cast<uint16_t>((instruction >> 5) & 0xFFFFu);
    return system_register == 0xDA11 || system_register == 0xDA20 ||
           system_register == 0xDA21;
  }
  if ((instruction & 0x3F200C00u) == 0x08000C00u ||
      (instruction & 0x3F200C00u) == 0x08200C00u ||
      (instruction & 0x3B200C00u) == 0x38200000u) {
    return true;
  }
  if (instruction == 0xD50B7420u ||
      (instruction & 0xFFFFFFE0u) == 0xD50B7520u ||
      instruction == 0xD508751Fu || instruction == 0xD508711Fu) {
    return true;
  }
  return false;
}

bool IsNativeNoOpInstruction(uint32_t instruction) {
  return (instruction & 0xFFFFF01Fu) == 0xD503201Fu ||
         (instruction & 0xFFFFF09Fu) == 0xD503309Fu ||
         instruction == 0xD5033F9Fu || instruction == 0xD5033FBFu ||
         instruction == 0xD5033FDFu ||
         (instruction & 0xFFFFFFE0u) == 0xD50B7B20u;
}

bool IsNativeTerminator(uint32_t instruction) {
  return IsNativeRuntimeBoundary(instruction) ||
         (instruction & 0x7C000000u) == 0x14000000u ||
         (instruction & 0xFF000010u) == 0x54000000u ||
         (instruction & 0x7E000000u) == 0x34000000u ||
         (instruction & 0x7E000000u) == 0x36000000u ||
         (instruction & 0xFFFFFC1Fu) == 0xD65F0000u ||
         (instruction & 0xFFFFFC1Fu) == 0xD61F0000u ||
         (instruction & 0xFFFFFC1Fu) == 0xD63F0000u;
}

bool IsNativeSystemRegisterInstruction(uint32_t instruction) {
  if ((instruction & 0xFFF00000u) != 0xD5300000u &&
      (instruction & 0xFFF00000u) != 0xD5100000u) {
    return false;
  }
  const bool read = (instruction & 0x00200000u) != 0;
  const uint16_t system_register =
      static_cast<uint16_t>((instruction >> 5) & 0xFFFFu);
  if (read) {
    switch (system_register) {
    case 0xD801:
    case 0xC000:
    case 0xC005:
    case 0xC006:
    case 0xC020:
    case 0xC021:
    case 0xC030:
    case 0xC031:
    case 0xC032:
    case 0xC038:
    case 0xC039:
    case 0xC03A:
    case 0xC080:
    case 0xDA10:
    case 0xDA11:
    case 0xDA20:
    case 0xDA21:
    case 0xDE82:
    case 0xDE83:
    case 0xDF00:
      return true;
    default:
      return false;
    }
  }
  return system_register == 0xDA10 || system_register == 0xDA20 ||
         system_register == 0xDE82;
}

} // namespace


namespace {
constexpr size_t kFallbackHistogramSlots = 2048;
struct FallbackHistogramEntry {
  std::atomic<uint32_t> key{0};
  std::atomic<uint64_t> count{0};
};
FallbackHistogramEntry g_fallback_histogram[kFallbackHistogramSlots];

void RecordUnsupportedInstruction(uint32_t instruction) {
  if (instruction == 0) return;
  size_t index = ((static_cast<uint64_t>(instruction) * 2654435761ull) >>
                  (64 - 11)) & (kFallbackHistogramSlots - 1);
  for (size_t probe = 0; probe < 4; ++probe) {
    auto& entry = g_fallback_histogram[(index + probe) &
                                       (kFallbackHistogramSlots - 1)];
    uint32_t key = entry.key.load(std::memory_order_relaxed);
    if (key == instruction ||
        (key == 0 && entry.key.compare_exchange_strong(
                         key, instruction, std::memory_order_relaxed))) {
      entry.count.fetch_add(1, std::memory_order_relaxed);
      return;
    }
  }
}
}  // namespace

std::string A64JitFallbackTopString() {
  struct Pair { uint64_t count; uint32_t key; };
  std::vector<Pair> entries;
  entries.reserve(64);
  for (const auto& entry : g_fallback_histogram) {
    uint64_t count = entry.count.load(std::memory_order_relaxed);
    if (count == 0) continue;
    entries.push_back({count, entry.key.load(std::memory_order_relaxed)});
  }
  std::sort(entries.begin(), entries.end(),
            [](const Pair& a, const Pair& b) { return a.count > b.count; });
  std::string out;
  const size_t limit = std::min<size_t>(entries.size(), 12);
  char buf[64];
  for (size_t i = 0; i < limit; ++i) {
    if (i != 0) out += ",";
    std::snprintf(buf, sizeof(buf), "0x%08x:%llu", entries[i].key,
                  static_cast<unsigned long long>(entries[i].count));
    out += buf;
  }
  return out;
}

uint32_t A64JitHostCryptoFeatures() {
  return HostCryptoFeatures();
}

bool A64Cpu::IsNativeCompilableInstruction(uint32_t instruction) const {
  if (IsNativeNoOpInstruction(instruction)) return true;
  const bool pc_relative_address =
      (instruction & 0x1F000000u) == 0x10000000u;
  const bool literal_load =
      (instruction & 0x3B000000u) == 0x18000000u;
  if (pc_relative_address) {
    return static_cast<int>(instruction & 0x1Fu) != 18;
  }
  if (literal_load) {
    const unsigned opc = instruction >> 30;
    return opc != 3u && static_cast<int>(instruction & 0x1Fu) != 18;
  }
  if (IsNativeSystemRegisterInstruction(instruction)) {
    const bool read = (instruction & 0x00200000u) != 0;
    const int rt = static_cast<int>(instruction & 0x1Fu);
    return read ? rt != 18 && rt != 31 : rt != 18;
  }
  if (IsNativeTerminator(instruction)) {
    const bool branch_register =
        (instruction & 0xFFFFFC1Fu) == 0xD65F0000u ||
        (instruction & 0xFFFFFC1Fu) == 0xD61F0000u ||
        (instruction & 0xFFFFFC1Fu) == 0xD63F0000u;
    const int branch_register_index =
        static_cast<int>((instruction >> 5) & 0x1Fu);
    const int compare_register = static_cast<int>(instruction & 0x1Fu);
    if (branch_register && branch_register_index == 18) return false;
    if (!branch_register && compare_register == 18 &&
        ((instruction & 0x7E000000u) == 0x34000000u ||
         (instruction & 0x7E000000u) == 0x36000000u)) {
      return false;
    }
    return true;
  }
  const int rd = static_cast<int>(instruction & 0x1Fu);
  const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
  const int ra = static_cast<int>((instruction >> 10) & 0x1Fu);
  // Conservative and sound guard for the reserved host frame register x18:
  // every A64 GPR operand is encoded in one of the four 5-bit slots we just
  // decoded.  If any slot is 18 (whether it is a register or an immediate
  // that happens to share the bits), fall back to the interpreter instead of
  // emitting the raw instruction -- otherwise an unclassified encoding could
  // overwrite the host frame pointer and crash on epilogue.
  if (rd == 18 || rn == 18 || rm == 18 || ra == 18) return false;

  const bool add_sub_immediate =
      (instruction & 0x1F000000u) == 0x11000000u;
  const bool add_sub_shifted =
      ((instruction & 0x1F200000u) == 0x0B000000u ||
       (instruction & 0x1F200000u) == 0x0B200000u);
  const bool add_sub_carry =
      (instruction & 0x1FE00000u) == 0x1A000000u;
  const bool conditional_compare =
      (instruction & 0x7FE00C10u) == 0x3A400800u ||
      (instruction & 0x7FE00C10u) == 0x7A400800u ||
      (instruction & 0x7FE00C10u) == 0x3A400000u ||
      (instruction & 0x7FE00C10u) == 0x7A400000u ||
      (instruction & 0x7FE00800u) == 0x7A400000u;
  const bool conditional_select =
      (instruction & 0x1FE00000u) == 0x1A800000u;
  const bool multiply_add =
      (instruction & 0x7FE00000u) == 0x1B000000u;
  const bool long_multiply =
      (instruction & 0x7FE08000u) == 0x1B200000u ||
      (instruction & 0x7FE08000u) == 0x1BA00000u;
  const bool high_multiply =
      (instruction & 0x7FE0FC00u) == 0x1B407C00u ||
      (instruction & 0x7FE0FC00u) == 0x1BC07C00u;
  const bool divide =
      (instruction & 0x7FE0FC00u) == 0x1AC00800u ||
      (instruction & 0x7FE0FC00u) == 0x1AC00C00u;
  const bool variable_shift =
      (instruction & 0x7FE0FC00u) == 0x1AC02000u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02400u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02800u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02C00u;
  const bool extract =
      (instruction & 0x7FE00000u) == 0x13800000u ||
      (instruction & 0x7FE00000u) == 0x13C00000u;
  const bool logical_shifted =
      (instruction & 0x1F000000u) == 0x0A000000u;
  const bool logical_immediate =
      (instruction & 0x1F800000u) == 0x12000000u;
  const bool move_wide =
      (instruction & 0x1F800000u) == 0x12800000u;
  const bool bitfield =
      (instruction & 0x7F800000u) == 0x13000000u ||
      (instruction & 0x7F800000u) == 0x53000000u ||
      (instruction & 0x7F800000u) == 0x33000000u;
  const bool one_source =
      (instruction & 0xFFFF0000u) == 0x5AC00000u ||
      (instruction & 0xFFFF0000u) == 0xDAC00000u;
  const bool sign_extend_word =
      (instruction & 0xFFFFFC00u) == 0x93407C00u;
  const bool crc =
      (instruction & 0x7FE0C000u) == 0x1AC04000u &&
      (((instruction >> 10) & 0x1Fu) >= 16) &&
      (((instruction >> 10) & 0x1Fu) <= 23);
  const bool scalar_pair =
      (instruction & 0x3A000000u) == 0x28000000u;
  const bool scalar_unsigned =
      (instruction & 0x3B000000u) == 0x39000000u;
  const bool scalar_register =
      (instruction & 0x3B200C00u) == 0x38200800u;
  const bool scalar_unscaled =
      (instruction & 0x3B200000u) == 0x38000000u;
  const bool scalar_memory =
      scalar_pair || scalar_unsigned || scalar_register || scalar_unscaled;
  const bool scalar_fp = IsNativeScalarFpInstruction(instruction);
  const bool integer_vector = IsNativeIntegerVectorInstruction(instruction);
  const bool safe_vector_fp = IsNativeSafeVectorFpInstruction(instruction);
  const bool crypto = IsNativeCryptoInstruction(instruction);
  // Top-level class 0x0C covers the SIMD&FP load/store space. These are
  // memory-only forms (no FP status/trap side effects), so they can be
  // emitted directly on the host.
  const bool vector_memory = (instruction & 0x0E000000u) == 0x0C000000u;

  // x18 is reserved as the JIT frame pointer (guest x28 is a normal GPR and
  // maps directly to host x28). Only reject instructions that actually name
  // GPR x18; immediate/vector fields whose raw bits happen to be 18 are not
  // GPR register references.
  const bool rd_is_18 = rd == 18;
  const bool rn_is_18 = rn == 18;
  const bool rm_is_18 = rm == 18;
  const bool ra_is_18 = ra == 18;
  bool uses_reserved_x18 = false;
  if (add_sub_immediate) {
    uses_reserved_x18 |= rd_is_18 || rn_is_18;
  }
  if (add_sub_shifted || add_sub_carry || logical_shifted) {
    uses_reserved_x18 |= rd_is_18 || rn_is_18 || rm_is_18;
  }
  if (conditional_compare) {
    uses_reserved_x18 |= rn_is_18 || rm_is_18;
  }
  if (conditional_select) {
    uses_reserved_x18 |= rd_is_18 || rn_is_18 || rm_is_18;
  }
  if (multiply_add || long_multiply) {
    uses_reserved_x18 |= rd_is_18 || rn_is_18 || rm_is_18 || ra_is_18;
  }
  if (high_multiply || divide || variable_shift || extract || crc) {
    uses_reserved_x18 |= rd_is_18 || rn_is_18 || rm_is_18;
  }
  if (logical_immediate || bitfield || one_source || sign_extend_word) {
    uses_reserved_x18 |= rd_is_18 || rn_is_18;
  }
  if (move_wide) {
    uses_reserved_x18 |= rd_is_18;
  }
  const bool vector_data = (instruction & 0x04000000u) != 0;
  if (scalar_pair) {
    uses_reserved_x18 |= rn_is_18;
    if (!vector_data) uses_reserved_x18 |= rd_is_18 || ra_is_18;
  }
  if (scalar_unsigned || scalar_unscaled) {
    uses_reserved_x18 |= rn_is_18;
    if (!vector_data) uses_reserved_x18 |= rd_is_18;
  }
  if (scalar_register) {
    uses_reserved_x18 |= rn_is_18 || rm_is_18;
    if (!vector_data) uses_reserved_x18 |= rd_is_18;
  }
  if (vector_memory) {
    uses_reserved_x18 |= rn_is_18;
  }
  // Vector arithmetic and crypto instructions only name V0-V31 in their
  // register fields, so V28 is not the reserved GPR x28. Only the vector
  // subforms that explicitly transfer through a GPR need the check:
  // DUP (general) reads Rn, and UMOV/SMOV writes Rd.
  if (integer_vector) {
    const bool dup_general = (instruction & 0xBFE0FC00u) == 0x0E000C00u;
    const bool move_lane = (instruction & 0x3FE0FC00u) == 0x0E003C00u ||
                           (instruction & 0x3FE0FC00u) == 0x0E002C00u;
    if (dup_general) uses_reserved_x18 |= rn_is_18;
    if (move_lane) uses_reserved_x18 |= rd_is_18;
  }
  if (safe_vector_fp || crypto) {
    // Pure V-register operations; V28 is valid.
  }
  if (scalar_fp) {
    // Scalar FP includes FMOV between a GPR and an FP register.
    uses_reserved_x18 |= rd_is_18 || rn_is_18 || rm_is_18 || ra_is_18;
  }
  if (uses_reserved_x18) return false;

  return add_sub_immediate || add_sub_shifted || add_sub_carry ||
         conditional_compare || conditional_select || multiply_add ||
         long_multiply || high_multiply || divide || variable_shift ||
         extract || logical_shifted || logical_immediate || move_wide ||
         bitfield || one_source ||
         sign_extend_word || crc || scalar_memory || scalar_fp ||
         integer_vector || safe_vector_fp || crypto || vector_memory;
}

bool A64Cpu::GrowDualMappedChunk(size_t size, uint8_t** code,
                                  uint8_t** code_rw, std::string* error) {
#if defined(__linux__) && defined(SYS_memfd_create)
  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  const size_t chunk_size =
      std::max<size_t>(8 * 1024 * 1024,
                       ((size + page_size - 1) / page_size) * page_size);
  const int fd = static_cast<int>(
      ::syscall(SYS_memfd_create, "dexvm-jit", 1 /* MFD_CLOEXEC */));
  if (fd < 0) return false;
  if (::ftruncate(fd, static_cast<off_t>(chunk_size)) != 0) {
    ::close(fd);
    return false;
  }
  void* rw = ::mmap(nullptr, chunk_size, PROT_READ | PROT_WRITE, MAP_SHARED,
                    fd, 0);
  if (rw == MAP_FAILED) {
    ::close(fd);
    return false;
  }
  void* rx = ::mmap(nullptr, chunk_size, PROT_READ | PROT_EXEC, MAP_SHARED,
                    fd, 0);
  ::close(fd);
  if (rx == MAP_FAILED) {
    ::munmap(rw, chunk_size);
    return false;
  }
  native_code_chunks_.push_back(JitCodeChunk{
      static_cast<uint8_t*>(rw), static_cast<uint8_t*>(rx), chunk_size, 0});
  *code = static_cast<uint8_t*>(rx);
  *code_rw = static_cast<uint8_t*>(rw);
  if (error != nullptr) error->clear();
  return true;
#else
  (void)size;
  (void)code;
  (void)code_rw;
  if (error != nullptr) error->clear();
  return false;
#endif
}

void A64Cpu::PrivatizeJitCodeAfterForkChild() {
#if defined(__linux__) && defined(SYS_memfd_create)
  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  for (JitCodeChunk& chunk : native_code_chunks_) {
    if (chunk.rw == nullptr || chunk.rx == nullptr || chunk.size == 0) continue;
    const int fd = static_cast<int>(
        ::syscall(SYS_memfd_create, "dexvm-jit", 1 /* MFD_CLOEXEC */));
    if (fd < 0) continue;
    if (::ftruncate(fd, static_cast<off_t>(chunk.size)) != 0) {
      ::close(fd);
      continue;
    }
    // 复制已使用部分（按页向上取整）；fork 子进程只有当前线程，安全。
    const size_t copy_size =
        std::min(chunk.size, (chunk.used + page_size - 1) & ~(page_size - 1));
    size_t written = 0;
    bool copy_ok = true;
    while (written < copy_size) {
      const ssize_t n = ::pwrite(fd, chunk.rw + written, copy_size - written,
                                 static_cast<off_t>(written));
      if (n <= 0) {
        copy_ok = false;
        break;
      }
      written += static_cast<size_t>(n);
    }
    if (!copy_ok) {
      ::close(fd);
      continue;
    }
    void* rw = ::mmap(chunk.rw, chunk.size, PROT_READ | PROT_WRITE,
                      MAP_SHARED | MAP_FIXED, fd, 0);
    if (rw == MAP_FAILED) {
      ::close(fd);
      continue;
    }
    void* rx = ::mmap(chunk.rx, chunk.size, PROT_READ | PROT_EXEC,
                      MAP_SHARED | MAP_FIXED, fd, 0);
    ::close(fd);
    if (rx == MAP_FAILED) {
      // 理论上不应发生；此时 rx 仍是旧的共享映射，保守起见不再执行新块。
      continue;
    }
    chunk.rw = static_cast<uint8_t*>(rw);
    chunk.rx = static_cast<uint8_t*>(rx);
  }
#endif
}

bool A64Cpu::AllocateNativeCode(size_t code_size, uint8_t** code,
                                uint8_t** code_rw, size_t* mapped_size,
                                bool* dual_mapped, std::string* error) {
  const size_t aligned_size =
      std::max<size_t>(64, (code_size + 63) & ~size_t{63});
  for (int attempt = 0; attempt < 2; ++attempt) {
    for (JitCodeChunk& chunk : native_code_chunks_) {
      const size_t offset = (chunk.used + 63) & ~size_t{63};
      if (offset + aligned_size <= chunk.size) {
        chunk.used = offset + aligned_size;
        *code = chunk.rx + offset;
        *code_rw = chunk.rw + offset;
        *mapped_size = aligned_size;
        *dual_mapped = true;
        return true;
      }
    }
#if defined(__linux__) && defined(SYS_memfd_create)
    if (native_code_chunks_.size() >= 4 && attempt == 0) {
      PurgeNativeBlocks();
      continue;
    }
    if (GrowDualMappedChunk(aligned_size, code, code_rw, error)) {
      JitCodeChunk& chunk = native_code_chunks_.back();
      chunk.used = aligned_size;
      *mapped_size = aligned_size;
      *dual_mapped = true;
      return true;
    }
#endif
    break;
  }
  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  const size_t size =
      ((code_size + page_size - 1) / page_size) * page_size;
  void* mapped = ::mmap(nullptr, size, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mapped == MAP_FAILED) {
    if (error != nullptr) *error = "nativevm: JIT code mmap failed";
    return false;
  }
  *code = static_cast<uint8_t*>(mapped);
  *code_rw = static_cast<uint8_t*>(mapped);
  *mapped_size = size;
  *dual_mapped = false;
  return true;
}

bool A64Cpu::CompileNativeBlock(uint64_t guest_pc,
                                size_t max_instructions,
                                std::string* error) {
#if !defined(__aarch64__)
  (void)guest_pc;
  (void)max_instructions;
  if (error != nullptr) *error = "nativevm: AArch64 JIT requires ARM64 host";
  return false;
#else
  auto is_conditional_branch = [](uint32_t instruction) {
    return (instruction & 0xFF000010u) == 0x54000000u ||
           (instruction & 0x7E000000u) == 0x34000000u ||
           (instruction & 0x7E000000u) == 0x36000000u;
  };
  std::vector<uint32_t> guest_instructions;
  uint64_t pc = guest_pc;
  bool has_terminator = false;
  bool runtime_boundary = false;
  bool uses_fp_or_vector = false;
  for (size_t count = 0; count < max_instructions; ++count) {
    uint32_t instruction = 0;
    if (!address_space_.ReadU32(pc, &instruction)) break;
    if (!IsNativeCompilableInstruction(instruction)) {
      A64JitFallbackStorage().fetch_add(1, std::memory_order_relaxed);
      RecordUnsupportedInstruction(instruction);
      A64JitUnsupportedPcStorage().store(pc, std::memory_order_relaxed);
      A64JitUnsupportedInstructionStorage().store(
          instruction, std::memory_order_relaxed);
      break;
    }
    // 运行期边界指令必须留给 C++ 分派，不把它和后续指令编进同一个
    // 原生块；块首即为边界时保留原有单指令边界块语义。
    if (IsNativeRuntimeBoundary(instruction)) {
      if (count == 0) {
        guest_instructions.push_back(instruction);
        has_terminator = true;
        runtime_boundary = true;
      }
      break;
    }
    // 仅当块内确实出现 FP/SIMD/向量或系统寄存器指令时才切换并保存宿主
    // FPCR/FPSR 与向量寄存器；纯整数块可跳过 32 个 Q 寄存器的装载/回写和
    // 宿主 q8-q15 保存，显著降低解释热点循环时每块的固定开销。
    if (!uses_fp_or_vector &&
        (((instruction & 0x0E000000u) == 0x0E000000u) ||
         (((instruction & 0x0A000000u) == 0x08000000u) &&
          (instruction & 0x04000000u) != 0) ||
         IsNativeScalarFpInstruction(instruction) ||
         IsNativeCryptoInstruction(instruction) ||
         (IsNativeSystemRegisterInstruction(instruction) &&
          (((instruction >> 5) & 0xFFFFu) == 0xDA20u ||
           ((instruction >> 5) & 0xFFFFu) == 0xDA21u)))) {
      uses_fp_or_vector = true;
    }
    guest_instructions.push_back(instruction);
    pc += 4;
    // 条件分支不再截断块：未跳转路径继续顺序翻译，跳转目标在块内则直接
    // 宿主机内分支，块外则走块尾退出桩写回目标 PC。只有无条件分支、
    // 跳转/调用寄存器等真正改变控制流且无法继续顺序执行的指令才终止块。
    if (IsNativeTerminator(instruction) && !is_conditional_branch(instruction)) {
      has_terminator = true;
      runtime_boundary = false;
      break;
    }
  }
  if (guest_instructions.empty()) {
    if (error != nullptr) {
      *error = "nativevm: no native-compilable instruction at block entry";
    }
    return false;
  }

  std::vector<uint32_t> code;
  code.reserve(128 + guest_instructions.size());
  std::vector<NativeInstructionLocation> instruction_locations;
  instruction_locations.reserve(guest_instructions.size());
  auto emit = [&](uint32_t instruction) { code.push_back(instruction); };
  auto emit_mov_wide = [&](int rd, uint64_t value) {
    emit(EncodeMovzX(rd, static_cast<uint16_t>(value), 0));
    for (int shift = 16; shift < 64; shift += 16) {
      const uint16_t part = static_cast<uint16_t>(value >> shift);
      if (part != 0) emit(EncodeMovkX(rd, part, shift));
    }
  };

  // Host frame: save x18-x30, context pointer, and guest x29/x30 spill.
  emit(0xD1000000u | (256u << 10) | (31u << 5) | 31u);  // sub sp, sp, #256
  emit(EncodeStpX(18, 19, 31, 0));
  emit(EncodeStpX(20, 21, 31, 16));
  emit(EncodeStpX(22, 23, 31, 32));
  emit(EncodeStpX(24, 25, 31, 48));
  emit(EncodeStpX(26, 27, 31, 64));
  emit(EncodeStpX(28, 29, 31, 80));
  emit(EncodeStrX(30, 31, 96));
  emit(EncodeStrX(0, 31, 104));
  if (uses_fp_or_vector) {
    emit(EncodeStpQ(8, 9, 31, 128));
    emit(EncodeStpQ(10, 11, 31, 144));
    emit(EncodeStpQ(12, 13, 31, 160));
    emit(EncodeStpQ(14, 15, 31, 176));
    emit(EncodeMrsX(0xDA20, 2));
    emit(EncodeStrW(2, 31, 192));
    emit(EncodeMrsX(0xDA21, 2));
    emit(EncodeStrW(2, 31, 196));
  }
  emit(0x91000000u | (31u << 5) | 18u);  // mov x18, sp
  if (!uses_fp_or_vector) {
    // 帧槽 224 保存链式跳转预算：连续链式执行若干块后强制回到 C++ 做
    // 边界/取消检查与统计，避免长时间脱离调度器。
    emit(EncodeMovzX(2, 16, 0));
    emit(EncodeStrX(2, 18, 224));
  }
  emit(EncodeMovX(30, 0));   // x30 initially holds A64ThreadContext*.

  emit(EncodeLdrW(2, 30, kThreadNzcvOffset));
  emit(EncodeLslW(2, 2, 28));
  emit(EncodeMsrX(0xDA10, 2));
  if (uses_fp_or_vector) {
    emit(EncodeLdrW(2, 30, kThreadFpcrOffset));
    emit(EncodeMsrX(0xDA20, 2));
    emit(EncodeLdrW(2, 30, kThreadFpsrOffset));
    emit(EncodeMsrX(0xDA21, 2));
  }
  for (int reg = 0; reg <= 16; reg += 2) {
    emit(EncodeLdpX(reg, reg + 1, 30, reg * 8));
  }
  // Host x18 holds the JIT frame pointer; guest x18 stays in the context and
  // is never executed inside a compiled block.
  for (int reg = 19; reg <= 28; ++reg) {
    emit(EncodeLdrX(reg, 30, reg * 8));
  }
  emit(EncodeLdrX(29, 30, 29 * 8));
  if (uses_fp_or_vector) {
    for (int reg = 0; reg < 32; ++reg) {
      emit(EncodeLdrQ(reg, 30, kThreadVectorOffset + reg * 16));
    }
  }
  emit(EncodeLdrX(30, 30, kThreadSpOffset));
  emit(0x91000000u | (30u << 5) | 31u);  // mov sp, x30
  emit(EncodeLdrX(30, 18, 104));
  emit(EncodeLdrX(30, 30, 30 * 8));
  // 链式进入入口：x29/x30 已由上一块退出时溢出到帧槽 112/120；链式命中
  // 直接跳到此处恢复 guest x29/x30 后进入指令体，跳过完整 prologue。
  const size_t skip_chain_entry_index = code.size();
  emit(EncodeB(0));
  const size_t chain_entry_index = code.size();
  emit(EncodeLdrX(29, 18, 112));
  emit(EncodeLdrX(30, 18, 120));
  const size_t guest_body_index = code.size();
  code[skip_chain_entry_index] = EncodeB(static_cast<int32_t>(
      (guest_body_index - skip_chain_entry_index) * 4));

  struct ConditionalBranchFixup {
    size_t branch_index = 0;
    uint32_t instruction = 0;
    uint64_t target_pc = 0;
  };
  std::vector<ConditionalBranchFixup> conditional_fixups;
  const size_t data_count =
      guest_instructions.size() - (has_terminator ? 1u : 0u);
  for (size_t index = 0; index < data_count; ++index) {
    const uint32_t instruction = guest_instructions[index];
    const uint64_t instruction_pc = guest_pc + index * 4;
    instruction_locations.push_back(
        {static_cast<uint32_t>(code.size() * sizeof(uint32_t)), instruction_pc,
         instruction});
    if (IsNativeNoOpInstruction(instruction)) continue;
    if (is_conditional_branch(instruction)) {
      const size_t branch_index = code.size();
      uint64_t target_pc = 0;
      if ((instruction & 0xFF000010u) == 0x54000000u) {
        const int64_t delta = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
        target_pc =
            static_cast<uint64_t>(static_cast<int64_t>(instruction_pc) + delta);
        emit(EncodeBCond(instruction & 0xFu, 0));
      } else if ((instruction & 0x7E000000u) == 0x34000000u) {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const bool width64 = (instruction & 0x80000000u) != 0;
        const int rt = static_cast<int>(instruction & 0x1Fu);
        const int64_t delta =
            SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
        target_pc = static_cast<uint64_t>(
            static_cast<int64_t>(instruction_pc) + delta);
        emit(EncodeCbz(rt, 0, width64, not_zero));
      } else {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const unsigned bit = static_cast<unsigned>(
            ((instruction >> 26) & 0x20u) | ((instruction >> 19) & 0x1Fu));
        const int rt = static_cast<int>(instruction & 0x1Fu);
        const int64_t delta =
            SignExtend((instruction >> 5) & 0x3FFFu, 14) << 2;
        target_pc = static_cast<uint64_t>(
            static_cast<int64_t>(instruction_pc) + delta);
        emit(EncodeTbz(rt, bit, 0, not_zero));
      }
      conditional_fixups.push_back({branch_index, instruction, target_pc});
      continue;
    }
    const bool system_register =
        IsNativeSystemRegisterInstruction(instruction);
    const bool pc_relative_address =
        (instruction & 0x1F000000u) == 0x10000000u;
    const bool literal_load =
        (instruction & 0x3B000000u) == 0x18000000u;
    if (system_register) {
      const bool read = (instruction & 0x00200000u) != 0;
      const uint16_t system_id =
          static_cast<uint16_t>((instruction >> 5) & 0xFFFFu);
      const int rt = static_cast<int>(instruction & 0x1Fu);
      if (read) {
        uint64_t constant = 0;
        bool has_constant = false;
        switch (system_id) {
        case 0xD801:
          constant = 0x8444u;
          has_constant = true;
          break;
        case 0xC000:
          constant = 0x410FD034u;
          has_constant = true;
          break;
        case 0xC005:
          constant = 0x80000000u;
          has_constant = true;
          break;
        case 0xC020:
          constant = 0xFF11u;
          has_constant = true;
          break;
        case 0xC030:
          constant = 0x100u;
          has_constant = true;
          break;
        case 0xDF00:
          constant = 1000000000ULL;
          has_constant = true;
          break;
        case 0xC006:
        case 0xC021:
        case 0xC031:
        case 0xC032:
        case 0xC038:
        case 0xC039:
        case 0xC03A:
        case 0xC080:
          has_constant = true;
          break;
        default:
          break;
        }
        if (has_constant) {
          emit_mov_wide(rt, constant);
          continue;
        }
        emit(EncodeLdrX(rt, 18, 104));
        switch (system_id) {
        case 0xDA10:
          emit(EncodeLdrW(rt, rt, kThreadNzcvOffset));
          emit(EncodeLslW(rt, rt, 28));
          break;
        case 0xDA11:
          emit(EncodeLdrW(rt, rt, kThreadDaifOffset));
          break;
        case 0xDA20:
          emit(EncodeLdrW(rt, rt, kThreadFpcrOffset));
          break;
        case 0xDA21:
          emit(EncodeLdrW(rt, rt, kThreadFpsrOffset));
          break;
        case 0xDE82:
          emit(EncodeLdrX(rt, rt, kThreadTpidrOffset));
          break;
        case 0xDE83:
          emit(EncodeLdrX(rt, rt, kThreadTpidrroOffset));
          break;
        default:
          break;
        }
      } else {
        emit(EncodeStrX(29, 18, 112));
        emit(EncodeStrX(30, 18, 120));
        if (rt == 31) {
          emit_mov_wide(30, 0);
        } else if (rt != 30) {
          emit(EncodeMovX(30, rt));
        }
        emit(EncodeLdrX(29, 18, 104));
        if (system_id == 0xDA10) {
          emit(EncodeLsrW(30, 30, 28));
          emit(EncodeStrW(30, 29, kThreadNzcvOffset));
          emit(EncodeLslW(30, 30, 28));
          emit(EncodeMsrX(0xDA10, 30));
        } else if (system_id == 0xDA20) {
          emit(EncodeStrW(30, 29, kThreadFpcrOffset));
          emit(EncodeMsrX(0xDA20, 30));
        } else if (system_id == 0xDE82) {
          emit(EncodeStrX(30, 29, kThreadTpidrOffset));
        }
        emit(EncodeLdrX(30, 18, 120));
        emit(EncodeLdrX(29, 18, 112));
      }
      continue;
    }
    if (pc_relative_address) {
      const bool page = (instruction & 0x80000000u) != 0;
      const uint64_t immlo = (instruction >> 29) & 0x3u;
      const uint64_t immhi = (instruction >> 5) & 0x7FFFFu;
      const int64_t immediate =
          static_cast<int64_t>((immhi << 2) | immlo);
      const uint64_t base =
          page ? (instruction_pc & ~uint64_t{0xFFF}) : instruction_pc;
      const uint64_t delta =
          page ? static_cast<uint64_t>(SignExtend(immediate, 21) << 12)
               : static_cast<uint64_t>(SignExtend(immediate, 21));
      emit_mov_wide(static_cast<int>(instruction & 0x1Fu), base + delta);
      continue;
    }
    if (literal_load) {
      const int destination = static_cast<int>(instruction & 0x1Fu);
      const int64_t offset =
          SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
      const uint64_t address =
          static_cast<uint64_t>(static_cast<int64_t>(instruction_pc) + offset);
      const unsigned opc = instruction >> 30;
      if ((instruction & 0x04000000u) != 0) {
        emit(EncodeStrX(29, 18, 112));
        emit_mov_wide(29, address);
        const uint32_t load = opc == 0 ? 0xBD400000u
                              : opc == 1 ? 0xFD400000u
                                         : 0x3DC00000u;
        emit(load | (29u << 5) | static_cast<uint32_t>(destination));
        emit(EncodeLdrX(29, 18, 112));
      } else {
        emit_mov_wide(destination, address);
        const uint32_t load = opc == 0 ? 0xB9400000u
                              : opc == 1 ? 0xF9400000u
                                         : 0xB9800000u;
        emit(load | (static_cast<uint32_t>(destination) << 5) |
             static_cast<uint32_t>(destination));
      }
      continue;
    }
    emit(instruction);
  }
  emit(EncodeStrX(29, 18, 112));
  emit(EncodeStrX(30, 18, 120));

  if (!has_terminator) {
    emit_mov_wide(29, guest_pc + guest_instructions.size() * 4);
    emit(EncodeStrX(29, 18, 200));
  } else {
    const uint32_t terminator = guest_instructions.back();
    const uint64_t terminator_pc =
        guest_pc + static_cast<uint64_t>(data_count) * 4;
    instruction_locations.push_back(
        {static_cast<uint32_t>(code.size() * sizeof(uint32_t)), terminator_pc,
         terminator});
    const uint64_t fallthrough_pc = terminator_pc + 4;
    auto emit_selected_pc = [&](uint64_t target) {
      emit_mov_wide(29, target);
      emit(EncodeStrX(29, 18, 200));
    };
    auto find_internal_target = [&](uint64_t target_pc,
                                     uint32_t* out_offset) -> bool {
      if (target_pc < guest_pc || target_pc >= terminator_pc) return false;
      if (((target_pc - guest_pc) & 3u) != 0) return false;
      const size_t index = static_cast<size_t>((target_pc - guest_pc) / 4);
      if (index >= data_count || index >= instruction_locations.size()) {
        return false;
      }
      *out_offset = instruction_locations[index].code_offset;
      return true;
    };
    auto emit_two_way_exit = [&](auto encode_branch, uint64_t taken_pc) {
      uint32_t internal_offset = 0;
      if (find_internal_target(taken_pc, &internal_offset)) {
        // 条件回跳到当前块内已生成代码时，直接在 JIT 代码内循环，直到条件
        // 不再成立才走公共出口写回上下文；避免每次循环迭代都返回 C++。
        const size_t condition_index = code.size();
        emit(encode_branch(0));
        emit_selected_pc(fallthrough_pc);
        const int32_t delta =
            static_cast<int32_t>(internal_offset -
                                 static_cast<uint32_t>(condition_index * 4));
        code[condition_index] = encode_branch(delta);
        return;
      }
      const size_t condition_index = code.size();
      emit(encode_branch(0));
      emit_mov_wide(29, fallthrough_pc);
      const size_t fallthrough_jump_index = code.size();
      emit(EncodeB(0));
      const size_t taken_index = code.size();
      emit_mov_wide(29, taken_pc);
      const size_t merge_index = code.size();
      code[condition_index] = encode_branch(
          static_cast<int32_t>((taken_index - condition_index) * 4));
      code[fallthrough_jump_index] = EncodeB(
          static_cast<int32_t>((merge_index - fallthrough_jump_index) * 4));
      emit(EncodeStrX(29, 18, 200));
    };

    if (IsNativeRuntimeBoundary(terminator)) {
      emit_selected_pc(terminator_pc);
    } else if ((terminator & 0x7C000000u) == 0x14000000u) {
      const bool link = (terminator & 0x80000000u) != 0;
      if (link) {
        emit_mov_wide(30, fallthrough_pc);
        emit(EncodeStrX(30, 18, 120));
      }
      const int64_t delta = SignExtend(terminator & 0x03FFFFFFu, 26) << 2;
      emit_selected_pc(
          static_cast<uint64_t>(static_cast<int64_t>(terminator_pc) + delta));
    } else if ((terminator & 0xFF000010u) == 0x54000000u) {
      const int64_t delta = SignExtend((terminator >> 5) & 0x7FFFFu, 19) << 2;
      const unsigned condition = terminator & 0xFu;
      emit_two_way_exit(
          [&](int32_t offset) { return EncodeBCond(condition, offset); },
          static_cast<uint64_t>(static_cast<int64_t>(terminator_pc) + delta));
    } else if ((terminator & 0x7E000000u) == 0x34000000u) {
      const bool not_zero = (terminator & 0x01000000u) != 0;
      const bool width64 = (terminator & 0x80000000u) != 0;
      const int rt = static_cast<int>(terminator & 0x1Fu);
      const int64_t delta =
          SignExtend((terminator >> 5) & 0x7FFFFu, 19) << 2;
      const uint64_t taken_pc =
          static_cast<uint64_t>(static_cast<int64_t>(terminator_pc) + delta);
      emit_two_way_exit(
          [&](int32_t offset) {
            return EncodeCbz(rt, offset, width64, not_zero);
          },
          taken_pc);
    } else if ((terminator & 0x7E000000u) == 0x36000000u) {
      const bool not_zero = (terminator & 0x01000000u) != 0;
      const unsigned bit = static_cast<unsigned>(
          ((terminator >> 26) & 0x20u) | ((terminator >> 19) & 0x1Fu));
      const int rt = static_cast<int>(terminator & 0x1Fu);
      const int64_t delta =
          SignExtend((terminator >> 5) & 0x3FFFu, 14) << 2;
      const uint64_t taken_pc =
          static_cast<uint64_t>(static_cast<int64_t>(terminator_pc) + delta);
      emit_two_way_exit(
          [&](int32_t offset) {
            return EncodeTbz(rt, bit, offset, not_zero);
          },
          taken_pc);
    } else {
      const int source = static_cast<int>((terminator >> 5) & 0x1Fu);
      const bool link = (terminator & 0xFFFFFC1Fu) == 0xD63F0000u;
      if (source == 30) {
        emit(EncodeMovX(29, 30));
      } else if (source != 29) {
        emit(EncodeMovX(29, source));
      }
      if (link) {
        emit_mov_wide(30, fallthrough_pc);
        emit(EncodeStrX(30, 18, 120));
      }
      emit(EncodeStrX(29, 18, 200));
    }
  }

  // 条件分支目标在块内时直接修正为宿主机 PC 相对分支；块外目标走块尾
  // 退出桩（只写目标 guest PC 然后跳公共尾声），避免一次 C++ 往返。
  if (!conditional_fixups.empty()) {
    std::unordered_map<uint64_t, size_t> exit_stub_offsets;
    std::vector<size_t> stub_epilogue_patches;
    // 主指令流/终结指令写回 PC 后原本直接顺序落入公共尾声；退出桩插在
    // 两者之间，因此这里先放一条跳过退出桩的无条件分支。
    const size_t skip_stubs_jump = code.size();
    emit(EncodeB(0));
    auto patch_branch = [&](const ConditionalBranchFixup& fixup,
                            int32_t offset) {
      const uint32_t instruction = fixup.instruction;
      if ((instruction & 0xFF000010u) == 0x54000000u) {
        code[fixup.branch_index] = EncodeBCond(instruction & 0xFu, offset);
      } else if ((instruction & 0x7E000000u) == 0x34000000u) {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const bool width64 = (instruction & 0x80000000u) != 0;
        code[fixup.branch_index] = EncodeCbz(
            static_cast<int>(instruction & 0x1Fu), offset, width64, not_zero);
      } else {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const unsigned bit = static_cast<unsigned>(
            ((instruction >> 26) & 0x20u) | ((instruction >> 19) & 0x1Fu));
        code[fixup.branch_index] = EncodeTbz(
            static_cast<int>(instruction & 0x1Fu), bit, offset, not_zero);
      }
    };
    for (const ConditionalBranchFixup& fixup : conditional_fixups) {
      bool internal = false;
      size_t target_code_offset = 0;
      if (fixup.target_pc >= guest_pc) {
        const uint64_t delta = fixup.target_pc - guest_pc;
        if ((delta & 3u) == 0) {
          const size_t target_index = static_cast<size_t>(delta / 4);
          if (target_index < data_count &&
              instruction_locations[target_index].guest_pc == fixup.target_pc) {
            target_code_offset =
                instruction_locations[target_index].code_offset;
            internal = true;
          }
        }
      }
      if (internal) {
        const int64_t byte_delta =
            static_cast<int64_t>(target_code_offset) -
            static_cast<int64_t>(fixup.branch_index * 4);
        patch_branch(fixup, static_cast<int32_t>(byte_delta));
      } else {
        auto found = exit_stub_offsets.find(fixup.target_pc);
        size_t stub_index = 0;
        if (found == exit_stub_offsets.end()) {
          stub_index = code.size();
          // 分支可能从主指令流中段直接跳到退出桩，尚未执行块尾的 x29/x30
          // 溢出；桩内先用 x29 写目标 PC 前必须保存这两个 guest 寄存器。
          emit(EncodeStrX(29, 18, 112));
          emit(EncodeStrX(30, 18, 120));
          emit_mov_wide(29, fixup.target_pc);
          emit(EncodeStrX(29, 18, 200));
          const size_t jump_index = code.size();
          emit(EncodeB(0));
          stub_epilogue_patches.push_back(jump_index);
          exit_stub_offsets.emplace(fixup.target_pc, stub_index);
        } else {
          stub_index = found->second;
        }
        const int64_t byte_delta =
            static_cast<int64_t>(stub_index * 4) -
            static_cast<int64_t>(fixup.branch_index * 4);
        patch_branch(fixup, static_cast<int32_t>(byte_delta));
      }
    }
    const size_t epilogue_index = code.size();
    code[skip_stubs_jump] = EncodeB(static_cast<int32_t>(
        (epilogue_index - skip_stubs_jump) * 4));
    for (const size_t jump_index : stub_epilogue_patches) {
      code[jump_index] = EncodeB(static_cast<int32_t>(
          (epilogue_index - jump_index) * 4));
    }
  }

  if (!uses_fp_or_vector) {
    // 整数块公共链式出口：按目标 guest PC 查直接映射块缓存，命中则更新
    // 当前块元数据（供故障 PC 解析）后直接进入目标块指令体，省掉一轮
    // C++ 分派和整组寄存器 prologue/epilogue；预算耗尽或未命中则落入
    // 下面的公共 epilogue 返回 C++。全程不写标志位以保留 guest NZCV。
    const size_t chain_check_index = code.size();
    emit(EncodeLdrX(29, 18, 224));
    emit(EncodeSubXImm(29, 29, 1));
    emit(EncodeStrX(29, 18, 224));
    const size_t budget_cbz_index = code.size();
    emit(EncodeCbz(29, 0, true, false));
    emit(EncodeLdrX(29, 18, 200));
    emit(EncodeStrX(29, 18, 208));
    emit(EncodeLsrX(30, 29, 8));
    emit(EncodeEorX(30, 30, 29));
    emit(EncodeLslX(30, 30, 56));
    emit(EncodeLsrX(30, 30, 56));
    emit_mov_wide(29, reinterpret_cast<uint64_t>(&chain_cache_[0]));
    emit(EncodeAddXShifted(29, 29, 30, 5));
    emit(EncodeStrX(29, 18, 216));
    emit(EncodeLdrX(30, 29, 0));
    emit(EncodeLdrX(29, 18, 208));
    emit(EncodeEorX(30, 30, 29));
    const size_t key_cbnz_index = code.size();
    emit(EncodeCbz(30, 0, true, true));
    emit(EncodeLdrX(29, 18, 216));
    emit(EncodeLdrX(30, 29, 8));
    emit(EncodeLdrX(29, 18, 104));
    emit(EncodeStrX(30, 29, kThreadActiveMetaOffset));
    emit(EncodeLdrX(29, 18, 216));
    emit(EncodeLdrX(30, 29, 16));
    emit(0xD61F03C0u);  // br x30
    const size_t epilogue_index = code.size();
    code[budget_cbz_index] = EncodeCbz(
        29, static_cast<int32_t>((epilogue_index - budget_cbz_index) * 4), true,
        false);
    code[key_cbnz_index] = EncodeCbz(
        30, static_cast<int32_t>((epilogue_index - key_cbnz_index) * 4), true,
        true);
    (void)chain_check_index;
  }
  const size_t guest_code_start =
      instruction_locations.empty()
          ? code.size() * sizeof(uint32_t)
          : instruction_locations.front().code_offset;
  const size_t guest_code_end = code.size() * sizeof(uint32_t);
  emit(EncodeLdrX(30, 18, 104));  // context
  emit(0x91000000u | (31u << 5) | 29u);  // mov x29, sp
  emit(EncodeStrX(29, 30, kThreadSpOffset));
  for (int reg = 0; reg <= 16; reg += 2) {
    emit(EncodeStpX(reg, reg + 1, 30, reg * 8));
  }
  for (int reg = 19; reg <= 28; ++reg) {
    emit(EncodeStrX(reg, 30, reg * 8));
  }
  emit(EncodeLdrX(29, 18, 112));
  emit(EncodeStrX(29, 30, 29 * 8));
  emit(EncodeLdrX(29, 18, 120));
  emit(EncodeStrX(29, 30, 30 * 8));
  if (uses_fp_or_vector) {
    for (int reg = 0; reg < 32; ++reg) {
      emit(EncodeStrQ(reg, 30, kThreadVectorOffset + reg * 16));
    }
  }
  emit(EncodeMrsX(0xDA10, 29));
  emit(EncodeLsrW(29, 29, 28));
  emit(EncodeStrW(29, 30, kThreadNzcvOffset));
  if (uses_fp_or_vector) {
    emit(EncodeMrsX(0xDA20, 29));
    emit(EncodeStrW(29, 30, kThreadFpcrOffset));
    emit(EncodeMrsX(0xDA21, 29));
    emit(EncodeStrW(29, 30, kThreadFpsrOffset));
  }
  emit(EncodeLdrX(29, 18, 200));
  emit(EncodeStrX(29, 30, kThreadPcOffset));

  if (uses_fp_or_vector) {
    emit(EncodeLdrW(2, 18, 192));
    emit(EncodeMsrX(0xDA20, 2));
    emit(EncodeLdrW(2, 18, 196));
    emit(EncodeMsrX(0xDA21, 2));
  }
  emit(0x91000000u | (18u << 5) | 31u);  // mov sp, x18
  if (uses_fp_or_vector) {
    emit(EncodeLdpQ(14, 15, 31, 176));
    emit(EncodeLdpQ(12, 13, 31, 160));
    emit(EncodeLdpQ(10, 11, 31, 144));
    emit(EncodeLdpQ(8, 9, 31, 128));
  }
  emit(EncodeLdpX(28, 29, 31, 80));
  emit(EncodeLdpX(26, 27, 31, 64));
  emit(EncodeLdpX(24, 25, 31, 48));
  emit(EncodeLdpX(22, 23, 31, 32));
  emit(EncodeLdpX(20, 21, 31, 16));
  emit(EncodeLdpX(18, 19, 31, 0));
  emit(EncodeLdrX(30, 31, 96));
  emit(0x91000000u | (256u << 10) | (31u << 5) | 31u);  // add sp, sp, #256
  emit(0xD65F03C0u);                                     // ret

  const size_t code_size = code.size() * sizeof(uint32_t);
  uint8_t* code_ptr = nullptr;
  uint8_t* code_rw_ptr = nullptr;
  size_t mapped_size = 0;
  bool dual_mapped = false;
  if (!AllocateNativeCode(code_size, &code_ptr, &code_rw_ptr, &mapped_size,
                          &dual_mapped, error)) {
    return false;
  }
#if defined(__ANDROID__)
  {
    uintptr_t nb = reinterpret_cast<uintptr_t>(code_ptr);
    uintptr_t ne = nb + mapped_size;
    for (const auto& kv : native_blocks_) {
      if (kv.first == guest_pc) continue;
      const NativeBlock& ob = kv.second;
      uintptr_t ob_b = reinterpret_cast<uintptr_t>(ob.code);
      uintptr_t ob_e = ob_b + ob.code_size;
      if (nb < ob_e && ob_b < ne) {
        __android_log_print(ANDROID_LOG_ERROR, "DexVmJit",
            "LIVE-OVERLAP tid=%d new_pc=%llx new=[%llx,%llx) new_cs=%zx old_pc=%llx old=[%llx,%llx) old_cs=%zx chunks=%zu",
            gettid(), (unsigned long long)guest_pc,
            (unsigned long long)nb, (unsigned long long)ne, code_size,
            (unsigned long long)kv.first,
            (unsigned long long)ob_b, (unsigned long long)ob_e, ob.code_size,
            native_code_chunks_.size());
      }
    }
  }
#endif
  std::memcpy(code_rw_ptr, code.data(), code_size);
  __builtin___clear_cache(reinterpret_cast<char*>(code_rw_ptr),
                          reinterpret_cast<char*>(code_rw_ptr) + code_size);
  if (!dual_mapped &&
      ::mprotect(code_ptr, mapped_size, PROT_READ | PROT_EXEC) != 0) {
    ::munmap(code_ptr, mapped_size);
    if (error != nullptr) *error = "nativevm: JIT code mprotect failed";
    return false;
  }
  auto invalidate_chain_cache = [&](const A64JitBlockMeta* meta) {
    for (ChainCacheEntry& entry : chain_cache_) {
      if (entry.meta == meta) {
        entry.key = 0;
        entry.meta = nullptr;
        entry.entry = 0;
      }
    }
  };
  auto existing = native_blocks_.find(guest_pc);
  if (existing != native_blocks_.end() && existing->second.code != nullptr) {
    invalidate_chain_cache(&existing->second.meta);
    if (!existing->second.dual_mapped) {
      ::munmap(existing->second.code, existing->second.code_size);
    }
    A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    native_blocks_.erase(existing);
    ++native_block_table_epoch_;
    std::erase(native_block_order_, guest_pc);
  }
  while (native_blocks_.size() >= kNativeBlockLimit &&
         !native_block_order_.empty()) {
    const uint64_t oldest = native_block_order_.front();
    native_block_order_.pop_front();
    auto evicted = native_blocks_.find(oldest);
    if (evicted == native_blocks_.end()) continue;
    invalidate_chain_cache(&evicted->second.meta);
    if (evicted->second.code != nullptr) {
      if (!evicted->second.dual_mapped) {
        ::munmap(evicted->second.code, evicted->second.code_size);
      }
      A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    }
    native_blocks_.erase(evicted);
    ++native_block_table_epoch_;
  }
  NativeBlock block;
  block.code = code_ptr;
  block.code_rw = code_rw_ptr;
  block.code_size = mapped_size;
  block.dual_mapped = dual_mapped;
  block.code_epoch = address_space_.CodeEpoch();
  block.uses_fp_or_vector = uses_fp_or_vector;
  block.instruction_count = guest_instructions.size();
  block.native_instruction_count =
      guest_instructions.size() - (runtime_boundary ? 1u : 0u);
  block.runtime_boundary = runtime_boundary;
  block.guest_code_offset = guest_code_start;
  block.guest_code_size = guest_code_end - guest_code_start;
  for (NativeInstructionLocation& location : instruction_locations) {
    location.code_offset -= static_cast<uint32_t>(guest_code_start);
  }
  block.instructions = std::move(instruction_locations);
  block.chain_entry_offset = chain_entry_index * sizeof(uint32_t);
  block.meta.code_begin =
      reinterpret_cast<uintptr_t>(code_ptr + block.guest_code_offset);
  block.meta.code_end = block.meta.code_begin + block.guest_code_size;
  block.meta.instructions = block.instructions.data();
  block.meta.instruction_count = block.instructions.size();
  block.meta.block_pc = guest_pc;
  auto inserted = native_blocks_.insert_or_assign(guest_pc, std::move(block));
  if (!inserted.first->second.uses_fp_or_vector) {
    const uint64_t key = guest_pc;
    const size_t index =
        static_cast<size_t>((key ^ (key >> 8))) & (kChainCacheSize - 1);
    ChainCacheEntry& slot = chain_cache_[index];
    slot.key = key;
    slot.meta = &inserted.first->second.meta;
    slot.entry = reinterpret_cast<uintptr_t>(
        inserted.first->second.code +
        inserted.first->second.chain_entry_offset);
  }
  ++native_block_table_epoch_;
  native_block_order_.push_back(guest_pc);
  A64JitBlockCountStorage().fetch_add(1, std::memory_order_relaxed);
  return true;
#endif
}

namespace {
struct NativeBlockTraceEntry {
  uint64_t entry = 0;
  uint64_t exit = 0;
  uint32_t terminator = 0;
};
constexpr size_t kNativeBlockTraceCapacity = 512;
thread_local NativeBlockTraceEntry g_native_block_trace[kNativeBlockTraceCapacity];
thread_local size_t g_native_block_trace_count = 0;
}  // namespace

void RecordNativeBlockTrace(uint64_t entry_pc, uint64_t exit_pc,
                            uint32_t terminator) {
  NativeBlockTraceEntry& slot =
      g_native_block_trace[g_native_block_trace_count % kNativeBlockTraceCapacity];
  slot.entry = entry_pc;
  slot.exit = exit_pc;
  slot.terminator = terminator;
  ++g_native_block_trace_count;
}

std::string NativeBlockTraceString() {
  const size_t count = std::min<size_t>(g_native_block_trace_count, kNativeBlockTraceCapacity);
  const size_t start = g_native_block_trace_count - count;
  std::string text;
  for (size_t i = 0; i < count; ++i) {
    const NativeBlockTraceEntry& slot =
        g_native_block_trace[(start + i) % kNativeBlockTraceCapacity];
    char item[96];
    std::snprintf(item, sizeof(item), " %llx:%08x>%llx",
                  static_cast<unsigned long long>(slot.entry),
                  slot.terminator,
                  static_cast<unsigned long long>(slot.exit));
    text += item;
    if ((i + 1) % 32 == 0) text += "\n";
  }
  return text;
}

A64Cpu::BlockRunResult A64Cpu::TryExecuteNativeBlock(size_t* executed,
                                                    std::string* error) {
  if (executed == nullptr) return BlockRunResult::kNotApplicable;
  *executed = 0;
  if (!A64JitEnabled()) return BlockRunResult::kNotApplicable;
#if !defined(__aarch64__)
  return BlockRunResult::kNotApplicable;
#else
  const uint64_t guest_pc = context_.pc;
  // Boundary callbacks may dispatch Guest signals and re-enter Call(), which can
  // purge/rebuild this CPU's code cache. Complete them before taking any block
  // iterator or raw code pointer.
  if (boundary_check_ &&
      !boundary_check_(boundary_check_ctx_, *this, error)) {
    return BlockRunResult::kNotApplicable;
  }
  if (PollCancellation()) return BlockRunResult::kNotApplicable;
  const uint64_t code_epoch = address_space_.CodeEpoch();
  if (native_code_epoch_ != code_epoch) {
    PurgeNativeBlocks();
    native_code_epoch_ = code_epoch;
  }
  auto& cache_slot =
      native_block_cache_[(guest_pc >> 2) & (kNativeBlockCacheSize - 1)];
  NativeBlock* block = nullptr;
  if (cache_slot.epoch == native_block_table_epoch_ &&
      cache_slot.pc == guest_pc && cache_slot.block != nullptr &&
      cache_slot.block->code_epoch == code_epoch) {
    block = cache_slot.block;
  } else {
    auto found = native_blocks_.find(guest_pc);
    if (found == native_blocks_.end() ||
        found->second.code_epoch != code_epoch) {
      // 命中已编译块时不需要再读 guest 指令判定边界；仅在未命中/失效时
      // 检查入口是否为 runtime boundary（boundary 指令永远不会被编译成块）。
      uint32_t entry_instruction = 0;
      if (!address_space_.ReadU32(guest_pc, &entry_instruction)) {
        return BlockRunResult::kNotApplicable;
      }
      if (IsNativeRuntimeBoundary(entry_instruction)) {
        A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
        return BlockRunResult::kRuntimeBoundary;
      }
      // 入口指令本身不被 JIT 支持时直接回退，避免每次执行都进入
      // CompileNativeBlock 生成错误串并失败；由解码块缓存批量执行。
      if (!IsNativeCompilableInstruction(entry_instruction)) {
        A64JitFallbackStorage().fetch_add(1, std::memory_order_relaxed);
        RecordUnsupportedInstruction(entry_instruction);
        A64JitUnsupportedPcStorage().store(guest_pc,
                                           std::memory_order_relaxed);
        A64JitUnsupportedInstructionStorage().store(
            entry_instruction, std::memory_order_relaxed);
        return BlockRunResult::kNotApplicable;
      }
      if (!CompileNativeBlock(guest_pc, 64, error)) {
        return BlockRunResult::kNotApplicable;
      }
      found = native_blocks_.find(guest_pc);
      if (found == native_blocks_.end()) {
        return BlockRunResult::kNotApplicable;
      }
    }
    block = &found->second;
    cache_slot.epoch = native_block_table_epoch_;
    cache_slot.pc = guest_pc;
    cache_slot.block = block;
  }
  if ((context_.fpcr & 0x1F00u) != 0) {
    for (const NativeInstructionLocation& location : block->instructions) {
      if (IsNativeTrappingVectorFpInstruction(location.instruction) ||
          IsNativeScalarFpInstruction(location.instruction)) {
        A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
        return BlockRunResult::kRuntimeBoundary;
      }
    }
  }
  auto entry = reinterpret_cast<void (*)(A64ThreadContext*)>(block->code);
  EnsureJitFaultHandlers();
  EnsureThreadSignalStack();
  NoteJitHandlerDrift();
  JitFaultScope fault_scope;
  fault_scope.previous = current_jit_fault_scope;
  fault_scope.cpu = this;
  fault_scope.code_begin =
      reinterpret_cast<uintptr_t>(block->code) +
      block->guest_code_offset;
  fault_scope.code_end = fault_scope.code_begin + block->guest_code_size;
  fault_scope.instructions = block->instructions.data();
  fault_scope.instruction_count = block->instructions.size();
  fault_scope.block_pc = guest_pc;
  fault_scope.host_frame = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
  fault_scope.guest_sp_entry = context_.sp;
  current_jit_fault_scope = &fault_scope;
  // The generated epilogue restores the host FPCR/FPSR on normal returns, but
  // a JIT fault unwinds with siglongjmp and bypasses that epilogue. Save and
  // restore them here so a fault cannot leave Guest FP control state armed on
  // the host thread.
  uint64_t host_fpcr = 0;
  uint64_t host_fpsr = 0;
  if (block->uses_fp_or_vector) {
    asm volatile("mrs %0, fpcr" : "=r"(host_fpcr) : : "memory");
    asm volatile("mrs %0, fpsr" : "=r"(host_fpsr) : : "memory");
  }
  const A64JitBlockMeta* previous_active_meta = context_.active_jit_meta;
  context_.active_jit_meta = &block->meta;
  const int recovered = sigsetjmp(fault_scope.jump, 0);
  if (recovered == 0) {
    // 正常返回时生成代码 epilogue 已恢复 host FPCR/FPSR，无需再次 msr。
    entry(&context_);
    context_.active_jit_meta = previous_active_meta;
    current_jit_fault_scope = fault_scope.previous;
  } else {
    context_.active_jit_meta = previous_active_meta;
    if (block->uses_fp_or_vector) {
      asm volatile("msr fpcr, %0" : : "r"(host_fpcr) : "memory");
      asm volatile("msr fpsr, %0" : : "r"(host_fpsr) : "memory");
    }
    current_jit_fault_scope = fault_scope.previous;
    fault_kind_ = fault_scope.fault_kind;
    fault_address_ = fault_scope.fault_address;
    if (fault_kind_ == A64FaultKind::kAlignment &&
        address_space_.Contains(fault_address_)) {
      fault_kind_ = A64FaultKind::kSegv;
    }
    context_.pc = fault_scope.guest_pc;
    if (error != nullptr) {
      *error = "nativevm: JIT fault signal=" +
               std::to_string(fault_scope.signal_number) + " pc=0x" + [&] {
                 char text[32];
                 std::snprintf(
                     text, sizeof(text), "%llx",
                     static_cast<unsigned long long>(fault_scope.guest_pc));
                 return std::string(text);
               }() + " address=0x" + [&] {
                 char text[32];
                 std::snprintf(
                     text, sizeof(text), "%llx",
                     static_cast<unsigned long long>(
                         fault_scope.fault_address));
                 return std::string(text);
               }();
    }
    return BlockRunResult::kFailed;
  }
  *executed = block->native_instruction_count;
  ++pending_jit_execs_;
  pending_jit_insns_ += block->native_instruction_count;
  if (block->runtime_boundary) {
    A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
    return BlockRunResult::kRuntimeBoundary;
  }
  return BlockRunResult::kExecuted;
#endif
}

// 供宿主诊断护栏（device_exam 的 CrashGuard）转交：护栏会整进程替换 SIGSEGV 等
// 处理器，若不把 JIT 故障交回 nativevm，guest 原生故障（空指针调用等）会被升级成
// 宿主进程崩溃。返回 1 = 已接管（成功路径 siglongjmp 不返回）；0 = 不在 JIT 作用域内。
extern "C" int DexVmTryHandleJitFault(int signal_number, siginfo_t* info,
                                      void* raw_context) {
#if defined(__aarch64__)
  JitFaultScope* scope = current_jit_fault_scope;
  TraceJitFaultSignal("guard-delegate scope", signal_number,
                      reinterpret_cast<uint64_t>(scope));
  __android_log_print(ANDROID_LOG_INFO, "DexVmJitFault",
                      "guard-delegate sig=%d scope=%p", signal_number,
                      (void*)scope);
  if (scope == nullptr || scope->faulted != 0) return 0;
  if (!TryRecoverJitFault(signal_number, info, raw_context, scope)) return 0;
  return 1;
#else
  (void)signal_number;
  (void)info;
  (void)raw_context;
  return 0;
#endif
}

// 供宿主诊断护栏查询：某个信号当前是否由 nativevm 的 JIT 故障处理器持有。护栏不能
// 覆盖它——覆盖之后 guest 原生故障再也转不成 guest fault，直接带走宿主进程。
// 供 guest 宿主线程入口安装备用信号栈：处理器带 SA_ONSTACK，没有备用栈的线程在
// 宿主栈耗尽时根本跑不起来处理器，同步故障会直接以默认动作结束进程（既没有
// "Fatal signal" 也没有 tombstone）。只在跑过 JIT 块的线程上装是不够的。
extern "C" void DexVmEnsureThreadSignalStack() {
#if defined(__aarch64__)
  EnsureThreadSignalStack();
#endif
}

extern "C" int DexVmOwnsSignalHandler(int signal_number) {
#if defined(__aarch64__)
  struct sigaction current = {};
  if (sigaction(signal_number, nullptr, &current) != 0) return 0;
  return current.sa_sigaction == HandleJitFault ? 1 : 0;
#else
  (void)signal_number;
  return 0;
#endif
}

// 供宿主诊断护栏写同一份异步信号安全轨迹（__android_log_print 在处理器里不可靠）。
extern "C" void DexVmJitFaultTrace(const char* text) {
#if defined(__aarch64__)
  TraceJitFaultText(text);
#else
  (void)text;
#endif
}

extern "C" uint64_t DexVmDiagResolveJitGuestPc(uint64_t host_pc, uint32_t* out_insn) {
#if defined(__aarch64__)
  JitFaultScope* scope = current_jit_fault_scope;
  if (scope == nullptr || scope->cpu == nullptr) return 0;
  const A64JitBlockMeta* active_meta = scope->cpu->context().active_jit_meta;
  if (active_meta != nullptr) {
    uint32_t insn = 0;
    uint64_t pc = ResolveJitGuestPcFrom(
        active_meta->instructions, active_meta->instruction_count,
        active_meta->code_begin, active_meta->code_end, active_meta->block_pc,
        host_pc, &insn);
    if (out_insn != nullptr) *out_insn = insn;
    return pc;
  }
  uint32_t insn = 0;
  uint64_t pc = ResolveJitGuestPcFrom(
      scope->instructions, scope->instruction_count, scope->code_begin,
      scope->code_end, scope->block_pc, host_pc, &insn);
  if (out_insn != nullptr) *out_insn = insn;
  return pc;
#else
  (void)host_pc; (void)out_insn; return 0;
#endif
}

} // namespace dexvm::nativevm
