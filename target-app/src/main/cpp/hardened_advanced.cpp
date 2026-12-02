#include <jni.h>

#include <dlfcn.h>
#include <link.h>

#include <cstdint>

extern "C" int AdvancedIfuncImplementation() {
  return 700;
}

extern "C" void* AdvancedIfuncResolver() {
  return reinterpret_cast<void*>(&AdvancedIfuncImplementation);
}

extern "C" int AdvancedIfunc()
    __attribute__((ifunc("AdvancedIfuncResolver")));

extern "C" int advanced_global = 590;
extern "C" int* advanced_global_pointer = &advanced_global;
extern "C" int (*advanced_ifunc_pointer)() = AdvancedIfunc;

extern "C" int ExternalIfunc();
extern "C" int (*advanced_external_ifunc_pointer)() = ExternalIfunc;

namespace {

int CountProgramHeaders(dl_phdr_info* info, size_t, void* data) {
  auto* count = static_cast<int*>(data);
  if (info != nullptr && info->dlpi_phdr != nullptr && info->dlpi_phnum != 0) {
    ++*count;
  }
  return 0;
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeAdvancedProbe(
    JNIEnv*, jclass) {
  if (advanced_global_pointer == nullptr ||
      *advanced_global_pointer != 590) {
    return -1;
  }
  if (advanced_ifunc_pointer == nullptr ||
      advanced_ifunc_pointer() != 700) {
    return -2;
  }
  if (advanced_external_ifunc_pointer == nullptr ||
      advanced_external_ifunc_pointer() != 700) {
    return -4;
  }

  Dl_info info{};
  if (dladdr(reinterpret_cast<void*>(&AdvancedIfunc), &info) == 0 ||
      info.dli_fname == nullptr) {
    return -3;
  }
  int module_count = 0;
  if (dl_iterate_phdr(&CountProgramHeaders, &module_count) != module_count ||
      module_count < 2) {
    return -5;
  }
  return 590;
}
