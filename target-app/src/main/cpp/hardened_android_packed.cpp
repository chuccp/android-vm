#include <jni.h>

extern "C" int packed_global = 591;
extern "C" int* packed_global_pointer = &packed_global;

extern "C" void NoteGuestModuleFinalizer();
extern "C" int __cxa_atexit(void (*)(void*), void*, void*);
extern "C" void* __dso_handle;

namespace {

void GuestStaticFinalizer(void*) {
  NoteGuestModuleFinalizer();
}

}  // namespace

__attribute__((constructor)) void RegisterGuestStaticFinalizer() {
  __cxa_atexit(GuestStaticFinalizer, nullptr, &__dso_handle);
}

__attribute__((destructor)) void NotifyGuestModuleFinalizer() {
  NoteGuestModuleFinalizer();
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeAndroidPackedProbe(
    JNIEnv*, jclass) {
  return packed_global_pointer != nullptr && *packed_global_pointer == 591
             ? 591
             : -1;
}
