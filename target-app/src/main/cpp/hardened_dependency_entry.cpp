#include <jni.h>

extern "C" int HardenedDependencyValue();

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeNeededProbe(
    JNIEnv*, jclass) {
  return HardenedDependencyValue();
}
