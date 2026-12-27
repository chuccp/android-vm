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
};

}  // namespace nestvm::nativevm
