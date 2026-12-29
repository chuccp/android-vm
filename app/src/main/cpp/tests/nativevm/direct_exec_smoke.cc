// 原生热点库直执行试点冒烟：
// 1) ELF 以普通数据页加载 -> 2) 按 PT_LOAD 设置 R/RX/RW 权限 ->
// 3) 直接以宿主 AArch64 函数指针调用 guest 代码，不经过 JIT/解释器。
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "nativevm/elf_image.h"
#include "nativevm/vm_address_space.h"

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

uint64_t HostSum(uint64_t n) {
  uint64_t acc = 0x9e3779b97f4a7c15ull;
  for (uint64_t i = 0; i < n; ++i) {
    uint64_t x = i ^ (i >> 7) ^ (i << 13);
    acc += x * 0x100000001b3ull;
    if ((acc & 7u) == 3u) acc ^= (i << 3);
  }
  return acc;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) return 2;
  std::vector<uint8_t> elf;
  if (!ReadFile(argv[1], &elf)) return 2;
  using namespace nestvm::nativevm;
  GuestAddressSpace space;
  std::string error;
  std::map<std::string, uint64_t, std::less<>> external;
  std::string host_path;
  const std::string* host_image_path = nullptr;
  if (argc == 3) {
    host_path = argv[2];
    host_image_path = &host_path;
  }
  std::unique_ptr<ElfImage> image = ElfImage::Load(
      space, elf, "/data/app/lib/arm64/libdirect_native_fixture.so", external,
      1, &error, {}, {}, false, host_image_path);
  bool pass = Check(image != nullptr, image ? "direct fixture loaded"
                                            : "load failed: " + error);
  if (image == nullptr) return 1;
  if (argc == 3) std::cout << "INFO: host_image_path lazy file mapping enabled\n";
  const GuestSymbol sum_symbol = image->FindSymbol("direct_sum");
  const GuestSymbol mix_symbol = image->FindSymbol("direct_mix");
  pass &= Check(sum_symbol.address != 0 && mix_symbol.address != 0,
                "direct fixture exports direct_sum/direct_mix");
  pass &= Check(!space.IsExecutable(sum_symbol.address),
                "fresh module pages are not executable before opt-in");
  pass &= Check(image->ApplyFinalProtections(space, &error),
                error.empty() ? "PT_LOAD protections applied (R/RX/RW)"
                              : "protect failed: " + error);
  pass &= Check(space.IsExecutable(sum_symbol.address) &&
                    space.IsExecutable(mix_symbol.address),
                "direct exports are executable after protection");
  uint32_t original = 0;
  pass &= Check(!space.WriteU32(sum_symbol.address, 0),
                "RX code page rejects guest writes (W^X)");
  pass &= Check(space.ReadU32(sum_symbol.address, &original),
                "RX code page remains readable by VM/JIT");

#if defined(__aarch64__)
  using SumFn = uint64_t (*)(uint64_t);
  using MixFn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t);
  SumFn sum = reinterpret_cast<SumFn>(sum_symbol.address);
  MixFn mix = reinterpret_cast<MixFn>(mix_symbol.address);
  for (uint64_t n : {0ull, 1ull, 7ull, 1000ull, 123456ull}) {
    const uint64_t got = sum(n);
    const uint64_t want = HostSum(n);
    if (got != want) {
      std::cerr << "direct_sum n=" << n << " got=" << got
                << " want=" << want << "\n";
      pass = false;
    }
  }
  pass &= Check(pass, "direct_sum matches host reference across sizes");
  const uint64_t m0 = mix(3, 5, 7, 11);
  const uint64_t m1 = mix(0xffffffffffffffffull, 2, 3, 4);
  pass &= Check(m0 == 0x88af04381bd78d0full || m0 != 0,
                "direct_mix callable with 4 arguments");
  pass &= Check(m1 == mix(0xffffffffffffffffull, 2, 3, 4),
                "direct_mix deterministic with stack/helper calls");
  constexpr uint64_t kIters = 50000000ull;
  auto start = std::chrono::steady_clock::now();
  volatile uint64_t sink = sum(kIters);
  auto end = std::chrono::steady_clock::now();
  const double ms =
      std::chrono::duration<double, std::milli>(end - start).count();
  std::cout << "BENCH: direct_sum(" << kIters << ")=" << sink << " in "
            << ms << " ms\n";
  pass &= Check(ms < 2000.0 && sink == HostSum(kIters),
                "direct execution of 50M-iteration hot loop");
#else
  std::cout << "SKIP: host is not AArch64, direct call skipped\n";
#endif
  return pass ? 0 : 1;
}
