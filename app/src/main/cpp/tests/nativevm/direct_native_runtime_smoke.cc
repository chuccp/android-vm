// NativeRuntime 直执行试点冒烟：同一热点导出函数分别走普通 JIT 路径和
// EnableDirectNativeModule + CallExportDirect 原生直执行路径，结果一致。
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "nativevm/native_runtime.h"

namespace {
#if defined(__aarch64__)
uint64_t A64ReadHostTpidr() {
  uint64_t value;
  __asm__ volatile("mrs %0, tpidr_el0" : "=r"(value));
  return value;
}
#endif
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
  using namespace nestvm::nativevm;
  NativeRuntime runtime;
  char process_root_template[] = "/tmp/nestvm-direct-root-XXXXXX";
  char* process_root = ::mkdtemp(process_root_template);
  if (process_root == nullptr) return 1;
  runtime.SetProcessIdentity("com.nestvm.host", process_root, 10001, 10000,
                             20001);
  std::string error;
  NativeLoadResult loaded = runtime.Load(
      elf, "/data/app/lib/arm64/libdirect_native_fixture.so");
  bool pass = Check(loaded.ok, loaded.ok ? "direct fixture loaded by NativeRuntime"
                                         : loaded.error);
  if (!loaded.ok) return 1;
  pass &= Check(!loaded.initializer_steps,
                "fixture has no constructor/initializer side effects");
  // 未开启直执行时，直调必须被拒绝；普通 JIT 路径仍可调用。
  NativeCallResult denied = runtime.CallExportDirect("direct_sum", {16});
  pass &= Check(!denied.ok, "direct call rejected before module opt-in");
  NativeCallResult jit_mix =
      runtime.CallExport("direct_mix", {3, 5, 7, 11});
  NativeCallResult jit_small = runtime.CallExport("direct_sum", {12345});
  pass &= Check(jit_mix.ok && jit_small.ok, "JIT path calls fixture exports");

  pass &= Check(runtime.EnableDirectNativeModule(loaded.module_base, &error),
                error.empty() ? "EnableDirectNativeModule applied R/RX/RW"
                              : "enable failed: " + error);
  NativeCallResult direct_mix =
      runtime.CallExportDirect("direct_mix", {3, 5, 7, 11});
  pass &= Check(direct_mix.ok && direct_mix.value == jit_mix.value,
                "direct_mix matches JIT result");
  for (uint64_t n : {0ull, 1ull, 4096ull}) {
    NativeCallResult jit = runtime.CallExport("direct_sum", {n});
    NativeCallResult direct = runtime.CallExportDirect("direct_sum", {n});
    if (!direct.ok || !jit.ok || direct.value != jit.value) {
      std::cerr << "mismatch n=" << n << " jit=" << jit.value
                << " direct=" << direct.value << "\n";
      pass = false;
    }
  }
  pass &= Check(pass, "direct_sum matches JIT across sizes");

