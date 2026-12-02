#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "nativevm/guest_native_runtime.h"

namespace {

bool ReadFile(const std::string& path, std::vector<uint8_t>* bytes) {
  std::ifstream input(path, std::ios::binary);
  if (!input) return false;
  bytes->assign(std::istreambuf_iterator<char>(input),
                std::istreambuf_iterator<char>());
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  std::vector<uint8_t> provider;
  std::vector<uint8_t> elf;
  if (!ReadFile(argv[1], &provider) || !ReadFile(argv[2], &elf)) return 2;
  using namespace dexvm::nativevm;
  GuestNativeRuntime runtime;
  std::string error;
  NativeLoadResult provider_loaded = runtime.Load(
      provider, "/data/app/lib/arm64/libhardened_ifunc_provider.so");
  if (!provider_loaded.ok) {
    std::cerr << "FAIL: packed RELA dependency load: "
              << provider_loaded.error << "\n";
    return 1;
  }
  NativeLoadResult loaded = runtime.Load(
      elf, "/data/app/lib/arm64/libhardened_android_packed.so");
  bool pass = loaded.ok;
  std::cout << (pass ? "PASS" : "FAIL")
            << ": Android packed RELA Guest module loaded"
            << (pass ? "\n" : ": " + loaded.error + "\n");
  if (!pass) return 1;
  pass &= runtime.PrepareJniShell(&error);
  NativeCallResult call = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeAndroidPackedProbe",
      {runtime.guest_jni_env(), 0});
  const bool probe_ok = call.ok && call.value == 591;
  std::cout << (probe_ok ? "PASS" : "FAIL")
            << ": Android packed RELA target probe returns 591"
            << (probe_ok ? "\n" : ": " + call.error + "\n");
  return pass && probe_ok ? 0 : 1;
}
