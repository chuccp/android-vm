#pragma once

#include <cstdint>

namespace nestvm::nativevm {

struct A64JitBlockMeta;

struct A64ThreadContext {
  uint64_t x[31] = {};
  uint64_t sp = 0;
  uint64_t pc = 0;
  uint32_t nzcv = 0;
  uint32_t fpcr = 0;
  uint32_t fpsr = 0;
  uint32_t daif = 0;
  uint64_t tpidr_el0 = 0;
  uint64_t tpidrro_el0 = 0;
  uint64_t stack_top = 0;
  uint8_t vector[32][16] = {};
  const A64JitBlockMeta* active_jit_meta = nullptr;
  // 诊断统计：本线程内联链式跳转累计命中次数（只在 JIT 公共 epilogue 回写）。
  uint64_t inline_chain_hits = 0;
  // 诊断：链式出口最近一次尝试的源块/目标 guest PC 与序号。
  uint64_t diag_chain_src_meta = 0;
  uint64_t diag_chain_dst_pc = 0;
  uint64_t diag_chain_seq = 0;
  // 原生直执行入口布隆表指针（由 A64Cpu::SetDirectGuestEntries 发布）。
  // JIT 内联链式出口在跳转到下一块前检查，命中布隆就退回 C++ 分派，
  // 让已登记的直执行入口优先于旧的 JIT 块执行。
  uint64_t direct_entry_bloom = 0;
  // 关联的 A64Cpu（由 A64Cpu 构造时写入），供直执行代码内调用的宿主
  // 兼容桥接（PLT -> compat stub -> bridge）找到当前 CPU/运行时上下文。
  void* direct_cpu = nullptr;
  // 直执行 compat 桥接最近一次调用点的 guest LR/SP（仅用于崩溃/abort 诊断；
  // 硬件直执行时 pc 不写回 context，context.pc 不能代表真实调用点）。
  uint64_t direct_call_lr = 0;
  uint64_t direct_call_sp = 0;
  // 直执行 compat 调用期间，外部兼容实现修改了控制流（longjmp/siglongjmp
  // 等）：桥接返回时不再走普通 ret，而是恢复完整 guest 寄存器/SP/PC 跳转。
  uint64_t direct_control_changed = 0;
};

}  // namespace nestvm::nativevm
