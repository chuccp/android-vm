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

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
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
  bool pass = Check(provider_loaded.ok,
                    provider_loaded.ok
                        ? "IFUNC provider Guest module loaded"
                        : provider_loaded.error);
  if (!provider_loaded.ok) return 1;
  NativeLoadResult loaded = runtime.Load(
      elf, "/data/app/lib/arm64/libhardened_advanced.so");
  pass &= Check(loaded.ok, loaded.ok ? "advanced Guest module loaded"
                                     : loaded.error);
  if (!loaded.ok) return 1;
  pass &= Check(!runtime.image()->ifunc_relocations().empty(),
                "ELF IFUNC relocations retained for Guest resolver execution");
  pass &= Check(runtime.PrepareJniShell(&error),
                error.empty() ? "advanced JNI shell ready" : error);
  NativeCallResult call = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeAdvancedProbe",
      {runtime.guest_jni_env(), 0});
  if (!call.ok || call.value != 590) {
    std::cerr << "advanced probe: ok=" << call.ok << " value=" << call.value
              << " error=" << call.error << "\n";
  }
  pass &= Check(call.ok && call.value == 590,
                "packed RELR and IFUNC target probe returns 590");
  return pass ? 0 : 1;
}
