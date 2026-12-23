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
};

}  // namespace nestvm::nativevm
