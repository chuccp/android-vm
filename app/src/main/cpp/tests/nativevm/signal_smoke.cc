#include <cstdint>
#include <sys/mman.h>
#include <iostream>
#include <string>
#include <vector>

#include "nativevm/guest_native_runtime.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

void MovWide(std::vector<uint32_t>* code, int reg, uint64_t value) {
  code->push_back(0xD2800000u |
                  (static_cast<uint32_t>(value & 0xFFFFu) << 5) |
                  static_cast<uint32_t>(reg));
  for (int shift = 16; shift <= 48; shift += 16) {
    code->push_back(
        0xF2800000u |
        (static_cast<uint32_t>(shift / 16) << 21) |
        (static_cast<uint32_t>((value >> shift) & 0xFFFFu) << 5) |
        static_cast<uint32_t>(reg));
  }
}

}  // namespace

int main() {
  using namespace dexvm::nativevm;
  GuestNativeRuntime runtime;
  std::string error;
  bool pass = Check(runtime.PrepareJniShell(&error),
                    error.empty() ? "Guest signal runtime ready" : error);
  uint64_t sigaction_token = 0;
  uint64_t raise_token = 0;
  uint64_t procmask_token = 0;
  uint64_t pending_token = 0;
  uint64_t sigwait_token = 0;
  uint64_t setitimer_token = 0;
  pass &= Check(runtime.FindExternalSymbol("sigaction", &sigaction_token) &&
                    runtime.FindExternalSymbol("raise", &raise_token) &&
                    runtime.FindExternalSymbol("sigprocmask", &procmask_token) &&
                    runtime.FindExternalSymbol("sigpending", &pending_token) &&
                    runtime.FindExternalSymbol("sigwait", &sigwait_token) &&
                    runtime.FindExternalSymbol("setitimer", &setitimer_token),
                "Guest signal entry points are installed");

  const uint64_t handler = runtime.AllocateGuestMemory(0x1000, 16, &error);
  const uint64_t state = runtime.AllocateGuestMemory(0x1000, 16, &error);
  const uint64_t action = state + 0x100;
  const uint64_t blocked_set = state + 0x200;
  const uint64_t pending_set = state + 0x208;
  const uint64_t counter = state + 0x300;
  const uint64_t observed_pc = state + 0x308;
  const uint64_t observed_sp = state + 0x310;
  std::vector<uint32_t> code;
  MovWide(&code, 9, counter);
  code.push_back(0xB940012Au);  // ldr w10, [x9]
  code.push_back(0x1100054Au);  // add w10, w10, #1
  code.push_back(0xB900012Au);  // str w10, [x9]
  MovWide(&code, 10, observed_pc);
  code.push_back(0xF940DC4Bu);  // ldr x11, [x2, #440]
  code.push_back(0xF900014Bu);  // str x11, [x10]
  MovWide(&code, 10, observed_sp);
  code.push_back(0xF940D84Bu);  // ldr x11, [x2, #432]
  code.push_back(0xF900014Bu);  // str x11, [x10]
  code.push_back(0x52800000u);  // mov w0, #0
  code.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(handler, code.data(),
                                code.size() * sizeof(uint32_t));
  runtime.address_space().WriteU32(action, 4);  // SA_SIGINFO
  runtime.address_space().WriteU64(action + 8, handler);
  runtime.address_space().WriteU64(action + 16, 0);
  runtime.address_space().WriteU64(action + 24, 0);
  NativeCallResult installed =
      runtime.CallAddress(sigaction_token, {10, action, 0});
  NativeCallResult raised = runtime.CallAddress(raise_token, {10});
  uint32_t handler_count = 0;
  uint64_t context_pc = 0;
  uint64_t context_sp = 0;
  runtime.address_space().ReadU32(counter, &handler_count);
  runtime.address_space().ReadU64(observed_pc, &context_pc);
  runtime.address_space().ReadU64(observed_sp, &context_sp);
  if (!installed.ok || installed.value != 0 || !raised.ok ||
      handler_count != 1 || context_pc == 0 || context_sp == 0) {
    std::cerr << "raise: install_ok=" << installed.ok
              << " install_value=" << installed.value
              << " raise_ok=" << raised.ok << " raise_value=" << raised.value
              << " raise_error=" << raised.error << " count=" << handler_count
              << " pc=" << context_pc << " sp=" << context_sp << "\n";
  }
  pass &= Check(installed.ok && installed.value == 0 && raised.ok &&
                    handler_count == 1 && context_pc != 0 &&
                    context_sp != 0,
                "raise executes the Guest handler with siginfo/ucontext");

  runtime.address_space().WriteU64(blocked_set, uint64_t{1} << 11);
  pass &= Check(runtime.CallAddress(sigaction_token, {12, action, 0}).ok,
                "second Guest signal action installed");
  NativeCallResult block_result =
      runtime.CallAddress(procmask_token, {0, blocked_set, 0});
  if (!block_result.ok || block_result.value != 0) {
    std::cerr << "block: ok=" << block_result.ok
              << " value=" << block_result.value
              << " error=" << block_result.error << "\n";
  }
  pass &= Check(block_result.ok && block_result.value == 0,
                "Guest SIGUSR2 blocked");
  runtime.CallAddress(raise_token, {12});
  runtime.address_space().ReadU32(counter, &handler_count);
  if (handler_count != 1) {
    std::cerr << "blocked raise count=" << handler_count << "\n";
  }
  pass &= Check(handler_count == 1,
                "blocked Guest signal remains pending");
  pass &= Check(runtime.CallAddress(pending_token, {pending_set, 0, 0}).ok,
                "sigpending reads the Guest thread mask");
  uint64_t pending = 0;
  runtime.address_space().ReadU64(pending_set, &pending);
  if ((pending & (uint64_t{1} << 11)) == 0) {
    std::cerr << "pending mask=0x" << std::hex << pending << std::dec << "\n";
  }
  pass &= Check((pending & (uint64_t{1} << 11)) != 0,
                "pending mask contains SIGUSR2");
  pass &= Check(runtime.CallAddress(procmask_token, {1, blocked_set, 0}).ok,
                "Guest SIGUSR2 unblocked");
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(handler_count == 2,
                "unblocking delivers the pending Guest signal");
  runtime.CallAddress(procmask_token, {0, blocked_set, 0});
  runtime.CallAddress(raise_token, {12});
  runtime.address_space().ReadU32(counter, &handler_count);
  const uint64_t wait_result = state + 0x218;
  NativeCallResult waited =
      runtime.CallAddress(sigwait_token, {blocked_set, wait_result, 0});
  uint32_t waited_signal = 0;
  runtime.address_space().ReadU32(wait_result, &waited_signal);
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(waited.ok && waited.value == 0 && waited_signal == 12 &&
                    handler_count == 2,
                "sigwait consumes the pending Guest signal");
  runtime.CallAddress(procmask_token, {1, blocked_set, 0});
  runtime.CallAddress(raise_token, {12});
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(handler_count == 3,
                "signal delivery resumes after sigwait clears the pending state");

  const uint64_t fault_handler = state + 0x500;
  const uint64_t fault_counter = state + 0x600;
  std::vector<uint32_t> fault_code;
  MovWide(&fault_code, 9, fault_counter);
  fault_code.push_back(0xB940012Au);  // ldr w10, [x9]
  fault_code.push_back(0x1100054Au);  // add w10, w10, #1
  fault_code.push_back(0xB900012Au);  // str w10, [x9]
  fault_code.push_back(0xF940DC4Au);  // ldr x10, [x2, #440]
  fault_code.push_back(0x9100114Au);  // add x10, x10, #4
  fault_code.push_back(0xF900DC4Au);  // str x10, [x2, #440]
  fault_code.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(fault_handler, fault_code.data(),
                                fault_code.size() * sizeof(uint32_t));
  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, fault_handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {4, action, 0}).ok,
                "Guest SIGILL action installed");
  const uint64_t fault_program = state + 0x700;
  const uint32_t fault_words[] = {
      0x00000000u,  // undefined instruction
      0x528000E0u,  // mov w0, #7
      0xD65F03C0u,  // ret
  };
  runtime.address_space().Write(fault_program, fault_words,
                                sizeof(fault_words));
  NativeCallResult recovered = runtime.CallAddress(fault_program, {});
  uint32_t fault_count = 0;
  runtime.address_space().ReadU32(fault_counter, &fault_count);
  pass &= Check(recovered.ok && recovered.value == 7 && fault_count == 1,
                "SIGILL handler rewrites ucontext PC and resumes Guest");

  const uint64_t segv_handler = state + 0x800;
  const uint64_t segv_counter = state + 0x900;
  const uint64_t segv_address = state + 0x908;
  const uint64_t segv_code = state + 0x910;
  std::vector<uint32_t> segv_code_words;
  MovWide(&segv_code_words, 9, segv_counter);
  segv_code_words.push_back(0xB940012Au);  // ldr w10, [x9]
  segv_code_words.push_back(0x1100054Au);  // add w10, w10, #1
  segv_code_words.push_back(0xB900012Au);  // str w10, [x9]
  segv_code_words.push_back(0xF940082Bu);  // ldr x11, [x1, #16]
  MovWide(&segv_code_words, 10, segv_address);
  segv_code_words.push_back(0xF900014Bu);  // str x11, [x10]
  segv_code_words.push_back(0xB940082Bu);  // ldr w11, [x1, #8]
  MovWide(&segv_code_words, 10, segv_code);
  segv_code_words.push_back(0xB900014Bu);  // str w11, [x10]
  segv_code_words.push_back(0xF940DC4Au);  // ldr x10, [x2, #440]
  segv_code_words.push_back(0x9100114Au);  // add x10, x10, #4
  segv_code_words.push_back(0xF900DC4Au);  // str x10, [x2, #440]
  segv_code_words.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(segv_handler, segv_code_words.data(),
                                segv_code_words.size() * sizeof(uint32_t));
  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, segv_handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {11, action, 0}).ok,
                "Guest SIGSEGV action installed");
  const uint64_t segv_program = state + 0x980;
  std::vector<uint32_t> segv_program_words;
  MovWide(&segv_program_words, 9, 0x12345000);
  segv_program_words.push_back(0xB940012Au);  // ldr w10, [x9]
  segv_program_words.push_back(0x52800120u);  // mov w0, #9
  segv_program_words.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(segv_program, segv_program_words.data(),
                                segv_program_words.size() * sizeof(uint32_t));
  NativeCallResult segv_recovered = runtime.CallAddress(segv_program, {});
  uint32_t segv_count = 0;
  uint64_t segv_fault_address = 0;
  uint32_t segv_fault_code = 0;
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU64(segv_address, &segv_fault_address);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  if (!segv_recovered.ok || segv_recovered.value != 9 || segv_count != 1 ||
      segv_fault_address != 0x12345000 || segv_fault_code != 1) {
    std::cerr << "SIGSEGV recover: ok=" << segv_recovered.ok
              << " value=" << segv_recovered.value
              << " error=" << segv_recovered.error << " count=" << segv_count
              << " address=0x" << std::hex << segv_fault_address
              << " code=" << std::dec << segv_fault_code << "\n";
  }
  pass &= Check(segv_recovered.ok && segv_recovered.value == 9 &&
                    segv_count == 1 && segv_fault_address == 0x12345000 &&
                    segv_fault_code == 1,
                "data access faults carry SIGSEGV si_addr/si_code and recover");
  void* readonly_memory = runtime.address_space().Reserve(
      0x1000, PROT_READ, "signal-readonly-probe", &error);
  pass &= Check(readonly_memory != nullptr,
                error.empty() ? "read-only fault probe mapped" : error);
  if (readonly_memory == nullptr) return 1;
  runtime.address_space().WriteU32(segv_counter, 0);
  runtime.address_space().WriteU64(segv_address, 0);
  runtime.address_space().WriteU32(segv_code, 0);
  const uint64_t permission_program = state + 0x9c0;
  std::vector<uint32_t> permission_program_words;
  MovWide(&permission_program_words, 9,
          reinterpret_cast<uintptr_t>(readonly_memory));
  permission_program_words.push_back(0xB900013Fu);  // str wzr, [x9]
  permission_program_words.push_back(0x52800140u);  // mov w0, #10
  permission_program_words.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(permission_program,
                                permission_program_words.data(),
                                permission_program_words.size() *
                                    sizeof(uint32_t));
  NativeCallResult permission_recovered =
      runtime.CallAddress(permission_program, {});
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU64(segv_address, &segv_fault_address);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  pass &= Check(permission_recovered.ok && permission_recovered.value == 10 &&
                    segv_count == 1 &&
                    segv_fault_address ==
                        reinterpret_cast<uintptr_t>(readonly_memory) &&
                    segv_fault_code == 2,
                "read-only writes report SIGSEGV SEGV_ACCERR");
  runtime.address_space().WriteU32(segv_counter, 0);
  runtime.address_space().WriteU64(segv_address, 0);
  runtime.address_space().WriteU32(segv_code, 0);
  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, segv_handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {5, action, 0}).ok,
                "Guest SIGTRAP action installed");
  const uint64_t trap_program = state + 0xa00;
  const uint32_t trap_words[] = {
      0xD4200000u,  // brk #0
      0x52800160u,  // mov w0, #11
      0xD65F03C0u,  // ret
  };
  runtime.address_space().Write(trap_program, trap_words,
                                sizeof(trap_words));
  NativeCallResult trap_recovered = runtime.CallAddress(trap_program, {});
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU64(segv_address, &segv_fault_address);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  pass &= Check(trap_recovered.ok && trap_recovered.value == 11 &&
                    segv_count == 1 && segv_fault_address == trap_program &&
                    segv_fault_code == 1,
                "BRK reports SIGTRAP TRAP_BRKPT and resumes after the trap");

  runtime.address_space().WriteU32(segv_counter, 0);
  runtime.address_space().WriteU64(segv_address, 0);
  runtime.address_space().WriteU32(segv_code, 0);
  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, segv_handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {7, action, 0}).ok,
                "Guest SIGBUS action installed");
  const uint64_t bus_program = state + 0xb00;
  const uint64_t misaligned_word = ((state + 0xc00) & ~uint64_t{7}) + 2;
  std::vector<uint32_t> bus_words;
  MovWide(&bus_words, 9, misaligned_word);
  bus_words.push_back(0x885F7D20u);  // ldxr w0, [x9]
  bus_words.push_back(0x528001A0u);  // mov w0, #13
  bus_words.push_back(0xD65F03C0u);
  runtime.address_space().Write(bus_program, bus_words.data(),
                                bus_words.size() * sizeof(uint32_t));
  NativeCallResult bus_recovered = runtime.CallAddress(bus_program, {});
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU64(segv_address, &segv_fault_address);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  if (!bus_recovered.ok || bus_recovered.value != 13 || segv_count != 1 ||
      segv_fault_address != misaligned_word || segv_fault_code != 1) {
    std::cerr << "SIGBUS recover: ok=" << bus_recovered.ok
              << " value=" << bus_recovered.value
              << " error=" << bus_recovered.error << " count=" << segv_count
              << " address=0x" << std::hex << segv_fault_address
              << " code=" << std::dec << segv_fault_code << "\n";
  }
  pass &= Check(bus_recovered.ok && bus_recovered.value == 13 &&
                    segv_count == 1 &&
                    segv_fault_address == misaligned_word &&
                    segv_fault_code == 1,
                "unaligned exclusive access reports SIGBUS BUS_ADRALN");

  runtime.address_space().WriteU32(segv_counter, 0);
  runtime.address_space().WriteU64(segv_address, 0);
  runtime.address_space().WriteU32(segv_code, 0);
  pass &= Check(runtime.CallAddress(sigaction_token, {8, action, 0}).ok,
                "Guest SIGFPE action installed");
  const uint64_t fpe_program = state + 0xd00;
  std::vector<uint32_t> fpe_words;
  MovWide(&fpe_words, 1, 0x7FF8000000000000ULL);
  fpe_words.push_back(0x9E670021u);  // fmov d1, x1
  fpe_words.push_back(0xD2802000u);  // mov x0, #0x100
  fpe_words.push_back(0xD51B4400u);  // msr fpcr, x0
  fpe_words.push_back(0x9E780020u);  // fcvtzs x0, d1
  fpe_words.push_back(0x528001C0u);  // mov w0, #14
  fpe_words.push_back(0xD65F03C0u);
  runtime.address_space().Write(fpe_program, fpe_words.data(),
                                fpe_words.size() * sizeof(uint32_t));
  NativeCallResult fpe_recovered = runtime.CallAddress(fpe_program, {});
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  if (!fpe_recovered.ok || fpe_recovered.value != 14 || segv_count != 1 ||
      segv_fault_code != 7) {
    std::cerr << "SIGFPE recover: ok=" << fpe_recovered.ok
              << " value=" << fpe_recovered.value
              << " error=" << fpe_recovered.error << " count=" << segv_count
              << " code=" << segv_fault_code << "\n";
  }
  pass &= Check(fpe_recovered.ok && fpe_recovered.value == 14 &&
                    segv_count == 1 && segv_fault_code == 7,
                "enabled FP invalid operation reports SIGFPE FPE_FLTINV");

  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {14, action, 0}).ok,
                "Guest SIGALRM action installed");
  const uint64_t timer_value = state + 0x680;
  runtime.address_space().WriteU64(timer_value, 0);
  runtime.address_space().WriteU64(timer_value + 8, 0);
  runtime.address_space().WriteU64(timer_value + 16, 0);
  runtime.address_space().WriteU64(timer_value + 24, 5000);
  runtime.address_space().WriteU32(counter, 0);
  NativeCallResult timer_set =
      runtime.CallAddress(setitimer_token, {0, timer_value, 0});
  const uint64_t timer_loop = state + 0x700;
  std::vector<uint32_t> timer_code;
  MovWide(&timer_code, 10, counter);
  timer_code.push_back(0xB9400149u);  // ldr w9, [x10]
  timer_code.push_back(0x35000049u);  // cbnz w9, +8
  timer_code.push_back(0x17FFFFFEu);  // b -8
  timer_code.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(timer_loop, timer_code.data(),
                                timer_code.size() * sizeof(uint32_t));
  NativeCallResult timer_wait = runtime.CallAddress(timer_loop, {});
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(timer_set.ok && timer_set.value == 0 && timer_wait.ok &&
                    handler_count == 1,
                "setitimer posts SIGALRM at a Guest instruction boundary");
  return pass ? 0 : 1;
}
