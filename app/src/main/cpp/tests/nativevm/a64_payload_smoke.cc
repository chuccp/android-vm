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
  if (argc != 2) {
    std::cerr << "usage: a64_payload_smoke <libhardened_payload.so>\n";
    return 2;
  }
  std::vector<uint8_t> elf;
  if (!ReadFile(argv[1], &elf)) {
    std::cerr << "FAIL: cannot read " << argv[1] << "\n";
    return 2;
  }

  dexvm::nativevm::GuestNativeRuntime runtime;
  dexvm::nativevm::NativeLoadResult loaded =
      runtime.Load(elf, "/data/app/lib/arm64/libhardened_payload.so");
  bool pass = true;
  pass &= Check(loaded.ok, loaded.ok ? "payload loaded by guest ELF loader" : loaded.error);
  if (!loaded.ok) return 1;

  const dexvm::nativevm::ElfImage* image = runtime.image();
  pass &= Check(image != nullptr, "guest image present");
  pass &= Check(!runtime.has_executable_guest_range(),
                "guest image has no executable mapping");
  pass &= Check(loaded.initializer_steps > 0, "guest init_array executed");
  pass &= Check(image->external_symbol_count() == 3,
                "three libc stubs resolved as guest thunk tokens");

  dexvm::nativevm::NativeCallResult alive = runtime.CallExport("hp_alive_7f", {});
  pass &= Check(alive.ok && alive.value == 1, "hp_alive_7f() == 1");

  dexvm::nativevm::NativeCallResult mixed =
      runtime.CallExport("hp_mix_7f", {11});
  if (!mixed.ok || mixed.value != 204) {
    std::cerr << "hp_mix_7f(11): ok=" << mixed.ok << " got=" << mixed.value
              << " expected=204 error=" << mixed.error << "\n";
  }
  pass &= Check(mixed.ok && mixed.value == 204, "hp_mix_7f(11) == 204");

  pass &= Check(mixed.first_pc != 0 && mixed.last_pc != 0,
                "guest CPU reports first/last PC");
  std::cout << "guest init steps=" << loaded.initializer_steps
            << " mix steps=" << mixed.steps
            << " first_pc=0x" << std::hex << mixed.first_pc
            << " last_pc=0x" << mixed.last_pc << std::dec << "\n";
  return pass ? 0 : 1;
}
