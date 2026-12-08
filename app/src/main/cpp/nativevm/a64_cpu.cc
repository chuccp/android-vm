#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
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

#include "nativevm/guest_native_types.h"

namespace dexvm::nativevm {
namespace {

constexpr int kRegSp = 31;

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
  const uint32_t reduction = instruction & 0xBF3FFC00u;
  if (reduction == 0x0E30A800u || reduction == 0x0E31A800u ||
      reduction == 0x2E30A800u || reduction == 0x2E31A800u ||
      reduction == 0x0E31B800u) {
    return true;
  }
  const uint32_t long_operation = instruction & 0xBF20FC00u;
  if (long_operation == 0x0E200000u || long_operation == 0x2E200000u ||
      long_operation == 0x0E201000u || long_operation == 0x2E201000u) {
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
  const uint32_t permute = instruction & 0xBFE0FC00u;
  return permute == 0x0E001800u || permute == 0x0E003800u ||
         permute == 0x0E002800u;
}

bool IsNativeSafeScalarFpInstruction(uint32_t instruction) {
  if ((instruction & 0xFFFFFC00u) == 0x9E670000u ||
      (instruction & 0xFFFFFC00u) == 0x9E660000u ||
      (instruction & 0xFFFFFC00u) == 0x1E270000u ||
      (instruction & 0xFFFFFC00u) == 0x1E260000u ||
      (instruction & 0xFF201FE0u) == 0x1E201000u) {
    return true;
  }
  if ((instruction & 0x5F200000u) != 0x1E200000u) return false;
  const unsigned operation = (instruction >> 15) & 0x3Fu;
  return operation == 1 || operation == 2;
}

bool IsNativeSafeVectorFpInstruction(uint32_t instruction) {
  const uint32_t unary = instruction & 0x3FFFFC00u;
  return unary == 0x0EA0F800u || unary == 0x0EE0F800u ||
         unary == 0x2EA0F800u || unary == 0x2EE0F800u ||
         unary == 0x0EF8F800u || unary == 0x2EF8F800u;
}

bool IsNativeRuntimeBoundary(uint32_t instruction) {
  const bool literal_load =
      (instruction & 0x3B000000u) == 0x18000000u;
  const uint32_t vector_class = instruction & 0x0E000000u;
  if (!literal_load && !IsNativeIntegerVectorInstruction(instruction) &&
      !IsNativeSafeVectorFpInstruction(instruction) &&
      !IsNativeSafeScalarFpInstruction(instruction) &&
      (instruction & 0x80000000u) == 0 &&
      (vector_class == 0x0E000000u || vector_class == 0x0C000000u)) {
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
  if ((instruction & 0x5F000000u) == 0x1E000000u &&
      !IsNativeSafeScalarFpInstruction(instruction)) {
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

bool IsNativeScalarFpInstruction(uint32_t instruction) {
  return (instruction & 0x5F000000u) == 0x1E000000u;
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

struct ScalarMemoryOperation {
  bool load;
  bool prefetch;
  bool sign_extend;
  bool destination_64;
};

ScalarMemoryOperation DecodeScalarMemoryOperation(unsigned size, unsigned opc) {
  const bool store = opc == 0;
  const bool prefetch = opc == 3 && size >= 2;
  return {
      .load = !store && !prefetch,
      .prefetch = prefetch,
      .sign_extend = opc >= 2,
      .destination_64 = opc == 2 || (opc == 1 && size == 3),
  };
}

uint64_t SignExtend(uint64_t value, unsigned bits) {
  if (bits >= 64) return value;
  const uint64_t sign = 1ULL << (bits - 1);
  const uint64_t mask = (1ULL << bits) - 1;
  value &= mask;
  return (value ^ sign) - sign;
}

uint64_t WidthMask(unsigned bits) {
  return bits >= 64 ? std::numeric_limits<uint64_t>::max()
                    : ((1ULL << bits) - 1);
}

uint64_t ExtendRegisterOffset(uint64_t value, unsigned option, unsigned shift) {
  uint64_t extended = 0;
  switch (option) {
  case 0: // UXTB
    extended = value & 0xFFu;
    break;
  case 1: // UXTH
    extended = value & 0xFFFFu;
    break;
  case 2: // UXTW
    extended = value & 0xFFFFFFFFu;
    break;
  case 3: // LSL, also encoded as UXTX
    extended = value;
    break;
  case 4: // SXTB
    extended =
        static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(value)));
    break;
  case 5: // SXTH
    extended = static_cast<uint64_t>(
        static_cast<int64_t>(static_cast<int16_t>(value)));
    break;
  case 6: // SXTW
    extended = static_cast<uint64_t>(
        static_cast<int64_t>(static_cast<int32_t>(value)));
    break;
  case 7: // SXTX
    extended = value;
    break;
  }
  return extended << shift;
}

uint64_t RotateRightWidth(uint64_t value, unsigned rotation, unsigned bits) {
  const uint64_t mask = WidthMask(bits);
  value &= mask;
  rotation &= bits - 1;
  if (rotation == 0) return value;
  return ((value >> rotation) | (value << (bits - rotation))) & mask;
}

unsigned LeadingZeroCount(uint64_t value, unsigned bits) {
  if (bits == 32) value &= 0xFFFFFFFFu;
  unsigned count = 0;
  for (unsigned bit = bits; bit != 0; --bit) {
    if ((value & (uint64_t{1} << (bit - 1))) != 0) break;
    ++count;
  }
  return count;
}

bool DecodeLogicalImmediate(uint32_t n, uint32_t immr, uint32_t imms,
                            unsigned bits, uint64_t* out) {
  if (out == nullptr) return false;
  const uint32_t encoded = (n << 6) | ((~imms) & 0x3Fu);
  int length = 0;
  for (int bit = 6; bit >= 0; --bit) {
    if ((encoded & (1u << bit)) != 0) {
      length = bit;
      break;
    }
  }
  if (length < 1 || length > 6) return false;
  const unsigned element_bits = 1u << length;
  const uint32_t level_mask = element_bits - 1u;
  const uint32_t s = imms & level_mask;
  const uint32_t r = immr & level_mask;
  if (element_bits > bits || s == level_mask) return false;
  uint64_t element = s + 1 >= 64 ? std::numeric_limits<uint64_t>::max()
                                 : (1ULL << (s + 1)) - 1;
  element = RotateRightWidth(element, r, element_bits);
  uint64_t result = 0;
  for (unsigned offset = 0; offset < bits; offset += element_bits) {
    result |= element << offset;
  }
  *out = result & WidthMask(bits);
  return true;
}

bool Is64(uint32_t instruction) {
  return (instruction & 0x80000000u) != 0;
}

uint64_t ExpandFpImmediate(uint32_t imm8, bool double_precision) {
  const uint64_t sign = (imm8 >> 7) & 1u;
  const uint64_t exponent_high = (~(imm8 >> 6)) & 1u;
  const uint64_t repeated = (imm8 >> 6) & 1u;
  const uint64_t exponent_mid = (imm8 >> 4) & 0x3u;
  const uint64_t fraction = static_cast<uint64_t>(imm8 & 0xFu) << 48;
  if (double_precision) {
    const uint64_t exponent =
        (exponent_high << 10) | (repeated ? 0xFFull << 2 : 0) | exponent_mid;
    return (sign << 63) | (exponent << 52) | fraction;
  }
  const uint64_t exponent =
      (exponent_high << 7) | (repeated ? 0x1Full << 2 : 0) | exponent_mid;
  return ((sign << 31) | (exponent << 23) | (fraction >> 29)) & 0xFFFFFFFFu;
}

double ReadScalarDouble(const A64ThreadContext& context, int reg) {
  double value = 0;
  std::memcpy(&value, context.vector[reg], sizeof(value));
  return value;
}

float ReadScalarFloat(const A64ThreadContext& context, int reg) {
  float value = 0;
  std::memcpy(&value, context.vector[reg], sizeof(value));
  return value;
}

void WriteScalarDouble(A64ThreadContext& context, int reg, double value) {
  std::memcpy(context.vector[reg], &value, sizeof(value));
}

void WriteScalarFloat(A64ThreadContext& context, int reg, float value) {
  std::memcpy(context.vector[reg], &value, sizeof(value));
}

constexpr uint32_t kFpInvalid = 1u << 0;
constexpr uint32_t kFpDivideByZero = 1u << 1;
constexpr uint32_t kFpOverflow = 1u << 2;
constexpr uint32_t kFpUnderflow = 1u << 3;
constexpr uint32_t kFpInexact = 1u << 4;
constexpr uint32_t kFpCumulativeMask = 0x1Fu;

void SetFpFlags(A64ThreadContext& context, uint32_t flags) {
  context.fpsr |= flags & kFpCumulativeMask;
}

bool FpExceptionTrapped(const A64ThreadContext& context, uint32_t flags) {
  const uint32_t raised = flags & kFpCumulativeMask;
  const uint32_t enabled = (context.fpcr >> 8) & kFpCumulativeMask;
  return (raised & enabled) != 0;
}

uint32_t ClassifyFpArithmetic(long double left, long double right,
                              long double result, unsigned operation,
                              bool single_precision) {
  uint32_t flags = 0;
  if (operation == 1) {
    if ((left == 0 && right == 0) || (std::isinf(left) && std::isinf(right))) {
      flags |= kFpInvalid;
    } else if (right == 0) {
      flags |= kFpDivideByZero;
    }
  }
  if (std::isfinite(left) && std::isfinite(right) && std::isinf(result)) {
    flags |= kFpOverflow | kFpInexact;
  }
  if (std::isfinite(result) && result != 0 &&
      std::fabs(result) <
          (single_precision
               ? static_cast<long double>(std::numeric_limits<float>::min())
               : static_cast<long double>(std::numeric_limits<double>::min()))) {
    flags |= kFpUnderflow | kFpInexact;
  }
  return flags;
}

float RoundToOddFloat(double value) {
  if (!std::isfinite(value) || value == 0.0) {
    return static_cast<float>(value);
  }
  const bool negative = std::signbit(value);
  const double magnitude = std::fabs(value);
  float result = 0;
  const double minimum_normal = std::ldexp(1.0, -126);
  if (magnitude < minimum_normal) {
    const long double scaled =
        static_cast<long double>(magnitude) * std::ldexp(1.0L, 149);
    uint64_t significand = static_cast<uint64_t>(scaled);
    if (scaled != static_cast<long double>(significand)) significand |= 1u;
    result = static_cast<float>(std::ldexp(
        static_cast<long double>(significand), -149));
  } else {
    int exponent = 0;
    const double fraction = std::frexp(magnitude, &exponent);
    const long double scaled =
        std::ldexp(static_cast<long double>(fraction), 24);
    uint64_t significand = static_cast<uint64_t>(scaled);
    if (scaled != static_cast<long double>(significand)) significand |= 1u;
    result = static_cast<float>(
        std::ldexp(static_cast<long double>(significand), exponent - 24));
  }
  return negative ? -result : result;
}

double RoundFloating(double value, uint32_t fpcr) {
  if (!std::isfinite(value) || value == 0.0) return value;
  const unsigned mode = (fpcr >> 22) & 0x3u;
  if (mode == 1) return std::ceil(value);
  if (mode == 2) return std::floor(value);
  if (mode == 3) return std::trunc(value);
  const double lower = std::floor(value);
  const double fraction = value - lower;
  if (fraction < 0.5) return lower;
  if (fraction > 0.5) return lower + 1.0;
  const double candidate = std::fmod(std::fabs(lower), 2.0) == 0.0
                               ? lower
                               : lower + 1.0;
  return std::signbit(value) && candidate == 0.0 ? -0.0 : candidate;
}

uint64_t ConvertFpToInteger(long double value, bool width64,
                            bool unsigned_result, unsigned rounding_mode,
                            uint32_t* raised_flags) {
  const uint32_t fake_fpcr = rounding_mode << 22;
  const long double rounded = RoundFloating(static_cast<double>(value),
                                            fake_fpcr);
  if (std::isnan(rounded)) {
    if (raised_flags != nullptr) *raised_flags |= kFpInvalid;
    return 0;
  }
  if (width64) {
    const long double minimum =
        unsigned_result ? 0.0L
                        : -9223372036854775808.0L;
    const long double maximum_exclusive =
        unsigned_result ? 18446744073709551616.0L
                        : 9223372036854775808.0L;
    if (rounded < minimum && !unsigned_result) {
      if (raised_flags != nullptr) {
        *raised_flags |= kFpOverflow | kFpInexact;
      }
      return static_cast<uint64_t>(static_cast<int64_t>(INT64_MIN));
    }
    if (rounded >= maximum_exclusive) {
      if (raised_flags != nullptr) {
        *raised_flags |= kFpOverflow | kFpInexact;
      }
      return unsigned_result ? UINT64_MAX
                             : static_cast<uint64_t>(INT64_MAX);
    }
    if (rounded < minimum) {
      if (raised_flags != nullptr) {
        *raised_flags |= kFpOverflow | kFpInexact;
      }
      return 0;
    }
    if (unsigned_result) return static_cast<uint64_t>(rounded);
    return static_cast<uint64_t>(static_cast<int64_t>(rounded));
  }
  const long double minimum = unsigned_result ? 0.0L : -2147483648.0L;
  const long double maximum_exclusive =
      unsigned_result ? 4294967296.0L : 2147483648.0L;
  if (rounded < minimum && !unsigned_result) {
    if (raised_flags != nullptr) {
      *raised_flags |= kFpOverflow | kFpInexact;
    }
    return static_cast<uint32_t>(INT32_MIN);
  }
  if (rounded >= maximum_exclusive) {
    if (raised_flags != nullptr) {
      *raised_flags |= kFpOverflow | kFpInexact;
    }
    return unsigned_result ? UINT32_MAX : INT32_MAX;
  }
  if (rounded < minimum) {
    if (raised_flags != nullptr) {
      *raised_flags |= kFpOverflow | kFpInexact;
    }
    return 0;
  }
  return unsigned_result ? static_cast<uint32_t>(rounded)
                         : static_cast<uint32_t>(static_cast<int32_t>(rounded));
}

float HalfToFloat(uint16_t half) {
  const uint32_t sign = static_cast<uint32_t>(half & 0x8000u) << 16;
  const uint32_t exponent = (half >> 10) & 0x1Fu;
  const uint32_t fraction = half & 0x3FFu;
  uint32_t bits = 0;
  if (exponent == 0) {
    if (fraction == 0) {
      bits = sign;
    } else {
      unsigned shift = 0;
      uint32_t value = fraction;
      while ((value & 0x400u) == 0) {
        value <<= 1;
        ++shift;
      }
      value &= 0x3FFu;
      bits = sign | ((127u - 14u - shift) << 23) | (value << 13);
    }
  } else if (exponent == 0x1Fu) {
    bits = sign | 0x7F800000u | (fraction << 13);
  } else {
    bits = sign | ((exponent + (127u - 15u)) << 23) | (fraction << 13);
  }
  float result = 0;
  std::memcpy(&result, &bits, sizeof(result));
  return result;
}

uint16_t FloatToHalf(float value);

long double ReadFpValue(const A64ThreadContext& context, int reg,
                        unsigned type) {
  if (type == 1) return ReadScalarDouble(context, reg);
  if (type == 3) {
    uint16_t half = 0;
    std::memcpy(&half, context.vector[reg], sizeof(half));
    return HalfToFloat(half);
  }
  return ReadScalarFloat(context, reg);
}

void WriteFpValue(A64ThreadContext& context, int reg, unsigned type,
                  long double value) {
  if (type == 1) {
    WriteScalarDouble(context, reg, static_cast<double>(value));
  } else if (type == 3) {
    const uint16_t half = FloatToHalf(static_cast<float>(value));
    std::memcpy(context.vector[reg], &half, sizeof(half));
  } else {
    WriteScalarFloat(context, reg, static_cast<float>(value));
  }
}

uint16_t FloatToHalf(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  const uint16_t sign = static_cast<uint16_t>((bits >> 16) & 0x8000u);
  const uint32_t exponent = (bits >> 23) & 0xFFu;
  const uint32_t fraction = bits & 0x7FFFFFu;
  if (exponent == 0xFFu) {
    return static_cast<uint16_t>(
        sign | 0x7C00u | (fraction == 0 ? 0 : 0x200u) |
        static_cast<uint16_t>(fraction >> 13));
  }
  const int32_t half_exponent = static_cast<int32_t>(exponent) - 127 + 15;
  if (half_exponent >= 0x1F) {
    return static_cast<uint16_t>(sign | 0x7C00u);
  }
  if (half_exponent <= 0) {
    if (half_exponent < -10) return sign;
    const uint32_t mantissa = fraction | 0x800000u;
    const unsigned shift = static_cast<unsigned>(14 - half_exponent);
    uint32_t rounded = mantissa >> shift;
    const uint32_t remainder = mantissa & ((1u << shift) - 1u);
    const uint32_t halfway = 1u << (shift - 1u);
    if (remainder > halfway || (remainder == halfway && (rounded & 1u) != 0)) {
      ++rounded;
    }
    return static_cast<uint16_t>(sign | rounded);
  }
  uint32_t rounded_fraction = fraction >> 13;
  const uint32_t remainder = fraction & 0x1FFFu;
  if (remainder > 0x1000u ||
      (remainder == 0x1000u && (rounded_fraction & 1u) != 0)) {
    ++rounded_fraction;
    if (rounded_fraction == 0x400u) {
      rounded_fraction = 0;
      if (half_exponent + 1 >= 0x1F) return sign | 0x7C00u;
      return static_cast<uint16_t>(sign | ((half_exponent + 1) << 10));
    }
  }
  return static_cast<uint16_t>(sign | (half_exponent << 10) |
                               rounded_fraction);
}

long double ReadVectorFp(const A64ThreadContext& context, int reg,
                         size_t offset, unsigned scalar_type) {
  if (scalar_type == 1) {
    double value = 0;
    std::memcpy(&value, context.vector[reg] + offset, sizeof(value));
    return value;
  }
  if (scalar_type == 2) {
    uint16_t half = 0;
    std::memcpy(&half, context.vector[reg] + offset, sizeof(half));
    return HalfToFloat(half);
  }
  float value = 0;
  std::memcpy(&value, context.vector[reg] + offset, sizeof(value));
  return value;
}

void WriteVectorFp(A64ThreadContext& context, int reg, size_t offset,
                   unsigned scalar_type, long double value) {
  if (scalar_type == 1) {
    const double output = static_cast<double>(value);
    std::memcpy(context.vector[reg] + offset, &output, sizeof(output));
  } else if (scalar_type == 2) {
    const uint16_t output = FloatToHalf(static_cast<float>(value));
    std::memcpy(context.vector[reg] + offset, &output, sizeof(output));
  } else {
    const float output = static_cast<float>(value);
    std::memcpy(context.vector[reg] + offset, &output, sizeof(output));
  }
}

uint32_t Crc32Instruction(uint32_t crc, uint64_t data, unsigned bytes,
                          bool castagnoli) {
  const uint32_t polynomial = castagnoli ? 0x82F63B78u : 0xEDB88320u;
  for (unsigned bit = 0; bit < bytes * 8; ++bit) {
    const uint32_t input_bit =
        static_cast<uint32_t>((data >> bit) & 1u);
    const uint32_t mix = (crc ^ input_bit) & 1u;
    crc >>= 1;
    if (mix != 0) crc ^= polynomial;
  }
  return crc;
}

int64_t SignedLane(uint64_t value, unsigned bits) {
  return static_cast<int64_t>(SignExtend(value, bits));
}

uint64_t SaturatingAdd(uint64_t left, uint64_t right, unsigned bits,
                       bool signed_values, bool* saturated) {
  if (signed_values) {
    const __int128 sum = static_cast<__int128>(SignedLane(left, bits)) +
                         SignedLane(right, bits);
    const __int128 minimum = -(static_cast<__int128>(1) << (bits - 1));
    const __int128 maximum =
        (static_cast<__int128>(1) << (bits - 1)) - 1;
    if (sum < minimum) {
      if (saturated != nullptr) *saturated = true;
      return uint64_t{1} << (bits - 1);
    }
    if (sum > maximum) {
      if (saturated != nullptr) *saturated = true;
      return WidthMask(bits - 1);
    }
    return static_cast<uint64_t>(sum) & WidthMask(bits);
  }
  const unsigned __int128 sum =
      static_cast<unsigned __int128>(left & WidthMask(bits)) +
      (right & WidthMask(bits));
  if (sum > WidthMask(bits)) {
    if (saturated != nullptr) *saturated = true;
    return WidthMask(bits);
  }
  return static_cast<uint64_t>(sum);
}

uint64_t SaturatingSub(uint64_t left, uint64_t right, unsigned bits,
                       bool signed_values, bool* saturated) {
  if (signed_values) {
    const __int128 difference =
        static_cast<__int128>(SignedLane(left, bits)) -
        SignedLane(right, bits);
    const __int128 minimum = -(static_cast<__int128>(1) << (bits - 1));
    const __int128 maximum =
        (static_cast<__int128>(1) << (bits - 1)) - 1;
    if (difference < minimum) {
      if (saturated != nullptr) *saturated = true;
      return uint64_t{1} << (bits - 1);
    }
    if (difference > maximum) {
      if (saturated != nullptr) *saturated = true;
      return WidthMask(bits - 1);
    }
    return static_cast<uint64_t>(difference) & WidthMask(bits);
  }
  const uint64_t lhs = left & WidthMask(bits);
  const uint64_t rhs = right & WidthMask(bits);
  if (lhs < rhs) {
    if (saturated != nullptr) *saturated = true;
    return 0;
  }
  return lhs - rhs;
}

} // namespace

A64Cpu::A64Cpu(GuestAddressSpace& address_space, A64ThreadContext& context,
               ExternalCall external_call)
    : address_space_(address_space), context_(context),
      external_call_(std::move(external_call)) {}

A64Cpu::~A64Cpu() {
  PurgeNativeBlocks();
}

void A64Cpu::PurgeNativeBlocks() {
  for (const auto& [guest_pc, block] : native_blocks_) {
    (void)guest_pc;
    if (block.code != nullptr && block.code_size != 0) {
      ::munmap(block.code, block.code_size);
      A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    }
  }
  native_blocks_.clear();
  native_block_order_.clear();
}

bool A64Cpu::SetStack(uintptr_t stack_base, size_t stack_size,
                      std::string* error) {
  if (stack_size < 4096 || !address_space_.IsWritable(stack_base, stack_size)) {
    if (error != nullptr) *error = "nativevm: invalid guest stack";
    return false;
  }
  context_.stack_top = stack_base + stack_size;
  context_.sp = context_.stack_top & ~uint64_t{15};
  context_.tpidr_el0 = stack_base + 0x100;
  return true;
}

uint64_t A64Cpu::ReadX(int index) const {
  if (index == kRegSp) return context_.sp;
  if (index < 0 || index >= 31) return 0;
  return context_.x[index];
}

float A64Cpu::ReadFloat(int index) const {
  if (index < 0 || index >= 32) return 0.0f;
  float value = 0.0f;
  std::memcpy(&value, context_.vector[index], sizeof(value));
  return value;
}

double A64Cpu::ReadDouble(int index) const {
  if (index < 0 || index >= 32) return 0.0;
  double value = 0.0;
  std::memcpy(&value, context_.vector[index], sizeof(value));
  return value;
}

void A64Cpu::SetFloatReturn(float value) {
  std::memcpy(context_.vector[0], &value, sizeof(value));
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  WriteW(0, bits);
}

void A64Cpu::SetDoubleReturn(double value) {
  std::memcpy(context_.vector[0], &value, sizeof(value));
  uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  WriteX(0, bits);
}

uint64_t A64Cpu::ReadZ(int index) const {
  return index == kRegSp ? 0 : ReadX(index);
}

uint64_t A64Cpu::ReadSp() const {
  return context_.sp;
}

void A64Cpu::WriteX(int index, uint64_t value) {
  if (index == kRegSp) {
    context_.sp = value;
    return;
  }
  if (index >= 0 && index < 31) context_.x[index] = value;
}

void A64Cpu::WriteW(int index, uint32_t value) {
  WriteX(index, value);
}

void A64Cpu::WriteZ(int index, uint64_t value, bool width64) {
  if (index == kRegSp) return;
  if (width64) {
    WriteX(index, value);
  } else {
    WriteW(index, static_cast<uint32_t>(value));
  }
}

void A64Cpu::WriteSp(uint64_t value) {
  context_.sp = value;
}

void A64Cpu::SetNzcv(bool negative, bool zero, bool carry, bool overflow) {
  context_.nzcv = (negative ? 8u : 0u) | (zero ? 4u : 0u) | (carry ? 2u : 0u) |
                  (overflow ? 1u : 0u);
}

bool A64Cpu::ConditionHolds(uint32_t condition) const {
  const bool n = (context_.nzcv & 8u) != 0;
  const bool z = (context_.nzcv & 4u) != 0;
  const bool c = (context_.nzcv & 2u) != 0;
  const bool v = (context_.nzcv & 1u) != 0;
  bool base = false;
  switch (condition >> 1) {
  case 0:
    base = z;
    break;
  case 1:
    base = c;
    break;
  case 2:
    base = n;
    break;
  case 3:
    base = v;
    break;
  case 4:
    base = c && !z;
    break;
  case 5:
    base = n == v;
    break;
  case 6:
    base = n == v && !z;
    break;
  case 7:
    base = true;
    break;
  default:
    break;
  }
  return (condition & 1u) != 0 ? !base : base;
}

bool A64Cpu::HandleExternal(uint64_t token, std::string* error) {
  if (!external_call_ || !external_call_(token, *this, error)) {
    if (error != nullptr && error->empty()) {
      *error = "nativevm: external call failed";
    }
    return false;
  }
  if (termination_requested_) {
    context_.pc = kReturnSentinel;
    WriteX(0, requested_return_value_);
    return true;
  }
  context_.pc = ReadX(30);
  return true;
}

bool A64Cpu::PollCancellation() {
  if (termination_requested_ || !cancellation_check_ ||
      !cancellation_check_()) {
    return false;
  }
  RequestCancellation();
  context_.pc = kReturnSentinel;
  return true;
}

A64Cpu::BlockRunResult A64Cpu::ExecuteDecodedBlock(size_t* executed,
                                                   std::string* error) {
  if (executed == nullptr) return BlockRunResult::kNotApplicable;
  *executed = 0;
  if (!A64BlockCacheEnabled()) return BlockRunResult::kNotApplicable;
  const uint64_t start = context_.pc;
  const uint64_t code_epoch = address_space_.CodeEpoch();
  auto cached = block_cache_.find(start);
  if (cached == block_cache_.end() || cached->second.code_epoch != code_epoch) {
    DecodedBlock block;
    block.code_epoch = code_epoch;
    uint64_t pc = start;
    for (size_t count = 0; count < 32; ++count) {
      uint32_t instruction = 0;
      if (!address_space_.ReadU32(pc, &instruction)) break;
      block.instructions.push_back(instruction);
      pc += 4;
    }
    if (block.instructions.empty()) {
      block_cache_.erase(start);
      return BlockRunResult::kNotApplicable;
    }
    cached = block_cache_.insert_or_assign(start, std::move(block)).first;
  }
  const DecodedBlock& block = cached->second;
  for (uint32_t instruction : block.instructions) {
    const uint64_t expected_pc = context_.pc;
    injected_instruction_ = instruction;
    injected_instruction_active_ = true;
    if (!Step(error)) {
      injected_instruction_active_ = false;
      return BlockRunResult::kFailed;
    }
    injected_instruction_active_ = false;
    ++*executed;
    if (context_.pc != expected_pc + 4 ||
        address_space_.CodeEpoch() != block.code_epoch) {
      break;
    }
  }
  A64BlockExecutionStorage().fetch_add(1, std::memory_order_relaxed);
  return *executed == 0 ? BlockRunResult::kNotApplicable
                        : BlockRunResult::kExecuted;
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
  if (rd == 28 || rn == 28 || rm == 28 || ra == 28) return false;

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
  const bool logical_shifted =
      (instruction & 0x1F000000u) == 0x0A000000u;
  const bool logical_immediate =
      (instruction & 0x1F800000u) == 0x12000000u;
  const bool move_wide =
      (instruction & 0x1F800000u) == 0x12800000u;
  const bool bitfield =
      (instruction & 0x7F800000u) == 0x13000000u ||
      (instruction & 0x7F800000u) == 0x53000000u;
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
      (instruction & 0x3A000000u) == 0x28000000u &&
      (instruction & 0x04000000u) == 0;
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

  return add_sub_immediate || add_sub_shifted || add_sub_carry ||
         conditional_compare || conditional_select || multiply_add ||
         long_multiply || high_multiply || divide || logical_shifted ||
         logical_immediate || move_wide || bitfield || one_source ||
         sign_extend_word || crc || scalar_memory || scalar_fp ||
         integer_vector || safe_vector_fp;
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
        } else {
          emit(EncodeStrX(30, 29, kThreadTpidrOffset));
          emit(EncodeMsrX(0xDE82, 30));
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
  const int recovered = sigsetjmp(fault_scope.jump, 1);
  if (recovered == 0) {
    entry(&context_);
    current_jit_fault_scope = fault_scope.previous;
  } else {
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

bool A64Cpu::ExecuteVectorPairwise(uint32_t instruction, uint64_t current_pc,
                                   bool* handled, std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF20FC00u;
  const bool signed_maximum = operation == 0x0E20A400u;
  const bool signed_minimum = operation == 0x0E20AC00u;
  const bool unsigned_maximum = operation == 0x2E20A400u;
  const bool unsigned_minimum = operation == 0x2E20AC00u;
  if (!signed_maximum && !signed_minimum && !unsigned_maximum &&
      !unsigned_minimum) {
    return true;
  }
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  const size_t element_size = size_t{1} << size;
  const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
  if (size > 2 || element_size * 2 > vector_size) {
    return Fault(A64FaultKind::kIll, current_pc, "vector pairwise", error);
  }
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  const size_t lane_count = vector_size / element_size;
  uint8_t output[16] = {};
  for (size_t lane = 0; lane < lane_count; ++lane) {
    const int source = lane < lane_count / 2 ? left : right;
    const size_t source_lane = (lane % (lane_count / 2)) * 2;
    uint64_t a = 0;
    uint64_t b = 0;
    std::memcpy(&a,
                context_.vector[source] + source_lane * element_size,
                element_size);
    std::memcpy(&b,
                context_.vector[source] +
                    (source_lane + 1) * element_size,
                element_size);
    uint64_t result = 0;
    if (signed_maximum || signed_minimum) {
      const int64_t signed_a = static_cast<int64_t>(
          SignExtend(a, static_cast<unsigned>(element_size * 8)));
      const int64_t signed_b = static_cast<int64_t>(
          SignExtend(b, static_cast<unsigned>(element_size * 8)));
      result = static_cast<uint64_t>(
          signed_maximum ? std::max(signed_a, signed_b)
                         : std::min(signed_a, signed_b));
    } else {
      result = unsigned_maximum ? std::max(a, b) : std::min(a, b);
    }
    std::memcpy(output + lane * element_size, &result, element_size);
  }
  std::memcpy(context_.vector[destination], output, vector_size);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorComparison(uint32_t instruction,
                                     uint64_t current_pc, bool* handled,
                                     std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF20FC00u;
  const bool equal = operation == 0x2E208C00u;
  const bool test_bits = operation == 0x0E208C00u;
  const bool signed_greater_or_equal = operation == 0x0E203C00u;
  const bool signed_greater = operation == 0x0E203400u;
  const bool unsigned_greater = operation == 0x2E203400u;
  const bool unsigned_greater_or_equal = operation == 0x2E203C00u;
  if (!equal && !test_bits && !signed_greater_or_equal && !signed_greater &&
      !unsigned_greater && !unsigned_greater_or_equal) {
    return true;
  }
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  const size_t element_size = size_t{1} << size;
  const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
  if ((size == 3 && vector_size != 16) || element_size > vector_size) {
    return Fault(A64FaultKind::kIll, current_pc, "vector comparison", error);
  }
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  const unsigned bits = static_cast<unsigned>(element_size * 8);
  const uint64_t lane_mask = WidthMask(bits);
  uint8_t output[16] = {};
  for (size_t offset = 0; offset < vector_size; offset += element_size) {
    uint64_t a = 0;
    uint64_t b = 0;
    std::memcpy(&a, context_.vector[left] + offset, element_size);
    std::memcpy(&b, context_.vector[right] + offset, element_size);
    bool match = false;
    if (test_bits) {
      match = (a & b) != 0;
    } else if (signed_greater_or_equal || signed_greater) {
      const int64_t signed_a =
          static_cast<int64_t>(SignExtend(a, bits));
      const int64_t signed_b =
          static_cast<int64_t>(SignExtend(b, bits));
      match = signed_greater_or_equal ? signed_a >= signed_b
                                      : signed_a > signed_b;
    } else if (unsigned_greater_or_equal || unsigned_greater) {
      match = unsigned_greater_or_equal ? a >= b : a > b;
    } else {
      match = a == b;
    }
    const uint64_t result = match ? lane_mask : 0;
    std::memcpy(output + offset, &result, element_size);
  }
  std::memcpy(context_.vector[destination], output, vector_size);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorIntegerUnary(uint32_t instruction,
                                       uint64_t current_pc, bool* handled,
                                       std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF3FFC00u;
  const bool absolute = operation == 0x0E20B800u;
  const bool negate = operation == 0x2E20B800u;
  const bool reverse64 = operation == 0x0E200800u;
  const bool reverse32 = operation == 0x2E200800u;
  const bool reverse16 = operation == 0x0E201800u;
  const bool reverse_bits =
      (instruction & 0xBFFFFC00u) == 0x2E605800u;
  const bool bitwise_not = !reverse_bits && operation == 0x2E205800u;
  const bool count_leading_zeros = operation == 0x2E204800u;
  if (!absolute && !negate && !reverse64 && !reverse32 && !reverse16 &&
      !bitwise_not && !count_leading_zeros && !reverse_bits) {
    return true;
  }
  *handled = true;
  const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
  uint8_t output[16] = {};
  if (bitwise_not || reverse_bits) {
    for (size_t index = 0; index < vector_size; ++index) {
      uint8_t value = context_.vector[source][index];
      if (bitwise_not) {
        output[index] = static_cast<uint8_t>(~value);
      } else {
        uint8_t reversed = 0;
        for (unsigned bit = 0; bit < 8; ++bit) {
          reversed |= ((value >> bit) & 1u) << (7 - bit);
        }
        output[index] = reversed;
      }
    }
  } else if (count_leading_zeros) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 2) {
      return Fault(A64FaultKind::kIll, current_pc,
                   "vector count-leading-zeros", error);
    }
    const size_t element_size = size_t{1} << size;
    const unsigned bits = static_cast<unsigned>(element_size * 8);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[source] + offset, element_size);
      uint64_t count = 0;
      while (count < bits && (value & (uint64_t{1} << (bits - 1 - count))) ==
                                 0) {
        ++count;
      }
      std::memcpy(output + offset, &count, element_size);
    }
  } else {
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    if (absolute || negate) {
      if (size > 2) {
        return Fault(A64FaultKind::kIll, current_pc,
                     "vector integer unary", error);
      }
      const unsigned bits = static_cast<unsigned>(element_size * 8);
      for (size_t offset = 0; offset < vector_size;
           offset += element_size) {
        uint64_t value = 0;
        std::memcpy(&value, context_.vector[source] + offset, element_size);
        const uint64_t signed_value =
            static_cast<uint64_t>(SignExtend(value, bits));
        const uint64_t result =
            absolute && (signed_value >> (bits - 1)) == 0
                ? signed_value
                : 0u - signed_value;
        std::memcpy(output + offset, &result, element_size);
      }
    } else {
      const size_t group_size = reverse16 ? 2u : reverse32 ? 4u : 8u;
      if (element_size > group_size || vector_size % group_size != 0) {
        return Fault(A64FaultKind::kIll, current_pc,
                     "vector integer reverse", error);
      }
      const size_t lanes_per_group = group_size / element_size;
      for (size_t group = 0; group < vector_size; group += group_size) {
        for (size_t lane = 0; lane < lanes_per_group; ++lane) {
          std::memcpy(output + group + lane * element_size,
                      context_.vector[source] + group +
                          (lanes_per_group - 1 - lane) * element_size,
                      element_size);
        }
      }
    }
  }
  std::memcpy(context_.vector[destination], output, vector_size);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorSaturatingNarrow(uint32_t instruction,
                                           uint64_t current_pc, bool* handled,
                                           std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF3FFC00u;
  const bool signed_values = operation == 0x0E214800u;
  const bool unsigned_values = operation == 0x2E214800u;
  if (!signed_values && !unsigned_values) return true;
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  if (size > 2) {
    return Fault(A64FaultKind::kIll, current_pc, "vector saturating narrow",
                 error);
  }
  const size_t destination_size = size_t{1} << size;
  const size_t source_size = destination_size * 2;
  const size_t lane_count = 8u / destination_size;
  const bool upper_half = (instruction & 0x40000000u) != 0;
  const size_t destination_offset = upper_half ? 8u : 0;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
  const unsigned source_bits = static_cast<unsigned>(source_size * 8);
  const unsigned destination_bits =
      static_cast<unsigned>(destination_size * 8);
  const __int128 minimum =
      signed_values ? -(static_cast<__int128>(1) << (destination_bits - 1))
                    : 0;
  const __int128 maximum =
      signed_values
          ? (static_cast<__int128>(1) << (destination_bits - 1)) - 1
          : (static_cast<__int128>(1) << destination_bits) - 1;
  uint8_t output[16] = {};
  std::memcpy(output, context_.vector[destination], 16);
  bool saturated = false;
  for (size_t lane = 0; lane < lane_count; ++lane) {
    uint64_t raw = 0;
    std::memcpy(&raw, context_.vector[source] + lane * source_size,
                source_size);
    const __int128 value =
        signed_values
            ? static_cast<__int128>(
                  static_cast<int64_t>(SignExtend(raw, source_bits)))
            : static_cast<__int128>(raw);
    const __int128 clamped = std::clamp(value, minimum, maximum);
    saturated |= clamped != value;
    const uint64_t result = static_cast<uint64_t>(clamped);
    std::memcpy(output + destination_offset + lane * destination_size, &result,
                destination_size);
  }
  if (saturated) context_.fpsr |= 1u << 27;
  std::memcpy(context_.vector[destination], output, upper_half ? 16u : 8u);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorSaturatingMultiplyHigh(
    uint32_t instruction, uint64_t current_pc, bool* handled,
    std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xBF20FC00u;
  const bool multiply_high = operation == 0x0E20B400u;
  const bool rounding_multiply_high = operation == 0x2E20B400u;
  if (!multiply_high && !rounding_multiply_high) return true;
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  if (size < 1 || size > 2) {
    return Fault(A64FaultKind::kIll, current_pc,
                 "vector saturating multiply high", error);
  }
  const size_t element_size = size_t{1} << size;
  const unsigned bits = static_cast<unsigned>(element_size * 8);
  const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  const __int128 minimum =
      -(static_cast<__int128>(1) << (bits - 1));
  const __int128 maximum =
      (static_cast<__int128>(1) << (bits - 1)) - 1;
  const __int128 rounding =
      rounding_multiply_high ? static_cast<__int128>(1) << (bits - 1) : 0;
  bool saturated = false;
  for (size_t offset = 0; offset < vector_size; offset += element_size) {
    uint64_t raw_left = 0;
    uint64_t raw_right = 0;
    std::memcpy(&raw_left, context_.vector[left] + offset, element_size);
    std::memcpy(&raw_right, context_.vector[right] + offset, element_size);
    const int64_t a =
        static_cast<int64_t>(SignExtend(raw_left, bits));
    const int64_t b =
        static_cast<int64_t>(SignExtend(raw_right, bits));
    const __int128 doubled_product =
        static_cast<__int128>(a) * static_cast<__int128>(b) * 2;
    const __int128 result = (doubled_product + rounding) >> bits;
    const __int128 clamped = std::clamp(result, minimum, maximum);
    saturated |= clamped != result;
    const uint64_t lane = static_cast<uint64_t>(clamped);
    std::memcpy(context_.vector[destination] + offset, &lane, element_size);
  }
  if (saturated) context_.fpsr |= 1u << 27;
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorShiftNarrow(uint32_t instruction,
                                      uint64_t current_pc, bool* handled,
                                      std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xAF00FC00u;
  const bool signed_result = operation == 0x0F009400u ||
                             operation == 0x0F009C00u;
  const bool unsigned_source = operation == 0x2F009400u ||
                               operation == 0x2F009C00u;
  const bool signed_source_to_unsigned = operation == 0x2F008400u ||
                                         operation == 0x2F008C00u;
  if (!signed_result && !unsigned_source && !signed_source_to_unsigned) {
    return true;
  }
  *handled = true;
  const uint32_t immh = (instruction >> 19) & 0xFu;
  if (immh == 0) {
    return Fault(A64FaultKind::kIll, current_pc, "vector shift narrow", error);
  }
  const unsigned source_bits =
      immh >= 4 ? 64u : immh >= 2 ? 32u : 16u;
  const uint32_t encoded_shift = (instruction >> 16) & 0x7Fu;
  if (encoded_shift >= source_bits) {
    return Fault(A64FaultKind::kIll, current_pc, "vector shift narrow", error);
  }
  const unsigned shift = source_bits - encoded_shift;
  const size_t source_size = source_bits / 8;
  const size_t destination_size = source_size / 2;
  const unsigned destination_bits = source_bits / 2;
  const size_t lane_count = 8u / destination_size;
  const bool rounding = (operation & 0xC00u) != 0x400u;
  const bool upper_half = (instruction & 0x40000000u) != 0;
  const size_t destination_offset = upper_half ? 8u : 0;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
  const bool source_is_signed = signed_result || signed_source_to_unsigned;
  const __int128 minimum =
      signed_result ? -(static_cast<__int128>(1) << (destination_bits - 1))
                    : 0;
  const __int128 maximum =
      signed_result
          ? (static_cast<__int128>(1) << (destination_bits - 1)) - 1
          : (static_cast<__int128>(1) << destination_bits) - 1;
  const __int128 rounding_value =
      rounding ? static_cast<__int128>(1) << (shift - 1) : 0;
  uint8_t output[16] = {};
  std::memcpy(output, context_.vector[destination], 16);
  bool saturated = false;
  for (size_t lane = 0; lane < lane_count; ++lane) {
    uint64_t raw = 0;
    std::memcpy(&raw, context_.vector[source] + lane * source_size,
                source_size);
    const __int128 original =
        source_is_signed
            ? static_cast<__int128>(
                  static_cast<int64_t>(SignExtend(raw, source_bits)))
            : static_cast<__int128>(raw);
    const __int128 rounded = original + rounding_value;
    __int128 shifted = 0;
    if (source_is_signed && rounded < 0) {
      const __int128 divisor = static_cast<__int128>(1) << shift;
      shifted = -((-rounded + divisor - 1) >> shift);
    } else {
      shifted = rounded >> shift;
    }
    const __int128 clamped = std::clamp(shifted, minimum, maximum);
    saturated |= clamped != shifted;
    const uint64_t result = static_cast<uint64_t>(clamped);
    std::memcpy(output + destination_offset + lane * destination_size, &result,
                destination_size);
  }
  if (saturated) context_.fpsr |= 1u << 27;
  std::memcpy(context_.vector[destination], output, upper_half ? 16u : 8u);
  context_.pc += 4;
  return true;
}

bool A64Cpu::ExecuteVectorLongMultiply(uint32_t instruction,
                                       uint64_t current_pc, bool* handled,
                                       std::string* error) {
  *handled = false;
  const uint32_t operation = instruction & 0xFF20FC00u;
  const bool saturating =
      operation == 0x0E20D000u || operation == 0x4E20D000u;
  const bool multiply = operation == 0x0E20C000u ||
                        operation == 0x4E20C000u ||
                        operation == 0x2E20C000u ||
                        operation == 0x6E20C000u;
  const bool multiply_accumulate = operation == 0x0E208000u ||
                                   operation == 0x4E208000u ||
                                   operation == 0x2E208000u ||
                                   operation == 0x6E208000u;
  if (!saturating && !multiply && !multiply_accumulate) return true;
  *handled = true;
  const unsigned size = (instruction >> 22) & 0x3u;
  if ((saturating && (size < 1 || size > 2)) || (!saturating && size > 2)) {
    return Fault(A64FaultKind::kIll, current_pc,
                 "vector long multiply", error);
  }
  const unsigned source_bits = 8u << size;
  const size_t source_size = size_t{1} << size;
  const size_t destination_size = source_size * 2;
  const size_t lane_count = 8u / source_size;
  const bool upper_half = (instruction & 0x40000000u) != 0;
  const size_t source_offset = upper_half ? 8u : 0;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  const bool unsigned_values = (operation & 0x20000000u) != 0 && !saturating;
  const unsigned destination_bits = source_bits * 2;
  const __int128 minimum =
      -(static_cast<__int128>(1) << (destination_bits - 1));
  const __int128 maximum =
      (static_cast<__int128>(1) << (destination_bits - 1)) - 1;
  bool saturated = false;
  uint64_t left_lanes[16] = {};
  uint64_t right_lanes[16] = {};
  for (size_t lane = 0; lane < lane_count; ++lane) {
    std::memcpy(&left_lanes[lane],
                context_.vector[left] + source_offset + lane * source_size,
                source_size);
    std::memcpy(&right_lanes[lane],
                context_.vector[right] + source_offset + lane * source_size,
                source_size);
  }
  uint8_t output[16] = {};
  std::memcpy(output, context_.vector[destination], 16);
  for (size_t lane = 0; lane < lane_count; ++lane) {
    const uint64_t raw_left = left_lanes[lane];
    const uint64_t raw_right = right_lanes[lane];
    unsigned __int128 result = 0;
    if (saturating) {
      const int64_t a =
          static_cast<int64_t>(SignExtend(raw_left, source_bits));
      const int64_t b =
          static_cast<int64_t>(SignExtend(raw_right, source_bits));
      const __int128 product =
          static_cast<__int128>(a) * static_cast<__int128>(b) * 2;
      const __int128 clamped = std::clamp(product, minimum, maximum);
      saturated |= clamped != product;
      result = static_cast<unsigned __int128>(clamped);
    } else {
      const unsigned __int128 a =
          unsigned_values
              ? static_cast<unsigned __int128>(raw_left)
              : static_cast<unsigned __int128>(
                    static_cast<uint64_t>(
                        SignExtend(raw_left, source_bits)));
      const unsigned __int128 b =
          unsigned_values
              ? static_cast<unsigned __int128>(raw_right)
              : static_cast<unsigned __int128>(
                    static_cast<uint64_t>(
                        SignExtend(raw_right, source_bits)));
      result = a * b;
      if (multiply_accumulate) {
        unsigned __int128 accumulator = 0;
        std::memcpy(&accumulator, output + lane * destination_size,
                    destination_size);
        result += accumulator;
      }
    }
    std::memcpy(output + lane * destination_size, &result, destination_size);
  }
  if (saturated) context_.fpsr |= 1u << 27;
  std::memcpy(context_.vector[destination], output, 16);
  context_.pc += 4;
  return true;
}

bool A64Cpu::Step(std::string* error) {
  fault_kind_ = A64FaultKind::kNone;
  fault_address_ = 0;
  if (boundary_check_ && !boundary_check_(*this, error)) return false;
  if (PollCancellation()) return true;
  uint32_t instruction = 0;
  const bool injected = injected_instruction_active_;
  if (injected) {
    instruction = injected_instruction_;
    injected_instruction_active_ = false;
  } else {
    if (!address_space_.ReadU32(context_.pc, &instruction)) {
      if (context_.pc >= kExternalThunkBase && context_.pc < kReturnSentinel) {
        return HandleExternal(context_.pc, error);
      }
      fault_kind_ = A64FaultKind::kSegv;
      fault_address_ = context_.pc;
      if (error != nullptr) {
        *error = "nativevm: instruction fetch outside guest memory at 0x" +
                 std::to_string(context_.pc);
      }
      return false;
    }
  }
  const uint64_t current_pc = context_.pc;
  static const bool trace = std::getenv("DEXVM_A64_TRACE") != nullptr;
  if (trace) {
    std::fprintf(stderr,
                 "A64 pc=0x%llx sp=0x%llx x0=0x%llx x30=0x%llx "
                 "nzcv=0x%x insn=0x%08x\n",
                 static_cast<unsigned long long>(context_.pc),
                 static_cast<unsigned long long>(context_.sp),
                 static_cast<unsigned long long>(ReadX(0)),
                 static_cast<unsigned long long>(ReadX(30)), context_.nzcv,
                 instruction);
  }

  if ((instruction & 0xFFE0001Fu) == 0xD4000001u) {
    if (!syscall_handler_ || !syscall_handler_(*this, error)) {
      if (error != nullptr && error->empty()) {
        *error = "nativevm: Guest SVC syscall failed";
      }
      return false;
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFE0001Fu) == 0xD4200000u) {
    fault_kind_ = A64FaultKind::kTrap;
    fault_address_ = current_pc;
    if (error != nullptr) {
      *error = "nativevm: Guest BRK at 0x" + std::to_string(current_pc);
    }
    return false;
  }
  if ((instruction & 0xFFFFF01Fu) == 0xD503201Fu) {
    // Guest hints include NOP, barriers, BTI and PAC instructions. PAC is
    // deliberately disabled for the virtual CPU, so signed return addresses
    // remain ordinary Guest pointers and authenticate as successful no-ops.
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFF09Fu) == 0xD503309Fu ||
      instruction == 0xD5033F9Fu || instruction == 0xD5033FBFu ||
      instruction == 0xD5033FDFu) {
    context_.pc += 4;
    return true;
  }
  if (instruction == 0xD50B7420u) {
    const uint64_t address =
        ReadZ(static_cast<int>(instruction & 0x1Fu)) & ~uint64_t{63};
    const std::array<uint8_t, 64> zero{};
    if (!address_space_.Write(address, zero.data(), zero.size())) {
      return MemoryFault(address, "DC ZVA", error);
    }
    context_.pc += 4;
    return true;
  }
  if (instruction == 0xD508751Fu || instruction == 0xD508711Fu) {
    std::string ignored;
    address_space_.InvalidateCode(0, UINT64_MAX, &ignored);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFF00000u) == 0xD5300000u ||
      (instruction & 0xFFF00000u) == 0xD5100000u) {
    const bool read = (instruction & 0x00200000u) != 0;
    const uint16_t system_register = (instruction >> 5) & 0xFFFFu;
    const int rt = static_cast<int>(instruction & 0x1Fu);
    uint64_t value = 0;
    if (read) {
      switch (system_register) {
      case 0xD801:
        value = 0x8444u;
        break;
      case 0xC000:
        value = 0x410FD034u;
        break;
      case 0xC005:
        value = 0x80000000u;
        break;
      case 0xC006:
        value = 0;
        break;
      case 0xC020:
        value = 0x000000000000FF11ULL;
        break;
      case 0xC021:
        value = 0;
        break;
      case 0xC030:
        value = 0x0000000000000100ULL;
        break;
      case 0xC031:
      case 0xC032:
      case 0xC038:
      case 0xC039:
      case 0xC03A:
        value = 0;
        break;
      case 0xC080:
        value = 0;
        break;
      case 0xDA10:
        value = static_cast<uint64_t>(context_.nzcv) << 28;
        break;
      case 0xDA11:
        value = context_.daif;
        break;
      case 0xDA20:
        value = context_.fpcr;
        break;
      case 0xDA21:
        value = context_.fpsr;
        break;
      case 0xDE82:
        value = context_.tpidr_el0;
        break;
      case 0xDE83:
        value = context_.tpidrro_el0;
        break;
      case 0xDF00:
        value = 1000000000ULL;
        break;
      case 0xDF01:
      case 0xDF02: {
        timespec now{};
        if (::clock_gettime(CLOCK_MONOTONIC_RAW, &now) != 0) {
          if (error != nullptr) *error = "nativevm: CNTVCT_EL0 read failed";
          return false;
        }
        value = static_cast<uint64_t>(now.tv_sec) * 1000000000ULL +
                static_cast<uint64_t>(now.tv_nsec);
        break;
      }
      case 0xDCE8: {
        timespec now{};
        if (::clock_gettime(CLOCK_MONOTONIC_RAW, &now) != 0) {
          if (error != nullptr) *error = "nativevm: PMCCNTR_EL0 read failed";
          return false;
        }
        value = static_cast<uint64_t>(now.tv_sec) * 1000000000ULL +
                static_cast<uint64_t>(now.tv_nsec);
        break;
      }
      default:
        if (error != nullptr) {
          char text[96];
          std::snprintf(text, sizeof(text),
                        "nativevm: unsupported MRS system register 0x%x",
                        system_register);
          *error = text;
          fault_kind_ = A64FaultKind::kIll;
          fault_address_ = current_pc;
        }
        return false;
      }
      WriteX(rt, value);
    } else {
      value = ReadZ(rt);
      switch (system_register) {
      case 0xDA10:
        context_.nzcv = static_cast<uint32_t>(value >> 28) & 0xFu;
        break;
      case 0xDA11:
        context_.daif = static_cast<uint32_t>(value) & 0x3C0u;
        break;
      case 0xDA20:
        context_.fpcr = static_cast<uint32_t>(value);
        break;
      case 0xDA21:
        context_.fpsr = static_cast<uint32_t>(value) & 0x0800001Fu;
        break;
      case 0xDE82:
        context_.tpidr_el0 = value;
        break;
      default:
        if (error != nullptr) {
          char text[96];
          std::snprintf(text, sizeof(text),
                        "nativevm: unsupported MSR system register 0x%x",
                        system_register);
          *error = text;
          fault_kind_ = A64FaultKind::kIll;
          fault_address_ = current_pc;
        }
        return false;
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFC00u) == 0x9E670000u ||
      (instruction & 0xFFFFFC00u) == 0x9E660000u ||
      (instruction & 0xFFFFFC00u) == 0x1E270000u ||
      (instruction & 0xFFFFFC00u) == 0x1E260000u) {
    const int low_register = static_cast<int>(instruction & 0x1Fu);
    const int high_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const bool to_vector = (instruction & 0x00010000u) != 0;
    const bool double_width = (instruction & 0x80000000u) != 0;
    const size_t width = double_width ? 8 : 4;
    if (to_vector) {
      const uint64_t value = ReadZ(high_register);
      std::memcpy(context_.vector[low_register], &value, width);
    } else {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[high_register], width);
      WriteZ(low_register, value, double_width);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFF201FE0u) == 0x1E201000u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const unsigned precision = (instruction >> 22) & 0x3u;
    const uint32_t imm8 = (instruction >> 13) & 0xFFu;
    if (precision == 0) {
      const uint32_t bits =
          static_cast<uint32_t>(ExpandFpImmediate(imm8, false));
      std::memcpy(context_.vector[destination], &bits, sizeof(bits));
    } else if (precision == 1) {
      const uint64_t bits = ExpandFpImmediate(imm8, true);
      std::memcpy(context_.vector[destination], &bits, sizeof(bits));
    } else {
      if (error != nullptr) *error = "nativevm: unsupported FMOV immediate";
      return false;
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t fp_scalar_opcode = instruction & 0xFF20FC00u;
  if (fp_scalar_opcode >= 0x1E200800u && fp_scalar_opcode <= 0x1E207800u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int operation = static_cast<int>((instruction >> 12) & 0x7u);
    if (double_precision) {
      const double a = ReadScalarDouble(context_, left);
      const double b = ReadScalarDouble(context_, right);
      double result = 0;
      switch (operation) {
      case 0:
        result = a * b;
        break;
      case 1:
        result = a / b;
        break;
      case 2:
        result = a + b;
        break;
      case 3:
        result = a - b;
        break;
      case 4:
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<double>::quiet_NaN()
                     : std::fmax(a, b);
        break;
      case 5:
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<double>::quiet_NaN()
                     : std::fmin(a, b);
        break;
      case 6:
        result = std::fmax(a, b);
        break;
      case 7:
        result = std::fmin(a, b);
        break;
      default:
        break;
      }
      const uint32_t raised =
          ClassifyFpArithmetic(a, b, result, static_cast<unsigned>(operation),
                               false);
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        return Fault(A64FaultKind::kFpe, current_pc, "scalar FP arithmetic",
                     error);
      }
      WriteScalarDouble(context_, destination, result);
    } else {
      const float a = ReadScalarFloat(context_, left);
      const float b = ReadScalarFloat(context_, right);
      float result = 0;
      switch (operation) {
      case 0:
        result = a * b;
        break;
      case 1:
        result = a / b;
        break;
      case 2:
        result = a + b;
        break;
      case 3:
        result = a - b;
        break;
      case 4:
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<float>::quiet_NaN()
                     : std::fmax(a, b);
        break;
      case 5:
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<float>::quiet_NaN()
                     : std::fmin(a, b);
        break;
      case 6:
        result = std::fmax(a, b);
        break;
      case 7:
        result = std::fmin(a, b);
        break;
      default:
        break;
      }
      const uint32_t raised =
          ClassifyFpArithmetic(a, b, result, static_cast<unsigned>(operation),
                               true);
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        return Fault(A64FaultKind::kFpe, current_pc, "scalar FP arithmetic",
                     error);
      }
      WriteScalarFloat(context_, destination, result);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x5F200000u) == 0x1E200000u &&
      (instruction & 0x0000FC00u) >= 0x00004000u &&
      (instruction & 0x0000FC00u) <= 0x0000FC00u) {
    const unsigned type = (instruction >> 22) & 0x3u;
    const unsigned operation = (instruction >> 15) & 0x3Fu;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const long double input = ReadFpValue(context_, source, type);
    if (operation == 1) {
      WriteFpValue(context_, destination, type, std::fabs(input));
    } else if (operation == 2) {
      WriteFpValue(context_, destination, type, -input);
    } else if (operation == 3) {
      uint32_t raised = 0;
      if (input < 0) raised |= kFpInvalid;
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        return Fault(A64FaultKind::kFpe, current_pc, "FP square root", error);
      }
      WriteFpValue(context_, destination, type, std::sqrt(input));
    } else if (operation == 4 && (type == 1 || type == 3)) {
      WriteFpValue(context_, destination, 0, input);
    } else if (operation == 5 && (type == 0 || type == 3)) {
      WriteFpValue(context_, destination, 1, input);
    } else if (operation == 7 && (type == 0 || type == 1)) {
      WriteFpValue(context_, destination, 3, input);
    } else if (operation >= 8 && operation <= 15) {
      const unsigned rounding_mode =
          operation == 8 ? 0u
          : operation == 9 ? 1u
          : operation == 10 ? 2u
          : operation == 11 ? 3u
          : 0u;
      const uint32_t rounding_fpcr =
          operation >= 13
              ? context_.fpcr
              : (context_.fpcr & ~uint64_t{0x00C00000u}) |
                    (static_cast<uint64_t>(rounding_mode) << 22);
      const long double rounded =
          RoundFloating(static_cast<double>(input), rounding_fpcr);
      if (operation == 12) {
        const long double away =
            input >= 0 ? std::floor(input + 0.5L) : std::ceil(input - 0.5L);
        WriteFpValue(context_, destination, type, away);
      } else {
        WriteFpValue(context_, destination, type, rounded);
      }
    } else {
      if (error != nullptr) {
        char text[96];
        std::snprintf(text, sizeof(text),
                      "nativevm: unsupported FP one-source opcode %u",
                      operation);
        *error = text;
      }
      return false;
    }
    context_.pc += 4;
    return true;
  }
  if (fp_scalar_opcode == 0x1E202000u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const bool compare_zero = (instruction & 0x8u) != 0;
    const long double a = ReadFpValue(context_, left, double_precision ? 1 : 0);
    const long double b =
        compare_zero ? 0.0L
                     : ReadFpValue(context_, right, double_precision ? 1 : 0);
    const bool unordered = std::isnan(a) || std::isnan(b);
    if (unordered) {
      SetNzcv(false, false, true, true);
    } else {
      const bool equal = a == b;
      const bool less = a < b;
      SetNzcv(less, equal, !less, false);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x5F200C10u) == 0x1E200400u) {
    const unsigned precision = (instruction >> 22) & 0x3u;
    if (precision > 1) {
      if (error != nullptr) *error = "nativevm: invalid FCCMP precision";
      return Fault(A64FaultKind::kIll, current_pc, "FCCMP", error);
    }
    const int condition = static_cast<int>((instruction >> 12) & 0xFu);
    if (!ConditionHolds(static_cast<uint32_t>(condition))) {
      context_.nzcv = instruction & 0xFu;
    } else {
      const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
      const long double a = ReadFpValue(context_, left, precision);
      const long double b = ReadFpValue(context_, right, precision);
      if (std::isnan(a) || std::isnan(b)) {
        SetNzcv(false, false, true, true);
      } else {
        SetNzcv(a < b, a == b, a >= b, false);
      }
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t fp_integer_class = instruction & 0x7F3E7C00u;
  if ((fp_integer_class == 0x1E220000u ||
       fp_integer_class == 0x1E380000u) &&
      (instruction & 0x00008000u) == 0) {
    const bool width64 = Is64(instruction);
    const unsigned type = (instruction >> 22) & 0x3u;
    const unsigned rounding_mode = (instruction >> 19) & 0x3u;
    const unsigned operation = (instruction >> 16) & 0x7u;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    if (fp_integer_class == 0x1E220000u) {
      uint64_t integer = ReadZ(source);
      if (!width64) integer = static_cast<uint32_t>(integer);
      const bool unsigned_value = operation == 3;
      const long double value =
          unsigned_value
              ? static_cast<long double>(integer)
              : static_cast<long double>(
                    width64 ? static_cast<int64_t>(integer)
                            : static_cast<int32_t>(integer));
      WriteFpValue(context_, destination, type, value);
    } else {
      uint32_t raised = 0;
      const uint64_t converted = ConvertFpToInteger(
          ReadFpValue(context_, source, type), width64, operation == 1,
          rounding_mode, &raised);
      SetFpFlags(context_, raised);
      if (FpExceptionTrapped(context_, raised)) {
        return Fault(A64FaultKind::kFpe, current_pc, "FP to integer", error);
      }
      WriteZ(destination, converted, width64);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFF200000u) == 0x1F000000u) {
    const bool double_precision = (instruction & 0x00400000u) != 0;
    const bool negate_product = (instruction & 0x00200000u) != 0;
    const bool subtract = (instruction & 0x00008000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int addend = static_cast<int>((instruction >> 10) & 0x1Fu);
    if (double_precision) {
      const double a = ReadScalarDouble(context_, left);
      const double b = negate_product ? -ReadScalarDouble(context_, right)
                                      : ReadScalarDouble(context_, right);
      const double c = subtract ? -ReadScalarDouble(context_, addend)
                                : ReadScalarDouble(context_, addend);
      WriteScalarDouble(context_, destination, std::fma(a, b, c));
    } else {
      const float a = ReadScalarFloat(context_, left);
      const float b = negate_product ? -ReadScalarFloat(context_, right)
                                     : ReadScalarFloat(context_, right);
      const float c = subtract ? -ReadScalarFloat(context_, addend)
                               : ReadScalarFloat(context_, addend);
      WriteScalarFloat(context_, destination, std::fma(a, b, c));
    }
    context_.pc += 4;
    return true;
  }
  bool vector_handled = false;
  if (!ExecuteVectorPairwise(instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
    return vector_handled;
  }
  if (!ExecuteVectorComparison(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
    return vector_handled;
  }
  if (!ExecuteVectorIntegerUnary(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
    return vector_handled;
  }
  if (!ExecuteVectorSaturatingNarrow(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
    return vector_handled;
  }
  if (!ExecuteVectorSaturatingMultiplyHigh(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
    return vector_handled;
  }
  if (!ExecuteVectorShiftNarrow(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
    return vector_handled;
  }
  if (!ExecuteVectorLongMultiply(
          instruction, current_pc, &vector_handled, error) ||
      vector_handled) {
    return vector_handled;
  }
  const A64CryptoResult crypto_result =
      ExecuteA64CryptoInstruction(context_, instruction);
  if (crypto_result == A64CryptoResult::kInvalid) {
    return Fault(A64FaultKind::kIll, current_pc, "crypto instruction", error);
  }
  if (crypto_result == A64CryptoResult::kExecuted) {
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_three_same = instruction & 0xBF20FC00u;
  if (vector_three_same == 0x0E208400u || vector_three_same == 0x2E208400u) {
    const bool subtract = vector_three_same == 0x2E208400u;
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      const uint64_t value =
          (subtract ? a - b : a + b) & WidthMask(element_size * 8);
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    return true;
  }
  if (vector_three_same == 0x0E209C00u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      const uint64_t value = (a * b) & WidthMask(element_size * 8);
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    return true;
  }
  const bool vector_three_qualified =
      vector_three_same == 0x0E206400u ||
      vector_three_same == 0x0E206C00u ||
      vector_three_same == 0x2E206400u ||
      vector_three_same == 0x2E206C00u ||
      vector_three_same == 0x0E20BC00u ||
      vector_three_same == 0x0E204400u ||
      vector_three_same == 0x2E204400u ||
      vector_three_same == 0x0E200C00u ||
      vector_three_same == 0x2E200C00u ||
      vector_three_same == 0x0E202C00u ||
      vector_three_same == 0x2E202C00u ||
      vector_three_same == 0x0E209400u ||
      vector_three_same == 0x2E209400u ||
      vector_three_same == 0x2E209C00u ||
      vector_three_same == 0x0E207C00u ||
      vector_three_same == 0x2E207C00u ||
      vector_three_same == 0x0E207400u ||
      vector_three_same == 0x2E207400u;
  if (vector_three_qualified) {
    const unsigned size = (instruction >> 22) & 0x3u;
    const unsigned bits = 8u << size;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (element_size > vector_size) {
      if (error != nullptr) *error = "nativevm: invalid vector integer shape";
      return Fault(A64FaultKind::kIll, current_pc, "vector integer", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      uint64_t d = 0;
      std::memcpy(&a, context_.vector[left] + offset, element_size);
      std::memcpy(&b, context_.vector[right] + offset, element_size);
      std::memcpy(&d, context_.vector[destination] + offset, element_size);
      uint64_t result = 0;
      bool saturated = false;
      if (vector_three_same == 0x0E206400u ||
          vector_three_same == 0x2E206400u ||
          vector_three_same == 0x0E206C00u ||
          vector_three_same == 0x2E206C00u) {
        const bool signed_values =
            vector_three_same == 0x0E206400u ||
            vector_three_same == 0x0E206C00u;
        const bool maximum =
            vector_three_same == 0x0E206400u ||
            vector_three_same == 0x2E206400u;
        if (signed_values) {
          const int64_t signed_a = SignedLane(a, bits);
          const int64_t signed_b = SignedLane(b, bits);
          result = static_cast<uint64_t>(
              maximum ? (signed_a > signed_b ? signed_a : signed_b)
                      : (signed_a < signed_b ? signed_a : signed_b));
        } else {
          result = maximum ? std::max(a, b) : std::min(a, b);
        }
      } else if (vector_three_same == 0x0E20BC00u) {
        const size_t lane = offset / element_size;
        const bool second_half = lane >= vector_size / element_size / 2;
        const size_t source_lane =
            (lane % (vector_size / element_size / 2)) ^ 1u;
        const int source = second_half ? right : left;
        uint64_t paired = 0;
        std::memcpy(&paired, context_.vector[source] +
                                 source_lane * element_size,
                    element_size);
        result = (a + paired) & WidthMask(bits);
      } else if (vector_three_same == 0x0E204400u ||
                 vector_three_same == 0x2E204400u) {
        const int64_t signed_shift = SignedLane(b, bits);
        const bool left_shift = signed_shift >= 0;
        const uint64_t amount =
            left_shift ? static_cast<uint64_t>(signed_shift)
                       : static_cast<uint64_t>(-static_cast<__int128>(
                             signed_shift));
        if (amount >= bits) {
          result = left_shift ? 0
                              : vector_three_same == 0x0E204400u &&
                                        SignedLane(a, bits) < 0
                                    ? WidthMask(bits)
                                    : 0;
        } else if (left_shift) {
          result = (a << amount) & WidthMask(bits);
        } else if (vector_three_same == 0x0E204400u) {
          result = static_cast<uint64_t>(SignedLane(a, bits) >> amount);
        } else {
          result = a >> amount;
        }
      } else if (vector_three_same == 0x0E200C00u ||
                 vector_three_same == 0x2E200C00u ||
                 vector_three_same == 0x0E202C00u ||
                 vector_three_same == 0x2E202C00u) {
        const bool signed_values =
            vector_three_same == 0x0E200C00u ||
            vector_three_same == 0x0E202C00u;
        const bool add =
            vector_three_same == 0x0E200C00u ||
            vector_three_same == 0x2E200C00u;
        result = add ? SaturatingAdd(a, b, bits, signed_values, &saturated)
                     : SaturatingSub(a, b, bits, signed_values, &saturated);
      } else if (vector_three_same == 0x0E209400u ||
                 vector_three_same == 0x2E209400u) {
        const uint64_t product = (a * b) & WidthMask(bits);
        result = vector_three_same == 0x0E209400u ? d + product : d - product;
      } else if (vector_three_same == 0x2E209C00u) {
        result = a * b;
      } else {
        const bool signed_values =
            vector_three_same == 0x0E207C00u ||
            vector_three_same == 0x0E207400u;
        const bool accumulate =
            vector_three_same == 0x0E207C00u ||
            vector_three_same == 0x2E207C00u;
        uint64_t difference = 0;
        if (signed_values) {
          const __int128 delta =
              static_cast<__int128>(SignedLane(a, bits)) -
              SignedLane(b, bits);
          difference = static_cast<uint64_t>(delta < 0 ? -delta : delta);
        } else {
          difference = a > b ? a - b : b - a;
        }
        result = accumulate ? d + difference : difference;
      }
      if (saturated) context_.fpsr |= 1u << 27;
      std::memcpy(output + offset, &result, element_size);
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_reduction = instruction & 0xBF3FFC00u;
  const bool vector_reduce_smax = vector_reduction == 0x0E30A800u;
  const bool vector_reduce_smin = vector_reduction == 0x0E31A800u;
  const bool vector_reduce_umax = vector_reduction == 0x2E30A800u;
  const bool vector_reduce_umin = vector_reduction == 0x2E31A800u;
  const bool vector_reduce_add = vector_reduction == 0x0E31B800u;
  if ((instruction & 0x40000000u) != 0 &&
      (vector_reduce_smax || vector_reduce_smin || vector_reduce_umax ||
       vector_reduce_umin || vector_reduce_add)) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 2) {
      if (error != nullptr) *error = "nativevm: invalid vector reduction";
      return Fault(A64FaultKind::kIll, current_pc, "vector reduction", error);
    }
    const unsigned bits = 8u << size;
    const size_t element_size = size_t{1} << size;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    uint64_t result = vector_reduce_add ? 0 : 0;
    bool first = true;
    for (size_t offset = 0; offset < 16; offset += element_size) {
      uint64_t lane = 0;
      std::memcpy(&lane, context_.vector[source] + offset, element_size);
      if (vector_reduce_add) {
        result = (result + lane) & WidthMask(bits);
      } else if (vector_reduce_smax || vector_reduce_smin) {
        const int64_t value = SignedLane(lane, bits);
        if (first) {
          result = static_cast<uint64_t>(value);
        } else if (vector_reduce_smax) {
          if (value > static_cast<int64_t>(SignExtend(result, bits))) {
            result = static_cast<uint64_t>(value);
          }
        } else if (value < static_cast<int64_t>(SignExtend(result, bits))) {
          result = static_cast<uint64_t>(value);
        }
      } else if (first || (vector_reduce_umax ? lane > result : lane < result)) {
        result = lane;
      }
      first = false;
    }
    std::memset(context_.vector[destination], 0, 16);
    std::memcpy(context_.vector[destination], &result, element_size);
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_long = instruction & 0xBF20FC00u;
  if (vector_long == 0x0E200000u || vector_long == 0x2E200000u ||
      vector_long == 0x0E201000u || vector_long == 0x2E201000u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 2) {
      if (error != nullptr) *error = "nativevm: invalid widening vector op";
      return Fault(A64FaultKind::kIll, current_pc, "widening vector", error);
    }
    const bool signed_values =
        vector_long == 0x0E200000u || vector_long == 0x0E201000u;
    const bool accumulate =
        vector_long == 0x0E201000u || vector_long == 0x2E201000u;
    const unsigned source_bits = 8u << size;
    const size_t source_size = size_t{1} << size;
    const size_t destination_size = source_size * 2;
    const size_t destination_vector_size =
        (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const size_t source_offset =
        destination_vector_size == 16 ? destination_vector_size / 2 : 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t offset = 0; offset < destination_vector_size;
         offset += destination_size) {
      uint64_t a = 0;
      uint64_t b = 0;
      std::memcpy(&a, context_.vector[left] +
                           (accumulate ? offset : source_offset + offset),
                  accumulate ? destination_size : source_size);
      std::memcpy(&b, context_.vector[right] + source_offset + offset,
                  source_size);
      const uint64_t lhs = accumulate
                               ? a
                               : signed_values
                                     ? static_cast<uint64_t>(
                                           SignExtend(a, source_bits))
                                     : a;
      const uint64_t rhs =
          signed_values
              ? static_cast<uint64_t>(SignExtend(b, source_bits))
              : b;
      const uint64_t value = lhs + rhs;
      std::memcpy(output + offset, &value, destination_size);
    }
    std::memcpy(context_.vector[destination], output, destination_vector_size);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xBF3FFC00u) == 0x0E212800u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    if (size > 2) {
      if (error != nullptr) *error = "nativevm: invalid XTN size";
      return Fault(A64FaultKind::kIll, current_pc, "XTN", error);
    }
    const size_t source_size = size_t{2} << size;
    const size_t destination_size = source_size / 2;
    const size_t lane_count = 16u / source_size;
    const bool upper = (instruction & 0x40000000u) != 0;
    const size_t destination_offset = upper ? 8u : 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t output[16] = {};
    std::memcpy(output, context_.vector[destination], 16);
    for (size_t lane = 0; lane < lane_count; ++lane) {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[source] + lane * source_size,
                  source_size);
      std::memcpy(output + destination_offset + lane * destination_size,
                  &value, destination_size);
    }
    std::memcpy(context_.vector[destination], output,
                upper ? 16u : 8u);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x9F80FC00u) == 0x0F00A400u) {
    const bool unsigned_values = (instruction & 0x20000000u) != 0;
    const bool upper = (instruction & 0x40000000u) != 0;
    const uint32_t immh = (instruction >> 19) & 0xFu;
    if (immh == 0) {
      if (error != nullptr) *error = "nativevm: invalid long shift";
      return Fault(A64FaultKind::kIll, current_pc, "long shift", error);
    }
    unsigned source_bits = 8;
    for (unsigned bit = 1; bit < 4; ++bit) {
      if ((immh & (uint32_t{1} << bit)) != 0) source_bits = 8u << bit;
    }
    const unsigned destination_bits = source_bits * 2;
    const unsigned shift = (instruction >> 16) & 0x7u;
    const size_t source_size = source_bits / 8;
    const size_t destination_size = destination_bits / 8;
    const size_t lane_count = 8 / source_size;
    const size_t source_offset = upper ? 8u : 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t lane = 0; lane < lane_count; ++lane) {
      uint64_t value = 0;
      std::memcpy(&value, context_.vector[source] + source_offset +
                              lane * source_size,
                  source_size);
      if (!unsigned_values) {
        value = static_cast<uint64_t>(SignExtend(value, source_bits));
      }
      value = (value << shift) & WidthMask(destination_bits);
      std::memcpy(output + lane * destination_size, &value,
                  destination_size);
    }
    std::memcpy(context_.vector[destination], output, 16);
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_logical = instruction & 0xBFE0FC00u;
  if (vector_logical == 0x0E201C00u || vector_logical == 0x0EA01C00u ||
      vector_logical == 0x0E601C00u || vector_logical == 0x2E201C00u ||
      vector_logical == 0x2EA01C00u || vector_logical == 0x2E601C00u) {
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    for (size_t index = 0; index < vector_size; ++index) {
      const uint8_t a = context_.vector[left][index];
      const uint8_t b = context_.vector[right][index];
      uint8_t value = 0;
      if (vector_logical == 0x0E201C00u) {
        value = a & b;
      } else if (vector_logical == 0x0EA01C00u) {
        value = a | b;
      } else if (vector_logical == 0x0E601C00u) {
        value = a & ~b;
      } else if (vector_logical == 0x2E201C00u) {
        value = a ^ b;
      } else if (vector_logical == 0x2EA01C00u) {
        value = a | ~b;
      } else {
        value = (a & b) | (context_.vector[destination][index] & ~b);
      }
      context_.vector[destination][index] = value;
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_immediate_shift = instruction & 0xBF80FC00u;
  const bool vector_shift_left = vector_immediate_shift == 0x0F005400u;
  const bool vector_shift_signed_right =
      vector_immediate_shift == 0x0F003C00u;
  const bool vector_shift_unsigned_right =
      vector_immediate_shift == 0x2F003C00u;
  const bool vector_shift_signed_accumulate =
      vector_immediate_shift == 0x0F001400u;
  const bool vector_shift_unsigned_accumulate =
      vector_immediate_shift == 0x2F001400u;
  const bool vector_shift_insert = vector_immediate_shift == 0x2F004400u;
  const bool vector_shift_left_insert = vector_immediate_shift == 0x2F005400u;
  if (vector_shift_left || vector_shift_signed_right ||
      vector_shift_unsigned_right || vector_shift_signed_accumulate ||
      vector_shift_unsigned_accumulate || vector_shift_insert ||
      vector_shift_left_insert) {
    const uint32_t immh = (instruction >> 19) & 0xFu;
    if (immh == 0) {
      if (error != nullptr) *error = "nativevm: invalid vector shift";
      return Fault(A64FaultKind::kIll, current_pc, "vector shift", error);
    }
    unsigned element_bits = 8;
    for (unsigned bit = 1; bit < 4; ++bit) {
      if ((immh & (uint32_t{1} << bit)) != 0) element_bits = 8u << bit;
    }
    const size_t element_size = element_bits / 8;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (element_size > vector_size) {
      if (error != nullptr) *error = "nativevm: invalid vector shift shape";
      return Fault(A64FaultKind::kIll, current_pc, "vector shift", error);
    }
    const unsigned immb = (instruction >> 16) & 0x7u;
    const unsigned amount = vector_shift_left || vector_shift_left_insert
                                ? immb
                                : 2u * element_bits - immb;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      uint64_t source_value = 0;
      uint64_t destination_value = 0;
      std::memcpy(&source_value, context_.vector[source] + offset,
                  element_size);
      std::memcpy(&destination_value, context_.vector[destination] + offset,
                  element_size);
      const uint64_t mask = WidthMask(element_bits);
      uint64_t result = 0;
      if (vector_shift_left) {
        result = (source_value << amount) & mask;
      } else if (vector_shift_signed_right) {
        result = static_cast<uint64_t>(
            SignedLane(source_value, element_bits) >> amount);
      } else if (vector_shift_unsigned_right) {
        result = source_value >> amount;
      } else if (vector_shift_signed_accumulate) {
        const uint64_t shifted = static_cast<uint64_t>(
            SignedLane(source_value, element_bits) >> amount);
        result = destination_value + shifted;
      } else if (vector_shift_unsigned_accumulate) {
        result = destination_value + (source_value >> amount);
      } else if (vector_shift_insert) {
        const uint64_t mask_width = mask >> amount;
        const uint64_t preserved = destination_value & ~mask_width;
        result = preserved | (source_value >> amount);
      } else {
        const uint64_t mask_width = mask & ~(mask >> amount);
        result = (destination_value & ~mask_width) |
                 ((source_value << amount) & mask_width);
      }
      std::memcpy(output + offset, &result, element_size);
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_fp_binary = instruction & 0x3FE0FC00u;
  const bool vector_fp_add = vector_fp_binary == 0x0E20D400u ||
                             vector_fp_binary == 0x0E60D400u;
  const bool vector_fp_sub = vector_fp_binary == 0x0EA0D400u ||
                             vector_fp_binary == 0x0EE0D400u;
  const bool vector_fp_abd = vector_fp_binary == 0x2EA0D400u ||
                             vector_fp_binary == 0x2EE0D400u;
  const bool vector_fp_mul = vector_fp_binary == 0x2E20DC00u ||
                             vector_fp_binary == 0x2E60DC00u;
  const bool vector_fp_max = vector_fp_binary == 0x0E20F400u ||
                             vector_fp_binary == 0x0E60F400u;
  const bool vector_fp_min = vector_fp_binary == 0x2EA0F400u ||
                             vector_fp_binary == 0x2EE0F400u;
  const bool vector_fp_maxnm = vector_fp_binary == 0x0E20C400u ||
                               vector_fp_binary == 0x0E60C400u;
  const bool vector_fp_minnm = vector_fp_binary == 0x2EA0C400u ||
                               vector_fp_binary == 0x2EE0C400u;
  const bool vector_fp_cmpeq = vector_fp_binary == 0x0E20E400u ||
                               vector_fp_binary == 0x0E60E400u;
  const bool vector_fp_cmpge = vector_fp_binary == 0x0EA0E400u ||
                               vector_fp_binary == 0x0EE0E400u;
  const bool vector_fp_cmpgt = vector_fp_binary == 0x2E20E400u ||
                               vector_fp_binary == 0x2E60E400u;
  const bool vector_fp_add_half = vector_fp_binary == 0x0E401400u;
  const bool vector_fp_sub_half = vector_fp_binary == 0x0EC01400u;
  const bool vector_fp_abd_half = vector_fp_binary == 0x2EC01400u;
  const bool vector_fp_mul_half = vector_fp_binary == 0x2E401C00u;
  const bool vector_fp_max_half = vector_fp_binary == 0x0E403400u;
  const bool vector_fp_min_half = vector_fp_binary == 0x0EC03400u;
  const bool vector_fp_maxnm_half = vector_fp_binary == 0x0E400400u;
  const bool vector_fp_minnm_half = vector_fp_binary == 0x2EC00400u;
  const bool vector_fp_cmpeq_half = vector_fp_binary == 0x0E402400u;
  const bool vector_fp_cmpge_half = vector_fp_binary == 0x2EC02400u;
  const bool vector_fp_cmpgt_half = vector_fp_binary == 0x2E402400u;
  const bool vector_fp_half =
      vector_fp_add_half || vector_fp_sub_half || vector_fp_abd_half ||
      vector_fp_mul_half || vector_fp_max_half || vector_fp_min_half ||
      vector_fp_maxnm_half || vector_fp_minnm_half ||
      vector_fp_cmpeq_half || vector_fp_cmpge_half || vector_fp_cmpgt_half;
  if (vector_fp_add || vector_fp_sub || vector_fp_mul || vector_fp_max ||
      vector_fp_min || vector_fp_maxnm || vector_fp_minnm || vector_fp_abd ||
      vector_fp_cmpeq || vector_fp_cmpge || vector_fp_cmpgt ||
      vector_fp_half) {
    const unsigned scalar_type =
        vector_fp_half ? 2u : static_cast<unsigned>((instruction >> 22) & 1u);
    const size_t lane_size =
        scalar_type == 1 ? 8u : scalar_type == 2 ? 2u : 4u;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    for (size_t offset = 0; offset < vector_size; offset += lane_size) {
      const long double a = ReadVectorFp(context_, left, offset, scalar_type);
      const long double b = ReadVectorFp(context_, right, offset, scalar_type);
      long double result = 0;
      bool comparison = true;
      bool match = false;
      if (vector_fp_add || vector_fp_add_half) {
        comparison = false;
        result = a + b;
      } else if (vector_fp_sub || vector_fp_sub_half) {
        comparison = false;
        result = a - b;
      } else if (vector_fp_mul || vector_fp_mul_half) {
        comparison = false;
        result = a * b;
      } else if (vector_fp_max || vector_fp_max_half) {
        comparison = false;
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<double>::quiet_NaN()
                     : std::max(a, b);
      } else if (vector_fp_min || vector_fp_min_half) {
        comparison = false;
        result = std::isnan(a) || std::isnan(b)
                     ? std::numeric_limits<double>::quiet_NaN()
                     : std::min(a, b);
      } else if (vector_fp_maxnm || vector_fp_maxnm_half) {
        comparison = false;
        result = std::fmax(a, b);
      } else if (vector_fp_minnm || vector_fp_minnm_half) {
        comparison = false;
        result = std::fmin(a, b);
      } else if (vector_fp_abd || vector_fp_abd_half) {
        comparison = false;
        result = std::fabs(a - b);
      } else if (vector_fp_cmpeq || vector_fp_cmpeq_half) {
        match = a == b;
      } else if (vector_fp_cmpge || vector_fp_cmpge_half) {
        match = a >= b;
      } else {
        match = a > b;
      }
      if (comparison) {
        const uint64_t bits = match ? WidthMask(lane_size * 8) : 0;
        std::memcpy(context_.vector[destination] + offset, &bits, lane_size);
      } else {
        WriteVectorFp(context_, destination, offset, scalar_type, result);
      }
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_fp_unary = instruction & 0x3FFFFC00u;
  const bool vector_fp_abs = vector_fp_unary == 0x0EA0F800u ||
                             vector_fp_unary == 0x0EE0F800u;
  const bool vector_fp_neg = vector_fp_unary == 0x2EA0F800u ||
                             vector_fp_unary == 0x2EE0F800u;
  const bool vector_fp_sqrt = vector_fp_unary == 0x2EA1F800u ||
                              vector_fp_unary == 0x2EE1F800u;
  const bool vector_fp_round_nearest =
      vector_fp_unary == 0x0E218800u || vector_fp_unary == 0x0E618800u;
  const bool vector_fp_round_plus =
      vector_fp_unary == 0x0EA18800u || vector_fp_unary == 0x0EE18800u;
  const bool vector_fp_round_minus =
      vector_fp_unary == 0x0E219800u || vector_fp_unary == 0x0E619800u;
  const bool vector_fp_round_zero =
      vector_fp_unary == 0x0EA19800u || vector_fp_unary == 0x0EE19800u;
  const bool vector_fp_round_away =
      vector_fp_unary == 0x2E218800u || vector_fp_unary == 0x2E618800u;
  const bool vector_fp_round_current =
      vector_fp_unary == 0x2E219800u || vector_fp_unary == 0x2E619800u ||
      vector_fp_unary == 0x2EA19800u || vector_fp_unary == 0x2EE19800u;
  const bool vector_fp_half_abs = vector_fp_unary == 0x0EF8F800u;
  const bool vector_fp_half_neg = vector_fp_unary == 0x2EF8F800u;
  const bool vector_fp_half_sqrt = vector_fp_unary == 0x2EF9F800u;
  const bool vector_fp_half_round_nearest =
      vector_fp_unary == 0x0E798800u;
  const bool vector_fp_half_round_plus = vector_fp_unary == 0x0EF98800u;
  const bool vector_fp_half_round_minus = vector_fp_unary == 0x0E799800u;
  const bool vector_fp_half_round_zero = vector_fp_unary == 0x0EF99800u;
  const bool vector_fp_half_round_away = vector_fp_unary == 0x2E798800u;
  const bool vector_fp_half_round_current =
      vector_fp_unary == 0x2E799800u || vector_fp_unary == 0x2EF99800u;
  if (vector_fp_abs || vector_fp_neg || vector_fp_sqrt ||
      vector_fp_round_nearest || vector_fp_round_plus ||
      vector_fp_round_minus || vector_fp_round_zero ||
      vector_fp_round_away || vector_fp_round_current ||
      vector_fp_half_abs || vector_fp_half_neg || vector_fp_half_sqrt ||
      vector_fp_half_round_nearest || vector_fp_half_round_plus ||
      vector_fp_half_round_minus || vector_fp_half_round_zero ||
      vector_fp_half_round_away || vector_fp_half_round_current) {
    const bool half_precision =
        vector_fp_half_abs || vector_fp_half_neg || vector_fp_half_sqrt ||
        vector_fp_half_round_nearest || vector_fp_half_round_plus ||
        vector_fp_half_round_minus || vector_fp_half_round_zero ||
        vector_fp_half_round_away || vector_fp_half_round_current;
    const unsigned scalar_type =
        half_precision ? 2u : static_cast<unsigned>((instruction >> 22) & 1u);
    const size_t lane_size =
        scalar_type == 1 ? 8u : scalar_type == 2 ? 2u : 4u;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (lane_size > vector_size) {
      if (error != nullptr) *error = "nativevm: invalid vector FP shape";
      return Fault(A64FaultKind::kIll, current_pc, "vector FP unary", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint32_t raised = 0;
    std::array<long double, 16> results{};
    size_t lane = 0;
    for (size_t offset = 0; offset < vector_size; offset += lane_size) {
      const long double value =
          ReadVectorFp(context_, source, offset, scalar_type);
      long double result = value;
      if (vector_fp_neg || vector_fp_half_neg) {
        result = -value;
      } else if (vector_fp_abs || vector_fp_half_abs) {
        result = std::fabs(value);
      } else if (vector_fp_sqrt || vector_fp_half_sqrt) {
        if (value < 0) raised |= kFpInvalid;
        result = std::sqrt(value);
      } else if (vector_fp_round_plus || vector_fp_half_round_plus) {
        result = std::ceil(value);
      } else if (vector_fp_round_minus || vector_fp_half_round_minus) {
        result = std::floor(value);
      } else if (vector_fp_round_zero || vector_fp_half_round_zero) {
        result = std::trunc(value);
      } else if (vector_fp_round_away || vector_fp_half_round_away) {
        result = value >= 0 ? std::floor(value + 0.5L)
                            : std::ceil(value - 0.5L);
      } else {
        const uint32_t fpcr =
            (vector_fp_round_nearest || vector_fp_half_round_nearest)
                ? (context_.fpcr & ~uint32_t{0x00C00000u})
                : context_.fpcr;
        result = RoundFloating(static_cast<double>(value), fpcr);
      }
      results[lane++] = result;
    }
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      return Fault(A64FaultKind::kFpe, current_pc, "vector FP unary", error);
    }
    for (size_t index = 0; index < lane; ++index) {
      WriteVectorFp(context_, destination, index * lane_size, scalar_type,
                    results[index]);
    }
    context_.pc += 4;
    return true;
  }
  const bool vector_signed_to_fp =
      vector_fp_unary == 0x0E21D800u || vector_fp_unary == 0x0E61D800u;
  const bool vector_unsigned_to_fp =
      vector_fp_unary == 0x2E21D800u || vector_fp_unary == 0x2E61D800u;
  bool vector_fp_to_signed = false;
  bool vector_fp_to_unsigned = false;
  unsigned vector_fp_rounding = 0;
  if (vector_fp_unary == 0x0E21A800u || vector_fp_unary == 0x0E61A800u) {
    vector_fp_to_signed = true;
  } else if (vector_fp_unary == 0x2E21A800u ||
             vector_fp_unary == 0x2E61A800u) {
    vector_fp_to_unsigned = true;
  } else if (vector_fp_unary == 0x0E21B800u ||
             vector_fp_unary == 0x0E61B800u) {
    vector_fp_to_signed = true;
    vector_fp_rounding = 2;
  } else if (vector_fp_unary == 0x2E21B800u ||
             vector_fp_unary == 0x2E61B800u) {
    vector_fp_to_unsigned = true;
    vector_fp_rounding = 2;
  } else if (vector_fp_unary == 0x0EA1A800u ||
             vector_fp_unary == 0x0EE1A800u) {
    vector_fp_to_signed = true;
    vector_fp_rounding = 1;
  } else if (vector_fp_unary == 0x2EA1A800u ||
             vector_fp_unary == 0x2EE1A800u) {
    vector_fp_to_unsigned = true;
    vector_fp_rounding = 1;
  } else if (vector_fp_unary == 0x0EA1B800u ||
             vector_fp_unary == 0x0EE1B800u) {
    vector_fp_to_signed = true;
    vector_fp_rounding = 3;
  } else if (vector_fp_unary == 0x2EA1B800u ||
             vector_fp_unary == 0x2EE1B800u) {
    vector_fp_to_unsigned = true;
    vector_fp_rounding = 3;
  }
  if (vector_signed_to_fp || vector_unsigned_to_fp || vector_fp_to_signed ||
      vector_fp_to_unsigned) {
    const unsigned scalar_type = (instruction >> 22) & 0x1u;
    const size_t lane_size = scalar_type == 1 ? 8u : 4u;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (lane_size > vector_size) {
      if (error != nullptr) *error = "nativevm: invalid vector FP conversion";
      return Fault(A64FaultKind::kIll, current_pc, "vector FP conversion",
                   error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint8_t output[16] = {};
    uint32_t raised = 0;
    for (size_t offset = 0; offset < vector_size; offset += lane_size) {
      if (vector_signed_to_fp || vector_unsigned_to_fp) {
        uint64_t integer = 0;
        std::memcpy(&integer, context_.vector[source] + offset, lane_size);
        const long double value =
            vector_unsigned_to_fp
                ? static_cast<long double>(integer)
                : static_cast<long double>(
                      scalar_type == 1
                          ? static_cast<int64_t>(integer)
                          : static_cast<int32_t>(integer));
        WriteVectorFp(context_, destination, offset, scalar_type, value);
      } else {
        const long double value =
            ReadVectorFp(context_, source, offset, scalar_type);
        const uint64_t integer = ConvertFpToInteger(
            value, scalar_type == 1, vector_fp_to_unsigned,
            vector_fp_rounding, &raised);
        std::memcpy(output + offset, &integer, lane_size);
      }
    }
    SetFpFlags(context_, raised);
    if (FpExceptionTrapped(context_, raised)) {
      return Fault(A64FaultKind::kFpe, current_pc, "vector FP conversion",
                   error);
    }
    if (vector_fp_to_signed || vector_fp_to_unsigned) {
      std::memcpy(context_.vector[destination], output, vector_size);
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_fp_widen_narrow = instruction & 0xBF3FFC00u;
  const bool vector_fp_narrow =
      vector_fp_widen_narrow == 0x0E216800u ||
      vector_fp_widen_narrow == 0x0E616800u;
  const bool vector_fp_narrow_round_odd =
      vector_fp_widen_narrow == 0x2E616800u;
  const bool vector_fp_widen =
      vector_fp_widen_narrow == 0x0E217800u ||
      vector_fp_widen_narrow == 0x0E617800u;
  if (vector_fp_narrow || vector_fp_narrow_round_odd || vector_fp_widen) {
    const bool half_pair = vector_fp_widen_narrow == 0x0E216800u ||
                           vector_fp_widen_narrow == 0x0E217800u;
    const size_t narrow_size = half_pair ? 2u : 4u;
    const size_t wide_size = half_pair ? 4u : 8u;
    const unsigned source_type = half_pair ? 0u : 1u;
    const unsigned destination_type = half_pair ? 2u : 0u;
    const bool upper_half = (instruction & 0x40000000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    if (vector_fp_widen) {
      const size_t source_offset = upper_half ? 8u : 0;
      const size_t lane_count = half_pair ? 4u : 2u;
      for (size_t lane = 0; lane < lane_count; ++lane) {
        const long double value =
            ReadVectorFp(context_, source, source_offset + lane * narrow_size,
                         destination_type);
        WriteVectorFp(context_, destination, lane * wide_size,
                      source_type, value);
      }
    } else {
      const size_t destination_offset = upper_half ? 8u : 0;
      const size_t lane_count = half_pair ? 4u : 2u;
      for (size_t lane = 0; lane < lane_count; ++lane) {
        const long double value =
            ReadVectorFp(context_, source, lane * wide_size, source_type);
        if (vector_fp_narrow_round_odd) {
          WriteVectorFp(context_, destination,
                        destination_offset + lane * narrow_size,
                        destination_type,
                        RoundToOddFloat(static_cast<double>(value)));
        } else {
          WriteVectorFp(context_, destination,
                        destination_offset + lane * narrow_size,
                        destination_type, value);
        }
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xBFFFFC00u) == 0x0E020000u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int table = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int indices = static_cast<int>((instruction >> 16) & 0x1Fu);
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    uint8_t output[16] = {};
    for (size_t index = 0; index < vector_size; ++index) {
      const uint8_t selector = context_.vector[indices][index];
      output[index] =
          selector < vector_size ? context_.vector[table][selector] : 0;
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    return true;
  }
  const uint32_t vector_permute = instruction & 0xBFE0FC00u;
  if (vector_permute == 0x0E001800u || vector_permute == 0x0E003800u ||
      vector_permute == 0x0E002800u) {
    const unsigned size = (instruction >> 22) & 0x3u;
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const size_t lanes = vector_size / element_size;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t lane = 0; lane < lanes; ++lane) {
      size_t source_lane = lane;
      bool second = false;
      if (vector_permute == 0x0E001800u) {
        const size_t half = lanes / 2;
        second = lane >= half;
        source_lane = (lane % half) * 2;
      } else if (vector_permute == 0x0E003800u) {
        second = (lane & 1u) != 0;
        source_lane = (lane - (second ? 1 : 0)) / 2;
      } else {
        second = (lane & 1u) != 0;
        source_lane = lane - (second ? 1 : 0);
      }
      const int source = second ? right : left;
      std::memcpy(output + lane * element_size,
                  context_.vector[source] + source_lane * element_size,
                  element_size);
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xBFF8FC00u) == 0x2E004000u) {
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    const unsigned byte_offset = (instruction >> 11) & 0xFu;
    if (byte_offset >= vector_size) {
      if (error != nullptr) *error = "nativevm: invalid SIMD EXT offset";
      return false;
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint8_t output[16] = {};
    for (size_t index = 0; index < vector_size; ++index) {
      const size_t source_index = index + byte_offset;
      output[index] = source_index < vector_size
                          ? context_.vector[left][source_index]
                          : context_.vector[right][source_index - vector_size];
    }
    std::memcpy(context_.vector[destination], output, vector_size);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xBFFFFC00u) == 0x0E205800u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const size_t lanes = (instruction & 0x40000000u) != 0 ? 16 : 8;
    for (size_t lane = 0; lane < lanes; ++lane) {
      uint8_t value = context_.vector[source][lane];
      uint8_t count = 0;
      while (value != 0) {
        count += value & 1u;
        value >>= 1;
      }
      context_.vector[destination][lane] = count;
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xBFFFFC00u) == 0x2E303800u) {
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const size_t lanes = (instruction & 0x40000000u) != 0 ? 16 : 8;
    uint16_t sum = 0;
    for (size_t lane = 0; lane < lanes; ++lane) {
      sum = static_cast<uint16_t>(sum + context_.vector[source][lane]);
    }
    std::memset(context_.vector[destination], 0, 16);
    std::memcpy(context_.vector[destination], &sum, sizeof(sum));
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xBFE0FC00u) == 0x0E000C00u) {
    const unsigned immediate = (instruction >> 16) & 0x1Fu;
    const size_t element_size =
        static_cast<size_t>(immediate & (~immediate + 1));
    if (element_size != 1 && element_size != 2 && element_size != 4 &&
        element_size != 8) {
      if (error != nullptr) *error = "nativevm: invalid SIMD DUP immediate";
      return false;
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint64_t value = element_size == 8
                               ? ReadZ(source)
                               : static_cast<uint32_t>(ReadZ(source));
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16 : 8;
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x9F800400u) == 0x0F000400u) {
    const bool invert = (instruction & 0x20000000u) != 0;
    const unsigned cmode = (instruction >> 12) & 0xFu;
    const uint64_t imm8 =
        (static_cast<uint64_t>((instruction >> 16) & 0x7u) << 5) |
        ((instruction >> 5) & 0x1Fu);
    uint64_t expanded = 0;
    switch (cmode) {
    case 0x0:
    case 0x2:
    case 0x4:
    case 0x6: {
      const uint64_t word = imm8 << ((cmode >> 1) * 8);
      expanded = word | (word << 32);
      break;
    }
    case 0x8:
    case 0xA: {
      const uint16_t half =
          static_cast<uint16_t>(imm8 << (cmode == 0xA ? 8 : 0));
      for (unsigned shift = 0; shift < 64; shift += 16) {
        expanded |= static_cast<uint64_t>(half) << shift;
      }
      break;
    }
    case 0xC:
      for (unsigned shift = 0; shift < 64; shift += 8) {
        expanded |= imm8 << shift;
      }
      break;
    case 0xE:
      if (!invert) {
        for (unsigned shift = 0; shift < 64; shift += 8) {
          expanded |= imm8 << shift;
        }
      } else {
        expanded = imm8 | (imm8 << 32);
      }
      break;
    default:
      if (error != nullptr) *error = "nativevm: unsupported SIMD MOVI mode";
      return Fault(A64FaultKind::kIll, current_pc, "SIMD MOVI", error);
    }
    if (invert && cmode != 0xE) expanded = ~expanded;
    if (trace) {
      std::fprintf(stderr, "A64 MOVI cmode=%u imm8=0x%llx value=0x%llx\n",
                   cmode, static_cast<unsigned long long>(imm8),
                   static_cast<unsigned long long>(expanded));
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    const uint64_t repeated[2] = {expanded, expanded};
    std::memcpy(context_.vector[destination], repeated, vector_size);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xBFE0FC00u) == 0x0E000400u) {
    const unsigned imm5 = (instruction >> 16) & 0x1Fu;
    unsigned size = 0;
    if (imm5 != 0) {
      while ((imm5 & (1u << size)) == 0) ++size;
    }
    const unsigned index = imm5 >> (size + 1);
    const size_t element_size = size_t{1} << size;
    const size_t vector_size = (instruction & 0x40000000u) != 0 ? 16u : 8u;
    if (index * element_size >= vector_size) {
      if (error != nullptr) *error = "nativevm: invalid SIMD DUP lane";
      return Fault(A64FaultKind::kIll, current_pc, "SIMD DUP lane", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint64_t value = 0;
    std::memcpy(&value,
                context_.vector[source] + index * element_size,
                element_size);
    for (size_t offset = 0; offset < vector_size; offset += element_size) {
      std::memcpy(context_.vector[destination] + offset, &value, element_size);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3FE0FC00u) == 0x0E003C00u ||
      (instruction & 0x3FE0FC00u) == 0x0E002C00u) {
    const bool sign_extend =
        (instruction & 0x3FE0FC00u) == 0x0E002C00u;
    const bool width64 = (instruction & 0x40000000u) != 0;
    const unsigned imm5 = (instruction >> 16) & 0x1Fu;
    unsigned size = 0;
    if (imm5 != 0) {
      while ((imm5 & (1u << size)) == 0) ++size;
    }
    if (size > 3) {
      if (error != nullptr) *error = "nativevm: invalid SIMD move lane";
      return Fault(A64FaultKind::kIll, current_pc, "SIMD move lane", error);
    }
    const unsigned index = imm5 >> (size + 1);
    const size_t element_size = size_t{1} << size;
    if (index * element_size >= 16u) {
      if (error != nullptr) *error = "nativevm: invalid SIMD move lane";
      return Fault(A64FaultKind::kIll, current_pc, "SIMD move lane", error);
    }
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    uint64_t value = 0;
    std::memcpy(&value,
                context_.vector[source] + index * element_size,
                element_size);
    if (sign_extend) {
      value = static_cast<uint64_t>(SignExtend(value, element_size * 8));
    }
    WriteZ(destination, value, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xBF00C000u) == 0x0D00C000u) {
    return ExecuteStructureReplicate(instruction, current_pc, error);
  }
  if ((instruction & 0xBF000000u) == 0x0D000000u) {
    return ExecuteStructureSingle(instruction, current_pc, error);
  }
  if ((instruction & 0xBF000000u) == 0x0C000000u) {
    return ExecuteStructureLoadStore(instruction, current_pc, error);
  }
  if ((instruction & 0xFFC00000u) == 0x3DC00000u ||
      (instruction & 0xFFC00000u) == 0x3D800000u) {
    const bool load = (instruction & 0x00400000u) != 0;
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int vector_register = static_cast<int>(instruction & 0x1Fu);
    const uint64_t offset = ((instruction >> 10) & 0xFFFu) * 16u;
    const uint64_t base =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    const uint64_t address = base + offset;
    if (load) {
      if (!address_space_.Read(address, context_.vector[vector_register], 16)) {
        return MemoryFault(address, "SIMD load", error);
      }
    } else if (!address_space_.Write(address, context_.vector[vector_register],
                                     16)) {
      return MemoryFault(address, "SIMD store", error);
    }
    context_.pc += 4;
    return true;
  }
  if (instruction == 0xD5033B9Fu || instruction == 0xD5033FDFu) {
    // Guest cache barriers are host no-ops; fetches always go through
    // GuestAddressSpace and JIT caches use code epochs.
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7B20u) {
    // DC CVAU: the interpreter has no data cache to clean.
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7520u) {
    const uint64_t address =
        ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    std::string ignored;
    address_space_.InvalidateCode(address, address + 64, &ignored);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD65F0000u) {
    context_.pc = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD61F0000u) {
    context_.pc = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    return true;
  }
  if ((instruction & 0xFFFFFC1Fu) == 0xD63F0000u) {
    const uint64_t target = ReadX(static_cast<int>((instruction >> 5) & 0x1Fu));
    WriteX(30, context_.pc + 4);
    context_.pc = target;
    return true;
  }
  if ((instruction & 0x7C000000u) == 0x14000000u) {
    const bool link = (instruction & 0x80000000u) != 0;
    const int64_t offset = SignExtend(instruction & 0x03FFFFFFu, 26) << 2;
    if (link) WriteX(30, context_.pc + 4);
    context_.pc =
        static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset);
    return true;
  }
  if ((instruction & 0xFF000010u) == 0x54000000u) {
    const uint32_t condition = instruction & 0xFu;
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    context_.pc =
        ConditionHolds(condition)
            ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
            : context_.pc + 4;
    return true;
  }
  if ((instruction & 0x7E000000u) == 0x34000000u) {
    const bool width64 = Is64(instruction);
    const bool not_zero = (instruction & 0x01000000u) != 0;
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const uint64_t value =
        width64 ? ReadZ(rt) : static_cast<uint32_t>(ReadZ(rt));
    const bool zero = value == 0;
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    const bool take = not_zero ? !zero : zero;
    context_.pc =
        take ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
             : context_.pc + 4;
    return true;
  }
  if ((instruction & 0x7E000000u) == 0x36000000u) {
    const bool not_zero = (instruction & 0x01000000u) != 0;
    const unsigned bit = static_cast<unsigned>(((instruction >> 26) & 0x20u) |
                                               ((instruction >> 19) & 0x1Fu));
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const bool set = ((ReadZ(rt) >> bit) & 1u) != 0;
    const int64_t offset = SignExtend((instruction >> 5) & 0x3FFFu, 14) << 2;
    const bool take = not_zero ? set : !set;
    context_.pc =
        take ? static_cast<uint64_t>(static_cast<int64_t>(context_.pc) + offset)
             : context_.pc + 4;
    return true;
  }
  if ((instruction & 0x1F000000u) == 0x10000000u) {
    const bool page = (instruction & 0x80000000u) != 0;
    const uint64_t immlo = (instruction >> 29) & 0x3u;
    const uint64_t immhi = (instruction >> 5) & 0x7FFFFu;
    const int64_t immediate = static_cast<int64_t>((immhi << 2) | immlo);
    const uint64_t base = page ? (context_.pc & ~uint64_t{0xFFF}) : context_.pc;
    const uint64_t delta =
        page ? static_cast<uint64_t>(SignExtend(immediate, 21) << 12)
             : static_cast<uint64_t>(SignExtend(immediate, 21));
    WriteX(static_cast<int>(instruction & 0x1Fu), base + delta);
    context_.pc += 4;
    return true;
  }
  const bool conditional_immediate =
      (instruction & 0x7FE00C10u) == 0x3A400800u ||
      (instruction & 0x7FE00C10u) == 0x7A400800u;
  const bool conditional_register =
      (instruction & 0x7FE00C10u) == 0x3A400000u ||
      (instruction & 0x7FE00C10u) == 0x7A400000u;
  if (conditional_immediate || conditional_register) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const int condition = static_cast<int>((instruction >> 12) & 0xFu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    if (!ConditionHolds(condition)) {
      context_.nzcv = instruction & 0xFu;
      context_.pc += 4;
      return true;
    }
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t right =
        conditional_immediate
            ? ((instruction >> 16) & 0x1Fu)
            : (ReadZ(static_cast<int>((instruction >> 16) & 0x1Fu)) & mask);
    const uint64_t result =
        subtract ? (left - right) & mask : (left + right) & mask;
    const bool carry = subtract ? left >= right : result < left;
    const uint64_t sign_bit = 1ULL << (bits - 1);
    const bool overflow =
        subtract ? ((left ^ right) & (left ^ result) & sign_bit) != 0
                 : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
    SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1F000000u) == 0x11000000u) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const int shift = static_cast<int>((instruction >> 22) & 0x3u);
    const uint64_t immediate =
        static_cast<uint64_t>((instruction >> 10) & 0xFFFu)
        << (shift == 1 ? 12 : 0);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    const uint64_t left = (rn == kRegSp ? ReadSp() : ReadX(rn)) & mask;
    const uint64_t right = immediate & mask;
    const uint64_t result =
        subtract ? (left - right) & mask : (left + right) & mask;
    if (set_flags) {
      const bool carry = subtract ? left >= right : result < left;
      const uint64_t sign_bit = 1ULL << (bits - 1);
      const bool overflow =
          subtract ? ((left ^ right) & (left ^ result) & sign_bit) != 0
                   : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
      SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    }
    if (!set_flags && rd == kRegSp) {
      WriteSp(result);
    } else {
      WriteZ(rd, result, width64);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1FE00000u) == 0x1A000000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64u : 32u;
    const uint64_t mask = WidthMask(width);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const unsigned shift_type = (instruction >> 22) & 0x3u;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const unsigned amount = (instruction >> 10) & 0x3Fu;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    if (amount >= width) {
      if (error != nullptr) *error = "nativevm: invalid add/sub shift";
      return false;
    }
    uint64_t right = ReadZ(rm) & mask;
    if (shift_type == 0) {
      right = (right << amount) & mask;
    } else if (shift_type == 1) {
      right >>= amount;
    } else if (shift_type == 2) {
      right = static_cast<uint64_t>(
          static_cast<int64_t>(SignExtend(right, width)) >> amount);
    } else {
      right = RotateRightWidth(right, amount, width);
    }
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t carry = (context_.nzcv & 2u) != 0 ? 1u : 0u;
    const unsigned __int128 effective_right =
        static_cast<unsigned __int128>(right) +
        (subtract ? 1u - carry : 0u);
    const unsigned __int128 wide_result =
        subtract ? static_cast<unsigned __int128>(left) - effective_right
                 : static_cast<unsigned __int128>(left) + right + carry;
    const uint64_t result = static_cast<uint64_t>(wide_result) & mask;
    if (set_flags) {
      const bool carry_out =
          subtract ? static_cast<unsigned __int128>(left) >= effective_right
                   : wide_result > static_cast<unsigned __int128>(mask);
      const uint64_t sign_bit = uint64_t{1} << (width - 1);
      const bool overflow =
          subtract
              ? (((left ^ right) & (left ^ result) & sign_bit) != 0)
              : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
      SetNzcv((result & sign_bit) != 0, result == 0, carry_out, overflow);
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1FE00000u) == 0x1A800000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(width);
    const int condition = static_cast<int>((instruction >> 12) & 0xFu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int operation = static_cast<int>(((instruction >> 30) & 0x1u) << 1 |
                                           ((instruction >> 10) & 0x1u));
    const bool condition_holds = ConditionHolds(condition);
    uint64_t value = condition_holds ? ReadZ(left) : ReadZ(right);
    if (!condition_holds) {
      if (operation == 1) {
        value = (value + 1) & mask;
      } else if (operation == 2) {
        value = (~value) & mask;
      } else if (operation == 3) {
        value = (0 - value) & mask;
      }
    }
    WriteZ(destination, value & mask, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1F200000u) == 0x0B200000u) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const unsigned option = (instruction >> 13) & 0x7u;
    const unsigned amount = (instruction >> 10) & 0x7u;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    if (amount > 4 || (!width64 && (option == 3 || option == 7))) {
      if (error != nullptr) {
        *error = "nativevm: invalid extended-register arithmetic";
      }
      return false;
    }
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    const uint64_t left = (rn == kRegSp ? ReadSp() : ReadZ(rn)) & mask;
    const uint64_t right =
        ExtendRegisterOffset(ReadZ(rm), option, amount) & mask;
    const uint64_t result =
        subtract ? (left - right) & mask : (left + right) & mask;
    if (set_flags) {
      const bool carry = subtract ? left >= right : result < left;
      const uint64_t sign_bit = 1ULL << (bits - 1);
      const bool overflow =
          subtract ? ((left ^ right) & (left ^ result) & sign_bit) != 0
                   : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
      SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    }
    if (!set_flags && rd == kRegSp) {
      WriteSp(result);
    } else {
      WriteZ(rd, result, width64);
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1F200000u) == 0x0B000000u) {
    const bool width64 = Is64(instruction);
    const bool subtract = (instruction & 0x40000000u) != 0;
    const bool set_flags = (instruction & 0x20000000u) != 0;
    const int shift_type = static_cast<int>((instruction >> 22) & 0x3u);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int amount = static_cast<int>((instruction >> 10) & 0x3Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    uint64_t right = ReadZ(rm) & mask;
    if (shift_type == 0) {
      right = (right << amount) & mask;
    } else if (shift_type == 1) {
      right = amount == 0 ? right : right >> amount;
    } else if (shift_type == 2) {
      right = static_cast<uint64_t>(
          static_cast<int64_t>(SignExtend(right, bits)) >> amount);
    } else {
      right =
          amount == 0
              ? right
              : ((right >> amount) | (right << ((bits - amount) & (bits - 1))));
      right &= mask;
    }
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t result =
        subtract ? (left - right) & mask : (left + right) & mask;
    if (set_flags) {
      const bool carry = subtract ? left >= right : result < left;
      const uint64_t sign_bit = 1ULL << (bits - 1);
      const bool overflow =
          subtract ? ((left ^ right) & (left ^ result) & sign_bit) != 0
                   : (((~(left ^ right)) & (left ^ result) & sign_bit) != 0);
      SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7FE00000u) == 0x1B000000u) {
    const bool width64 = (instruction & 0x80000000u) != 0;
    const bool subtract = (instruction & 0x00008000u) != 0;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int ra = static_cast<int>((instruction >> 10) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const uint64_t mask = WidthMask(width64 ? 64 : 32);
    const uint64_t product = (ReadZ(rn) * ReadZ(rm)) & mask;
    const uint64_t accumulator = ReadZ(ra) & mask;
    const uint64_t result =
        (subtract ? accumulator - product : accumulator + product) & mask;
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7FE0FC00u) == 0x1B407C00u ||
      (instruction & 0x7FE0FC00u) == 0x1BC07C00u) {
    const bool unsigned_multiply = (instruction & 0x7FE0FC00u) == 0x1BC07C00u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint64_t result = 0;
    if (unsigned_multiply) {
      const unsigned __int128 product =
          static_cast<unsigned __int128>(ReadX(rn)) * ReadX(rm);
      result = static_cast<uint64_t>(product >> 64);
    } else {
      const __int128 product =
          static_cast<__int128>(static_cast<int64_t>(ReadX(rn))) *
          static_cast<int64_t>(ReadX(rm));
      result =
          static_cast<uint64_t>(static_cast<unsigned __int128>(product) >> 64);
    }
    WriteX(rd, result);
    context_.pc += 4;
    return true;
  }
  const uint32_t long_multiply_class = instruction & 0x7FE08000u;
  if (long_multiply_class == 0x1B200000u ||
      long_multiply_class == 0x1BA00000u) {
    const bool subtract = (instruction & 0x00008000u) != 0;
    const bool unsigned_multiply = long_multiply_class == 0x1BA00000u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int ra = static_cast<int>((instruction >> 10) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int64_t left =
        unsigned_multiply ? static_cast<int64_t>(ReadZ(rn) & 0xFFFFFFFFu)
                          : static_cast<int64_t>(
                                static_cast<int32_t>(ReadZ(rn) & 0xFFFFFFFFu));
    const int64_t right =
        unsigned_multiply ? static_cast<int64_t>(ReadZ(rm) & 0xFFFFFFFFu)
                          : static_cast<int64_t>(
                                static_cast<int32_t>(ReadZ(rm) & 0xFFFFFFFFu));
    const uint64_t accumulator = ReadZ(ra);
    const uint64_t product = static_cast<uint64_t>(left * right);
    WriteX(rd, subtract ? accumulator - product : accumulator + product);
    context_.pc += 4;
    return true;
  }
  const uint32_t divide_class = instruction & 0x7FE0FC00u;
  if (divide_class == 0x1AC00800u || divide_class == 0x1AC00C00u) {
    const bool width64 = (instruction & 0x80000000u) != 0;
    const bool signed_divide = divide_class == 0x1AC00C00u;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    uint64_t result = 0;
    if (width64) {
      const uint64_t divisor = ReadZ(rm);
      if (divisor != 0) {
        const int64_t signed_numerator = static_cast<int64_t>(ReadZ(rn));
        const int64_t signed_divisor = static_cast<int64_t>(divisor);
        if (signed_divide &&
            signed_numerator == std::numeric_limits<int64_t>::min() &&
            signed_divisor == -1) {
          result = static_cast<uint64_t>(signed_numerator);
        } else {
          result =
              signed_divide
                  ? static_cast<uint64_t>(signed_numerator / signed_divisor)
                  : ReadZ(rn) / divisor;
        }
      }
    } else {
      const uint32_t divisor = static_cast<uint32_t>(ReadZ(rm));
      if (divisor != 0) {
        const int32_t signed_numerator = static_cast<int32_t>(ReadZ(rn));
        const int32_t signed_divisor = static_cast<int32_t>(divisor);
        if (signed_divide &&
            signed_numerator == std::numeric_limits<int32_t>::min() &&
            signed_divisor == -1) {
          result = static_cast<uint32_t>(signed_numerator);
        } else {
          result =
              signed_divide
                  ? static_cast<uint32_t>(signed_numerator / signed_divisor)
                  : static_cast<uint32_t>(ReadZ(rn)) / divisor;
        }
      }
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1F000000u) == 0x0A000000u) {
    const bool width64 = Is64(instruction);
    const uint32_t opc = (instruction >> 29) & 0x3u;
    const bool invert = (instruction & 0x00200000u) != 0;
    const int shift_type = static_cast<int>((instruction >> 22) & 0x3u);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int amount = static_cast<int>((instruction >> 10) & 0x3Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    uint64_t right = ReadZ(rm) & mask;
    if (invert) right = (~right) & mask;
    if (shift_type == 0) {
      right = (right << amount) & mask;
    } else if (shift_type == 1) {
      right = amount == 0 ? right : right >> amount;
    } else if (shift_type == 2) {
      right = static_cast<uint64_t>(
          static_cast<int64_t>(SignExtend(right, bits)) >> amount);
    } else {
      right =
          amount == 0
              ? right
              : ((right >> amount) | (right << ((bits - amount) & (bits - 1))));
      right &= mask;
    }
    const uint64_t left = ReadZ(rn) & mask;
    uint64_t result = 0;
    if (opc == 0 || opc == 3) {
      result = left & right;
    } else if (opc == 1) {
      result = left | right;
    } else {
      result = left ^ right;
    }
    result &= mask;
    if (opc == 3) {
      const uint64_t sign_bit = 1ULL << (bits - 1);
      SetNzcv((result & sign_bit) != 0, result == 0, false, false);
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1F800000u) == 0x12000000u) {
    const bool width64 = Is64(instruction);
    const uint32_t opc = (instruction >> 29) & 0x3u;
    const uint32_t n = (instruction >> 22) & 0x1u;
    const uint32_t immr = (instruction >> 16) & 0x3Fu;
    const uint32_t imms = (instruction >> 10) & 0x3Fu;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const unsigned bits = width64 ? 64 : 32;
    uint64_t immediate = 0;
    if (!DecodeLogicalImmediate(n, immr, imms, bits, &immediate)) {
      if (error != nullptr) *error = "nativevm: invalid logical immediate";
      return false;
    }
    const uint64_t left = ReadZ(rn) & WidthMask(bits);
    uint64_t result = 0;
    if (opc == 0 || opc == 3) {
      result = left & immediate;
    } else if (opc == 1) {
      result = left | immediate;
    } else {
      result = left ^ immediate;
    }
    if (opc == 3) {
      const uint64_t sign_bit = 1ULL << (bits - 1);
      SetNzcv((result & sign_bit) != 0, result == 0, false, false);
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x1F800000u) == 0x12800000u) {
    const bool width64 = Is64(instruction);
    const uint32_t opc = (instruction >> 29) & 0x3u;
    const int shift = static_cast<int>((instruction >> 21) & 0x3u) * 16;
    const uint64_t immediate =
        static_cast<uint64_t>((instruction >> 5) & 0xFFFFu) << shift;
    const int rd = static_cast<int>(instruction & 0x1Fu);
    const uint64_t mask = WidthMask(width64 ? 64 : 32);
    uint64_t result = 0;
    if (opc == 0) {
      result = (~immediate) & mask;
    } else if (opc == 3) {
      result = (ReadZ(rd) & ~(uint64_t{0xFFFFu} << shift)) | immediate;
    } else {
      result = immediate & mask;
    }
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFC00u) == 0x93407C00u) {
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    WriteX(rd, static_cast<uint64_t>(
                   static_cast<int64_t>(static_cast<int32_t>(ReadZ(rn)))));
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7FE00800u) == 0x7A400000u) {
    const bool width64 = Is64(instruction);
    const bool add = (instruction & 0x40000000u) != 0;
    const uint32_t condition = (instruction >> 12) & 0xFu;
    const uint32_t immediate = (instruction >> 16) & 0x1Fu;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint32_t flags = instruction & 0xFu;
    if (!ConditionHolds(condition)) {
      context_.nzcv = flags;
      context_.pc += 4;
      return true;
    }
    const unsigned bits = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(bits);
    const uint64_t left = ReadZ(rn) & mask;
    const uint64_t right = immediate & mask;
    const uint64_t result = add ? (left + right) & mask : (left - right) & mask;
    const bool carry = add ? result < left : left >= right;
    const uint64_t sign_bit = 1ULL << (bits - 1);
    const bool overflow =
        add ? (((~(left ^ right)) & (left ^ result) & sign_bit) != 0)
            : (((left ^ right) & (left ^ result) & sign_bit) != 0);
    SetNzcv((result & sign_bit) != 0, result == 0, carry, overflow);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7F800000u) == 0x53000000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const unsigned immr = (instruction >> 16) & 0x3Fu;
    const unsigned imms = (instruction >> 10) & 0x3Fu;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const uint64_t source_value = ReadZ(source);
    uint64_t result = 0;
    if (imms >= immr) {
      const unsigned field_width = imms - immr + 1;
      result =
          (source_value >> immr) &
          (field_width == 64 ? UINT64_MAX : ((uint64_t{1} << field_width) - 1));
    } else {
      const unsigned field_width = imms + 1;
      const uint64_t field =
          source_value &
          (field_width == 64 ? UINT64_MAX : ((uint64_t{1} << field_width) - 1));
      result = field << (width - immr);
    }
    WriteZ(destination, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7F800000u) == 0x13000000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const unsigned immr = (instruction >> 16) & 0x3Fu;
    const unsigned imms = (instruction >> 10) & 0x3Fu;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const uint64_t source_value = ReadZ(source);
    uint64_t result = 0;
    if (imms >= immr) {
      const unsigned field_width = imms - immr + 1;
      const uint64_t field = (source_value >> immr) & WidthMask(field_width);
      result = static_cast<uint64_t>(SignExtend(field, field_width));
    } else {
      const unsigned field_width = imms + 1;
      const uint64_t field = source_value & WidthMask(field_width);
      const uint64_t signed_field =
          static_cast<uint64_t>(SignExtend(field, field_width));
      result = signed_field << (width - immr);
    }
    WriteZ(destination, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7FE0C000u) == 0x1AC04000u) {
    const unsigned operation = (instruction >> 10) & 0x1Fu;
    if (operation >= 16 && operation <= 23) {
      const bool castagnoli = operation >= 20;
      const unsigned width_code = castagnoli ? operation - 20 : operation - 16;
      const unsigned bytes = 1u << width_code;
      const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
      const int accumulator = static_cast<int>((instruction >> 16) & 0x1Fu);
      const int destination = static_cast<int>(instruction & 0x1Fu);
      WriteW(destination, Crc32Instruction(
                              static_cast<uint32_t>(ReadZ(accumulator)),
                              ReadZ(source), bytes, castagnoli));
      context_.pc += 4;
      return true;
    }
  }
  if ((instruction & 0xFFFF0000u) == 0x5AC00000u ||
      (instruction & 0xFFFF0000u) == 0xDAC00000u) {
    const bool width64 = Is64(instruction);
    const unsigned bits = width64 ? 64u : 32u;
    const uint64_t mask = WidthMask(bits);
    const unsigned operation = (instruction >> 10) & 0x3Fu;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const uint64_t input = ReadZ(source) & mask;
    uint64_t result = 0;
    switch (operation) {
    case 0: { // RBIT
      for (unsigned bit = 0; bit < bits; ++bit) {
        if ((input & (uint64_t{1} << bit)) != 0) {
          result |= uint64_t{1} << (bits - 1 - bit);
        }
      }
      break;
    }
    case 1: { // REV16
      const uint64_t bytes = bits / 8;
      for (unsigned index = 0; index < bytes; ++index) {
        const unsigned source_byte = index ^ 1u;
        result |= ((input >> (source_byte * 8)) & 0xFFu) << (index * 8);
      }
      break;
    }
    case 2: { // REV32 (REV for 32-bit)
      if (!width64) {
        for (unsigned index = 0; index < 4; ++index) {
          result |= ((input >> (index * 8)) & 0xFFu) << ((3 - index) * 8);
        }
      } else {
        const uint32_t low = static_cast<uint32_t>(input);
        const uint32_t high = static_cast<uint32_t>(input >> 32);
        const auto reverse = [](uint32_t value) {
          return ((value & 0x000000FFu) << 24) | ((value & 0x0000FF00u) << 8) |
                 ((value & 0x00FF0000u) >> 8) | ((value & 0xFF000000u) >> 24);
        };
        result = static_cast<uint64_t>(reverse(low)) << 32 | reverse(high);
      }
      break;
    }
    case 3: { // REV
      const unsigned bytes = bits / 8;
      for (unsigned index = 0; index < bytes; ++index) {
        result |= ((input >> (index * 8)) & 0xFFu) << ((bytes - 1 - index) * 8);
      }
      break;
    }
    case 4:
      result = LeadingZeroCount(input, bits);
      break;
    case 5: {
      uint64_t shifted = (input ^ (input << 1)) & mask;
      result = LeadingZeroCount(shifted, bits);
      if (result < bits) --result;
      break;
    }
    default:
      if (error != nullptr) *error = "nativevm: unsupported one-source SIMD";
      return false;
    }
    WriteZ(destination, result & mask, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7FA00000u) == 0x13800000u) {
    const bool width64 = Is64(instruction);
    const bool n = (instruction & 0x00200000u) != 0;
    const unsigned amount = (instruction >> 10) & 0x3Fu;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rd = static_cast<int>(instruction & 0x1Fu);
    if (n != width64) {
      if (error != nullptr) *error = "nativevm: invalid EXTR encoding";
      return false;
    }
    const unsigned width = width64 ? 64u : 32u;
    const uint64_t mask = WidthMask(width);
    const uint64_t low = ReadZ(rm) & mask;
    const uint64_t high = ReadZ(rn) & mask;
    const uint64_t result =
        amount == 0
            ? high
            : ((low >> amount) | (high << ((width - amount) & (width - 1)))) &
                  mask;
    WriteZ(rd, result, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7F800000u) == 0x33000000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const unsigned immr = (instruction >> 16) & 0x3Fu;
    const unsigned imms = (instruction >> 10) & 0x3Fu;
    const int source = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const uint64_t source_value = ReadZ(source);
    const uint64_t destination_value = ReadZ(destination) & WidthMask(width);
    uint64_t mask = 0;
    uint64_t inserted = 0;
    if (imms < immr) {
      const unsigned field_width = imms + 1;
      const unsigned lsb = (width - immr) & (width - 1);
      mask = (WidthMask(field_width) << lsb) & WidthMask(width);
      inserted = ((source_value & WidthMask(field_width)) << lsb) & mask;
    } else {
      const unsigned lsb = immr;
      const unsigned field_width = imms - immr + 1;
      mask = (WidthMask(field_width) << lsb) & WidthMask(width);
      inserted = ((source_value & WidthMask(field_width)) << lsb) & mask;
    }
    WriteZ(destination, (destination_value & ~mask) | inserted, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x7FE0FC00u) == 0x1AC02000u) {
    const bool width64 = Is64(instruction);
    const unsigned width = width64 ? 64 : 32;
    const uint64_t mask = WidthMask(width);
    const unsigned operation = (instruction >> 10) & 0x3u;
    const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const unsigned amount = static_cast<unsigned>(ReadZ(right)) & (width - 1);
    const uint64_t value = ReadZ(left) & mask;
    uint64_t result = 0;
    if (operation == 0) {
      result = (value << amount) & mask;
    } else if (operation == 1) {
      result = value >> amount;
    } else if (operation == 2) {
      result = static_cast<uint64_t>(
          static_cast<int64_t>(SignExtend(value, width)) >> amount);
    } else if (amount == 0) {
      result = value;
    } else {
      result = (value >> amount) | ((value << (width - amount)) & mask);
    }
    WriteZ(destination, result & mask, width64);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFC00u) == 0x6F00E400u) {
    const int vd = static_cast<int>(instruction & 0x1Fu);
    std::memset(context_.vector[vd], 0, sizeof(context_.vector[vd]));
    context_.pc += 4;
    return true;
  }
  const uint32_t exclusive_pattern = instruction & 0x3F200C00u;
  const bool exclusive_non_pair = exclusive_pattern == 0x08000C00u;
  const bool exclusive_pair = (instruction & 0x3F000C00u) == 0x08000C00u &&
                              (instruction & 0x00200000u) != 0 &&
                              ((instruction >> 10) & 0x1Fu) != 0x1Fu;
  if (exclusive_non_pair || exclusive_pair) {
    const unsigned encoded_size = instruction >> 30;
    const bool pair = (instruction & 0x00200000u) != 0;
    const bool load = (instruction & 0x00400000u) != 0;
    if (pair && encoded_size != 2) {
      if (error != nullptr) *error = "nativevm: unsupported exclusive size";
      return false;
    }
    const size_t size = pair ? sizeof(uint64_t) : (size_t{1} << encoded_size);
    const int status_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int first_register = static_cast<int>(instruction & 0x1Fu);
    const int second_register = static_cast<int>((instruction >> 10) & 0x1Fu);
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size - 1)) != 0) {
      return Fault(A64FaultKind::kAlignment, address,
                   "unaligned exclusive access", error);
    }
    if (load) {
      uint64_t first = 0;
      uint64_t second = 0;
      if (!ReadMemoryValue(address, size, &first, "exclusive load", error) ||
          (pair && !ReadMemoryValue(address + size, size, &second,
                                    "exclusive pair load", error))) {
        return false;
      }
      WriteZ(first_register, first, size == 8);
      if (pair) WriteX(second_register, second);
      exclusive_address_ = address;
      exclusive_epoch_ = address_space_.MemoryEpoch();
      exclusive_size_ = size;
      exclusive_value_ = first;
      exclusive_value_2_ = second;
      exclusive_pair_ = pair;
      context_.pc += 4;
      return true;
    }
    uint64_t first = ReadZ(first_register);
    uint64_t second = pair ? ReadZ(second_register) : 0;
    if (!pair && status_register == kRegSp) {
      if (!WriteMemoryValue(address, size, first, "store-release", error)) {
        return false;
      }
      context_.pc += 4;
      return true;
    }
    const bool reserved = exclusive_address_ == address &&
                          exclusive_size_ == size && exclusive_pair_ == pair &&
                          exclusive_epoch_ == address_space_.MemoryEpoch();
    uint32_t status = 1;
    if (reserved) {
      if (pair) {
        uint64_t current_first = 0;
        uint64_t current_second = 0;
        if (!ReadMemoryValue(address, size, &current_first, "exclusive store",
                             error) ||
            !ReadMemoryValue(address + size, size, &current_second,
                             "exclusive pair store", error)) {
          return false;
        }
        if (current_first == exclusive_value_ &&
            current_second == exclusive_value_2_) {
          status = 0;
          if (!WriteMemoryValue(address, size, first, "exclusive store",
                                error) ||
              !WriteMemoryValue(address + size, size, second,
                                "exclusive pair store", error)) {
            return false;
          }
        }
      } else {
        uint64_t current = 0;
        if (!address_space_.CompareExchange(address, size, exclusive_value_,
                                            first, &current)) {
          return MemoryFault(address, "exclusive store", error);
        }
        if (current == exclusive_value_) {
          status = 0;
        }
      }
    }
    ClearExclusiveMonitor();
    WriteW(status_register, status);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200C00u) == 0x38200000u) {
    const unsigned encoded_size = instruction >> 30;
    const size_t size = size_t{1} << encoded_size;
    const int operand_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int result_register = static_cast<int>(instruction & 0x1Fu);
    const unsigned operation = (instruction >> 12) & 0xFu;
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size - 1)) != 0) {
      return Fault(A64FaultKind::kAlignment, address,
                   "unaligned atomic access", error);
    }
    const uint64_t mask = WidthMask(encoded_size * 8);
    const uint64_t operand = ReadZ(operand_register) & mask;
    GuestAtomicOperation atomic_operation;
    switch (operation) {
    case 0:
      atomic_operation = GuestAtomicOperation::kAdd;
      break;
    case 1:
      atomic_operation = GuestAtomicOperation::kClear;
      break;
    case 2:
      atomic_operation = GuestAtomicOperation::kXor;
      break;
    case 3:
      atomic_operation = GuestAtomicOperation::kOr;
      break;
    case 4:
      atomic_operation = GuestAtomicOperation::kSignedMax;
      break;
    case 5:
      atomic_operation = GuestAtomicOperation::kSignedMin;
      break;
    case 6:
      atomic_operation = GuestAtomicOperation::kUnsignedMax;
      break;
    case 7:
      atomic_operation = GuestAtomicOperation::kUnsignedMin;
      break;
    case 8:
      atomic_operation = GuestAtomicOperation::kSwap;
      break;
    default:
      if (error != nullptr) {
        *error = "nativevm: unsupported atomic memory operation";
      }
      return Fault(A64FaultKind::kIll, current_pc, "atomic memory operation",
                   error);
    }
    uint64_t old = 0;
    if (!address_space_.AtomicReadModifyWrite(address, size, operand,
                                              atomic_operation, &old)) {
      return MemoryFault(address, "atomic memory operation", error);
    }
    WriteZ(result_register, old & mask, encoded_size == 3);
    ClearExclusiveMonitor();
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3F200C00u) == 0x08200C00u) {
    const unsigned encoded_size = instruction >> 30;
    if (encoded_size < 2) {
      if (error != nullptr)
        *error = "nativevm: unsupported compare-exchange size";
      return false;
    }
    const size_t size = size_t{1} << encoded_size;
    const int expected_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int desired_register = static_cast<int>(instruction & 0x1Fu);
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size - 1)) != 0) {
      return Fault(A64FaultKind::kAlignment, address,
                   "unaligned compare-exchange", error);
    }
    const uint64_t mask = WidthMask(encoded_size * 8);
    const uint64_t expected = ReadZ(expected_register) & mask;
    uint64_t old = 0;
    if (!address_space_.CompareExchange(address, size, expected,
                                        ReadZ(desired_register) & mask, &old)) {
      return MemoryFault(address, "compare-exchange", error);
    }
    WriteZ(desired_register, old, encoded_size == 3);
    ClearExclusiveMonitor();
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3A000000u) == 0x28000000u) {
    const bool vector = (instruction & 0x04000000u) != 0;
    const uint32_t opc = (instruction >> 30) & 0x3u;
    const bool load = (instruction & 0x00400000u) != 0;
    const uint32_t index_mode = (instruction >> 23) & 0x3u;
    int64_t immediate = SignExtend((instruction >> 15) & 0x7Fu, 7);
    const unsigned element_size = vector ? (opc == 0   ? 4u
                                            : opc == 1 ? 8u
                                                       : 16u)
                                         : (opc == 0 ? 4u : 8u);
    immediate *= element_size;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const int rt2 = static_cast<int>((instruction >> 10) & 0x1Fu);
    uint64_t base = rn == kRegSp ? ReadSp() : ReadZ(rn);
    const uint64_t address =
        index_mode == 2 || index_mode == 3
            ? static_cast<uint64_t>(static_cast<int64_t>(base) + immediate)
            : base;
    const uint64_t second = address + element_size;
    auto read_element = [&](uint64_t where, int reg) -> bool {
      if (vector) {
        return address_space_.Read(where, context_.vector[reg], element_size);
      }
      uint64_t value = 0;
      if (!address_space_.Read(where, &value, element_size)) return false;
      if (element_size == 4) {
        WriteW(reg, static_cast<uint32_t>(value));
      } else {
        WriteX(reg, value);
      }
      return true;
    };
    auto write_element = [&](uint64_t where, int reg) -> bool {
      if (vector) {
        return address_space_.Write(where, context_.vector[reg], element_size);
      }
      uint64_t value =
          element_size == 4 ? static_cast<uint32_t>(ReadZ(reg)) : ReadZ(reg);
      return address_space_.Write(where, &value, element_size);
    };
    if (load) {
      if (trace) {
        std::fprintf(
            stderr,
            "PAIR load pc=0x%llx addr=0x%llx rt=%d/%llx rt2=%d/%llx size=%u\n",
            static_cast<unsigned long long>(current_pc),
            static_cast<unsigned long long>(address), rt,
            static_cast<unsigned long long>(ReadZ(rt)), rt2,
            static_cast<unsigned long long>(ReadZ(rt2)), element_size);
      }
      if (!read_element(address, rt)) {
        return MemoryFault(address, "pair load", error);
      }
      if (!read_element(second, rt2)) {
        return MemoryFault(second, "pair load", error);
      }
    } else {
      if (trace) {
        std::fprintf(
            stderr,
            "PAIR store pc=0x%llx addr=0x%llx rt=%d/%llx rt2=%d/%llx size=%u\n",
            static_cast<unsigned long long>(current_pc),
            static_cast<unsigned long long>(address), rt,
            static_cast<unsigned long long>(ReadZ(rt)), rt2,
            static_cast<unsigned long long>(ReadZ(rt2)), element_size);
      }
      if (!write_element(address, rt)) {
        return MemoryFault(address, "pair store", error);
      }
      if (!write_element(second, rt2)) {
        return MemoryFault(second, "pair store", error);
      }
    }
    if (index_mode == 1 || index_mode == 3) {
      const uint64_t writeback =
          static_cast<uint64_t>(static_cast<int64_t>(base) + immediate);
      if (rn == kRegSp) {
        WriteSp(writeback);
      } else {
        WriteX(rn, writeback);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B000000u) == 0x18000000u) {
    const uint32_t opc = (instruction >> 30) & 0x3u;
    const bool vector = (instruction & 0x04000000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    const uint64_t address =
        static_cast<uint64_t>(static_cast<int64_t>(current_pc) + offset);
    if (!vector && opc == 3) {
      context_.pc += 4;
      return true;
    }
    size_t size = 0;
    if (vector) {
      size = opc == 0 ? 4u : opc == 1 ? 8u : opc == 2 ? 16u : 0u;
    } else {
      size = opc == 0 ? 4u : 8u;
    }
    if (size == 0) {
      if (error != nullptr) *error = "nativevm: invalid literal load";
      return Fault(A64FaultKind::kIll, current_pc, "literal load", error);
    }
    if (vector) {
      if (!address_space_.Read(address, context_.vector[destination], size)) {
        return MemoryFault(address, "literal vector load", error);
      }
    } else {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, size)) {
        return MemoryFault(address, "literal load", error);
      }
      if (opc == 2) {
        value = static_cast<uint64_t>(SignExtend(value, 32));
        WriteX(destination, value);
      } else {
        WriteZ(destination, value, opc == 1);
      }
    }
    context_.pc += 4;
    return true;
  }
  const uint32_t scalar_memory_pattern = instruction & 0x3F200000u;
  const unsigned scalar_memory_size = instruction >> 30;
  const unsigned scalar_memory_opc = (instruction >> 22) & 0x3u;
  if ((scalar_memory_size != 0 || scalar_memory_opc >= 2) &&
      (scalar_memory_pattern == 0x3D000000u ||
       scalar_memory_pattern == 0x3C000000u)) {
    const unsigned opc = scalar_memory_opc;
    const bool quad = scalar_memory_size == 0 && opc >= 2;
    if (!quad && opc > 1) {
      if (error != nullptr)
        *error = "nativevm: unsupported SIMD load/store opc";
      return false;
    }
    const int reg = static_cast<int>(instruction & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint64_t base =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    const unsigned access_size = quad ? 16u : (1u << scalar_memory_size);
    const unsigned offset_scale = quad ? 1u : access_size;
    const unsigned index_mode = (instruction >> 10) & 0x3u;
    int64_t offset = 0;
    if (scalar_memory_pattern == 0x3D000000u) {
      offset =
          static_cast<int64_t>((instruction >> 10) & 0xFFFu) * offset_scale;
    } else {
      offset = SignExtend((instruction >> 12) & 0x1FFu, 9) * offset_scale;
    }
    const bool writeback = scalar_memory_pattern == 0x3C000000u &&
                           (index_mode == 1 || index_mode == 3);
    const uint64_t address = static_cast<uint64_t>(
        static_cast<int64_t>(base) +
        (scalar_memory_pattern == 0x3D000000u || index_mode != 1 ? offset : 0));
    const bool load = quad ? opc == 3 : opc == 1;
    if (!AccessVector(address, reg, access_size, load, error)) {
      return false;
    }
    if (writeback) {
      const uint64_t updated =
          static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
      if (base_register == kRegSp) {
        WriteSp(updated);
      } else {
        WriteX(base_register, updated);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B000000u) == 0x39000000u) {
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
    const uint64_t offset = static_cast<uint64_t>((instruction >> 10) & 0xFFFu)
                            << size;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    uint64_t address = rn == kRegSp ? ReadSp() : ReadZ(rn);
    address += offset;
    const unsigned bits = 8u << size;
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    if (operation.load) {
      uint64_t value = 0;
      bool memory_ok = false;
      if (size == 0) {
        uint8_t v = 0;
        memory_ok = address_space_.ReadU8(address, &v);
        if (memory_ok) value = v;
      } else if (size == 1) {
        uint16_t v = 0;
        memory_ok = address_space_.ReadU16(address, &v);
        if (memory_ok) value = v;
      } else if (size == 2) {
        uint32_t v = 0;
        memory_ok = address_space_.ReadU32(address, &v);
        if (memory_ok) value = v;
      } else {
        memory_ok = address_space_.ReadU64(address, &value);
      }
      if (!memory_ok) {
        return MemoryFault(address, "load", error);
      }
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
      size_t bytes = 1u << size;
      if (!address_space_.Write(address, &value, bytes)) {
        return MemoryFault(address, "store", error);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200C00u) == 0x38200800u) {
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const unsigned option = (instruction >> 13) & 0x7u;
    const unsigned shift = (instruction >> 12) & 0x1u;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    const uint64_t index =
        ExtendRegisterOffset(ReadZ(rm), option, shift != 0 ? size : 0);
    const uint64_t address = (rn == kRegSp ? ReadSp() : ReadZ(rn)) + index;
    const unsigned bits = 8u << size;
    if (operation.load) {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, 1u << size)) {
        return MemoryFault(address, "register-offset load", error);
      }
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
      if (!address_space_.Write(address, &value, 1u << size)) {
        return MemoryFault(address, "register-offset store", error);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200000u) == 0x38000000u) {
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
    const int64_t offset = SignExtend((instruction >> 12) & 0x1FFu, 9);
    const unsigned index_mode = (instruction >> 10) & 0x3u;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const uint64_t base = rn == kRegSp ? ReadSp() : ReadZ(rn);
    const bool writeback = index_mode == 1 || index_mode == 3;
    const uint64_t address = static_cast<uint64_t>(
        static_cast<int64_t>(base) +
        (index_mode == 0 || index_mode == 2 || index_mode == 3 ? offset : 0));
    const unsigned bits = 8u << size;
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    if (operation.load) {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, 1u << size)) {
        return MemoryFault(address, "unscaled load", error);
      }
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
      if (!address_space_.Write(address, &value, 1u << size)) {
        return MemoryFault(address, "unscaled store", error);
      }
    }
    if (writeback) {
      const uint64_t updated =
          static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
      if (rn == kRegSp) {
        WriteSp(updated);
      } else {
        WriteX(rn, updated);
      }
    }
    context_.pc += 4;
    return true;
  }

  if (error != nullptr) {
    fault_kind_ = A64FaultKind::kIll;
    fault_address_ = current_pc;
    char text[96];
    std::snprintf(text, sizeof(text),
                  "nativevm: unsupported A64 instruction 0x%08x at 0x%llx",
                  instruction, static_cast<unsigned long long>(current_pc));
    *error = text;
  }
  return false;
}

A64CallResult A64Cpu::Call(uint64_t guest_pc,
                           const std::vector<uint64_t>& arguments,
                           uint64_t max_steps) {
  A64CallResult result;
  termination_requested_ = false;
  requested_termination_ = A64CallTermination::kReturned;
  requested_return_value_ = 0;
  result.first_pc = guest_pc;
  result.last_pc = guest_pc;
  context_.pc = guest_pc;
  WriteX(30, kReturnSentinel);
  for (size_t i = 0; i < arguments.size() && i < 8; ++i) {
    WriteX(static_cast<int>(i), arguments[i]);
  }
  std::array<uint64_t, 256> recent_pcs{};
  std::array<uint32_t, 256> recent_instructions{};
  size_t recent_count = 0;
  auto make_failure = [&](std::string error, bool* handled) {
    *handled = fault_kind_ != A64FaultKind::kNone && fault_handler_ &&
               fault_handler_(fault_kind_, *this, &error);
    if (*handled) return result;
    result.error = std::move(error) + " (guest pc=0x" + [&] {
      char pc_text[32];
      std::snprintf(pc_text, sizeof(pc_text), "%llx",
                    static_cast<unsigned long long>(result.last_pc));
      return std::string(pc_text);
    }() + ")";
    const size_t available = std::min(recent_count, recent_pcs.size());
    const size_t first = (recent_count - available) % recent_pcs.size();
    for (size_t index = 0; index < available; ++index) {
      const size_t slot = (first + index) % recent_pcs.size();
      char line[96];
      std::snprintf(line, sizeof(line), "pc=0x%llx insn=%08x",
                    static_cast<unsigned long long>(recent_pcs[slot]),
                    recent_instructions[slot]);
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "DexVmA64Trace", "%s", line);
#else
      std::fprintf(stderr, "A64TRACE %s\n", line);
#endif
    }
    return result;
  };
  for (uint64_t step = 0; step < max_steps; ++step) {
    result.steps = step + 1;
    result.last_pc = context_.pc;
    if (context_.pc == kReturnSentinel) {
      result.termination = requested_termination_;
      result.ok = termination_requested_
                      ? requested_termination_ != A64CallTermination::kCancelled
                      : true;
      result.value = requested_termination_ == A64CallTermination::kCancelled
                         ? std::numeric_limits<uint64_t>::max()
                         : ReadX(0);
      if (requested_termination_ == A64CallTermination::kExited) {
#if defined(__ANDROID__)
        __android_log_print(
            ANDROID_LOG_INFO, "DexVmA64Trace",
            "guest exited value=%llu pc=0x%llx sp=0x%llx lr=0x%llx",
            static_cast<unsigned long long>(result.value),
            static_cast<unsigned long long>(result.last_pc),
            static_cast<unsigned long long>(context_.sp),
            static_cast<unsigned long long>(ReadX(30)));
        if (result.value == 134) {
          const size_t available = std::min(recent_count, recent_pcs.size());
          const size_t first = (recent_count - available) % recent_pcs.size();
          for (size_t index = 0; index < available; ++index) {
            const size_t slot = (first + index) % recent_pcs.size();
            __android_log_print(
                ANDROID_LOG_INFO, "DexVmA64Trace", "pc=0x%llx insn=%08x",
                static_cast<unsigned long long>(recent_pcs[slot]),
                recent_instructions[slot]);
          }
        }
#endif
      }
      return result;
    }
    size_t native_operations = 0;
    std::string native_error;
    const BlockRunResult native_result =
        TryExecuteNativeBlock(&native_operations, &native_error);
    if (context_.pc == kReturnSentinel) continue;
    if (native_result == BlockRunResult::kExecuted) {
      if (native_operations > 1) step += native_operations - 1;
      result.steps = step + 1;
      result.last_pc = context_.pc;
      continue;
    }
    if (native_result == BlockRunResult::kRuntimeBoundary) {
      if (native_operations > 1) step += native_operations - 1;
      result.steps = step + 1;
      result.last_pc = context_.pc;
    }
    if (native_result == BlockRunResult::kFailed) {
      result.last_pc = context_.pc;
      bool handled = false;
      A64CallResult failure = make_failure(std::move(native_error), &handled);
      if (handled) continue;
      return failure;
    }
    if (native_result != BlockRunResult::kRuntimeBoundary) {
      size_t block_operations = 0;
      std::string block_error;
      const BlockRunResult block_result =
          ExecuteDecodedBlock(&block_operations, &block_error);
      if (block_result == BlockRunResult::kFailed) {
        result.last_pc = context_.pc;
        bool handled = false;
        A64CallResult failure = make_failure(std::move(block_error), &handled);
        if (handled) continue;
        return failure;
      }
      if (block_result == BlockRunResult::kExecuted) {
        if (block_operations > 1) step += block_operations - 1;
        result.steps = step + 1;
        result.last_pc = context_.pc;
        continue;
      }
    }
    uint32_t traced_instruction = 0;
    const uint64_t traced_pc = context_.pc;
    if (address_space_.ReadU32(traced_pc, &traced_instruction)) {
      const size_t slot = recent_count % recent_pcs.size();
      recent_pcs[slot] = traced_pc;
      recent_instructions[slot] = traced_instruction;
      ++recent_count;
    }
    std::string error;
    if (!Step(&error)) {
      bool handled = false;
      A64CallResult failure = make_failure(std::move(error), &handled);
      if (handled) continue;
      return failure;
    }
  }
  result.error = "nativevm: instruction step limit exceeded";
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "DexVmA64Trace",
                      "step limit exceeded pc=0x%llx sp=0x%llx lr=0x%llx",
                      static_cast<unsigned long long>(result.last_pc),
                      static_cast<unsigned long long>(context_.sp),
                      static_cast<unsigned long long>(ReadX(30)));
  const size_t available = std::min(recent_count, recent_pcs.size());
  const size_t first = (recent_count - available) % recent_pcs.size();
  for (size_t index = 0; index < available; ++index) {
    const size_t slot = (first + index) % recent_pcs.size();
    __android_log_print(ANDROID_LOG_INFO, "DexVmA64Trace",
                        "pc=0x%llx insn=%08x",
                        static_cast<unsigned long long>(recent_pcs[slot]),
                        recent_instructions[slot]);
  }
#endif
  return result;
}

A64CallResult A64Cpu::CallNested(uint64_t guest_pc,
                                 const std::vector<uint64_t>& arguments,
                                 uint64_t max_steps) {
  const A64ThreadContext saved_context = context_;
  const bool saved_termination_requested = termination_requested_;
  const A64CallTermination saved_termination = requested_termination_;
  const uint64_t saved_return_value = requested_return_value_;
  A64CallResult result = Call(guest_pc, arguments, max_steps);
  context_ = saved_context;
  termination_requested_ = saved_termination_requested;
  requested_termination_ = saved_termination;
  requested_return_value_ = saved_return_value;
  return result;
}

} // namespace dexvm::nativevm
