#include <jni.h>
#include <pthread.h>
#include <signal.h>
#include <sys/time.h>
#include <ucontext.h>

#include <cstdint>

#if defined(__aarch64__)

namespace {

volatile sig_atomic_t signal_count = 0;
volatile sig_atomic_t observed_signal = 0;
volatile uintptr_t observed_pc = 0;
volatile uintptr_t observed_sp = 0;
volatile sig_atomic_t cross_thread_seen = 0;
volatile sig_atomic_t timer_seen = 0;
volatile sig_atomic_t segv_seen = 0;
volatile sig_atomic_t trap_seen = 0;
volatile sig_atomic_t observed_fault_code = 0;
volatile uintptr_t observed_fault_address = 0;

void GuestSignalHandler(int signal_number, siginfo_t* info, void* raw_context) {
  auto* context = static_cast<ucontext_t*>(raw_context);
  observed_signal = signal_number;
  observed_pc = context->uc_mcontext.pc;
  observed_sp = context->uc_mcontext.sp;
  if (signal_number == SIGILL || signal_number == SIGSEGV ||
      signal_number == SIGTRAP) {
    context->uc_mcontext.pc += 4;
  }
  if (signal_number == SIGSEGV) {
    segv_seen = 1;
    observed_fault_code = info->si_code;
    observed_fault_address =
        reinterpret_cast<uintptr_t>(info->si_addr);
  }
  if (signal_number == SIGTRAP) {
    trap_seen = 1;
    observed_fault_code = info->si_code;
    observed_fault_address =
        reinterpret_cast<uintptr_t>(info->si_addr);
  }
  signal_count = signal_count + 1;
  cross_thread_seen = 1;
  if (signal_number == SIGALRM) {
    timer_seen = 1;
  }
}

void* CrossThreadSignalWorker(void*) {
  while (cross_thread_seen == 0) {
    __asm__ __volatile__("yield");
  }
  return nullptr;
}

extern "C" __attribute__((naked, noinline)) int IllegalInstructionTarget() {
  __asm__ __volatile__(
      ".inst 0\n"
      ".inst 0x52800000\n"
      "ret\n");
}

extern "C" __attribute__((naked, noinline)) int DataFaultTarget() {
  __asm__ __volatile__(
      ".inst 0xd2824689\n"
      ".inst 0xb9400120\n"
      ".inst 0x52800000\n"
      "ret\n");
}

extern "C" __attribute__((naked, noinline)) int BreakpointTarget() {
  __asm__ __volatile__(
      ".inst 0xd4200000\n"
      ".inst 0x52800000\n"
      "ret\n");
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeSignalProbe(
    JNIEnv*, jclass) {
  struct sigaction replacement = {};
  struct sigaction previous = {};
  replacement.sa_sigaction = &GuestSignalHandler;
  replacement.sa_flags = SA_SIGINFO;
  sigemptyset(&replacement.sa_mask);
  if (sigaction(SIGUSR1, &replacement, &previous) != 0) return -1;
  struct sigaction previous_ill = {};
  if (sigaction(SIGILL, &replacement, &previous_ill) != 0) return -6;
  struct sigaction previous_segv = {};
  if (sigaction(SIGSEGV, &replacement, &previous_segv) != 0) return -11;
  struct sigaction previous_trap = {};
  if (sigaction(SIGTRAP, &replacement, &previous_trap) != 0) return -13;
  struct sigaction previous_alarm = {};
  if (sigaction(SIGALRM, &replacement, &previous_alarm) != 0) return -8;
  signal_count = 0;
  observed_signal = 0;
  observed_pc = 0;
  observed_sp = 0;
  if (raise(SIGUSR1) != 0) return -2;
  cross_thread_seen = 0;
  signal_count = 0;
  pthread_t worker;
  if (pthread_create(&worker, nullptr, &CrossThreadSignalWorker, nullptr) != 0) {
    return -3;
  }
  if (pthread_kill(worker, SIGUSR1) != 0) return -4;
  if (pthread_join(worker, nullptr) != 0) return -5;
  signal_count = 0;
  observed_signal = 0;
  observed_pc = 0;
  observed_sp = 0;
  if (IllegalInstructionTarget() != 0) return -7;
  const bool fault_ok =
      signal_count == 1 && observed_signal == SIGILL &&
      observed_pc != 0 && observed_sp != 0;
  signal_count = 0;
  observed_signal = 0;
  observed_pc = 0;
  observed_sp = 0;
  segv_seen = 0;
  observed_fault_code = 0;
  observed_fault_address = 0;
  if (DataFaultTarget() != 0) return -12;
  const bool segv_fault_ok =
      signal_count == 1 && observed_signal == SIGSEGV && segv_seen == 1 &&
      observed_pc != 0 && observed_fault_address == 0x1234 &&
      observed_fault_code == SEGV_MAPERR;
  signal_count = 0;
  observed_signal = 0;
  observed_pc = 0;
  observed_sp = 0;
  trap_seen = 0;
  observed_fault_code = 0;
  observed_fault_address = 0;
  if (BreakpointTarget() != 0) return -14;
  const bool trap_fault_ok =
      signal_count == 1 && observed_signal == SIGTRAP && trap_seen == 1 &&
      observed_pc != 0 && observed_fault_address == observed_pc &&
      observed_fault_code == TRAP_BRKPT;
  struct itimerval timer = {};
  timer.it_value.tv_usec = 5000;
  if (setitimer(ITIMER_REAL, &timer, nullptr) != 0) return -9;
  timer_seen = 0;
  while (timer_seen == 0) {
    __asm__ __volatile__("yield");
  }
  struct itimerval disabled = {};
  setitimer(ITIMER_REAL, &disabled, nullptr);
  sigaction(SIGALRM, &previous_alarm, nullptr);
  sigaction(SIGTRAP, &previous_trap, nullptr);
  sigaction(SIGSEGV, &previous_segv, nullptr);
  sigaction(SIGILL, &previous_ill, nullptr);
  sigaction(SIGUSR1, &previous, nullptr);
  return cross_thread_seen == 1 && fault_ok && segv_fault_ok &&
                 trap_fault_ok && timer_seen == 1
             ? 595
             : -10;
}

#else

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeSignalProbe(
    JNIEnv*, jclass) {
  return 595;
}

#endif
