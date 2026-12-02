#include <jni.h>

#include <pthread.h>

namespace {

thread_local int guest_tls_value = 592;
#if defined(__aarch64__)
thread_local int guest_dynamic_tls_value
    __attribute__((tls_model("global-dynamic"))) = 593;
#endif

void* TlsWorker(void*) {
  guest_tls_value = 700;
#if defined(__aarch64__)
  guest_dynamic_tls_value = 701;
  return reinterpret_cast<void*>(1401);
#else
  return reinterpret_cast<void*>(guest_tls_value);
#endif
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeTlsProbe(
    JNIEnv*, jclass) {
  if (guest_tls_value != 592) return -1;
#if defined(__aarch64__)
  if (guest_dynamic_tls_value != 593) return -1;
#endif
  pthread_t worker;
  if (pthread_create(&worker, nullptr, &TlsWorker, nullptr) != 0) return -2;
  void* worker_value = nullptr;
  const int join_status = pthread_join(worker, &worker_value);
  if (join_status != 0) return -100 - join_status;
#if defined(__aarch64__)
  if (reinterpret_cast<intptr_t>(worker_value) != 1401) return -4;
  return guest_tls_value == 592 && guest_dynamic_tls_value == 593 ? 592 : -5;
#else
  if (reinterpret_cast<intptr_t>(worker_value) != 700) return -4;
  return guest_tls_value == 592 ? 592 : -5;
#endif
}
