#include <jni.h>
#include <signal.h>
#include <ucontext.h>

#include <cstdint>

#if defined(__aarch64__)

namespace {

volatile sig_atomic_t signal_count = 0;
volatile sig_atomic_t observed_signal = 0;
volatile uintptr_t observed_pc = 0;
volatile uintptr_t observed_sp = 0;

void GuestSignalHandler(int signal_number, siginfo_t*, void* raw_context) {
  auto* context = static_cast<ucontext_t*>(raw_context);
  observed_signal = signal_number;
  observed_pc = context->uc_mcontext.pc;
  observed_sp = context->uc_mcontext.sp;
  signal_count = signal_count + 1;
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
  signal_count = 0;
  observed_signal = 0;
  observed_pc = 0;
  observed_sp = 0;
  if (raise(SIGUSR1) != 0) return -2;
  sigaction(SIGUSR1, &previous, nullptr);
  return signal_count == 1 && observed_signal == SIGUSR1 &&
                 observed_pc != 0 && observed_sp != 0
             ? 595
             : -3;
}

#else

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeSignalProbe(
    JNIEnv*, jclass) {
  return 595;
}

#endif
