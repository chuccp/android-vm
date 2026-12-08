#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "nativevm/elf_image.h"
#include "nativevm/guest_address_space.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) std::cerr << "FAIL: " << message << "\n";
  return condition;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2 || argc > 3) {
    std::cerr << "usage: sectionless_elf_smoke <module.so> [symbol]\n";
    return 2;
  }
  std::ifstream input(argv[1], std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
  if (bytes.empty()) {
    std::cerr << "FAIL: cannot read module\n";
    return 2;
  }

  using namespace dexvm::nativevm;
  std::vector<std::string> dependencies;
  std::string error;
  bool pass = Check(ElfImage::ReadDependencies(bytes, &dependencies, &error),
                    error.empty() ? "sectionless dependencies parsed" : error);
  pass &= Check(std::find(dependencies.begin(), dependencies.end(), "libc.so") !=
                    dependencies.end(),
                "sectionless DT_NEEDED includes libc.so");

  GuestAddressSpace address_space;
  std::unique_ptr<ElfImage> image =
      ElfImage::Load(address_space, bytes, "libhardened_sectionless.so", {}, 1,
                     &error, {}, {}, true);
  pass &= Check(image != nullptr,
                image != nullptr ? "sectionless image loaded" : error);
  if (argc == 3) {
    pass &= Check(image != nullptr && image->has_symbol(argv[2]),
                  "sectionless expected dynamic symbol parsed");
  }
  if (!pass) return 1;
  std::cout << "SECTIONLESS ELF PASS\n";
  return 0;
}
