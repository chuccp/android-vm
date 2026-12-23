#include <jni.h>

#include <dirent.h>
#include <dlfcn.h>
#include <link.h>

#include <array>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <unistd.h>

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
extern "C" int* advanced_unload_target = nullptr;

namespace {

int CountProgramHeaders(dl_phdr_info* info, size_t, void* data) {
  auto* count = static_cast<int*>(data);
  if (info != nullptr && info->dlpi_phdr != nullptr && info->dlpi_phnum != 0) {
    ++*count;
  }
  return 0;
}

}  // namespace

extern "C" void AdvancedSetUnloadTarget(int* target) {
  advanced_unload_target = target;
}

extern "C" int AdvancedDirectoryProbe(const char* path) {
  DIR* directory = opendir(path);
  if (directory == nullptr) return -1;
  bool dot = false;
  bool dot_dot = false;
  int entries = 0;
  while (dirent* entry = readdir(directory)) {
    if (std::strcmp(entry->d_name, ".") == 0) dot = true;
    if (std::strcmp(entry->d_name, "..") == 0) dot_dot = true;
    if (++entries > 4096) break;
  }
  const int closed = closedir(directory);
  return dot && dot_dot && closed == 0 ? 602 : -2;
}

extern "C" JNIEXPORT void JNICALL JNI_OnUnload(JavaVM*, void*) {
  if (advanced_unload_target != nullptr) {
    *advanced_unload_target = 1;
  }
}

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
  FILE* regression =
      std::fopen("/tmp/nestvm-fread-regression.bin", "w+");
  if (regression == nullptr) return -6;
  const char expected[] = "guest-fread-regression";
  const bool wrote =
      std::fwrite(expected, 1, sizeof(expected), regression) ==
      sizeof(expected);
  std::fclose(regression);
  if (!wrote) return -7;
  regression = std::fopen("/tmp/nestvm-fread-regression.bin", "r");
  if (regression == nullptr) return -8;
  std::array<char, sizeof(expected)> actual{};
  const size_t read =
      std::fread(actual.data(), 1, actual.size(), regression);
  std::fclose(regression);
  ::unlink("/tmp/nestvm-fread-regression.bin");
  if (read != actual.size() ||
      std::memcmp(actual.data(), expected, sizeof(expected)) != 0) {
    return -9;
  }
  return 590;
}
