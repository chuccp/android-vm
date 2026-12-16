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
#include <cstring>
#include <ctime>
#include <limits>
#include <mutex>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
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
constexpr size_t kNativeBlockLimit = 512;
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
};

thread_local JitFaultScope* current_jit_fault_scope = nullptr;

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
  for (int index = 0; index <= 27; ++index) {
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
  for (int index = 0; index <= 27; ++index) {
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

uint64_t ResolveJitGuestPc(const JitFaultScope& scope, uint64_t host_pc,
                           uint32_t* guest_instruction) {
  if (host_pc < scope.code_begin || host_pc >= scope.code_end) {
    if (guest_instruction != nullptr) *guest_instruction = 0;
    return scope.block_pc;
  }
  const uint64_t offset = host_pc - scope.code_begin;
  uint64_t guest_pc = scope.block_pc;
  uint32_t instruction = 0;
  for (size_t index = 0; index < scope.instruction_count; ++index) {
    const NativeInstructionLocation& location = scope.instructions[index];
    if (location.code_offset > offset) break;
    guest_pc = location.guest_pc;
    instruction = location.instruction;
  }
  if (guest_instruction != nullptr) *guest_instruction = instruction;
  return guest_pc;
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

void HandleJitFault(int signal_number, siginfo_t* info, void* raw_context) {
  JitFaultScope* scope = current_jit_fault_scope;
  if (scope == nullptr || scope->faulted != 0) {
    ForwardUnhandledJitFault(signal_number, info, raw_context);
    return;
  }
  auto* context = static_cast<ucontext_t*>(raw_context);
  const uint64_t host_pc = JitHostPc(context);
  if (host_pc < scope->code_begin || host_pc >= scope->code_end) {
    ForwardUnhandledJitFault(signal_number, info, raw_context);
    return;
  }
  scope->faulted = 1;
  scope->signal_number = signal_number;
  uint32_t guest_instruction = 0;
  scope->guest_pc = ResolveJitGuestPc(*scope, host_pc, &guest_instruction);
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
  siglongjmp(scope->jump, 1);
}

void EnsureJitFaultHandlers() {
  static std::once_flag installed;
  std::call_once(installed, [] {
    struct sigaction action = {};
    action.sa_sigaction = HandleJitFault;
    action.sa_flags = SA_SIGINFO;
    sigemptyset(&action.sa_mask);
    for (size_t index = 0; index < kHostJitFaultSignals.size(); ++index) {
      sigaction(kHostJitFaultSignals[index], &action,
                &previous_jit_fault_actions[index]);
    }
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
    return static_cast<int>(instruction & 0x1Fu) != 28;
  }
  if (literal_load) {
    const unsigned opc = instruction >> 30;
    return opc != 3u && static_cast<int>(instruction & 0x1Fu) != 28;
  }
  if (IsNativeSystemRegisterInstruction(instruction)) {
    const bool read = (instruction & 0x00200000u) != 0;
    const int rt = static_cast<int>(instruction & 0x1Fu);
    return read ? rt != 28 && rt != 31 : rt != 28;
  }
  if (IsNativeTerminator(instruction)) {
    const bool branch_register =
        (instruction & 0xFFFFFC1Fu) == 0xD65F0000u ||
        (instruction & 0xFFFFFC1Fu) == 0xD61F0000u ||
        (instruction & 0xFFFFFC1Fu) == 0xD63F0000u;
    const int branch_register_index =
        static_cast<int>((instruction >> 5) & 0x1Fu);
    const int compare_register = static_cast<int>(instruction & 0x1Fu);
    if (branch_register && branch_register_index == 28) return false;
    if (!branch_register && compare_register == 28 &&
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

  // x28 is reserved as the JIT frame pointer. Only reject instructions that
  // actually name GPR x28; immediate/vector fields whose raw bits happen to
  // be 28 are not register references.
  const bool rd_is_28 = rd == 28;
  const bool rn_is_28 = rn == 28;
  const bool rm_is_28 = rm == 28;
  const bool ra_is_28 = ra == 28;
  bool uses_reserved_x28 = false;
  if (add_sub_immediate) {
    uses_reserved_x28 |= rd_is_28 || rn_is_28;
  }
  if (add_sub_shifted || add_sub_carry || logical_shifted) {
    uses_reserved_x28 |= rd_is_28 || rn_is_28 || rm_is_28;
  }
  if (conditional_compare) {
    uses_reserved_x28 |= rn_is_28 || rm_is_28;
  }
  if (conditional_select) {
    uses_reserved_x28 |= rd_is_28 || rn_is_28 || rm_is_28;
  }
  if (multiply_add || long_multiply) {
    uses_reserved_x28 |= rd_is_28 || rn_is_28 || rm_is_28 || ra_is_28;
  }
  if (high_multiply || divide || variable_shift || extract || crc) {
    uses_reserved_x28 |= rd_is_28 || rn_is_28 || rm_is_28;
  }
  if (logical_immediate || bitfield || one_source || sign_extend_word) {
    uses_reserved_x28 |= rd_is_28 || rn_is_28;
  }
  if (move_wide) {
    uses_reserved_x28 |= rd_is_28;
  }
  const bool vector_data = (instruction & 0x04000000u) != 0;
  if (scalar_pair) {
    uses_reserved_x28 |= rn_is_28;
    if (!vector_data) uses_reserved_x28 |= rd_is_28 || ra_is_28;
  }
  if (scalar_unsigned || scalar_unscaled) {
    uses_reserved_x28 |= rn_is_28;
    if (!vector_data) uses_reserved_x28 |= rd_is_28;
  }
  if (scalar_register) {
    uses_reserved_x28 |= rn_is_28 || rm_is_28;
    if (!vector_data) uses_reserved_x28 |= rd_is_28;
  }
  if (vector_memory) {
    uses_reserved_x28 |= rn_is_28;
  }
  if (scalar_fp || integer_vector || safe_vector_fp || crypto) {
    // These categories still contain GPR-bearing subforms; keep the
    // conservative aggregate check until those subforms are split out.
    uses_reserved_x28 |= rd_is_28 || rn_is_28 || rm_is_28 || ra_is_28;
  }
  if (uses_reserved_x28) return false;

  return add_sub_immediate || add_sub_shifted || add_sub_carry ||
         conditional_compare || conditional_select || multiply_add ||
         long_multiply || high_multiply || divide || variable_shift ||
         extract || logical_shifted || logical_immediate || move_wide ||
         bitfield || one_source ||
         sign_extend_word || crc || scalar_memory || scalar_fp ||
         integer_vector || safe_vector_fp || crypto || vector_memory;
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
  std::vector<uint32_t> guest_instructions;
  uint64_t pc = guest_pc;
  bool has_terminator = false;
  bool runtime_boundary = false;
  for (size_t count = 0; count < max_instructions; ++count) {
    uint32_t instruction = 0;
    if (!address_space_.ReadU32(pc, &instruction)) break;
    if (!IsNativeCompilableInstruction(instruction)) {
      A64JitFallbackStorage().fetch_add(1, std::memory_order_relaxed);
      A64JitUnsupportedPcStorage().store(pc, std::memory_order_relaxed);
      A64JitUnsupportedInstructionStorage().store(
          instruction, std::memory_order_relaxed);
      break;
    }
    guest_instructions.push_back(instruction);
    pc += 4;
    if (IsNativeTerminator(instruction)) {
      has_terminator = true;
      runtime_boundary = IsNativeRuntimeBoundary(instruction);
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
  emit(EncodeStpQ(8, 9, 31, 128));
  emit(EncodeStpQ(10, 11, 31, 144));
  emit(EncodeStpQ(12, 13, 31, 160));
  emit(EncodeStpQ(14, 15, 31, 176));
  emit(EncodeMrsX(0xDA20, 2));
  emit(EncodeStrW(2, 31, 192));
  emit(EncodeMrsX(0xDA21, 2));
  emit(EncodeStrW(2, 31, 196));
  emit(0x91000000u | (31u << 5) | 28u);  // mov x28, sp
  emit(EncodeMovX(30, 0));   // x30 initially holds A64ThreadContext*.

  emit(EncodeLdrW(2, 30, kThreadNzcvOffset));
  emit(EncodeLslW(2, 2, 28));
  emit(EncodeMsrX(0xDA10, 2));
  emit(EncodeLdrW(2, 30, kThreadFpcrOffset));
  emit(EncodeMsrX(0xDA20, 2));
  emit(EncodeLdrW(2, 30, kThreadFpsrOffset));
  emit(EncodeMsrX(0xDA21, 2));
  for (int reg = 0; reg <= 27; ++reg) {
    emit(EncodeLdrX(reg, 30, reg * 8));
  }
  emit(EncodeLdrX(29, 30, 29 * 8));
  for (int reg = 0; reg < 32; ++reg) {
    emit(EncodeLdrQ(reg, 30, kThreadVectorOffset + reg * 16));
  }
  emit(EncodeLdrX(30, 30, kThreadSpOffset));
  emit(0x91000000u | (30u << 5) | 31u);  // mov sp, x30
  emit(EncodeLdrX(30, 28, 104));
  emit(EncodeLdrX(30, 30, 30 * 8));

  const size_t data_count =
      guest_instructions.size() - (has_terminator ? 1u : 0u);
  for (size_t index = 0; index < data_count; ++index) {
    const uint32_t instruction = guest_instructions[index];
    const uint64_t instruction_pc = guest_pc + index * 4;
    instruction_locations.push_back(
        {static_cast<uint32_t>(code.size() * sizeof(uint32_t)), instruction_pc,
         instruction});
    if (IsNativeNoOpInstruction(instruction)) continue;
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
        emit(EncodeLdrX(rt, 28, 104));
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
        emit(EncodeStrX(29, 28, 112));
        emit(EncodeStrX(30, 28, 120));
        if (rt == 31) {
          emit_mov_wide(30, 0);
        } else if (rt != 30) {
          emit(EncodeMovX(30, rt));
        }
        emit(EncodeLdrX(29, 28, 104));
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
        emit(EncodeLdrX(30, 28, 120));
        emit(EncodeLdrX(29, 28, 112));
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
        emit(EncodeStrX(29, 28, 112));
        emit_mov_wide(29, address);
        const uint32_t load = opc == 0 ? 0xBD400000u
                              : opc == 1 ? 0xFD400000u
                                         : 0x3DC00000u;
        emit(load | (29u << 5) | static_cast<uint32_t>(destination));
        emit(EncodeLdrX(29, 28, 112));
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
  emit(EncodeStrX(29, 28, 112));
  emit(EncodeStrX(30, 28, 120));

  if (!has_terminator) {
    emit_mov_wide(29, guest_pc + guest_instructions.size() * 4);
    emit(EncodeStrX(29, 28, 200));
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
      emit(EncodeStrX(29, 28, 200));
    };
    auto emit_two_way_exit = [&](auto encode_branch, uint64_t taken_pc) {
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
      emit(EncodeStrX(29, 28, 200));
    };

    if (IsNativeRuntimeBoundary(terminator)) {
      emit_selected_pc(terminator_pc);
    } else if ((terminator & 0x7C000000u) == 0x14000000u) {
      const bool link = (terminator & 0x80000000u) != 0;
      if (link) {
        emit_mov_wide(30, fallthrough_pc);
        emit(EncodeStrX(30, 28, 120));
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
        emit(EncodeStrX(30, 28, 120));
      }
      emit(EncodeStrX(29, 28, 200));
    }
  }

  const size_t guest_code_start =
      instruction_locations.empty()
          ? code.size() * sizeof(uint32_t)
          : instruction_locations.front().code_offset;
  const size_t guest_code_end = code.size() * sizeof(uint32_t);
  emit(EncodeLdrX(30, 28, 104));  // context
  emit(0x91000000u | (31u << 5) | 29u);  // mov x29, sp
  emit(EncodeStrX(29, 30, kThreadSpOffset));
  for (int reg = 0; reg <= 27; ++reg) {
    emit(EncodeStrX(reg, 30, reg * 8));
  }
  emit(EncodeLdrX(29, 28, 112));
  emit(EncodeStrX(29, 30, 29 * 8));
  emit(EncodeLdrX(29, 28, 120));
  emit(EncodeStrX(29, 30, 30 * 8));
  for (int reg = 0; reg < 32; ++reg) {
    emit(EncodeStrQ(reg, 30, kThreadVectorOffset + reg * 16));
  }
  emit(EncodeMrsX(0xDA10, 29));
  emit(EncodeLsrW(29, 29, 28));
  emit(EncodeStrW(29, 30, kThreadNzcvOffset));
  emit(EncodeMrsX(0xDA20, 29));
  emit(EncodeStrW(29, 30, kThreadFpcrOffset));
  emit(EncodeMrsX(0xDA21, 29));
  emit(EncodeStrW(29, 30, kThreadFpsrOffset));
  emit(EncodeLdrX(29, 28, 200));
  emit(EncodeStrX(29, 30, kThreadPcOffset));

  emit(EncodeLdrW(2, 28, 192));
  emit(EncodeMsrX(0xDA20, 2));
  emit(EncodeLdrW(2, 28, 196));
  emit(EncodeMsrX(0xDA21, 2));
  emit(0x91000000u | (28u << 5) | 31u);  // mov sp, x28
  emit(EncodeLdpQ(14, 15, 31, 176));
  emit(EncodeLdpQ(12, 13, 31, 160));
  emit(EncodeLdpQ(10, 11, 31, 144));
  emit(EncodeLdpQ(8, 9, 31, 128));
  emit(EncodeLdpX(28, 29, 31, 80));
  emit(EncodeLdpX(26, 27, 31, 64));
  emit(EncodeLdpX(24, 25, 31, 48));
  emit(EncodeLdpX(22, 23, 31, 32));
  emit(EncodeLdpX(20, 21, 31, 16));
  emit(EncodeLdpX(18, 19, 31, 0));
  emit(EncodeLdrX(30, 31, 96));
  emit(0x91000000u | (256u << 10) | (31u << 5) | 31u);  // add sp, sp, #256
  emit(0xD65F03C0u);                                     // ret

  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  const size_t code_size = code.size() * sizeof(uint32_t);
  const size_t mapped_size =
      ((code_size + page_size - 1) / page_size) * page_size;
  void* mapped = ::mmap(nullptr, mapped_size, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mapped == MAP_FAILED) {
    if (error != nullptr) *error = "nativevm: JIT code mmap failed";
    return false;
  }
  std::memcpy(mapped, code.data(), code_size);
  __builtin___clear_cache(reinterpret_cast<char*>(mapped),
                          reinterpret_cast<char*>(mapped) + code_size);
  if (::mprotect(mapped, mapped_size, PROT_READ | PROT_EXEC) != 0) {
    ::munmap(mapped, mapped_size);
    if (error != nullptr) *error = "nativevm: JIT code mprotect failed";
    return false;
  }
  auto existing = native_blocks_.find(guest_pc);
  if (existing != native_blocks_.end() && existing->second.code != nullptr) {
    ::munmap(existing->second.code, existing->second.code_size);
    A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    native_blocks_.erase(existing);
    std::erase(native_block_order_, guest_pc);
  }
  while (native_blocks_.size() >= kNativeBlockLimit &&
         !native_block_order_.empty()) {
    const uint64_t oldest = native_block_order_.front();
    native_block_order_.pop_front();
    auto evicted = native_blocks_.find(oldest);
    if (evicted == native_blocks_.end()) continue;
    if (evicted->second.code != nullptr) {
      ::munmap(evicted->second.code, evicted->second.code_size);
      A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    }
    native_blocks_.erase(evicted);
  }
  NativeBlock block;
  block.code = static_cast<uint8_t*>(mapped);
  block.code_size = mapped_size;
  block.code_epoch = address_space_.CodeEpoch();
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
  native_blocks_.insert_or_assign(guest_pc, std::move(block));
  native_block_order_.push_back(guest_pc);
  A64JitBlockCountStorage().fetch_add(1, std::memory_order_relaxed);
  return true;
#endif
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
  if (boundary_check_ && !boundary_check_(*this, error)) {
    return BlockRunResult::kNotApplicable;
  }
  if (PollCancellation()) return BlockRunResult::kNotApplicable;
  const uint64_t code_epoch = address_space_.CodeEpoch();
  if (native_code_epoch_ != code_epoch) {
    PurgeNativeBlocks();
    native_code_epoch_ = code_epoch;
  }
  uint32_t entry_instruction = 0;
  if (address_space_.ReadU32(guest_pc, &entry_instruction) &&
      IsNativeRuntimeBoundary(entry_instruction)) {
    A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
    return BlockRunResult::kRuntimeBoundary;
  }
  auto found = native_blocks_.find(guest_pc);
  if (found == native_blocks_.end() ||
      found->second.code_epoch != address_space_.CodeEpoch()) {
    if (!CompileNativeBlock(guest_pc, 32, error)) {
      return BlockRunResult::kNotApplicable;
    }
    found = native_blocks_.find(guest_pc);
    if (found == native_blocks_.end()) return BlockRunResult::kNotApplicable;
  }
  if ((context_.fpcr & 0x1F00u) != 0) {
    for (const NativeInstructionLocation& location :
         found->second.instructions) {
      if (IsNativeTrappingVectorFpInstruction(location.instruction) ||
          IsNativeScalarFpInstruction(location.instruction)) {
        A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
        return BlockRunResult::kRuntimeBoundary;
      }
    }
  }
  auto entry = reinterpret_cast<void (*)(A64ThreadContext*)>(found->second.code);
  EnsureJitFaultHandlers();
  JitFaultScope fault_scope;
  fault_scope.previous = current_jit_fault_scope;
  fault_scope.cpu = this;
  fault_scope.code_begin =
      reinterpret_cast<uintptr_t>(found->second.code) +
      found->second.guest_code_offset;
  fault_scope.code_end = fault_scope.code_begin + found->second.guest_code_size;
  fault_scope.instructions = found->second.instructions.data();
  fault_scope.instruction_count = found->second.instructions.size();
  fault_scope.block_pc = guest_pc;
  current_jit_fault_scope = &fault_scope;
  // The generated epilogue restores the host FPCR/FPSR on normal returns, but
  // a JIT fault unwinds with siglongjmp and bypasses that epilogue. Save and
  // restore them here so a fault cannot leave Guest FP control state armed on
  // the host thread.
  uint64_t host_fpcr = 0;
  uint64_t host_fpsr = 0;
  asm volatile("mrs %0, fpcr" : "=r"(host_fpcr) : : "memory");
  asm volatile("mrs %0, fpsr" : "=r"(host_fpsr) : : "memory");
  const int recovered = sigsetjmp(fault_scope.jump, 1);
  if (recovered == 0) {
    entry(&context_);
    current_jit_fault_scope = fault_scope.previous;
    asm volatile("msr fpcr, %0" : : "r"(host_fpcr) : "memory");
    asm volatile("msr fpsr, %0" : : "r"(host_fpsr) : "memory");
  } else {
    asm volatile("msr fpcr, %0" : : "r"(host_fpcr) : "memory");
    asm volatile("msr fpsr, %0" : : "r"(host_fpsr) : "memory");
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
  *executed = found->second.native_instruction_count;
  A64JitExecutionStorage().fetch_add(1, std::memory_order_relaxed);
  A64JitInstructionStorage().fetch_add(found->second.native_instruction_count,
                                       std::memory_order_relaxed);
  if (found->second.runtime_boundary) {
    A64JitBoundaryStorage().fetch_add(1, std::memory_order_relaxed);
    return BlockRunResult::kRuntimeBoundary;
  }
  return BlockRunResult::kExecuted;
#endif
}

} // namespace dexvm::nativevm
