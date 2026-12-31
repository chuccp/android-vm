#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_cpu_jit_internal.h"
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
#include <malloc.h>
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

// JIT 生成代码的宿主信号故障处理：捕获 → 还原 guest PC → siglongjmp 回运行循环。

#if defined(__aarch64__)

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

int ResolveActiveGuestX18Reg(const JitFaultScope* scope,
                             const ucontext_t* context,
                             uint64_t* out_spill_x18,
                             bool* out_has_spill_x18) {
  int reg = scope->guest_x18_host_reg;
  *out_spill_x18 = 0;
  *out_has_spill_x18 = false;
  uint64_t frame = 0;
#if defined(__APPLE__)
  frame = context->uc_mcontext->__ss.__x[18];
#elif defined(__ANDROID__)
  frame = context->uc_mcontext.regs[18];
#endif
  if (frame > 0x1000u && (frame & 7u) == 0) {
    uint64_t spill = 0;
    std::memcpy(&spill, reinterpret_cast<const void*>(frame + 240),
                sizeof(spill));
    *out_spill_x18 = spill;
    *out_has_spill_x18 = true;
    uint64_t meta_ptr = 0;
    std::memcpy(&meta_ptr, reinterpret_cast<const void*>(frame + 208),
                sizeof(meta_ptr));
    if (meta_ptr != 0) {
      int32_t alias = -1;
      std::memcpy(&alias,
                  reinterpret_cast<const char*>(meta_ptr) +
                      offsetof(A64JitBlockMeta, guest_x18_host_reg),
                  sizeof(alias));
      if (alias >= 0 && alias <= 28) reg = alias;
    }
  }
  return reg;
}

void CaptureJitFaultContext(JitFaultScope* scope, const ucontext_t* context) {
  A64ThreadContext& guest = scope->cpu->context();
  uint64_t spill_x18 = 0;
  bool has_spill_x18 = false;
  const int guest_x18_host_reg =
      ResolveActiveGuestX18Reg(scope, context, &spill_x18, &has_spill_x18);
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
  } else if (has_spill_x18) {
    guest.x[18] = spill_x18;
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
  } else if (has_spill_x18) {
    guest.x[18] = spill_x18;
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
    // 表项按序追加，guest PC 恒为 block_pc + index*4（不单独存表）。
    guest_pc = block_pc + static_cast<uint64_t>(index) * 4;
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
  {
    const auto& dr = context->uc_mcontext.regs;
    __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
                        "tryrec sig=%d pc=0x%llx x18=0x%llx x29=0x%llx x0=0x%llx sp=0x%llx addr=%p",
                        signal_number, (unsigned long long)host_pc,
                        (unsigned long long)dr[18], (unsigned long long)dr[29],
                        (unsigned long long)dr[0],
                        (unsigned long long)context->uc_mcontext.sp,
                        info != nullptr ? info->si_addr : nullptr);
  }
#endif
#if defined(__aarch64__)
  // 链式执行时 x18 指向当前 JIT 帧；帧槽 208 保存链内当前块 meta 指针
  // （C++ 直接进入块时 prologue 清零，回退到 context_.active_jit_meta）。
  {
    const uint64_t frame = static_cast<uint64_t>(context->uc_mcontext.regs[18]);
    // JIT 帧按 16 字节对齐（栈上帧区），不能要求 4KB 对齐；链式执行时这里
    // 保存的 meta 才是当前真实块（C++ active_jit_meta 只是链入口块）。
    if (frame >= 0x10000u && (frame & 0xFu) == 0) {
      const auto* frame_meta = reinterpret_cast<const A64JitBlockMeta*>(
          reinterpret_cast<const uint64_t*>(frame)[208 / sizeof(uint64_t)]);
      if (reinterpret_cast<uintptr_t>(frame_meta) >= 0x10000u &&
          (reinterpret_cast<uintptr_t>(frame_meta) & 0x7u) == 0) {
        active_meta = frame_meta;
      }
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
                      "sig=%d guest_pc=0x%llx insn=0x%08x host_pc=0x%llx block=0x%llx hoff=0x%llx",
                      signal_number, (unsigned long long)scope->guest_pc,
                      guest_instruction, (unsigned long long)host_pc,
                      (unsigned long long)(active_meta ? active_meta->block_pc : scope->block_pc),
                      (unsigned long long)(active_meta ? host_pc - active_meta->code_begin : 0));
#if defined(__aarch64__)
  {
    const auto& rr = context->uc_mcontext.regs;
    __android_log_print(ANDROID_LOG_INFO, "NestVmJitFault",
                        "faultregs x19=0x%llx x20=0x%llx x21=0x%llx x22=0x%llx x23=0x%llx x24=0x%llx x25=0x%llx x26=0x%llx x27=0x%llx x28=0x%llx x18=0x%llx hostsp=0x%llx",
                        (unsigned long long)rr[19], (unsigned long long)rr[20],
                        (unsigned long long)rr[21], (unsigned long long)rr[22],
                        (unsigned long long)rr[23], (unsigned long long)rr[24],
                        (unsigned long long)rr[25], (unsigned long long)rr[26],
                        (unsigned long long)rr[27], (unsigned long long)rr[28],
                        (unsigned long long)rr[18], (unsigned long long)context->uc_mcontext.sp);
  }
#endif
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
  // 16KB 备用信号栈足够本 JIT fault/recovery 处理器使用（Linux MINSIGSTKSZ
  // 在 aarch64 只有数 KB，处理器仅做寄存器保存与转发，不做深层调用栈）；
  // 每 guest 线程一份，270 线程下比 32KB 再省 ~4.3MB。
  if (altstack.data == nullptr) altstack.data = new char[16 * 1024];
  stack_t ss{};
  ss.ss_sp = altstack.data;
  ss.ss_size = 16 * 1024;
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
#endif  // defined(__aarch64__)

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

}  // namespace nestvm::nativevm