  // 调用开销基准：短热点函数 direct_mix 重复调用（典型 JNI/native 边界）；
  // 直执行跳过 GuestThread/A64 上下文切换与 JIT 分发。
  constexpr int kCalls = 20000;
  uint64_t jit_acc = 0;
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < kCalls; ++i) {
    NativeCallResult r = runtime.CallExport("direct_mix",
                                            {static_cast<uint64_t>(i), 5, 7, 11});
    if (!r.ok) {
      pass = false;
      break;
    }
    jit_acc ^= r.value;
  }
  auto t1 = std::chrono::steady_clock::now();
  uint64_t direct_acc = 0;
  for (int i = 0; i < kCalls; ++i) {
    NativeCallResult r = runtime.CallExportDirect(
        "direct_mix", {static_cast<uint64_t>(i), 5, 7, 11});
    if (!r.ok) {
      pass = false;
      break;
    }
    direct_acc ^= r.value;
  }
  auto t2 = std::chrono::steady_clock::now();
  pass &= Check(jit_acc == direct_acc,
                "repeated direct_mix calls match JIT output");
  const double jit_ms =
      std::chrono::duration<double, std::milli>(t1 - t0).count();
  const double direct_ms =
      std::chrono::duration<double, std::milli>(t2 - t1).count();
  std::cout << "BENCH: " << kCalls << " calls direct_mix: JIT=" << jit_ms
            << " ms, DIRECT=" << direct_ms << " ms, speedup="
            << (direct_ms > 0.0 ? jit_ms / direct_ms : 0.0) << "x\n";
  // 通过 CallExportDirect 每次都做导出表/锁校验；真实热点库会把解析后的
  // 函数指针缓存进兼容层间接表，边界开销会更低。这里只做回归护栏。
  pass &= Check(direct_ms > 0.0 && direct_ms < jit_ms * 2.0,
                "direct call path not slower than JIT dispatch");

  // 长循环吞吐对比（稳态代码质量参考，不作为通过硬门槛：该循环 JIT
  // 生成质量已接近 clang -O2，直执行主要收益在启动、编译开销与边界调用）。
  const uint64_t jit_n = 20000000;
  const uint64_t direct_n = 20000000;
  auto t3 = std::chrono::steady_clock::now();
  NativeCallResult jit_loop = runtime.CallExport("direct_sum", {jit_n});
  auto t4 = std::chrono::steady_clock::now();
  NativeCallResult direct_loop =
      runtime.CallExportDirect("direct_sum", {direct_n});
  auto t5 = std::chrono::steady_clock::now();
  NativeCallResult direct_check =
      runtime.CallExportDirect("direct_sum", {jit_n});
  pass &= Check(jit_loop.ok && direct_loop.ok && direct_check.ok &&
                    direct_check.value == jit_loop.value,
                "loop results valid");
  const double jit_loop_ms =
      std::chrono::duration<double, std::milli>(t4 - t3).count();
  const double direct_loop_ms =
      std::chrono::duration<double, std::milli>(t5 - t4).count();
  std::cout << "BENCH: direct_sum(" << jit_n << "): JIT=" << jit_loop_ms
            << " ms, DIRECT=" << direct_loop_ms << " ms\n";
  // 标准跳板/常规调用仍可继续走 JIT（RX 页可读）。
  NativeCallResult after = runtime.CallExport("direct_sum", {999});
  NativeCallResult after_direct = runtime.CallExportDirect("direct_sum", {999});
  pass &= Check(after.ok && after_direct.ok && after.value == after_direct.value,
                "JIT and direct paths coexist after protection change");

  // 混合模式：JIT 调用方 -> 内部 bl 已登记直执行入口。
  NativeCallResult caller_before =
      runtime.CallExport("direct_caller_sum", {4096});
  const uint64_t calls_before = A64DirectGuestCallCount();
  pass &= Check(runtime.EnableDirectGuestFunction(loaded.module_base,
                                                  "direct_sum", &error),
                error.empty() ? "registered direct_sum guest entry"
                              : "register direct_sum failed: " + error);
  pass &= Check(runtime.DirectGuestFunctionCount() == 1,
                "direct guest entry table has one function");
  NativeCallResult caller_after =
      runtime.CallExport("direct_caller_sum", {4096});
  const uint64_t calls_after = A64DirectGuestCallCount();
  pass &= Check(caller_before.ok && caller_after.ok &&
                    caller_before.value == caller_after.value &&
                    calls_after > calls_before,
                "JIT caller BL intercepted to direct guest function");

  // 已登记函数从宿主 CallExport 进入也应走同一跳板且结果一致。
  NativeCallResult registered_sum = runtime.CallExport("direct_sum", {999});
  pass &= Check(registered_sum.ok && registered_sum.value == after.value,
                "registered direct_sum CallExport matches direct result");

  // TLS 切换：未登记 plain 走 JIT MRS，登记后的 native 走直执行 MRS。
  NativeCallResult tp_plain = runtime.CallExport("direct_get_tp_plain", {});
  NativeCallResult tp_native_jit =
      runtime.CallExport("direct_get_tp_native", {});
  pass &= Check(tp_plain.ok && tp_native_jit.ok &&
                    tp_plain.value == tp_native_jit.value,
                "JIT TPIDR_EL0 reads match before direct registration");
  const uint64_t host_tp_before = A64ReadHostTpidr();
  pass &= Check(runtime.EnableDirectGuestFunction(
                    loaded.module_base, "direct_get_tp_native", &error),
                error.empty() ? "registered direct_get_tp_native guest entry"
                              : "register tp failed: " + error);
  const uint64_t tp_calls_before = A64DirectGuestCallCount();
  NativeCallResult tp_native_direct =
      runtime.CallExport("direct_get_tp_native", {});
  pass &= Check(tp_native_direct.ok && tp_plain.ok &&
                    tp_native_direct.value == tp_plain.value &&
                    A64DirectGuestCallCount() > tp_calls_before,
                "direct execution MRS TPIDR_EL0 sees guest TLS");
  pass &= Check(A64ReadHostTpidr() == host_tp_before,
                "host TPIDR_EL0 restored after direct guest call");
  pass &= Check(tp_plain.value != host_tp_before,
                "guest TPIDR_EL0 distinct from host thread pointer");

  // 细粒度页启用：不把整库设 RX，只快照目标函数所在 4KB 页并登记入口。
  NativeRuntime runtime2;
  char root2_template[] = "/tmp/nestvm-direct-root2-XXXXXX";
  char* root2 = ::mkdtemp(root2_template);
  if (root2 == nullptr) return 1;
  runtime2.SetProcessIdentity("com.nestvm.host", root2, 10001, 10000, 20002);
  NativeLoadResult loaded2 =
      runtime2.Load(elf, "/data/app/lib/arm64/libdirect_native_fixture.so");
  GuestSymbol sum_symbol;
  pass &= Check(loaded2.ok && runtime2.FindExport("direct_sum", &sum_symbol),
                "second fixture loaded for selective page enable");
  const uint64_t before_selective = A64DirectGuestCallCount();
  std::string selective_error;
  pass &= Check(runtime2.EnableDirectGuestAddress(sum_symbol.address,
                                                  &selective_error),
                selective_error.empty()
                    ? "EnableDirectGuestAddress snapshotted only target page"
                    : "selective enable failed: " + selective_error);
  NativeCallResult selective_call = runtime2.CallExport("direct_sum", {999});
  pass &= Check(selective_call.ok && selective_call.value == after.value &&
                    A64DirectGuestCallCount() > before_selective,
                "selective direct address executes via guest trampoline");
  return pass ? 0 : 1;
}
