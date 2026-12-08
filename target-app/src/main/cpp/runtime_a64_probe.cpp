#include <jni.h>

#include <android/bitmap.h>

#include <pthread.h>
#include <signal.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

#if defined(__aarch64__)
#include <arm_neon.h>
#define A64_CRYPTO_TARGET __attribute__((target("aes,sha2,sha3")))
#else
#define A64_CRYPTO_TARGET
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

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_target_RuntimeA64ProbeNative_nativeJniGraphicsProbe(
    JNIEnv* env, jclass, jobject bitmap) {
  AndroidBitmapInfo info{};
  if (AndroidBitmap_getInfo(env, bitmap, &info) !=
          ANDROID_BITMAP_RESULT_SUCCESS ||
      info.width != 2 || info.height != 2 || info.stride != 8 ||
      info.format != ANDROID_BITMAP_FORMAT_RGBA_8888) {
    return -1;
  }
  void* pixels = nullptr;
  if (AndroidBitmap_lockPixels(env, bitmap, &pixels) !=
          ANDROID_BITMAP_RESULT_SUCCESS ||
      pixels == nullptr) {
    return -2;
  }
  auto* colors = static_cast<uint32_t*>(pixels);
  colors[0] = 0xFF102030u;
  colors[1] = 0xFF405060u;
  colors[2] = 0xFF708090u;
  colors[3] = 0xFFA0B0C0u;
  if (AndroidBitmap_unlockPixels(env, bitmap) !=
      ANDROID_BITMAP_RESULT_SUCCESS) {
    return -3;
  }
  return 717;
}

extern "C" JNIEXPORT jint JNICALL A64_CRYPTO_TARGET
Java_com_coke_target_RuntimeA64ProbeNative_nativeCryptoProbe(
    JNIEnv*, jclass) {
#if defined(__aarch64__)
  const uint8_t state_bytes[16] = {
      0x03, 0x14, 0x25, 0x36, 0x47, 0x58, 0x69, 0x7A,
      0x8B, 0x9C, 0xAD, 0xBE, 0xCF, 0xE0, 0xF1, 0x02,
  };
  const uint8_t key_bytes[16] = {
      0x07, 0x24, 0x41, 0x5E, 0x7B, 0x98, 0xB5, 0xD2,
      0xEF, 0x0C, 0x29, 0x46, 0x63, 0x80, 0x9D, 0xBA,
  };
  const uint8_t aes_expected[16] = {
      0xF2, 0xBA, 0x5F, 0x6C, 0xEB, 0x60, 0x50, 0x45,
      0x43, 0xD0, 0x43, 0xC2, 0x91, 0x04, 0x86, 0x41,
  };
  uint8_t aes_result[16] = {};
  vst1q_u8(aes_result,
           vaeseq_u8(vld1q_u8(state_bytes), vld1q_u8(key_bytes)));
  if (std::memcmp(aes_result, aes_expected, sizeof(aes_result)) != 0) {
    return -1;
  }

  uint8_t polynomial_left[16] = {};
  uint8_t polynomial_right[16] = {};
  for (size_t index = 0; index < 16; ++index) {
    polynomial_left[index] = static_cast<uint8_t>(index * 7 + 3);
    polynomial_right[index] = static_cast<uint8_t>(index * 11 + 5);
  }
  const uint8_t pmull_expected[8] = {
      0x0F, 0x00, 0xA0, 0x00, 0xAB, 0x01, 0x50, 0x03};
  uint16_t pmull_result[8] = {};
  vst1q_u16(pmull_result,
            vmull_p8(vld1_u8(polynomial_left), vld1_u8(polynomial_right)));
  if (std::memcmp(pmull_result, pmull_expected, sizeof(pmull_expected)) != 0) {
    return -2;
  }

  const uint32_t state_words[4] = {
      0x11223344, 0x55667788, 0x99AABBCC, 0xDDEEFF00};
  const uint32_t left_words[4] = {
      0x89ABCDEF, 0x01234567, 0xFEDCBA98, 0x76543210};
  const uint32_t right_words[4] = {
      0x0F1E2D3C, 0x4B5A6978, 0x8796A5B4, 0xC3D2E1F0};
  const uint32_t sha_expected[4] = {
      0x15AED470, 0x9FD2161F, 0x8F795340, 0xFAE28D9D};
  uint32_t sha_result[4] = {};
  vst1q_u32(sha_result,
            vsha256hq_u32(vld1q_u32(state_words), vld1q_u32(left_words),
                          vld1q_u32(right_words)));
  if (std::memcmp(sha_result, sha_expected, sizeof(sha_result)) != 0) {
    return -3;
  }

  const uint64_t sha512_destination[2] = {
      0x1122334455667788ULL, 0x99AABBCCDDEEFF00ULL};
  const uint64_t sha512_left[2] = {
      0x0F1E2D3C4B5A6978ULL, 0x8796A5B4C3D2E1F0ULL};
  const uint64_t sha512_right[2] = {
      0x0123456789ABCDEFULL, 0xFEDCBA9876543210ULL};
  const uint8_t sha512_expected[16] = {
      0xBE, 0x91, 0xC0, 0x52, 0xAF, 0x7F, 0x7D, 0xA6,
      0x88, 0x8B, 0x7A, 0x6E, 0xE6, 0xD7, 0xC5, 0x31,
  };
  uint8_t sha512_result[16] = {};
  vst1q_u8(sha512_result,
           vreinterpretq_u8_u64(
               vsha512hq_u64(vld1q_u64(sha512_destination),
                             vld1q_u64(sha512_left),
                             vld1q_u64(sha512_right))));
  if (std::memcmp(sha512_result, sha512_expected, sizeof(sha512_result)) != 0) {
    return -4;
  }

  uint8_t sha3_left[16] = {};
  uint8_t sha3_right[16] = {};
  uint8_t sha3_addend[16] = {};
  for (size_t index = 0; index < 16; ++index) {
    sha3_left[index] = static_cast<uint8_t>(index * 7 + 3);
    sha3_right[index] = static_cast<uint8_t>(index * 11 + 5);
    sha3_addend[index] = static_cast<uint8_t>(index * 13 + 9);
  }
  const uint8_t eor3_expected[16] = {
      0x0F, 0x0C, 0x29, 0x0E, 0x13, 0x50, 0x3D, 0x02,
      0x17, 0x54, 0xB1, 0xB6, 0x7B, 0x78, 0x45, 0x0A,
  };
  uint8_t eor3_result[16] = {};
  vst1q_u8(eor3_result,
           veor3q_u8(vld1q_u8(sha3_left), vld1q_u8(sha3_right),
                     vld1q_u8(sha3_addend)));
  if (std::memcmp(eor3_result, eor3_expected, sizeof(eor3_result)) != 0) {
    return -5;
  }
  return 716;
#else
  return -1;
#endif
}
