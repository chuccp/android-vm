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
#include <atomic>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <unistd.h>
#endif
#if defined(__aarch64__) && defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__aarch64__) && defined(__linux__)
#include <sys/auxv.h>
#endif

#include "nativevm/native_types.h"


namespace nestvm::nativevm {
using namespace a64_internal;
uint64_t g_debug_nojit_begin = 0;
uint64_t g_debug_nojit_end = 0;
uint64_t g_probe_gray_raster = 0;
uint64_t g_probe_map_scale = 0;
uint64_t g_probe_map_affine = 0;
uint64_t g_probe_map_trans = 0;
static int g_probe_gray_n = 0;
static int g_probe_map_n = 0;
static uint64_t g_probe_last_scale_dst = 0;
static int g_probe_last_scale_count = 0;
namespace {

#if defined(__ANDROID__)
bool JitOverlapCheckEnabled() {
  static std::atomic<int> cached{-1};
  int v = cached.load(std::memory_order_relaxed);
  if (v < 0) {
    char buf[PROP_VALUE_MAX] = {};
    v = (__system_property_get("debug.nestvm.jitcheck", buf) > 0 &&
         std::strcmp(buf, "1") == 0) ? 1 : 0;
    cached.store(v, std::memory_order_relaxed);
  }
  return v == 1;
}
#endif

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
  int guest_x18_host_reg = -1;
  // 连续块链式执行时，故障恢复与统计需要针对「当前正在执行的块」。
  volatile sig_atomic_t restore_host_fp = 0;
  volatile uint64_t saved_host_fpcr = 0;
  volatile uint64_t saved_host_fpsr = 0;
  volatile uint64_t completed_blocks = 0;
  volatile uint64_t completed_ops = 0;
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
  const int guest_x18_host_reg = scope->guest_x18_host_reg;
#if defined(__APPLE__)
  const auto& state = context->uc_mcontext->__ss;
  for (int index = 0; index <= 17; ++index) {
    if (index == guest_x18_host_reg) continue;
    guest.x[index] = state.__x[index];
  }
  // Host x18 is the JIT frame pointer while executing native code. A block
  // that references guest x18 keeps it in a dedicated host GPR (never in host
  // x18) and writes it back through the epilogue; on a fault unwind recover it
  // from that register and leave the displaced guest register untouched.
  for (int index = 19; index <= 28; ++index) {
    if (index == guest_x18_host_reg) continue;
    guest.x[index] = state.__x[index];
  }
  if (guest_x18_host_reg >= 0 && guest_x18_host_reg <= 28) {
    guest.x[18] = state.__x[guest_x18_host_reg];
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
    if (index == guest_x18_host_reg) continue;
    guest.x[index] = state.regs[index];
  }
  for (int index = 19; index <= 28; ++index) {
    if (index == guest_x18_host_reg) continue;
    guest.x[index] = state.regs[index];
  }
  if (guest_x18_host_reg >= 0 && guest_x18_host_reg <= 28) {
    guest.x[18] = state.regs[guest_x18_host_reg];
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
    __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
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
#if defined(__aarch64__)
  // 链式执行时 x18 指向当前 JIT 帧；帧槽 208 保存链内当前块 meta 指针
  // （C++ 直接进入块时 prologue 清零，回退到 context_.active_jit_meta）。
  {
    const uint64_t frame = static_cast<uint64_t>(context->uc_mcontext.regs[18]);
    if (frame != 0) {
      const auto* frame_meta = reinterpret_cast<const A64JitBlockMeta*>(
          reinterpret_cast<const uint64_t*>(frame)[208 / sizeof(uint64_t)]);
      if (frame_meta != nullptr) active_meta = frame_meta;
    }
  }
#endif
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
    __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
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
  __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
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
  __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
                      "enter sig=%d scope=%p addr=%p", signal_number,
                      (void*)scope,
                      info != nullptr ? info->si_addr : nullptr);
  if (signal_number == SIGILL) {
    auto* c = static_cast<ucontext_t*>(raw_context);
    __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
                        "sig=ILL scope=%p host_pc=0x%llx", (void*)scope,
                        (unsigned long long)JitHostPc(c));
  }
  if (scope == nullptr || scope->faulted != 0) {
    uint64_t f_pc = 0, f_lr = 0, f_sp = 0, f_x29 = 0, f_x0 = 0;
    if (raw_context != nullptr) {
      auto* fc = static_cast<const ucontext_t*>(raw_context);
      f_pc = JitHostPc(fc);
#if defined(__aarch64__)
      f_lr = static_cast<uint64_t>(fc->uc_mcontext.regs[30]);
      f_x29 = static_cast<uint64_t>(fc->uc_mcontext.regs[29]);
      f_x0 = static_cast<uint64_t>(fc->uc_mcontext.regs[0]);
      f_sp = static_cast<uint64_t>(fc->uc_mcontext.sp);
#endif
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
                        "forward-early sig=%d scope=%p pc=0x%llx lr=0x%llx sp=0x%llx x29=0x%llx x0=0x%llx addr=%p",
                        signal_number, (void*)scope,
                        (unsigned long long)f_pc, (unsigned long long)f_lr,
                        (unsigned long long)f_sp, (unsigned long long)f_x29,
                        (unsigned long long)f_x0,
                        info != nullptr ? info->si_addr : nullptr);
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
  struct SignalStackHolder {
    char* data = nullptr;
    ~SignalStackHolder() { delete[] data; }
  };
  static thread_local bool installed = false;
  if (installed) return;
  static thread_local SignalStackHolder altstack;
  if (altstack.data == nullptr) altstack.data = new char[64 * 1024];
  stack_t ss{};
  ss.ss_sp = altstack.data;
  ss.ss_size = 64 * 1024;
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
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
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
        "/data/user/0/com.nestvm.host/files/jit-fault.log",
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
    __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
                        "sigchain AddSpecialSignalHandlerFn=%p",
                        reinterpret_cast<void*>(add_special));
    for (size_t index = 0; index < kHostJitFaultSignals.size(); ++index) {
      const int signal_number = kHostJitFaultSignals[index];
      const int rc = sigaction(signal_number, &action,
                               &previous_jit_fault_actions[index]);
      struct sigaction verify = {};
      sigaction(signal_number, nullptr, &verify);
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmJitFault",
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
        __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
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
  // 标量 FP 指令（含浮点->整数转换）统一由宿主 AArch64 原生执行：宿主指令
  // 与 A64 架构语义（饱和、NaN->0、FPSR 累计标志、舍入模式）一致，且块的
  // prologue/epilogue 已保存/恢复 guest FPCR/FPSR；不再把高频的 FCVT*S/Z
  // 退回解释器而造成每个转换一次块边界往返。
  return (instruction & 0x5F000000u) == 0x1E000000u;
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

bool IsNativeGeneralVectorFpInstruction(uint32_t instruction) {
  // AArch64 宿主与 guest 同构：寄存器型 SIMD/FP 指令可直接由宿主执行。
  // 排除需要 GPR 字段分类/重写（guest x18 别名）的向量-通用寄存器传输。
  if ((instruction & 0x80000000u) != 0 ||
      (instruction & 0x0E000000u) != 0x0E000000u) {
    return false;
  }
  const uint32_t op = instruction & 0xBFE0FC00u;
  if (op == 0x0E000C00u ||  // DUP (general)
      op == 0x0E001C00u ||  // MOV/INS (general)
      op == 0x0E003C00u ||  // UMOV/MOV (vector element -> general)
      op == 0x0E002C00u) {  // SMOV
    return false;
  }
  return true;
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

inline size_t NativeBlockCacheSlot(uint64_t pc) {
  constexpr uint32_t bits = 14;  // 2^14 == A64Cpu::kNativeBlockCacheSize
  const uint32_t hash =
      static_cast<uint32_t>(pc >> 2) * 2654435761u;
  return static_cast<size_t>(hash >> (32 - bits));
}

bool IsNativeRuntimeBoundary(uint32_t instruction) {
  const bool literal_load =
      (instruction & 0x3B000000u) == 0x18000000u;
  const uint32_t vector_class = instruction & 0x0E000000u;
  if (!literal_load && !IsNativeIntegerVectorInstruction(instruction) &&
      !IsNativeSafeVectorFpInstruction(instruction) &&
      !IsNativeGeneralVectorFpInstruction(instruction) &&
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
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7420u ||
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

// 指令中真实承载通用寄存器编号的 5-bit 字段（Rd/Rn/Rm/Ra/Rt）位置。
// 仅把这些字段里的 guest x18 重写到宿主别名寄存器，不能动立即数/操作码
// 位段——它们有时恰好也等于 18。
struct NativeGprPlan {
  uint8_t shifts[8] = {};
  uint8_t count = 0;

  void Add(int shift) {
    if (count < sizeof(shifts)) shifts[count++] = static_cast<uint8_t>(shift);
  }
  uint32_t Field(uint32_t instruction, int shift) const {
    return (instruction >> shift) & 0x1Fu;
  }
  bool AnyFieldIs18(uint32_t instruction) const {
    for (uint8_t i = 0; i < count; ++i) {
      if (Field(instruction, shifts[i]) == 18) return true;
    }
    return false;
  }
};

bool ClassifyNativeInstructionGprFields(uint32_t instruction,
                                        NativeGprPlan* plan) {
  if (plan == nullptr) return false;
  *plan = NativeGprPlan{};
  if (IsNativeNoOpInstruction(instruction)) return true;
  const bool pc_relative_address =
      (instruction & 0x1F000000u) == 0x10000000u;
  const bool literal_load =
      (instruction & 0x3B000000u) == 0x18000000u;
  if (pc_relative_address) {
    plan->Add(0);  // Rd
    return true;
  }
  if (literal_load) {
    const unsigned opc = instruction >> 30;
    if (opc == 3u) return false;
    // SIMD&FP literal load 的 Rt 字段是 V 寄存器，不是 GPR。
    if ((instruction & 0x04000000u) == 0) plan->Add(0);  // Rt
    return true;
  }
  if (IsNativeSystemRegisterInstruction(instruction)) {
    plan->Add(0);  // Rt
    return true;
  }
  if (IsNativeTerminator(instruction)) {
    const bool branch_register =
        (instruction & 0xFFFFFC1Fu) == 0xD65F0000u ||
        (instruction & 0xFFFFFC1Fu) == 0xD61F0000u ||
        (instruction & 0xFFFFFC1Fu) == 0xD63F0000u;
    if (branch_register) {
      plan->Add(5);  // Rn
    } else if ((instruction & 0x7E000000u) == 0x34000000u ||
               (instruction & 0x7E000000u) == 0x36000000u) {
      plan->Add(0);  // Rt
    }
    return true;
  }
  const uint32_t vector_data = (instruction & 0x04000000u) != 0;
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
  const bool load_store_atomic =
      (instruction & 0x3F000000u) == 0x08000000u ||
      (instruction & 0x3B200C00u) == 0x38200000u;
  const bool scalar_fp = IsNativeScalarFpInstruction(instruction);
  const bool integer_vector = IsNativeIntegerVectorInstruction(instruction);
  const bool safe_vector_fp = IsNativeSafeVectorFpInstruction(instruction);
  const bool general_vector_fp =
      IsNativeGeneralVectorFpInstruction(instruction);
  const bool crypto = IsNativeCryptoInstruction(instruction);
  const bool vector_memory = (instruction & 0x0E000000u) == 0x0C000000u;

  bool matched = false;
  if (add_sub_immediate) {
    plan->Add(0);  // Rd
    plan->Add(5);  // Rn
    matched = true;
  }
  if (add_sub_shifted || add_sub_carry || logical_shifted) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    matched = true;
  }
  if (conditional_compare) {
    plan->Add(5);  // Rn
    // Bit 11 selects immediate form (imm5 in bits 20..16); only the register
    // form names Rm in bits 20..16.
    if ((instruction & 0x00000800u) == 0) plan->Add(16);
    matched = true;
  }
  if (conditional_select) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    matched = true;
  }
  if (multiply_add || long_multiply) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    plan->Add(10);  // Ra
    matched = true;
  }
  if (high_multiply || divide || variable_shift || crc) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    matched = true;
  }
  if (extract) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    matched = true;
  }
  if (logical_immediate || bitfield || one_source || sign_extend_word) {
    plan->Add(0);  // Rd
    plan->Add(5);  // Rn
    matched = true;
  }
  if (move_wide) {
    plan->Add(0);  // Rd
    matched = true;
  }
  if (scalar_memory) {
    if (scalar_pair) {
      plan->Add(5);  // Rn
      if (!vector_data) {
        plan->Add(0);   // Rt
        plan->Add(10);  // Rt2
      }
    } else if (scalar_unsigned || scalar_unscaled) {
      plan->Add(5);  // Rn
      if (!vector_data) plan->Add(0);  // Rt
    } else if (scalar_register) {
      plan->Add(5);   // Rn
      plan->Add(16);  // Rm
      if (!vector_data) plan->Add(0);  // Rt
    }
    matched = true;
  }
  if (load_store_atomic) {
    // 独占访存 / acquire-release / LSE 原子：字段与普通访存一致，
    // Rt(bits 0)、Rn(bits 5)、Rt2(bits 10)、Rs(bits 16) 均可映射 guest GPR。
    // 这些指令在 ARM64 宿主上与 guest 同构，JIT 直接发射即可，避免逐条
    // 回退到 C++ interpreter（自旋锁/引用计数热路径会因此损失数十倍性能）。
    plan->Add(0);   // Rt
    plan->Add(5);   // Rn
    plan->Add(10);  // Rt2 / LSE reserved(0/31)
    plan->Add(16);  // Rs
    matched = true;
  }
  if (scalar_fp) {
    const uint32_t fp_base = instruction & 0xFFFFFC00u;
    if (fp_base == 0x1E260000u || fp_base == 0x9E660000u) {
      plan->Add(0);  // FMOV Wd/Xd, Sn/Dn: Rd
    } else if (fp_base == 0x1E270000u || fp_base == 0x9E670000u) {
      plan->Add(5);  // FMOV Sd/Dd, Wn/Xn: Rn
    } else if ((instruction & 0x7F3E7C00u) == 0x1E220000u &&
               (instruction & 0x00008000u) == 0) {
      plan->Add(5);  // SCVTF/UCVTF scalar integer -> FP: Rn
    } else if (IsNativeScalarFpToIntegerInstruction(instruction)) {
      plan->Add(0);  // FCVT* S/D -> W/X: 只有 Rd 是通用寄存器
    } else if ((instruction & 0xFFFFFC00u) == 0x1E7E0000u) {
      plan->Add(0);  // FJCVTZS Wd, Dn: 只有 Rd 是通用寄存器
    } else {
      // 其余标量 FP 编码只操作 FP 寄存器，不引用 GPR；此前用通用位段
      // 检查 guest x18 会把 opcode 位误判为 GPR18 而退回 fallback。
    }
    matched = true;
  }
  if (integer_vector) {
    if ((instruction & 0xBFE0FC00u) == 0x0E000C00u) {
      plan->Add(5);  // DUP (general): Rn
    }
    const uint32_t move_lane = instruction & 0x3FE0FC00u;
    if (move_lane == 0x0E003C00u || move_lane == 0x0E002C00u) {
      plan->Add(0);  // UMOV/SMOV/MOV vector element -> GPR: Rd
    }
    matched = true;
  }
  if (safe_vector_fp || general_vector_fp || crypto) {
    matched = true;
  }
  if (vector_memory) {
    plan->Add(5);  // base address Rn
    matched = true;
  }
  return matched;
}

