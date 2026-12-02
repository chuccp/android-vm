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
      runtime.Load(elf, "/data/app/lib/arm64/libhardened_signal.so");
  bool pass = Check(loaded.ok, loaded.ok ? "Guest signal module loaded"
                                         : loaded.error);
  if (!loaded.ok) return 1;
  pass &= Check(runtime.PrepareJniShell(&error),
                error.empty() ? "signal JNI shell ready" : error);
  NativeCallResult result = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeSignalProbe",
      {runtime.guest_jni_env(), 0});
  if (!result.ok || result.value != 595) {
    std::cerr << "signal probe: ok=" << result.ok << " value=" << result.value
              << " error=" << result.error << "\n";
  }
  pass &= Check(result.ok && result.value == 595,
                "target sigaction/raise/ucontext probe returns 595");
  return pass ? 0 : 1;
}
