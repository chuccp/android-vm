#include <jni.h>

#include <cstdint>
#include <cstring>

#if defined(__aarch64__)

extern "C" __attribute__((naked, noinline)) int SmcTarget() {
  __asm__ volatile(
      "mov w0, #593\n"
      "ret\n");
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeSmcProbe(
    JNIEnv*, jclass) {
  using SmcFunction = int (*)();
  auto function = reinterpret_cast<SmcFunction>(
      reinterpret_cast<uintptr_t>(&SmcTarget));
  const uint32_t original[] = {
      0x52804A20u,  // mov w0, #593
      0xD65F03C0u,  // ret
  };
  std::memcpy(reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(&SmcTarget)),
              original, sizeof(original));
  __builtin___clear_cache(
      reinterpret_cast<char*>(reinterpret_cast<uintptr_t>(&SmcTarget)),
      reinterpret_cast<char*>(reinterpret_cast<uintptr_t>(&SmcTarget)) +
          sizeof(original));
  if (function() != 593) return -1;

  const uint32_t replacement[] = {
      0x52804A40u,  // mov w0, #594
      0xD65F03C0u,  // ret
  };
  std::memcpy(reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(&SmcTarget)),
              replacement, sizeof(replacement));
  if (std::memcmp(reinterpret_cast<const void*>(
                      reinterpret_cast<uintptr_t>(&SmcTarget)),
                  replacement, sizeof(replacement)) != 0) {
    return -3;
  }
  __builtin___clear_cache(
      reinterpret_cast<char*>(reinterpret_cast<uintptr_t>(&SmcTarget)),
      reinterpret_cast<char*>(reinterpret_cast<uintptr_t>(&SmcTarget)) +
          sizeof(replacement));
  return function() == 594 ? 593 : -2;
}

#else

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeSmcProbe(
    JNIEnv*, jclass) {
  return 593;
}

#endif
