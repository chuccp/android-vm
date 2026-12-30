#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace nestvm::nativevm {

class NativeRuntime;

// 通用原生直执行自动优化器（不绑定具体 App/库名）：
// 1) 任一 guest 原生库加载完成后，解析其 ELF .rela.plt/.plt，把纯内存/字符串
//    导入（memcpy/memset/memmove/strcmp/...）改写为直连 host 实现；
// 2) JIT 分派循环轻量采样热点 PC，按 .eh_frame FDE 定位函数边界，用静态
//    AArch64 指令检查（无 syscall/间接跳转/原子指令/外部未知调用）验证安全
//    闭包后，只把这些热点函数所在页快照为 RX 并登记直执行入口。
class DirectGuestAutoOptimizer {
 public:
  explicit DirectGuestAutoOptimizer(NativeRuntime* runtime);
  ~DirectGuestAutoOptimizer();

  void OnModuleRegistered(uint64_t module_base, const std::string& host_path);
  void OnModuleUnloaded(uint64_t module_base);
  void ResetMutexesAfterForkChild();

  static void HotPcThunk(void* ctx, uint64_t pc);
  void OnHotPc(uint64_t pc);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nestvm::nativevm