uint32_t NativeInstructionGprUsageMask(uint32_t instruction) {
  NativeGprPlan plan;
  if (!ClassifyNativeInstructionGprFields(instruction, &plan)) return 0;
  uint32_t mask = 0;
  for (uint8_t i = 0; i < plan.count; ++i) {
    const uint32_t reg = plan.Field(instruction, plan.shifts[i]);
    if (reg < 31) mask |= (1u << reg);
  }
  return mask;
}

uint32_t RewriteNativeInstructionGprs(uint32_t instruction, int alias) {
  if (alias < 0) return instruction;
  NativeGprPlan plan;
  if (!ClassifyNativeInstructionGprFields(instruction, &plan)) return instruction;
  for (uint8_t i = 0; i < plan.count; ++i) {
    const int shift = plan.shifts[i];
    if (plan.Field(instruction, shift) == 18) {
      instruction = (instruction & ~(0x1Fu << shift)) |
                    (static_cast<uint32_t>(alias) << shift);
    }
  }
  return instruction;
}

} // namespace


namespace {
size_t ChainCacheIndex(uint64_t key) {
  // 必须与 A64Cpu::kChainCacheSize(65536) 及生成链式出口的 ubfx 位宽一致。
  return static_cast<size_t>(((key ^ (key >> 15)) >> 2)) & 65535u;
}
constexpr size_t kFallbackHistogramSlots = 2048;
struct FallbackHistogramEntry {
  std::atomic<uint32_t> key{0};
  std::atomic<uint64_t> count{0};
};
FallbackHistogramEntry g_fallback_histogram[kFallbackHistogramSlots];
FallbackHistogramEntry g_boundary_histogram[kFallbackHistogramSlots];

void RecordBoundaryInstruction(uint32_t instruction) {
  if (instruction == 0) return;
  size_t index = ((static_cast<uint64_t>(instruction) * 2654435761ull) >>
                  (64 - 11)) & (kFallbackHistogramSlots - 1);
  for (size_t probe = 0; probe < 4; ++probe) {
    auto& entry = g_boundary_histogram[(index + probe) &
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

std::string A64JitBoundaryTopString() {
  struct Pair { uint64_t count; uint32_t key; };
  std::vector<Pair> entries;
  entries.reserve(64);
  for (const auto& entry : g_boundary_histogram) {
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
  NativeGprPlan plan;
  return ClassifyNativeInstructionGprFields(instruction, &plan);
}

bool A64Cpu::GrowDualMappedChunk(size_t size, uint8_t** code,
                                  uint8_t** code_rw, std::string* error) {
#if defined(__linux__) && defined(SYS_memfd_create)
  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  const size_t chunk_size =
      std::max<size_t>(8 * 1024 * 1024,
                       ((size + page_size - 1) / page_size) * page_size);
  const int fd = static_cast<int>(
      ::syscall(SYS_memfd_create, "nestvm-jit", 1 /* MFD_CLOEXEC */));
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
        ::syscall(SYS_memfd_create, "nestvm-jit", 1 /* MFD_CLOEXEC */));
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

void A64Cpu::ReleaseNativeCodeExtent(uint8_t* code, size_t size) {
  if (code == nullptr || size == 0) return;
  for (JitCodeChunk& chunk : native_code_chunks_) {
    const uintptr_t begin = reinterpret_cast<uintptr_t>(chunk.rx);
    const uintptr_t end = begin + chunk.size;
    const uintptr_t address = reinterpret_cast<uintptr_t>(code);
    if (address < begin || address >= end) continue;
    const size_t offset = static_cast<size_t>(address - begin);
    auto it = chunk.free_extents.begin();
    while (it != chunk.free_extents.end() && it->first < offset) ++it;
    it = chunk.free_extents.insert(it, {offset, size});
    // 合并相邻空闲区间，避免变长块反复淘汰后碎片化。
    if (it != chunk.free_extents.begin()) {
      auto prev = it - 1;
      if (prev->first + prev->second == it->first) {
        prev->second += it->second;
        it = chunk.free_extents.erase(it);
        it = prev;
      }
    }
    auto next = it + 1;
    if (next != chunk.free_extents.end() &&
        it->first + it->second == next->first) {
      it->second += next->second;
      chunk.free_extents.erase(next);
    }
    return;
  }
  if (size != 0) ::munmap(code, size);
}

bool A64Cpu::EvictOldestNativeBlockForSpace(size_t aligned_size) {
  while (!native_block_order_.empty()) {
    const auto [oldest_pc, oldest_id] = native_block_order_.front();
    native_block_order_.pop_front();
    auto evicted = native_blocks_.find(oldest_pc);
    if (evicted == native_blocks_.end() ||
        evicted->second.compile_id != oldest_id) {
      continue;
    }
    const uint64_t key = evicted->second.meta.chain_key;
    const size_t index = ChainCacheIndex(key);
    ChainCacheEntry& entry = chain_cache_[index];
    if (entry.meta == &evicted->second.meta) {
      entry.key = 0;
      entry.meta = nullptr;
      entry.entry = 0;
    }
    ReleaseNativeCodeExtent(evicted->second.code, evicted->second.code_size);
    A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    native_blocks_.erase(evicted);
    ++native_block_table_epoch_;
    for (JitCodeChunk& chunk : native_code_chunks_) {
      for (const auto& extent : chunk.free_extents) {
        if (extent.second >= aligned_size) return true;
      }
    }
  }
  return false;
}

bool A64Cpu::AllocateNativeCode(size_t code_size, uint8_t** code,
                                uint8_t** code_rw, size_t* mapped_size,
                                bool* dual_mapped, std::string* error) {
  const size_t aligned_size =
      std::max<size_t>(64, (code_size + 63) & ~size_t{63});
  for (int attempt = 0; attempt < 4; ++attempt) {
    // 1) 复用已淘汰块释放出的空闲区间，避免频繁整块清空 JIT 缓存。
    for (JitCodeChunk& chunk : native_code_chunks_) {
      for (auto it = chunk.free_extents.begin();
           it != chunk.free_extents.end(); ++it) {
        if (it->second < aligned_size) continue;
        const size_t offset = it->first;
        if (it->second == aligned_size) {
          chunk.free_extents.erase(it);
        } else {
          it->first += aligned_size;
          it->second -= aligned_size;
        }
        *code = chunk.rx + offset;
        *code_rw = chunk.rw + offset;
        *mapped_size = aligned_size;
        *dual_mapped = true;
        return true;
      }
    }
    // 2) 在各代码页尾部顺序分配。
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
    constexpr size_t kMaxJitCodeChunks = 8;
    if (native_code_chunks_.size() >= kMaxJitCodeChunks) {
      // 所有代码页已满：只淘汰最老的块并把它们的代码区间放回空闲表，
      // 取代过去一次性 PurgeNativeBlocks 清空全部热块与链缓存的做法。
      if (EvictOldestNativeBlockForSpace(aligned_size)) continue;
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

  // guest x18 是普通通用寄存器（AAPCS64 虽列为平台寄存器，手写汇编/加密
  // 代码仍可自由使用），但宿主 x18 被 JIT 固定用作帧指针。若块内引用了
  // guest x18，就为本块挑一个块内未使用的宿主 GPR 作为别名，在块入口从
  // 上下文装载 guest x18、块出口写回；块内所有 guest x18 操作数重写到该
  // 别名，宿主 x18 帧指针保持不变。
  uint32_t used_gpr_mask = 0;
  for (uint32_t instruction : guest_instructions) {
    used_gpr_mask |= NativeInstructionGprUsageMask(instruction);
  }
  int guest_x18_alias = -1;
  if ((used_gpr_mask & (1u << 18)) != 0) {
    static constexpr int kAliasCandidates[] = {
        19, 20, 21, 22, 23, 24, 25, 26, 27, 28,
        0,  1,  2,  3,  4,  5,  6,  7,  8,  9,
        10, 11, 12, 13, 14, 15, 16, 17};
    for (int candidate : kAliasCandidates) {
      if ((used_gpr_mask & (1u << candidate)) == 0) {
        guest_x18_alias = candidate;
        break;
      }
    }
    if (guest_x18_alias < 0) {
      if (error != nullptr) {
        *error = "nativevm: no free host register for guest x18";
      }
      return false;
    }
  }
  auto map_gpr = [&](int reg) {
    return reg == 18 ? guest_x18_alias : reg;
  };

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
  // 帧槽 224 保存链式跳转预算：连续链式执行若干块后强制回到 C++ 做
  // 边界/取消检查与统计，避免长时间脱离调度器。帧槽 232 缓存链缓存
  // 基址（线程内不变），避免每个链式块都用 movz/movk 重新拼 64 位地址。
  // 含 FP/向量状态的块也走同一内联链式出口，因此同样需要初始化这两个槽。
  emit(EncodeMovzX(2, 256, 0));
  emit(EncodeStrX(2, 18, 224));
  emit_mov_wide(29, reinterpret_cast<uint64_t>(&chain_cache_[0]));
  emit(EncodeStrX(29, 18, 232));
  emit(EncodeMovzX(2, 0, 0));
  emit(EncodeStrX(2, 18, 208));  // 帧槽 208：链内当前块 meta 指针（0=用 context 默认）
  // 帧槽 216 保存本块 epilogue 地址，供链式进入 FP 块时发现 guest FPCR
  // 陷阱位已置位后直接跳回当前块 epilogue 退出 C++（地址稍后回填）。
  const size_t epilogue_adr_index = code.size();
  emit(0);  // adr x2, <epilogue>
  emit(EncodeStrX(2, 18, 216));
  // 帧槽 248：链内宿主 FP/向量状态是否已装载（1=已装载 guest q/FPCR/FPSR）。
  emit(EncodeMovzX(2, uses_fp_or_vector ? 1 : 0, 0));
  emit(EncodeStrX(2, 18, 248));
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
    if (guest_x18_alias == reg) {
      emit(EncodeLdrX(reg, 30, 18 * 8));
      emit(EncodeLdrX(reg + 1, 30, (reg + 1) * 8));
    } else if (guest_x18_alias == reg + 1) {
      emit(EncodeLdrX(reg, 30, reg * 8));
      emit(EncodeLdrX(reg + 1, 30, 18 * 8));
    } else {
      emit(EncodeLdpX(reg, reg + 1, 30, reg * 8));
    }
  }
  // Host x18 holds the JIT frame pointer. Guest x18 lives in the block's
  // dedicated alias register when referenced, otherwise stays in the context.
  for (int reg = 19; reg <= 28; ++reg) {
    if (guest_x18_alias == reg) {
      emit(EncodeLdrX(reg, 30, 18 * 8));
    } else {
      emit(EncodeLdrX(reg, 30, reg * 8));
    }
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
  if (uses_fp_or_vector) {
    // FP/向量块的链式入口先看宿主 FP 状态是否已装载（帧槽 248）。
    // 从纯整数块链入时（flag=0）在此一次性保存宿主 q8-q15/FPCR/FPSR、装载
    // guest q0-q31/FPCR/FPSR 并置位；此后链内任意 FP/整数块混跑都保持
    // guest FP 状态常驻，不再重复整组载入。若 guest FPCR 陷阱位已置位，
    // 则不装载，直接跳回上一块 epilogue 返回 C++ 交给解释器逐条执行。
    emit(EncodeLdrX(29, 18, 248));
    const size_t fp_loaded_cbnz_index = code.size();
    emit(EncodeCbz(29, 0, true, true));  // cbnz x29, normal chain entry
    emit(EncodeStrX(30, 18, 208));       // 暂存入口地址（216 已被上一块占）
    emit(EncodeLdrX(29, 18, 104));       // x29 = context
    emit(EncodeLdrW(30, 29, kThreadFpcrOffset));
    // ubfx w30, w30, #8, #5  测试 guest FPCR 陷阱位
    emit(0x53000000u | (8u << 16) | (12u << 10) | (30u << 5) | 30u);
    const size_t fp_trap_abort_cbnz = code.size();
    emit(EncodeCbz(30, 0, true, true));  // cbnz w30 -> abort stub
    // 保存宿主 q8-q15 与 FPCR/FPSR 到当前帧（上一块可能是整数块，尚未保存）。
    emit(EncodeStpQ(8, 9, 18, 128));
    emit(EncodeStpQ(10, 11, 18, 144));
    emit(EncodeStpQ(12, 13, 18, 160));
    emit(EncodeStpQ(14, 15, 18, 176));
    emit(EncodeMrsX(0xDA20, 30));
    emit(EncodeStrW(30, 18, 192));
    emit(EncodeMrsX(0xDA21, 30));
    emit(EncodeStrW(30, 18, 196));
    emit(EncodeMovzX(30, 1, 0));
    emit(EncodeStrX(30, 18, 248));
    emit(EncodeLdrX(29, 18, 104));       // context
    emit(EncodeLdrW(30, 29, kThreadFpcrOffset));
    emit(EncodeMsrX(0xDA20, 30));
    emit(EncodeLdrW(30, 29, kThreadFpsrOffset));
    emit(EncodeMsrX(0xDA21, 30));
    for (int reg = 0; reg < 32; ++reg) {
      emit(EncodeLdrQ(reg, 29, kThreadVectorOffset + reg * 16));
    }
    emit(EncodeLdrX(30, 18, 208));       // 取回入口地址
    const size_t fp_skip_abort_branch = code.size();
    emit(EncodeB(0));                    // b normal chain entry (patched)
    const size_t fp_abort_insn_index = code.size();
    emit(EncodeLdrX(30, 18, 216));       // 当前块 epilogue
    emit(0xD61F03C0u);                   // br x30
    const size_t fp_normal_entry_index = code.size();
    code[fp_skip_abort_branch] = EncodeB(
        static_cast<int32_t>((fp_normal_entry_index -
                              fp_skip_abort_branch) * 4));
    code[fp_loaded_cbnz_index] = EncodeCbz(
        29, static_cast<int32_t>((fp_normal_entry_index -
                                  fp_loaded_cbnz_index) * 4),
        true, true);
    code[fp_trap_abort_cbnz] = EncodeCbz(
        30, static_cast<int32_t>((fp_abort_insn_index -
                                  fp_trap_abort_cbnz) * 4),
        true, true);
  }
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
        const int rt = map_gpr(static_cast<int>(instruction & 0x1Fu));
        const int64_t delta =
            SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
        target_pc = static_cast<uint64_t>(
            static_cast<int64_t>(instruction_pc) + delta);
        emit(EncodeCbz(rt, 0, width64, not_zero));
      } else {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const unsigned bit = static_cast<unsigned>(
            ((instruction >> 26) & 0x20u) | ((instruction >> 19) & 0x1Fu));
        const int rt = map_gpr(static_cast<int>(instruction & 0x1Fu));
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
      const int rt = map_gpr(static_cast<int>(instruction & 0x1Fu));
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
      emit_mov_wide(map_gpr(static_cast<int>(instruction & 0x1Fu)),
                    base + delta);
      continue;
    }
    if (literal_load) {
      const int raw_destination = static_cast<int>(instruction & 0x1Fu);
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
        emit(load | (29u << 5) | static_cast<uint32_t>(raw_destination));
        emit(EncodeLdrX(29, 18, 112));
      } else {
        const int destination = map_gpr(raw_destination);
        emit_mov_wide(destination, address);
        const uint32_t load = opc == 0 ? 0xB9400000u
                              : opc == 1 ? 0xF9400000u
                                         : 0xB9800000u;
        emit(load | (static_cast<uint32_t>(destination) << 5) |
             static_cast<uint32_t>(destination));
      }
      continue;
    }
    emit(RewriteNativeInstructionGprs(instruction, guest_x18_alias));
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
      const int rt = map_gpr(static_cast<int>(terminator & 0x1Fu));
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
      const int rt = map_gpr(static_cast<int>(terminator & 0x1Fu));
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
      const int source =
          map_gpr(static_cast<int>((terminator >> 5) & 0x1Fu));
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
            map_gpr(static_cast<int>(instruction & 0x1Fu)), offset, width64,
            not_zero);
      } else {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const unsigned bit = static_cast<unsigned>(
            ((instruction >> 26) & 0x20u) | ((instruction >> 19) & 0x1Fu));
        code[fixup.branch_index] = EncodeTbz(
            map_gpr(static_cast<int>(instruction & 0x1Fu)), bit, offset,
            not_zero);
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

  if (guest_x18_alias < 0) {
    // 公共链式出口：按目标 guest PC 查直接映射块缓存，命中则把目标块 meta
    // 指针写入帧槽 208（故障恢复用）后直接进入目标块指令体，省掉一轮 C++
    // 分派和整组寄存器 prologue/epilogue；预算耗尽/未命中落入 epilogue。
    // 全程不写 NZCV 以保留 guest 标志位。
    // 哈希：index = ((pc ^ (pc >> 15)) >> 2) & (kChainCacheSize-1)，
    // 对应生成指令为 eor(shifted) + ubfx，2 条指令完成。
    size_t fp_trap_guard_index = 0;
    if (uses_fp_or_vector) {
      // guest FPCR 陷阱位(0x1F00)置位时不得继续原生链式执行 FP 指令。
      emit(EncodeMrsX(0xDA20, 29));  // mrs x29, fpcr
      emit(0x53000000u | (8u << 16) | (12u << 10) | (29u << 5) | 30u);
      fp_trap_guard_index = code.size();
      emit(EncodeCbz(30, 0, true, true));
    }
    emit(EncodeLdrX(29, 18, 224));
    emit(EncodeSubXImm(29, 29, 1));
    emit(EncodeStrX(29, 18, 224));
    const size_t budget_cbz_index = code.size();
    emit(EncodeCbz(29, 0, true, false));
    emit(EncodeLdrX(29, 18, 200));  // guest.next pc (key)
    // eor x30, x29, x29, lsr #15  (shift type LSR = 0b01 at bit22)
    emit(0xCA000000u | (1u << 22) | (29u << 16) | (15u << 10) | (29u << 5) |
         30u);
    // ubfx x30, x30, #2, #16  (kChainCacheSize=65536 -> 16 bits)
    // 64-bit UBFM 基址 0xD3400000，imms = lsb + width - 1 = 17。
    emit(0xD3400000u | (2u << 16) | (17u << 10) | (30u << 5) | 30u);
    emit(EncodeLdrX(29, 18, 232));  // chain cache base
    emit(EncodeAddXShifted(29, 29, 30, 5));
    emit(EncodeStrX(29, 18, 208));  // 帧槽 208 暂存 slot 指针
    emit(EncodeLdrX(30, 29, 0));    // slot.key
    emit(EncodeLdrX(29, 18, 200));  // pc
    emit(EncodeEorX(30, 30, 29));
    const size_t key_cbnz_index = code.size();
    emit(EncodeCbz(30, 0, true, true));
    emit(EncodeLdrX(29, 18, 208));  // slot
    emit(EncodeLdrX(30, 29, 16));   // entry
    emit(EncodeLdrX(29, 29, 8));    // meta
    emit(EncodeStrX(29, 18, 208));  // 当前块 meta（覆盖 slot 指针）
    emit(0xD61F03C0u);  // br x30
    const size_t epilogue_index = code.size();
    code[budget_cbz_index] = EncodeCbz(
        29, static_cast<int32_t>((epilogue_index - budget_cbz_index) * 4), true,
        false);
    code[key_cbnz_index] = EncodeCbz(
        30, static_cast<int32_t>((epilogue_index - key_cbnz_index) * 4), true,
        true);
    if (fp_trap_guard_index != 0) {
      code[fp_trap_guard_index] = EncodeCbz(
          30, static_cast<int32_t>((epilogue_index - fp_trap_guard_index) * 4),
          true, true);
    }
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
    if (guest_x18_alias == reg) {
      emit(EncodeStrX(reg + 1, 30, (reg + 1) * 8));
      emit(EncodeStrX(reg, 30, 18 * 8));
    } else if (guest_x18_alias == reg + 1) {
      emit(EncodeStrX(reg, 30, reg * 8));
      emit(EncodeStrX(reg + 1, 30, 18 * 8));
    } else {
      emit(EncodeStpX(reg, reg + 1, 30, reg * 8));
    }
  }
  for (int reg = 19; reg <= 28; ++reg) {
    if (guest_x18_alias == reg) {
      emit(EncodeStrX(reg, 30, 18 * 8));
    } else {
      emit(EncodeStrX(reg, 30, reg * 8));
    }
  }
  emit(EncodeLdrX(29, 18, 112));
  emit(EncodeStrX(29, 30, 29 * 8));
  emit(EncodeLdrX(29, 18, 120));
  emit(EncodeStrX(29, 30, 30 * 8));
  emit(EncodeMrsX(0xDA10, 29));
  emit(EncodeLsrW(29, 29, 28));
  emit(EncodeStrW(29, 30, kThreadNzcvOffset));
  emit(EncodeLdrX(29, 18, 200));
  emit(EncodeStrX(29, 30, kThreadPcOffset));
  // 动态判断链内是否装载过 guest FP/向量状态（帧槽 248）。
  // x29 作为标志寄存器一直保持到恢复宿主 q 寄存器之前；仅用 w2 做临时。
  emit(EncodeLdrX(29, 18, 248));
  const size_t epilogue_fp_save_skip = code.size();
  emit(EncodeCbz(29, 0, true, false));
  for (int reg = 0; reg < 32; ++reg) {
    emit(EncodeStrQ(reg, 30, kThreadVectorOffset + reg * 16));
  }
  emit(EncodeMrsX(0xDA20, 2));
  emit(EncodeStrW(2, 30, kThreadFpcrOffset));
  emit(EncodeMrsX(0xDA21, 2));
  emit(EncodeStrW(2, 30, kThreadFpsrOffset));
  const size_t epilogue_hostfp_skip = code.size();
  code[epilogue_fp_save_skip] = EncodeCbz(
      29, static_cast<int32_t>((epilogue_hostfp_skip -
                                epilogue_fp_save_skip) * 4),
      true, false);
  emit(EncodeCbz(29, 0, true, false));
  emit(EncodeLdrW(2, 18, 192));
  emit(EncodeMsrX(0xDA20, 2));
  emit(EncodeLdrW(2, 18, 196));
  emit(EncodeMsrX(0xDA21, 2));
  const size_t epilogue_sp_restore_index = code.size();
  code[epilogue_hostfp_skip] = EncodeCbz(
      29, static_cast<int32_t>((epilogue_sp_restore_index -
                                epilogue_hostfp_skip) * 4),
      true, false);
  emit(0x91000000u | (18u << 5) | 31u);  // mov sp, x18
  const size_t epilogue_q_skip = code.size();
  emit(EncodeCbz(29, 0, true, false));
  emit(EncodeLdpQ(14, 15, 31, 176));
  emit(EncodeLdpQ(12, 13, 31, 160));
  emit(EncodeLdpQ(10, 11, 31, 144));
  emit(EncodeLdpQ(8, 9, 31, 128));
  const size_t epilogue_finish_index = code.size();
  code[epilogue_q_skip] = EncodeCbz(
      29, static_cast<int32_t>((epilogue_finish_index -
                                epilogue_q_skip) * 4),
      true, false);
  emit(EncodeLdpX(28, 29, 31, 80));
  emit(EncodeLdpX(26, 27, 31, 64));
  emit(EncodeLdpX(24, 25, 31, 48));
  emit(EncodeLdpX(22, 23, 31, 32));
  emit(EncodeLdpX(20, 21, 31, 16));
  emit(EncodeLdpX(18, 19, 31, 0));
  emit(EncodeLdrX(30, 31, 96));
  emit(0x91000000u | (256u << 10) | (31u << 5) | 31u);  // add sp, sp, #256
  emit(0xD65F03C0u);                                     // ret

  {
    // 回填 prologue 里 adr x2, <epilogue> 的 PC 相对偏移。
    const int64_t delta_bytes =
        static_cast<int64_t>(epilogue_finish_index - epilogue_adr_index) * 4;
    const uint32_t imm = static_cast<uint32_t>(delta_bytes) & 0x1FFFFFu;
    code[epilogue_adr_index] = 0x10000000u | ((imm & 3u) << 29) |
                               (((imm >> 2) & 0x7FFFFu) << 5) | 2u;
  }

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
  // 线上诊断：仅在 debug.nestvm.jitcheck=1 时全表校验代码区间重叠。
  // 之前每次编译都对 native_blocks_ 做 O(n) 扫描，在 4~5 万个块的热 native
  // 库路径上单次编译退化到百万级比较，实测占宿主总 CPU 约 25%+。
  if (JitOverlapCheckEnabled()) {
    uintptr_t nb = reinterpret_cast<uintptr_t>(code_ptr);
    uintptr_t ne = nb + mapped_size;
    for (const auto& kv : native_blocks_) {
      if (kv.first == guest_pc) continue;
      const NativeBlock& ob = kv.second;
      uintptr_t ob_b = reinterpret_cast<uintptr_t>(ob.code);
      uintptr_t ob_e = ob_b + ob.code_size;
      if (nb < ob_e && ob_b < ne) {
        __android_log_print(ANDROID_LOG_ERROR, "NestVmJit",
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
    // 每个块只可能插入以其 guest PC 哈希得到的唯一直接映射槽位，失效只需
    // 检查该槽位；此前逐项扫描整个 32K 链缓存，在淘汰期会退化成二次复杂度。
    const uint64_t key = meta->chain_key;
    const size_t index = ChainCacheIndex(key);
    ChainCacheEntry& entry = chain_cache_[index];
    if (entry.meta == meta) {
      entry.key = 0;
      entry.meta = nullptr;
      entry.entry = 0;
    }
  };
  auto existing = native_blocks_.find(guest_pc);
  if (existing != native_blocks_.end() && existing->second.code != nullptr) {
    invalidate_chain_cache(&existing->second.meta);
    ReleaseNativeCodeExtent(existing->second.code, existing->second.code_size);
    A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    native_blocks_.erase(existing);
    ++native_block_table_epoch_;
  }
  while (native_blocks_.size() >= kNativeBlockLimit &&
         !native_block_order_.empty()) {
    const auto [oldest_pc, oldest_id] = native_block_order_.front();
    native_block_order_.pop_front();
    auto evicted = native_blocks_.find(oldest_pc);
    if (evicted == native_blocks_.end() ||
        evicted->second.compile_id != oldest_id) {
      continue;
    }
    invalidate_chain_cache(&evicted->second.meta);
    ReleaseNativeCodeExtent(evicted->second.code, evicted->second.code_size);
    A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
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
  block.meta.guest_x18_host_reg = guest_x18_alias;
  block.meta.chain_key = guest_pc;
  const uint64_t compile_id = ++native_block_compile_seq_;
  auto inserted = native_blocks_.insert_or_assign(
      guest_pc, std::move(block));
  inserted.first->second.compile_id = compile_id;
  ++native_block_table_epoch_;
  native_block_order_.push_back({guest_pc, compile_id});
  A64JitBlockCountStorage().fetch_add(1, std::memory_order_relaxed);
  return true;
#endif
}

namespace {
// 跟踪开关用全局原子：每个 JIT 基本块都会检查它，不能走 TLS descriptor。
std::atomic<bool> g_block_trace_on{false};
thread_local uint64_t* g_block_trace = nullptr;
thread_local size_t g_block_trace_count = 0;
}
extern "C" void NestVmBlockTraceBegin() {
  if (g_block_trace == nullptr) g_block_trace = new uint64_t[4096];
  g_block_trace_on.store(true, std::memory_order_release);
  g_block_trace_count = 0;
}
extern "C" void NestVmBlockTraceEnd() {
  g_block_trace_on.store(false, std::memory_order_release);
  g_block_trace_count = 0;
}
extern "C" void NestVmBlockTraceDump() {
  g_block_trace_on.store(false, std::memory_order_release);
#if defined(__ANDROID__)
  if (g_block_trace == nullptr) return;
  char line[512];
  size_t count = g_block_trace_count;
  size_t start = count > 512 ? count - 512 : 0;
  size_t i = start;
  while (i < count) {
    size_t at = 0;
    for (size_t k = 0; k < 12 && i < count; ++k, ++i) {
      int n = std::snprintf(line + at, sizeof(line) - at, "%s%llx",
                            k == 0 ? "" : " ",
                            static_cast<unsigned long long>(g_block_trace[i]));
      if (n > 0) at += static_cast<size_t>(n);
      if (at + 40 >= sizeof(line)) break;
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmBlk", "%s", line);
  }
#endif
  g_block_trace_count = 0;
}
inline void NestVmBlockTraceRecord(uint64_t pc) {
  if (!g_block_trace_on.load(std::memory_order_relaxed)) return;
  g_block_trace[g_block_trace_count % 2048] = pc;
  ++g_block_trace_count;
  if (g_block_trace_count > 4096) {
    // keep the most recent window bounded while preserving order
    g_block_trace_count = 4096;
  }
}

namespace {
std::atomic<uint64_t> g_watch_base{0};
std::atomic<uint32_t> g_watch_seq{0};
inline bool NestVmWatchActive() {
  return g_watch_base.load(std::memory_order_relaxed) != 0;
}
bool WatchOffset(uint64_t off, uint64_t* out) {
  switch (off) {
    case 0x55858: case 0x55ec0: case 0x55aa0: case 0x552d8:
    case 0x55c6c: case 0x55ca4: case 0x56190: case 0x56194:
    // wv35: trace init-sequence around the unified-security registration
    // function 0xcebb0 and its callers to see why (7,1,1,tbl=1) is absent.
    case 0xa2e70: case 0xcebb0: case 0xcec18: case 0xcec80:
    case 0xcec98: case 0xceca0: case 0xcecac: case 0xa2ed4:
    case 0x1124b8: case 0xe2ae4: case 0xda784: case 0xdab88:
      *out = off;
      return true;
    default:
      return false;
  }
}
}
extern "C" void NestVmWatchSetBase(uint64_t base) {
  g_watch_base.store(base, std::memory_order_relaxed);
  g_watch_seq.store(0, std::memory_order_relaxed);
}
extern "C" void NestVmWatchBlockDump(uint64_t pc, const A64ThreadContext& ctx) {
  uint64_t base = g_watch_base.load(std::memory_order_relaxed);
  if (base == 0 || pc < base) return;
  uint64_t off = 0;
  if (!WatchOffset(pc - base, &off)) return;
  // Filter: log all 0x55858 registrations; for dispatch/lookup only key (7,1,1).
  if (off == 0x55aa0) {
    if (!(ctx.x[0] == 7 && ctx.x[1] == 1 && ctx.x[2] == 1)) return;
  } else if (off == 0x552d8) {
    if (!(ctx.x[1] == 7 && ctx.x[2] == 1 && ctx.x[3] == 1)) return;
  } else if (off == 0x55858) {
    // all
  } else if (off == 0x55c6c || off == 0x55ca4) {
    // keep
  } else if (off == 0xcec98) {
    // only when reached from the 0xcebb0 init function
    uint64_t caller = ctx.x[30] >= base ? ctx.x[30] - base : 0;
    if (caller < 0xceb00 || caller > 0xcf400) return;
  }
  uint32_t seq = g_watch_seq.fetch_add(1, std::memory_order_relaxed);
  if (seq > 30000) return;
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmWatch",
                      "tid=%d off=%llx x0=%llx x1=%llx x2=%llx x3=%llx x4=%llx x5=%llx x8=%llx x19=%llx x23=%llx x30=%llx",
                      (int)syscall(SYS_gettid),
                      (unsigned long long)off,
                      (unsigned long long)ctx.x[0], (unsigned long long)ctx.x[1],
                      (unsigned long long)ctx.x[2], (unsigned long long)ctx.x[3],
                      (unsigned long long)ctx.x[4], (unsigned long long)ctx.x[5],
                      (unsigned long long)ctx.x[8], (unsigned long long)ctx.x[19],
                      (unsigned long long)ctx.x[23], (unsigned long long)ctx.x[30]);
#endif
}

#if defined(__ANDROID__)
static void DumpGrayRasterProbe(const GuestAddressSpace& as,
                                const A64ThreadContext& ctx) {
  const int idx = g_probe_gray_n++;
  if (idx >= 40) return;
  const uint64_t params = ctx.x[1];
  uint64_t target = 0, source = 0;
  uint32_t flags = 0;
  as.ReadU64(params, &target);
  as.ReadU64(params + 8, &source);
  as.ReadU32(params + 16, &flags);
  uint32_t hdr = 0;
  as.ReadU32(source, &hdr);
  const int16_t nc = static_cast<int16_t>(hdr & 0xFFFFu);
  const int16_t np = static_cast<int16_t>(hdr >> 16);
  uint64_t points = 0, tags = 0, contours = 0;
  uint32_t oflags = 0;
  as.ReadU64(source + 8, &points);
  as.ReadU64(source + 16, &tags);
  as.ReadU64(source + 24, &contours);
  as.ReadU32(source + 32, &oflags);
  uint32_t rows = 0, width = 0, ng = 0;
  int32_t pitch = 0;
  uint64_t buffer = 0;
  as.ReadU32(target, &rows);
  as.ReadU32(target + 4, &width);
  uint32_t pitch_u = 0;
  as.ReadU32(target + 8, &pitch_u);
  pitch = static_cast<int32_t>(pitch_u);
  as.ReadU64(target + 16, &buffer);
  as.ReadU32(target + 24, &ng);
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmGray",
      "n=%d flags=0x%x src=0x%llx nc=%d np=%d pts=0x%llx tags=0x%llx cont=0x%llx of=0x%x "
      "tgt=0x%llx rows=%u width=%u pitch=%d buf=0x%llx ng=0x%x",
      idx, flags, (unsigned long long)source, (int)nc, (int)np,
      (unsigned long long)points, (unsigned long long)tags,
      (unsigned long long)contours, oflags, (unsigned long long)target, rows,
      width, pitch, (unsigned long long)buffer, ng);
  if (idx < 3) {
    uint64_t fp = ctx.x[29];
    uint64_t lr = ctx.x[30];
    __android_log_print(ANDROID_LOG_INFO, "NestVmGray", "n=%d bt lr=0x%llx fp=0x%llx", idx,
                        (unsigned long long)lr, (unsigned long long)fp);
    for (int f = 0; f < 16 && fp != 0; ++f) {
      uint64_t prev = 0, ret = 0;
      if (!as.ReadU64(fp, &prev) || !as.ReadU64(fp + 8, &ret)) break;
      __android_log_print(ANDROID_LOG_INFO, "NestVmGray", "n=%d bt#%d ret=0x%llx", idx, f,
                          (unsigned long long)ret);
      if (prev <= fp) break;
      fp = prev;
    }
  }
  if (g_probe_last_scale_dst != 0 && g_probe_last_scale_count > 0) {
    char lspath[128];
    snprintf(lspath, sizeof(lspath), "/data/user/0/com.nestvm.host/files/gray_%02d_ls.bin", idx);
    FILE* lsf = fopen(lspath, "wb");
    if (lsf) {
      int32_t n = g_probe_last_scale_count;
      fwrite(&n, 4, 1, lsf);
      for (int k = 0; k < n * 2; ++k) {
        uint32_t v = 0;
        as.ReadU32(g_probe_last_scale_dst + (uint64_t)k * 4, &v);
        float fv = 0;
        std::memcpy(&fv, &v, 4);
        fwrite(&fv, 4, 1, lsf);
      }
      fclose(lsf);
    }
  }
  if (g_probe_last_scale_dst != 0) {
    uint32_t dv[16] = {0};
    for (int i = 0; i < 16; ++i) as.ReadU32(g_probe_last_scale_dst + i * 4, &dv[i]);
    float df[16];
    std::memcpy(df, dv, sizeof(df));
    __android_log_print(ANDROID_LOG_INFO, "NestVmGray",
                        "n=%d lastscale dst=0x%llx f=[%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f]",
                        idx, (unsigned long long)g_probe_last_scale_dst,
                        df[0], df[1], df[2], df[3], df[4], df[5], df[6], df[7],
                        df[8], df[9], df[10], df[11], df[12], df[13], df[14], df[15]);
  }
  if (np > 0 && np <= 256) {
    char spath[128];
    snprintf(spath, sizeof(spath), "/data/user/0/com.nestvm.host/files/gray_%02d_scan.bin", idx);
    FILE* sf = fopen(spath, "wb");
    if (sf) {
      uint64_t scan_start = points > 256 ? points - 256 : points;
      for (uint64_t off = 0; off < 4096; off += 4) {
        uint32_t v = 0;
        if (!as.ReadU32(scan_start + off, &v)) break;
        fwrite(&v, 4, 1, sf);
      }
      fclose(sf);
    }
  }
  // Dump up to 4096 points and all contours as raw binary for offline analysis.
  char path[128];
  snprintf(path, sizeof(path), "/data/user/0/com.nestvm.host/files/gray_%02d.bin", idx);
  FILE* f = fopen(path, "wb");
  if (f) {
    int32_t h[6] = {nc, np, (int32_t)rows, (int32_t)width, pitch, (int32_t)flags};
    fwrite(h, sizeof(int32_t), 6, f);
    const int lim = np > 4096 ? 4096 : np;
    for (int i = 0; i < lim; ++i) {
      uint64_t px = 0, py = 0;
      as.ReadU64(points + (uint64_t)i * 16, &px);
      as.ReadU64(points + (uint64_t)i * 16 + 8, &py);
      int64_t v[2] = {static_cast<int64_t>(px), static_cast<int64_t>(py)};
      fwrite(v, 8, 2, f);
    }
    for (int i = 0; i < nc && i < 256; ++i) {
      uint16_t c = 0;
      as.ReadU16(contours + (uint64_t)i * 2, &c);
      fwrite(&c, 2, 1, f);
    }
    {
      uint8_t tbyte = 0;
      for (int i = 0; i < lim; ++i) {
        as.ReadU8(tags + (uint64_t)i, &tbyte);
        fwrite(&tbyte, 1, 1, f);
      }
    }
    fclose(f);
  }
  if (np > 0 && np <= 4096) {
    int64_t minx = std::numeric_limits<int64_t>::max(), maxx = std::numeric_limits<int64_t>::min();
    int64_t miny = std::numeric_limits<int64_t>::max(), maxy = std::numeric_limits<int64_t>::min();
    for (int i = 0; i < np; ++i) {
      uint64_t px = 0, py = 0;
      as.ReadU64(points + (uint64_t)i * 16, &px);
      as.ReadU64(points + (uint64_t)i * 16 + 8, &py);
      int64_t x = static_cast<int64_t>(px), y = static_cast<int64_t>(py);
      if (x < minx) minx = x; if (x > maxx) maxx = x;
      if (y < miny) miny = y; if (y > maxy) maxy = y;
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmGray",
                        "n=%d bbox x=[%lld,%lld] y=[%lld,%lld]", idx,
                        (long long)minx, (long long)maxx, (long long)miny,
                        (long long)maxy);
  }
}

static void DumpMapPtsProbe(const GuestAddressSpace& as,
                            const A64ThreadContext& ctx, const char* kind) {
  const int idx = g_probe_map_n++;
  if (idx >= 120) return;
  const int32_t count = static_cast<int32_t>(ctx.x[3]);
  if (count < 4 || count > 4096) return;
  const uint64_t matrix = ctx.x[0];
  const uint64_t src = ctx.x[2];
  const uint64_t dst = ctx.x[1];
  uint32_t m[9] = {0};
  for (int i = 0; i < 9; ++i) as.ReadU32(matrix + i * 4, &m[i]);
  float mf[9];
  std::memcpy(mf, m, sizeof(mf));
  uint32_t s[8] = {0};
  for (int i = 0; i < 8; ++i) as.ReadU32(src + i * 4, &s[i]);
  float sf[8];
  std::memcpy(sf, s, sizeof(sf));
  __android_log_print(
      ANDROID_LOG_INFO, "NestVmMapPts",
      "i=%d kind=%s count=%d src=0x%llx dst=0x%llx m=[%.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f] "
      "s=[%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f]",
      idx, kind, (int)count, (unsigned long long)src, (unsigned long long)dst,
      mf[0], mf[1], mf[2], mf[3], mf[4], mf[5], mf[6], mf[7], mf[8],
      sf[0], sf[1], sf[2], sf[3], sf[4], sf[5], sf[6], sf[7]);
  if (strcmp(kind, "Scale") == 0) { g_probe_last_scale_dst = dst; g_probe_last_scale_count = count; }
  if (idx < 3) {
    uint64_t fp = ctx.x[29];
    for (int f = 0; f < 10 && fp != 0; ++f) {
      uint64_t prev = 0, ret = 0;
      if (!as.ReadU64(fp, &prev) || !as.ReadU64(fp + 8, &ret)) break;
      __android_log_print(ANDROID_LOG_INFO, "NestVmMapPts", "i=%d bt#%d ret=0x%llx", idx, f,
                          (unsigned long long)ret);
      if (prev <= fp) break;
      fp = prev;
    }
  }
}
#endif

A64Cpu::BlockRunResult A64Cpu::TryExecuteNativeBlock(size_t* executed,
                                                    std::string* error) {
  if (executed == nullptr) return BlockRunResult::kNotApplicable;
  *executed = 0;
  if (!A64JitEnabled()) return BlockRunResult::kNotApplicable;
#if !defined(__aarch64__)
  return BlockRunResult::kNotApplicable;
#else
  const uint64_t guest_pc = context_.pc;
  if (g_debug_nojit_begin != 0 && guest_pc >= g_debug_nojit_begin &&
      guest_pc < g_debug_nojit_end) {
    return BlockRunResult::kNotApplicable;
  }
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
      native_block_cache_[NativeBlockCacheSlot(guest_pc)];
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
        RecordBoundaryInstruction(entry_instruction);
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
  if ((context_.fpcr & 0x1F00u) != 0 && block->uses_fp_or_vector) {
    // 启用通用 SIMD/FP 指令原生执行后，只要 guest FPCR 的异常陷阱位被置位，
    // 就把含 FP/向量状态的块交回解释器逐条执行，保证 IEEE 陷阱语义一致。
    A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
    RecordBoundaryInstruction(block->instructions.empty()
                                  ? 0
                                  : block->instructions.front().instruction);
    return BlockRunResult::kRuntimeBoundary;
  }
  auto make_entry = [](NativeBlock* b) {
    return reinterpret_cast<void (*)(A64ThreadContext*)>(b->code);
  };
  if (__builtin_expect(!jit_fault_handlers_ready_, 0)) {
    EnsureJitFaultHandlers();
    jit_fault_handlers_ready_ = true;
  }
  if (__builtin_expect(!thread_signal_stack_ready_, 0)) {
    EnsureThreadSignalStack();
    thread_signal_stack_ready_ = true;
  }
  if (__builtin_expect((++jit_handler_drift_counter_ & 0xFFFFu) == 0, 0)) {
    NoteJitHandlerDrift();
  }
  JitFaultScope fault_scope;
  fault_scope.previous = current_jit_fault_scope;
  fault_scope.cpu = this;
  fault_scope.host_frame = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
  current_jit_fault_scope = &fault_scope;
  auto prepare_block = [&](NativeBlock* b) {
    fault_scope.code_begin =
        reinterpret_cast<uintptr_t>(b->code) + b->guest_code_offset;
    fault_scope.code_end = fault_scope.code_begin + b->guest_code_size;
    fault_scope.instructions = b->instructions.data();
    fault_scope.instruction_count = b->instructions.size();
    fault_scope.block_pc = b->meta.block_pc;
    fault_scope.guest_sp_entry = context_.sp;
    fault_scope.guest_x18_host_reg = b->meta.guest_x18_host_reg;
    fault_scope.restore_host_fp = b->uses_fp_or_vector ? 1 : 0;
    if (b->uses_fp_or_vector) {
      uint64_t fpcr = 0;
      uint64_t fpsr = 0;
      asm volatile("mrs %0, fpcr" : "=r"(fpcr) : : "memory");
      asm volatile("mrs %0, fpsr" : "=r"(fpsr) : : "memory");
      fault_scope.saved_host_fpcr = fpcr;
      fault_scope.saved_host_fpsr = fpsr;
    }
    fault_scope.completed_blocks = 0;
    fault_scope.completed_ops = 0;
  };
  prepare_block(block);
  const A64JitBlockMeta* previous_active_meta = context_.active_jit_meta;
  context_.active_jit_meta = &block->meta;
  const int recovered = sigsetjmp(fault_scope.jump, 0);
  if (recovered == 0) {
    // 正常返回时生成代码 epilogue 已恢复 host FPCR/FPSR，无需再次 msr。
    NativeBlock* current_block = block;
    bool runtime_boundary = false;
    size_t total_ops = 0;
    constexpr size_t kMaxChainedBlocks = 128;
    auto maybe_promote_chain = [this](NativeBlock* candidate) {
      if (candidate->meta.guest_x18_host_reg >= 0) {
        return;
      }
      const uint64_t key = candidate->meta.chain_key;
      const size_t index = ChainCacheIndex(key);
      ChainCacheEntry& slot = chain_cache_[index];
      if (slot.meta == &candidate->meta) return;
      // 链缓存是直接映射：C++ 每次分派都机会式写入当前块，使冷代码尽快接入
      // 链式执行；若槽位被热点占用则由后续热点重新填回，避免冷热互相饿死。
      slot.key = key;
      slot.meta = &candidate->meta;
      slot.entry = reinterpret_cast<uintptr_t>(
          candidate->code + candidate->chain_entry_offset);
    };
    for (size_t chained = 0;; ++chained) {
      maybe_promote_chain(current_block);
      NestVmBlockTraceRecord(current_block->meta.block_pc);
      if (__builtin_expect(NestVmWatchActive(), 0)) {
        NestVmWatchBlockDump(current_block->meta.block_pc, context_);
      }
#if defined(__ANDROID__)
      if (g_probe_gray_raster != 0 &&
          current_block->meta.block_pc == g_probe_gray_raster) {
        DumpGrayRasterProbe(address_space_, context_);
      }
      if (g_probe_map_scale != 0) {
        const uint64_t probe_pc = current_block->meta.block_pc;
        if (probe_pc == g_probe_map_scale) {
          DumpMapPtsProbe(address_space_, context_, "Scale");
        } else if (probe_pc == g_probe_map_affine) {
          DumpMapPtsProbe(address_space_, context_, "Affine");
        } else if (probe_pc == g_probe_map_trans) {
          DumpMapPtsProbe(address_space_, context_, "Trans");
        }
      }
#endif
      make_entry(current_block)(&context_);
      total_ops += current_block->native_instruction_count;
      ++pending_jit_execs_;
      pending_jit_insns_ += current_block->native_instruction_count;
      fault_scope.completed_blocks = chained + 1;
      fault_scope.completed_ops = total_ops;
      if (current_block->runtime_boundary) {
        runtime_boundary = true;
        break;
      }
      if (chained + 1 >= kMaxChainedBlocks) break;
      if (context_.pc == kReturnSentinel) break;
      // 高频短块链上每块一次的取消/边界/代码代际查询摊薄到每 8 块一次；
      // 单次检查间隔仍只有约几百条 guest 指令，取消与 GC 安全点响应延迟可忽略。
      if ((chained & 7u) == 7u) {
        if (PollCancellation()) break;
        if (boundary_check_ &&
            !boundary_check_(boundary_check_ctx_, *this, error)) {
          break;
        }
        if (address_space_.CodeEpoch() != code_epoch) break;
      }
      const uint64_t next_pc = context_.pc;
      auto& next_slot =
          native_block_cache_[NativeBlockCacheSlot(next_pc)];
      if (next_slot.epoch != native_block_table_epoch_ ||
          next_slot.pc != next_pc || next_slot.block == nullptr ||
          next_slot.block->code_epoch != code_epoch) {
        break;
      }
      NativeBlock* next_block = next_slot.block;
      if (next_block->uses_fp_or_vector && (context_.fpcr & 0x1F00u) != 0) {
        break;
      }
      current_block = next_block;
      prepare_block(current_block);
      context_.active_jit_meta = &current_block->meta;
    }
    context_.active_jit_meta = previous_active_meta;
    current_jit_fault_scope = fault_scope.previous;
    *executed = total_ops;
    if (runtime_boundary) {
      A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
      uint32_t boundary_instruction = 0;
      if (address_space_.ReadU32(context_.pc, &boundary_instruction)) {
        RecordBoundaryInstruction(boundary_instruction);
      }
      return BlockRunResult::kRuntimeBoundary;
    }
    return BlockRunResult::kExecuted;
  } else {
    context_.active_jit_meta = previous_active_meta;
    if (fault_scope.restore_host_fp) {
      asm volatile("msr fpcr, %0" : : "r"(fault_scope.saved_host_fpcr) : "memory");
      asm volatile("msr fpsr, %0" : : "r"(fault_scope.saved_host_fpsr) : "memory");
    }
    current_jit_fault_scope = fault_scope.previous;
    if (fault_scope.completed_blocks != 0) {
      pending_jit_execs_ += fault_scope.completed_blocks;
      pending_jit_insns_ += fault_scope.completed_ops;
    }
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
    *executed = static_cast<size_t>(fault_scope.completed_ops);
    return BlockRunResult::kFailed;
  }
#endif
}

// 供宿主诊断护栏（device_exam 的 CrashGuard）转交：护栏会整进程替换 SIGSEGV 等
// 处理器，若不把 JIT 故障交回 nativevm，guest 原生故障（空指针调用等）会被升级成
// 宿主进程崩溃。返回 1 = 已接管（成功路径 siglongjmp 不返回）；0 = 不在 JIT 作用域内。
extern "C" int NestVmTryHandleJitFault(int signal_number, siginfo_t* info,
                                      void* raw_context) {
#if defined(__aarch64__)
  JitFaultScope* scope = current_jit_fault_scope;
  TraceJitFaultSignal("guard-delegate scope", signal_number,
                      reinterpret_cast<uint64_t>(scope));
  __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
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
extern "C" void NestVmEnsureThreadSignalStack() {
#if defined(__aarch64__)
  EnsureThreadSignalStack();
#endif
}

extern "C" int NestVmOwnsSignalHandler(int signal_number) {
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
extern "C" void NestVmJitFaultTrace(const char* text) {
#if defined(__aarch64__)
  TraceJitFaultText(text);
#else
  (void)text;
#endif
}

extern "C" uint64_t NestVmDiagResolveJitGuestPc(uint64_t host_pc, uint32_t* out_insn) {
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

} // namespace nestvm::nativevm

