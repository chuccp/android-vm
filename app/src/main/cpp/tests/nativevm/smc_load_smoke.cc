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
  if (argc != 2) return 2;
  std::vector<uint8_t> elf;
  if (!ReadFile(argv[1], &elf)) return 2;
  using namespace dexvm::nativevm;
  GuestNativeRuntime runtime;
  std::string error;
  NativeLoadResult loaded =
      runtime.Load(elf, "/data/app/lib/arm64/libhardened_smc.so");
  bool pass = Check(loaded.ok, loaded.ok ? "SMC Guest module loaded"
                                         : loaded.error);
  if (!loaded.ok) return 1;
  pass &= Check(runtime.PrepareJniShell(&error),
                error.empty() ? "SMC JNI shell ready" : error);
  const uint64_t epoch_before = runtime.address_space().CodeEpoch();
  NativeCallResult result = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeSmcProbe",
      {runtime.guest_jni_env(), 0});
  if (!result.ok || result.value != 593) {
    std::cerr << "smc probe: ok=" << result.ok << " value=" << result.value
              << " error=" << result.error << "\n";
  }
  pass &= Check(result.ok && result.value == 593,
                "Guest code overwrite is observed after cache invalidation");
  pass &= Check(runtime.address_space().CodeEpoch() > epoch_before,
                "Guest module write advances the address-space code epoch");
  uint64_t clear_cache_token = 0;
  pass &= Check(runtime.FindExternalSymbol("__clear_cache", &clear_cache_token),
                "__clear_cache is exposed to Guest native code");
  const uint64_t clear_epoch = runtime.address_space().CodeEpoch();
  NativeCallResult clear =
      runtime.CallAddress(clear_cache_token, {result.first_pc, result.first_pc + 4});
  pass &= Check(clear.ok && clear.value == 0 &&
                    runtime.address_space().CodeEpoch() > clear_epoch,
                "__clear_cache advances the code epoch");
  return pass ? 0 : 1;
}
