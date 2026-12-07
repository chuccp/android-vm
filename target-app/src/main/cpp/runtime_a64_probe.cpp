#include <jni.h>

#include <pthread.h>
#include <signal.h>

#include <atomic>
#include <cmath>
#include <cstdint>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace {

std::atomic<int> g_atomic_value{0};
thread_local volatile uint32_t g_tls_marker = 714;
volatile sig_atomic_t g_fault_count = 0;
volatile uintptr_t g_fault_address = 0;
constexpr jint kJniVersion18 = 0x00010008;
constexpr jint kJniOk = 0;
constexpr jint kJniDetached = -2;

struct AttachProbe {
  JavaVM* vm = nullptr;
  int result = -1;
};

void SegvHandler(int, siginfo_t* info, void* raw_context) {
  g_fault_count = static_cast<sig_atomic_t>(g_fault_count + 1);
  g_fault_address =
      info == nullptr ? 0 : reinterpret_cast<uintptr_t>(info->si_addr);
#if defined(__aarch64__)
  auto* guest_pc = reinterpret_cast<uint64_t*>(
      static_cast<uint8_t*>(raw_context) + 440);
  *guest_pc += 4;
#else
  (void)raw_context;
#endif
}

void* AttachWorker(void* data) {
  auto* probe = static_cast<AttachProbe*>(data);
  JNIEnv* env = nullptr;
  if (probe->vm->AttachCurrentThread(&env, nullptr) != kJniOk ||
      env == nullptr) {
    probe->result = -1;
    return nullptr;
  }
  JNIEnv* observed = nullptr;
  if (probe->vm->GetEnv(reinterpret_cast<void**>(&observed),
                        kJniVersion18) != kJniOk ||
      observed != env) {
    probe->result = -2;
    return nullptr;
  }
  if (probe->vm->DetachCurrentThread() != kJniOk) {
    probe->result = -3;
    return nullptr;
  }
  void* detached = nullptr;
  if (probe->vm->GetEnv(&detached, kJniVersion18) != kJniDetached ||
      detached != nullptr) {
    probe->result = -4;
    return nullptr;
  }
  probe->result = 704;
  return nullptr;
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeFpProbe(
    JNIEnv*, jclass) {
  volatile double left = 1.5;
  volatile double right = -2.25;
  volatile double product = left * right;
  volatile double rounded = std::round(product);
  volatile float narrow = static_cast<float>(right);
  if (product != -3.375 || rounded != -3.0 || narrow != -2.25f) return -1;
  return 701;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeAtomicProbe(
    JNIEnv*, jclass) {
  g_atomic_value.store(5, std::memory_order_release);
  const int previous = g_atomic_value.fetch_add(3, std::memory_order_acq_rel);
  int expected = 8;
  const bool exchanged =
      g_atomic_value.compare_exchange_strong(expected, 21);
  const int final_value = g_atomic_value.load(std::memory_order_acquire);
  return previous == 5 && exchanged && final_value == 21 ? 702 : -1;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeSimdProbe(
    JNIEnv*, jclass) {
#if defined(__aarch64__)
  const uint32x4_t left = vdupq_n_u32(3);
  const uint32x4_t right = {1, 2, 3, 4};
  const uint32x4_t sum = vaddq_u32(left, right);
  const uint32x4_t product = vmulq_n_u32(sum, 2);
  const uint32_t lanes[4] = {
      vgetq_lane_u32(product, 0),
      vgetq_lane_u32(product, 1),
      vgetq_lane_u32(product, 2),
      vgetq_lane_u32(product, 3),
  };
  return lanes[0] == 8 && lanes[1] == 10 &&
                 lanes[2] == 12 && lanes[3] == 14
             ? 703
             : -1;
#else
  const uint32_t lanes[4] = {8, 10, 12, 14};
  return lanes[0] == 8 && lanes[3] == 14 ? 703 : -1;
#endif
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeJniAttachProbe(
    JNIEnv* env, jclass) {
  AttachProbe probe;
  if (env->GetJavaVM(&probe.vm) != kJniOk || probe.vm == nullptr) return -1;
  pthread_t worker;
  if (pthread_create(&worker, nullptr, &AttachWorker, &probe) != 0) return -2;
  if (pthread_join(worker, nullptr) != 0) return -3;
  return probe.result;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeCheckJniProbe(
    JNIEnv* env, jclass) {
  jobject invalid = reinterpret_cast<jobject>(uintptr_t{1});
  env->GetObjectClass(invalid);
  if (!env->ExceptionCheck()) return -1;
  env->ExceptionClear();
  return 705;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeSystemProbe(
    JNIEnv*, jclass) {
  return g_tls_marker == 714 ? 714 : -1;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeFaultProbe(
    JNIEnv*, jclass) {
  struct sigaction action {};
  struct sigaction previous {};
  action.sa_sigaction = &SegvHandler;
  action.sa_flags = SA_SIGINFO;
  sigemptyset(&action.sa_mask);
  if (sigaction(SIGSEGV, &action, &previous) != 0) return -1;
  g_fault_count = 0;
  g_fault_address = 0;
#if defined(__aarch64__)
  asm volatile("movi v31.16b, #0x5a" ::: "v31", "memory");
#endif
  volatile int* invalid =
      reinterpret_cast<volatile int*>(uintptr_t{0x12345000});
  (void)*invalid;
  sigaction(SIGSEGV, &previous, nullptr);
#if defined(__aarch64__)
  uint32_t preserved_lane = 0;
  asm volatile("umov %w0, v31.b[0]" : "=r"(preserved_lane));
  if (preserved_lane != 0x5a) return -4;
#endif
  if (g_fault_count != 1) return -1000 - g_fault_count;
  if (g_fault_address != 0x12345000) return -3;
  return 715;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeMemoryProbe(
    JNIEnv*, jclass) {
  volatile uint64_t values[4] = {9, 11, 20, 0};
  values[3] = values[0] + values[1] + values[2];
  return values[3] == 40 ? 709 : -1;
}
