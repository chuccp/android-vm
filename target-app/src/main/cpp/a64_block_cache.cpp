#include <jni.h>

extern "C" int BlockCacheArithmeticProbe();
extern "C" int BlockCacheControlFlowProbe();
extern "C" int BlockCacheBitBranchProbe();
extern "C" int BlockCacheCallProbe();

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeBlockCacheProbe(
    JNIEnv*, jclass) {
  return BlockCacheArithmeticProbe();
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeControlFlowProbe(
    JNIEnv*, jclass) {
  return BlockCacheControlFlowProbe();
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeBitBranchProbe(
    JNIEnv*, jclass) {
  return BlockCacheBitBranchProbe();
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeCallProbe(
    JNIEnv*, jclass) {
  return BlockCacheCallProbe();
}
