#include <jni.h>

#include <new>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeCxxSharedProbe(
    JNIEnv*, jclass) {
  volatile int count = 3;
  int* values = new int[count];
  values[0] = 7;
  values[1] = 0;
  values[2] = 7;
  const int result = values[0] + values[2];
  delete[] values;
  try {
    if (result != 14) throw std::runtime_error("allocator");
    return 707;
  } catch (const std::runtime_error&) {
    return -1;
  }
}
