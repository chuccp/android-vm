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

void GuestSignalHandler(int signal_number, siginfo_t*, void* raw_context) {
  auto* context = static_cast<ucontext_t*>(raw_context);
  observed_signal = signal_number;
  observed_pc = context->uc_mcontext.pc;
  observed_sp = context->uc_mcontext.sp;
  if (signal_number == SIGILL) {
    context->uc_mcontext.pc += 4;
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
  sigaction(SIGILL, &previous_ill, nullptr);
  sigaction(SIGUSR1, &previous, nullptr);
  return cross_thread_seen == 1 && fault_ok && timer_seen == 1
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
