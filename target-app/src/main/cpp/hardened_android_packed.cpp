#include <jni.h>

extern "C" int packed_global = 591;
extern "C" int* packed_global_pointer = &packed_global;

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeAndroidPackedProbe(
    JNIEnv*, jclass) {
  return packed_global_pointer != nullptr && *packed_global_pointer == 591
             ? 591
             : -1;
}
